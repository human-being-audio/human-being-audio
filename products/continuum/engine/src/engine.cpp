// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cn/engine.h"

#include "cn/dsp_law.h"

#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/sample_exchange.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transient_split.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace cn {

namespace {

constexpr double kPi = hba::dsp::kPi;
constexpr double kTwoPi = hba::dsp::kTwoPi;
constexpr int kMaxCaptureRing = kMaxGiantFftSize;

inline float princArg(float rad) noexcept HBA_NONBLOCKING {
    float x = rad;
    constexpr float kPiF = static_cast<float>(kPi);
    constexpr float kTwoPiF = static_cast<float>(kTwoPi);
    // Fast bounded phase wrap (never loops unbounded on extreme values)
    const float k = std::floor((x + kPiF) / kTwoPiF);
    x -= k * kTwoPiF;
    return x;
}

inline float catmullRom(float y0, float y1, float y2, float y3, float t) noexcept HBA_NONBLOCKING {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * ((2.0f * y1) + (-y0 + y2) * t + (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3) * t2 +
                   (-y0 + 3.0f * y1 - 3.0f * y2 + y3) * t3);
}

// A new sculpture fades in over this long, from the one it replaces (or from silence).
constexpr double kSculptFadeSec = 0.04;

// One sample of a sculpture's loop. Bar-locked, its position is the transport's place in the phrase; free, it is
// `freePhase`. `scrub` (0..1) offsets either. Returns the loop position read.
inline double readSculptLoop(const SculptBuffer& buf, bool barLocked, double curBeat, double freePhase, double scrub,
                             float& outL, float& outR) noexcept HBA_NONBLOCKING {
    const int len = buf.length;
    const double phraseBeats =
        buf.phraseBeats > 0.05 ? buf.phraseBeats : static_cast<double>(std::max(1, buf.bars)) * 4.0;
    double normPos = std::fmod(freePhase + scrub, 1.0);
    if (barLocked) {
        const double wrappedBeat = std::fmod(std::fmod(curBeat, phraseBeats) + phraseBeats, phraseBeats);
        normPos = std::fmod(wrappedBeat / phraseBeats + scrub, 1.0);
    }
    const double fIdx = normPos * static_cast<double>(len);
    const int idx0 = std::clamp(static_cast<int>(std::floor(fIdx)), 0, len - 1);
    const int idxM1 = (idx0 + len - 1) % len;
    const int idx1 = (idx0 + 1) % len;
    const int idx2 = (idx0 + 2) % len;
    const float frac = static_cast<float>(fIdx - static_cast<double>(idx0));
    const auto at = [](const std::vector<float>& v, int i) noexcept HBA_NONBLOCKING {
        return v[static_cast<std::size_t>(i)];
    };
    outL = catmullRom(at(buf.left, idxM1), at(buf.left, idx0), at(buf.left, idx1), at(buf.left, idx2), frac);
    outR = catmullRom(at(buf.right, idxM1), at(buf.right, idx0), at(buf.right, idx1), at(buf.right, idx2), frac);
    return normPos;
}

inline float binToLogNorm(float bin, int fftSize, double sampleRate) noexcept HBA_NONBLOCKING {
    const double hz = std::max(20.0, static_cast<double>(bin) * sampleRate / static_cast<double>(fftSize));
    const double minL = std::log2(32.0);
    const double maxL = std::log2(std::min(18000.0, 0.48 * sampleRate));
    return static_cast<float>(std::clamp((std::log2(hz) - minL) / std::max(0.1, maxL - minL), 0.0, 1.0));
}

// Deterministic built-in audition stems, so presets play standalone or on a stopped DAW track. Zero-allocation.
struct AuditionSynth {
    double sampleRate = 48000.0;
    double phase1 = 0.0;
    double phase2 = 0.0;
    double phase3 = 0.0;
    double subPhase = 0.0;
    std::array<double, 4> chordPhases{};
    std::uint32_t rng = 0x13579bdfu;
    hba::dsp::SvfState lpL{}, lpR{};
    hba::dsp::SvfState hatHp{};

    void prepare(double sr) noexcept HBA_NONBLOCKING {
        sampleRate = std::max(sr, 8000.0);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        phase1 = phase2 = phase3 = subPhase = 0.0;
        for (auto& x : chordPhases)
            x = 0.0;
        rng = 0x13579bdfu;
        lpL.reset();
        lpR.reset();
        hatHp.reset();
    }

    double nextNoise() noexcept HBA_NONBLOCKING {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<double>(static_cast<std::int32_t>(rng)) * (1.0 / 2147483648.0);
    }

    void processSample(AuditionLoop loop, double barBeat, double bpm, float& outL,
                       float& outR) noexcept HBA_NONBLOCKING {
        outL = outR = 0.0f;
        if (loop == AuditionLoop::off)
            return;

        const double dt = 1.0 / sampleRate;
        const double beatIn2Bars = std::fmod(std::max(0.0, barBeat), 8.0);
        const double beatInBar = std::fmod(beatIn2Bars, 4.0);
        const double secPerBeat = 60.0 / std::clamp(bpm, 40.0, 260.0);

        switch (loop) {
        case AuditionLoop::neuroBass: {
            // Gritty dark Reese bass progression (F1 -> G#1 -> G1 -> C1) with rich stereo detune & sub anchor
            constexpr std::array<double, 4> kNotes{29.0, 32.0, 31.0, 24.0};
            const int step = std::clamp(static_cast<int>(beatIn2Bars * 0.5), 0, 3);
            const double f0 = hba::dsp::midiToHz(kNotes[static_cast<std::size_t>(step)]);
            phase1 += f0 * 0.994 * dt;
            phase2 += f0 * 1.006 * dt;
            phase3 += f0 * 2.003 * dt;
            subPhase += f0 * dt;
            phase1 -= std::floor(phase1);
            phase2 -= std::floor(phase2);
            phase3 -= std::floor(phase3);
            subPhase -= std::floor(subPhase);

            const double saw1 = 2.0 * phase1 - 1.0;
            const double saw2 = 2.0 * phase2 - 1.0;
            const double saw3 = 2.0 * phase3 - 1.0;
            const double sub = std::sin(kTwoPi * subPhase);
            const double lfo = 0.5 + 0.5 * std::sin(kTwoPi * beatIn2Bars * 0.25);
            const double cut = 260.0 + 1850.0 * lfo * lfo;
            const auto c = hba::dsp::SvfCoefs::make(cut, 2.1, sampleRate);
            const double rawL = std::tanh(1.6 * (0.55 * saw1 + 0.45 * saw2 + 0.35 * saw3));
            const double rawR = std::tanh(1.6 * (0.45 * saw1 + 0.55 * saw2 - 0.35 * saw3));
            const double fltL = lpL.lowpass(c, rawL);
            const double fltR = lpR.lowpass(c, rawR);
            outL = static_cast<float>(0.34 * sub + 0.38 * fltL);
            outR = static_cast<float>(0.34 * sub + 0.38 * fltR);
            break;
        }
        case AuditionLoop::drumBreak: {
            // Punchy 16th-note two-step breakbeat (Kick 0, 10; Snare 4, 12; Ghost 7, 9, 15; Hats every 8th/16th)
            const double stepF = beatInBar * 4.0;
            const int step = std::clamp(static_cast<int>(std::floor(stepF)), 0, 15);
            const double stepAge = (stepF - static_cast<double>(step)) * (secPerBeat * 0.25);
            double sigL = 0.0;
            double sigR = 0.0;

            if (step == 0 || step == 10) {
                const double env = std::exp(-stepAge / 0.095);
                const double fKick = 52.0 + 190.0 * std::exp(-stepAge / 0.014);
                subPhase += fKick * dt;
                subPhase -= std::floor(subPhase);
                const double kSig = std::tanh(1.8 * env * std::sin(kTwoPi * subPhase));
                sigL += 0.62 * kSig;
                sigR += 0.62 * kSig;
            }
            const bool mainSnare = (step == 4 || step == 12);
            const bool ghostSnare = (step == 7 || step == 9 || step == 15);
            if (mainSnare || ghostSnare) {
                const double gain = mainSnare ? 0.52 : 0.20;
                const double bodyEnv = std::exp(-stepAge / (mainSnare ? 0.065 : 0.032));
                const double wireEnv = std::exp(-stepAge / (mainSnare ? 0.110 : 0.045));
                phase1 += (185.0 + 110.0 * std::exp(-stepAge / 0.009)) * dt;
                phase1 -= std::floor(phase1);
                const double body = bodyEnv * std::sin(kTwoPi * phase1);
                const double nL = nextNoise();
                const double nR = nextNoise();
                const auto c = hba::dsp::SvfCoefs::make(mainSnare ? 2600.0 : 3400.0, 0.9, sampleRate);
                const double wireL = wireEnv * lpL.highpass(c, nL);
                const double wireR = wireEnv * lpR.highpass(c, nR);
                sigL += gain * (0.65 * body + 0.72 * wireL);
                sigR += gain * (0.65 * body + 0.72 * wireR);
            }
            // Crisp stereo hi-hats on every 16th with accents on 8ths
            {
                const double hatGain = (step % 2 == 0) ? 0.20 : 0.10;
                const double hatEnv = std::exp(-stepAge / ((step == 2 || step == 14) ? 0.060 : 0.022));
                const double n = nextNoise();
                const auto hc = hba::dsp::SvfCoefs::make(7800.0, 1.1, sampleRate);
                const double h = hatGain * hatEnv * hatHp.highpass(hc, n);
                const double pan = (step & 1) ? 0.22 : -0.22;
                sigL += h * (1.0 - pan);
                sigR += h * (1.0 + pan);
            }
            outL = static_cast<float>(sigL);
            outR = static_cast<float>(sigR);
            break;
        }
        case AuditionLoop::choirPad: {
            // Lush minor-9th chord pad (F minor 9 -> Db maj9)
            constexpr std::array<std::array<double, 4>, 2> kChords{{
                {53.0, 60.0, 63.0, 67.0},
                {49.0, 56.0, 60.0, 63.0},
            }};
            const int chordIdx = beatIn2Bars < 4.0 ? 0 : 1;
            const auto& notes = kChords[static_cast<std::size_t>(chordIdx)];
            double sL = 0.0;
            double sR = 0.0;
            for (int v = 0; v < 4; ++v) {
                const double f = hba::dsp::midiToHz(notes[static_cast<std::size_t>(v)]);
                const double vib = 1.0 + 0.0025 * std::sin(kTwoPi * (beatIn2Bars * 0.5 + 0.21 * v));
                chordPhases[static_cast<std::size_t>(v)] += f * vib * dt;
                chordPhases[static_cast<std::size_t>(v)] -= std::floor(chordPhases[static_cast<std::size_t>(v)]);
                const double p = chordPhases[static_cast<std::size_t>(v)];
                const double voice =
                    0.55 * std::sin(kTwoPi * p) + 0.30 * std::sin(2.0 * kTwoPi * p) + 0.15 * std::sin(3.0 * kTwoPi * p);
                const double pan = -0.55 + 0.36 * static_cast<double>(v);
                sL += voice * (0.5 - 0.35 * pan);
                sR += voice * (0.5 + 0.35 * pan);
            }
            const auto c =
                hba::dsp::SvfCoefs::make(2400.0 + 1200.0 * std::sin(kTwoPi * beatIn2Bars * 0.125), 0.9, sampleRate);
            outL = static_cast<float>(0.38 * lpL.lowpass(c, sL));
            outR = static_cast<float>(0.38 * lpR.lowpass(c, sR));
            break;
        }
        case AuditionLoop::pluckArp: {
            // Crisp resonant 16th-note melodic arp (F minor pentatonic / 9th)
            constexpr std::array<double, 8> kArp{53.0, 60.0, 63.0, 67.0, 70.0, 67.0, 63.0, 56.0};
            const double stepF = beatInBar * 4.0;
            const int step = std::clamp(static_cast<int>(std::floor(stepF)), 0, 15);
            const double age = (stepF - static_cast<double>(step)) * (secPerBeat * 0.25);
            const double f = hba::dsp::midiToHz(kArp[static_cast<std::size_t>(step % 8)]);
            phase1 += f * dt;
            phase2 += f * 1.004 * dt;
            phase1 -= std::floor(phase1);
            phase2 -= std::floor(phase2);
            const double ampEnv = std::exp(-age / 0.085);
            const double filtEnv = std::exp(-age / 0.040);
            const double cut = 480.0 + 5200.0 * filtEnv;
            const auto c = hba::dsp::SvfCoefs::make(cut, 2.4, sampleRate);
            const double s1 = (2.0 * phase1 - 1.0) * ampEnv;
            const double s2 = (2.0 * phase2 - 1.0) * ampEnv;
            const double pan = ((step % 4) - 1.5) * 0.22;
            outL = static_cast<float>(0.42 * lpL.lowpass(c, s1) * (1.0 - pan));
            outR = static_cast<float>(0.42 * lpR.lowpass(c, s2) * (1.0 + pan));
            break;
        }
        case AuditionLoop::off:
            break;
        }
    }
};

// Uniform partitioned overlap-save stereo convolver (UPOLS). Zero-allocation; its impulse latency is one partition,
// fftSize / 2 samples.
struct UpolsConvolver {
    hba::dsp::RealFft<kMaxFftSize> fft{};
    int fftSize = 2048;
    int partLen = 1024;
    int numBins = 1025;
    int blockPos = 0;
    int fdlHead = 0;

    std::array<float, kMaxFftSize / 2> prevInL{};
    std::array<float, kMaxFftSize / 2> prevInR{};
    std::array<float, kMaxFftSize / 2> currInL{};
    std::array<float, kMaxFftSize / 2> currInR{};
    std::array<float, kMaxFftSize / 2> outBufL{};
    std::array<float, kMaxFftSize / 2> outBufR{};

    // Frequency-domain delay line: [kCorpusPartitions][kMaxFftBins]
    std::array<std::array<float, kMaxFftBins>, kCorpusPartitions> fdlReL{};
    std::array<std::array<float, kMaxFftBins>, kCorpusPartitions> fdlImL{};
    std::array<std::array<float, kMaxFftBins>, kCorpusPartitions> fdlReR{};
    std::array<std::array<float, kMaxFftBins>, kCorpusPartitions> fdlImR{};

    // Scratch buffers (inline, zero heap allocation!)
    std::array<float, kMaxFftSize> timeL{};
    std::array<float, kMaxFftSize> timeR{};
    std::array<float, kMaxFftSize> scratchRe{};
    std::array<float, kMaxFftSize> scratchIm{};
    std::array<float, kMaxFftBins> accReL{};
    std::array<float, kMaxFftBins> accImL{};
    std::array<float, kMaxFftBins> accReR{};
    std::array<float, kMaxFftBins> accImR{};
    float envInPow = 1.0e-4f;
    float envOutPow = 1.0e-4f;
    float heldTargetMakeup = 1.0f;
    float makeupSmooth = 1.0f;

    void prepare(int newFftSize) noexcept HBA_NONBLOCKING {
        fft.prepare(newFftSize);
        fftSize = fft.size();
        partLen = fftSize / 2;
        numBins = fft.numBins();
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        blockPos = 0;
        fdlHead = 0;
        for (auto& x : prevInL)
            x = 0.0f;
        for (auto& x : prevInR)
            x = 0.0f;
        for (auto& x : currInL)
            x = 0.0f;
        for (auto& x : currInR)
            x = 0.0f;
        for (auto& x : outBufL)
            x = 0.0f;
        for (auto& x : outBufR)
            x = 0.0f;
        envInPow = 1.0e-4f;
        envOutPow = 1.0e-4f;
        heldTargetMakeup = 1.0f;
        makeupSmooth = 1.0f;
        for (int p = 0; p < kCorpusPartitions; ++p) {
            for (auto& x : fdlReL[static_cast<std::size_t>(p)])
                x = 0.0f;
            for (auto& x : fdlImL[static_cast<std::size_t>(p)])
                x = 0.0f;
            for (auto& x : fdlReR[static_cast<std::size_t>(p)])
                x = 0.0f;
            for (auto& x : fdlImR[static_cast<std::size_t>(p)])
                x = 0.0f;
        }
    }

