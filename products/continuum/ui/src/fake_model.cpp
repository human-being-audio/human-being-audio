// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cn/ui/fake_model.h"

#include "cn/dsp_law.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace cn::ui {

namespace {
constexpr float kTwoPi = 6.2831853f;
}

FakeModel::FakeModel(double time) : time_(time) {
    synthSculptVisuals();
    compute();
}

void FakeModel::synthSculptVisuals() {
    const float warp = params_[ParamId::delayWarp];
    const float spread = params_[ParamId::sculptSpread];
    const auto mode = static_cast<SculptMode>(params_.choice(ParamId::sculptMode));

    for (int col = 0; col < kSculptHeatCols; ++col) {
        const float u = static_cast<float>(col) / static_cast<float>(kSculptHeatCols - 1);
        const float beatHit = std::exp(-std::fmod(u * 8.0f, 1.0f) * 3.8f);
        const float palEnv = mode == SculptMode::palindrome ? std::exp(-std::abs(u - 0.5f) * 3.2f) : beatHit;
        for (int row = 0; row < kSculptHeatRows; ++row) {
            const float v = static_cast<float>(row) / static_cast<float>(kSculptHeatRows - 1);
            const float shiftedU = std::fmod(u - warp * 0.18f * (2.0f * v - 1.0f) + 2.0f, 1.0f);
            const float hit =
                mode == SculptMode::palindrome ? palEnv : std::exp(-std::fmod(shiftedU * 8.0f, 1.0f) * 4.0f);
            const float harmonic = 0.55f + 0.45f * std::sin(v * kTwoPi * 3.5f + u * 4.0f);
            const float val = std::clamp((0.12f + 0.88f * hit) * (1.0f - 0.55f * v) * harmonic, 0.0f, 1.0f);
            heatmap_[static_cast<std::size_t>(col * kSculptHeatRows + row)] =
                static_cast<std::uint8_t>(std::lround(val * 255.0f));
        }
    }
    for (int i = 0; i < kSculptWavePoints; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kSculptWavePoints - 1);
        const float beat = std::exp(-std::fmod(u * 8.0f, 1.0f) * 3.5f);
        const float pal = std::exp(-std::abs(u - 0.5f) * 3.0f);
        peaks_[static_cast<std::size_t>(i)] =
            std::clamp(0.14f + 0.80f * (mode == SculptMode::palindrome ? pal : beat), 0.05f, 0.96f);
    }
    shiftCount_ = 12;
    for (int i = 0; i < shiftCount_; ++i) {
        const float fn = (static_cast<float>(i) + 0.5f) / static_cast<float>(shiftCount_);
        const float tn = std::fmod(0.08f + 0.075f * static_cast<float>(i), 0.92f);
        const float sh = warp * (0.10f + 0.18f * spread) * (2.0f * fn - 1.0f);
        shifts_[static_cast<std::size_t>(i)] = {tn, fn, sh, 0.45f + 0.50f * (1.0f - std::abs(fn - 0.42f))};
    }
}

