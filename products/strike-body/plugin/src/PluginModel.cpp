// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/host/editor_scale.h>
#include <hba/host/external_file_drag.h>
#include <hba/host/mutate_amount.h>
#include <hba/kit/library.h>

#include "sb/anatomy_render.h"
#include "sb/export.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace sb {

namespace {
// The rate a bounce renders at: the host's, or 48 kHz before the host has said.
double bounceRate(const PluginProcessor& processor) {
    return processor.getSampleRate() > 8000.0 ? processor.getSampleRate() : 48000.0;
}

// What a bounce renders from: the parameters (but Bypass and Humanize, which a bounce ignores as the anatomy
// does), the routes, the curves and the rate.
std::uint64_t bounceKey(const Params& params, const ModRoutes& routes, const ModCurves& curves, double rate) {
    return anatomyKey(params, routes, curves, rate);
}
} // namespace

PluginModel::PluginModel(PluginProcessor& processor)
    : processor_(processor),
      // Rest at least as long as a render took (and 30 ms) before the next: a drag or a host automating a parameter
      // asks for a new picture every frame, and the render's threads must not take the machine from the host's
      // audio for as long as that lasts.
      anatomies_([](const AnatomyRequest& r) { return renderAnatomy(r.params, r.routes, r.curves, r.sampleRate); },
                 std::chrono::milliseconds(30)) {
    for (std::size_t i = 0; i < kParamCount; ++i)
        params_[i] = processor_.state.getParameter(toJuce(kParams[i].key));
    visuals_ = processor_.telemetry.read();
    readMatrix();
    requestAnatomy();
}

PluginModel::~PluginModel() = default; // the anatomy's thread: at most one render (tens of milliseconds) to finish

std::shared_ptr<const Anatomy> PluginModel::anatomy() const { return anatomies_.latest(); }

// Asks for the anatomy of what is set now, if that is not what was last asked for.
void PluginModel::requestAnatomy() {
    AnatomyRequest request;
    for (std::size_t i = 0; i < kParamCount; ++i)
        request.params.values[i] = get(static_cast<ParamId>(i));
    request.routes = routes_;
    for (int c = 0; c < kModCurveCount; ++c)
        request.curves[static_cast<std::size_t>(c)] = modCurve(c);
    const double rate = processor_.engineSampleRate();
    request.sampleRate = rate > 0.0 ? rate : 48000.0;
    const std::uint64_t key = anatomyKey(request.params, request.routes, request.curves, request.sampleRate);
    if (key == anatomyAsked_)
        return;
    anatomyAsked_ = key;
    anatomies_.request(request);
}

float PluginModel::get(ParamId id) const {
    const auto idx = static_cast<std::size_t>(id);
    if (params_[idx] == nullptr)
        return kParams[idx].def;
    return params_[idx]->convertFrom0to1(params_[idx]->getValue());
}

void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::quality && id != ParamId::bypass)
        recordUndoBoundary();
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::quality && id != ParamId::bypass)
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
        p->setValueNotifyingHost(p->convertTo0to1(clampValue(specOf(id), real)));
}

void PluginModel::end(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->endChangeGesture();
    if (!applyingSnapshot_ && id != ParamId::quality && id != ParamId::bypass)
        processor_.history.dropIfUnchanged(captureSnapshot());
}

void PluginModel::readMatrix() {
    routes_ = processor_.routes();
    names_ = processor_.macroNames();
}

void PluginModel::refreshVisuals() {
    readMatrix(); // a preset, an undo or the host may have changed them since the last frame
    visuals_ = processor_.telemetry.read();
    requestAnatomy();
    keepBounceCurrent();
}

