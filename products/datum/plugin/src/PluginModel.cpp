// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include <hba/host/external_file_drag.h>
#include <hba/host/offline_export.h>
#include <hba/kit/library.h>

#include "dt/hit_render.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dt {

namespace {

// What an export of `kind` renders from: the state (hitKey: the parameters, the patch's sound, the rate and the
// click), the tempo (a loop's length, a Sync LFO's rate), the kind, and for a loop the pattern's steps.
std::uint64_t exportKey(std::uint64_t stateKey, double bpm, ui::ExportKind kind, const ComposePattern& pattern) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &bpm, sizeof bits);
    std::uint64_t h = stateKey;
    const auto mix = [&h](std::uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    mix(bits);
    mix(static_cast<std::uint64_t>(kind) + 1u);
    if (kind == ui::ExportKind::loop)
        for (const auto& step : pattern.steps)
            mix((static_cast<std::uint64_t>(step.velocity) << 16) | (static_cast<std::uint64_t>(step.slot) << 8) |
                step.ratchet);
    return h;
}

// Loads a click into the processor (see PluginModel::loadClickFile); `settle` lets go of a control gliding on the
// Sample mix first, when an editor is open.
bool loadClick(PluginProcessor& processor, const juce::File& file, const std::function<void(ParamId)>& settle) {
    if (!processor.clickStore.loadAudioFile(file, processor.currentParams(), processor.stateStore.all()))
        return false;
    processor.resampler.invalidate();
    if (auto* p = processor.state.getParameter(std::string(spec(ParamId::clickWavMix).key))) {
        if (p->convertFrom0to1(p->getValue()) < 0.05f) {
            if (settle)
                settle(ParamId::clickWavMix);
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(0.65f));
            p->endChangeGesture();
        }
    }
    return true;
}

} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParamCount; ++i)
        params_[i] = processor_.state.getParameter(std::string(kParamSpecs[i].key));
    hitThread_ = std::thread([this] { hitLoop(); });
    refreshVisuals();
}

PluginModel::~PluginModel() {
    {
        const std::lock_guard<std::mutex> lock(hitLock_);
        hitStop_ = true;
    }
    hitWake_.notify_one();
    hitThread_.join(); // at most one render (tens of milliseconds) to finish
}

std::shared_ptr<const HitPicture> PluginModel::hitPicture() const {
    const std::lock_guard<std::mutex> lock(hitLock_);
    return hitPicture_;
}

// Asks for the picture of what is set now, if that is not what was last asked for.
void PluginModel::requestHitPicture(const Params& params, const Patch& patch, double rate, std::uint64_t clickVersion) {
    const std::uint64_t key = hitKey(params, patch, rate, clickVersion);
    if (key == hitAsked_)
        return;
    hitAsked_ = key;
    HitRequest request{params, patch, processor_.clickStore.copySample(), rate, key};
    {
        const std::lock_guard<std::mutex> lock(hitLock_);
        hitPending_ = std::move(request);
    }
    hitWake_.notify_one();
}

void PluginModel::hitLoop() {
    for (;;) {
        HitRequest request;
        {
            std::unique_lock<std::mutex> lock(hitLock_);
            hitWake_.wait(lock, [this] { return hitStop_ || hitPending_.has_value(); });
            if (hitStop_)
                return;
            request = std::move(*hitPending_);
            hitPending_.reset();
        }
        std::shared_ptr<const HitPicture> rendered;
        try {
            rendered = renderHit(request.params, request.patch, request.click.valid() ? &request.click : nullptr,
                                 request.sampleRate, request.key);
        } catch (...) { // out of memory, or no thread to be had: the picture there is stays
            continue;
        }
        const std::lock_guard<std::mutex> lock(hitLock_);
        hitPicture_ = std::move(rendered);
    }
}