void FakeModel::compute() {
    const float t = static_cast<float>(time_);
    const double quarters = time_ * 172.0 / 60.0;
    const auto cfgs = modConfigs(params_);

    ModValues srcVals{};
    for (int m = 0; m < kModCount; ++m) {
        LaneClock clk{quarters, quarters, time_, time_};
        const double send =
            hba::dsp::evaluateLaneSend(cfgs, curves_, m, clk, static_cast<double>(params_[ParamId::motion]));
        srcVals[modulatorSource(m)] = send;
        visuals_.modPhases[static_cast<std::size_t>(m)] = static_cast<float>(hba::dsp::resolveLanePhase(cfgs, m, clk));
    }
    srcVals[ModSource::env] = sounding_ ? 0.68 : 0.0;
    srcVals[ModSource::centroid] = sounding_ ? 0.54 : 0.0;
    srcVals[ModSource::flux] = sounding_ ? 0.42 : 0.0;
    srcVals[ModSource::wheel] = 0.0;
    srcVals[ModSource::pressure] = 0.0;
    srcVals[ModSource::note] = 0.0;
    for (int k = 0; k < kMacroCount; ++k)
        srcVals[cn::macroSource(k)] = static_cast<double>(params_[cn::macroParam(k)]);

    ModSums sums{};
    sumModRoutes(routes_, srcVals, sums);

    for (int s = 0; s < kModSourceCount; ++s)
        visuals_.sourceValues[static_cast<std::size_t>(s)] = static_cast<float>(srcVals[static_cast<ModSource>(s)]);
    for (int slot = 0; slot < kModSlotCount; ++slot) {
        const auto& r = routes_[static_cast<std::size_t>(slot)];
        if (r.active()) {
            const double raw = srcVals[r.source];
            visuals_.routeLevels[static_cast<std::size_t>(slot)] =
                static_cast<float>(hba::dsp::mapSource(r.map, raw, modSourceInfo(r.source).bipolar) * r.amount);
        } else {
            visuals_.routeLevels[static_cast<std::size_t>(slot)] = 0.0f;
        }
    }
    for (int d = 0; d < kModDestCount; ++d) {
        const auto dest = static_cast<ModDest>(d);
        const auto pid = modDestInfo(dest).param;
        visuals_.playedDests[static_cast<std::size_t>(d)] =
            static_cast<float>(applyMod(dest, static_cast<double>(params_[pid]), sums[dest]));
    }

    const float morph = static_cast<float>(sums.read(ParamId::morph, params_[ParamId::morph]));
    const float shift = static_cast<float>(sums.read(ParamId::transportShift, params_[ParamId::transportShift]));
    const float shiftNorm = shift / 48.0f;

    for (int i = 0; i < TelemetrySnapshot::kSpecBins; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(TelemetrySnapshot::kSpecBins - 1);
        const float a = std::exp(-std::pow((u - 0.16f) / 0.08f, 2.0f)) * 0.85f +
                        std::exp(-std::pow((u - 0.34f) / 0.10f, 2.0f)) * 0.62f +
                        std::exp(-std::pow((u - 0.56f) / 0.14f, 2.0f)) * 0.38f;
        const float b = std::exp(-std::pow((u - 0.28f) / 0.07f, 2.0f)) * 0.78f +
                        std::exp(-std::pow((u - 0.52f) / 0.08f, 2.0f)) * 0.82f +
                        std::exp(-std::pow((u - 0.76f) / 0.09f, 2.0f)) * 0.66f;
        const float mid = std::clamp(u - morph * 0.14f - shiftNorm, 0.0f, 1.0f);
        const float out = (1.0f - morph) * a + morph * b + 0.28f * std::exp(-std::pow((mid - 0.36f) / 0.09f, 2.0f));
        visuals_.specIn[static_cast<std::size_t>(i)] = sounding_ ? std::clamp(a, 0.0f, 1.0f) : 0.0f;
        visuals_.specTarget[static_cast<std::size_t>(i)] = std::clamp(b, 0.0f, 1.0f);
        visuals_.specOut[static_cast<std::size_t>(i)] = sounding_ ? std::clamp(out, 0.0f, 1.0f) : 0.0f;
        visuals_.kernelMag[static_cast<std::size_t>(i)] =
            std::clamp(0.35f + 0.55f * std::exp(-std::pow((u - params_[ParamId::corpusX]) / 0.22f, 2.0f)) +
                           0.12f * std::sin(u * 28.0f),
                       0.0f, 1.0f);
    }

    visuals_.arcCount = sounding_ ? 14 : 0;
    for (int a = 0; a < visuals_.arcCount; ++a) {
        const float u = (static_cast<float>(a) + 0.5f) / static_cast<float>(visuals_.arcCount);
        const float src = std::clamp(0.10f + 0.62f * u, 0.04f, 0.94f);
        const float dst = std::clamp(src + 0.16f * std::sin(u * 5.2f + 0.6f) + 0.08f, 0.06f, 0.96f);
        const float cur = std::clamp(src + morph * (dst - src) + shiftNorm, 0.03f, 0.97f);
        const float mass = 0.32f + 0.68f * std::exp(-std::pow((u - 0.42f) / 0.36f, 2.0f));
        visuals_.arcs[static_cast<std::size_t>(a)] = {src, dst, cur, mass};
    }

    const float cx = static_cast<float>(sums.read(ParamId::corpusX, params_[ParamId::corpusX]));
    const float cy = static_cast<float>(sums.read(ParamId::corpusY, params_[ParamId::corpusY]));
    const float follow = static_cast<float>(sums.read(ParamId::corpusFollow, params_[ParamId::corpusFollow]));
    visuals_.corpusManualX = cx;
    visuals_.corpusManualY = cy;
    visuals_.corpusTrackedX = 0.58f + 0.12f * std::sin(t * 2.1f);
    visuals_.corpusTrackedY = 0.42f + 0.10f * std::cos(t * 1.7f);
    visuals_.corpusEffX = std::clamp(cx * (1.0f - follow) + visuals_.corpusTrackedX * follow, 0.0f, 1.0f);
    visuals_.corpusEffY = std::clamp(cy * (1.0f - follow) + visuals_.corpusTrackedY * follow, 0.0f, 1.0f);

    visuals_.cellWeights.fill(0.0f);
    const float gx = visuals_.corpusEffX * static_cast<float>(kCorpusGridSize - 1);
    const float gy = visuals_.corpusEffY * static_cast<float>(kCorpusGridSize - 1);
    const int x0 = std::clamp(static_cast<int>(std::floor(gx)), 0, kCorpusGridSize - 2);
    const int y0 = std::clamp(static_cast<int>(std::floor(gy)), 0, kCorpusGridSize - 2);
    const float fx = gx - static_cast<float>(x0);
    const float fy = gy - static_cast<float>(y0);
    visuals_.cellWeights[static_cast<std::size_t>(y0 * kCorpusGridSize + x0)] = (1.0f - fx) * (1.0f - fy);
    visuals_.cellWeights[static_cast<std::size_t>(y0 * kCorpusGridSize + x0 + 1)] = fx * (1.0f - fy);
    visuals_.cellWeights[static_cast<std::size_t>((y0 + 1) * kCorpusGridSize + x0)] = (1.0f - fx) * fy;
    visuals_.cellWeights[static_cast<std::size_t>((y0 + 1) * kCorpusGridSize + x0 + 1)] = fx * fy;

    for (int i = 0; i < kCorpusWavePreview; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kCorpusWavePreview - 1);
        const float env = std::exp(-u * (2.5f + 5.0f * (1.0f - params_[ParamId::kernelLen] / 240.0f)));
        visuals_.kernelWave[static_cast<std::size_t>(i)] =
            env * (0.65f * std::sin(u * (18.0f + 42.0f * cx)) + 0.35f * std::cos(u * (35.0f + 60.0f * cy)));
    }

    visuals_.fftSize = fftSizeFor(params_);
    visuals_.latencySamples = visuals_.fftSize + visuals_.fftSize / 2 + 99;
    visuals_.sampleRate = 48000.0;
    visuals_.bpm = 172.0;
    visuals_.hasSculpt = (sculptState_ == SculptState::ready);
    visuals_.playheadNorm = std::fmod(t * 0.36f, 1.0f);
    visuals_.captureFillNorm = 1.0f;
    visuals_.phraseMs = static_cast<float>(captureBarsCount(params_) * 4.0 * (60.0 / 172.0) * 1000.0);
    visuals_.sculptFftSize = 262144;
    visuals_.subCorr = params_.on(ParamId::subShield) ? 0.999f : 0.72f;
    visuals_.subEnergy = sounding_ ? 0.76f : 0.0f;
    visuals_.transientActivity = sounding_ ? 0.58f : 0.0f;
    visuals_.envFollow = static_cast<float>(srcVals[ModSource::env]);
    visuals_.centroidFollow = static_cast<float>(srcVals[ModSource::centroid]);
    visuals_.fluxFollow = static_cast<float>(srcVals[ModSource::flux]);
    visuals_.sounding = sounding_;
    visuals_.peakDbLeft = sounding_ ? -3.2f : -100.0f;
    visuals_.peakDbRight = sounding_ ? -2.9f : -100.0f;
    visuals_.rms = sounding_ ? 0.48f : 0.0f;
    visuals_.gainReductionDb = sounding_ ? 0.8f : 0.0f;
}