void PluginModel::keepBounceCurrent() {
    auto& bouncer = processor_.bouncer;
    const auto state = bouncer.state();
    if (state != ui::BounceState::ready && state != ui::BounceState::rendering)
        return;
    const std::uint64_t now =
        bounceKey(processor_.currentParams(), processor_.routes(), processor_.modCurves(), bounceRate(processor_));
    const double ms = juce::Time::getMillisecondCounterHiRes();
    if (now != bounceSeenKey_) {
        bounceSeenKey_ = now;
        bounceSeenAt_ = ms;
    }
    if (now != bouncer.key() && ms - bounceSeenAt_ >= kExportSettleMs)
        bouncer.invalidate();
}

// Many parameters as one undo step and one host gesture each: the first opens the step, the rest join it,
// every gesture is closed. `resetModulation` (a starting point, which replaces the whole sound) also resets
// the matrix to the default patch's (Velocity -> Force), the macros' names and the curves; Mutate keeps them.
// The new sound's preview hit is struck here, once (the preset menu strikes none of its own).
void PluginModel::applyParamsBatch(const Params& next, const std::string& label, bool resetModulation) {
    recordUndoBoundary();
    applyingSnapshot_ = true;
    std::array<bool, kParamCount> open{};
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::bypass || params_[i] == nullptr)
            continue;
        const float target = params_[i]->convertTo0to1(clampValue(specOf(id), next.real(id)));
        if (target == params_[i]->getValue())
            continue;
        params_[i]->beginChangeGesture();
        params_[i]->setValueNotifyingHost(target);
        open[i] = true;
    }
    for (std::size_t i = 0; i < kParamCount; ++i)
        if (open[i])
            params_[i]->endChangeGesture();
    if (resetModulation) {
        processor_.setRoutes(defaultRoutes());
        processor_.setMacroNames(defaultMacroNames());
        processor_.setModCurves(defaultModCurves());
        readMatrix();
    }
    if (!label.empty())
        processor_.presets.setCurrentName(label);
    applyingSnapshot_ = false;
    processor_.bouncer.invalidate();
    processor_.triggerAudition(Articulation::main, kShownVelocity);
}

void PluginModel::triggerAudition(Articulation art, float velocity) { processor_.triggerAudition(art, velocity); }

void PluginModel::runAutoAlign() {
    const double sr = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    const AlignResult res = solveAutoAlign(processor_.currentParams(), sr);
    Params next = processor_.currentParams();
    next.set(ParamId::bodyPhase, res.bodyPhaseDeg);
    next.set(ParamId::shellOffsetMs, res.shellOffsetMs);
    next.set(ParamId::shellInvert, res.shellInvert ? 1.0f : 0.0f);
    next.set(ParamId::wireOffsetMs, res.wireOffsetMs);
    next.set(ParamId::wireInvert, res.wireInvert ? 1.0f : 0.0f);
    applyParamsBatch(next, {}, false);
    processor_.history.dropIfUnchanged(captureSnapshot()); // already aligned: no empty undo step
}

void PluginModel::loadArchetype(ui::Archetype kind) {
    auto recipe = makeArchetypeRecipe(kind);
    const double sr = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    const auto align = solveAutoAlign(recipe.params, sr);
    recipe.params.set(ParamId::bodyPhase, align.bodyPhaseDeg);
    recipe.params.set(ParamId::shellOffsetMs, align.shellOffsetMs);
    recipe.params.set(ParamId::shellInvert, align.shellInvert ? 1.0f : 0.0f);
    recipe.params.set(ParamId::wireOffsetMs, align.wireOffsetMs);
    recipe.params.set(ParamId::wireInvert, align.wireInvert ? 1.0f : 0.0f);
    applyParamsBatch(recipe.params, std::string(recipe.name), true);
}

float PluginModel::mutateAmount() const { return hba::host::sessionMutateAmount(hba::host::sessionTree(processor_)); }

void PluginModel::setMutateAmount(float amount) {
    hba::host::setSessionMutateAmount(hba::host::sessionTree(processor_), amount);
}

