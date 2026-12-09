// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"
#include "vl/renamed.h"

#include <hba/host/editor_scale.h>
#include <hba/host/mutate_amount.h>
#include <hba/host/user_library.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace vl {

namespace {
// Shared by every instance and every session: ~/Music/Human Being Audio/Valence/.
const hba::host::UserLibrary& library() {
    static const hba::host::UserLibrary lib("Valence");
    return lib;
}
} // namespace

void PluginModel::setMacroName(int k, const std::string& name) {
    if (k < 0 || k >= kMacroCount)
        return;
    auto names = processor_.macroNames();
    if (names[static_cast<std::size_t>(k)] == name)
        return;
    recordUndoBoundary();
    names[static_cast<std::size_t>(k)] = name;
    processor_.setMacroNames(names);
}

std::vector<std::string> PluginModel::favourites() const { return library().favourites(kRenamedFavourites, presets()); }
bool PluginModel::setFavourites(const std::vector<std::string>& names) { return library().setFavourites(names); }
std::vector<hba::kit::Shape> PluginModel::userShapes() const { return library().shapes(); }
bool PluginModel::setUserShapes(const std::vector<hba::kit::Shape>& shapes) { return library().setShapes(shapes); }
hba::kit::ShapeLibrary PluginModel::shapeLibrary() const { return library().shapeLibrary(); }
bool PluginModel::setShapeLibrary(const hba::kit::ShapeLibrary& lib) { return library().setShapeLibrary(lib); }

PluginModel::PluginModel(PluginProcessor& processor) : processor_(processor) {
    for (std::size_t i = 0; i < kParamCount; ++i)
        params_[i] = processor_.state.getParameter(std::string(kParams[i].key));
}

PluginModel::~PluginModel() = default;

float PluginModel::get(ParamId id) const {
    const auto idx = static_cast<std::size_t>(id);
    if (params_[idx] == nullptr)
        return kParams[idx].def;
    return params_[idx]->convertFrom0to1(params_[idx]->getValue());
}

// Quality is not in the snapshot, so a step for it would undo nothing and clear redo.
void PluginModel::begin(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::quality)
        recordUndoBoundary();
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginNudge(ParamId id) {
    if (!applyingSnapshot_ && id != ParamId::quality) {
        processor_.history.pushCoalesced(captureSnapshot(), hba::studio::parameterTag(id),
                                         static_cast<std::int64_t>(juce::Time::currentTimeMillis()));
    }
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::beginPair(ParamId a, ParamId b) {
    if (!applyingSnapshot_)
        recordUndoBoundary();
    if (auto* pa = params_[static_cast<std::size_t>(a)])
        pa->beginChangeGesture();
    if (auto* pb = params_[static_cast<std::size_t>(b)])
        pb->beginChangeGesture();
}

void PluginModel::beginJoined(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->beginChangeGesture();
}

void PluginModel::set(ParamId id, float real) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->setValueNotifyingHost(p->convertTo0to1(clampToRange(spec(id), real)));
}

void PluginModel::end(ParamId id) {
    if (auto* p = params_[static_cast<std::size_t>(id)])
        p->endChangeGesture();
}

void PluginModel::endPair(ParamId a, ParamId b) {
    end(a);
    end(b);
}

void PluginModel::loadPreset(int index) {
    recordUndoBoundary();
    processor_.presets.load(index);
}

void PluginModel::stepPreset(int delta) {
    recordUndoBoundary();
    processor_.presets.step(delta);
}

void PluginModel::savePreset() {
    const auto current = processor_.presets.currentName();
    saveDialog_.open(current.empty() ? std::string("Custom Valence") : current,
                     [this](const std::string& name, bool replace) { return processor_.presets.save(name, replace); });
}

// The import switches oscillator 1 to the User WAV bank (and to Wavetable from a mode without tables): one undo step
// takes both back. The table itself is not in the snapshot: like a preset load, Undo leaves it in the User WAV bank.
bool PluginModel::importUserWav(const juce::File& file) {
    const auto before = captureSnapshot();
    if (!processor_.importUserWavFile(file))
        return false;
    if (!applyingSnapshot_ && !(captureSnapshot() == before))
        processor_.history.push(before);
    return true;
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    Snapshot s;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality)
            continue;
        s.params[i] = params_[i] != nullptr ? params_[i]->convertFrom0to1(params_[i]->getValue()) : kParams[i].def;
    }
    s.curves = processor_.curves.all();
    s.modMatrix = processor_.modMatrix();
    s.presetName = processor_.presets.currentName();
    s.macroNames = processor_.macroNames();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    applyingSnapshot_ = true;
    for (std::size_t i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (id == ParamId::quality || params_[i] == nullptr)
            continue;
        params_[i]->setValueNotifyingHost(params_[i]->convertTo0to1(snapshot.params[i]));
    }
    processor_.curves.setAll(snapshot.curves);
    processor_.setModMatrix(snapshot.modMatrix);
    if (processor_.presets.currentName() != snapshot.presetName)
        processor_.presets.setCurrentName(snapshot.presetName);
    processor_.setMacroNames(snapshot.macroNames);
    applyingSnapshot_ = false;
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

float PluginModel::mutateAmount() const { return hba::host::sessionMutateAmount(hba::host::sessionTree(processor_)); }

void PluginModel::setMutateAmount(float amount) {
    hba::host::setSessionMutateAmount(hba::host::sessionTree(processor_), amount);
}

hba::core::Level PluginModel::noteLevel(const Params& params) const {
    // The note's attack and the start of its sustain; its release is a tail that a level jump is not heard in.
    constexpr int kNote = 48;
    constexpr double kSeconds = 0.6;
    constexpr int kBlock = 256;
    const double rate = processor_.engine().sampleRate() > 8000.0 ? processor_.engine().sampleRate() : 48000.0;
    const auto quality = static_cast<std::size_t>(
        std::clamp(params.choice(ParamId::quality), 0, static_cast<int>(kQualityFactors.size()) - 1));
    auto engine = std::make_unique<Engine>();
    engine->prepare(rate, kBlock, kQualityFactors[quality]);
    if (const auto& wav = processor_.userWavPcm(); !wav.empty())
        engine->loadUserWavetable(wav.data(), wav.size());
    engine->setCustomLfoCurves(processor_.curves.all());
    engine->setModMatrix(processor_.modMatrix());
    engine->setPlayMode(static_cast<PlayMode>(params.choice(ParamId::playMode)));
    engine->noteOn(kNote, 0.88f);
    const auto frames = static_cast<std::size_t>(std::lround(kSeconds * rate));
    std::vector<float> left(frames), right(frames);
    Transport transport{};
    transport.bpm = 120.0;
    for (std::size_t at = 0; at < frames; at += kBlock) {
        const int n = static_cast<int>(std::min<std::size_t>(kBlock, frames - at));
        engine->process(params, transport, left.data() + at, right.data() + at, n);
        transport.ppq += transport.bpm / 60.0 / rate * n;
    }
    return hba::core::measureLevel(left, right, rate);
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params p = processor_.currentParams();
    for (std::size_t i = 0; i < kParamCount && i < values.size(); ++i)
        p[static_cast<ParamId>(i)] = clampToRange(kParams[i], values[i]);
    return noteLevel(p);
}

} // namespace vl
