// SPDX-License-Identifier: AGPL-3.0-or-later
#include "bn/ui/fake_model.h"

#include "bn/dsp_law.h"

#include <hba/dsp/control.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace bn::ui {

namespace {
std::string readWholeFile(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in)
        return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
} // namespace

FakeModel::FakeModel(double time) : time_(time) { compute(); }

bool FakeModel::loadFile(const std::string& path) {
    const std::string text = readWholeFile(path);
    if (text.empty())
        return false;
    const auto parsed = parsePreset(text);
    if (!parsed)
        return false;
    params_ = parsed->params;
    routes_ = parsed->routes;
    curves_ = parsed->curves;
    lutCurve_ = parsed->lutCurve;
    ++lutRevision_;
    macroNames_ = parsed->macroNames;
    presetName_ = parsed->name;
    compute();
    return true;
}

void FakeModel::loadBank(const std::string& samplePresetPath) {
    bank_.clear();
    currentPreset_ = -1;
    std::error_code ec;
    const auto dir = std::filesystem::path(samplePresetPath).parent_path();
    if (dir.empty() || !std::filesystem::is_directory(dir, ec))
        return;
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        if (const auto parsed = parsePreset(readWholeFile(file))) {
            if (parsed->name == presetName_)
                currentPreset_ = static_cast<int>(bank_.size());
            bank_.push_back(*parsed);
        }
    }
}

void FakeModel::note(bool on) {
    sounding_ = on;
    compute();
}

void FakeModel::setParamLive(ParamId id, float real) {
    params_[id] = clampToRange(spec(id), real);
    compute();
}

void FakeModel::pushUndo() {
    undoStack_.push_back({params_, routes_, curves_, lutCurve_, macroNames_, presetName_});
    if (undoStack_.size() > 64)
        undoStack_.erase(undoStack_.begin());
    redoStack_.clear();
}

void FakeModel::begin(ParamId) {
    if (openGestures_ == 0)
        pushUndo();
    ++openGestures_;
}

void FakeModel::beginJoined(ParamId) { ++openGestures_; }

void FakeModel::set(ParamId id, float real) {
    params_[id] = clampToRange(spec(id), real);
    compute();
}

void FakeModel::end(ParamId) { openGestures_ = std::max(0, openGestures_ - 1); }

ModRoute FakeModel::modRoute(int slot) const {
    if (slot < 0 || slot >= kModSlotCount)
        return {};
    return routes_[static_cast<std::size_t>(slot)];
}

void FakeModel::setModRoute(int slot, const ModRoute& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    routes_[static_cast<std::size_t>(slot)] = route;
    compute();
}

Curve FakeModel::modCurve(int mod) const {
    if (mod < 0 || mod >= kModCount)
        return curves::sine();
    return curves_[static_cast<std::size_t>(mod)];
}

void FakeModel::setModCurve(int mod, const Curve& curve) {
    if (mod < 0 || mod >= kModCount)
        return;
    curves_[static_cast<std::size_t>(mod)] = curve;
    compute();
}

void FakeModel::setLutCurve(const MapCurve& curve) {
    lutCurve_ = curve;
    ++lutRevision_;
    compute();
}

std::string FakeModel::macroName(int k) const {
    if (k < 0 || k >= kMacroCount)
        return {};
    return macroNames_[static_cast<std::size_t>(k)];
}

void FakeModel::setMacroName(int k, const std::string& name) {
    if (k < 0 || k >= kMacroCount)
        return;
    macroNames_[static_cast<std::size_t>(k)] = name;
}

std::vector<PresetInfo> FakeModel::presets() const {
    std::vector<PresetInfo> out;
    out.reserve(bank_.size());
    for (std::size_t i = 0; i < bank_.size(); ++i)
        out.push_back({bank_[i].name, bank_[i].category});
    return out;
}

bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    const auto& preset = bank_[static_cast<std::size_t>(index)];
    key = 0x9e3779b97f4a7c15ULL ^ (static_cast<std::uint64_t>(index) * 1315423911ULL);
    job = [preset] {
        std::array<float, 24> print{};
        const auto mode = static_cast<SplitMode>(preset.params.choice(ParamId::splitMode));
        const double lowHz = static_cast<double>(preset.params[ParamId::splitLowHz]);
        const double highHz = static_cast<double>(preset.params[ParamId::splitHighHz]);
        const double fHz = static_cast<double>(preset.params[ParamId::filterHz]);
        const double fRes = static_cast<double>(preset.params[ParamId::filterRes]);
        const double tilt = static_cast<double>(preset.params[ParamId::toneTilt]);
        const auto fMode = static_cast<FilterMode>(preset.params.choice(ParamId::filterMode));
        for (int i = 0; i < 24; ++i) {
            const double u = static_cast<double>(i) / 23.0;
            const double hz = 40.0 * std::pow(400.0, u);
            const double postDb = law::postChainMagDb(hz, fMode, fHz, fRes, tilt, 48000.0);
            double bandShape = 0.55;
            if (mode == SplitMode::threeBand) {
                const auto r = law::threeBandResponses(hz, lowHz, highHz, 48000.0);
                bandShape = 0.35 + 0.45 * std::abs(r[1]) + 0.20 * std::abs(r[2]);
            } else if (mode == SplitMode::stn) {
                bandShape =
                    0.45 + 0.35 * std::sin(u * 5.0 + static_cast<double>(preset.params[ParamId::splitFocus]) * 3.0);
            }
            print[static_cast<std::size_t>(i)] =
                static_cast<float>(std::clamp(bandShape * hba::dsp::dbToGain(postDb * 0.35), 0.08, 0.96));
        }
        return print;
    };
    return true;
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
    lutCurve_ = p.lutCurve;
    ++lutRevision_;
    macroNames_ = p.macroNames;
    presetName_ = p.name;
    compute();
}

void FakeModel::stepPreset(int delta) {
    if (bank_.empty())
        return;
    const int n = static_cast<int>(bank_.size());
    const int next = ((currentPreset_ < 0 ? 0 : currentPreset_) + delta % n + n) % n;
    loadPreset(next);
}

void FakeModel::toggleAB() {
    Snapshot cur{params_, routes_, curves_, lutCurve_, macroNames_, presetName_};
    params_ = otherSlot_.params;
    routes_ = otherSlot_.routes;
    curves_ = otherSlot_.curves;
    lutCurve_ = otherSlot_.lutCurve;
    ++lutRevision_;
    macroNames_ = otherSlot_.macroNames;
    presetName_ = otherSlot_.name;
    otherSlot_ = std::move(cur);
    activeSlot_ = 1 - activeSlot_;
    compute();
}

void FakeModel::copyAB() { otherSlot_ = {params_, routes_, curves_, lutCurve_, macroNames_, presetName_}; }

void FakeModel::undo() {
    if (undoStack_.empty())
        return;
    redoStack_.push_back({params_, routes_, curves_, lutCurve_, macroNames_, presetName_});
    const auto snap = std::move(undoStack_.back());
    undoStack_.pop_back();
    params_ = snap.params;
    routes_ = snap.routes;
    curves_ = snap.curves;
    lutCurve_ = snap.lutCurve;
    ++lutRevision_;
    macroNames_ = snap.macroNames;
    presetName_ = snap.name;
    compute();
}

void FakeModel::redo() {
    if (redoStack_.empty())
        return;
    undoStack_.push_back({params_, routes_, curves_, lutCurve_, macroNames_, presetName_});
    const auto snap = std::move(redoStack_.back());
    redoStack_.pop_back();
    params_ = snap.params;
    routes_ = snap.routes;
    curves_ = snap.curves;
    lutCurve_ = snap.lutCurve;
    ++lutRevision_;
    macroNames_ = snap.macroNames;
    presetName_ = snap.name;
    compute();
}