hba::core::Level PluginModel::hitLevel(const Params& params) const {
    // The same span before and after, so a longer tail reads as more energy rather than a lower average.
    constexpr double kSeconds = 1.5;
    OneShotRequest request;
    request.params = params;
    request.routes = processor_.routes();
    request.curves = processor_.modCurves();
    request.velocity = kShownVelocity;
    request.sampleRate = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    request.oversampling = kQualityFactors[static_cast<std::size_t>(params.choice(ParamId::quality))];
    request.normalizePeak = false;
    auto hit = renderOneShot(request);
    hit.resize(2 * static_cast<std::size_t>(std::lround(kSeconds * request.sampleRate)), 0.0f);
    return hba::core::measureLevel(hit, request.sampleRate);
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params p = processor_.currentParams();
    for (std::size_t i = 0; i < kParamCount && i < values.size(); ++i)
        p.set(static_cast<ParamId>(i), values[i]);
    return hitLevel(p);
}

void PluginModel::finishMutation(std::span<float> values) const {
    Params p = processor_.currentParams();
    for (std::size_t i = 0; i < kParamCount && i < values.size(); ++i)
        p.set(static_cast<ParamId>(i), values[i]);
    const double sr = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    const auto align = solveAutoAlign(p, sr);
    const auto put = [&values](ParamId id, float v) { values[static_cast<std::size_t>(id)] = v; };
    put(ParamId::bodyPhase, align.bodyPhaseDeg);
    put(ParamId::shellOffsetMs, align.shellOffsetMs);
    put(ParamId::shellInvert, align.shellInvert ? 1.0f : 0.0f);
    put(ParamId::wireOffsetMs, align.wireOffsetMs);
    put(ParamId::wireInvert, align.wireInvert ? 1.0f : 0.0f);
}

void PluginModel::mutated() {
    std::string name = processor_.presets.currentName();
    if (name.find(" (Mut)") == std::string::npos)
        name += " (Mut)";
    processor_.presets.setCurrentName(name);
    processor_.bouncer.invalidate();
    processor_.triggerAudition(Articulation::main, kShownVelocity);
}

void PluginModel::loadPreset(int index) {
    recordUndoBoundary();
    processor_.presets.load(index);
    readMatrix();
    processor_.bouncer.invalidate();
    processor_.triggerAudition(Articulation::main, kShownVelocity);
}

void PluginModel::stepPreset(int delta) {
    recordUndoBoundary();
    processor_.presets.step(delta);
    readMatrix();
    processor_.bouncer.invalidate();
    processor_.triggerAudition(Articulation::main, kShownVelocity);
}

ModRoute PluginModel::modRoute(int slot) const {
    return slot >= 0 && slot < kModSlotCount ? routes_[static_cast<std::size_t>(slot)] : ModRoute{};
}

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    routes_ = processor_.routes();
    if (routes_[static_cast<std::size_t>(slot)] == route)
        return;
    routes_[static_cast<std::size_t>(slot)] = route;
    processor_.setRoutes(routes_);
}

std::string PluginModel::macroName(int k) const {
    return k >= 0 && k < kMacroCount ? names_[static_cast<std::size_t>(k)] : std::string{};
}

void PluginModel::setMacroName(int k, const std::string& name) {
    if (k < 0 || k >= kMacroCount)
        return;
    auto names = processor_.macroNames();
    if (names[static_cast<std::size_t>(k)] == name)
        return;
    recordUndoBoundary();
    names[static_cast<std::size_t>(k)] = name;
    processor_.setMacroNames(names);
    names_ = names;
}

hba::dsp::Curve PluginModel::modCurve(int index) const { return processor_.curves.get(index); }

void PluginModel::setModCurve(int index, const hba::dsp::Curve& curve) {
    if (index < 0 || index >= kModCurveCount)
        return;
    processor_.curves.set(index, curve);
    processor_.bouncer.invalidate();
}