float PluginModel::get(ParamId id) const {
    const auto idx = static_cast<std::size_t>(id);
    if (params_[idx] == nullptr)
        return kParamSpecs[idx].def;
    return params_[idx]->convertFrom0to1(params_[idx]->getValue());
}

void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::seqRun && id != ParamId::refBassMode)
        recordUndoBoundary();
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::seqRun && id != ParamId::refBassMode)
        processor_.history.pushCoalesced(captureSnapshot(), hba::studio::parameterTag(id),
                                         juce::Time::currentTimeMillis());
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginJoined(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::set(ParamId id, float real) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->setValueNotifyingHost(p->convertTo0to1(clampParam(spec(id), real)));
}

void PluginModel::end(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->endChangeGesture();
    // A gesture that ended where it began (a click that moved nothing, a Sub-Link match already matched) leaves
    // no undo step behind.
    if (!applyingSnapshot_)
        processor_.history.dropIfUnchanged(captureSnapshot());
}

void PluginModel::beginPatternEdit() {
    recordUndoBoundary();
    editStart_ = captureSnapshot();
    ++editing_;
}

void PluginModel::endPatternEdit() {
    editing_ = std::max(0, editing_ - 1);
    const Snapshot now = captureSnapshot();
    lastEditChanged_ = !(now == editStart_);
    processor_.history.dropIfUnchanged(now);
}

// The first press's step is the one undo reverts; only when that press changed nothing is there none to join.
void PluginModel::beginJoinedPatternEdit() {
    const bool join = lastEditChanged_;
    if (!join)
        recordUndoBoundary();
    editStart_ = captureSnapshot();
    ++editing_;
}

void PluginModel::refreshVisuals() {
    visuals_ = processor_.telemetry.read();
    const Params params = processor_.currentParams();
    const Patch patch = processor_.stateStore.all();
    const double rate = processor_.engineSampleRate();
    const std::uint64_t click = processor_.clickStore.version();
    requestHitPicture(params, patch, rate, click);
    keepExportCurrent(hitKey(params, patch, rate, click), patch.pattern);
}

void PluginModel::keepExportCurrent(std::uint64_t stateKey, const ComposePattern& pattern) {
    auto& resampler = processor_.resampler;
    const auto state = resampler.state();
    if (state != ui::ExportState::ready && state != ui::ExportState::rendering)
        return;
    const std::uint64_t now = exportKey(stateKey, processor_.lastBpm(), resampler.kind(), pattern);
    const double ms = juce::Time::getMillisecondCounterHiRes();
    if (now != exportSeenKey_) {
        exportSeenKey_ = now;
        exportSeenAt_ = ms;
    }
    if (now != resampler.key() && ms - exportSeenAt_ >= kExportSettleMs)
        resampler.invalidate();
}

const PreviewSnapshot& PluginModel::preview() {
    const Params curP = Engine::previewParameters(processor_.currentParams());
    const AudioStateBundle curB = processor_.stateStore.all();
    const std::uint64_t clickVer = processor_.clickStore.version();

    const double sr = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    if (previewValid_ && sr == cachedSampleRate_ && curP.values == cachedParams_.values && curB == cachedBundle_ &&
        clickVer == cachedClickVer_)
        return preview_;

    cachedParams_ = curP;
    cachedBundle_ = curB;
    cachedClickVer_ = clickVer;
    cachedSampleRate_ = sr;
    const auto click = processor_.clickStore.copySample();
    preview_ =
        Engine::renderPreview(curP, curB, click.valid() ? &click : nullptr, curP.choice(ParamId::activeSlot), sr);
    previewValid_ = true;
    return preview_;
}

void PluginModel::setPitchCurve(const hba::dsp::EnvelopeCurve& curve) {
    if (!applyingSnapshot_ && editing_ == 0) // inside an edit, its begin recorded the step
        processor_.history.pushCoalesced(captureSnapshot(), 201u, juce::Time::currentTimeMillis());
    processor_.stateStore.setPitchCurve(curve);
    processor_.resampler.invalidate();
    previewValid_ = false;
}

