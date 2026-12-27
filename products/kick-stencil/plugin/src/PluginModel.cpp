// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/host/external_file_drag.h>
#include <hba/host/offline_export.h>
#include <hba/kit/library.h>

#include "dt/hit_render.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <utility>

namespace dt {

namespace {

// What an export of `kind` renders from: the state (hitKey: the parameters, the patch's sound, the rate and the
// click), where the mod wheel plays, the tempo (a loop's length, a Sync LFO's rate), the kind, and for a loop the
// pattern's steps.
std::uint64_t exportKey(std::uint64_t stateKey, const hba::core::MidiLearn& learned, double bpm, ui::ExportKind kind,
                        const ComposePattern& pattern) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &bpm, sizeof bits);
    std::uint64_t h = stateKey;
    const auto mix = [&h](std::uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    mix(bits);
    mix(std::bit_cast<std::uint32_t>(learned.macroWheel()));
    mix(std::bit_cast<std::uint32_t>(learned.patchWheel()));
    mix(static_cast<std::uint64_t>(kind) + 1u);
    if (kind == ui::ExportKind::loop)
        for (const auto& step : pattern.steps)
            mix((static_cast<std::uint64_t>(step.velocity) << 16) | (static_cast<std::uint64_t>(step.slot) << 8) |
                step.ratchet);
    return h;
}

// Loads a click into the processor (see PluginModel::loadClickFile); `settle` lets go of a control gliding on the
// Sample mix first, when an editor is open. Returns why the file did not load; empty when it did.
std::string loadClick(PluginProcessor& processor, const juce::File& file, const std::function<void(ParamId)>& settle) {
    if (auto error = processor.clickStore.loadAudioFile(file, processor.currentParams(), processor.currentPatch());
        !error.empty())
        return error;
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
    return {};
}

// Quality, the sequencer's run and the reference bass are session settings the history leaves out: a step for one
// would only clear Redo.
bool inHistory(ParamId id) { return id != ParamId::quality && id != ParamId::seqRun && id != ParamId::refBassMode; }

} // namespace

PluginModel::PluginModel(PluginProcessor& processor)
    : StudioPluginModel(processor, inHistory), hits_([](const HitRequest& r) {
          return renderHit(r.params, r.patch, r.click.valid() ? &r.click : nullptr, r.sampleRate, r.key);
      }) {
    refreshVisuals();
}

PluginModel::~PluginModel() = default; // the hit picture's thread: at most one render (tens of milliseconds) to finish

std::shared_ptr<const HitPicture> PluginModel::hitPicture() const { return hits_.latest(); }

// Asks for the picture of what is set now, if that is not what was last asked for.
void PluginModel::requestHitPicture(const Params& params, const Patch& patch, double rate, std::uint64_t key) {
    if (key == hitAsked_)
        return;
    hitAsked_ = key;
    hits_.request(HitRequest{params, patch, processor_.clickStore.copySample(), rate, key});
}

void PluginModel::beginPatternEdit() {
    beginEdit();
    editStart_ = captureSnapshot();
    ++editing_;
}

void PluginModel::endPatternEdit() {
    editing_ = std::max(0, editing_ - 1);
    const Snapshot now = captureSnapshot();
    lastEditChanged_ = !(now == editStart_);
    if (std::exchange(joined_, false))
        dropIfUnchanged();
    else
        endEdit();
}

// The first press's step is the one undo reverts; only when that press changed nothing is there none to join.
void PluginModel::beginJoinedPatternEdit() {
    joined_ = lastEditChanged_;
    if (!joined_)
        beginEdit();
    editStart_ = captureSnapshot();
    ++editing_;
}

void PluginModel::refreshVisuals() {
    visuals_ = processor_.telemetry.read();
    const Params params = processor_.currentParams();
    const Patch patch = processor_.currentPatch();
    const double rate = processor_.engineSampleRate();
    const std::uint64_t key = hitKey(params, patch, rate, processor_.clickStore.version());
    requestHitPicture(params, patch, rate, key);
    keepExportCurrent(key, patch.pattern);
    if (exportWaiting_ && processor_.resampler.state() != ui::ExportState::rendering)
        startExport(*std::exchange(exportWaiting_, std::nullopt));
}

void PluginModel::keepExportCurrent(std::uint64_t stateKey, const ComposePattern& pattern) {
    auto& resampler = processor_.resampler;
    const auto state = resampler.state();
    if (state != ui::ExportState::ready && state != ui::ExportState::rendering)
        return;
    const std::uint64_t now =
        exportKey(stateKey, processor_.midiLearn().table(), processor_.lastBpm(), resampler.kind(), pattern);
    const double ms = juce::Time::getMillisecondCounterHiRes();
    if (now != exportSeenKey_) {
        exportSeenKey_ = now;
        exportSeenAt_ = ms;
    }
    if (now != resampler.key() && ms - exportSeenAt_ >= kExportSettleMs)
        resampler.invalidate();
}