void FakeModel::compute() {
    visuals_.sounding = sounding_;
    visuals_.bpm = 128.0;
    visuals_.sampleRate = 48000.0;
    const int fft = stftSizeFor(params_);
    const int os = oversampleFactorFor(params_);
    visuals_.osFactor = os;
    const int osLat = os == 4 ? 5 : (os == 2 ? 4 : 0);
    visuals_.latencySamples = fft + osLat + 99;

    const double beats = time_ * (visuals_.bpm / 60.0);
    LaneClock clk{};
    clk.hostPpq = beats;
    clk.notePpq = beats;
    clk.freeSec = time_;
    clk.noteSec = time_;

    ModValues src{};
    const double envA = sounding_ ? (0.48 + 0.24 * std::sin(time_ * 4.2)) : 0.0;
    const double envB = sounding_ ? (0.35 + 0.45 * std::pow(0.5 + 0.5 * std::sin(time_ * 11.4), 4.0)) : 0.0;
    const double envC = sounding_ ? (0.32 + 0.18 * std::cos(time_ * 7.1)) : 0.0;
    src[ModSource::envA] = envA;
    src[ModSource::envB] = envB;
    src[ModSource::envC] = envC;
    src[ModSource::centroid] = sounding_ ? (0.46 + 0.12 * std::sin(time_ * 2.1)) : 0.0;
    src[ModSource::flux] = sounding_ ? (0.28 + 0.22 * std::abs(std::sin(time_ * 6.5))) : 0.0;
    for (int k = 0; k < kMacroCount; ++k)
        src[bn::macroSource(k)] = static_cast<double>(params_[bn::macroParam(k)]);

    ModSums preSums{};
    sumModRoutes(routes_, src, preSums);
    ModConfigs cfgs = modConfigs(params_);
    for (int m = 0; m < kModCount; ++m) {
        auto& cfg = cfgs[static_cast<std::size_t>(m)];
        cfg.speed = preSums.read(modParam(m, ModField::speed), cfg.speed);
        cfg.swing = preSums.read(modParam(m, ModField::swing), cfg.swing);
        cfg.phaseDeg = preSums.read(modParam(m, ModField::phase), cfg.phaseDeg);
        cfg.depth = preSums.read(modParam(m, ModField::depth), cfg.depth);
        cfg.hz = preSums.read(modParam(m, ModField::hz), cfg.hz);
    }
    const double playedMotion =
        std::clamp(preSums.read(ParamId::motion, static_cast<double>(params_[ParamId::motion])), 0.0, 1.0);
    for (int m = 0; m < kModCount; ++m) {
        const auto mu = static_cast<std::size_t>(m);
        const auto lt = hba::dsp::resolveLaneTime(cfgs, m);
        const double val = hba::dsp::evaluateLaneSend(cfgs, curves_, m, clk, playedMotion);
        const double ph = hba::dsp::resolveLanePhase(cfgs, m, clk);
        src[modulatorSource(m)] = val;
        visuals_.modPhases[mu] = static_cast<float>(ph - std::floor(ph));
        visuals_.modTimes[mu] = lt;
        visuals_.modClocks[mu] = hba::dsp::laneModeIsFree(lt.mode) ? time_ : beats;
    }

    ModSums sums{};
    sumModRoutes(routes_, src, sums);

    for (std::size_t i = 0; i < kModSourceCount; ++i)
        visuals_.sourceValues[i] = static_cast<float>(src.values[i]);
    for (std::size_t i = 0; i < kModDestCount; ++i) {
        const auto d = static_cast<ModDest>(i);
        const ParamId pid = modDestInfo(d).param;
        visuals_.playedDests[i] = static_cast<float>(applyMod(d, static_cast<double>(params_[pid]), sums.values[i]));
    }
    for (std::size_t s = 0; s < kModSlotCount; ++s) {
        const auto& r = routes_[s];
        visuals_.routeLevels[s] =
            r.active() ? static_cast<float>(hba::dsp::mapSource(r.map, src[r.source], modSourceInfo(r.source).bipolar) *
                                            static_cast<double>(r.amount))
                       : 0.0f;
    }

    visuals_.laneEnv = {static_cast<float>(envA), static_cast<float>(envB), static_cast<float>(envC)};
    visuals_.laneLevel = {
        static_cast<float>(envA * hba::dsp::dbToGain(static_cast<double>(params_[ParamId::laneAGain])) *
                           (params_.on(ParamId::laneAMute) ? 0.0 : 1.0)),
        static_cast<float>(envB * hba::dsp::dbToGain(static_cast<double>(params_[ParamId::laneBGain])) *
                           (params_.on(ParamId::laneBMute) ? 0.0 : 1.0)),
        static_cast<float>(envC * hba::dsp::dbToGain(static_cast<double>(params_[ParamId::laneCGain])) *
                           (params_.on(ParamId::laneCMute) ? 0.0 : 1.0)),
    };

    // Deterministic synthetic 64-bin tri-lane spectrum for crisp off-screen hero workbench snapshots.
    const auto mode = static_cast<SplitMode>(params_.choice(ParamId::splitMode));
    const double lowHz = static_cast<double>(params_[ParamId::splitLowHz]);
    const double highHz = static_cast<double>(params_[ParamId::splitHighHz]);
    for (int b = 0; b < kSpectrumBins; ++b) {
        const double u = static_cast<double>(b) / static_cast<double>(kSpectrumBins - 1);
        const double hz = 30.0 * std::pow(600.0, u);
        if (!sounding_) {
            visuals_.specA[static_cast<std::size_t>(b)] = 0.0f;
            visuals_.specB[static_cast<std::size_t>(b)] = 0.0f;
            visuals_.specC[static_cast<std::size_t>(b)] = 0.0f;
            continue;
        }
        const double envShape = 0.72 * std::exp(-0.5 * std::pow((u - 0.16) / 0.12, 2.0)) +
                                0.56 * std::exp(-0.5 * std::pow((u - 0.44) / 0.16, 2.0)) +
                                0.44 * std::exp(-0.5 * std::pow((u - 0.76) / 0.15, 2.0));
        const double ripple = 0.08 * std::sin(u * 26.0 + time_ * 3.0);
        const double total = std::clamp(envShape + ripple, 0.04, 0.94);

        if (mode == SplitMode::threeBand) {
            const auto r = law::threeBandResponses(hz, lowHz, highHz, 48000.0);
            const double m0 = std::abs(r[0]);
            const double m1 = std::abs(r[1]);
            const double m2 = std::abs(r[2]);
            const double s = std::max(m0 + m1 + m2, 1.0e-5);
            visuals_.specA[static_cast<std::size_t>(b)] = static_cast<float>(total * (m0 / s));
            visuals_.specB[static_cast<std::size_t>(b)] = static_cast<float>(total * (m1 / s));
            visuals_.specC[static_cast<std::size_t>(b)] = static_cast<float>(total * (m2 / s));
        } else if (mode == SplitMode::stn) {
            // Sines peak at harmonic anchors, Transients peak across mid-punch, Noise rises smoothly into air.
            const double sineHarm = 0.55 * std::pow(0.5 + 0.5 * std::cos(u * 38.0), 4.0) * (1.0 - 0.55 * u) +
                                    0.45 * std::exp(-0.5 * std::pow((u - 0.14) / 0.10, 2.0));
            const double transBurst =
                0.58 * std::exp(-0.5 * std::pow((u - 0.46) / 0.20, 2.0)) * (0.65 + 0.35 * std::sin(time_ * 9.0));
            const double noiseAir = 0.48 * std::pow(u, 1.35) + 0.12;
            visuals_.specA[static_cast<std::size_t>(b)] = static_cast<float>(std::clamp(sineHarm * 0.92, 0.02, 0.95));
            visuals_.specB[static_cast<std::size_t>(b)] = static_cast<float>(std::clamp(transBurst * 0.85, 0.02, 0.92));
            visuals_.specC[static_cast<std::size_t>(b)] = static_cast<float>(std::clamp(noiseAir * 0.82, 0.02, 0.88));
        } else if (mode == SplitMode::msSub) {
            const double lp = std::abs(law::lr4Lp(hz, law::clampSplitLowHz(lowHz, 48000.0), 48000.0));
            visuals_.specA[static_cast<std::size_t>(b)] = static_cast<float>(total * lp);
            visuals_.specB[static_cast<std::size_t>(b)] = static_cast<float>(total * (1.0 - lp) * 0.65);
            visuals_.specC[static_cast<std::size_t>(b)] = static_cast<float>(total * (1.0 - lp) * 0.48);
        } else {
            visuals_.specA[static_cast<std::size_t>(b)] = static_cast<float>(total * 0.82);
            visuals_.specB[static_cast<std::size_t>(b)] = static_cast<float>(total * 0.64);
            visuals_.specC[static_cast<std::size_t>(b)] = static_cast<float>(total * 0.46);
        }
    }

    LutAdaa2Table table;
    table.build(lutCurve_);
    const double probeIn = sounding_ ? (0.62 * std::sin(time_ * 3.7)) : 0.0;
    visuals_.lutProbeIn = static_cast<float>(probeIn);
    visuals_.lutProbeOut = static_cast<float>(table.eval(probeIn));
    visuals_.centroidFollow = static_cast<float>(src[ModSource::centroid]);
    visuals_.fluxFollow = static_cast<float>(src[ModSource::flux]);
    visuals_.peakDbLeft = sounding_ ? -6.4f : -100.0f;
    visuals_.peakDbRight = sounding_ ? -6.8f : -100.0f;
    visuals_.rms = sounding_ ? 0.36f : 0.0f;
    visuals_.gainReductionDb = (sounding_ && params_.on(ParamId::limit)) ? 1.4f : 0.0f;
}

} // namespace bn::ui