void PluginModel::setAmpCurve(const hba::dsp::EnvelopeCurve& curve) {
    if (!applyingSnapshot_ && editing_ == 0) // inside an edit, its begin recorded the step
        processor_.history.pushCoalesced(captureSnapshot(), 202u, juce::Time::currentTimeMillis());
    processor_.stateStore.setAmpCurve(curve);
    processor_.resampler.invalidate();
    previewValid_ = false;
}

void PluginModel::setPattern(const ComposePattern& pat) {
    if (!applyingSnapshot_ && editing_ == 0) // inside an edit, its begin recorded the step
        processor_.history.pushCoalesced(captureSnapshot(), 203u, juce::Time::currentTimeMillis());
    processor_.stateStore.setPattern(pat);
    processor_.resampler.invalidate();
    previewValid_ = false;
}

void PluginModel::triggerAudition(int slot, float velocity) { processor_.requestAudition(slot, velocity); }

void PluginModel::applyArchetype(int archetypeIndex) {
    recordUndoBoundary();
    Params p = Params::defaults();
    auto pitch = hba::dsp::defaultKickPitchCurve();
    auto amp = hba::dsp::defaultKickAmpCurve();
    std::string label = "Neuro Core 52";

    switch (archetypeIndex) {
    case 0: // Neuro
        p.set(ParamId::coreTopology, 2.0f);
        p.set(ParamId::tuneHz, 52.0f);
        p.set(ParamId::lengthMs, 138.0f);
        p.set(ParamId::punchAmt, 0.72f);
        p.set(ParamId::clickAmt, 0.56f);
        p.set(ParamId::drive, 0.44f);
        p.set(ParamId::tight, 0.42f);
        p.set(ParamId::boxCutDb, 4.5f);
        label = "Neuro Core 52";
        break;
    case 1: // 808
        p.set(ParamId::coreTopology, 1.0f);
        p.set(ParamId::tuneHz, 44.0f);
        p.set(ParamId::lengthMs, 420.0f);
        p.set(ParamId::punchAmt, 0.36f);
        p.set(ParamId::clickAmt, 0.16f);
        p.set(ParamId::drive, 0.28f);
        p.set(ParamId::tight, 0.10f);
        p.set(ParamId::boxCutDb, 1.5f);
        label = "Twin-T 808";
        break;
    case 2: // 909
        p.set(ParamId::coreTopology, 1.0f);
        p.set(ParamId::tuneHz, 55.0f);
        p.set(ParamId::lengthMs, 195.0f);
        p.set(ParamId::punchAmt, 0.78f);
        p.set(ParamId::clickAmt, 0.62f);
        p.set(ParamId::drive, 0.42f);
        p.set(ParamId::tight, 0.28f);
        p.set(ParamId::beaterType, 2.0f);
        label = "Analog 909";
        break;
    case 3: // Tech
        p.set(ParamId::coreTopology, 3.0f);
        p.set(ParamId::tuneHz, 49.0f);
        p.set(ParamId::lengthMs, 180.0f);
        p.set(ParamId::punchAmt, 0.66f);
        p.set(ParamId::clickAmt, 0.54f);
        p.set(ParamId::drive, 0.62f);
        p.set(ParamId::tight, 0.32f);
        p.set(ParamId::tension, 0.45f);
        p.set(ParamId::cavityQ, 0.42f);
        label = "Tech Membrane";
        break;
    case 4: // Half
        p.set(ParamId::coreTopology, 0.0f);
        p.set(ParamId::tuneHz, 41.2f);
        p.set(ParamId::lengthMs, 260.0f);
        p.set(ParamId::punchAmt, 0.52f);
        p.set(ParamId::clickAmt, 0.42f);
        p.set(ParamId::drive, 0.34f);
        p.set(ParamId::tight, 0.18f);
        label = "Halftime 41";
        break;
    case 5: // Sub
        p.set(ParamId::coreTopology, 0.0f);
        p.set(ParamId::tuneHz, 46.2f);
        p.set(ParamId::lengthMs, 175.0f);
        p.set(ParamId::punchAmt, 0.45f);
        p.set(ParamId::clickAmt, 0.18f);
        p.set(ParamId::drive, 0.14f);
        p.set(ParamId::tight, 0.25f);
        label = "Pure Sub 46";
        break;
    case 6: // Click
        p.set(ParamId::coreTopology, 2.0f);
        p.set(ParamId::tuneHz, 58.0f);
        p.set(ParamId::lengthMs, 112.0f);
        p.set(ParamId::punchAmt, 0.80f);
        p.set(ParamId::clickAmt, 0.82f);
        p.set(ParamId::drive, 0.50f);
        p.set(ParamId::tight, 0.62f);
        p.set(ParamId::beaterType, 4.0f);
        label = "Scalpel Snap";
        break;
    default:
        break;
    }

    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::seqRun || id == ParamId::refBassMode || params_[i] == nullptr)
            continue;
        params_[i]->setValueNotifyingHost(params_[i]->convertTo0to1(p[id]));
    }
    // A starting point: its curves, the default routes and modulator curves, unnamed macros.
    auto bundle = processor_.stateStore.all();
    bundle.pitchCurve = pitch;
    bundle.ampCurve = amp;
    bundle.routes = defaultRoutes();
    bundle.curves = defaultModCurves();
    processor_.stateStore.setAll(bundle);
    processor_.stateStore.setMacroNames(defaultMacroNames());
    processor_.presets.setCurrentName(label);
    processor_.resampler.invalidate();
    applyingSnapshot_ = false;
    previewValid_ = false;
}