bool FakeModel::loadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    const auto parsed = parsePreset(ss.str());
    if (!parsed)
        return false;
    params_ = parsed->params;
    routes_ = parsed->routes;
    curves_ = parsed->curves;
    macroNames_ = parsed->macroNames;
    presetName_ = parsed->name;
    synthSculptVisuals();
    compute();
    return true;
}

void FakeModel::loadBank(const std::string& samplePresetPath) {
    bank_.clear();
    const auto dir = std::filesystem::path(samplePresetPath).parent_path();
    if (!std::filesystem::exists(dir))
        return;
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir))
        if (entry.is_regular_file() && entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    for (const auto& f : files) {
        std::ifstream in(f, std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        if (auto p = parsePreset(ss.str())) {
            if (p->name == presetName_)
                currentPreset_ = static_cast<int>(bank_.size());
            bank_.push_back(std::move(*p));
        }
    }
}

void FakeModel::note(bool on) {
    sounding_ = on;
    compute();
}

void FakeModel::setParamLive(ParamId id, float real) {
    params_[id] = clampToRange(spec(id), real);
    if (id == ParamId::sculptMode || id == ParamId::delayWarp || id == ParamId::sculptSpread)
        synthSculptVisuals();
    compute();
}

void FakeModel::pushUndo() {
    undoStack_.push_back({params_, routes_, curves_, macroNames_, presetName_});
    if (undoStack_.size() > 64)
        undoStack_.erase(undoStack_.begin());
    redoStack_.clear();
}

void FakeModel::begin(ParamId) {
    pushUndo();
    ++openGestures_;
}
void FakeModel::beginJoined(ParamId) { ++openGestures_; }

void FakeModel::set(ParamId id, float real) { setParamLive(id, real); }

void FakeModel::end(ParamId) { --openGestures_; }

ModRoute FakeModel::modRoute(int slot) const {
    return (slot >= 0 && slot < kModSlotCount) ? routes_[static_cast<std::size_t>(slot)] : ModRoute{};
}

void FakeModel::setModRoute(int slot, const ModRoute& route) {
    if (slot >= 0 && slot < kModSlotCount) {
        routes_[static_cast<std::size_t>(slot)] = route;
        compute();
    }
}

Curve FakeModel::modCurve(int mod) const {
    return curves_[static_cast<std::size_t>(std::clamp(mod, 0, kModCount - 1))];
}

void FakeModel::setModCurve(int mod, const Curve& curve) {
    curves_[static_cast<std::size_t>(std::clamp(mod, 0, kModCount - 1))] = curve;
    compute();
}

std::string FakeModel::macroName(int k) const {
    return macroNames_[static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1))];
}

