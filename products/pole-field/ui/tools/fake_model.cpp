// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"

#include "../../tools/test_signal.h"

#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace pf::ui {

namespace {
constexpr double kRate = 48000.0;
constexpr int kFrame = 800; // a 60 Hz frame of audio
constexpr double kBpm = 172.0;
constexpr int kNote = 41; // F2, held while playing

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

float toDb(float peak) { return peak > 1.0e-6f ? 20.0f * std::log10(peak) : -100.0f; }
} // namespace

FakeModel::FakeModel()
    : engine_(std::make_unique<Engine>()), material_(tools::testSignal(tools::Source::mix, 8 * 48000, kRate, kBpm)),
      left_(kFrame), right_(kFrame) {
    engine_->prepare(kRate, kFrame, 4);
    // What the processor keeps: an on-render step in the session, and a steady CPU figure.
    renderQuality = [this] { return renderStep_; };
    setRenderQuality = [this](int step) { renderStep_ = step; };
    cpuLoad = [] { return 0.064f; };
    refreshVisuals();
}

void FakeModel::refreshVisuals() {
    engine_->setModCurves(curves_);
    engine_->setRoutes(routes_);
    engine_->setImprint(imprint_);
    const std::size_t frames = material_.size() / 2;
    for (int i = 0; i < kFrame; ++i) {
        const std::size_t at = (cursor_ + static_cast<std::size_t>(i)) % frames;
        left_[static_cast<std::size_t>(i)] = playing_ ? material_[at * 2] : 0.0f;
        right_[static_cast<std::size_t>(i)] = playing_ ? material_[at * 2 + 1] : 0.0f;
    }
    if (playing_) {
        cursor_ = (cursor_ + kFrame) % frames;
        recent_.insert(recent_.end(), left_.begin(), left_.end());
        if (recent_.size() > 32768)
            recent_.erase(recent_.begin(), recent_.end() - 32768);
    }
    const Transport transport{kBpm, ppq_, true};
    engine_->process(params_, transport, left_.data(), right_.data(), kFrame);
    ppq_ += kBpm / 60.0 * kFrame / kRate;
    visuals_.engine = engine_->telemetry();
    const auto& e = visuals_.engine;
    visuals_.peakDbLeft = toDb(e.outPeakL);
    visuals_.peakDbRight = toDb(e.outPeakR);
    visuals_.inPeakDbLeft = toDb(e.inPeakL);
    visuals_.inPeakDbRight = toDb(e.inPeakR);
    visuals_.gainReductionDb = e.gainReductionDb;
    visuals_.latencySamples = engine_->latencySamples();
    std::rotate(visuals_.envHistory.begin(), visuals_.envHistory.begin() + 1, visuals_.envHistory.end());
    visuals_.envHistory.back() = e.envLevel;
    // A stand-in spectrum: the material's level spread over the bands (the plugin measures the real one).
    const float level = std::max(e.inPeakL, e.inPeakR);
    for (int b = 0; b < Visuals::kSpectrumBands; ++b) {
        const float t = static_cast<float>(b) / static_cast<float>(Visuals::kSpectrumBands - 1);
        visuals_.inputSpectrumDb[static_cast<std::size_t>(b)] = toDb(level) - 12.0f - 30.0f * t;
        visuals_.spectrumDb[static_cast<std::size_t>(b)] = toDb(std::max(e.outPeakL, e.outPeakR)) - 12.0f - 30.0f * t;
    }
    invalidateRest();
}

void FakeModel::play(bool on) {
    if (on == playing_)
        return;
    playing_ = on;
    if (on)
        engine_->noteOn(kNote);
    else
        engine_->noteOff(kNote);
}

bool FakeModel::captureLiveImprint(int slot) {
    if (recent_.size() < 4096)
        return false;
    imprint_.setSlot(slot, imprintFromAudio(recent_, kRate));
    labels_[static_cast<std::size_t>(std::clamp(slot, 0, kNumImprintSlots - 1))] =
        "Live " + std::string(1, static_cast<char>('A' + slot));
    set(ParamId::cube, static_cast<float>(kNumCubes - 1));
    return true;
}

bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    const Preset preset = bank_[static_cast<std::size_t>(index)];
    key = std::hash<std::string>{}(preset.name) ^ static_cast<std::uint64_t>(index);
    job = [preset] { // half a second of the test material, as the plugin measures it
        constexpr int kBlock = 256, kBlocks = 94;
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, kBlock, 2);
        engine->setRoutes(preset.routes);
        engine->setModCurves(preset.curves);
        engine->setImprint(preset.imprint);
        auto audio = tools::testSignal(tools::Source::mix, kBlock * kBlocks, kRate, kBpm);
        std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size());
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = audio[i * 2];
            right[i] = audio[i * 2 + 1];
        }
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->process(preset.params, Transport{kBpm, ppq, true}, left.data() + at, right.data() + at, kBlock);
            ppq += kBpm / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(left, right, kRate);
    };
    return true;
}

std::vector<PresetInfo> FakeModel::presets() const {
    std::vector<PresetInfo> out;
    for (const auto& p : bank_)
        out.push_back({p.name, p.category});
    return out;
}

void FakeModel::load(const Preset& preset) {
    params_ = preset.params;
    routes_ = preset.routes;
    names_ = preset.macroNames;
    curves_ = preset.curves;
    imprint_ = preset.imprint;
    for (int s = 0; s < kNumImprintSlots; ++s)
        labels_[static_cast<std::size_t>(s)] = preset.name + " " + std::string(1, static_cast<char>('A' + s));
    name_ = preset.name;
}

bool FakeModel::loadFile(const std::string& path) {
    const auto parsed = parsePreset(readFile(path));
    if (!parsed)
        return false;
    load(*parsed);
    for (int i = 0; i < 3; ++i)
        refreshVisuals();
    return true;
}

void FakeModel::loadBank(const std::string& presetPath) {
    bank_.clear();
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(presetPath).parent_path()))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    for (const auto& file : files)
        if (auto parsed = parsePreset(readFile(file.string())))
            bank_.push_back(std::move(*parsed));
}

void FakeModel::loadPreset(int index) {
    if (index >= 0 && index < static_cast<int>(bank_.size()))
        load(bank_[static_cast<std::size_t>(index)]);
}

void FakeModel::stepPreset(int delta) {
    if (bank_.empty())
        return;
    int at = 0;
    for (std::size_t i = 0; i < bank_.size(); ++i)
        if (bank_[i].name == name_)
            at = static_cast<int>(i);
    loadPreset((at + delta + static_cast<int>(bank_.size())) % static_cast<int>(bank_.size()));
}

} // namespace pf::ui