void PluginModel::mutateKick() {
    recordUndoBoundary();
    auto nextFloat = [this](float lo, float hi) {
        rng_ = rng_ * 1664525u + 1013904223u;
        const float u = static_cast<float>(rng_ >> 8) / static_cast<float>(1u << 24);
        return lo + u * (hi - lo);
    };
    const auto nudge = [&](ParamId id, float delta) {
        begin(id);
        set(id, get(id) + delta);
        end(id);
    };
    // One Mutate is one undo step: the nudges keep their host gestures but push no boundaries of their own.
    applyingSnapshot_ = true;
    nudge(ParamId::punchAmt, nextFloat(-0.16f, 0.16f));
    nudge(ParamId::clickAmt, nextFloat(-0.20f, 0.20f));
    nudge(ParamId::drive, nextFloat(-0.16f, 0.16f));
    nudge(ParamId::harm2, nextFloat(-0.15f, 0.15f));
    nudge(ParamId::harm3, nextFloat(-0.12f, 0.12f));
    nudge(ParamId::fmRatio, nextFloat(-0.75f, 0.75f));
    nudge(ParamId::beaterTone, nextFloat(-1200.0f, 1200.0f));
    nudge(ParamId::disperseAmt, nextFloat(-0.12f, 0.12f));
    applyingSnapshot_ = false;
    previewValid_ = false;
}

// The chooser's answer can arrive after the editor (and this model) has gone: it reaches only the processor,
// which owns the chooser and outlives it.
void PluginModel::browseClickSample() {
    auto& processor = processor_;
    const std::weak_ptr<PluginModel*> self = self_;
    processor_.clickStore.browseLoadWavAsync([&processor, self](const juce::File& file) {
        if (const auto model = self.lock())
            (*model)->loadClickFile(file);
        else // the editor has closed: no control of it can be gliding
            loadClick(processor, file, {});
    });
}

bool PluginModel::loadClickFile(const juce::File& file) {
    if (!loadClick(processor_, file, settle))
        return false;
    previewValid_ = false;
    return true;
}

void PluginModel::alignClickSample() {
    const auto bundle = processor_.stateStore.all();
    processor_.clickStore.alignCurrent(processor_.currentParams(), bundle);
    processor_.resampler.invalidate();
    previewValid_ = false;
}