void PluginModel::startBounce() {
    OneShotRequest req;
    req.params = processor_.currentParams();
    req.routes = processor_.routes();
    req.curves = processor_.modCurves();
    req.articulation = Articulation::main;
    req.velocity = 1.0f;
    req.pitchRatio = 1.0f;
    req.sampleRate = bounceRate(processor_);
    req.oversampling = 8;
    req.normalizePeak = true;
    const std::uint64_t key = bounceKey(req.params, req.routes, req.curves, req.sampleRate);
    if (processor_.bouncer.start(req, juce::String(processor_.presets.currentName()), key))
        bounceSeenKey_ = key;
}

void PluginModel::dragBouncedWav() {
    const auto file = processor_.bouncer.file();
    if (dragSource_ == nullptr || !file.existsAsFile())
        return;
    hba::host::dragExternalFile(file, dragSource_);
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        // Quality and Bypass are session settings, not part of the sound: presets, Undo and A/B leave them alone.
        if (static_cast<ParamId>(i) == ParamId::quality || static_cast<ParamId>(i) == ParamId::bypass)
            continue;
        s.params[i] = params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : kParams[i].def;
    }
    s.routes = processor_.routes();
    s.macroNames = processor_.macroNames();
    s.curves = processor_.modCurves();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || id == ParamId::bypass || params_[i] == nullptr)
            continue;
        params_[i]->setValueNotifyingHost(params_[i]->convertTo0to1(snapshot.params[i]));
    }
    processor_.setRoutes(snapshot.routes);
    processor_.setMacroNames(snapshot.macroNames);
    processor_.setModCurves(snapshot.curves);
    if (!snapshot.presetName.empty())
        processor_.presets.setCurrentName(snapshot.presetName);
    readMatrix();
    applyingSnapshot_ = false;
    processor_.bouncer.invalidate();
}

void PluginModel::recordUndoBoundary() {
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

// A library fingerprint: the preset's hit rendered offline from its onset and measured from its start (a
// one-shot's end is its tail). The key covers everything that changes the sound.
bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const PresetData& preset = all[static_cast<std::size_t>(index)];
    hba::core::Fnv1a h;
    const auto mix = [&h](const void* data, std::size_t size) { h.bytes(data, size); };
    mix(preset.params.values.data(), sizeof(float) * preset.params.values.size());
    const auto mixCurve = [&mix](int count, const auto& points) {
        mix(&count, sizeof count);
        for (int i = 0; i < count; ++i) {
            const auto& pt = points[static_cast<std::size_t>(i)];
            const int segment = static_cast<int>(pt.segment);
            mix(&pt.x, sizeof pt.x);
            mix(&pt.y, sizeof pt.y);
            mix(&pt.tension, sizeof pt.tension);
            mix(&segment, sizeof segment);
        }
    };
    for (const auto& curve : preset.curves)
        mixCurve(std::clamp(curve.count, 0, hba::dsp::kMaxCurvePoints), curve.points);
    for (const auto& r : preset.routes) {
        const int src = static_cast<int>(r.source), dest = static_cast<int>(r.dest);
        mix(&src, sizeof src);
        mix(&dest, sizeof dest);
        mix(&r.amount, sizeof r.amount);
        mixCurve(std::clamp(r.map.count, 0, hba::dsp::kMaxMapPoints), r.map.points);
    }
    key = h.value();
    OneShotRequest request;
    request.params = preset.params;
    request.routes = preset.routes;
    request.curves = preset.curves;
    request.oversampling = 2;
    request.normalizePeak = false;
    job = [request] {
        const auto interleaved = renderOneShot(request);
        std::vector<float> left(interleaved.size() / 2), right(interleaved.size() / 2);
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = interleaved[2 * i];
            right[i] = interleaved[2 * i + 1];
        }
        return hba::kit::measurePrint(left, right, request.sampleRate, hba::kit::PrintFrom::start);
    };
    return true;
}

} // namespace sb
