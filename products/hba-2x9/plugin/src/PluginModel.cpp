// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "vl/renamed.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace vl {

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

namespace {
// Quality and Touch Play are player settings, not in the snapshot, so a step for either would undo nothing and clear
// redo.
bool inHistory(ParamId id) { return id != ParamId::quality && id != ParamId::touchPlay && id != ParamId::refPitch; }
} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, inHistory, kRenamedFavourites) {}

PluginModel::~PluginModel() { processor_.setTouchPlay(false, 48, 0); }

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= std::ssize(all))
        return false;
    ui::printPreset(all[static_cast<std::size_t>(index)], key, job);
    return true;
}

PluginModel::Snapshot PluginModel::captureSnapshot() const {
    auto s = StudioPluginModel::captureSnapshot();
    s.modMatrix = processor_.modMatrix();
    return s;
}

void PluginModel::applySnapshot(const Snapshot& snapshot) {
    StudioPluginModel::applySnapshot(snapshot);
    if (!(processor_.modMatrix() == snapshot.modMatrix))
        processor_.setModMatrix(snapshot.modMatrix);
}

// The import switches oscillator 1 to the User WAV bank (and to Wavetable from a mode without tables): one undo step
// takes both back. The table itself is not in the snapshot: like a preset load, Undo leaves it in the User WAV bank.
bool PluginModel::importUserWav(const juce::File& file) {
    const auto before = captureSnapshot();
    std::string error;
    if (!processor_.importUserWavFile(file, &error)) {
        tell("Audio file not loaded", juce::String::fromUTF8(error.c_str()));
        return false;
    }
    if (!applyingSnapshot_ && !(captureSnapshot() == before))
        processor_.history.push(before);
    return true;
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
    if (const auto& wav = processor_.userWav(); !wav.samples.empty())
        engine->loadUserWavetable(wav.samples.data(), wav.samples.size(), wav.cycles);
    engine->setCustomLfoCurves(processor_.curves.all());
    engine->setModMatrix(processor_.playedRoutes());
    engine->setPlayMode(static_cast<PlayMode>(params.choice(ParamId::playMode)));
    engine->setTuning(processor_.tuning.currentTable(static_cast<double>(params[ParamId::refPitch])));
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
        p[static_cast<ParamId>(i)] = clampValue(kParams[i], values[i]);
    return noteLevel(p);
}

} // namespace vl