    int latencySamples() const noexcept HBA_NONBLOCKING { return partLen; }

    void processSample(float inL, float inR, const CorpusBank* bank, float effX, float effY, float kernelLenMs,
                       float damp01, float stereoDecor01, double sampleRate, float& outL, float& outR,
                       std::array<float, kCorpusCellCount>& cellWeightsOut) noexcept HBA_NONBLOCKING {
        const auto pos = static_cast<std::size_t>(blockPos);
        outL = outBufL[pos];
        outR = outBufR[pos];
        currInL[pos] = std::isfinite(inL) ? inL : 0.0f;
        currInR[pos] = std::isfinite(inR) ? inR : 0.0f;
        ++blockPos;
        if (blockPos < partLen)
            return;

        blockPos = 0;

        // Overlap-save input frame: [prevIn | currIn]
        for (int i = 0; i < partLen; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            timeL[ui] = prevInL[ui];
            timeR[ui] = prevInR[ui];
            timeL[static_cast<std::size_t>(partLen + i)] = currInL[ui];
            timeR[static_cast<std::size_t>(partLen + i)] = currInR[ui];
            prevInL[ui] = currInL[ui];
            prevInR[ui] = currInR[ui];
        }

        // Advance FDL and compute 2-for-1 stereo forward FFT
        fdlHead = (fdlHead + 1) % kCorpusPartitions;
        const auto head = static_cast<std::size_t>(fdlHead);
        fft.forwardStereo(timeL.data(), timeR.data(), fdlReL[head].data(), fdlImL[head].data(), fdlReR[head].data(),
                          fdlImR[head].data(), scratchRe.data(), scratchIm.data());

        if (bank == nullptr || !bank->valid() || bank->fftSize != fftSize) {
            // Identity pass-through at exact latency if bank unavailable
            for (int i = 0; i < partLen; ++i) {
                const auto ui = static_cast<std::size_t>(i);
                outBufL[ui] = prevInL[ui];
                outBufR[ui] = prevInR[ui];
            }
            return;
        }

        const float gx = std::clamp(effX, 0.0f, 1.0f) * static_cast<float>(kCorpusGridSize - 1);
        const float gy = std::clamp(effY, 0.0f, 1.0f) * static_cast<float>(kCorpusGridSize - 1);
        const int x0 = std::clamp(static_cast<int>(std::floor(gx)), 0, kCorpusGridSize - 2);
        const int y0 = std::clamp(static_cast<int>(std::floor(gy)), 0, kCorpusGridSize - 2);
        const float fx = gx - static_cast<float>(x0);
        const float fy = gy - static_cast<float>(y0);

        const int i00 = y0 * kCorpusGridSize + x0;
        const int i10 = y0 * kCorpusGridSize + (x0 + 1);
        const int i01 = (y0 + 1) * kCorpusGridSize + x0;
        const int i11 = (y0 + 1) * kCorpusGridSize + (x0 + 1);
        const float w00 = (1.0f - fx) * (1.0f - fy);
        const float w10 = fx * (1.0f - fy);
        const float w01 = (1.0f - fx) * fy;
        const float w11 = fx * fy;

        for (auto& x : cellWeightsOut)
            x = 0.0f;
        cellWeightsOut[static_cast<std::size_t>(i00)] = w00;
        cellWeightsOut[static_cast<std::size_t>(i10)] = w10;
        cellWeightsOut[static_cast<std::size_t>(i01)] = w01;
        cellWeightsOut[static_cast<std::size_t>(i11)] = w11;

        const auto& g00 = bank->cells[static_cast<std::size_t>(i00)];
        const auto& g10 = bank->cells[static_cast<std::size_t>(i10)];
        const auto& g01 = bank->cells[static_cast<std::size_t>(i01)];
        const auto& g11 = bank->cells[static_cast<std::size_t>(i11)];

        for (auto& x : accReL)
            x = 0.0f;
        for (auto& x : accImL)
            x = 0.0f;
        for (auto& x : accReR)
            x = 0.0f;
        for (auto& x : accImR)
            x = 0.0f;

        // Exponential decay shaping across partitions driven by `kernelLenMs` (8..240 ms) & `damp01`,
        // expressed strictly in physical Hz and seconds so 44.1 / 48 / 96 / 192 kHz and 1024/2048 pt match!
        const double safeSr = std::max(sampleRate, 8000.0);
        const float partSec = static_cast<float>(static_cast<double>(partLen) / safeSr);
        const float partMs = partSec * 1000.0f;
        const float tauMs = std::max(4.0f, kernelLenMs * 0.55f);
        const float damp = std::clamp(damp01, 0.0f, 1.0f);
        const float binToNorm24k = static_cast<float>(safeSr / (static_cast<double>(fftSize) * 24000.0));
        const float stereoMix = std::clamp(stereoDecor01, 0.0f, 1.0f);

        float weightEnergy = 0.0f;
        for (int p = 0; p < kCorpusPartitions; ++p) {
            const float pDecay = p == 0 ? 1.0f : std::exp(-(static_cast<float>(p) * partMs) / tauMs);
            if (pDecay < 0.008f)
                break;
            weightEnergy += pDecay * pDecay;
            const int slot = (fdlHead - p + kCorpusPartitions) % kCorpusPartitions;
            const auto& xReL = fdlReL[static_cast<std::size_t>(slot)];
            const auto& xImL = fdlImL[static_cast<std::size_t>(slot)];
            const auto& xReR = fdlReR[static_cast<std::size_t>(slot)];
            const auto& xImR = fdlImR[static_cast<std::size_t>(slot)];
            const std::size_t off = static_cast<std::size_t>(p * numBins);
            // Matches 48 kHz / 2048-pt (partSec = 21.333 ms -> 2.4 / 0.021333 = 112.5) across all sample rates!
            const float dampTimeScale = 1.6f + 112.5f * (static_cast<float>(p) * partSec);
            const bool hasDamp = damp > 1.0e-6f;
            const float stepDecay = hasDamp ? std::exp(-dampTimeScale * damp * binToNorm24k) : 1.0f;
            const float kneeDamp = hasDamp ? std::exp(-dampTimeScale * damp) : 1.0f;
            const int kneeBin =
                hasDamp ? static_cast<int>(std::floor(1.0f / std::max(binToNorm24k, 1.0e-9f))) : numBins;
            float hfDamp = 1.0f;

            for (int b = 0; b < numBins; ++b) {
                const auto ub = static_cast<std::size_t>(b);
                const std::size_t idx = off + ub;
                // Sample-rate invariant HF damping referenced to 24 kHz (1.0 at damp == 0)
                if (hasDamp && b > 0)
                    hfDamp = (b <= kneeBin) ? (hfDamp * stepDecay) : kneeDamp;
                const float gain = pDecay * hfDamp;

                const float hReL =
                    (w00 * g00.realL[idx] + w10 * g10.realL[idx] + w01 * g01.realL[idx] + w11 * g11.realL[idx]) * gain;
                const float hImL =
                    (w00 * g00.imagL[idx] + w10 * g10.imagL[idx] + w01 * g01.imagL[idx] + w11 * g11.imagL[idx]) * gain;
                const float hReRraw =
                    (w00 * g00.realR[idx] + w10 * g10.realR[idx] + w01 * g01.realR[idx] + w11 * g11.realR[idx]) * gain;
                const float hImRraw =
                    (w00 * g00.imagR[idx] + w10 * g10.imagR[idx] + w01 * g01.imagR[idx] + w11 * g11.imagR[idx]) * gain;

                // Blend stereo difference via stereoDecor01 (0 = dual-mono matched, 1 = full stereo IR)
                const float hReR = hReL + stereoMix * (hReRraw - hReL);
                const float hImR = hImL + stereoMix * (hImRraw - hImL);

                accReL[ub] += xReL[ub] * hReL - xImL[ub] * hImL;
                accImL[ub] += xReL[ub] * hImL + xImL[ub] * hReL;
                accReR[ub] += xReR[ub] * hReR - xImR[ub] * hImR;
                accImR[ub] += xReR[ub] * hImR + xImR[ub] * hReR;
            }
        }

        // Normalize convolution RMS compensation smoothly so short vs long kernels stay consistent in loudness!
        const float normComp = 1.0f / std::sqrt(std::max(0.45f, weightEnergy * 0.65f));
        for (int b = 0; b < numBins; ++b) {
            const auto ub = static_cast<std::size_t>(b);
            accReL[ub] *= normComp;
            accImL[ub] *= normComp;
            accReR[ub] *= normComp;
            accImR[ub] *= normComp;
        }

        // Inverse stereo FFT & extract exact linear overlap-save second half [partLen .. fftSize-1]
        fft.inverseStereo(accReL.data(), accImL.data(), accReR.data(), accImR.data(), timeL.data(), timeR.data());

        // Gentle bounded RMS gain-staging lock across the 2D Corpus Map, updated ONLY while active input
        // drives the convolver (holding steady during quiet tails so reverb/modal decay NEVER pumps or chokes!).
        float blkInPow = 0.0f;
        float blkOutPow = 0.0f;
        for (int i = 0; i < partLen; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const auto oi = static_cast<std::size_t>(partLen + i);
            blkInPow += prevInL[ui] * prevInL[ui] + prevInR[ui] * prevInR[ui];
            blkOutPow += timeL[oi] * timeL[oi] + timeR[oi] * timeR[oi];
        }
        blkInPow /= static_cast<float>(2 * partLen);
        blkOutPow /= static_cast<float>(2 * partLen);
        const float envCoef = static_cast<float>(hba::dsp::onePoleCoef(0.065, static_cast<double>(partSec)));
        const float makeupCoef = static_cast<float>(hba::dsp::onePoleCoef(0.055, static_cast<double>(partSec)));
        if (blkInPow > 1.0e-5f) {
            envInPow += envCoef * (blkInPow - envInPow);
            envOutPow += envCoef * (blkOutPow - envOutPow);
            if (envOutPow > 1.0e-9f)
                heldTargetMakeup = std::clamp(std::sqrt(envInPow / envOutPow), 0.65f, 2.2f);
        }
        const float g0 = makeupSmooth;
        const float g1 = makeupSmooth + makeupCoef * (heldTargetMakeup - makeupSmooth);
        makeupSmooth = g1;
        const float invPart = 1.0f / static_cast<float>(std::max(1, partLen - 1));
        for (int i = 0; i < partLen; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const float g = g0 + (g1 - g0) * (static_cast<float>(i) * invPart);
            outBufL[ui] = timeL[static_cast<std::size_t>(partLen + i)] * g;
            outBufR[ui] = timeR[static_cast<std::size_t>(partLen + i)] * g;
        }
    }
};

using BuiltinCorpora = std::array<CorpusBank, static_cast<std::size_t>(CorpusWorld::count)>;

// Builds the eight worlds, each on a core of its own where the machine has them: no world reads another, so the set
// is the same however many threads build it. The caller waits for all of them, and builds too.
void buildWorlds(BuiltinCorpora& set, int fftSize, double sampleRate) {
    constexpr int worlds = static_cast<int>(CorpusWorld::count);
    std::atomic<int> next{0};
    std::mutex failureMutex;
    std::exception_ptr failure;
    const auto buildUntilNoneLeft = [&] {
        try {
            for (int w = next.fetch_add(1); w < worlds; w = next.fetch_add(1))
                set[static_cast<std::size_t>(w)] = buildBuiltinCorpus(static_cast<CorpusWorld>(w), fftSize, sampleRate);
        } catch (...) {
            next.store(worlds);
            const std::lock_guard lock(failureMutex);
            if (!failure)
                failure = std::current_exception();
        }
    };

    const int helpers = std::clamp(static_cast<int>(std::thread::hardware_concurrency()), 1, worlds) - 1;
    std::vector<std::thread> threads;
    threads.reserve(static_cast<std::size_t>(helpers));
    try {
        for (int i = 0; i < helpers; ++i)
            threads.emplace_back(buildUntilNoneLeft);
    } catch (const std::system_error&) {
        // The machine would not start another thread: this one builds whatever the started ones leave.
    }
    buildUntilNoneLeft();
    for (auto& thread : threads)
        thread.join();
    if (failure)
        std::rethrow_exception(failure);
}

// The eight built-in worlds depend on nothing but the FFT size and the rate, and are most of a second's work, so
// every engine in the process at the same two plays one set, which lasts as long as any of them holds it.
std::shared_ptr<const BuiltinCorpora> sharedBuiltinCorpora(int fftSize, double sampleRate) {
    static std::mutex mutex;
    static std::map<std::pair<int, double>, std::weak_ptr<const BuiltinCorpora>> sets;
    const std::lock_guard lock(mutex);
    std::erase_if(sets, [](const auto& entry) { return entry.second.expired(); });
    auto& slot = sets[{fftSize, sampleRate}];
    if (auto built = slot.lock())
        return built;
    auto built = std::make_shared<BuiltinCorpora>();
    buildWorlds(*built, fftSize, sampleRate);
    slot = built;
    return built;
}

// What an engine that was never prepared reads: eight banks with no kernels.
const BuiltinCorpora& noBuiltinCorpora() {
    static const BuiltinCorpora none{};
    return none;
}

} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int fftSize = 2048;
    int numBins = 1025;
    int hopSize = 512;

    // Built-in precomputed minimum-phase 6x6 corpus worlds. An engine keeps the set of each FFT size it has played at
    // its rate (1024, then 2048), so switching Quality back costs nothing; the audio thread reads the current one.
    std::array<std::shared_ptr<const BuiltinCorpora>, 2> builtinSets{};
    double builtinSampleRate = 0.0;
    const BuiltinCorpora* builtinCorpora = &noBuiltinCorpora();
    std::mutex publishMutex; // Serializes non-RT producer threads publishing into single-producer SampleExchange
    hba::dsp::SampleExchange<CorpusHandle> userCorpusExchange{};
    hba::dsp::SampleExchange<SculptHandle> sculptExchange{};
    hba::dsp::SampleExchange<CaptureBHandle> captureBExchange{};

    hba::dsp::StereoStft<kMaxFftSize> stft{};
    UpolsConvolver upols{};
    AuditionSynth audition{};

    // Exact latency alignment delay lines (coreLatency = fftSize + fftSize / 2)
    hba::dsp::DelayLine<double> dryDelayL{}, dryDelayR{};
    hba::dsp::DelayLine<double> subDelayL{}, subDelayR{};
    hba::dsp::DelayLine<double> transDelayL{}, transDelayR{};
    hba::dsp::DelayLine<double> bodyDelayL{}, bodyDelayR{};     // Exact delayed coreInL/R (no LR4 subtraction error!)
    hba::dsp::DelayLine<double> sculptDelayL{}, sculptDelayR{}; // Exact coreLatency alignment for Sculpt playback
    hba::dsp::DelayLine<double> otPadDelayL{}, otPadDelayR{};   // +fftSize/2 for Transport mode
    hba::dsp::DelayLine<double> corpusPadDelayL{}, corpusPadDelayR{}; // +fftSize for Corpus mode

    hba::dsp::Lr4Split subSplitL{}, subSplitR{};
    hba::dsp::Lr4Split sculptSubSplitL{}, sculptSubSplitR{};
    hba::dsp::TransientSplit transSplit{};
    hba::dsp::SvfState postSvfL{}, postSvfR{};
    law::TiltState tiltL{}, tiltR{};
    hba::dsp::Limiter limiter{};

    // Always-on bar-locked stereo capture ring (allocated ONCE at construction — never reallocated!)
    std::vector<float> captureRingL = std::vector<float>(static_cast<std::size_t>(kMaxCaptureRing), 0.0f);
    std::vector<float> captureRingR = std::vector<float>(static_cast<std::size_t>(kMaxCaptureRing), 0.0f);
    std::atomic<std::uint64_t> captureSeq{0}; // Odd while audio thread writes; even when quiescent
    std::atomic<int> captureWritePos{0};
    std::atomic<int> captureFilled{0};

    // Real-time Capture B inline snapshot (for one-click audio-thread spectral freeze to Target B)
    std::array<float, kMaxFftBins> inlineCapBMag{};
    std::array<float, kMaxFftBins> inlineCapBIpd{};
    bool hasInlineCapB = false;
    std::atomic<bool> captureBRequest{false};

    std::array<float, kMaxFftBins> frozenAMag{};
    std::array<float, kMaxFftBins> frozenAFreq{};
    std::array<float, kMaxFftBins> frozenAIpd{};
    std::array<float, kMaxFftBins> frozenAIld{};
    bool frozenAValid = false;

    // Optimal Transport per-bin phase & frequency reassignment state (zero-alloc fixed arrays!)
    std::array<float, kMaxFftBins> prevPhiA{};
    std::array<float, kMaxFftBins> prevPhiB{};
    std::array<float, kMaxFftBins> synthPsi{};
    std::array<float, kMaxFftBins> fbMag{};
    std::array<float, kMaxFftBins> prevMagA{}; // For spectral flux audio follower

    // Optimal Transport hop scratch arrays (zero heap allocation!)
    std::array<float, kMaxFftBins> magA{};
    std::array<float, kMaxFftBins> freqA{};
    std::array<float, kMaxFftBins> ipdA{};
    std::array<float, kMaxFftBins> ildA{};
    std::array<float, kMaxFftBins> magB{};
    std::array<float, kMaxFftBins> freqB{};
    std::array<float, kMaxFftBins> ipdB{};
    std::array<float, kMaxFftBins> ildB{};
    std::array<float, kMaxFftBins> origReL{};
    std::array<float, kMaxFftBins> origImL{};
    std::array<float, kMaxFftBins> origReR{};
    std::array<float, kMaxFftBins> origImR{};
    std::array<float, kMaxFftBins> cdfA{};
    std::array<float, kMaxFftBins> cdfB{};
    std::array<float, kMaxFftBins> envA{};
    std::array<float, kMaxFftBins> envB{};
    std::array<float, kMaxFftBins> outMagAcc{};
    std::array<float, kMaxFftBins> outMassSum{};
    std::array<float, kMaxFftBins> outFreqSum{};
    std::array<float, kMaxFftBins> outIpdSin{};
    std::array<float, kMaxFftBins> outIpdCos{};
    std::array<float, kMaxFftBins> outIldSum{};
    std::array<float, kMaxFftBins> outPhase{};
    std::array<float, kMaxFftBins> lockedPhase{};

    // Per-sample parameter smoothers (eliminate zipper noise & toggle clicks; snapped on first sample after reset!)
    hba::dsp::Smoother mixSmooth{};
    hba::dsp::Smoother outGainSmooth{};
    hba::dsp::Smoother widthSmooth{};
    hba::dsp::Smoother morphSmooth{};
    hba::dsp::Smoother cascadeBalSmooth{};
    hba::dsp::Smoother transBypassSmooth{};
    hba::dsp::Smoother filterGSmooth{};
    hba::dsp::Smoother filterKSmooth{};
    hba::dsp::Smoother tiltGSmooth{};
    hba::dsp::Smoother tiltLowSmooth{};
    hba::dsp::Smoother tiltHighSmooth{};
    hba::dsp::Smoother subSplitGSmooth{};
    hba::dsp::Smoother subShieldSmooth{};
    hba::dsp::Smoother limitAmtSmooth{};
    hba::dsp::Smoother sculptPosCosSmooth{};
    hba::dsp::Smoother sculptPosSinSmooth{};
    int lastEngineMode = -1;
    double modeFade = 1.0;
    bool prevRunStft = false;
    bool prevRunUpols = false;

    std::array<int, TelemetrySnapshot::kSpecBins> specBinStart{};
    std::array<int, TelemetrySnapshot::kSpecBins> specBinEnd{};
    std::array<double, kMaxFftBins> log2BinHz{};

    ModCurves modCurves = defaultModCurves();
    ModRoutes routes = defaultRoutes();
    std::array<double, kModCount> prevModSend{};
    hba::dsp::LaneClock modClock{};
    double freeClockSec = 0.0;
    double noteElapsedPpq = 0.0;
    double noteElapsedSec = 0.0;
    double noteReleasePpq = -1.0;
    bool noteReleased = false;
    double auditionBeat = 0.0;
    double sculptPlayPhase = 0.0;
    double sculptFade = 1.0;      // 0..1 from the previous sculpture to the current one; 1 = no fade running
    bool heardSinceReset = false; // a sculpture arriving before anything is heard starts in place, no fade
    int activeMidiNote = 45;      // A2 (110 Hz) default internal bank pitch
    double pitchBendSt = 0.0;
    double modWheel = 0.0;
    double aftertouch = 0.0;

    double envFollower = 0.0;
    double centroidFollower = 0.5;
    double fluxFollower = 0.0;
    double roughnessFollower = 0.3;
    double subCorrSmooth = 1.0;
    double animTimeSec = 0.0;

    TelemetrySnapshot telemetry{};

    void prepare(double sr, int /*maxBlock*/, int requestedFft) {
        sampleRate = std::isfinite(sr) ? std::clamp(sr, 8000.0, 384000.0) : 48000.0;
        fftSize = (requestedFft <= 1024) ? 1024 : 2048;
        numBins = fftSize / 2 + 1;
        hopSize = fftSize / 4;

        stft.prepare(fftSize);
        upols.prepare(fftSize);
        audition.prepare(sampleRate);
        limiter.prepare(sampleRate);

        const int coreLatency = fftSize + fftSize / 2;
        dryDelayL.prepare(coreLatency);
        dryDelayR.prepare(coreLatency);
        subDelayL.prepare(coreLatency);
        subDelayR.prepare(coreLatency);
        transDelayL.prepare(coreLatency);
        transDelayR.prepare(coreLatency);
        bodyDelayL.prepare(coreLatency);
        bodyDelayR.prepare(coreLatency);
        sculptDelayL.prepare(coreLatency);
        sculptDelayR.prepare(coreLatency);
        otPadDelayL.prepare(fftSize / 2);
        otPadDelayR.prepare(fftSize / 2);
        corpusPadDelayL.prepare(fftSize);
        corpusPadDelayR.prepare(fftSize);

        transSplit.prepare(sampleRate);

        const double minLog = std::log2(32.0);
        const double maxLog = std::log2(std::min(18000.0, 0.48 * sampleRate));
        const double span = std::max(0.1, maxLog - minLog);
        for (int i = 0; i < TelemetrySnapshot::kSpecBins; ++i) {
            const double t0 = static_cast<double>(i) / static_cast<double>(TelemetrySnapshot::kSpecBins);
            const double t1 = static_cast<double>(i + 1) / static_cast<double>(TelemetrySnapshot::kSpecBins);
            const double f0 = std::exp2(minLog + t0 * span);
            const double f1 = std::exp2(minLog + t1 * span);
            const int b0 = std::clamp(static_cast<int>(std::floor(f0 * fftSize / sampleRate)), 1, numBins - 2);
            const int b1 = std::clamp(static_cast<int>(std::ceil(f1 * fftSize / sampleRate)), b0 + 1, numBins - 1);
            specBinStart[static_cast<std::size_t>(i)] = b0;
            specBinEnd[static_cast<std::size_t>(i)] = b1;
        }
        const double binHz = sampleRate / static_cast<double>(fftSize);
        log2BinHz.fill(0.0);
        for (int k = 1; k < numBins; ++k)
            log2BinHz[static_cast<std::size_t>(k)] = std::log2(static_cast<double>(k) * binHz);

        // The built-in worlds, off the audio thread. A host that prepares again at the same FFT size and rate (each
        // time it activates the plug-in, or changes its block size) builds nothing.
        if (builtinSampleRate != sampleRate) {
            builtinSets = {};
            builtinSampleRate = sampleRate;
        }
        auto& set = builtinSets[fftSize == 1024 ? 0 : 1];
        if (set == nullptr)
            set = sharedBuiltinCorpora(fftSize, sampleRate);
        builtinCorpora = set.get();

        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        stft.reset();
        upols.reset();
        audition.reset();
        limiter.reset();
        dryDelayL.clear();
        dryDelayR.clear();
        subDelayL.clear();
        subDelayR.clear();
        transDelayL.clear();
        transDelayR.clear();
        bodyDelayL.clear();
        bodyDelayR.clear();
        sculptDelayL.clear();
        sculptDelayR.clear();
        otPadDelayL.clear();
        otPadDelayR.clear();
        corpusPadDelayL.clear();
        corpusPadDelayR.clear();
        subSplitL.reset();
        subSplitR.reset();
        sculptSubSplitL.reset();
        sculptSubSplitR.reset();
        transSplit.reset();
        postSvfL.reset();
        postSvfR.reset();
        tiltL.reset();
        tiltR.reset();
        noteElapsedPpq = 0.0;
        noteElapsedSec = 0.0;
        noteReleasePpq = -1.0;
        noteReleased = false;
        const auto seq = captureSeq.load(std::memory_order_relaxed);
        captureSeq.store(seq + 1, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        captureWritePos.store(0, std::memory_order_relaxed);
        captureFilled.store(0, std::memory_order_relaxed);
        captureSeq.store(seq + 2, std::memory_order_release);

        for (auto& x : prevPhiA)
            x = 0.0f;
        for (auto& x : prevPhiB)
            x = 0.0f;
        for (auto& x : synthPsi)
            x = 0.0f;
        for (auto& x : fbMag)
            x = 0.0f;
        for (auto& x : prevMagA)
            x = 0.0f;
        for (auto& x : frozenAIld)
            x = 0.0f;
        frozenAValid = false;
        mixSmooth.reset();
        outGainSmooth.reset();
        widthSmooth.reset();
        morphSmooth.reset();
        cascadeBalSmooth.reset();
        transBypassSmooth.reset();
        filterGSmooth.reset();
        filterKSmooth.reset();
        tiltGSmooth.reset();
        tiltLowSmooth.reset();
        tiltHighSmooth.reset();
        subSplitGSmooth.reset();
        subShieldSmooth.reset();
        limitAmtSmooth.reset();
        sculptPosCosSmooth.reset();
        sculptPosSinSmooth.reset();
        lastEngineMode = -1;
        modeFade = 1.0;
        prevRunStft = false;
        prevRunUpols = false;
        for (auto& x : prevModSend)
            x = 0.0;
        freeClockSec = 0.0;
        auditionBeat = 0.0;
        sculptPlayPhase = 0.0;
        sculptFade = 1.0;
        heardSinceReset = false;
        envFollower = 0.0;
        centroidFollower = 0.5;
        fluxFollower = 0.0;
        roughnessFollower = 0.3;
        subCorrSmooth = 1.0;
        animTimeSec = 0.0;
    }

    int latencySamples() const noexcept HBA_NONBLOCKING { return fftSize + fftSize / 2 + limiter.latency(); }

    // Generates one of the curated Target B spectral distributions of TargetBank.
    void fillInternalTargetBank(TargetBank bank, double rootHz, double animSec) noexcept HBA_NONBLOCKING {
        for (auto& x : magB)
            x = 0.0f;
        for (auto& x : ipdB)
            x = 0.0f;
        const double binHz = sampleRate / static_cast<double>(fftSize);
        const auto addPeak = [&](double hz, double amp, double bwBins, double stereoPhase) noexcept HBA_NONBLOCKING {
            if (hz < 25.0 || hz > 0.46 * sampleRate || amp <= 0.0)
                return;
            const double centerBin = hz / binHz;
            const int b0 = std::max(1, static_cast<int>(std::floor(centerBin - 3.0 * bwBins)));
            const int b1 = std::min(numBins - 2, static_cast<int>(std::ceil(centerBin + 3.0 * bwBins)));
            const double inv2Sig = 0.5 / std::max(0.25, bwBins * bwBins);
            for (int b = b0; b <= b1; ++b) {
                const double d = static_cast<double>(b) - centerBin;
                const float g = static_cast<float>(amp * std::exp(-d * d * inv2Sig));
                const auto ub = static_cast<std::size_t>(b);
                if (g > magB[ub]) {
                    magB[ub] = g;
                    ipdB[ub] = static_cast<float>(stereoPhase);
                } else {
                    magB[ub] += g * 0.35f;
                }
            }
        };

        const double breath = 1.0 + 0.008 * std::sin(kTwoPi * 0.35 * animSec);
        const double f0 = std::clamp(rootHz * breath, 36.0, 880.0);

        switch (bank) {
        case TargetBank::glassChoir: {
            // Minor-9th choral chord with 3 singing vocal formants
            constexpr std::array<double, 4> kChord{1.0, 1.1892, 1.4983, 1.7818};
            for (int n = 0; n < 4; ++n) {
                const double noteHz = f0 * 2.0 * kChord[static_cast<std::size_t>(n)];
                for (int h = 1; h <= 14; ++h) {
                    const double hz = noteHz * static_cast<double>(h);
                    const double f1 = std::exp(-std::pow((hz - 420.0) / 160.0, 2.0));
                    const double f2 = 0.85 * std::exp(-std::pow((hz - 1050.0) / 280.0, 2.0));
                    const double f3 = 0.65 * std::exp(-std::pow((hz - 2650.0) / 550.0, 2.0));
                    const double amp = (0.20 + f1 + f2 + f3) / std::pow(static_cast<double>(h), 0.72);
                    addPeak(hz, amp, 1.15, (n & 1 ? 0.55 : -0.55));
                }
            }
            break;
        }
        case TargetBank::bowedBrass: {
            // Rich warm brass harmonic series with bell formant 550-1500 Hz
            for (int h = 1; h <= 24; ++h) {
                const double hz = f0 * static_cast<double>(h);
                const double bell = 1.0 + 1.4 * std::exp(-std::pow((hz - 920.0) / 480.0, 2.0));
                const double amp = bell / std::pow(static_cast<double>(h), 0.85);
                addPeak(hz, amp, 1.05, (h & 1 ? 0.25 : -0.25));
            }
            break;
        }
        case TargetBank::metalGong: {
            // Kirchhoff circular bronze plate inharmonic modal cluster
            constexpr std::array<double, 12> kModes{1.0,  1.59, 2.14, 2.30, 2.65, 2.92,
                                                    3.16, 3.60, 4.06, 4.58, 5.42, 6.75};
            for (std::size_t m = 0; m < kModes.size(); ++m) {
                const double hz = f0 * 1.5 * kModes[m];
                const double amp = 1.0 / std::pow(static_cast<double>(m + 1), 0.45);
                addPeak(hz, amp, 1.25, ((m & 1) ? 0.85 : -0.85));
                addPeak(hz * 1.011, amp * 0.65, 1.1, ((m & 1) ? -0.65 : 0.65));
            }
            break;
        }
        case TargetBank::vocalFormant: {
            // Expressive morphing vowel triad (Ah -> Oh -> Ee drift)
            const double morphV = 0.5 + 0.5 * std::sin(kTwoPi * 0.22 * animSec);
            const double f1 = 730.0 * (1.0 - morphV) + 320.0 * morphV;
            const double f2 = 1090.0 * (1.0 - morphV) + 2150.0 * morphV;
            const double f3 = 2440.0 * (1.0 - morphV) + 2950.0 * morphV;
            for (int h = 1; h <= 28; ++h) {
                const double hz = f0 * static_cast<double>(h);
                const double v1 = 1.3 * std::exp(-std::pow((hz - f1) / 140.0, 2.0));
                const double v2 = 1.0 * std::exp(-std::pow((hz - f2) / 210.0, 2.0));
                const double v3 = 0.6 * std::exp(-std::pow((hz - f3) / 320.0, 2.0));
                addPeak(hz, 0.08 + v1 + v2 + v3, 1.1, 0.20 * std::sin(static_cast<double>(h)));
            }
            break;
        }
        case TargetBank::neuroGrowl: {
            // Aggressive DnB formant ridges with notched mid-scoop and biting upper harmonics
            constexpr std::array<double, 6> kBands{140.0, 420.0, 1180.0, 2450.0, 4400.0, 7200.0};
            constexpr std::array<double, 6> kAmps{1.15, 0.95, 1.10, 0.85, 0.65, 0.45};
            for (std::size_t i = 0; i < kBands.size(); ++i)
                addPeak(kBands[i] * (f0 / 110.0), kAmps[i], 2.2 + 0.8 * static_cast<double>(i), (i & 1 ? 0.65 : -0.65));
            break;
        }
        case TargetBank::crystalBell: {
            // Glistening upper-register tubular chimes
            constexpr std::array<double, 9> kBell{1.0, 2.0, 2.756, 4.0, 5.404, 6.72, 8.93, 11.4, 14.2};
            for (std::size_t i = 0; i < kBell.size(); ++i)
                addPeak(f0 * 3.0 * kBell[i], 1.0 / (1.0 + 0.25 * static_cast<double>(i)), 1.05, (i & 1 ? 0.95 : -0.95));
            break;
        }
        case TargetBank::foleyWood: {
            // Marimba / hollow wood cavity modes
            constexpr std::array<double, 7> kWood{1.0, 2.75, 3.98, 6.2, 9.2, 13.5, 18.0};
            for (std::size_t i = 0; i < kWood.size(); ++i)
                addPeak(f0 * 2.0 * kWood[i], 1.1 / std::pow(static_cast<double>(i + 1), 0.75), 1.4,
                        (i & 1 ? 0.40 : -0.40));
            break;
        }
        case TargetBank::tapeSwarm: {
            // Lush detuned fifth + octave string machine swarm
            constexpr std::array<double, 6> kSwarm{1.0, 1.5, 2.0, 3.0, 4.0, 6.0};
            for (std::size_t i = 0; i < kSwarm.size(); ++i) {
                const double base = f0 * 1.5 * kSwarm[i];
                addPeak(base * 0.992, 0.85 / (1.0 + 0.2 * static_cast<double>(i)), 1.5, -0.75);
                addPeak(base * 1.008, 0.85 / (1.0 + 0.2 * static_cast<double>(i)), 1.5, 0.75);
            }
            break;
        }
        case TargetBank::harmonicOrgan: {
            // Drawbar Hammond stacked partials (1, 2, 3, 4, 6, 8, 12, 16)
            constexpr std::array<double, 8> kDraw{1.0, 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, 16.0};
            constexpr std::array<double, 8> kLvl{1.0, 0.85, 0.75, 0.90, 0.55, 0.70, 0.40, 0.35};
            for (std::size_t i = 0; i < kDraw.size(); ++i)
                addPeak(f0 * 2.0 * kDraw[i], kLvl[i], 1.0, (i & 1 ? 0.30 : -0.30));
            break;
        }
        case TargetBank::subResonator:
        default: {
            // Heavy fifth + octave low harmonic pillar pulling highs into weighty bass
            constexpr std::array<double, 6> kSub{0.5, 1.0, 1.5, 2.0, 3.0, 4.0};
            constexpr std::array<double, 6> kLvl{1.2, 1.0, 0.78, 0.65, 0.42, 0.28};
            for (std::size_t i = 0; i < kSub.size(); ++i)
                addPeak(f0 * kSub[i], kLvl[i], 1.15, (i >= 2 ? (i & 1 ? 0.35 : -0.35) : 0.0));
            break;
        }
        }

        for (int b = 0; b < numBins; ++b)
            freqB[static_cast<std::size_t>(b)] = static_cast<float>(b);
    }

    // Shared spectral follower update (centroid, spectral flatness/roughness, onset flux) so Transport, Cascade,
    // Corpus, and Sculpt modes drive Auto-Track and Centroid/Flux modulation identically.
    void updateSpectralFollowers(double sumMagA, double weightedLogHz, double sumLogMag, double fluxAcc,
                                 int validStatBins, double hopSec) noexcept HBA_NONBLOCKING {
        const double centCoef = hba::dsp::onePoleCoef(0.054, hopSec);
        const double roughCoef = hba::dsp::onePoleCoef(0.066, hopSec);
        const double fluxAtkCoef = hba::dsp::onePoleCoef(0.018, hopSec);
        const double fluxRelCoef = hba::dsp::onePoleCoef(0.100, hopSec);
        if (validStatBins > 0 && sumMagA > 1.0e-5) {
            const double centLog = weightedLogHz / sumMagA;
            const double centNorm =
                std::clamp((centLog - std::log2(140.0)) / (std::log2(9000.0) - std::log2(140.0)), 0.0, 1.0);
            const double geo = std::exp(sumLogMag / static_cast<double>(validStatBins));
            const double arith = sumMagA / static_cast<double>(validStatBins);
            const double flat = std::clamp(geo / std::max(arith, 1.0e-9), 0.0, 1.0);
            const double fluxNorm = std::clamp(fluxAcc / std::max(sumMagA, 1.0e-5) * 1.8, 0.0, 1.0);
            centroidFollower += centCoef * (centNorm - centroidFollower);
            roughnessFollower += roughCoef * (flat - roughnessFollower);
            fluxFollower += (fluxNorm > fluxFollower ? fluxAtkCoef : fluxRelCoef) * (fluxNorm - fluxFollower);
        } else {
            fluxFollower *= std::exp(-hopSec / 0.083);
        }
    }

    // Lightweight analysis-only frame for Corpus & Sculpt modes: keeps Auto-Track, Centroid/Flux modulation sources,
    // Capture B snapshots, and the input spectrum live without running OT synthesis or inverse FFTs.
    void analyzeInputFrame(const hba::dsp::StereoStft<kMaxFftSize>::FrameBuffers& fb, double subSplitHz,
                           bool subShieldOn) noexcept HBA_NONBLOCKING {
        const int bins = fb.numBins;
        const double binHz = sampleRate / static_cast<double>(fb.fftSize);
        const double hopSec = static_cast<double>(fb.hopSize) / std::max(sampleRate, 8000.0);

        double sumMagA = 0.0;
        double weightedLogHz = 0.0;
        double sumLogMag = 0.0;
        double fluxAcc = 0.0;
        int validStatBins = 0;

        for (int k = 0; k < bins; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            const float reL = fb.reL[k];
            const float imL = fb.imL[k];
            const float reR = fb.reR[k];
            const float imR = fb.imR[k];
            const float mL = std::hypot(reL, imL);
            const float mR = std::hypot(reR, imR);
            const float mMid = std::sqrt(0.5f * (mL * mL + mR * mR));
            const float ipd = princArg(std::atan2(imR, reR) - std::atan2(imL, reL));

            const double hz = static_cast<double>(k) * binHz;
            if (k >= 1 && hz >= 50.0 && hz <= 15000.0) {
                sumMagA += static_cast<double>(mMid);
                weightedLogHz += static_cast<double>(mMid) * log2BinHz[uk];
                sumLogMag += std::log(std::max(static_cast<double>(mMid), 1.0e-6));
                fluxAcc += std::max(0.0, static_cast<double>(mMid - prevMagA[uk]));
                ++validStatBins;
            }
            prevMagA[uk] = mMid;
            const bool monoSubBin = subShieldOn && hz < subSplitHz;
            magA[uk] = mMid;
            ipdA[uk] = monoSubBin ? 0.0f : ipd;
        }

        if (captureBRequest.exchange(false, std::memory_order_acq_rel)) {
            inlineCapBMag = magA;
            inlineCapBIpd = ipdA;
            hasInlineCapB = true;
        }

        updateSpectralFollowers(sumMagA, weightedLogHz, sumLogMag, fluxAcc, validStatBins, hopSec);
        updateSpectrumTelemetry(magA, telemetry.specIn, hopSec);
    }

    // Core Engine A: Exact O(N) Log-Frequency Reassigned 1D Wasserstein-1 Optimal Transport!
    void processOptimalTransportFrame(hba::dsp::StereoStft<kMaxFftSize>::FrameBuffers& fb, double morph01,
                                      double shiftSt, double coherence01, double sharpness01, double ampLock01,
                                      double formant01, double feedback01, double stereoDecor01, bool freezeA,
                                      TargetSource targetSrc, TargetBank targetBank, double subSplitHz,
                                      bool subShieldOn) noexcept HBA_NONBLOCKING {
        const int n = fb.fftSize;
        const int bins = fb.numBins;
        const int hop = fb.hopSize;
        const float omegaStep = static_cast<float>(kTwoPi * static_cast<double>(hop) / static_cast<double>(n));
        const float invOmega = static_cast<float>(static_cast<double>(n) / (kTwoPi * static_cast<double>(hop)));
        const double binHz = sampleRate / static_cast<double>(n);
        const double hopSec = static_cast<double>(hop) / std::max(sampleRate, 8000.0);

        const double otActivity = std::max(std::max(morph01, std::abs(shiftSt) / 12.0),
                                           std::max(feedback01, std::max(freezeA ? 1.0 : 0.0, stereoDecor01)));
        const bool exactIdentity = otActivity < 1.0e-4;
        const bool blendIdentity = !exactIdentity && otActivity < 0.06;

        // 1. Analyze Source A (energy-true stereo RMS + ILD + dominant-channel reassigned frequency + stereo IPD!)
        double sumMagA = 0.0;
        double weightedLogHz = 0.0;
        double sumLogMag = 0.0;
        double fluxAcc = 0.0;
        double energyA = 0.0;
        int validStatBins = 0;

        for (int k = 0; k < bins; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            const float reL = fb.reL[k];
            const float imL = fb.imL[k];
            const float reR = fb.reR[k];
            const float imR = fb.imR[k];

            if (blendIdentity) {
                origReL[uk] = reL;
                origImL[uk] = imL;
                origReR[uk] = reR;
                origImR[uk] = imR;
            }

            const float mL = std::hypot(reL, imL);
            const float mR = std::hypot(reR, imR);
            const float mMid = std::sqrt(0.5f * (mL * mL + mR * mR));
            const float ild = (mL + mR > 1.0e-12f) ? std::clamp((mR - mL) / (mL + mR), -1.0f, 1.0f) : 0.0f;
            const float phiL = std::atan2(imL, reL);
            const float phiR = std::atan2(imR, reR);
            const float ipd = princArg(phiR - phiL);

            // Track instantaneous frequency on dominant channel or midpoint phase so hard-panned L OR R
            // signals reassign frequency with equal precision!
            const float refPhi = (mL > mR * 4.0f) ? phiL : ((mR > mL * 4.0f) ? phiR : princArg(phiL + 0.5f * ipd));
            const float expected = static_cast<float>(k) * omegaStep;
            const float dPhi = princArg(refPhi - prevPhiA[uk] - expected);
            prevPhiA[uk] = refPhi;
            const float trueBin =
                std::clamp(static_cast<float>(k) + dPhi * invOmega, std::max(0.5f, static_cast<float>(k) - 1.5f),
                           static_cast<float>(bins - 1));

            if (exactIdentity)
                synthPsi[uk] = princArg(phiL + 0.5f * ipd);

            // Audio-reactive followers (computed BEFORE freeze/feedback so they reflect live input!)
            const double hz = static_cast<double>(k) * binHz;
            if (k >= 1 && hz >= 50.0 && hz <= 15000.0) {
                sumMagA += static_cast<double>(mMid);
                weightedLogHz += static_cast<double>(mMid) * log2BinHz[uk];
                sumLogMag += std::log(std::max(static_cast<double>(mMid), 1.0e-6));
                const double diff = std::max(0.0, static_cast<double>(mMid - prevMagA[uk]));
                fluxAcc += diff;
                ++validStatBins;
            }
            prevMagA[uk] = mMid;

            if (!freezeA || !frozenAValid) {
                const bool monoSubBin = subShieldOn && hz < subSplitHz;
                magA[uk] = mMid;
                freqA[uk] = trueBin;
                ipdA[uk] = monoSubBin ? 0.0f : ipd;
                ildA[uk] = monoSubBin ? 0.0f : ild;
                frozenAMag[uk] = mMid;
                frozenAFreq[uk] = trueBin;
                frozenAIpd[uk] = ipdA[uk];
                frozenAIld[uk] = ildA[uk];
            } else {
                magA[uk] = frozenAMag[uk];
                freqA[uk] = frozenAFreq[uk];
                ipdA[uk] = frozenAIpd[uk];
                ildA[uk] = frozenAIld[uk];
            }

            // Inject soft-clamped spectral feedback bloom into Source A
            if (feedback01 > 0.001) {
                const float fbContrib = static_cast<float>(feedback01) * fbMag[uk];
                magA[uk] = std::max(magA[uk], 0.85f * magA[uk] + 0.65f * fbContrib);
            }
            energyA += static_cast<double>(magA[uk]) * static_cast<double>(magA[uk]);
        }
        if (freezeA)
            frozenAValid = true;
        else
            frozenAValid = false;

        if (captureBRequest.exchange(false, std::memory_order_acq_rel)) {
            inlineCapBMag = magA;
            inlineCapBIpd = ipdA;
            hasInlineCapB = true;
        }

        updateSpectralFollowers(sumMagA, weightedLogHz, sumLogMag, fluxAcc, validStatBins, hopSec);

        // 2. Prepare Target B spectrum (Internal Bank | Live Sidechain | Capture B | Sculpt!)
        double energyB = 0.0;
        for (auto& x : ildB)
            x = 0.0f;
        const bool useSidechain = (targetSrc == TargetSource::sidechain || targetSrc == TargetSource::sculpt) &&
                                  fb.hasSidechain && fb.scReL != nullptr;
        if (useSidechain) {
            for (int k = 0; k < bins; ++k) {
                const auto uk = static_cast<std::size_t>(k);
                const float mL = std::hypot(fb.scReL[k], fb.scImL[k]);
                const float mR = std::hypot(fb.scReR[k], fb.scImR[k]);
                const float mMid = std::sqrt(0.5f * (mL * mL + mR * mR));
                const float phiL = std::atan2(fb.scImL[k], fb.scReL[k]);
                const float phiR = std::atan2(fb.scImR[k], fb.scReR[k]);
                const float ipd = princArg(phiR - phiL);
                const float refPhi = (mL > mR * 4.0f) ? phiL : ((mR > mL * 4.0f) ? phiR : princArg(phiL + 0.5f * ipd));
                const float expected = static_cast<float>(k) * omegaStep;
                const float dPhi = princArg(refPhi - prevPhiB[uk] - expected);
                prevPhiB[uk] = refPhi;
                magB[uk] = mMid;
                freqB[uk] = std::clamp(static_cast<float>(k) + dPhi * invOmega,
                                       std::max(0.5f, static_cast<float>(k) - 1.5f), static_cast<float>(bins - 1));
                ipdB[uk] = ipd;
                ildB[uk] = (mL + mR > 1.0e-12f) ? std::clamp((mR - mL) / (mL + mR), -1.0f, 1.0f) : 0.0f;
                energyB += static_cast<double>(mMid) * static_cast<double>(mMid);
            }
        } else if (targetSrc == TargetSource::captureB) {
            const auto* cap = captureBExchange.current().get();
            if (cap != nullptr && cap->valid && cap->bins == bins) {
                for (int k = 0; k < bins; ++k) {
                    const auto uk = static_cast<std::size_t>(k);
                    magB[uk] = cap->mag[uk];
                    freqB[uk] = static_cast<float>(k);
                    ipdB[uk] = cap->ipd[uk];
                    energyB += static_cast<double>(magB[uk]) * static_cast<double>(magB[uk]);
                }
            } else if (hasInlineCapB) {
                for (int k = 0; k < bins; ++k) {
                    const auto uk = static_cast<std::size_t>(k);
                    magB[uk] = inlineCapBMag[uk];
                    freqB[uk] = static_cast<float>(k);
                    ipdB[uk] = inlineCapBIpd[uk];
                    energyB += static_cast<double>(magB[uk]) * static_cast<double>(magB[uk]);
                }
            } else {
                const double rootHz = hba::dsp::midiToHz(static_cast<double>(activeMidiNote) + pitchBendSt);
                fillInternalTargetBank(targetBank, rootHz, animTimeSec);
                for (int k = 0; k < bins; ++k)
                    energyB += static_cast<double>(magB[static_cast<std::size_t>(k)]) *
                               static_cast<double>(magB[static_cast<std::size_t>(k)]);
            }
        } else {
            const double rootHz = hba::dsp::midiToHz(static_cast<double>(activeMidiNote) + pitchBendSt);
            fillInternalTargetBank(targetBank, rootHz, animTimeSec);
            for (int k = 0; k < bins; ++k)
                energyB += static_cast<double>(magB[static_cast<std::size_t>(k)]) *
                           static_cast<double>(magB[static_cast<std::size_t>(k)]);
        }

        updateSpectrumTelemetry(magA, telemetry.specIn, hopSec);
        updateSpectrumTelemetry(magB, telemetry.specTarget, hopSec);

        // Transparent unity identity at Morph = 0% (with Shift=0, Feedback=0, Freeze=Off, Decor=0):
        // leave STFT bins untouched for exact < -110 dB 4x-COLA reconstruction!
        const float fbDecay = static_cast<float>(std::exp(-hopSec / 0.065));
        if (exactIdentity) {
            for (int k = 0; k < bins; ++k)
                fbMag[static_cast<std::size_t>(k)] = fbDecay * fbMag[static_cast<std::size_t>(k)];
            telemetry.arcCount = 0;
            telemetry.specOut = telemetry.specIn;
            return;
        }

        const double totalTargetEnergy =
            ampLock01 * energyA + (1.0 - ampLock01) * ((1.0 - morph01) * energyA + morph01 * energyB);
        if (totalTargetEnergy < 1.0e-11 || (energyA < 1.0e-12 && ampLock01 > 0.99)) {
            const float silentFbDecay = static_cast<float>(std::exp(-hopSec / 0.030));
            for (int k = 0; k < bins; ++k) {
                fb.reL[k] = fb.imL[k] = fb.reR[k] = fb.imR[k] = 0.0f;
                fbMag[static_cast<std::size_t>(k)] *= silentFbDecay;
            }
            telemetry.arcCount = 0;
            for (auto& x : telemetry.specOut)
                x = 0.0f;
            return;
        }

        // 3. Smooth spectral envelopes for optional Formant Preservation (`otFormant`),
        //    fixed ~330 Hz physical bandwidth invariant across sample rates & FFT sizes!
        if (formant01 > 0.01) {
            const int kR = std::clamp(static_cast<int>(std::lround(330.0 / std::max(binHz, 1.0))), 3, 28);
            double runA = 0.0, runB = 0.0;
            for (int k = 0; k < std::min(bins, kR); ++k) {
                runA += magA[static_cast<std::size_t>(k)];
                runB += magB[static_cast<std::size_t>(k)];
            }
            for (int k = 0; k < bins; ++k) {
                if (k + kR < bins) {
                    runA += magA[static_cast<std::size_t>(k + kR)];
                    runB += magB[static_cast<std::size_t>(k + kR)];
                }
                if (k - kR - 1 >= 0) {
                    runA -= magA[static_cast<std::size_t>(k - kR - 1)];
                    runB -= magB[static_cast<std::size_t>(k - kR - 1)];
                }
                const double invW = 1.0 / static_cast<double>(std::min(bins - 1, k + kR) - std::max(0, k - kR) + 1);
                envA[static_cast<std::size_t>(k)] = static_cast<float>(runA * invW);
                envB[static_cast<std::size_t>(k)] = static_cast<float>(runB * invW);
            }
        }

        // 4. Build discrete probability mass distributions p_A[1..bins-2], p_B[1..bins-2]
        //    Exponent gamma = 0.65 + 1.15 * otSharpness sharpens focus onto dominant partials.
        const float gamma = static_cast<float>(0.65 + 1.15 * sharpness01);
        double massSumA = 0.0;
        double massSumB = 0.0;
        const float floorA = static_cast<float>(std::sqrt(energyA) * 1.0e-6);
        const float floorB = static_cast<float>(std::sqrt(std::max(energyB, 1.0e-12)) * 1.0e-6);
        for (int k = 1; k < bins - 1; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            const float mA = std::min(std::max(magA[uk], floorA), 1.0e8f);
            const float mB = std::min(std::max(magB[uk], floorB), 1.0e8f);
            const float pA = std::pow(mA, gamma);
            const float pB = std::pow(mB, gamma);
            cdfA[uk] = std::isfinite(pA) ? pA : 0.0f;
            cdfB[uk] = std::isfinite(pB) ? pB : 0.0f;
            massSumA += static_cast<double>(cdfA[uk]);
            massSumB += static_cast<double>(cdfB[uk]);
        }
        if (!std::isfinite(massSumA) || massSumA <= 1.0e-12 || !std::isfinite(massSumB) || massSumB <= 1.0e-12) {
            const float silentFbDecay = static_cast<float>(std::exp(-hopSec / 0.030));
            for (int k = 0; k < bins; ++k) {
                fb.reL[k] = fb.imL[k] = fb.reR[k] = fb.imR[k] = 0.0f;
                fbMag[static_cast<std::size_t>(k)] *= silentFbDecay;
            }
            telemetry.arcCount = 0;
            for (auto& x : telemetry.specOut)
                x = 0.0f;
            return;
        }
        const float invMassA = 1.0f / static_cast<float>(massSumA);
        const float invMassB = 1.0f / static_cast<float>(massSumB);

        // 5. Exact O(N) Two-Pointer 1D Wasserstein-1 Optimal Transport on Log-Frequency Pitch Axis!
        //    Each transported mass packet (i -> j, mass m) physically glides in pitch:
        //      f_out = exp2((1 - t) * log2(f_i) + t * log2(f_j)) * pitchRatio
        for (auto& x : outMagAcc)
            x = 0.0f;
        for (auto& x : outFreqSum)
            x = 0.0f;
        for (auto& x : outIpdSin)
            x = 0.0f;
        for (auto& x : outIpdCos)
            x = 0.0f;
        for (auto& x : outIldSum)
            x = 0.0f;

        const float t = static_cast<float>(std::clamp(morph01, 0.0, 1.0));
        const float oneMinusT = 1.0f - t;
        const float pitchRatio = static_cast<float>(std::exp2(shiftSt / 12.0));
        const float maxBinF = static_cast<float>(bins - 2);

        std::array<TelemetrySnapshot::TransportArc, TelemetrySnapshot::kMaxTransportArcs> topArcs{};
        int topCount = 0;

        int i = 1;
        int j = 1;
        float remA = cdfA[1] * invMassA;
        float remB = cdfB[1] * invMassB;

        while (i < bins - 1 && j < bins - 1) {
            if (!std::isfinite(remA) || !std::isfinite(remB))
                break;
            const float m = std::min(remA, remB);
            if (m > 1.0e-7f) {
                const auto ui = static_cast<std::size_t>(i);
                const auto uj = static_cast<std::size_t>(j);
                const float fA = std::max(0.5f, freqA[ui]);
                const float fB = std::max(0.5f, freqB[uj]);
                // Perceptually pitch-linear (geometric / log-Hz) geodesic glide!
                const float logF = oneMinusT * std::log2(fA) + t * std::log2(fB);
                const float kOut = std::exp2(logF) * pitchRatio;

                if (kOut >= 1.0f && kOut < maxBinF) {
                    const int b0 = static_cast<int>(kOut);
                    const float frac = kOut - static_cast<float>(b0);
                    const float m0 = m * (1.0f - frac);
                    const float m1 = m * frac;
                    const float ipdBlend = princArg(ipdA[ui] + t * princArg(ipdB[uj] - ipdA[ui]));
                    const float ildBlend = ildA[ui] + t * (ildB[uj] - ildA[ui]);
                    const float sIpd = std::sin(ipdBlend);
                    const float cIpd = std::cos(ipdBlend);

                    const auto ub0 = static_cast<std::size_t>(b0);
                    const auto ub1 = static_cast<std::size_t>(b0 + 1);
                    outMagAcc[ub0] += m0;
                    outFreqSum[ub0] += m0 * kOut;
                    outIpdSin[ub0] += m0 * sIpd;
                    outIpdCos[ub0] += m0 * cIpd;
                    outIldSum[ub0] += m0 * ildBlend;

                    outMagAcc[ub1] += m1;
                    outFreqSum[ub1] += m1 * kOut;
                    outIpdSin[ub1] += m1 * sIpd;
                    outIpdCos[ub1] += m1 * cIpd;
                    outIldSum[ub1] += m1 * ildBlend;

                    if (m > 0.004f) {
                        int slot = -1;
                        if (topCount < TelemetrySnapshot::kMaxTransportArcs) {
                            slot = topCount++;
                        } else {
                            float minM = topArcs[0].mass;
                            int minIdx = 0;
                            for (int a = 1; a < topCount; ++a) {
                                if (topArcs[static_cast<std::size_t>(a)].mass < minM) {
                                    minM = topArcs[static_cast<std::size_t>(a)].mass;
                                    minIdx = a;
                                }
                            }
                            if (m > minM)
                                slot = minIdx;
                        }
                        if (slot >= 0) {
                            topArcs[static_cast<std::size_t>(slot)] = {binToLogNorm(fA, n, sampleRate),
                                                                       binToLogNorm(fB, n, sampleRate),
                                                                       binToLogNorm(kOut, n, sampleRate), m};
                        }
                    }
                }
            }

            remA -= m;
            remB -= m;
            if (remA <= 1.0e-8f) {
                ++i;
                if (i < bins - 1)
                    remA = cdfA[static_cast<std::size_t>(i)] * invMassA;
            }
            if (remB <= 1.0e-8f) {
                ++j;
                if (j < bins - 1)
                    remB = cdfB[static_cast<std::size_t>(j)] * invMassB;
            }
        }

        float maxArcMass = 1.0e-5f;
        for (int a = 0; a < topCount; ++a)
            maxArcMass = std::max(maxArcMass, topArcs[static_cast<std::size_t>(a)].mass);
        telemetry.arcCount = topCount;
        for (int a = 0; a < topCount; ++a) {
            auto arc = topArcs[static_cast<std::size_t>(a)];
            arc.mass = std::clamp(arc.mass / maxArcMass, 0.0f, 1.0f);
            telemetry.arcs[static_cast<std::size_t>(a)] = arc;
        }

        // 6. Save exact raw transported mass sum for frequency centroid, invert sharpness power,
        //    apply optional Formant envelope preservation, and exact Parseval RMS lock!
        outMassSum = outMagAcc;
        const float invGamma = 1.0f / gamma;
        double outEnergy = 0.0;
        for (int k = 1; k < bins - 1; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            float mag = outMagAcc[uk] > 1.0e-12f ? std::pow(outMagAcc[uk], invGamma) : 0.0f;
            if (formant01 > 0.01) {
                const float eA = std::max(envA[uk], 1.0e-5f);
                const float eB = std::max(envB[uk], 1.0e-5f);
                const float ratio = std::clamp(eA / (eA * oneMinusT + eB * t + 1.0e-5f), 0.25f, 4.0f);
                mag *= static_cast<float>(1.0 - formant01) + static_cast<float>(formant01) * ratio;
            }
            outMagAcc[uk] = mag;
            outEnergy += static_cast<double>(mag) * static_cast<double>(mag);
        }

        const float energyScale =
            outEnergy > 1.0e-12 ? static_cast<float>(std::sqrt(totalTargetEnergy / outEnergy)) : 0.0f;
        for (int k = 1; k < bins - 1; ++k)
            outMagAcc[static_cast<std::size_t>(k)] *= energyScale;

        // 7. Coherent Phase-Vocoder Synthesis with full two-sided Laroche-Dolson Peak Phase Locking & Stereo IPD!
        for (int k = 1; k < bins - 1; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            const float avgBin = outMassSum[uk] > 1.0e-10f ? (outFreqSum[uk] / outMassSum[uk]) : static_cast<float>(k);
            const float clampedBin = std::clamp(avgBin, static_cast<float>(k) - 2.0f, static_cast<float>(k) + 2.0f);
            synthPsi[uk] = princArg(synthPsi[uk] + clampedBin * omegaStep);
            outPhase[uk] = synthPsi[uk];
            lockedPhase[uk] = synthPsi[uk];
        }

        // Full two-sided peak-locked vertical phase coherence around every spectral peak (eliminates phase flutter!)
        if (coherence01 > 0.01) {
            std::array<int, kMaxFftBins> peaks{};
            int peakCount = 0;
            for (int k = 2; k < bins - 2; ++k) {
                const auto uk = static_cast<std::size_t>(k);
                if (outMagAcc[uk] > outMagAcc[uk - 1] && outMagAcc[uk] >= outMagAcc[uk + 1] && outMagAcc[uk] > 1.0e-7f)
                    peaks[static_cast<std::size_t>(peakCount++)] = k;
            }
            for (int pi = 0; pi < peakCount; ++pi) {
                const int pk = peaks[static_cast<std::size_t>(pi)];
                const int lo = pi == 0 ? 1 : (peaks[static_cast<std::size_t>(pi - 1)] + pk + 1) / 2;
                const int hi = pi + 1 < peakCount ? (pk + peaks[static_cast<std::size_t>(pi + 1)]) / 2 : (bins - 2);
                const float peakPsi = synthPsi[static_cast<std::size_t>(pk)];
                for (int b = lo; b <= hi; ++b) {
                    const auto ub = static_cast<std::size_t>(b);
                    lockedPhase[ub] = princArg(peakPsi + static_cast<float>(b - pk) * static_cast<float>(kPi));
                }
            }
            const float coh = static_cast<float>(std::clamp(coherence01, 0.0, 1.0));
            for (int k = 1; k < bins - 1; ++k) {
                const auto uk = static_cast<std::size_t>(k);
                const float diff = princArg(lockedPhase[uk] - outPhase[uk]);
                outPhase[uk] = princArg(outPhase[uk] + coh * diff);
            }
        }

        // Reconstruct complex stereo bins L/R with exact energy-conserving stereo ILD, IPD, & controlled decorrelation!
        const float blendA = blendIdentity ? static_cast<float>(std::clamp(otActivity / 0.06, 0.0, 1.0)) : 1.0f;
        fb.reL[0] = blendIdentity ? origReL[0] * (1.0f - blendA) : 0.0f;
        fb.imL[0] = 0.0f;
        fb.reR[0] = blendIdentity ? origReR[0] * (1.0f - blendA) : 0.0f;
        fb.imR[0] = 0.0f;
        const auto nyqU = static_cast<std::size_t>(bins - 1);
        fb.reL[bins - 1] = blendIdentity ? origReL[nyqU] * (1.0f - blendA) : 0.0f;
        fb.imL[bins - 1] = 0.0f;
        fb.reR[bins - 1] = blendIdentity ? origReR[nyqU] * (1.0f - blendA) : 0.0f;
        fb.imR[bins - 1] = 0.0f;
        const float decor = static_cast<float>(std::clamp(stereoDecor01, 0.0, 1.0));
        const float fbOneMinus = 1.0f - fbDecay;

        for (int k = 1; k < bins - 1; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            const float mag = outMagAcc[uk];
            fbMag[uk] = fbDecay * fbMag[uk] + fbOneMinus * mag;
            const double hz = static_cast<double>(k) * binHz;

            float ipd = std::atan2(outIpdSin[uk], outIpdCos[uk]);
            float ild = outMassSum[uk] > 1.0e-10f ? std::clamp(outIldSum[uk] / outMassSum[uk], -1.0f, 1.0f) : 0.0f;
            if (subShieldOn && hz < subSplitHz) {
                ipd = 0.0f; // Keep sub phase & level strictly mono even inside STFT!
                ild = 0.0f;
            } else if (decor > 0.01f) {
                // Smooth deterministic alternating phase spread above subSplitHz
                const float spreadRad = decor * 0.78f * std::sin(static_cast<float>(k) * 1.6180339f);
                ipd = princArg(ipd + spreadRad);
            }

            const float ildNorm = 1.0f / std::sqrt(1.0f + ild * ild);
            const float magL = mag * (1.0f - ild) * ildNorm;
            const float magR = mag * (1.0f + ild) * ildNorm;
            const float phL = outPhase[uk] - 0.5f * ipd;
            const float phR = outPhase[uk] + 0.5f * ipd;
            const float rL = magL * std::cos(phL);
            const float iL = magL * std::sin(phL);
            const float rR = magR * std::cos(phR);
            const float iR = magR * std::sin(phR);
            if (blendIdentity) {
                fb.reL[k] = origReL[uk] + blendA * (rL - origReL[uk]);
                fb.imL[k] = origImL[uk] + blendA * (iL - origImL[uk]);
                fb.reR[k] = origReR[uk] + blendA * (rR - origReR[uk]);
                fb.imR[k] = origImR[uk] + blendA * (iR - origImR[uk]);
            } else {
                fb.reL[k] = rL;
                fb.imL[k] = iL;
                fb.reR[k] = rR;
                fb.imR[k] = iR;
            }
        }

        updateSpectrumTelemetry(outMagAcc, telemetry.specOut, hopSec);
    }

    void updateSpectrumTelemetry(const std::array<float, kMaxFftBins>& mags,
                                 std::array<float, TelemetrySnapshot::kSpecBins>& dst,
                                 double hopSec) const noexcept HBA_NONBLOCKING {
        const double invN = 1.0 / static_cast<double>(fftSize);
        const float alpha = static_cast<float>(hba::dsp::onePoleCoef(0.025, hopSec));
        for (int i = 0; i < TelemetrySnapshot::kSpecBins; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const int b0 = specBinStart[ui];
            const int b1 = specBinEnd[ui];
            float peak = 0.0f;
            for (int b = b0; b < b1; ++b)
                peak = std::max(peak, mags[static_cast<std::size_t>(b)]);
            const double db = 20.0 * std::log10(std::max(static_cast<double>(peak) * invN * 4.0, 1.0e-5));
            const float norm = static_cast<float>(std::clamp((db + 66.0) / 66.0, 0.0, 1.0));
            dst[ui] += alpha * (norm - dst[ui]);
        }
    }

    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flushDenormals;
        if (left == nullptr || right == nullptr || numSamples <= 0)
            return;

        // Lock-free pull of any newly published Giant-FFT Sculpt, User Corpus, or Capture B buffer
        // A new sculpture waits until the running fade ends: the exchange keeps `previous` alive until the next pull.
        if (sculptFade >= 1.0 && sculptExchange.pull())
            sculptFade = heardSinceReset ? 0.0 : 1.0; // an offline render publishes before its first block
        heardSinceReset = true;
        userCorpusExchange.pull();
        captureBExchange.pull();

        const SculptBuffer* sculptBuf = sculptExchange.current().get();
        const SculptBuffer* fadeFromBuf = sculptFade < 1.0 ? sculptExchange.previous().get() : nullptr;
        const bool fadeFromValid = fadeFromBuf != nullptr && fadeFromBuf->valid();
        const CorpusBank* userBank = userCorpusExchange.current().get();

        const double bpm = std::clamp(transport.bpm, 40.0, 260.0);
        const double secPerBeat = 60.0 / bpm;
        const double beatsPerSample = 1.0 / (secPerBeat * sampleRate);
        const double blockDurSec = static_cast<double>(numSamples) / sampleRate;

        // 1. Evaluate the Motion modulators and the ModMatrix (two-pass so routes to Mod 1..6 & Motion act live)
        const double activePpq = transport.playing ? transport.ppq : auditionBeat;
        modClock.hostPpq = activePpq;
        modClock.notePpq = noteElapsedPpq;
        modClock.freeSec = freeClockSec;
        modClock.noteSec = noteElapsedSec;
        modClock.releasePpq = noteReleasePpq;

        ModValues srcVals{};
        for (int m = 0; m < kModCount; ++m)
            srcVals[modulatorSource(m)] = prevModSend[static_cast<std::size_t>(m)];
        srcVals[ModSource::env] = std::clamp(envFollower, 0.0, 1.0);
        srcVals[ModSource::centroid] = std::clamp(centroidFollower, 0.0, 1.0);
        srcVals[ModSource::flux] = std::clamp(fluxFollower, 0.0, 1.0);
        srcVals[ModSource::wheel] = std::clamp(modWheel, 0.0, 1.0);
        srcVals[ModSource::pressure] = std::clamp(aftertouch, 0.0, 1.0);
        srcVals[ModSource::note] = std::clamp((static_cast<double>(activeMidiNote) - 48.0) / 36.0, -1.0, 1.0);
        for (int k = 0; k < kMacroCount; ++k)
            srcVals[macroSource(k)] = std::clamp(static_cast<double>(params[macroParam(k)]), 0.0, 1.0);

        ModSums modSums{};
        sumModRoutes(routes, srcVals, modSums);

        ModConfigs cfgs = modConfigs(params);
        for (int m = 0; m < kModCount; ++m) {
            auto& cfg = cfgs[static_cast<std::size_t>(m)];
            cfg.speed = modSums.read(modParam(m, ModField::speed), cfg.speed);
            cfg.swing = modSums.read(modParam(m, ModField::swing), cfg.swing);
            cfg.phaseDeg = modSums.read(modParam(m, ModField::phase), cfg.phaseDeg);
            cfg.depth = modSums.read(modParam(m, ModField::depth), cfg.depth);
            cfg.hz = modSums.read(modParam(m, ModField::hz), cfg.hz);
        }
        const double playedMotion =
            std::clamp(modSums.read(ParamId::motion, static_cast<double>(params[ParamId::motion])), 0.0, 1.0);

        for (int m = 0; m < kModCount; ++m) {
            const auto mu = static_cast<std::size_t>(m);
            const auto lt = hba::dsp::resolveLaneTime(cfgs, m);
            const double ph = hba::dsp::resolveLanePhase(cfgs, m, modClock);
            const double send = hba::dsp::evaluateLaneSend(cfgs, modCurves, m, modClock, playedMotion);
            double rawClock = modClock.hostPpq;
            switch (lt.mode) {
            case hba::dsp::LaneMode::freeRun:
                rawClock = modClock.freeSec;
                break;
            case hba::dsp::LaneMode::freeRetrig:
                rawClock = modClock.noteSec;
                break;
            case hba::dsp::LaneMode::retrig:
            case hba::dsp::LaneMode::oneShot:
                rawClock = modClock.notePpq;
                break;
            case hba::dsp::LaneMode::sync:
                rawClock = modClock.hostPpq;
                break;
            }
            prevModSend[mu] = send;
            srcVals[modulatorSource(m)] = send;
            telemetry.modPhases[mu] = static_cast<float>(ph - std::floor(ph));
            telemetry.modTimes[mu] = lt;
            telemetry.modClocks[mu] = rawClock;
        }

        sumModRoutes(routes, srcVals, modSums);

        // Read all modulated destinations cleanly (single source of truth!)
        const auto readMod = [&](ParamId id) noexcept HBA_NONBLOCKING {
            return modSums.read(id, static_cast<double>(params[id]));
        };

        const double morph01 = readMod(ParamId::morph);
        const double shiftSt = readMod(ParamId::transportShift);
        const double coherence01 = readMod(ParamId::phaseCoherence);
        const double sharpness01 = readMod(ParamId::otSharpness);
        const double ampLock01 = readMod(ParamId::ampLock);
        const double formant01 = readMod(ParamId::otFormant);
        const double feedback01 = readMod(ParamId::feedback);
        const double mix01 = readMod(ParamId::mix);
        const double corpusX01 = readMod(ParamId::corpusX);
        const double corpusY01 = readMod(ParamId::corpusY);
        const double corpusFollow01 = readMod(ParamId::corpusFollow);
        const double kernelLenMs = readMod(ParamId::kernelLen);
        const double corpusDamp01 = readMod(ParamId::corpusDamp);
        const double cascadeBal01 = readMod(ParamId::cascadeBalance);
        const double stereoDecor01 = readMod(ParamId::stereoDecor);
        const double outGainLin = hba::dsp::dbToGain(readMod(ParamId::outputGain));
        const double sculptPos01 = readMod(ParamId::sculptPos);
        const double subSplitHz = law::clampSubSplitHz(readMod(ParamId::subSplit), sampleRate);
        const double transBypass01 = readMod(ParamId::transientBypass);
        const double transSens01 = readMod(ParamId::transientSens);
        const double filterHz = law::clampFilterHz(readMod(ParamId::filterHz), sampleRate);
        const double filterRes = readMod(ParamId::filterRes);
        const double toneTiltDb = readMod(ParamId::toneTilt);
        const double width01 = readMod(ParamId::width);
        const double ceilingLin = hba::dsp::dbToGain(static_cast<double>(params[ParamId::ceiling]));

        const auto mode = static_cast<EngineMode>(params.choice(ParamId::engineMode));
        const auto targetSrc = static_cast<TargetSource>(params.choice(ParamId::targetSource));
        const auto targetBank = static_cast<TargetBank>(params.choice(ParamId::targetBank));
        const auto corpusWorld = static_cast<CorpusWorld>(params.choice(ParamId::corpusWorld));
        const auto filterMode = static_cast<FilterMode>(params.choice(ParamId::filterMode));
        const auto auditionLoop = static_cast<AuditionLoop>(params.choice(ParamId::auditionLoop));
        const bool freezeOn = params.on(ParamId::freeze);
        const bool sculptSyncOn = params.on(ParamId::sculptSync);
        const bool subShieldOn = params.on(ParamId::subShield);
        const bool limitOn = params.on(ParamId::limit);

        // Select active Corpus Bank (User WAV drop overrides built-in until cleared!)
        const CorpusBank* activeCorpus =
            (userBank != nullptr && userBank->valid() && userBank->fftSize == fftSize)
                ? userBank
                : &(*builtinCorpora)[static_cast<std::size_t>(
                      std::clamp(static_cast<int>(corpusWorld), 0, static_cast<int>(CorpusWorld::count) - 1))];

        // Effective 2D Corpus coordinates: blend manual cursor with live input (Centroid, Roughness) tracker!
        const float effCorpusX = static_cast<float>(
            std::clamp(corpusX01 * (1.0 - corpusFollow01) + centroidFollower * corpusFollow01, 0.0, 1.0));
        const float effCorpusY = static_cast<float>(
            std::clamp(corpusY01 * (1.0 - corpusFollow01) + roughnessFollower * corpusFollow01, 0.0, 1.0));

        // Precompute target filter/smoother coefficients (exact bilinear TPT laws from cn::law!)
        const double invSr = 1.0 / sampleRate;
        const double paramSmoothCoef = hba::dsp::onePoleCoef(0.008, invSr);
        const double toggleSmoothCoef = hba::dsp::onePoleCoef(0.008, invSr);
        const double limitSmoothCoef = hba::dsp::onePoleCoef(0.005, invSr);
        const double modeFadeInc = 1.0 / std::max(1.0, 0.006 * sampleRate);
        constexpr double kButterworthK = 1.0 / hba::dsp::kButterworthQ;

        const double targetSubG = hba::dsp::SvfCoefs::prewarp(subSplitHz, sampleRate);
        const double targetFilterG = hba::dsp::SvfCoefs::prewarp(filterHz, sampleRate);
        const double targetFilterK = 1.0 / law::filterQFromRes(filterRes);
        const auto targetTilt = law::TiltCoefs::make(toneTiltDb, sampleRate);
        const double targetScAngle = kTwoPi * sculptPos01;
        const double targetScCos = std::cos(targetScAngle);
        const double targetScSin = std::sin(targetScAngle);

        const int modeInt = static_cast<int>(mode);
        const bool hadMode = lastEngineMode >= 0;
        if (hadMode && lastEngineMode != modeInt)
            modeFade = 0.0;
        lastEngineMode = modeInt;

        const double envAtk = hba::dsp::onePoleCoef(0.008, invSr);
        const double envRel = hba::dsp::onePoleCoef(0.110, invSr);

        const int barsTarget = captureBarsCount(params);
        const int targetCaptureLen =
            std::clamp(static_cast<int>(std::lround(static_cast<double>(barsTarget) * 4.0 * secPerBeat * sampleRate)),
                       512, kMaxCaptureRing);

        const bool runStft = (mode == EngineMode::transport || mode == EngineMode::cascade);
        const bool runUpols = (mode == EngineMode::corpus || mode == EngineMode::cascade);
        if (hadMode && runStft && !prevRunStft) {
            stft.reset();
            otPadDelayL.clear();
            otPadDelayR.clear();
            for (auto& v : fbMag)
                v = 0.0f;
        }
        if (hadMode && runUpols && !prevRunUpols) {
            upols.reset();
            corpusPadDelayL.clear();
            corpusPadDelayR.clear();
        }
        prevRunStft = runStft;
        prevRunUpols = runUpols;
        const bool hasValidSculpt = (sculptBuf != nullptr && sculptBuf->valid());
        const bool sculptAudible = hasValidSculpt || fadeFromValid; // includes a sculpture fading out to none
        const bool needSculptPlayback =
            sculptAudible && (mode == EngineMode::sculpt || (runStft && targetSrc == TargetSource::sculpt));
        const double sculptFadeInc = 1.0 / std::max(1.0, kSculptFadeSec * sampleRate);
        if (!needSculptPlayback)
            sculptFade = 1.0; // nothing is heard, so there is nothing to fade

        float blockPeakL = 0.0f;
        float blockPeakR = 0.0f;
        double blockRmsAcc = 0.0;
        double blockMinLimiterGain = 1.0;
        double subDot = 0.0, subPowL = 0.0, subPowR = 0.0;

        const auto seqBefore = captureSeq.load(std::memory_order_relaxed);
        captureSeq.store(seqBefore + 1, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_seq_cst);
        int ringW = captureWritePos.load(std::memory_order_relaxed);
        int ringFill = captureFilled.load(std::memory_order_relaxed);

        for (int i = 0; i < numSamples; ++i) {
            const double curBeat =
                transport.playing ? (transport.ppq + static_cast<double>(i) * beatsPerSample) : auditionBeat;

            // Per-sample smoothers: no zipper noise, no toggle clicks
            const double smMix = mixSmooth.step(mix01, paramSmoothCoef);
            const double smOutGain = outGainSmooth.step(outGainLin, paramSmoothCoef);
            const double smWidth = widthSmooth.step(width01, paramSmoothCoef);
            const double smMorph = morphSmooth.step(morph01, paramSmoothCoef);
            const double smCascadeBal = cascadeBalSmooth.step(cascadeBal01, paramSmoothCoef);
            const double smTransBypass = transBypassSmooth.step(transBypass01, paramSmoothCoef);
            const double smSubG = subSplitGSmooth.step(targetSubG, paramSmoothCoef);
            const double ss = subShieldSmooth.step(subShieldOn ? 1.0 : 0.0, toggleSmoothCoef);
            const double smLimitAmt = limitAmtSmooth.step(limitOn ? 1.0 : 0.0, limitSmoothCoef);
            const auto smSubCoefs = hba::dsp::SvfCoefs::fromGK(smSubG, kButterworthK);
            const auto smSvfCoefs = hba::dsp::SvfCoefs::fromGK(filterGSmooth.step(targetFilterG, paramSmoothCoef),
                                                               filterKSmooth.step(targetFilterK, paramSmoothCoef));
            const law::TiltCoefs smTiltCoefs{tiltGSmooth.step(targetTilt.g, paramSmoothCoef),
                                             tiltLowSmooth.step(targetTilt.lowGain, paramSmoothCoef),
                                             tiltHighSmooth.step(targetTilt.highGain, paramSmoothCoef)};
            const double smScCos = sculptPosCosSmooth.step(targetScCos, paramSmoothCoef);
            const double smScSin = sculptPosSinSmooth.step(targetScSin, paramSmoothCoef);

            float audL = 0.0f, audR = 0.0f;
            if (auditionLoop != AuditionLoop::off)
                audition.processSample(auditionLoop, curBeat, bpm, audL, audR);

            const double rawInL =
                (std::isfinite(left[i]) ? std::clamp(static_cast<double>(left[i]), -100.0, 100.0) : 0.0) +
                static_cast<double>(audL);
            const double rawInR =
                (std::isfinite(right[i]) ? std::clamp(static_cast<double>(right[i]), -100.0, 100.0) : 0.0) +
                static_cast<double>(audR);

            // Feed always-on stereo capture ring buffer (for Giant-FFT Sculpt Capture!)
            captureRingL[static_cast<std::size_t>(ringW)] = static_cast<float>(rawInL);
            captureRingR[static_cast<std::size_t>(ringW)] = static_cast<float>(rawInR);
            ringW = (ringW + 1) % kMaxCaptureRing;
            if (ringFill < kMaxCaptureRing)
                ++ringFill;

            const double inPeak = std::max(std::abs(rawInL), std::abs(rawInR));
            envFollower += (inPeak > envFollower ? envAtk : envRel) * (inPeak - envFollower);

            // 1. Producer Guardrail A: Exact LR4 Mono Sub Shield (`subSplit`)
            //    Always ticks continuously so toggling Sub Shield never clicks.
            //    When Sub Shield is active (`ss == 1`), `low + high` is the exact unity-magnitude LR4 allpass
            //    matching `sub + wet` in phase, eliminating the parallel Mix -inf dB crossover notch!
            double lowL = 0.0, highL = 0.0;
            double lowR = 0.0, highR = 0.0;
            subSplitL.process(smSubCoefs, rawInL, lowL, highL);
            subSplitR.process(smSubCoefs, rawInR, lowR, highR);

            const double dryMatchedInL = rawInL + ss * ((lowL + highL) - rawInL);
            const double dryMatchedInR = rawInR + ss * ((lowR + highR) - rawInR);
            const double dryL = dryDelayL.process(dryMatchedInL);
            const double dryR = dryDelayR.process(dryMatchedInR);

            const double monoSub = 0.5 * (lowL + lowR);
            const double subL = subDelayL.process(ss * monoSub);
            const double subR = subDelayR.process(ss * monoSub);
            const double bodyInL = rawInL + ss * (highL - rawInL);
            const double bodyInR = rawInR + ss * (highR - rawInR);
            if (ss > 1.0e-5) {
                subDot += subL * subR;
                subPowL += subL * subL;
                subPowR += subR * subR;
            }

            // 2. Producer Guardrail B: Exact Unity-Sum Transient Bypass (`trans + body == input`)
            double tBypassL = 0.0, tBypassR = 0.0;
            double coreInL = bodyInL, coreInR = bodyInR;
            if (smTransBypass > 1.0e-5) {
                double tL = 0.0, tR = 0.0, bL = 0.0, bR = 0.0;
                (void)transSplit.process(bodyInL, bodyInR, smTransBypass, transSens01, tL, tR, bL, bR);
                tBypassL = transDelayL.process(tL);
                tBypassR = transDelayR.process(tR);
                coreInL = bL;
                coreInR = bR;
            } else {
                (void)transDelayL.process(0.0);
                (void)transDelayR.process(0.0);
            }

            // Exact phase-true delayed upper body (avoids LR4 phase-subtraction bump!)
            const double bodyDelayedL = bodyDelayL.process(coreInL);
            const double bodyDelayedR = bodyDelayR.process(coreInR);

            // 3. Bar-locked Giant-FFT Sculpt loop reader (cubic Catmull-Rom interpolation + circular smooth scrub!)
            //    A new sculpture (a re-render after Warp or Spread moved, or a fresh capture) fades in from the
            //    one it replaces over kSculptFadeSec, with equal-gain weights: re-renders of one phrase are
            //    correlated, so their sum holds level.
            float scPlayL = 0.0f, scPlayR = 0.0f;
            if (needSculptPlayback) {
                double smSculptPos = std::atan2(smScSin, smScCos) / kTwoPi;
                if (smSculptPos < 0.0)
                    smSculptPos += 1.0;
                const SculptBuffer& lead = hasValidSculpt ? *sculptBuf : *fadeFromBuf;
                if (!sculptSyncOn) {
                    const double srScale = std::max(8000.0, lead.sampleRate) / sampleRate;
                    sculptPlayPhase = std::fmod(sculptPlayPhase + srScale / static_cast<double>(lead.length), 1.0);
                }
                if (hasValidSculpt) {
                    const double normPos = readSculptLoop(*sculptBuf, sculptSyncOn, curBeat, sculptPlayPhase,
                                                          smSculptPos, scPlayL, scPlayR);
                    telemetry.playheadNorm = static_cast<float>(normPos);
                }
                if (sculptFade < 1.0) {
                    sculptFade = std::min(1.0, sculptFade + sculptFadeInc);
                    const auto gIn = static_cast<float>(0.5 - 0.5 * std::cos(kPi * sculptFade));
                    float outL = 0.0f, outR = 0.0f;
                    if (fadeFromValid)
                        (void)readSculptLoop(*fadeFromBuf, sculptSyncOn, curBeat, sculptPlayPhase, smSculptPos, outL,
                                             outR);
                    scPlayL = gIn * scPlayL + (1.0f - gIn) * outL;
                    scPlayR = gIn * scPlayR + (1.0f - gIn) * outR;
                }
            }

            // Keep Sculpt latency-alignment delay running smoothly across all modes
            const double scDelayedL = sculptDelayL.process(static_cast<double>(scPlayL));
            const double scDelayedR = sculptDelayR.process(static_cast<double>(scPlayR));

            // 4. Core engine dispatch: every mode has the same latency, fftSize + fftSize / 2
            double wetL = 0.0, wetR = 0.0;

            if (runStft) {
                float scInL = 0.0f, scInR = 0.0f;
                bool useSc = false;
                if (targetSrc == TargetSource::sidechain && scLeft != nullptr) {
                    scInL = std::isfinite(scLeft[i]) ? std::clamp(scLeft[i], -100.0f, 100.0f) : 0.0f;
                    scInR = (scRight != nullptr && std::isfinite(scRight[i])) ? std::clamp(scRight[i], -100.0f, 100.0f)
                                                                              : scInL;
                    useSc = true;
                } else if (targetSrc == TargetSource::sculpt && sculptAudible) {
                    scInL = scPlayL;
                    scInR = scPlayR;
                    useSc = true;
                }

                const double otMorph = (mode == EngineMode::cascade)
                                           ? std::clamp(smMorph * (1.35 - 0.7 * smCascadeBal), 0.0, 1.0)
                                           : smMorph;
                float otOutL = 0.0f, otOutR = 0.0f;
                stft.processSample(
                    static_cast<float>(coreInL), static_cast<float>(coreInR), scInL, scInR, useSc, otOutL, otOutR,
                    [&](hba::dsp::StereoStft<kMaxFftSize>::FrameBuffers& fb) noexcept HBA_NONBLOCKING {
                        processOptimalTransportFrame(fb, otMorph, shiftSt, coherence01, sharpness01, ampLock01,
                                                     formant01, feedback01, stereoDecor01, freezeOn, targetSrc,
                                                     targetBank, subSplitHz, subShieldOn);
                    });

                if (mode == EngineMode::transport) {
                    // Pad by exact fftSize/2 so latency == fftSize + fftSize/2!
                    wetL = otPadDelayL.process(static_cast<double>(otOutL));
                    wetR = otPadDelayR.process(static_cast<double>(otOutR));
                } else {
                    // Cascade Mode: OT (fftSize) -> DIRECTLY INTO UPOLS Corpus (fftSize/2) == exact fftSize +
                    // fftSize/2!
                    float convL = 0.0f, convR = 0.0f;
                    upols.processSample(otOutL, otOutR, activeCorpus, effCorpusX, effCorpusY,
                                        static_cast<float>(kernelLenMs), static_cast<float>(corpusDamp01),
                                        static_cast<float>(stereoDecor01), sampleRate, convL, convR,
                                        telemetry.cellWeights);
                    const double otDelayedL = otPadDelayL.process(static_cast<double>(otOutL));
                    const double otDelayedR = otPadDelayR.process(static_cast<double>(otOutR));
                    const double corpAmt = std::clamp(smCascadeBal * smMorph * 1.35, 0.0, 1.0);
                    wetL = otDelayedL * (1.0 - corpAmt) + static_cast<double>(convL) * corpAmt;
                    wetR = otDelayedR * (1.0 - corpAmt) + static_cast<double>(convR) * corpAmt;
                }
            } else {
                stft.analyzeSample(
                    static_cast<float>(coreInL), static_cast<float>(coreInR),
                    [&](const hba::dsp::StereoStft<kMaxFftSize>::FrameBuffers& fb) noexcept HBA_NONBLOCKING {
                        analyzeInputFrame(fb, subSplitHz, subShieldOn);
                    });

                if (runUpols) {
                    // Pure Concatenation-Driven Live Convolution mode (UPOLS = fftSize/2, padded by fftSize -> exact
                    // 3/2*fftSize!)
                    float convL = 0.0f, convR = 0.0f;
                    upols.processSample(static_cast<float>(coreInL), static_cast<float>(coreInR), activeCorpus,
                                        effCorpusX, effCorpusY, static_cast<float>(kernelLenMs),
                                        static_cast<float>(corpusDamp01), static_cast<float>(stereoDecor01), sampleRate,
                                        convL, convR, telemetry.cellWeights);
                    const double delayedConvL = corpusPadDelayL.process(static_cast<double>(convL));
                    const double delayedConvR = corpusPadDelayR.process(static_cast<double>(convR));
                    wetL = bodyDelayedL * (1.0 - smMorph) + delayedConvL * smMorph;
                    wetR = bodyDelayedR * (1.0 - smMorph) + delayedConvR * smMorph;
                } else {
                    // Sculpt mode: latency-aligned and sub-shield matched, so switching modes doesn't click
                    if (sculptAudible) {
                        double scLowL = 0.0, scHighL = 0.0;
                        double scLowR = 0.0, scHighR = 0.0;
                        sculptSubSplitL.process(smSubCoefs, scDelayedL, scLowL, scHighL);
                        sculptSubSplitR.process(smSubCoefs, scDelayedR, scLowR, scHighR);
                        const double scBandL = scDelayedL + ss * (scHighL - scDelayedL);
                        const double scBandR = scDelayedR + ss * (scHighR - scDelayedR);
                        wetL = bodyDelayedL * (1.0 - smMorph) + scBandL * smMorph;
                        wetR = bodyDelayedR * (1.0 - smMorph) + scBandR * smMorph;
                    } else {
                        wetL = bodyDelayedL;
                        wetR = bodyDelayedR;
                    }
                }
            }

            if (modeFade < 1.0) {
                modeFade = std::min(1.0, modeFade + modeFadeInc);
                wetL = bodyDelayedL + modeFade * (wetL - bodyDelayedL);
                wetR = bodyDelayedR + modeFade * (wetR - bodyDelayedR);
            }

            const auto runPostFilter = [&](hba::dsp::SvfState& st, double x) noexcept HBA_NONBLOCKING {
                switch (filterMode) {
                case FilterMode::lowpass:
                    return st.lowpass(smSvfCoefs, x);
                case FilterMode::bandpass:
                    return st.bandpass(smSvfCoefs, x);
                case FilterMode::highpass:
                    return st.highpass(smSvfCoefs, x);
                case FilterMode::notch:
                    return st.notch(smSvfCoefs, x);
                }
                return x;
            };

            wetL = tiltL.process(smTiltCoefs, runPostFilter(postSvfL, wetL));
            wetR = tiltR.process(smTiltCoefs, runPostFilter(postSvfR, wetR));

            // Stereo Width strictly on upper band (never widens mono sub!)
            const double mid = 0.5 * (wetL + wetR);
            const double side = 0.5 * (wetL - wetR) * smWidth;
            wetL = mid + side;
            wetR = mid - side;

            const double fullWetL = wetL + subL + tBypassL;
            const double fullWetR = wetR + subR + tBypassR;

            // The dry path is latency-aligned and sub-matched, so the mix doesn't comb-filter
            double outL = (dryL * (1.0 - smMix) + fullWetL * smMix) * smOutGain;
            double outR = (dryR * (1.0 - smMix) + fullWetR * smMix) * smOutGain;

            // True-Peak Look-Ahead Limiter (always runs to keep constant latency; clickless amount transition!)
            limiter.process(outL, outR, ceilingLin, smLimitAmt);
            blockMinLimiterGain = std::min(blockMinLimiterGain, limiter.gain());

            const float fL = static_cast<float>(outL);
            const float fR = static_cast<float>(outR);
            left[i] = fL;
            right[i] = fR;

            blockPeakL = std::max(blockPeakL, std::abs(fL));
            blockPeakR = std::max(blockPeakR, std::abs(fR));
            blockRmsAcc += outL * outL + outR * outR;
            auditionBeat += beatsPerSample;
        }

        captureWritePos.store(ringW, std::memory_order_relaxed);
        captureFilled.store(ringFill, std::memory_order_relaxed);
        captureSeq.store(seqBefore + 2, std::memory_order_release);

        freeClockSec += blockDurSec;
        noteElapsedPpq += static_cast<double>(numSamples) * beatsPerSample;
        noteElapsedSec += blockDurSec;
        animTimeSec += blockDurSec;

        const double telCoef = hba::dsp::onePoleCoef(0.035, blockDurSec);
        const double subDenom = std::sqrt(subPowL * subPowR);
        if (subDenom > 1.0e-9)
            subCorrSmooth += telCoef * (std::clamp(subDot / subDenom, -1.0, 1.0) - subCorrSmooth);

        // Update TelemetrySnapshot for the UI and the studio kit's live dots (block-peak GR, so transients never
        // vanish)
        telemetry.peakL = blockPeakL;
        telemetry.peakR = blockPeakR;
        telemetry.rms =
            static_cast<float>(std::sqrt(blockRmsAcc / std::max(1.0, 2.0 * static_cast<double>(numSamples))));
        telemetry.gainReductionDb =
            static_cast<float>(std::max(0.0, -20.0 * std::log10(std::max(blockMinLimiterGain, 1.0e-5))));
        telemetry.sounding = telemetry.rms > 1.0e-4f || auditionLoop != AuditionLoop::off;

        telemetry.sampleRate = sampleRate;
        telemetry.fftSize = fftSize;
        telemetry.latencySamples = latencySamples();

        telemetry.corpusManualX = static_cast<float>(corpusX01);
        telemetry.corpusManualY = static_cast<float>(corpusY01);
        telemetry.corpusTrackedX = static_cast<float>(centroidFollower);
        telemetry.corpusTrackedY = static_cast<float>(roughnessFollower);
        telemetry.corpusEffX = effCorpusX;
        telemetry.corpusEffY = effCorpusY;

        if (activeCorpus != nullptr && activeCorpus->valid()) {
            const float gx = std::clamp(effCorpusX, 0.0f, 1.0f) * static_cast<float>(kCorpusGridSize - 1);
            const float gy = std::clamp(effCorpusY, 0.0f, 1.0f) * static_cast<float>(kCorpusGridSize - 1);
            const int x0 = std::clamp(static_cast<int>(std::floor(gx)), 0, kCorpusGridSize - 2);
            const int y0 = std::clamp(static_cast<int>(std::floor(gy)), 0, kCorpusGridSize - 2);
            const float fx = gx - static_cast<float>(x0);
            const float fy = gy - static_cast<float>(y0);
            const auto& g00 = activeCorpus->cells[static_cast<std::size_t>(y0 * kCorpusGridSize + x0)];
            const auto& g10 = activeCorpus->cells[static_cast<std::size_t>(y0 * kCorpusGridSize + x0 + 1)];
            const auto& g01 = activeCorpus->cells[static_cast<std::size_t>((y0 + 1) * kCorpusGridSize + x0)];
            const auto& g11 = activeCorpus->cells[static_cast<std::size_t>((y0 + 1) * kCorpusGridSize + x0 + 1)];
            const float w00 = (1.0f - fx) * (1.0f - fy);
            const float w10 = fx * (1.0f - fy);
            const float w01 = (1.0f - fx) * fy;
            const float w11 = fx * fy;
            for (int k = 0; k < kCorpusWavePreview; ++k) {
                const auto uk = static_cast<std::size_t>(k);
                telemetry.kernelWave[uk] = w00 * g00.wavePreview[uk] + w10 * g10.wavePreview[uk] +
                                           w01 * g01.wavePreview[uk] + w11 * g11.wavePreview[uk];
            }
            for (int k = 0; k < TelemetrySnapshot::kSpecBins; ++k) {
                const auto uk = static_cast<std::size_t>(k);
                telemetry.kernelMag[uk] = w00 * g00.magPreview[uk] + w10 * g10.magPreview[uk] +
                                          w01 * g01.magPreview[uk] + w11 * g11.magPreview[uk];
            }
        }

        telemetry.hasSculpt = hasValidSculpt;
        telemetry.phraseMs = static_cast<float>(
            hasValidSculpt ? (static_cast<double>(sculptBuf->length) * 1000.0 / sculptBuf->sampleRate)
                           : (static_cast<double>(targetCaptureLen) * 1000.0 / sampleRate));

        telemetry.subCorr = static_cast<float>(subCorrSmooth);

        for (int s = 0; s < kModSourceCount; ++s)
            telemetry.sourceValues[static_cast<std::size_t>(s)] =
                static_cast<float>(srcVals[static_cast<ModSource>(s)]);
        for (int d = 0; d < kModDestCount; ++d) {
            const auto dest = static_cast<ModDest>(d);
            const auto pid = modDestInfo(dest).param;
            telemetry.playedDests[static_cast<std::size_t>(d)] =
                static_cast<float>(applyMod(dest, static_cast<double>(params[pid]), modSums[dest]));
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize, int fftSize) {
    impl_->prepare(sampleRate, maxBlockSize, fftSize);
}

void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }

