// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"

#include <hba/core/hash.h>
#include <hba/dsp/gain.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace rc::ui {

namespace {
constexpr double kSr = 48000.0;
constexpr double kBpm = 140.0;
constexpr int kStepFrames = 800; // ~60 Hz UI refresh

std::string readText(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
} // namespace

FakeModel::FakeModel() : engine_(std::make_unique<Engine>()) {
    engine_->prepare(kSr, kStepFrames);
    engine_->setRoutes(routes_);
    engine_->setModCurves(curves_);
    visuals_.engine = engine_->telemetry();
    visuals_.spectrumDb.fill(-96.0f);
    visuals_.inputSpectrumDb.fill(-96.0f);
    visuals_.envHistory.fill(0.0f);

    // 2 seconds of crisp breakbeat stimulus for live UI preview shots.
    constexpr int kLen = static_cast<int>(kSr * 2.0);
    left_.resize(kLen);
    right_.resize(kLen);
    const double framesPerBeat = kSr * 60.0 / kBpm;
    for (int i = 0; i < kLen; ++i) {
        const double beat = static_cast<double>(i) / framesPerBeat;
        const double f = beat - std::floor(beat);
        const double t = f * 60.0 / kBpm;
        const double s = (t < 0.10) ? std::sin(6.2831853 * 170.0 * t) * std::exp(-t * 24.0) * 0.55 : 0.0;
        left_[static_cast<std::size_t>(i)] = static_cast<float>(s);
        right_[static_cast<std::size_t>(i)] = static_cast<float>(s * 0.94);
    }
}

void FakeModel::refreshVisuals() {
    if (!playing_) {
        visuals_.engine.active = false;
        visuals_.engine.phraseActive = false;
        return;
    }
    std::array<float, kStepFrames> l{}, r{};
    for (int i = 0; i < kStepFrames; ++i) {
        const std::size_t idx = (cursor_ + static_cast<std::size_t>(i)) % left_.size();
        l[static_cast<std::size_t>(i)] = left_[idx];
        r[static_cast<std::size_t>(i)] = right_[idx];
    }
    cursor_ = (cursor_ + static_cast<std::size_t>(kStepFrames)) % left_.size();
    engine_->setRoutes(routes_);
    engine_->setModCurves(curves_);
    engine_->process(params_, {kBpm, ppq_, true}, l.data(), r.data(), kStepFrames);
    ppq_ += static_cast<double>(kStepFrames) * kBpm / 60.0 / kSr;

    visuals_.engine = engine_->telemetry();
    visuals_.peakDbLeft = static_cast<float>(hba::dsp::gainToDb(std::max<double>(visuals_.engine.outPeakL, 1.0e-5)));
    visuals_.peakDbRight = static_cast<float>(hba::dsp::gainToDb(std::max<double>(visuals_.engine.outPeakR, 1.0e-5)));
    visuals_.inPeakDbLeft = static_cast<float>(hba::dsp::gainToDb(std::max<double>(visuals_.engine.inPeakL, 1.0e-5)));
    visuals_.inPeakDbRight = static_cast<float>(hba::dsp::gainToDb(std::max<double>(visuals_.engine.inPeakR, 1.0e-5)));
    visuals_.gainReductionDb = visuals_.engine.gainReductionDb;
}

bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    const Preset p = bank_[static_cast<std::size_t>(index)];
    hba::core::Fnv1a h;
    for (float v : p.params.values)
        h.add(v);
    key = h.value();
    job = [p] {
        std::array<float, 24> out{};
        const auto bp = p.params.ballisticParams(140.0);
        const auto prev = hba::dsp::computeBallisticPreview(bp, 1.0);
        for (int i = 0; i < 24; ++i) {
            const int idx = (i * (hba::dsp::BallisticPreview::kPoints - 1)) / 23;
            const float hz = std::clamp(prev.hz[static_cast<std::size_t>(idx)], 2.0f, 1100.0f);
            out[static_cast<std::size_t>(i)] =
                std::clamp(std::log2(hz / 2.0f) / std::log2(1100.0f / 2.0f), 0.05f, 1.0f);
        }
        return out;
    };
    return true;
}

std::vector<PresetInfo> FakeModel::presets() const {
    std::vector<PresetInfo> out;
    out.reserve(bank_.size());
    for (const auto& p : bank_)
        out.push_back({p.name, p.category});
    return out;
}

void FakeModel::loadPreset(int index) {
    if (index >= 0 && index < static_cast<int>(bank_.size()))
        load(bank_[static_cast<std::size_t>(index)]);
}

void FakeModel::stepPreset(int delta) {
    if (bank_.empty())
        return;
    int cur = 0;
    for (int i = 0; i < static_cast<int>(bank_.size()); ++i)
        if (bank_[static_cast<std::size_t>(i)].name == name_) {
            cur = i;
            break;
        }
    const int n = static_cast<int>(bank_.size());
    loadPreset(((cur + delta) % n + n) % n);
}

bool FakeModel::loadFile(const std::string& path) {
    auto parsed = parsePreset(readText(path));
    if (!parsed)
        return false;
    load(*parsed);
    return true;
}

void FakeModel::loadBank(const std::string& presetPath) {
    bank_.clear();
    const auto dir = std::filesystem::path(presetPath).parent_path();
    std::vector<std::filesystem::path> files;
    if (std::filesystem::exists(dir)) {
        for (const auto& entry : std::filesystem::directory_iterator(dir))
            if (entry.path().extension() == ".json")
                files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files)
        if (auto p = parsePreset(readText(f)))
            bank_.push_back(std::move(*p));
    factoryCount_ = static_cast<int>(bank_.size());
}

void FakeModel::setUserPresets(const std::vector<Preset>& presets) {
    bank_.resize(static_cast<std::size_t>(factoryCount_));
    for (const auto& p : presets)
        bank_.push_back(p);
}

void FakeModel::play(bool on) {
    playing_ = on;
    if (on) {
        engine_->noteOn(static_cast<int>(std::lround(params_[ParamId::targetNote])));
        params_[ParamId::fire] = 1.0f;
    } else {
        engine_->allNotesOff();
        params_[ParamId::fire] = 0.0f;
        visuals_.engine.active = false;
        visuals_.engine.phraseActive = false;
    }
}

void FakeModel::load(const Preset& preset) {
    name_ = preset.name;
    params_ = preset.params;
    routes_ = preset.routes;
    curves_ = preset.curves;
    names_ = preset.macroNames;
    invalidateRest();
}

} // namespace rc::ui