void FakeModel::setMacroName(int k, const std::string& name) {
    macroNames_[static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1))] = name;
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
    pushUndo();
    currentPreset_ = index;
    const auto& p = bank_[static_cast<std::size_t>(index)];
    params_ = p.params;
    routes_ = p.routes;
    curves_ = p.curves;
    macroNames_ = p.macroNames;
    presetName_ = p.name;
    synthSculptVisuals();
    compute();
}

void FakeModel::stepPreset(int delta) {
    if (bank_.empty())
        return;
    const int n = static_cast<int>(bank_.size());
    const int next = ((currentPreset_ < 0 ? 0 : currentPreset_) + delta % n + n) % n;
    loadPreset(next);
}

bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    const Preset p = bank_[static_cast<std::size_t>(index)];
    key = static_cast<std::uint64_t>(std::hash<std::string>{}(p.name + "|" + p.category));
    job = [p]() -> std::array<float, 24> {
        std::array<float, 24> out{};
        const float morph = p.params[ParamId::morph];
        const float cx = p.params[ParamId::corpusX];
        const float warp = p.params[ParamId::delayWarp];
        const float tilt = p.params[ParamId::toneTilt] / 12.0f;
        const float fc = std::log2(std::max(30.0f, p.params[ParamId::filterHz]) / 30.0f) / std::log2(18000.0f / 30.0f);
        const int mode = p.params.choice(ParamId::engineMode);
        for (int i = 0; i < 24; ++i) {
            const float u = static_cast<float>(i) / 23.0f;
            const float base =
                0.28f + 0.45f * std::exp(-std::pow((u - (0.2f + 0.55f * (mode == 1 ? cx : morph))) / 0.24f, 2.0f));
            const float ripple = 0.22f * std::sin(u * 12.5f + warp * 4.0f + static_cast<float>(mode) * 1.4f);
            const float lp = u > fc ? std::exp(-(u - fc) * 6.0f) : 1.0f;
            const float tiltMul = 1.0f + tilt * (u - 0.5f) * 0.45f;
            out[static_cast<std::size_t>(i)] = std::clamp((base + ripple) * lp * tiltMul, 0.08f, 1.0f);
        }
        return out;
    };
    return true;
}