void PluginModel::clearClickSample() {
    processor_.clickStore.clear();
    processor_.resampler.invalidate();
    previewValid_ = false;
}

// The hit the scope was captured with (its slot, note and velocity) lined up with the bass.
void PluginModel::matchSubLinkPhase() {
    if (!visuals_.scActive)
        return;
    const auto bundle = processor_.stateStore.all();
    float bestCorr = 0.0f;
    const float bestDeg =
        Engine::solveSubLinkPhase(processor_.currentParams(), bundle, visuals_.scScope, visuals_.scopeHit, &bestCorr);
    if (settle)
        settle(ParamId::startPhase);
    begin(ParamId::startPhase);
    set(ParamId::startPhase, bestDeg);
    end(ParamId::startPhase);
    previewValid_ = false;
}

ui::ExportState PluginModel::exportState(ui::ExportKind kind) const {
    return kind == processor_.resampler.kind() ? processor_.resampler.state() : ui::ExportState::idle;
}

void PluginModel::startExport(ui::ExportKind kind) {
    const auto bundle = processor_.stateStore.all();
    ExportRequest req;
    req.params = processor_.currentParams();
    req.patch = bundle;
    req.click = processor_.clickStore.copySample();
    req.sampleRate = processor_.engineSampleRate();
    req.bpm = processor_.lastBpm();
    req.renderPatternLoop = kind == ui::ExportKind::loop;
    req.slotIndex = req.params.choice(ParamId::activeSlot);
    const std::uint64_t key = exportKey(hitKey(req.params, req.patch, req.sampleRate, processor_.clickStore.version()),
                                        req.bpm, kind, req.patch.pattern);
    if (processor_.resampler.start(req, juce::String(processor_.presets.currentName()), key))
        exportSeenKey_ = key;
}

void PluginModel::dragExport(ui::ExportKind kind) {
    const auto file = processor_.resampler.file();
    if (dragSource_ == nullptr || kind != processor_.resampler.kind() || !file.existsAsFile())
        return;
    hba::host::dragExternalFile(file, dragSource_);
}

void PluginModel::dragPatternMidi() {
    if (dragSource_ == nullptr)
        return;
    const auto p = processor_.currentParams();
    const auto pat = processor_.stateStore.pattern();
    const double bpm = processor_.lastBpm();
    const auto bytes = Engine::encodePatternMidi(p, pat, bpm);
    const auto safe = juce::File::createLegalFileName(processor_.presets.currentName().empty()
                                                          ? juce::String("Datum")
                                                          : juce::String(processor_.presets.currentName()));
    const auto filename = safe + "_" + juce::String(juce::roundToInt(bpm)) + "bpm_" +
                          juce::Time::getCurrentTime().formatted("%H%M%S") + ".mid";
    const auto file = hba::host::writeTempMidiFile("Datum", filename, bytes);
    if (!file.existsAsFile()) {
        juce::AlertWindow::showMessageBoxAsync(
            juce::MessageBoxIconType::WarningIcon, "MIDI export failed",
            "Could not write the MIDI file. Check that the temporary folder is writable, then try the export again.");
        return;
    }
    hba::host::dragExternalFile(file, dragSource_);
}

void PluginModel::loadPreset(int index) {
    recordUndoBoundary();
    processor_.presets.load(index);
    processor_.resampler.invalidate();
    previewValid_ = false;
}