void Engine::noteOn(int midiNote, float /*velocity*/) noexcept HBA_NONBLOCKING {
    impl_->activeMidiNote = std::clamp(midiNote, 12, 96);
    impl_->noteElapsedPpq = 0.0;
    impl_->noteElapsedSec = 0.0;
    impl_->noteReleasePpq = -1.0;
    impl_->noteReleased = false;
    ++impl_->modClock.seed;
}

void Engine::noteOff(int midiNote) noexcept HBA_NONBLOCKING {
    if (impl_->activeMidiNote == std::clamp(midiNote, 12, 96)) {
        if (!impl_->noteReleased) {
            impl_->noteReleasePpq = impl_->noteElapsedPpq;
            impl_->noteReleased = true;
        }
    }
}

void Engine::setPitchBend(float semitones) noexcept HBA_NONBLOCKING {
    impl_->pitchBendSt = std::clamp(static_cast<double>(semitones), -24.0, 24.0);
}
void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    impl_->modWheel = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->aftertouch = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    if (!impl_->noteReleased) {
        impl_->noteReleasePpq = impl_->noteElapsedPpq;
        impl_->noteReleased = true;
    }
}

void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->modCurves = curves; }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }

void Engine::publishSculpt(SculptHandle handle) {
    std::lock_guard<std::mutex> guard(impl_->publishMutex);
    impl_->sculptExchange.writable() = std::move(handle);
    impl_->sculptExchange.publish();
}