void PluginModel::setPitchCurve(const hba::dsp::EnvelopeCurve& curve) {
    if (!applyingSnapshot_ && editing_ == 0) // inside an edit, its begin recorded the step
        processor_.history.pushCoalesced(captureSnapshot(), 201u, juce::Time::currentTimeMillis());
    processor_.kick.setPitchCurve(curve);
    processor_.resampler.invalidate();
}

void PluginModel::setAmpCurve(const hba::dsp::EnvelopeCurve& curve) {
    if (!applyingSnapshot_ && editing_ == 0) // inside an edit, its begin recorded the step
        processor_.history.pushCoalesced(captureSnapshot(), 202u, juce::Time::currentTimeMillis());
    processor_.kick.setAmpCurve(curve);
    processor_.resampler.invalidate();
}

void PluginModel::setPattern(const ComposePattern& pat) {
    if (!applyingSnapshot_ && editing_ == 0) // inside an edit, its begin recorded the step
        processor_.history.pushCoalesced(captureSnapshot(), 203u, juce::Time::currentTimeMillis());
    processor_.kick.setPattern(pat);
    processor_.resampler.invalidate();
}

void PluginModel::triggerAudition(int slot, float velocity) { processor_.requestAudition(slot, velocity); }

void PluginModel::applyArchetype(int archetypeIndex) {
    recordUndoBoundary();
    Params p = Params::defaults();
    auto pitch = hba::dsp::defaultKickPitchCurve();
    auto amp = hba::dsp::defaultKickAmpCurve();
    const bool known = archetypeIndex >= 0 && archetypeIndex < static_cast<int>(kStartingPoints.size());
    const char* label = kStartingPoints[known ? static_cast<std::size_t>(archetypeIndex) : 0];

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
        break;
    case 4: // Half
        p.set(ParamId::coreTopology, 0.0f);
        p.set(ParamId::tuneHz, 41.2f);
        p.set(ParamId::lengthMs, 260.0f);
        p.set(ParamId::punchAmt, 0.52f);
        p.set(ParamId::clickAmt, 0.42f);
        p.set(ParamId::drive, 0.34f);
        p.set(ParamId::tight, 0.18f);
        break;
    case 5: // Sub
        p.set(ParamId::coreTopology, 0.0f);
        p.set(ParamId::tuneHz, 46.2f);
        p.set(ParamId::lengthMs, 175.0f);
        p.set(ParamId::punchAmt, 0.45f);
        p.set(ParamId::clickAmt, 0.18f);
        p.set(ParamId::drive, 0.14f);
        p.set(ParamId::tight, 0.25f);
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
        break;
    default:
        break;
    }

    // Every parameter it changes in a host gesture of its own, all closed once every value is set.
    applyingSnapshot_ = true;
    std::array<bool, kParamCount> open{};
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (!inHistory(id) || params_[i] == nullptr)
            continue;
        const float target = params_[i]->convertTo0to1(p[id]);
        if (target == params_[i]->getValue())
            continue;
        params_[i]->beginChangeGesture();
        params_[i]->setValueNotifyingHost(target);
        open[i] = true;
    }
    for (std::size_t i = 0; i < kParamCount; ++i)
        if (open[i])
            params_[i]->endChangeGesture();
    // A starting point: its curves, the default routes and modulator curves, unnamed macros.
    auto kick = processor_.kick.get();
    kick.pitchCurve = pitch;
    kick.ampCurve = amp;
    processor_.kick.set(kick);
    processor_.modulation.setRoutes(defaultRoutes());
    processor_.curves.setAll(defaultModCurves());
    processor_.modulation.setMacroNames(defaultMacroNames());
    processor_.presets.setCurrentName(label);
    processor_.resampler.invalidate();
    applyingSnapshot_ = false;
}

hba::core::Level PluginModel::hitLevel(const Params& params) const {
    // The same span before and after, so a longer tail reads as more energy rather than a lower average. All but the
    // last 0.2 s of the longest hit.
    constexpr double kSeconds = 1.2;
    const double rate = processor_.engineSampleRate() > 8000.0 ? processor_.engineSampleRate() : 48000.0;
    const ClickSample click = processor_.clickStore.copySample();
    std::vector<float> left, right;
    renderHitSum(params, processor_.currentPatch(), click.valid() ? &click : nullptr, rate, kSeconds, left, right);
    return hba::core::measureLevel(left, right, rate);
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params p = processor_.currentParams();
    for (std::size_t i = 0; i < kParamCount && i < values.size(); ++i)
        p.set(static_cast<ParamId>(i), values[i]);
    return hitLevel(p);
}

void PluginModel::mutated() { triggerAudition(-1, kFullVelocity); }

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
    const auto error = loadClick(processor_, file, settle);
    if (!error.empty())
        tell("Audio file not loaded", hba::host::toJuce(error));
    return error.empty();
}

