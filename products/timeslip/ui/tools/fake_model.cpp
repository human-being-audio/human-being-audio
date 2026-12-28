// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"

#include "tl/ui/preset_print.h"

#include <hba/core/preset_order.h>
#include <hba/core/test_signals.h>
#include <hba/host/stereo_analysis.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace tl::ui {

namespace {
constexpr double kRate = 48000.0;
constexpr int kFrame = 800;
constexpr double kBpm = 128.0;

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

float toDb(float peak) { return peak > 1.0e-6f ? 20.0f * std::log10(peak) : -100.0f; }
} // namespace

struct FakeModel::Analyzer : hba::host::StereoAnalyzerBase<2, 8192, 4096, 12, Visuals::kSpectrumBands> {};

FakeModel::~FakeModel() = default;

FakeModel::FakeModel()
    : engine_(std::make_unique<Engine>()),
      material_(hba::core::testSignal(hba::core::TestSource::mix, 4 * 48000, kRate, kBpm)), left_(kFrame),
      right_(kFrame) {
    prime();
}

void FakeModel::prime() {
    const int factor = kQualityFactors[static_cast<std::size_t>(params_.choice(ParamId::quality))];
    analyzer_ = std::make_unique<Analyzer>();
    engine_->prepare(kRate, factor);
    engine_->setModCurves(curves_);
    engine_->setRoutes(routes_);
    engine_->setSlots(slots_);
    // Warm up 1 bar so the live waveform backdrop is populated on load, then settle idle.
    const int primeFrames = static_cast<int>(std::lround(4.0 * 60.0 / kBpm * kRate));
    std::vector<float> pL(static_cast<std::size_t>(primeFrames)), pR(static_cast<std::size_t>(primeFrames));
    const std::size_t frames = material_.size() / 2;
    for (int i = 0; i < primeFrames; ++i) {
        pL[static_cast<std::size_t>(i)] = material_[(static_cast<std::size_t>(i) % frames) * 2];
        pR[static_cast<std::size_t>(i)] = material_[(static_cast<std::size_t>(i) % frames) * 2 + 1];
    }
    const double qps = kBpm / (60.0 * kRate);
    for (int off = 0; off < primeFrames; off += kFrame) {
        const int n = std::min(kFrame, primeFrames - off);
        engine_->process(params_, {kBpm, qps * static_cast<double>(off), true}, pL.data() + off, pR.data() + off, n);
    }
    ppq_ = qps * static_cast<double>(primeFrames);
    cursor_ = static_cast<std::size_t>(primeFrames) % frames;
    refreshVisuals();
}

void FakeModel::refreshVisuals() {
    engine_->setModCurves(curves_);
    engine_->setRoutes(routes_);
    engine_->setSlots(slots_);
    const std::size_t frames = material_.size() / 2;
    for (int i = 0; i < kFrame; ++i) {
        const std::size_t at = (cursor_ + static_cast<std::size_t>(i)) % frames;
        left_[static_cast<std::size_t>(i)] = playing_ ? material_[at * 2] : 0.0f;
        right_[static_cast<std::size_t>(i)] = playing_ ? material_[at * 2 + 1] : 0.0f;
    }
    analyzer_->pushChannels({left_.data(), right_.data()}, kFrame);
    float peakL = 0.0f, peakR = 0.0f;
    analyzer_->drainQueue(0, 1, peakL, peakR);
    analyzer_->computeSpectrum(0, 1, kRate, static_cast<float>(kFrame / kRate), visuals_.inputSpectrumDb);
    if (playing_) {
        cursor_ = (cursor_ + kFrame) % frames;
        engine_->process(params_, {kBpm, ppq_, true}, left_.data(), right_.data(), kFrame);
        ppq_ += kBpm / 60.0 * kFrame / kRate;
    } else {
        engine_->process(params_, {kBpm, ppq_, false}, left_.data(), right_.data(), kFrame);
    }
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
    invalidateRest();
}

void FakeModel::play(bool on) {
    if (on == playing_)
        return;
    playing_ = on;
    if (on)
        engine_->noteOn(48);
    else
        engine_->noteOff(48);
}

bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    return presetPrintJob(bank_[static_cast<std::size_t>(index)], key, job);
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
    slots_ = preset.slots;
    ++slotsRev_;
    name_ = preset.name;
    prime();
}

bool FakeModel::loadFile(const std::string& path) {
    const auto parsed = parsePreset(readFile(path));
    if (!parsed)
        return false;
    load(*parsed);
    refreshVisuals();
    return true;
}

void FakeModel::loadBank(const std::string& presetPath) {
    bank_ = hba::core::snapshotBank<hba::core::InitFirst>(presetPath, parsePreset);
}

void FakeModel::loadPreset(int index) {
    if (index >= 0 && index < static_cast<int>(bank_.size()))
        load(bank_[static_cast<std::size_t>(index)]);
}

void FakeModel::stepPreset(int delta) { loadPreset(hba::core::stepPresetIndex(bank_, name_, delta)); }

} // namespace tl::ui
