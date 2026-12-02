// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"

#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace pv::ui {

namespace {
constexpr double kRate = 48000.0;
constexpr int kFrame = 800; // a 60 Hz frame of audio
constexpr double kBpm = 172.0;

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}
} // namespace

FakeModel::FakeModel() : engine_(std::make_unique<Engine>()), silence_(kFrame, 0.0f), left_(kFrame), right_(kFrame) {
    engine_->prepare(kRate, kFrame, 2);
    refreshVisuals();
}

void FakeModel::refreshVisuals() {
    Params p = params_;
    p.set(ParamId::demo, playing_ ? 1.0f : 0.0f);
    engine_->setParams(p);
    engine_->setChords(chords_);
    engine_->setCurves(curves_);
    engine_->setRoutes(routes_);
    engine_->setTransport({kBpm, ppq_, true});
    engine_->process(silence_.data(), silence_.data(), nullptr, nullptr, left_.data(), right_.data(), kFrame);
    ppq_ += kBpm / 60.0 * kFrame / kRate;
    visuals_ = engine_->telemetry();
    invalidateRest();
}

void FakeModel::play(bool on, bool chord) {
    playing_ = on;
    if (chord && !chord_) {
        for (int n : {53, 57, 60, 64})
            engine_->noteOn(n, 0.9f);
        chord_ = true;
    } else if (!on && chord_) {
        engine_->allNotesOff();
        chord_ = false;
    }
}

bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    const PresetData preset = bank_[static_cast<std::size_t>(index)];
    key = std::hash<std::string>{}(preset.name) ^ static_cast<std::uint64_t>(index);
    job = [preset] { // two seconds of the demo loop, as the plugin measures it
        constexpr int kBlock = 256, kBlocks = 375;
        auto engine = std::make_unique<Engine>();
        Params p = preset.params;
        p.set(ParamId::demo, 1.0f);
        engine->setParams(p);
        engine->prepare(kRate, kBlock, 1);
        engine->setRoutes(preset.routes);
        engine->setCurves(preset.curves);
        engine->setChords(preset.chords);
        std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size()), in(kBlock, 0.0f);
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->setTransport({kBpm, ppq, true});
            engine->process(in.data(), in.data(), nullptr, nullptr, left.data() + at, right.data() + at, kBlock);
            ppq += kBpm / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(left, right, kRate);
    };
    return true;
}

std::vector<PresetEntry> FakeModel::presets() const {
    std::vector<PresetEntry> out;
    for (const auto& p : bank_)
        out.push_back({p.name, p.category});
    return out;
}

void FakeModel::load(const PresetData& preset) {
    params_ = preset.params;
    routes_ = preset.routes;
    names_ = preset.macroNames;
    curves_ = preset.curves;
    chords_ = preset.chords;
    name_ = preset.name;
}

bool FakeModel::loadFile(const std::string& path) {
    const auto parsed = parsePresetJson(readFile(path));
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
        if (auto parsed = parsePresetJson(readFile(file.string())))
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

} // namespace pv::ui
