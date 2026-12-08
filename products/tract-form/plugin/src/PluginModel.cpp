#include "PluginModel.h"

#include <hba/core/hash.h>
#include <hba/host/editor_scale.h>
#include <hba/host/mutate_amount.h>
#include <hba/host/external_file_drag.h>
#include <hba/kit/library.h>

#include "tf/render.h"

namespace tf {

namespace {
std::int64_t nowMs() { return static_cast<std::int64_t>(juce::Time::currentTimeMillis()); }
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    readMatrix();
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        parameters_[i] = processor_.state.getParameter(toJuce(kParams[i].key));
        jassert(parameters_[i] != nullptr);
    }
}

PluginModel::~PluginModel() = default;

float PluginModel::get(ParamId id) const {
    const auto* parameter = parameters_[static_cast<std::size_t>(id)];
    return parameter->convertFrom0to1(parameter->getValue());
}

void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::quality)
        processor_.history.push(captureSnapshot());
    parameters_[static_cast<std::size_t>(id)]->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::quality)
        processor_.history.pushCoalesced(captureSnapshot(), hba::studio::parameterTag(id), nowMs());
    parameters_[static_cast<std::size_t>(id)]->beginChangeGesture();
}

// A second parameter's gesture inside an edit already begun: no undo step of its own.
void PluginModel::beginJoined(ParamId id) { parameters_[static_cast<std::size_t>(id)]->beginChangeGesture(); }

void PluginModel::recordUndoBoundary() {
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
}

void PluginModel::set(ParamId id, float real) {
    auto* parameter = parameters_[static_cast<std::size_t>(id)];
    parameter->setValueNotifyingHost(parameter->convertTo0to1(real));
    processor_.resampler.invalidate();
}

void PluginModel::end(ParamId id) { parameters_[static_cast<std::size_t>(id)]->endChangeGesture(); }

void PluginModel::readMatrix() {
    routes_ = processor_.routes();
    names_ = processor_.macroNames();
}

void PluginModel::refreshVisuals() {
    readMatrix(); // a preset, an undo or the host may have changed them since the last frame
    const auto now = juce::Time::getHighResolutionTicks();
    const double seconds = lastUpdateTicks_ == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds(now - lastUpdateTicks_);
    lastUpdateTicks_ = now;
    processor_.analysis.update(visuals_, static_cast<float>(std::min(seconds, 0.25)));
    if (!processor_.modulation()) { // the engine has not run: everything plays where it is set
        for (std::size_t i = 0; i < kParams.size(); ++i)
            visuals_.mod.effective[i] = parameters_[i]->convertFrom0to1(parameters_[i]->getValue());
    }
}

const ui::Visuals& PluginModel::visuals() { return visuals_; }

Curve PluginModel::modCurve(int mod) const { return processor_.curves.get(mod); }

// The curve editor and the shape shelf begin one undo step, then set the curve as the hand moves.
void PluginModel::beginCurveEdit() { recordUndoBoundary(); }

void PluginModel::setModCurve(int mod, const Curve& curve) {
    if (mod < 0 || mod >= kModCount)
        return;
    processor_.curves.set(mod, curve);
    processor_.resampler.invalidate();
}

ModRoute PluginModel::modRoute(int slot) const {
    return slot >= 0 && slot < kModSlotCount ? routes_[static_cast<std::size_t>(slot)] : ModRoute{};
}

// A matrix edit is one undo step: the boundary is recorded here, then each slot is set.
void PluginModel::beginMatrixEdit() { recordUndoBoundary(); }

void PluginModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    routes_ = processor_.routes();
    if (routes_[static_cast<std::size_t>(slot)] == route)
        return;
    routes_[static_cast<std::size_t>(slot)] = route;
    processor_.setRoutes(routes_);
    processor_.resampler.invalidate();
}

std::string PluginModel::macroName(int k) const {
    return k >= 0 && k < kMacroCount ? names_[static_cast<std::size_t>(k)] : std::string{};
}

// Renaming a macro is one undo step; an unchanged name records none.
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

std::string PluginModel::presetName() const { return processor_.presets.currentName(); }
std::vector<ui::PresetInfo> PluginModel::presets() const {
    std::vector<ui::PresetInfo> result;
    for (const auto& preset : processor_.presets.all()) result.push_back({ preset.name, preset.category });
    return result;
}
bool PluginModel::presetParams(int index, Params& out) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    out = all[static_cast<std::size_t>(index)].params;
    return true;
}