void FakeModel::toggleAB() {
    Snapshot cur{params_, routes_, curves_, macroNames_, presetName_};
    params_ = otherSlot_.params;
    routes_ = otherSlot_.routes;
    curves_ = otherSlot_.curves;
    macroNames_ = otherSlot_.macroNames;
    presetName_ = otherSlot_.name;
    otherSlot_ = std::move(cur);
    activeSlot_ = 1 - activeSlot_;
    synthSculptVisuals();
    compute();
}

void FakeModel::copyAB() { otherSlot_ = {params_, routes_, curves_, macroNames_, presetName_}; }

void FakeModel::undo() {
    if (undoStack_.empty())
        return;
    redoStack_.push_back({params_, routes_, curves_, macroNames_, presetName_});
    auto prev = std::move(undoStack_.back());
    undoStack_.pop_back();
    params_ = prev.params;
    routes_ = prev.routes;
    curves_ = prev.curves;
    macroNames_ = prev.macroNames;
    presetName_ = prev.name;
    synthSculptVisuals();
    compute();
}

void FakeModel::redo() {
    if (redoStack_.empty())
        return;
    undoStack_.push_back({params_, routes_, curves_, macroNames_, presetName_});
    auto next = std::move(redoStack_.back());
    redoStack_.pop_back();
    params_ = next.params;
    routes_ = next.routes;
    curves_ = next.curves;
    macroNames_ = next.macroNames;
    presetName_ = next.name;
    synthSculptVisuals();
    compute();
}

std::string FakeModel::corpusLabel() const {
    if (hasUserCorpus_)
        return "User WAV";
    const int idx = params_.choice(ParamId::corpusWorld);
    return std::string(kCorpusWorldChoices[static_cast<std::size_t>(idx)]);
}

void FakeModel::triggerCaptureSculpt() {
    sculptState_ = SculptState::ready;
    ++sculptRevision_;
    sculptLabel_ = std::to_string(captureBarsCount(params_)) + "b \xc2\xb7 262k FFT";
    synthSculptVisuals();
    compute();
}

void FakeModel::triggerCaptureB() {
    ++sculptRevision_;
    compute();
}

void FakeModel::clearSculpt() {
    sculptState_ = SculptState::idle;
    ++sculptRevision_;
    sculptLabel_ = "LIVE RING";
    compute();
}

void FakeModel::clearUserCorpus() {
    hasUserCorpus_ = false;
    compute();
}

} // namespace cn::ui