void PluginModel::stepPreset(int delta) {
    recordUndoBoundary();
    processor_.presets.step(delta);
    processor_.resampler.invalidate();
    previewValid_ = false;
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::seqRun || id == ParamId::refBassMode)
            continue;
        s.params[i] = params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : kParamSpecs[i].def;
    }
    s.bundle = processor_.stateStore.all();
    s.macroNames = processor_.stateStore.macroNames();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::seqRun || id == ParamId::refBassMode || params_[i] == nullptr)
            continue;
        params_[i]->setValueNotifyingHost(params_[i]->convertTo0to1(snapshot.params[i]));
    }
    processor_.stateStore.setAll(snapshot.bundle);
    processor_.stateStore.setMacroNames(snapshot.macroNames);
    processor_.resampler.invalidate();
    if (!snapshot.presetName.empty())
        processor_.presets.setCurrentName(snapshot.presetName);
    applyingSnapshot_ = false;
    previewValid_ = false;
    lastEditChanged_ = false;
}

ModRoute PluginModel::modRoute(int slot) const {
    return slot >= 0 && slot < kModSlotCount ? processor_.stateStore.routes()[static_cast<std::size_t>(slot)]
                                             : ModRoute{};
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    auto routes = processor_.stateStore.routes();
    if (routes[static_cast<std::size_t>(slot)] == route)
        return;
    routes[static_cast<std::size_t>(slot)] = route;
    processor_.stateStore.setRoutes(routes);
    processor_.resampler.invalidate();
    previewValid_ = false;
}

hba::dsp::Curve PluginModel::modCurve(int modulator) const {
    return modulator >= 0 && modulator < kModulatorCount
               ? processor_.stateStore.modCurves()[static_cast<std::size_t>(modulator)]
               : hba::dsp::Curve{};
}

void PluginModel::setModCurve(int modulator, const hba::dsp::Curve& curve) {
    if (modulator < 0 || modulator >= kModulatorCount)
        return;
    auto curves = processor_.stateStore.modCurves();
    if (curves[static_cast<std::size_t>(modulator)] == curve)
        return;
    curves[static_cast<std::size_t>(modulator)] = curve;
    processor_.stateStore.setModCurves(curves);
    processor_.resampler.invalidate();
    previewValid_ = false;
}

std::string PluginModel::macroName(int k) const {
    return k >= 0 && k < kMacroCount ? processor_.stateStore.macroNames()[static_cast<std::size_t>(k)] : std::string{};
}

// Renaming a macro is one undo step; an unchanged name records none.
void PluginModel::setMacroName(int k, const std::string& name) {
    if (k < 0 || k >= kMacroCount)
        return;
    auto names = processor_.stateStore.macroNames();
    if (names[static_cast<std::size_t>(k)] == name)
        return;
    recordUndoBoundary();
    names[static_cast<std::size_t>(k)] = name;
    processor_.stateStore.setMacroNames(names);
}

void PluginModel::recordUndoBoundary() {
    lastEditChanged_ = false; // a new step: a later double-click has nothing of this to join
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
}

void PluginModel::undo() {
    if (const auto target = processor_.history.undo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::redo() {
    if (const auto target = processor_.history.redo(captureSnapshot()))
        applySnapshot(*target);
}

void PluginModel::toggleAB() { applySnapshot(processor_.history.toggleAB(captureSnapshot())); }

void PluginModel::copyAB() { processor_.history.copyActiveToOther(captureSnapshot()); }

// A library fingerprint: the preset's hit rendered from its onset through the bounce's chain and measured from
// its start (a one-shot's end is its tail). The key covers everything a preset carries.
bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const Preset preset = all[static_cast<std::size_t>(index)];
    std::uint64_t h = 1469598103934665603ull;
    for (const char c : serializePreset(preset))
        h = (h ^ static_cast<unsigned char>(c)) * 1099511628211ull;
    key = h;
    job = [preset] {
        constexpr double kRate = 48000.0;
        std::vector<float> left, right;
        Engine::renderOffline(preset.params, preset.patch(), nullptr, kRate, 172.0, false,
                              preset.params.choice(ParamId::activeSlot), left, right, {}, 0.1, kFullVelocity);
        return hba::kit::measurePrint(left, right, kRate, hba::kit::PrintFrom::start);
    };
    return true;
}

} // namespace dt