void Engine::publishUserCorpus(CorpusHandle handle) {
    std::lock_guard<std::mutex> guard(impl_->publishMutex);
    impl_->userCorpusExchange.writable() = std::move(handle);
    impl_->userCorpusExchange.publish();
}

void Engine::clearUserCorpus() { publishUserCorpus(nullptr); }

void Engine::publishCaptureB(CaptureBHandle handle) {
    std::lock_guard<std::mutex> guard(impl_->publishMutex);
    impl_->captureBExchange.writable() = std::move(handle);
    impl_->captureBExchange.publish();
}

void Engine::triggerCaptureB() noexcept HBA_NONBLOCKING {
    impl_->captureBRequest.store(true, std::memory_order_release);
}

bool Engine::copyCaptureRing(int numSamples, std::vector<float>& outL, std::vector<float>& outR) const {
    for (int attempt = 0; attempt < 64; ++attempt) {
        const auto seq0 = impl_->captureSeq.load(std::memory_order_acquire);
        if ((seq0 & 1u) != 0u) {
            std::this_thread::yield();
            continue;
        }
        const int avail = impl_->captureFilled.load(std::memory_order_relaxed);
        const int writePos = impl_->captureWritePos.load(std::memory_order_relaxed);
        if (avail < 256)
            return false;
        const int want = std::clamp(numSamples, 256, std::min(avail, kMaxCaptureRing));
        outL.resize(static_cast<std::size_t>(want));
        outR.resize(static_cast<std::size_t>(want));
        const int start = (writePos - want + kMaxCaptureRing) % kMaxCaptureRing;
        for (int i = 0; i < want; ++i) {
            const int idx = (start + i) % kMaxCaptureRing;
            outL[static_cast<std::size_t>(i)] = impl_->captureRingL[static_cast<std::size_t>(idx)];
            outR[static_cast<std::size_t>(i)] = impl_->captureRingR[static_cast<std::size_t>(idx)];
        }
        std::atomic_thread_fence(std::memory_order_acquire);
        if (impl_->captureSeq.load(std::memory_order_acquire) == seq0)
            return true;
        std::this_thread::yield();
    }
    return false;
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, left, right, numSamples, scLeft, scRight);
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING { return impl_->latencySamples(); }
int Engine::fftSize() const noexcept HBA_NONBLOCKING { return impl_->fftSize; }

