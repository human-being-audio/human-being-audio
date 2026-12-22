// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"

#include <hba/core/preset_order.h>

#include "../src/pictures.h"

#include <hba/core/hash.h>
#include <hba/dsp/gain.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <tuple>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace cn::ui {

namespace {
constexpr double kSr = 48000.0;
constexpr double kBpm = 128.0;
constexpr int kBlock = 800; // 60 fps

std::string readText(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in)
        return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
} // namespace

FakeModel::FakeModel() : engine_(std::make_unique<Engine>()) {
    mpe = [this] { return mpe_; };
    setMpe = [this](bool on) { mpe_ = on; };
    engine_->prepare(kSr, kBlock);
    engine_->setRoutes(routes_);
    engine_->setModCurves(curves_);
    visuals_.spectrumDb.fill(-96.0f);
    visuals_.latencySamples = engine_->latencySamples();

    // Two bars of Resolvent's own chord loop, the material its stage shows moving.
    Engine::renderAuditionStem(AuditionLoop::pad, kSr, kBpm, static_cast<int>(8.0 * 60.0 / kBpm * kSr), left_, right_);
    bank_.push_back(Preset{});
}

void FakeModel::refreshVisuals() {
    engine_->setRoutes(routes_);
    engine_->setModCurves(curves_);
    std::array<float, kBlock> bufL{}, bufR{};
    if (playing_) {
        for (int i = 0; i < kBlock; ++i) {
            const std::size_t idx = (cursor_ + static_cast<std::size_t>(i)) % left_.size();
            bufL[static_cast<std::size_t>(i)] = left_[idx];
            bufR[static_cast<std::size_t>(i)] = right_[idx];
        }
        cursor_ = (cursor_ + static_cast<std::size_t>(kBlock)) % left_.size();
    }
    float inPkL = 0.0f, inPkR = 0.0f;
    for (int i = 0; i < kBlock; ++i) {
        inPkL = std::max(inPkL, std::abs(bufL[static_cast<std::size_t>(i)]));
        inPkR = std::max(inPkR, std::abs(bufR[static_cast<std::size_t>(i)]));
    }

    const Transport tr{kBpm, ppq_, playing_};
    engine_->process(params_, tr, bufL.data(), bufR.data(), kBlock);
    ppq_ += static_cast<double>(kBlock) / kSr * kBpm / 60.0;

    float outPkL = 0.0f, outPkR = 0.0f;
    for (int i = 0; i < kBlock; ++i) {
        outPkL = std::max(outPkL, std::abs(bufL[static_cast<std::size_t>(i)]));
        outPkR = std::max(outPkR, std::abs(bufR[static_cast<std::size_t>(i)]));
    }

    visuals_.engine = engine_->telemetry();
    // The plug-in measures the output's spectrum on its own; here the engine's, read on the analyser's bands.
    for (int b = 0; b < Visuals::kSpectrumBands; ++b) {
        const float hz = kAnalysisLowHz * std::pow(kAnalysisHighHz / kAnalysisLowHz,
                                                   (static_cast<float>(b) + 0.5f) / Visuals::kSpectrumBands);
        visuals_.spectrumDb[static_cast<std::size_t>(b)] = binsAt(visuals_.engine.spectrumOut, hz);
    }
    visuals_.inPeakDbLeft = static_cast<float>(hba::dsp::gainToDb(std::max(1.0e-5, static_cast<double>(inPkL))));
    visuals_.inPeakDbRight = static_cast<float>(hba::dsp::gainToDb(std::max(1.0e-5, static_cast<double>(inPkR))));
    visuals_.peakDbLeft = static_cast<float>(hba::dsp::gainToDb(std::max(1.0e-5, static_cast<double>(outPkL))));
    visuals_.peakDbRight = static_cast<float>(hba::dsp::gainToDb(std::max(1.0e-5, static_cast<double>(outPkR))));
    visuals_.gainReductionDb = visuals_.engine.gainReductionDb;
    visuals_.latencySamples = engine_->latencySamples();
}

void FakeModel::play(bool on) {
    playing_ = on;
    if (!on)
        engine_->allNotesOff();
}

void FakeModel::load(const Preset& preset) {
    params_ = preset.params;
    routes_ = preset.routes;
    names_ = preset.macroNames;
    curves_ = preset.curves;
    name_ = preset.name;
    engine_->setRoutes(routes_);
    engine_->setModCurves(curves_);
    invalidateRest();
}

bool FakeModel::loadFile(const std::string& path) {
    const std::string text = readText(path);
    if (text.empty())
        return false;
    const auto preset = parsePreset(text);
    if (!preset)
        return false;
    load(*preset);
    return true;
}

void FakeModel::loadBank(const std::string& presetPath) {
    bank_ = hba::core::snapshotBank<hba::core::InitFirst>(presetPath, parsePreset);
    if (bank_.empty())
        bank_.push_back(Preset{});
    factoryCount_ = static_cast<int>(bank_.size());
}

void FakeModel::setUserPresets(const std::vector<Preset>& presets) {
    selected_ = -1;
    bank_.resize(static_cast<std::size_t>(factoryCount_));
    bank_.insert(bank_.end(), presets.begin(), presets.end());
}

std::vector<PresetInfo> FakeModel::presets() const {
    std::vector<PresetInfo> out;
    out.reserve(bank_.size());
    for (const auto& p : bank_)
        out.push_back({p.name, p.category});
    return out;
}

void FakeModel::loadPreset(int index) {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return;
    load(bank_[static_cast<std::size_t>(index)]);
    selected_ = index;
}

void FakeModel::stepPreset(int delta) { loadPreset(hba::core::stepPresetIndex(bank_, name_, delta)); }

bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    const Preset p = bank_[static_cast<std::size_t>(index)];
    hba::core::Fnv1a h;
    for (float v : p.params.values)
        h.add(v);
    key = h.value();
    job = [p]() {
        std::vector<float> left, right;
        renderPrint(p.params, p.routes, p.curves, left, right);
        return hba::kit::measurePrint(left, right, kPrintRate);
    };
    return true;
}

} // namespace cn::ui
