// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"

#include <hba/core/hash.h>
#include <hba/dsp/gain.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace rm::ui {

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
    engine_->prepare(kSr, kBlock);
    engine_->setRoutes(routes_);
    engine_->setModCurves(curves_);
    visuals_.spectrumDb.fill(-96.0f);
    visuals_.inputSpectrumDb.fill(-96.0f);
    visuals_.latencySamples = engine_->latencySamples();

    // Synthesize a 2-second dub stab + drum loop for live UI preview
    const std::size_t n = static_cast<std::size_t>(kSr * 2.0);
    left_.assign(n, 0.0f);
    right_.assign(n, 0.0f);
    const double twoPi = 6.28318530717958647692;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kSr;
        const double beatT = std::fmod(t, 0.5);
        double s = 0.0;
        if (beatT < 0.14) {
            const double env = std::exp(-beatT * 26.0);
            const double f = 55.0 + 110.0 * std::exp(-beatT * 45.0);
            s += 0.45 * env * std::sin(twoPi * f * beatT);
        }
        const double stabT = std::fmod(t + 0.25, 1.0);
        if (stabT < 0.18) {
            const double env = std::exp(-stabT * 18.0);
            s += 0.22 * env *
                 (std::sin(twoPi * 261.63 * stabT) + 0.7 * std::sin(twoPi * 311.13 * stabT) +
                  0.6 * std::sin(twoPi * 392.00 * stabT));
        }
        left_[i] = static_cast<float>(s);
        right_[i] = static_cast<float>(s * 0.96);
    }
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
    visuals_.inPeakDbLeft = static_cast<float>(hba::dsp::gainToDb(std::max(1.0e-5, static_cast<double>(inPkL))));
    visuals_.inPeakDbRight = static_cast<float>(hba::dsp::gainToDb(std::max(1.0e-5, static_cast<double>(inPkR))));
    visuals_.peakDbLeft = static_cast<float>(hba::dsp::gainToDb(std::max(1.0e-5, static_cast<double>(outPkL))));
    visuals_.peakDbRight = static_cast<float>(hba::dsp::gainToDb(std::max(1.0e-5, static_cast<double>(outPkR))));
    visuals_.gainReductionDb = visuals_.engine.gainReductionDb;
    visuals_.latencySamples = engine_->latencySamples();
}

void FakeModel::play(bool on) {
    playing_ = on;
    if (!on) {
        engine_->allNotesOff();
    } else {
        engine_->noteOn(60);
    }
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
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(presetPath).parent_path();
    if (!fs::is_directory(dir))
        return;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(dir))
        if (e.is_regular_file() && e.path().extension() == ".json")
            files.push_back(e.path());
    std::sort(files.begin(), files.end());
    bank_.clear();
    for (const auto& f : files)
        if (const auto p = parsePreset(readText(f)))
            bank_.push_back(*p);
    if (bank_.empty())
        bank_.push_back(Preset{});
    factoryCount_ = static_cast<int>(bank_.size());
}

void FakeModel::setUserPresets(const std::vector<Preset>& presets) {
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
}

void FakeModel::stepPreset(int delta) {
    if (bank_.empty())
        return;
    int cur = 0;
    for (std::size_t i = 0; i < bank_.size(); ++i)
        if (bank_[i].name == name_) {
            cur = static_cast<int>(i);
            break;
        }
    const int n = static_cast<int>(bank_.size());
    loadPreset(((cur + delta) % n + n) % n);
}

bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    const Preset p = bank_[static_cast<std::size_t>(index)];
    hba::core::Fnv1a h;
    for (float v : p.params.values)
        h.add(v);
    key = h.value();
    job = [p]() {
        std::array<float, 24> out{};
        for (std::size_t i = 0; i < out.size(); ++i) {
            const double hz = 40.0 * std::pow(400.0, static_cast<double>(i) / 23.0);
            const double mag = tapeToneMagnitude(hz, static_cast<TapeSpeed>(p.params.choice(ParamId::speed)),
                                                 p.params[ParamId::headBump], p.params[ParamId::gapLoss],
                                                 p.params[ParamId::wear], p.params[ParamId::tilt], 48000.0);
            out[i] = std::clamp(static_cast<float>(mag * 0.5), 0.0f, 1.0f);
        }
        return out;
    };
    return true;
}

} // namespace rm::ui