double Engine::tailSeconds(const Params& params, const ModRoutes& routes, bool sculptLoaded) const noexcept {
    const auto reach = [&](ParamId id, bool highest) {
        const auto dest = *modDestFor(id);
        const auto [lo, hi] = ModMatrix::bounds(routes, dest);
        return applyMod(dest, static_cast<double>(params[id]), highest ? hi : lo);
    };
    const auto mode = static_cast<EngineMode>(params.choice(ParamId::engineMode));
    const auto target = static_cast<TargetSource>(params.choice(ParamId::targetSource));
    const bool transports = mode == EngineMode::transport || mode == EngineMode::cascade;
    const bool convolves = mode == EngineMode::corpus || mode == EngineMode::cascade;
    const bool sculptHeard =
        sculptLoaded && (mode == EngineMode::sculpt || (transports && target == TargetSource::sculpt));
    if (params.choice(ParamId::auditionLoop) != static_cast<int>(AuditionLoop::off) || sculptHeard ||
        (transports && (params.on(ParamId::freeze) || reach(ParamId::feedback, true) > 0.001)))
        return std::numeric_limits<double>::infinity();

    // An impulse sits in the analysis window for one frame and in the overlap-add for another; the corpus kernel
    // runs kCorpusPartitions partitions past its first.
    const double sr = impl_->sampleRate;
    const int n = impl_->fftSize;
    const double frameSamples = static_cast<double>(latencySamples() + 2 * n) +
                                (convolves ? static_cast<double>((kCorpusPartitions + 1) * (n / 2)) : 0.0);
    // The SVF rings at its corner with an envelope of time constant 2Q/w0, from a peak up to Q times the input.
    const double q = law::filterQFromRes(reach(ParamId::filterRes, true));
    const double w0 = kTwoPi * law::clampFilterHz(reach(ParamId::filterHz, false), sr);
    const double filterRing = 2.0 * q / w0 * std::log(q * std::pow(10.0, 90.0 / 20.0));
    // The transport lifts any frame with input in it to the target's energy, so it sounds until the Sub Shield's
    // high band (LR4, time constant sqrt(2)/w) has fallen to the transport's mass floor, ~40 time constants down.
    const double subW = kTwoPi * law::clampSubSplitHz(reach(ParamId::subSplit, false), sr);
    const double subLinger = transports && params.on(ParamId::subShield) ? 40.0 * std::sqrt(2.0) / subW : 0.0;
    // The tilt and the sub split's own ring settle within this.
    constexpr double kGuardSeconds = 0.25;
    return frameSamples / sr + filterRing + subLinger + kGuardSeconds;
}