void PluginModel::alignClickSample() {
    const auto bundle = processor_.currentPatch();
    processor_.clickStore.alignCurrent(processor_.currentParams(), bundle);
    processor_.resampler.invalidate();
}

void PluginModel::clearClickSample() {
    processor_.clickStore.clear();
    processor_.resampler.invalidate();
}

// The hit the scope was captured with (its slot, note and velocity) lined up with the bass.
void PluginModel::matchSubLinkPhase() {
    if (!visuals_.scActive)
        return;
    const auto bundle = processor_.currentPatch();
    float bestCorr = 0.0f;
    const float bestDeg =
        Engine::solveSubLinkPhase(processor_.currentParams(), bundle, visuals_.scScope, visuals_.scopeHit, &bestCorr);
    if (settle)
        settle(ParamId::startPhase);
    begin(ParamId::startPhase);
    set(ParamId::startPhase, bestDeg);
    end(ParamId::startPhase);
}

ui::ExportState PluginModel::exportState(ui::ExportKind kind) const {
    if (exportWaiting_)
        return kind == *exportWaiting_ ? ui::ExportState::rendering : ui::ExportState::idle;
    return kind == processor_.resampler.kind() ? processor_.resampler.state() : ui::ExportState::idle;
}

void PluginModel::startExport(ui::ExportKind kind) {
    const auto bundle = processor_.currentPatch();
    ExportRequest req;
    req.params = processor_.currentParams();
    req.patch = bundle;
    req.click = processor_.clickStore.copySample();
    req.sampleRate = processor_.engineSampleRate();
    req.bpm = processor_.lastBpm();
    req.renderPatternLoop = kind == ui::ExportKind::loop;
    req.slotIndex = req.params.choice(ParamId::activeSlot);
    const std::uint64_t key = exportKey(hitKey(req.params, req.patch, req.sampleRate, processor_.clickStore.version()),
                                        processor_.midiLearn().table(), req.bpm, kind, req.patch.pattern);
    req.wheel = processor_.midiLearn().exportWheel(req.params[ParamId::macro1]);
    const bool busy = processor_.resampler.state() == ui::ExportState::rendering;
    if (processor_.resampler.start(req, juce::String(processor_.presets.currentName()), key))
        exportSeenKey_ = key;
    else if (busy && (exportWaiting_ || kind != processor_.resampler.kind())) {
        exportWaiting_ = kind;
        processor_.resampler.invalidate();
    }
}

void PluginModel::dragExport(ui::ExportKind kind) {
    if (exportState(kind) != ui::ExportState::ready)
        return;
    const auto file = processor_.resampler.file();
    if (!file.existsAsFile())
        startExport(kind);
    else if (dragSource_ != nullptr)
        hba::host::dragExternalFile(file, dragSource_);
}

void PluginModel::dragPatternMidi() {
    if (dragSource_ == nullptr)
        return;
    const auto p = processor_.currentParams();
    const auto pat = processor_.kick.pattern();
    const double bpm = processor_.lastBpm();
    const auto bytes = Engine::encodePatternMidi(p, pat, bpm);
    const auto safe = juce::File::createLegalFileName(processor_.presets.currentName().empty()
                                                          ? juce::String("Kick Stencil")
                                                          : juce::String(processor_.presets.currentName()));
    const auto filename = safe + "_" + juce::String(juce::roundToInt(bpm)) + "bpm_" +
                          juce::Time::getCurrentTime().formatted("%H%M%S") + ".mid";
    const auto file = hba::host::writeTempMidiFile("Kick Stencil", filename, bytes);
    if (!file.existsAsFile()) {
        tell("MIDI export failed",
             "Could not write the MIDI file. Check that the temporary folder is writable, then try the export again.");
        return;
    }
    hba::host::dragExternalFile(file, dragSource_);
}

void PluginModel::setModCurve(int modulator, const hba::dsp::Curve& curve) {
    if (modulator < 0 || modulator >= kModulatorCount || processor_.curves.get(modulator) == curve)
        return;
    processor_.curves.set(modulator, curve);
    processor_.resampler.invalidate();
}

void PluginModel::recordUndoBoundary() {
    lastEditChanged_ = false;
    StudioPluginModel::recordUndoBoundary();
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    auto s = StudioPluginModel::captureSnapshot();
    s.kick = processor_.kick.get();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    StudioPluginModel::applySnapshot(snapshot);
    if (!(processor_.kick.get() == snapshot.kick))
        processor_.kick.set(snapshot.kick);
}

// After a preset or a restored snapshot: the export no longer plays what is set, and the next pattern edit is a step
// of its own.
void PluginModel::restored() {
    processor_.resampler.invalidate();
    lastEditChanged_ = false;
}

// A library fingerprint: the preset's hit rendered from its onset through the bounce's chain and measured from
// its start (a one-shot's end is its tail). The key covers everything a preset carries.
bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const Preset preset = all[static_cast<std::size_t>(index)];
    key = hba::core::Fnv1a{}.add(serializePreset(preset)).value();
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
