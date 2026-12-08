// SPDX-License-Identifier: AGPL-3.0-or-later
#include "fake_model.h"

#include "ln/dsp_law.h"

#include <hba/core/note_name.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace ln::ui {

namespace {
constexpr float kTwoPi = 6.2831853f;
}

FakeModel::FakeModel(double time) : time_(time) {
    // What the processor keeps: an on-render step in the session, and a steady CPU figure.
    renderQuality = [this] { return renderStep_; };
    setRenderQuality = [this](int step) { renderStep_ = step; };
    cpuLoad = [] { return 0.064f; };
    synthPrintPeaks(2);
    hasPrint_ = true;
    generation_ = 2;
    printLabel_ = "GEN 2 \xc2\xb7 F1 \xc2\xb7 2b";
    compute();
}

void FakeModel::synthPrintPeaks(int gen) {
    for (int i = 0; i < PrintBuffer::kWaveformPoints; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(PrintBuffer::kWaveformPoints - 1);
        const float env = std::sin(3.14159265f * u);
        const float g = static_cast<float>(gen);
        const float mod = 0.55f + 0.35f * std::sin(u * kTwoPi * (2.5f + 0.8f * g) + 0.6f * g) +
                          0.16f * std::cos(u * kTwoPi * (7.0f + g));
        printPeaks_[static_cast<std::size_t>(i)] =
            std::clamp(0.18f + 0.78f * std::abs(mod) * (0.45f + 0.55f * env), 0.08f, 0.96f);
    }
}

void FakeModel::triggerPrint(bool stackGeneration) {
    hasPrint_ = true;
    ++printRevision_;
    generation_ = (stackGeneration && generation_ >= 2) ? (generation_ + 1) : 2;
    printRoot_ = soundingMidiFor(29, params_);
    const int barIdx = std::clamp(params_.choice(ParamId::printBars), 0, 2);
    const int bars = kPrintBarCounts[static_cast<std::size_t>(barIdx)];
    printLabel_ = "GEN " + std::to_string(generation_) + " \xc2\xb7 " + hba::core::midiNoteName(printRoot_, false) +
                  " \xc2\xb7 " + std::to_string(bars) + "b";
    synthPrintPeaks(generation_);
    compute();
}

void FakeModel::stepBackPrint() {
    if (generation_ > 2) {
        --generation_;
        ++printRevision_;
        const int barIdx = std::clamp(params_.choice(ParamId::printBars), 0, 2);
        const int bars = kPrintBarCounts[static_cast<std::size_t>(barIdx)];
        printLabel_ = "GEN " + std::to_string(generation_) + " \xc2\xb7 " + hba::core::midiNoteName(printRoot_, false) +
                      " \xc2\xb7 " + std::to_string(bars) + "b";
        synthPrintPeaks(generation_);
        compute();
    }
}

void FakeModel::clearPrint() {
    hasPrint_ = false;
    ++printRevision_;
    generation_ = 0;
    printLabel_ = "GEN 1 LIVE";
    printPeaks_.fill(0.0f);
    compute();
}

