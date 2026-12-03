// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cd/ui/fake_model.h"

#include "cd/dsp_law.h"

#include <hba/dsp/control.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace cd::ui {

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
    undoStack_.push_back({params_, routes_, curves_, macroNames_, presetName_});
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

void FakeModel::end(ParamId) { --openGestures_; }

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
    for (const auto& p : bank_)
        out.push_back({p.name, p.category});
    return out;
}

bool FakeModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return false;
    const auto& preset = bank_[static_cast<std::size_t>(index)];
    key = 0x517cc1b727220a95ULL ^ (static_cast<std::uint64_t>(index) * 2654435761ULL);
    job = [preset] {
        std::array<float, 24> print{};
        const double force = static_cast<double>(preset.params[ParamId::force]);
        const double parting = static_cast<double>(preset.params[ParamId::parting]);
        const double subLock = static_cast<double>(preset.params[ParamId::subLock]);
        const double loHz = static_cast<double>(preset.params[ParamId::focusLowHz]);
        const double hiHz = static_cast<double>(preset.params[ParamId::focusHighHz]);
        const double partHz = static_cast<double>(preset.params[ParamId::partFreqHz]);
        for (int b = 0; b < 24; ++b) {
            const double hz = law::kBarkCentersHz[static_cast<std::size_t>(b)];
            const double fMask = law::focusBandMask(hz, loHz, hiHz, 48000.0);
            const double pMask = law::partingFreqMask(hz, partHz);
            const double energy = (b < 2 ? 0.35 + 0.55 * subLock : 0.0) +
                                  fMask * (0.25 + 0.45 * std::abs(force) + 0.35 * parting * pMask);
            print[static_cast<std::size_t>(b)] = static_cast<float>(std::clamp(energy, 0.08, 0.96));
        }
        return print;
    };
    return true;
}

void FakeModel::loadPreset(int index) {
    if (index < 0 || index >= static_cast<int>(bank_.size()))
        return;
    pushUndo();
    const float prevTrig = params_[ParamId::triggerSource];
    const float prevSend = params_[ParamId::peerSendBus];
    const float prevRole = params_[ParamId::peerRole];
    currentPreset_ = index;
    const auto& p = bank_[static_cast<std::size_t>(index)];
    params_ = p.params;
    params_[ParamId::triggerSource] = prevTrig;
    params_[ParamId::peerSendBus] = prevSend;
    params_[ParamId::peerRole] = prevRole;
    routes_ = p.routes;
    curves_ = p.curves;
    macroNames_ = p.macroNames;
    presetName_ = p.name;
    compute();
}

void FakeModel::stepPreset(int delta) {
    if (bank_.empty())
        return;
    const int n = static_cast<int>(bank_.size());
    const int cur = currentPreset_ < 0 ? 0 : currentPreset_;
    loadPreset(((cur + delta) % n + n) % n);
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
    compute();
}

void FakeModel::copyAB() { otherSlot_ = {params_, routes_, curves_, macroNames_, presetName_}; }

void FakeModel::undo() {
    if (undoStack_.empty())
        return;
    redoStack_.push_back({params_, routes_, curves_, macroNames_, presetName_});
    const auto snap = undoStack_.back();
    undoStack_.pop_back();
    params_ = snap.params;
    routes_ = snap.routes;
    curves_ = snap.curves;
    macroNames_ = snap.macroNames;
    presetName_ = snap.name;
    compute();
}

void FakeModel::redo() {
    if (redoStack_.empty())
        return;
    undoStack_.push_back({params_, routes_, curves_, macroNames_, presetName_});
    const auto snap = redoStack_.back();
    redoStack_.pop_back();
    params_ = snap.params;
    routes_ = snap.routes;
    curves_ = snap.curves;
    macroNames_ = snap.macroNames;
    presetName_ = snap.name;
    compute();
}

