// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/host/external_file_drag.h>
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
// does), the routes, the curves, the rate and where the mod wheel plays.
std::uint64_t bounceKey(const Params& params, const ModRoutes& routes, const ModCurves& curves, double rate,
                        const hba::core::MidiLearn& learned) {
    hba::core::Fnv1a h;
    h.add(anatomyKey(params, routes, curves, rate));
    h.add(learned.macroWheel());
    h.add(learned.patchWheel());
    return h.value();
}

// Quality and Bypass are session settings, not part of the sound: presets, Undo and A/B leave them alone.
bool inHistory(ParamId id) { return id != ParamId::quality && id != ParamId::bypass; }
} // namespace

PluginModel::PluginModel(PluginProcessor& processor)
    : StudioPluginModel(processor, inHistory, kRenamedFavourites),
      // Rest at least as long as a render took (and 30 ms) before the next: a drag or a host automating a parameter
      // asks for a new picture every frame, and the render's threads must not take the machine from the host's
      // audio for as long as that lasts.
      anatomies_([](const AnatomyRequest& r) { return renderAnatomy(r.params, r.routes, r.curves, r.sampleRate); },
                 std::chrono::milliseconds(30)) {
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
    request.routes = processor_.playedRoutes();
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
    const std::uint64_t now = bounceKey(processor_.currentParams(), processor_.playedRoutes(), processor_.modCurves(),
                                        bounceRate(processor_), processor_.midiLearn().table());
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
        if (!inHistory(id) || params_[i] == nullptr)
            continue;
        const float target = params_[i]->convertTo0to1(clampValue(spec(id), next.real(id)));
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

// The best alignment for `params` as the matrix, the curves and the wheel play them now.
AlignResult PluginModel::alignmentOf(Params params) const {
    const float wheel = processor_.midiLearn().exportWheel(params[ParamId::macro1]);
    return solveAutoAlign(params, processor_.playedRoutes(), processor_.modCurves(), wheel, bounceRate(processor_));
}

void PluginModel::runAutoAlign() {
    const AlignResult res = alignmentOf(processor_.currentParams());
    Params next = processor_.currentParams();
    next.set(ParamId::bodyPhase, res.bodyPhaseDeg);
    next.set(ParamId::shellOffsetMs, res.shellOffsetMs);
    next.set(ParamId::shellInvert, res.shellInvert ? 1.0f : 0.0f);
    next.set(ParamId::wireOffsetMs, res.wireOffsetMs);
    next.set(ParamId::wireInvert, res.wireInvert ? 1.0f : 0.0f);
    applyParamsBatch(next, {}, false);
    dropIfUnchanged(); // already aligned: no empty undo step
}

void PluginModel::loadArchetype(ui::Archetype kind) {
    auto recipe = makeArchetypeRecipe(kind);
    const auto align = solveAutoAlign(recipe.params, defaultRoutes(), defaultModCurves(), 0.0f, bounceRate(processor_));
    recipe.params.set(ParamId::bodyPhase, align.bodyPhaseDeg);
    recipe.params.set(ParamId::shellOffsetMs, align.shellOffsetMs);
    recipe.params.set(ParamId::shellInvert, align.shellInvert ? 1.0f : 0.0f);
    recipe.params.set(ParamId::wireOffsetMs, align.wireOffsetMs);
    recipe.params.set(ParamId::wireInvert, align.wireInvert ? 1.0f : 0.0f);
    applyParamsBatch(recipe.params, std::string(recipe.name), true);
}

hba::core::Level PluginModel::hitLevel(const Params& params) const {
    // The same span before and after, so a longer tail reads as more energy rather than a lower average.
    constexpr double kSeconds = 1.5;
    OneShotRequest request;
    request.params = params;
    request.routes = processor_.playedRoutes();
    request.curves = processor_.modCurves();
    request.wheel = processor_.midiLearn().exportWheel(request.params[ParamId::macro1]);
    request.velocity = kShownVelocity;
    request.sampleRate = bounceRate(processor_);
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
    const auto align = alignmentOf(p);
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

void PluginModel::setModCurve(int index, const hba::dsp::Curve& curve) {
    StudioPluginModel::setModCurve(index, curve);
    processor_.bouncer.invalidate();
}

void PluginModel::loadPreset(int index) {
    StudioPluginModel::loadPreset(index);
    processor_.triggerAudition(Articulation::main, kShownVelocity);
}

void PluginModel::stepPreset(int delta) {
    StudioPluginModel::stepPreset(delta);
    processor_.triggerAudition(Articulation::main, kShownVelocity);
}

void PluginModel::startBounce() {
    OneShotRequest req;
    req.params = processor_.currentParams();
    req.routes = processor_.playedRoutes();
    req.curves = processor_.modCurves();
    req.articulation = Articulation::main;
    req.velocity = 1.0f;
    req.pitchRatio = 1.0f;
    req.sampleRate = bounceRate(processor_);
    req.oversampling = 8;
    req.normalizePeak = true;
    const std::uint64_t key =
        bounceKey(req.params, req.routes, req.curves, req.sampleRate, processor_.midiLearn().table());
    req.wheel = processor_.midiLearn().exportWheel(req.params[ParamId::macro1]);
    if (processor_.bouncer.start(req, juce::String(processor_.presets.currentName()), key))
        bounceSeenKey_ = key;
}

void PluginModel::dragBouncedWav() {
    if (bounceState() != ui::BounceState::ready)
        return;
    const auto file = processor_.bouncer.file();
    if (!file.existsAsFile())
        startBounce();
    else if (dragSource_ != nullptr)
        hba::host::dragExternalFile(file, dragSource_);
}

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
        const int src = static_cast<int>(r.source), dest = static_cast<int>(r.dest), via = static_cast<int>(r.via);
        mix(&src, sizeof src);
        mix(&dest, sizeof dest);
        mix(&via, sizeof via);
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