void FakeModel::compute() {
    const auto t = static_cast<float>(time_);
    const double quarters = time_ * 172.0 / 60.0;
    ModSourceValues sources = restingSources(params_, 0.92, 29);
    auto& mod = visuals_.mod;
    for (int m = 0; m < kModCount; ++m) {
        const LaneClock clock{quarters, quarters, time_, time_};
        const auto send = modSend(params_, curves_, m, clock);
        sources[static_cast<std::size_t>(modulatorSource(m))] = send;
        mod.modValue[static_cast<std::size_t>(m)] = static_cast<float>(send);
        mod.modPhase[static_cast<std::size_t>(m)] = static_cast<float>(modPhase(params_, m, clock));
        const auto lt = modTime(params_, m);
        mod.modTime[static_cast<std::size_t>(m)] = lt;
        mod.modClock[static_cast<std::size_t>(m)] = lt.tempo() ? quarters : time_;
    }
    for (int s = 0; s < kModSourceCount; ++s)
        mod.source[static_cast<std::size_t>(s)] = static_cast<float>(sources[static_cast<std::size_t>(s)]);
    for (int i = 0; i < kModSlotCount; ++i) {
        const auto& r = routes_[static_cast<std::size_t>(i)];
        mod.route[static_cast<std::size_t>(i)] = static_cast<float>(routeSend(r, sources));
    }
    const Params played = modulated(params_, routes_, sources);
    for (int p = 0; p < kParamCount; ++p)
        mod.effective[static_cast<std::size_t>(p)] = played.values[static_cast<std::size_t>(p)];

    for (int v = 0; v < 7; ++v)
        visuals_.voicePhases[static_cast<std::size_t>(v)] =
            std::fmod(0.14f * static_cast<float>(v) + t * (0.45f + 0.08f * static_cast<float>(v)), 1.0f);

    const float subLvl = played[ParamId::subLevel];
    const float drive = played[ParamId::drive];
    for (int i = 0; i < Visuals::kScopePoints; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(Visuals::kScopePoints - 1);
        const float ph = kTwoPi * 2.0f * u;
        const float sub = std::sin(ph) * subLvl * 0.55f;
        const float reese = std::tanh((0.6f * std::sin(ph * 2.0f + t * 2.2f) + 0.4f * std::sin(ph * 5.0f - t * 1.4f)) *
                                      (1.2f + 3.2f * drive)) *
                            0.42f;
        visuals_.subScope[static_cast<std::size_t>(i)] = gate_ ? sub : 0.0f;
        visuals_.scope[static_cast<std::size_t>(i)] = gate_ ? std::clamp(sub + reese, -0.95f, 0.95f) : 0.0f;
    }

    const float width = played[ParamId::width];
    for (int i = 0; i < Visuals::kGonioPoints; ++i) {
        const float ph = kTwoPi * 3.0f * static_cast<float>(i) / Visuals::kGonioPoints;
        const float mid = 0.58f * std::sin(ph);
        const float side = 0.36f * width * std::sin(ph * 2.3f + 0.8f);
        visuals_.gonioLeft[static_cast<std::size_t>(i)] = gate_ ? mid + side : 0.0f;
        visuals_.gonioRight[static_cast<std::size_t>(i)] = gate_ ? mid - side : 0.0f;
    }
    visuals_.correlation = gate_ ? (0.95f - 0.65f * width) : 0.0f;

    const float f1 = played[ParamId::filt1Hz];
    for (int i = 0; i < Visuals::kSpectrumBands; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(Visuals::kSpectrumBands - 1);
        const float hz = 20.0f * std::pow(1000.0f, u);
        const float sub = -10.0f - 38.0f * std::abs(std::log2(hz / 43.65f));
        const float body = -18.0f - 12.0f * std::max(0.0f, std::log2(hz / std::max(f1, 80.0f)));
        visuals_.spectrumDb[static_cast<std::size_t>(i)] = gate_ ? std::max({sub, body, -88.0f}) : -100.0f;
    }

    visuals_.peakDbLeft = gate_ ? -2.8f : -100.0f;
    visuals_.peakDbRight = gate_ ? -2.7f : -100.0f;
    visuals_.rms = gate_ ? 0.54f : 0.0f;
    visuals_.subPeak = gate_ ? 0.62f * subLvl : 0.0f;
    visuals_.gainReductionDb = gate_ ? -1.2f : 0.0f;
    visuals_.note = gate_ ? 29 : -1;
    visuals_.hz = 43.6535f;
    visuals_.activeVoices = gate_ ? 1 : 0;
    visuals_.gate = gate_;
    visuals_.padActive = params_.on(ParamId::padTouch) || params_.on(ParamId::padHold);
    visuals_.bpm = 172.0;
    visuals_.sampleRate = 48000.0;
    visuals_.oversampling = 4;

    visuals_.hasPrint = hasPrint_;
    visuals_.generation = generation_;
    visuals_.printRootMidi = printRoot_;
    visuals_.activeGrainCount = 0;
    if (hasPrint_) {
        const float span = std::clamp(played[ParamId::strataSpan], 0.05f, 1.0f);
        const float pos = std::clamp(played[ParamId::strataPos], 0.0f, 1.0f);
        const bool isFreeze = (params_.choice(ParamId::strataDir) == static_cast<int>(StrataDir::freeze));
        if (isFreeze) {
            const float gSec = static_cast<float>(
                law::grainDurationSec(played[ParamId::grainLen], params_.on(ParamId::grainSync), visuals_.bpm));
            const float bufSec = 2.79f; // 2 bars @ 172 BPM
            const float refFrac = std::clamp(gSec / bufSec, 0.015f, 0.60f);
            const float maxOrigin = std::max(0.0f, 1.0f - refFrac);
            const float origin = pos * maxOrigin;
            const float scanLen = std::min(maxOrigin, span);
            const float scanLo = (origin + scanLen <= maxOrigin) ? origin : std::max(0.0f, maxOrigin - scanLen);
            const float stretch = played[ParamId::grainStretch];
            const bool scanning = std::abs(stretch) > 1.0e-3f;
            float spawnNorm = origin;
            if (gate_ && scanning && scanLen > 1.0e-4f) {
                float rel = (origin - scanLo) + t * stretch / bufSec;
                if (rel > scanLen || rel < 0.0f)
                    rel -= std::floor(rel / scanLen) * scanLen;
                spawnNorm = std::clamp(scanLo + rel, 0.0f, maxOrigin);
            }
            if (scanning) {
                visuals_.loopStartNorm = scanLo;
                visuals_.loopEndNorm = std::min(1.0f, scanLo + scanLen + refFrac);
            } else {
                visuals_.loopStartNorm = spawnNorm;
                visuals_.loopEndNorm = std::min(1.0f, spawnNorm + refFrac);
            }
            visuals_.playheadNorm = gate_ ? spawnNorm : visuals_.loopStartNorm;
            if (gate_ && played[ParamId::genMix] > 1.0e-4f) {
                const float ovl = std::clamp(played[ParamId::grainOverlap], 0.25f, 8.0f);
                const float shape = std::clamp(played[ParamId::grainShape], 0.0f, 1.0f);
                const float spray = std::clamp(played[ParamId::grainSpray], 0.0f, 1.0f);
                const float rev = std::clamp(played[ParamId::grainReverse], 0.0f, 1.0f);
                const float spread = std::clamp(played[ParamId::grainSpread], 0.0f, 1.0f);
                const int nGrains =
                    std::clamp(static_cast<int>(std::ceil(ovl)), 1, TelemetrySnapshot::kMaxVisualGrains);
                for (int gi = 0; gi < nGrains; ++gi) {
                    const float ph = std::fmod(
                        t / std::max(0.02f, gSec) + static_cast<float>(gi) / static_cast<float>(nGrains), 1.0f);
                    const float env = static_cast<float>(law::grainWindow(ph, shape));
                    const float side = (gi & 1) ? 1.0f : -1.0f;
                    const float weyl = std::fmod(static_cast<float>(gi + 1) * 0.61803399f, 1.0f);
                    const bool isRev = rev >= 0.999f || (rev > 0.01f && weyl < rev);
                    const float sprayOff = (weyl - 0.5f) * 2.0f * spray * spray * 0.28f;
                    const float dir = isRev ? -1.0f : 1.0f;
                    auto& gv = visuals_.grains[static_cast<std::size_t>(gi)];
                    gv.posNorm = std::clamp(visuals_.playheadNorm + sprayOff + dir * ph * refFrac, 0.0f, 1.0f);
                    gv.env = env;
                    gv.pan = side * (0.45f + 0.55f * weyl) * spread;
                    gv.dir = dir;
                }
                visuals_.activeGrainCount = nGrains;
            }
        } else {
            visuals_.loopStartNorm = pos * (1.0f - span);
            visuals_.loopEndNorm = std::min(1.0f, visuals_.loopStartNorm + span);
            if (gate_)
                visuals_.playheadNorm = visuals_.loopStartNorm +
                                        std::fmod(t * 0.28f, 1.0f) * (visuals_.loopEndNorm - visuals_.loopStartNorm);
            else
                visuals_.playheadNorm = std::clamp(visuals_.playheadNorm, visuals_.loopStartNorm, visuals_.loopEndNorm);
        }
    } else {
        visuals_.loopStartNorm = 0.0f;
        visuals_.loopEndNorm = 1.0f;
        visuals_.playheadNorm = 0.0f;
    }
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
    curves_ = preset.curves;
    macroNames_ = preset.macroNames;
    name_ = preset.name;
    if (preset.autoPrint || preset.params[ParamId::genMix] > 0.01f) {
        hasPrint_ = true;
        generation_ = 2 + preset.printStacks;
        printRoot_ = preset.printRoot;
        const int barIdx = std::clamp(params_.choice(ParamId::printBars), 0, 2);
        const int bars = kPrintBarCounts[static_cast<std::size_t>(barIdx)];
        printLabel_ = "GEN " + std::to_string(generation_) + " \xc2\xb7 " + hba::core::midiNoteName(printRoot_, false) +
                      " \xc2\xb7 " + std::to_string(bars) + "b";
        synthPrintPeaks(generation_);
    } else {
        hasPrint_ = false;
        generation_ = 0;
        printLabel_ = "GEN 1 LIVE";
        printPeaks_.fill(0.0f);
    }
    ++printRevision_;
    compute();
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
    const int n = static_cast<int>(bank_.size());
    loadPreset(((at + delta) % n + n) % n);
}

bool FakeModel::loadFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    auto preset = parsePreset(ss.str());
    if (!preset)
        return false;
    load(*preset);
    return true;
}

void FakeModel::loadBank(const std::string& presetPath) {
    namespace fs = std::filesystem;
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(fs::path(presetPath).parent_path()))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    bank_.clear();
    for (const auto& f : files) {
        std::ifstream in(f);
        std::stringstream ss;
        ss << in.rdbuf();
        if (auto preset = parsePreset(ss.str()))
            bank_.push_back(std::move(*preset));
    }
    std::stable_sort(bank_.begin(), bank_.end(),
                     [](const Preset& a, const Preset& b) { return a.category < b.category; });
}

} // namespace ln::ui