// One bar of C2 through a private engine, measured: bright and dark patches tell apart before loading.
bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const Preset& preset = all[static_cast<std::size_t>(index)];
    hba::core::Fnv1a h;
    const auto mix = [&h](const void* data, std::size_t size) { h.bytes(data, size); };
    mix(preset.params.values.data(), sizeof(float) * preset.params.values.size());
    for (const auto& curve : preset.curves) { // presets can differ only in their drawn curves
        mix(&curve.count, sizeof curve.count);
        for (int i = 0; i < std::clamp(curve.count, 0, kMaxCurvePoints); ++i) {
            const auto& pt = curve.points[static_cast<std::size_t>(i)];
            const int segment = static_cast<int>(pt.segment);
            mix(&pt.x, sizeof pt.x);
            mix(&pt.y, sizeof pt.y);
            mix(&pt.tension, sizeof pt.tension);
            mix(&segment, sizeof segment);
        }
    }
    for (const auto& r : preset.routes) {
        const int src = static_cast<int>(r.source), dest = static_cast<int>(r.dest), via = static_cast<int>(r.via);
        mix(&src, sizeof src);
        mix(&dest, sizeof dest);
        mix(&via, sizeof via);
        mix(&r.amount, sizeof r.amount);
        mix(&r.map.count, sizeof r.map.count); // a response changes the sound, so the print too
        for (int i = 0; i < std::clamp(r.map.count, 0, kMaxMapPoints); ++i) {
            const auto& pt = r.map.points[static_cast<std::size_t>(i)];
            const int segment = static_cast<int>(pt.segment);
            mix(&pt.x, sizeof pt.x);
            mix(&pt.y, sizeof pt.y);
            mix(&pt.tension, sizeof pt.tension);
            mix(&segment, sizeof segment);
        }
    }
    key = h.value();
    RenderRequest request;
    request.params = preset.params;
    request.routes = preset.routes;
    request.curves = preset.curves;
    request.note = 36;
    request.bars = 1.0;
    request.oversampling = 2;
    request.tailSeconds = 0.0;
    job = [request] {
        const auto interleaved = renderOffline(request);
        std::vector<float> left(interleaved.size() / 2), right(interleaved.size() / 2);
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = interleaved[2 * i];
            right[i] = interleaved[2 * i + 1];
        }
        return hba::kit::measurePrint(left, right, request.sampleRate);
    };
    return true;
}

void PluginModel::loadPreset(int index) {
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
    processor_.presets.load(index);
    processor_.resampler.invalidate();
    readMatrix();
}
void PluginModel::stepPreset(int delta) {
    if (!applyingSnapshot_)
        processor_.history.push(captureSnapshot());
    processor_.presets.step(delta);
    processor_.resampler.invalidate();
    readMatrix();
}

void PluginModel::savePreset() {
    saveDialog_.open(
        processor_.presets.currentName(),
        [this](const std::string& name, bool replace) { return processor_.presets.save(name, replace); }, dragSource_);
}

ui::ResampleState PluginModel::resampleState() const { return processor_.resampler.state(); }

void PluginModel::resample() {
    const auto performance = processor_.lastPerformance();
    RenderRequest request;
    request.params = processor_.currentParams();
    request.curves = processor_.curves.all();
    request.routes = processor_.routes();
    request.note = performance.note;
    request.bpm = performance.bpm;
    request.sampleRate = processor_.getSampleRate() > 0.0 ? processor_.getSampleRate() : 48000.0;
    processor_.resampler.start(request, toJuce(processor_.presets.currentName()));
}

// A real file URL on the pasteboard, which is what hosts accept as a sample.
void PluginModel::dragResampledFile() {
    const auto file = processor_.resampler.file();
    if (dragSource_ == nullptr || !file.existsAsFile()) return;
    hba::host::dragExternalFile(file, dragSource_);
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (static_cast<ParamId>(i) == ParamId::quality)
            continue;
        s.params[i] = parameters_[i]->convertFrom0to1(parameters_[i]->getValue());
    }
    s.curves = processor_.curves.all();
    s.routes = processor_.routes();
    s.macroNames = processor_.macroNames();
    s.presetName = processor_.presets.currentName();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        if (static_cast<ParamId>(i) == ParamId::quality)
            continue;
        parameters_[i]->setValueNotifyingHost(parameters_[i]->convertTo0to1(snapshot.params[i]));
    }
    processor_.curves.setAll(snapshot.curves);
    processor_.setRoutes(snapshot.routes);
    processor_.setMacroNames(snapshot.macroNames);
    if (!snapshot.presetName.empty())
        processor_.presets.setCurrentName(snapshot.presetName);
    processor_.resampler.invalidate();
    readMatrix();
    applyingSnapshot_ = false;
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

float PluginModel::mutateAmount() const { return hba::host::sessionMutateAmount(hba::host::sessionTree(processor_)); }

void PluginModel::setMutateAmount(float amount) {
    hba::host::setSessionMutateAmount(hba::host::sessionTree(processor_), amount);
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params p = processor_.currentParams();
    for (std::size_t i = 0; i < kParamCount && i < values.size(); ++i)
        p[static_cast<ParamId>(i)] = values[i];
    return noteLevel(p);
}

hba::core::Level PluginModel::noteLevel(const Params& params) const {
    RenderRequest request;
    request.params = params;
    request.routes = processor_.routes();
    request.curves = processor_.curves.all();
    request.bars = 0.5;
    request.tailSeconds = 0.0;
    request.sampleRate = processor_.getSampleRate() > 8000.0 ? processor_.getSampleRate() : 48000.0;
    request.oversampling = 2;
    return hba::core::measureLevel(renderOffline(request), request.sampleRate);
}
}