void FakeModel::compute() {
    visuals_.sounding = sounding_;
    visuals_.keyActive = sounding_;
    visuals_.bpm = 136.0;
    visuals_.sampleRate = 48000.0;
    const int fft = stftSizeFor(params_);
    const int os = oversampleFactorFor(params_);
    visuals_.osFactor = os;
    const int osLat = os == 4 ? 5 : (os == 2 ? 4 : 1);
    visuals_.latencySamples = fft + osLat + 99;

    const double beats = time_ * (visuals_.bpm / 60.0);
    LaneClock clk{};
    clk.hostPpq = beats;
    clk.notePpq = beats;
    clk.freeSec = time_;
    clk.noteSec = time_;

    // Deterministic live acoustic Force-Field detector telemetry matching cd::law!
    const auto wrapDeg = [](double d) {
        while (d > 180.0)
            d -= 360.0;
        while (d <= -180.0)
            d += 360.0;
        return d;
    };
    const double rawErrDeg = sounding_ ? (126.0 + 14.0 * std::sin(time_ * 1.9)) : 0.0;
    const double lock = static_cast<double>(params_[ParamId::subLock]);
    const double manPhase = static_cast<double>(params_[ParamId::subPhaseDeg]);
    const double polFlipDeg = params_.choice(ParamId::subPolarity) == 1 ? 180.0 : 0.0;
    const double lockedErrDeg = sounding_ ? wrapDeg((1.0 - lock) * rawErrDeg + manPhase + polFlipDeg) : 0.0;
    const double coh = sounding_ ? (0.86 + 0.08 * std::sin(time_ * 3.1)) : 0.0;

    ModValues src{};
    const double kEnv = sounding_ ? (0.58 + 0.24 * std::sin(time_ * 5.2)) : 0.0;
    const double collPk = sounding_ ? (0.64 + 0.20 * std::cos(time_ * 4.1)) : 0.0;
    src[ModSource::keyEnv] = kEnv;
    src[ModSource::collision] = collPk;
    src[ModSource::phaseErr] = std::clamp(rawErrDeg / 180.0, -1.0, 1.0);
    src[ModSource::centroid] = sounding_ ? (0.48 + 0.12 * std::sin(time_ * 2.3)) : 0.0;
    src[ModSource::flux] = sounding_ ? (0.30 + 0.22 * std::abs(std::sin(time_ * 6.4))) : 0.0;
    for (int k = 0; k < kMacroCount; ++k)
        src[cd::macroSource(k)] = static_cast<double>(params_[cd::macroParam(k)]);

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
        double val = applyMod(d, static_cast<double>(params_[pid]), sums.values[i]);
        if (pid == ParamId::force)
            val = std::clamp(val + 0.45 * static_cast<double>(params_[ParamId::perfX]), -1.0, 1.0);
        else if (pid == ParamId::parting)
            val = std::clamp(val + 0.45 * static_cast<double>(params_[ParamId::perfY]), 0.0, 1.0);
        visuals_.playedDests[i] = static_cast<float>(val);
    }
    for (std::size_t s = 0; s < kModSlotCount; ++s) {
        const auto& r = routes_[s];
        visuals_.routeLevels[s] =
            r.active() ? static_cast<float>(hba::dsp::mapSource(r.map, src[r.source], modSourceInfo(r.source).bipolar) *
                                            static_cast<double>(r.amount))
                       : 0.0f;
    }

    // Populate exact 24-Bark spectral collision, carve/attract dB, and stereo parting profiles!
    const double effForce = std::clamp(
        static_cast<double>(params_[ParamId::force]) + 0.45 * static_cast<double>(params_[ParamId::perfX]), -1.0, 1.0);
    const double effPart = std::clamp(
        static_cast<double>(params_[ParamId::parting]) + 0.45 * static_cast<double>(params_[ParamId::perfY]), 0.0, 1.0);
    const double loHz = static_cast<double>(params_[ParamId::focusLowHz]);
    const double hiHz = static_cast<double>(params_[ParamId::focusHighHz]);
    const double partHz = static_cast<double>(params_[ParamId::partFreqHz]);
    const double tiltDb = static_cast<double>(params_[ParamId::keyTilt]);
    const double duckFloor = static_cast<double>(params_[ParamId::duckFloorDb]);
    const double attractCeil = static_cast<double>(params_[ParamId::attractCeilDb]);
    const double sensLin = hba::dsp::dbToGain(static_cast<double>(params_[ParamId::sensitivity]));

    double maxGr = 0.0;
    for (int b = 0; b < kBarkCount; ++b) {
        const auto bu = static_cast<std::size_t>(b);
        if (!sounding_) {
            visuals_.barkMain[bu] = 0.0f;
            visuals_.barkKey[bu] = 0.0f;
            visuals_.barkGainDb[bu] = 0.0f;
            visuals_.barkPart[bu] = 0.0f;
            visuals_.barkCollision[bu] = 0.0f;
            continue;
        }
        const double u = static_cast<double>(b) / static_cast<double>(kBarkCount - 1);
        const double hz = law::kBarkCentersHz[bu];

        // Rich full-range Main (sub anchor + warm harmonic pad/bass body + airy sheen)
        const double mProfile = 0.82 * std::exp(-0.5 * std::pow((u - 0.06) / 0.10, 2.0)) +
                                0.68 * std::exp(-0.5 * std::pow((u - 0.36) / 0.18, 2.0)) +
                                0.48 * std::exp(-0.5 * std::pow((u - 0.72) / 0.18, 2.0)) +
                                0.05 * std::sin(u * 14.0 + time_ * 2.5);
        // Sculpted Key (kick punch at 55 Hz + vocal/snare presence core at 700 Hz..3.5 kHz)
        const double kProfile = 0.76 * std::exp(-0.5 * std::pow((u - 0.04) / 0.07, 2.0)) +
                                0.78 * std::exp(-0.5 * std::pow((u - 0.44) / 0.13, 2.0)) +
                                0.56 * std::exp(-0.5 * std::pow((u - 0.68) / 0.11, 2.0)) +
                                0.04 * std::cos(u * 11.0 + time_ * 3.4);

        const double fMask = law::focusBandMask(hz, loHz, hiHz, 48000.0);
        const double tGain = law::keyTiltGain(hz, tiltDb);
        const double pMask = law::partingFreqMask(hz, partHz);
        const double kScaled = std::max(0.0, kProfile) * sensLin * tGain * 0.14;
        const double kSq = kScaled * kScaled;
        const double press = fMask * (kSq / (kSq + 0.032 * 0.032));

        visuals_.barkMain[bu] = static_cast<float>(std::clamp(mProfile, 0.04, 0.94));
        visuals_.barkKey[bu] = static_cast<float>(std::clamp(kProfile, 0.03, 0.92));
        visuals_.barkCollision[bu] = static_cast<float>(std::clamp(press * mProfile * 1.15, 0.0, 1.0));
        const double gDb = effForce < 0.0 ? duckFloor * (-effForce) * press : attractCeil * effForce * press;
        visuals_.barkGainDb[bu] = static_cast<float>(gDb);
        visuals_.barkPart[bu] = static_cast<float>(std::clamp(effPart * press * pMask, 0.0, 1.0));
        if (gDb < 0.0)
            maxGr = std::max(maxGr, -gDb);
    }

    visuals_.rawPhaseErrDeg = static_cast<float>(rawErrDeg);
    visuals_.lockedPhaseErrDeg = static_cast<float>(lockedErrDeg);
    visuals_.appliedPhaseDeg = static_cast<float>(wrapDeg(-lock * rawErrDeg + manPhase + polFlipDeg));
    visuals_.subCoherence = static_cast<float>(coh);
    visuals_.subDuckDb = sounding_ ? static_cast<float>(params_[ParamId::subDuck] * 9.5f) : 0.0f;
    visuals_.keyEnv = static_cast<float>(kEnv);
    visuals_.collisionPeak = static_cast<float>(collPk);
    visuals_.centroidFollow = static_cast<float>(src[ModSource::centroid]);
    visuals_.fluxFollow = static_cast<float>(src[ModSource::flux]);

    // Populate live Peer Field Bus demo badges for crisp snapshot visualization.
    visuals_.peerActive = {sounding_, sounding_, false, false};
    visuals_.peerRole = {static_cast<int>(PeerRole::kick), static_cast<int>(PeerRole::vocal),
                         static_cast<int>(PeerRole::pad), static_cast<int>(PeerRole::bus)};
    visuals_.peerRms = {sounding_ ? 0.62f : 0.0f, sounding_ ? 0.48f : 0.0f, 0.0f, 0.0f};

    visuals_.peakDbLeft = sounding_ ? -6.2f : -100.0f;
    visuals_.peakDbRight = sounding_ ? -6.6f : -100.0f;
    visuals_.rms = sounding_ ? 0.38f : 0.0f;
    visuals_.gainReductionDb =
        sounding_ ? static_cast<float>(std::max(maxGr, static_cast<double>(visuals_.subDuckDb))) : 0.0f;
}

} // namespace cd::ui