const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

void Engine::renderAuditionStem(AuditionLoop loop, double sampleRate, double bpm, int numSamples,
                                std::vector<float>& outL, std::vector<float>& outR) {
    outL.assign(static_cast<std::size_t>(std::max(0, numSamples)), 0.0f);
    outR.assign(static_cast<std::size_t>(std::max(0, numSamples)), 0.0f);
    if (loop == AuditionLoop::off || numSamples <= 0)
        return;
    AuditionSynth synth;
    synth.prepare(sampleRate);
    const double beatsPerSample = std::clamp(bpm, 40.0, 260.0) / (60.0 * std::max(sampleRate, 8000.0));
    for (int i = 0; i < numSamples; ++i)
        synth.processSample(loop, static_cast<double>(i) * beatsPerSample, bpm, outL[static_cast<std::size_t>(i)],
                            outR[static_cast<std::size_t>(i)]);
}

bool SculptBake::sameAs(const SculptBake& other) const noexcept {
    constexpr double eps = 1.0e-3;
    return mode == other.mode && std::abs(delayWarp - other.delayWarp) < eps &&
           std::abs(echoRate - other.echoRate) < eps && std::abs(sculptSpread - other.sculptSpread) < eps &&
           std::abs(sculptAmpWeight - other.sculptAmpWeight) < eps;
}

SculptBake sculptBakeAtMacros(const Params& params, const ModRoutes& routes) noexcept {
    ModValues mv{};
    for (int k = 0; k < kMacroCount; ++k)
        mv[macroSource(k)] = static_cast<double>(params[macroParam(k)]);
    ModSums ms{};
    sumModRoutes(routes, mv, ms);
    auto at = [&](ParamId id) { return ms.read(id, static_cast<double>(params[id])); };
    return {static_cast<SculptMode>(params.choice(ParamId::sculptMode)), at(ParamId::delayWarp), at(ParamId::echoRate),
            at(ParamId::sculptSpread), at(ParamId::sculptAmpWeight)};
}

bool Engine::renderOffline(const Params& params, const ModRoutes& routes, const ModCurves& curves, double sampleRate,
                           double bpm, int bars, const float* inLeft, const float* inRight, int inLen,
                           const float* scLeft, const float* scRight, int scLen, const SculptBuffer* sculptBuf,
                           const CorpusBank* userCorpus, std::vector<float>& outLeft, std::vector<float>& outRight,
                           AuditionLoop fallbackLoop, const RenderCancelFn& cancelled) {
    const double sr = std::clamp(sampleRate, 8000.0, 192000.0);
    const double safeBpm = std::clamp(bpm, 40.0, 260.0);
    const int safeBars = std::clamp(bars, 1, 8);
    const int totalSamples =
        std::max(512, static_cast<int>(std::lround(static_cast<double>(safeBars) * 4.0 * (60.0 / safeBpm) * sr)));

    std::vector<float> srcL(static_cast<std::size_t>(totalSamples), 0.0f);
    std::vector<float> srcR(static_cast<std::size_t>(totalSamples), 0.0f);
    if (inLeft != nullptr && inLen > 0) {
        for (int i = 0; i < totalSamples; ++i) {
            const int idx = i % inLen;
            srcL[static_cast<std::size_t>(i)] = inLeft[idx];
            srcR[static_cast<std::size_t>(i)] = (inRight != nullptr ? inRight[idx] : inLeft[idx]);
        }
    } else {
        const auto loop = static_cast<AuditionLoop>(params.choice(ParamId::auditionLoop));
        renderAuditionStem(loop != AuditionLoop::off ? loop : fallbackLoop, sr, safeBpm, totalSamples, srcL, srcR);
    }

    Engine engine;
    const int fft = fftSizeFor(params);
    engine.prepare(sr, 256, fft);
    engine.setRoutes(routes);
    engine.setModCurves(curves);

    if (userCorpus != nullptr && userCorpus->valid())
        engine.publishUserCorpus(std::make_shared<CorpusBank>(*userCorpus));

    // If Sculpt mode or TargetSource::sculpt is active and caller didn't pass a pre-baked SculptBuffer,
    // auto-bake the Giant-FFT Time Sculpture directly from the input phrase!
    const auto mode = static_cast<EngineMode>(params.choice(ParamId::engineMode));
    const auto targetSrc = static_cast<TargetSource>(params.choice(ParamId::targetSource));
    if (sculptBuf != nullptr && sculptBuf->valid()) {
        engine.publishSculpt(std::make_shared<SculptBuffer>(*sculptBuf));
    } else if (mode == EngineMode::sculpt || targetSrc == TargetSource::sculpt) {
        const int capBars = captureBarsCount(params);
        const int capLen = std::min(
            totalSamples,
            std::max(512, static_cast<int>(std::lround(static_cast<double>(capBars) * 4.0 * (60.0 / safeBpm) * sr))));
        const auto bake = sculptBakeAtMacros(params, routes);
        auto baked =
            sculptStereoPhrase(srcL.data(), srcR.data(), capLen, sr, safeBpm, capBars, bake.mode, bake.delayWarp,
                               bake.echoRate, bake.sculptSpread, bake.sculptAmpWeight, "Auto Sculpt", cancelled);
        if (cancelled && cancelled())
            return false;
        engine.publishSculpt(std::make_shared<SculptBuffer>(std::move(baked)));
    }

    // Never double-trigger real-time audition on top of `srcL/srcR`
    Params renderParams = params;
    renderParams[ParamId::auditionLoop] = 0.0f;

    // Warm up through exact latency so output is 100% aligned from sample 0!
    const int lat = engine.latencySamples();
    const int runLen = totalSamples + lat;
    outLeft.assign(static_cast<std::size_t>(totalSamples), 0.0f);
    outRight.assign(static_cast<std::size_t>(totalSamples), 0.0f);

    std::array<float, 256> blkL{}, blkR{}, blkScL{}, blkScR{};
    const double beatsPerSample = safeBpm / (60.0 * sr);

    for (int offset = 0; offset < runLen; offset += 256) {
        if (cancelled && cancelled())
            return false;
        const int n = std::min(256, runLen - offset);
        for (int i = 0; i < n; ++i) {
            const int srcIdx = (offset + i) % totalSamples;
            blkL[static_cast<std::size_t>(i)] = srcL[static_cast<std::size_t>(srcIdx)];
            blkR[static_cast<std::size_t>(i)] = srcR[static_cast<std::size_t>(srcIdx)];
            if (scLeft != nullptr && scLen > 0) {
                const int scIdx = (offset + i) % scLen;
                blkScL[static_cast<std::size_t>(i)] = scLeft[scIdx];
                blkScR[static_cast<std::size_t>(i)] = (scRight != nullptr ? scRight[scIdx] : scLeft[scIdx]);
            }
        }
        Transport tr{};
        tr.bpm = safeBpm;
        tr.ppq = static_cast<double>(offset) * beatsPerSample;
        tr.playing = true;
        engine.process(renderParams, tr, blkL.data(), blkR.data(), n,
                       (scLeft != nullptr && scLen > 0) ? blkScL.data() : nullptr,
                       (scLeft != nullptr && scLen > 0) ? blkScR.data() : nullptr);

        for (int i = 0; i < n; ++i) {
            const int outIdx = offset + i - lat;
            if (outIdx >= 0 && outIdx < totalSamples) {
                outLeft[static_cast<std::size_t>(outIdx)] = blkL[static_cast<std::size_t>(i)];
                outRight[static_cast<std::size_t>(outIdx)] = blkR[static_cast<std::size_t>(i)];
            }
        }
    }
    return true;
}

} // namespace cn
