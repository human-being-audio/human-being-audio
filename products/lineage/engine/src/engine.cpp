// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ln/engine.h"

#include "ln/dsp_law.h"

#include <hba/core/note_name.h>
#include <hba/dsp/adaa.h>
#include <hba/dsp/allpass.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/freq_shift.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oscillator.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/sample_exchange.h>
#include <hba/dsp/spice_drive.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/unison.h>
#include <hba/dsp/va_filter.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace ln {

namespace {
constexpr double kPi = hba::dsp::kPi;
constexpr double kTwoPi = hba::dsp::kTwoPi;

// Symmetric 15-tap Hann-windowed half-band FIR kernel for offline 2x mipmap decimation.
// Cutoff = 0.42 * Nyquist so consecutive octave mips roll off cleanly with zero foldback.
std::array<double, 15> makeHalfbandKernel() {
    std::array<double, 15> h{};
    double sum = 0.0;
    constexpr int kHalf = 7;
    constexpr double kFc = 0.42;
    for (int i = 0; i < 15; ++i) {
        const int n = i - kHalf;
        const double sinc =
            (n == 0) ? kFc : (std::sin(kPi * kFc * static_cast<double>(n)) / (kPi * static_cast<double>(n)));
        const double win = 0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(i) / 14.0);
        h[static_cast<std::size_t>(i)] = sinc * win;
        sum += h[static_cast<std::size_t>(i)];
    }
    for (double& v : h)
        v /= sum;
    return h;
}

void decimate2x(const std::vector<float>& src, std::vector<float>& dst) {
    static const auto kKernel = makeHalfbandKernel();
    const int srcLen = static_cast<int>(src.size());
    const int dstLen = std::max(8, srcLen / 2);
    dst.resize(static_cast<std::size_t>(dstLen));
    for (int i = 0; i < dstLen; ++i) {
        const int center = i * 2;
        double acc = 0.0;
        for (int t = 0; t < 15; ++t) {
            const int idx = std::clamp(center + t - 7, 0, srcLen - 1);
            acc += kKernel[static_cast<std::size_t>(t)] * static_cast<double>(src[static_cast<std::size_t>(idx)]);
        }
        dst[static_cast<std::size_t>(i)] = static_cast<float>(acc);
    }
}
} // namespace

void PrintBuffer::computePeaks() {
    peaks.fill(0.0f);
    if (!valid())
        return;
    for (int i = 0; i < kWaveformPoints; ++i) {
        const int a = (i * length) / kWaveformPoints;
        const int b = std::max(a + 1, ((i + 1) * length) / kWaveformPoints);
        float pk = 0.0f;
        for (int s = a; s < b && s < length; ++s) {
            const auto si = static_cast<std::size_t>(s);
            pk = std::max(pk, std::max(std::abs(left[si]), std::abs(right[si])));
        }
        peaks[static_cast<std::size_t>(i)] = std::clamp(pk, 0.0f, 1.0f);
    }
}

void PrintBuffer::buildMipmaps() {
    if (!valid()) {
        for (auto& v : mipLeft)
            v.clear();
        for (auto& v : mipRight)
            v.clear();
        return;
    }
    const std::vector<float>* prevL = &left;
    const std::vector<float>* prevR = &right;
    for (int lvl = 0; lvl < kMipLevels - 1; ++lvl) {
        decimate2x(*prevL, mipLeft[static_cast<std::size_t>(lvl)]);
        decimate2x(*prevR, mipRight[static_cast<std::size_t>(lvl)]);
        prevL = &mipLeft[static_cast<std::size_t>(lvl)];
        prevR = &mipRight[static_cast<std::size_t>(lvl)];
    }
}

int PrintBuffer::detectPitchMidi(const float* leftIn, const float* rightIn, int len, double sr, int fallbackMidi) {
    if (leftIn == nullptr || len < 1024 || sr < 8000.0)
        return fallbackMidi;

    // Pick the loudest 4096-sample analysis window (skipping leading silence/attack).
    const int winLen = std::min(len, std::max(2048, static_cast<int>(sr * 0.12)));
    const int minLag = std::max(8, static_cast<int>(std::floor(sr / 380.0)));
    const int maxLag = std::min(winLen / 2 - 2, static_cast<int>(std::ceil(sr / 27.5)));
    if (maxLag <= minLag + 4)
        return fallbackMidi;

    // Scan up to 8 candidate offsets to find a strong sustained segment.
    int bestStart = 0;
    double bestEnergy = 0.0;
    const int maxStart = std::max(0, len - winLen);
    for (int k = 0; k < 8; ++k) {
        const int st = (maxStart * k) / 7;
        double e = 0.0;
        for (int i = 0; i < winLen; i += 4) {
            const double m = 0.5 * (static_cast<double>(leftIn[st + i]) +
                                    static_cast<double>(rightIn ? rightIn[st + i] : leftIn[st + i]));
            e += m * m;
        }
        if (e > bestEnergy) {
            bestEnergy = e;
            bestStart = st;
        }
    }
    if (bestEnergy < 1.0e-7)
        return fallbackMidi;

    // Mild 1-pole low-pass at 500 Hz before YIN so bright Reese harmonics never trick the lag finder.
    std::vector<double> mono(static_cast<std::size_t>(winLen), 0.0);
    const double lpCoef = hba::dsp::onePoleCoef(1.0 / (kTwoPi * 500.0), 1.0 / sr);
    double lpState = 0.0;
    for (int i = 0; i < winLen; ++i) {
        const double raw = 0.5 * (static_cast<double>(leftIn[bestStart + i]) +
                                  static_cast<double>(rightIn ? rightIn[bestStart + i] : leftIn[bestStart + i]));
        lpState += lpCoef * (raw - lpState);
        mono[static_cast<std::size_t>(i)] = lpState;
    }

    const int nCompare = winLen - maxLag - 1;
    std::vector<double> diff(static_cast<std::size_t>(maxLag + 1), 0.0);
    for (int tau = 1; tau <= maxLag; ++tau) {
        double sum = 0.0;
        for (int j = 0; j < nCompare; ++j) {
            const double d = mono[static_cast<std::size_t>(j)] - mono[static_cast<std::size_t>(j + tau)];
            sum += d * d;
        }
        diff[static_cast<std::size_t>(tau)] = sum;
    }

    // YIN cumulative mean normalized difference function (CMNDF)
    std::vector<double> cmnd(static_cast<std::size_t>(maxLag + 1), 1.0);
    double running = 0.0;
    for (int tau = 1; tau <= maxLag; ++tau) {
        running += diff[static_cast<std::size_t>(tau)];
        cmnd[static_cast<std::size_t>(tau)] =
            running > 1.0e-12 ? (diff[static_cast<std::size_t>(tau)] * static_cast<double>(tau) / running) : 1.0;
    }

    // Find first local minimum below 0.22 threshold, or global minimum below 0.35.
    int bestTau = -1;
    for (int tau = minLag + 1; tau < maxLag; ++tau) {
        const double v = cmnd[static_cast<std::size_t>(tau)];
        if (v < 0.22 && v <= cmnd[static_cast<std::size_t>(tau - 1)] && v <= cmnd[static_cast<std::size_t>(tau + 1)]) {
            bestTau = tau;
            break;
        }
    }
    if (bestTau < 0) {
        double bestVal = 0.35;
        for (int tau = minLag + 1; tau < maxLag; ++tau) {
            const double v = cmnd[static_cast<std::size_t>(tau)];
            if (v < bestVal) {
                bestVal = v;
                bestTau = tau;
            }
        }
    }
    if (bestTau <= 0)
        return fallbackMidi;

    // Parabolic interpolation around bestTau for sub-sample frequency precision
    const double s0 = cmnd[static_cast<std::size_t>(bestTau - 1)];
    const double s1 = cmnd[static_cast<std::size_t>(bestTau)];
    const double s2 = cmnd[static_cast<std::size_t>(bestTau + 1)];
    const double denom = 2.0 * (s0 - 2.0 * s1 + s2);
    const double shift = std::abs(denom) > 1.0e-12 ? std::clamp((s0 - s2) / denom, -0.5, 0.5) : 0.0;
    const double hz = sr / (static_cast<double>(bestTau) + shift);
    if (!std::isfinite(hz) || hz < 25.0 || hz > 400.0)
        return fallbackMidi;
    const int midi = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(hz / 440.0)));
    return std::clamp(midi, 18, 66);
}

void PrintBuffer::resampleLanczos(const float* inL, const float* inR, int inLen, double srcRate, double dstRate,
                                  std::vector<float>& outL, std::vector<float>& outR, int maxOutSamples) {
    if (inL == nullptr || inLen <= 0 || srcRate <= 0.0 || dstRate <= 0.0 || maxOutSamples < 65) {
        outL.clear();
        outR.clear();
        return;
    }
    const double ratio = srcRate / dstRate;
    const int rawDst = static_cast<int>(std::lround(static_cast<double>(inLen) / ratio));
    if (rawDst < 65) {
        outL.clear();
        outR.clear();
        return;
    }
    const int dstLen = std::min(rawDst, maxOutSamples);
    outL.assign(static_cast<std::size_t>(dstLen), 0.0f);
    outR.assign(static_cast<std::size_t>(dstLen), 0.0f);

    if (std::abs(ratio - 1.0) < 1.0e-6) {
        const int copyN = std::min(inLen, dstLen);
        for (int i = 0; i < copyN; ++i) {
            outL[static_cast<std::size_t>(i)] = inL[i];
            outR[static_cast<std::size_t>(i)] = inR ? inR[i] : inL[i];
        }
        return;
    }

    constexpr int kRadius = 8; // 16-tap Lanczos windowed sinc
    const double cutoff = ratio > 1.0 ? (1.0 / ratio) : 1.0;
    const double winRadius = static_cast<double>(kRadius) / cutoff;
    const int tapHalf = static_cast<int>(std::ceil(winRadius));

    for (int i = 0; i < dstLen; ++i) {
        const double srcPos = static_cast<double>(i) * ratio;
        const int center = static_cast<int>(std::floor(srcPos));
        double sumL = 0.0, sumR = 0.0, wSum = 0.0;
        for (int k = center - tapHalf; k <= center + tapHalf; ++k) {
            const double dx = srcPos - static_cast<double>(k);
            const double scaled = dx * cutoff;
            if (std::abs(scaled) >= static_cast<double>(kRadius))
                continue;
            double w = 1.0;
            if (std::abs(scaled) > 1.0e-9) {
                const double px = kPi * scaled;
                const double pa = px / static_cast<double>(kRadius);
                w = (std::sin(px) / px) * (std::sin(pa) / pa);
            }
            const int idx = std::clamp(k, 0, inLen - 1);
            sumL += w * static_cast<double>(inL[idx]);
            sumR += w * static_cast<double>(inR ? inR[idx] : inL[idx]);
            wSum += w;
        }
        const double inv = wSum > 1.0e-9 ? (1.0 / wSum) : 1.0;
        outL[static_cast<std::size_t>(i)] = static_cast<float>(sumL * inv);
        outR[static_cast<std::size_t>(i)] = static_cast<float>(sumR * inv);
    }
}

namespace {

constexpr int kNumVoices = 7;
constexpr int kMaxPolyVoices = 4;
constexpr int kMaxHeldNotes = 16;
constexpr double kCombMinHz = static_cast<double>(spec(ParamId::filt1Hz).min);
constexpr int kDisperseStages = law::kDisperseStages;
constexpr int kPhaserStages = law::kPhaserStages;
constexpr double kControlSec = 0.005;
constexpr double kPrintXfadeSec = 0.015;

static_assert(kNumVoices == hba::dsp::kMaxUnison);
constexpr auto kDetuneOffsets = [] {
    auto offsets = hba::dsp::kSymmetricOffsets;
    std::sort(offsets.begin(), offsets.end());
    return offsets;
}();
constexpr std::array<double, kNumVoices> kVoicePan{-0.92, 0.76, -0.48, 0.0, 0.48, -0.76, 0.92};
constexpr std::array<double, kNumVoices> kInitPhases{0.0, 0.371, 0.719, 0.143, 0.583, 0.867, 0.241};

inline float hermiteRead(const float* buf, int length, double pos) noexcept LN_NONBLOCKING {
    if (buf == nullptr || length <= 4)
        return 0.0f;
    const double wrapped = std::clamp(pos, 0.0, static_cast<double>(length - 1));
    const int i1 = std::clamp(static_cast<int>(wrapped), 0, length - 1);
    const double frac = wrapped - static_cast<double>(i1);
    const int i0 = std::max(0, i1 - 1);
    const int i2 = std::min(length - 1, i1 + 1);
    const int i3 = std::min(length - 1, i1 + 2);
    const double y0 = static_cast<double>(buf[i0]);
    const double y1 = static_cast<double>(buf[i1]);
    const double y2 = static_cast<double>(buf[i2]);
    const double y3 = static_cast<double>(buf[i3]);
    const double c0 = y1;
    const double c1 = 0.5 * (y2 - y0);
    const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
    const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
    return static_cast<float>(((c3 * frac + c2) * frac + c1) * frac + c0);
}

// Bandlimited mipmapped Hermite read: blends adjacent octave mip levels when step > 1.0 (zero foldback aliasing!).
inline void readMipStereo(const PrintBuffer& slot, double pos, double step, float& outL,
                          float& outR) noexcept LN_NONBLOCKING {
    if (step <= 1.02 || slot.mipLeft[0].empty()) {
        outL = hermiteRead(slot.left.data(), slot.length, pos);
        outR = hermiteRead(slot.right.data(), slot.length, pos);
        return;
    }
    const double lvl = std::clamp(std::log2(step), 0.0, static_cast<double>(PrintBuffer::kMipLevels - 1));
    const int lo = std::clamp(static_cast<int>(std::floor(lvl)), 0, PrintBuffer::kMipLevels - 1);
    const int hi = std::min(lo + 1, PrintBuffer::kMipLevels - 1);
    const double frac = lvl - static_cast<double>(lo);

    const auto readLevel = [&](int level, float& l, float& r) noexcept LN_NONBLOCKING {
        if (level == 0) {
            l = hermiteRead(slot.left.data(), slot.length, pos);
            r = hermiteRead(slot.right.data(), slot.length, pos);
            return;
        }
        const auto idx = static_cast<std::size_t>(level - 1);
        const auto& ml = slot.mipLeft[idx];
        const auto& mr = slot.mipRight[idx];
        const double scale = static_cast<double>(1 << level);
        const int mLen = static_cast<int>(ml.size());
        l = hermiteRead(ml.data(), mLen, pos / scale);
        r = hermiteRead(mr.data(), mLen, pos / scale);
    };

    float l0 = 0.0f, r0 = 0.0f;
    readLevel(lo, l0, r0);
    if (hi == lo || frac < 1.0e-4) {
        outL = l0;
        outR = r0;
        return;
    }
    float l1 = 0.0f, r1 = 0.0f;
    readLevel(hi, l1, r1);
    outL = static_cast<float>((1.0 - frac) * static_cast<double>(l0) + frac * static_cast<double>(l1));
    outR = static_cast<float>((1.0 - frac) * static_cast<double>(r0) + frac * static_cast<double>(r1));
}

struct CombUnit {
    std::vector<double> delay;
    int mask = 0;
    int writePos = 0;
    double lpState = 0.0;

    void prepare(double osRate) {
        int size = 1024;
        while (static_cast<double>(size) < osRate / kCombMinHz + 8.0)
            size *= 2;
        delay.assign(static_cast<std::size_t>(size), 0.0);
        mask = size - 1;
        reset();
    }

    void reset() noexcept LN_NONBLOCKING {
        std::fill(delay.begin(), delay.end(), 0.0);
        writePos = 0;
        lpState = 0.0;
    }

    double process(double x, double hz, double res01, double sr) noexcept LN_NONBLOCKING {
        if (delay.empty())
            return x;
        const double safeHz = std::clamp(hz, kCombMinHz, std::min(8000.0, 0.35 * sr));
        const double dSamp = std::clamp(sr / safeHz, 2.0, static_cast<double>(mask - 3));
        double readPos = static_cast<double>(writePos) - dSamp;
        if (readPos < 0.0)
            readPos += static_cast<double>(mask + 1);
        const int i0 = static_cast<int>(readPos) & mask;
        const int i1 = (i0 + 1) & mask;
        const double f = readPos - std::floor(readPos);
        const double delayed =
            delay[static_cast<std::size_t>(i0)] * (1.0 - f) + delay[static_cast<std::size_t>(i1)] * f;
        lpState += 0.35 * (delayed - lpState);
        const double fb = std::clamp(0.15 + 0.78 * res01, 0.0, 0.93);
        const double toWrite = hba::dsp::softGuard(x + fb * lpState, 1.8, 3.0);
        delay[static_cast<std::size_t>(writePos)] = toWrite;
        writePos = (writePos + 1) & mask;
        return (x + 0.85 * delayed) * (1.0 / (1.0 + 0.75 * fb));
    }
};

struct PhaserUnit {
    std::array<hba::dsp::AllpassPair, kPhaserStages> stages{};
    double fbState = 0.0;

    void reset() noexcept LN_NONBLOCKING {
        for (auto& st : stages)
            st.reset();
        fbState = 0.0;
    }

    void setFreq(double hz, double sr) noexcept LN_NONBLOCKING {
        for (std::size_t i = 0; i < static_cast<std::size_t>(kPhaserStages); ++i)
            stages[i].setFreq(std::clamp(hz * law::kPhaserRatios[i], 40.0, 0.44 * sr), sr);
    }

    double process(double x, double res01) noexcept LN_NONBLOCKING {
        const double fb = std::clamp(res01 * 0.74, 0.0, 0.76);
        double y = hba::dsp::softGuard(x - fb * fbState, 2.0, 3.5);
        for (auto& st : stages)
            y = st.process(y);
        fbState = y;
        return 0.55 * x + 0.55 * y;
    }
};

// Simple ADSR state per voice / mono engine.
struct AmpEnv {
    enum class Stage : std::uint8_t { idle, attack, decay, release };
    Stage stage = Stage::idle;
    double value = 0.0;

    void reset() noexcept LN_NONBLOCKING {
        stage = Stage::idle;
        value = 0.0;
    }
    void trigger() noexcept LN_NONBLOCKING { stage = Stage::attack; }
    void release() noexcept LN_NONBLOCKING {
        if (stage != Stage::idle)
            stage = Stage::release;
    }
    double step(double atkCoef, double decCoef, double susLvl, double relCoef) noexcept LN_NONBLOCKING {
        switch (stage) {
        case Stage::idle:
            value = 0.0;
            break;
        case Stage::attack:
            value += atkCoef * (1.05 - value);
            if (value >= 1.0) {
                value = 1.0;
                stage = Stage::decay;
            }
            break;
        case Stage::decay:
            value += decCoef * (susLvl - value);
            break;
        case Stage::release:
            value += relCoef * (0.0 - value);
            if (value < 1.0e-5) {
                value = 0.0;
                stage = Stage::idle;
            }
            break;
        }
        return value;
    }
};

} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int osFactor = 4;
    double osRate = 192000.0;
    double controlCoef = 0.01;
    double xfadeStep = 0.001;

    hba::dsp::SampleExchange<PrintHandle> prints;
    double printXfade = 1.0;

    std::array<hba::dsp::Decimator, 2> decimators{};
    int decimatorLatency = 0;

    // Gen-0 voice oscillator phases & Soft-Sync directions
    double masterPhase = 0.0;
    std::array<double, kNumVoices> voicePhase = kInitPhases;
    std::array<double, kNumVoices> slavePhase = kInitPhases;
    std::array<double, kNumVoices> slaveDir{1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0};
    std::array<double, kNumVoices> fmModPhase = kInitPhases;
    double subWarmthLpState = 0.0;
    hba::dsp::PhaseRotator subRotator{};
    std::array<hba::dsp::Lr4Highpass, 2> preSculptHp{};
    hba::dsp::Lr4Highpass postSideHp{};

    // Gen-1 Filters, Shaper, Dispersion & 3-band Density (stereo)
    std::array<hba::dsp::SvfState, 2> f1A{}, f1B{};
    std::array<hba::dsp::TptPostPole1Ladder, 2> f1PostP1{};
    std::array<hba::dsp::StaggeredFilter5, 2> f1Stagger5{};
    hba::dsp::HilbertCoefs hilbertCoefs{};
    std::array<hba::dsp::FreqShifterVoice, 2> f1FreqShift{};
    std::array<hba::dsp::VariSlopeFilter, 2> f1VariSlope{};
    std::array<std::array<hba::dsp::SvfState, 3>, 2> f1Formant{};
    std::array<CombUnit, 2> f1Comb{};
    std::array<hba::dsp::MultiShaperAdaa2, 2> shaper{};
    std::array<hba::dsp::DcBlocker, 2> shaperDc{};
    std::array<hba::dsp::SpiceOverdrive, 2> spiceDrive{};
    std::array<hba::dsp::SpiceOverdrive, 2> prevSpiceDrive{};
    // Key-tracked Rate+Follow state (stereo)
    std::array<double, 2> rateHold{0.0, 0.0};
    double ratePhase = 0.0;

    DriveType activeDriveType = DriveType::tube;
    DriveType prevDriveType = DriveType::tube;
    double shaperXfade = 1.0;

    std::array<hba::dsp::SvfState, 2> f2A{}, f2B{};
    std::array<PhaserUnit, 2> f2Phaser{};
    std::array<std::array<hba::dsp::AllpassPair, kDisperseStages>, 2> disperseAp{};
    std::array<hba::dsp::ThreeBandSplit, 2> densitySplit{};
    std::array<double, 3> bandEnv{0.15, 0.15, 0.15};

    // Gen-2 Strata playback & Post-sculpt
    struct StrataHead {
        double cursor = 0.0;
        double pingDir = 1.0;
        double scrubPos = 0.0;
        bool scrubInit = false;
        double freezePhase = 0.0;
    };
    StrataHead strataHead{};
    StrataHead prevStrataHead{};
    double scrubFadeMs = -1.0;
    double scrubCoef = 1.0;
    std::array<hba::dsp::Adaa1<hba::dsp::TanhShaper>, 2> postShaper{};
    std::array<hba::dsp::SvfState, 2> postTiltLp{};
    std::array<hba::dsp::Lr4Highpass, 2> strataHp{};
    std::array<hba::dsp::Lr4Split, 2> g1BandSplit{};
    std::array<hba::dsp::Lr4Split, 2> g2BandSplit{};
    hba::dsp::Limiter limiter{};

    // Note / envelope / expression state (Mono / Legato + 4-Voice Polyphonic pool with per-voice Strata!)
    struct PolyVoice {
        int midiNote = 29;
        bool gate = false;
        bool sustained = false;
        double vel = 0.9;
        AmpEnv ampEnv{};
        std::uint64_t age = 0;
        hba::dsp::Smoother smNote{};
        std::array<double, kNumVoices> voicePhase = kInitPhases;
        std::array<double, kNumVoices> slavePhase = kInitPhases;
        std::array<double, kNumVoices> slaveDir{1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0};
        std::array<double, kNumVoices> fmModPhase = kInitPhases;
        StrataHead strataHead{};
        StrataHead prevStrataHead{};

        void reset() noexcept LN_NONBLOCKING {
            midiNote = 29;
            gate = false;
            sustained = false;
            vel = 0.9;
            ampEnv.reset();
            age = 0;
            smNote.reset();
            voicePhase = kInitPhases;
            slavePhase = kInitPhases;
            slaveDir.fill(1.0);
            fmModPhase = kInitPhases;
            strataHead = {};
            prevStrataHead = {};
        }
    };
    std::array<PolyVoice, kMaxPolyVoices> polyVoices{};
    std::uint64_t voiceAgeCounter = 0;
    PlayMode currentPlayMode = PlayMode::mono;
    PlayMode prevPlayMode = PlayMode::mono;
    GlideMode currentGlideMode = GlideMode::always;
    bool dronePolyActive = false;
    bool inSilentSleep = true;
    int tailSilentSamples = 0;
    int tailTotalSamples = 0;

    std::array<int, kMaxHeldNotes> noteStack{};
    int noteCount = 0;
    int activeNote = 29;
    int lastDroneChoice = 5;
    bool hasReceivedMidi = false;
    bool gate = false;
    bool sustainDown = false;
    double rawVelocity = 0.95;
    AmpEnv ampEnv{};
    double pitchBendSt = 0.0;
    double modWheel = 0.0;
    double timbreCtrl = 0.5;
    double aftertouch = 0.0;
    double noteRandom = 0.0;
    std::uint32_t noteCounter = 0;
    bool padNoteActive = false;

    // Smoothers (one per continuous modulation destination + base params)
    hba::dsp::Smoother smNoteMidi{}, smBend{}, smPadX{}, smPadY{};
    hba::dsp::Smoother smFilt1{}, smFilt1Res{}, smFilt1Keytrack{}, smDrive{}, smAsym{}, smTone{}, smFilt2{},
        smFilt2Res{}, smDisperse{}, smDensity{}, smWidth{}, smUnison{}, smDetune{}, smSubLevel{}, smSubWarmth{},
        smSubSplit{}, smSubCos{}, smSubSin{}, smGenMix{}, smStrataPos{}, smStrataSpan{}, smStrataPitch{},
        smStrataFine{}, smStrataFade{}, smStrataSplit{}, smPostDrive{}, smPostTone{}, smOutGain{}, smLimit{},
        smCeiling{};

    // Modulation matrix & curves
    ModCurves modCurves = defaultModCurves();
    ModRoutes modRoutes = defaultRoutes();

    // Clocks
    double freePpq = 0.0;
    double releasePpq = -1.0;
    std::uint64_t freeSamples = 0;
    std::uint64_t noteSamples = 0;
    std::uint64_t sampleIndex = 0;
    int scopeWrite = 0;

    // Persistent filter coefficients for bit-exact block-size invariance
    hba::dsp::SvfCoefs cF1{}, cF2L{}, cF2R{}, cF2HiL{}, cF2HiR{}, cSubSplit{}, cBandLo{}, cBandHi{}, cPostTilt{},
        cStrataSplit{};
    double subWarmthCoef = 0.05;
    std::array<hba::dsp::SvfCoefs, 3> cFormant{};
    std::array<double, 3> formGain{1.0, 0.7, 0.3};

    TelemetrySnapshot tel{};

    void prepare(double sr, int /*maxBlock*/, int factor) {
        sampleRate = std::max(sr, 22050.0);
        osFactor = (factor == 2 || factor == 4 || factor == 8) ? factor : 4;
        osRate = sampleRate * static_cast<double>(osFactor);
        controlCoef = hba::dsp::onePoleCoef(kControlSec, 1.0 / sampleRate);
        subWarmthCoef = hba::dsp::onePoleCoef(1.0 / (kTwoPi * 360.0), 1.0 / sampleRate);
        xfadeStep = 1.0 / std::max(1.0, kPrintXfadeSec * sampleRate);

        for (auto& dec : decimators)
            dec.prepare(osFactor);
        decimatorLatency = static_cast<int>(std::lround(measureDecimatorDelay(osFactor)));
        for (auto& comb : f1Comb)
            comb.prepare(osRate);
        hilbertCoefs = hba::dsp::HilbertCoefs::make(osRate);
        for (int c = 0; c < 2; ++c) {
            shaperDc[static_cast<std::size_t>(c)].prepare(12.0, osRate);
            spiceDrive[static_cast<std::size_t>(c)].prepare(osRate);
            prevSpiceDrive[static_cast<std::size_t>(c)].prepare(osRate);
        }
        subRotator.prepare(sampleRate);
        limiter.prepare(sampleRate);
        cBandLo = hba::dsp::butterworth(260.0, sampleRate);
        cBandHi = hba::dsp::butterworth(2800.0, sampleRate);
        cPostTilt = hba::dsp::butterworth(900.0, sampleRate);
        cStrataSplit = hba::dsp::butterworth(460.0, sampleRate);
        reset();
    }

    static double measureDecimatorDelay(int factor) {
        hba::dsp::Decimator probe;
        probe.prepare(factor);
        std::array<float, hba::dsp::kMaxOversampling> buf{};
        double moment = 0.0, sum = 0.0;
        for (int n = 0; n < 4096; ++n) {
            buf.fill(0.0f);
            if (n == 0)
                buf[0] = 1.0f;
            const double y = static_cast<double>(probe.process(buf.data()));
            moment += static_cast<double>(n) * y;
            sum += y;
        }
        return sum != 0.0 ? moment / sum : 0.0;
    }

    void reset() noexcept LN_NONBLOCKING {
        for (auto& dec : decimators)
            dec.reset();
        subRotator.reset();
        for (auto& hp : preSculptHp)
            hp.reset();
        postSideHp.reset();
        for (int c = 0; c < 2; ++c) {
            const auto ci = static_cast<std::size_t>(c);
            f1A[ci].reset();
            f1B[ci].reset();
            f1PostP1[ci].reset(0x5A170001u + static_cast<std::uint32_t>(c) * 919u);
            f1Stagger5[ci].reset();
            f1FreqShift[ci].reset();
            f1VariSlope[ci].reset();
            for (auto& fm : f1Formant[ci])
                fm.reset();
            f1Comb[ci].reset();
            shaper[ci].reset();
            shaperDc[ci].reset();
            spiceDrive[ci].reset();
            prevSpiceDrive[ci].reset();
            f2A[ci].reset();
            f2B[ci].reset();
            f2Phaser[ci].reset();
            for (auto& ap : disperseAp[ci])
                ap.reset();
            densitySplit[ci].reset();
            postShaper[ci].reset();
            postTiltLp[ci].reset();
            strataHp[ci].reset();
            g1BandSplit[ci].reset();
            g2BandSplit[ci].reset();
        }
        rateHold = {0.0, 0.0};
        ratePhase = 0.0;
        bandEnv = {0.15, 0.15, 0.15};
        limiter.reset();

        masterPhase = 0.0;
        voicePhase = kInitPhases;
        slavePhase = kInitPhases;
        slaveDir.fill(1.0);
        fmModPhase = kInitPhases;
        subWarmthLpState = 0.0;
        strataHead = {};
        prevStrataHead = {};
        scrubFadeMs = -1.0;
        scrubCoef = 1.0;

        for (auto& pv : polyVoices)
            pv.reset();
        voiceAgeCounter = 0;
        currentPlayMode = PlayMode::mono;
        prevPlayMode = PlayMode::mono;
        currentGlideMode = GlideMode::always;
        dronePolyActive = false;
        inSilentSleep = true;
        tailSilentSamples = 0;
        tailTotalSamples = 0;

        noteCount = 0;
        activeNote = 29;
        lastDroneChoice = 5;
        hasReceivedMidi = false;
        gate = false;
        sustainDown = false;
        rawVelocity = 0.95;
        ampEnv.reset();
        pitchBendSt = 0.0;
        modWheel = 0.0;
        timbreCtrl = 0.5;
        aftertouch = 0.0;
        noteRandom = 0.0;
        noteCounter = 0;
        padNoteActive = false;

        smNoteMidi.reset();
        smBend.reset();
        smPadX.reset();
        smPadY.reset();
        smFilt1.reset();
        smFilt1Res.reset();
        smFilt1Keytrack.reset();
        smDrive.reset();
        smAsym.reset();
        smTone.reset();
        smFilt2.reset();
        smFilt2Res.reset();
        smDisperse.reset();
        smDensity.reset();
        smWidth.reset();
        smUnison.reset();
        smDetune.reset();
        smSubLevel.reset();
        smSubWarmth.reset();
        smSubSplit.reset();
        smSubCos.reset();
        smSubSin.reset();
        smGenMix.reset();
        smStrataPos.reset();
        smStrataSpan.reset();
        smStrataPitch.reset();
        smStrataFine.reset();
        smStrataFade.reset();
        smStrataSplit.reset();
        smPostDrive.reset();
        smPostTone.reset();
        smOutGain.reset();
        smLimit.reset();
        smCeiling.reset();

        freePpq = 0.0;
        releasePpq = -1.0;
        freeSamples = 0;
        noteSamples = 0;
        sampleIndex = 0;
        scopeWrite = 0;
        shaperXfade = 1.0;
        printXfade = 1.0;
        tel = {};
        tel.sampleRate = sampleRate;
        tel.oversampling = osFactor;
    }

    void triggerNote(int note, float vel, bool resetClock, bool overlapping = false) noexcept LN_NONBLOCKING {
        activeNote = std::clamp(note, 12, 96);
        rawVelocity = std::clamp(static_cast<double>(vel), 0.0, 1.0);
        const bool wasSilent = (!gate && ampEnv.value < 0.02);
        const bool isLegatoHold = (currentPlayMode == PlayMode::legato && overlapping && !wasSilent);
        const bool snapPitch = wasSilent || (currentGlideMode == GlideMode::legato && !overlapping);
        gate = true;
        releasePpq = -1.0;
        if (!isLegatoHold) {
            ampEnv.trigger();
            ++noteCounter;
            const std::uint32_t h = hba::dsp::laneHash(static_cast<std::uint32_t>(activeNote) * 2654435761u ^
                                                       (noteCounter * 2246822519u + 1u));
            noteRandom = static_cast<double>(h) / 2147483647.5 - 1.0;
        }
        if (wasSilent || (!isLegatoHold && currentPlayMode == PlayMode::mono && !overlapping)) {
            masterPhase = 0.0;
            voicePhase = kInitPhases;
            slavePhase = kInitPhases;
            slaveDir.fill(1.0);
            fmModPhase = kInitPhases;
            strataHead.cursor = 0.0;
            strataHead.pingDir = 1.0;
            strataHead.freezePhase = 0.0;
        }
        if (snapPitch)
            smNoteMidi.reset();
        if (resetClock && !isLegatoHold)
            noteSamples = 0;
    }

    void allocPolyVoice(int note, float vel) noexcept LN_NONBLOCKING {
        const int clamped = std::clamp(note, 12, 96);
        const double vNorm = std::clamp(static_cast<double>(vel), 0.0, 1.0);

        int chosen = -1;
        for (int i = 0; i < kMaxPolyVoices; ++i) {
            const auto& pv = polyVoices[static_cast<std::size_t>(i)];
            if (pv.midiNote == clamped && (pv.gate || pv.ampEnv.value > 1.0e-4)) {
                chosen = i;
                break;
            }
        }
        if (chosen < 0) {
            for (int i = 0; i < kMaxPolyVoices; ++i) {
                const auto& pv = polyVoices[static_cast<std::size_t>(i)];
                if (!pv.gate && pv.ampEnv.value < 1.0e-4) {
                    chosen = i;
                    break;
                }
            }
        }
        if (chosen < 0) {
            double bestScore = 1.0e18;
            for (int i = 0; i < kMaxPolyVoices; ++i) {
                const auto& pv = polyVoices[static_cast<std::size_t>(i)];
                const double score = (pv.gate ? 1.0e9 : 0.0) + static_cast<double>(pv.age);
                if (score < bestScore) {
                    bestScore = score;
                    chosen = i;
                }
            }
        }
        auto& pv = polyVoices[static_cast<std::size_t>(std::max(0, chosen))];
        const bool wasQuiet = pv.ampEnv.value < 0.02;
        pv.midiNote = clamped;
        pv.vel = vNorm;
        pv.gate = true;
        pv.sustained = false;
        pv.ampEnv.trigger();
        pv.age = ++voiceAgeCounter;
        if (wasQuiet) {
            pv.voicePhase = kInitPhases;
            pv.slavePhase = kInitPhases;
            pv.slaveDir.fill(1.0);
            pv.fmModPhase = kInitPhases;
            pv.strataHead = {};
            pv.prevStrataHead = {};
        }
        if (wasQuiet || currentGlideMode == GlideMode::legato)
            pv.smNote.reset();
    }

    void noteOn(int note, float vel) noexcept LN_NONBLOCKING {
        hasReceivedMidi = true;
        if (dronePolyActive) {
            dronePolyActive = false;
            const int clamped = std::clamp(note, 12, 96);
            if (polyVoices[0].gate && polyVoices[0].midiNote != clamped) {
                polyVoices[0].gate = false;
                polyVoices[0].ampEnv.release();
            }
        }
        const bool overlapping = (noteCount > 0);
        noteOffFromStack(note);
        if (noteCount < kMaxHeldNotes)
            noteStack[static_cast<std::size_t>(noteCount++)] = note;
        else
            noteStack[kMaxHeldNotes - 1] = note;
        allocPolyVoice(note, vel);
        triggerNote(note, vel, true, overlapping);
    }

    void noteOffFromStack(int note) noexcept LN_NONBLOCKING {
        for (int i = 0; i < noteCount; ++i) {
            if (noteStack[static_cast<std::size_t>(i)] == note) {
                for (int j = i; j < noteCount - 1; ++j)
                    noteStack[static_cast<std::size_t>(j)] = noteStack[static_cast<std::size_t>(j + 1)];
                --noteCount;
                break;
            }
        }
    }

    void noteOff(int note) noexcept LN_NONBLOCKING {
        noteOffFromStack(note);
        const int clamped = std::clamp(note, 12, 96);
        for (auto& pv : polyVoices) {
            if (pv.gate && pv.midiNote == clamped) {
                if (sustainDown)
                    pv.sustained = true;
                else {
                    pv.gate = false;
                    pv.ampEnv.release();
                }
            }
        }
        if (noteCount > 0) {
            activeNote = noteStack[static_cast<std::size_t>(noteCount - 1)];
        } else if (!sustainDown && !padNoteActive) {
            if (gate) {
                gate = false;
                ampEnv.release();
            }
        }
    }

    void sustain(bool down) noexcept LN_NONBLOCKING {
        sustainDown = down;
        if (!down) {
            for (auto& pv : polyVoices) {
                if (pv.sustained) {
                    pv.sustained = false;
                    pv.gate = false;
                    pv.ampEnv.release();
                }
            }
            if (noteCount == 0 && !padNoteActive && gate) {
                gate = false;
                ampEnv.release();
            }
        }
    }

    void allNotesOff() noexcept LN_NONBLOCKING {
        noteCount = 0;
        sustainDown = false;
        padNoteActive = false;
        gate = false;
        ampEnv.release();
        for (auto& pv : polyVoices) {
            pv.gate = false;
            pv.sustained = false;
            pv.ampEnv.release();
        }
    }

    // Mipmapped, click-free equal-power Strata reader with Forward, Reverse, Ping-Pong, Scrub, and Granular Freeze.
    void readStrataSlot(const PrintBuffer& slot, StrataHead& head, double pitchRatio, double pos01, double span01,
                        StrataDir dir, double fadeMs, double scrubInertia, float& outL,
                        float& outR) noexcept LN_NONBLOCKING {
        const double totalLen = static_cast<double>(slot.length);
        const double winLen =
            std::min(totalLen, std::max(std::min(256.0, totalLen), totalLen * std::clamp(span01, 0.05, 1.0)));
        const double maxStart = std::max(0.0, totalLen - winLen);
        const double winStart = std::clamp(pos01, 0.0, 1.0) * maxStart;
        const double srScale = slot.sampleRate / sampleRate;
        const double step = std::clamp(pitchRatio * srScale, 0.125, 8.0);
        const double fadeSamples = std::clamp(fadeMs, 2.0, 80.0) * 0.001 * sampleRate;

        if (dir == StrataDir::freeze) {
            // Dual 180-degree-offset Hann-windowed granular hold centered at pos01, chromatically pitched!
            head.scrubInit = false;
            const double maxGrain = std::max(32.0, totalLen - 2.0);
            const double grainLo = std::min(0.025 * sampleRate, maxGrain);
            const double grainHi = std::min(0.18 * sampleRate, maxGrain);
            const double grainLen = std::clamp(winLen * 0.18, grainLo, std::max(grainLo, grainHi));
            const double center = std::clamp(pos01, 0.0, 1.0) * std::max(0.0, totalLen - grainLen - 2.0);
            head.freezePhase += step / grainLen;
            head.freezePhase -= std::floor(head.freezePhase);

            const double pA = head.freezePhase;
            const double pB = hba::dsp::frac(pA + 0.5);
            const double wA = std::sin(kPi * pA); // equal-power Hann-sine pair: sin^2 + cos^2 = 1!
            const double wB = std::sin(kPi * pB);

            float lA = 0.0f, rA = 0.0f, lB = 0.0f, rB = 0.0f;
            readMipStereo(slot, center + pA * grainLen, step, lA, rA);
            readMipStereo(slot, center + pB * grainLen, step, lB, rB);
            outL = static_cast<float>(wA * static_cast<double>(lA) + wB * static_cast<double>(lB));
            outR = static_cast<float>(wA * static_cast<double>(rA) + wB * static_cast<double>(rB));
            head.cursor = std::clamp((center + pA * grainLen) - winStart, 0.0, winLen);
            return;
        }

        if (dir == StrataDir::scrub) {
            const double targetPos = std::clamp(pos01, 0.0, 0.9999) * (totalLen - 2.0);
            if (!head.scrubInit) {
                head.scrubPos = targetPos;
                head.scrubInit = true;
            } else {
                head.scrubPos += scrubInertia * (targetPos - head.scrubPos);
            }
            const double readPos = std::clamp(head.scrubPos, 0.0, totalLen - 2.0);
            head.cursor = readPos - winStart;
            readMipStereo(slot, readPos, 1.0, outL, outR);
            return;
        }

        if (dir == StrataDir::pingPong) {
            head.scrubInit = false;
            head.cursor += step * head.pingDir;
            const double limit = std::max(4.0, winLen - 2.0);
            if (head.cursor >= limit) {
                head.cursor = std::max(0.0, limit - (head.cursor - limit));
                head.pingDir = -1.0;
            } else if (head.cursor < 0.0) {
                head.cursor = std::min(limit, -head.cursor);
                head.pingDir = 1.0;
            }
            const double readPos = winStart + head.cursor;
            float sL = 0.0f, sR = 0.0f;
            readMipStereo(slot, readPos, step, sL, sR);
            const double wallFade = std::min(winLen * 0.12, fadeSamples * 0.35);
            if (wallFade > 4.0) {
                const double local = std::clamp(head.cursor, 0.0, winLen);
                if (local < wallFade) {
                    const double u = local / wallFade;
                    const double w = 0.5 - 0.5 * std::cos(u * kPi);
                    float mL = 0.0f, mR = 0.0f;
                    readMipStereo(slot, winStart + std::clamp(2.0 * wallFade - local, 0.0, winLen - 1.0), step, mL, mR);
                    sL = static_cast<float>((0.7 + 0.3 * w) * sL + (0.3 * (1.0 - w)) * mL);
                    sR = static_cast<float>((0.7 + 0.3 * w) * sR + (0.3 * (1.0 - w)) * mR);
                } else if (local > winLen - wallFade) {
                    const double u = (winLen - local) / wallFade;
                    const double w = 0.5 - 0.5 * std::cos(u * kPi);
                    float mL = 0.0f, mR = 0.0f;
                    readMipStereo(slot,
                                  winStart + std::clamp(winLen - 2.0 * wallFade + (winLen - local), 0.0, winLen - 1.0),
                                  step, mL, mR);
                    sL = static_cast<float>((0.7 + 0.3 * w) * sL + (0.3 * (1.0 - w)) * mL);
                    sR = static_cast<float>((0.7 + 0.3 * w) * sR + (0.3 * (1.0 - w)) * mR);
                }
            }
            outL = sL;
            outR = sR;
            return;
        }

        // Seamless Forward / Reverse equal-power loop with effective period = winLen - fadeLen:
        // At local = loopPeriod - 1, reads sample(winStart + loopPeriod - 1).
        // On wrap to local = 0, gA = 0, gB = 1 -> reads sample(winStart + loopPeriod) (C0/C1 continuous!).
        // At local = fadeLen, gA = 1, gB = 0 -> reads sample(winStart + fadeLen) (seamless!).
        head.scrubInit = false;
        const double fadeLen = std::min(winLen * 0.44, fadeSamples);
        const double loopPeriod = std::max(64.0, winLen - fadeLen);
        if (dir == StrataDir::reverse)
            head.cursor -= step;
        else
            head.cursor += step;
        if (head.cursor >= loopPeriod)
            head.cursor = std::fmod(head.cursor, loopPeriod);
        else if (head.cursor < 0.0) {
            head.cursor = std::fmod(head.cursor, loopPeriod);
            if (head.cursor < 0.0)
                head.cursor += loopPeriod;
        }

        const double local = std::clamp(head.cursor, 0.0, loopPeriod);
        float sL = 0.0f, sR = 0.0f;
        readMipStereo(slot, winStart + local, step, sL, sR);
        if (fadeLen > 4.0 && local < fadeLen) {
            const double u = local / fadeLen;
            const double gA = std::sin(u * (kPi * 0.5));
            const double gB = std::cos(u * (kPi * 0.5));
            float wL = 0.0f, wR = 0.0f;
            readMipStereo(slot, winStart + std::clamp(loopPeriod + local, 0.0, winLen - 1.0), step, wL, wR);
            sL = static_cast<float>(gA * static_cast<double>(sL) + gB * static_cast<double>(wL));
            sR = static_cast<float>(gA * static_cast<double>(sR) + gB * static_cast<double>(wR));
        }
        outL = sL;
        outR = sR;
    }

    void process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                 AudioTaps taps) noexcept LN_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flush;
        if (numSamples <= 0 || left == nullptr || right == nullptr)
            return;

        // Lock-free pickup of newly printed or loaded Strata buffer
        if (prints.pull()) {
            printXfade = prints.previous() && prints.current() ? 0.0 : 1.0;
            prevStrataHead = strataHead;
            strataHead = {};
            for (auto& pv : polyVoices) {
                pv.prevStrataHead = pv.strataHead;
                pv.strataHead = {};
            }
        }

        // Pad touch / Drone triggers cleanly even without DAW MIDI, honoring Drone Key
        const int droneChoice = std::clamp(params.choice(ParamId::droneNote), 0, 11);
        const int desiredDroneMidi = 24 + droneChoice;
        if (droneChoice != lastDroneChoice) {
            lastDroneChoice = droneChoice;
            if (noteCount == 0)
                activeNote = desiredDroneMidi;
        } else if (!hasReceivedMidi && noteCount == 0) {
            activeNote = desiredDroneMidi;
        }

        const bool wantPadNote = params.on(ParamId::padTouch) || params.on(ParamId::padHold);
        if (wantPadNote && !padNoteActive) {
            padNoteActive = true;
            if (noteCount == 0)
                triggerNote(activeNote, 0.92f, true);
        } else if (!wantPadNote && padNoteActive) {
            padNoteActive = false;
            if (noteCount == 0 && !sustainDown && gate) {
                gate = false;
                ampEnv.release();
            }
        }

        const double bpm = std::clamp(transport.bpm, 20.0, 400.0);
        const double quartersPerSample = bpm / (60.0 * sampleRate);

        const auto coreMode = static_cast<CoreMode>(
            std::clamp(params.choice(ParamId::coreMode), 0, static_cast<int>(choices::coreMode.size()) - 1));
        const auto filt1Mode = static_cast<Filt1Mode>(
            std::clamp(params.choice(ParamId::filt1Mode), 0, static_cast<int>(choices::filt1Mode.size()) - 1));
        const auto driveType = static_cast<DriveType>(
            std::clamp(params.choice(ParamId::driveType), 0, static_cast<int>(choices::driveType.size()) - 1));
        const auto filt2Mode = static_cast<Filt2Mode>(
            std::clamp(params.choice(ParamId::filt2Mode), 0, static_cast<int>(choices::filt2Mode.size()) - 1));
        const auto strataDir = static_cast<StrataDir>(
            std::clamp(params.choice(ParamId::strataDir), 0, static_cast<int>(choices::strataDir.size()) - 1));
        const auto strataBlend = static_cast<StrataBlend>(
            std::clamp(params.choice(ParamId::strataBlend), 0, static_cast<int>(choices::strataBlend.size()) - 1));
        const auto strataRoute = static_cast<StrataRoute>(
            std::clamp(params.choice(ParamId::strataRoute), 0, static_cast<int>(choices::strataRoute.size()) - 1));
        const bool strataKeytrack = params.on(ParamId::strataKeytrack);
        const auto playMode = static_cast<PlayMode>(std::clamp(params.choice(ParamId::playMode), 0, 2));
        const auto glideMode = static_cast<GlideMode>(std::clamp(params.choice(ParamId::glideMode), 0, 1));
        if (playMode != prevPlayMode) {
            if (playMode == PlayMode::poly4) {
                for (auto& pv : polyVoices) {
                    bool held = false;
                    for (int ni = 0; ni < noteCount; ++ni) {
                        if (std::clamp(noteStack[static_cast<std::size_t>(ni)], 12, 96) == pv.midiNote) {
                            held = true;
                            break;
                        }
                    }
                    if (!held)
                        pv.reset();
                }
            } else {
                dronePolyActive = false;
                for (auto& pv : polyVoices) {
                    pv.gate = false;
                    pv.sustained = false;
                    pv.ampEnv.release();
                }
            }
            prevPlayMode = playMode;
        }
        currentPlayMode = playMode;
        currentGlideMode = glideMode;
        const bool isPoly4 = (playMode == PlayMode::poly4);
        const auto padProg = static_cast<PadProgram>(std::clamp(params.choice(ParamId::padProgram), 0, 4));
        const int octSt = kOctaveSemitones[static_cast<std::size_t>(std::clamp(params.choice(ParamId::octave), 0, 3))];

        if (isPoly4 && wantPadNote && noteCount == 0) {
            auto& pv = polyVoices[0];
            dronePolyActive = true;
            if (!pv.gate || pv.midiNote != activeNote) {
                pv.midiNote = activeNote;
                pv.vel = 0.92;
                pv.gate = true;
                pv.sustained = false;
                pv.ampEnv.trigger();
                pv.age = ++voiceAgeCounter;
                if (pv.ampEnv.value < 0.02)
                    pv.smNote.reset();
            }
        } else if (isPoly4 && !wantPadNote && noteCount == 0 && !sustainDown) {
            dronePolyActive = false;
            for (auto& pv : polyVoices) {
                if (pv.gate) {
                    pv.gate = false;
                    pv.ampEnv.release();
                }
            }
        }

        if (driveType != activeDriveType) {
            if (law::isSpiceDrive(activeDriveType)) {
                prevSpiceDrive = spiceDrive;
                if (law::isSpiceDrive(driveType)) {
                    spiceDrive[0].reset();
                    spiceDrive[1].reset();
                }
            }
            prevDriveType = activeDriveType;
            activeDriveType = driveType;
            shaperXfade = 0.0;
        }
        const double shaperStep = 1.0 / std::max(1.0, 0.008 * osRate);
        const double densityAtk = hba::dsp::onePoleCoef(0.006, 1.0 / sampleRate);
        const double densityRel = hba::dsp::onePoleCoef(0.075, 1.0 / sampleRate);

        const double targetCeiling = hba::dsp::dbToGain(static_cast<double>(params[ParamId::ceiling]));
        const double targetLimit = params.on(ParamId::limit) ? 1.0 : 0.0;

        float blockPeakL = 0.0f, blockPeakR = 0.0f, blockSubPk = 0.0f;
        double rmsSum = 0.0;
        double minLimGain = 1.0;

        const auto* currentPrint = prints.current().get();
        const bool hasValidPrint = currentPrint != nullptr && currentPrint->valid();
        const ModConfigs baseModCfgs = modConfigs(params);

        for (int n = 0; n < numSamples; ++n) {
            const double ppq = transport.playing ? transport.ppq + quartersPerSample * n : freePpq;
            if (!transport.playing)
                freePpq += quartersPerSample;
            else
                freePpq = ppq;
            const double freeSec = static_cast<double>(freeSamples) / sampleRate;
            const double noteSec = static_cast<double>(noteSamples) / sampleRate;
            const double notePpq = static_cast<double>(noteSamples) * quartersPerSample;
            if (!gate && releasePpq < 0.0 && ampEnv.stage == AmpEnv::Stage::release)
                releasePpq = notePpq;
            ++freeSamples;
            ++noteSamples;

            // --- Two-pass unified modulation matrix evaluation (supports modulating modulator params!) ---
            ModSourceValues src{};
            src[static_cast<std::size_t>(ModSource::velocity)] = rawVelocity;
            src[static_cast<std::size_t>(ModSource::note)] = noteSourceValue(activeNote + octSt);
            src[static_cast<std::size_t>(ModSource::wheel)] = modWheel;
            src[static_cast<std::size_t>(ModSource::pressure)] = aftertouch;
            src[static_cast<std::size_t>(ModSource::slide)] = (timbreCtrl - 0.5) * 2.0;
            src[static_cast<std::size_t>(ModSource::random)] = noteRandom;
            for (int k = 0; k < kMacroCount; ++k)
                src[static_cast<std::size_t>(macroSource(k))] = static_cast<double>(params[macroParam(k)]);

            // Pass 1: apply non-modulator sources (macros, expression) to modulator timing/depth/motion
            const auto pass1Sums = modSums(modRoutes, src);
            const auto destVal1 = [&](ParamId id) noexcept -> double {
                const auto d = modDestFor(id);
                if (!d)
                    return static_cast<double>(params[id]);
                return applyModulation(modDestInfo(*d), static_cast<double>(params[id]),
                                       pass1Sums[static_cast<std::size_t>(*d)]);
            };

            ModConfigs liveCfgs = baseModCfgs;
            const double liveMotion = destVal1(ParamId::motion);
            for (int m = 0; m < kModCount; ++m) {
                auto& cfg = liveCfgs[static_cast<std::size_t>(m)];
                cfg.phaseDeg = destVal1(modParam(m, ModField::phase));
                cfg.depth = destVal1(modParam(m, ModField::depth));
                cfg.hz = destVal1(modParam(m, ModField::hz));
                cfg.sustain = destVal1(modParam(m, ModField::sustain));
                cfg.speed = destVal1(modParam(m, ModField::speed));
                cfg.swing = destVal1(modParam(m, ModField::swing));
            }

            const hba::dsp::LaneClock clk{ppq, notePpq, freeSec, noteSec, releasePpq, noteCounter};
            std::array<float, kModCount> modSends{};
            std::array<float, kModCount> modPhases{};
            for (int m = 0; m < kModCount; ++m) {
                const auto mi = static_cast<std::size_t>(m);
                const double send = hba::dsp::evaluateLaneSend(liveCfgs, modCurves, m, clk, liveMotion);
                src[static_cast<std::size_t>(modulatorSource(m))] = send;
                modSends[mi] = static_cast<float>(send);
                modPhases[mi] = static_cast<float>(hba::dsp::resolveLanePhase(liveCfgs, m, clk));
            }

            // Pass 2: full matrix sums with all 6 modulators + expression + 8 macros
            std::array<float, kModSlotCount> routeSends{};
            const auto sums = modSums(modRoutes, src, routeSends);
            const auto eff = [&](ParamId id) noexcept -> double {
                const auto d = modDestFor(id);
                if (!d)
                    return static_cast<double>(params[id]);
                return applyModulation(modDestInfo(*d), static_cast<double>(params[id]),
                                       sums[static_cast<std::size_t>(*d)]);
            };

            // XY Performance World offsets (centered at 0.5 -> zero offset!)
            const double px = smPadX.step(static_cast<double>(params[ParamId::padX]), controlCoef);
            const double py = smPadY.step(static_cast<double>(params[ParamId::padY]), controlCoef);
            const double dx = (px - 0.5) * 2.0;
            const double dy = (py - 0.5) * 2.0;

            double padFilt1Oct = 0.0, padFilt2Oct = 0.0, padDrive = 0.0, padRes1 = 0.0, padRes2 = 0.0;
            double padTone = 0.0, padDetune = 0.0, padWidth = 0.0, padDisperse = 0.0, padDensity = 0.0;
            double padSubWarm = 0.0, padSubPhase = 0.0, padGenMix = 0.0, padStrataPos = 0.0, padStrataSpan = 0.0;

            switch (padProg) {
            case PadProgram::sculpt:
                padFilt1Oct = dx * 2.6;
                padDrive = dy * 0.45;
                padRes1 = std::max(0.0, dy) * 0.35;
                padFilt2Oct = dx * 1.1;
                break;
            case PadProgram::reese:
                padTone = dx * 0.48;
                padDetune = dx * 24.0;
                padFilt2Oct = dy * 2.4;
                padRes2 = std::max(0.0, dy) * 0.32;
                padWidth = dy * 0.35;
                break;
            case PadProgram::strata:
                padStrataPos = dx * 0.50;
                padGenMix = dy * 0.50;
                padStrataSpan = -std::max(0.0, dy) * 0.45;
                break;
            case PadProgram::disperse:
                padFilt1Oct = dx * 1.8;
                padDisperse = dy * 0.55;
                padDensity = std::max(0.0, dy) * 0.42;
                break;
            case PadProgram::abyss:
                padSubWarm = dx * 0.55;
                padSubPhase = dx * 120.0;
                padFilt1Oct = -dy * 2.2;
                break;
            }

            // Amp ADSR & glide times (modulatable!)
            const double glideSec = eff(ParamId::glide) * 0.001;
            const double glideCoef = glideSec > 1.0e-4 ? hba::dsp::onePoleCoef(glideSec, 1.0 / sampleRate) : 1.0;
            const double atkCoef =
                hba::dsp::onePoleCoef(std::max(0.0005, eff(ParamId::attack) * 0.001), 1.0 / sampleRate);
            const double decCoef =
                hba::dsp::onePoleCoef(std::max(0.005, eff(ParamId::decay) * 0.001), 1.0 / sampleRate);
            const double susLvl = std::clamp(eff(ParamId::sustain), 0.0, 1.0);
            const double relCoef =
                hba::dsp::onePoleCoef(std::max(0.005, eff(ParamId::release) * 0.001), 1.0 / sampleRate);
            const double velAmt = std::clamp(eff(ParamId::ampVelocity), 0.0, 1.0);
            const double velocityGain = (1.0 - velAmt) + velAmt * rawVelocity;

            const double monoEnvVal = ampEnv.step(atkCoef, decCoef, susLvl, relCoef);

            double polyMaxEnv = 0.0;
            double polyEnvSqSum = 0.0;
            int polyActiveCount = 0;
            double lowestPolyMidi = static_cast<double>(activeNote + octSt);
            double lowestPolyVel = velocityGain;
            if (isPoly4) {
                bool foundLowest = false;
                for (int pi = 0; pi < kMaxPolyVoices; ++pi) {
                    auto& pv = polyVoices[static_cast<std::size_t>(pi)];
                    const double pvEnv = pv.ampEnv.step(atkCoef, decCoef, susLvl, relCoef);
                    if (pvEnv > 1.0e-6) {
                        const double pMidi = pv.smNote.step(static_cast<double>(pv.midiNote + octSt), glideCoef);
                        polyMaxEnv = std::max(polyMaxEnv, pvEnv);
                        polyEnvSqSum += pvEnv * pvEnv;
                        if (pvEnv > 1.0e-3)
                            ++polyActiveCount;
                        if (!foundLowest || pMidi < lowestPolyMidi) {
                            foundLowest = true;
                            lowestPolyMidi = pMidi;
                            lowestPolyVel = (1.0 - velAmt) + velAmt * pv.vel;
                        }
                    }
                }
            }
            const double effectiveAmpEnv = isPoly4 ? polyMaxEnv : monoEnvVal;
            const int activeVoicesNow = isPoly4 ? polyActiveCount : (monoEnvVal > 1.0e-4 ? 1 : 0);

            // Pitch & base frequency
            const double sNote = smNoteMidi.step(static_cast<double>(activeNote + octSt), glideCoef);
            const double sBend = smBend.step(pitchBendSt, controlCoef);
            const double totalMidi = (isPoly4 ? lowestPolyMidi : sNote) + sBend;
            const double baseHz = std::clamp(hba::dsp::midiToHz(totalMidi), 18.0, 4200.0);

            // Effective targets combining matrix + XY pad
            const double tF1Key = std::clamp(eff(ParamId::filt1Keytrack), 0.0, 1.0);
            const double tF1Base = std::clamp(eff(ParamId::filt1Hz) * std::exp2(padFilt1Oct), 24.0, 18000.0);
            const double tF2 = std::clamp(eff(ParamId::filt2Hz) * std::exp2(padFilt2Oct), 55.0, 16000.0);
            const double tF1Res = std::clamp(eff(ParamId::filt1Res) + padRes1, 0.0, 0.96);
            const double tF2Res = std::clamp(eff(ParamId::filt2Res) + padRes2, 0.0, 0.95);
            const double tTone = std::clamp(eff(ParamId::tone) + padTone, 0.0, 1.0);
            const double tDrive = std::clamp(eff(ParamId::drive) + padDrive, 0.0, 1.0);
            const double tAsym = std::clamp(eff(ParamId::asym), -1.0, 1.0);
            const double tDisperse = std::clamp(eff(ParamId::disperse) + padDisperse, 0.0, 1.0);
            const double tDensity = std::clamp(eff(ParamId::density) + padDensity, 0.0, 1.0);
            const double tWidth = std::clamp(eff(ParamId::width) + padWidth, 0.0, 1.0);
            const double tUnison = std::clamp(eff(ParamId::unison), 0.0, 1.0);
            const double tDetune = std::clamp(eff(ParamId::detune) + padDetune, 0.0, 80.0);
            const double tSubLvl = std::clamp(eff(ParamId::subLevel), 0.0, 1.0);
            const double tSubWarm = std::clamp(eff(ParamId::subWarmth) + padSubWarm, 0.0, 1.0);
            const double tSubSplit = std::clamp(eff(ParamId::subSplit), 55.0, 220.0);
            const double rawSubPhase = eff(ParamId::subPhase) + padSubPhase;
            const double tGenMix = std::clamp(eff(ParamId::genMix) + padGenMix, 0.0, 1.0);
            const double tStrataPos = std::clamp(eff(ParamId::strataPos) + padStrataPos, 0.0, 1.0);
            const double tStrataSpan = std::clamp(eff(ParamId::strataSpan) + padStrataSpan, 0.05, 1.0);
            const double tStrataPitch = std::clamp(eff(ParamId::strataPitch), -24.0, 24.0);
            const double tStrataFine = std::clamp(eff(ParamId::strataFine), -100.0, 100.0);
            const double tStrataFade = std::clamp(eff(ParamId::strataFade), 2.0, 80.0);
            const double tStrataSplit = std::clamp(eff(ParamId::strataSplit), 140.0, 2400.0);
            const double tPostDrive = std::clamp(eff(ParamId::postDrive), 0.0, 1.0);
            const double tPostTone = std::clamp(eff(ParamId::postTone), -1.0, 1.0);
            const double tOutGain = hba::dsp::dbToGain(std::clamp(eff(ParamId::outputGain), -18.0, 6.0));

            const double sF1Key = smFilt1Keytrack.step(tF1Key, controlCoef);
            const double sF1Raw = smFilt1.step(tF1Base, controlCoef);
            const double sF1 = law::filt1EffectiveHz(sF1Raw, sF1Key, totalMidi);
            const double sF1Res = smFilt1Res.step(tF1Res, controlCoef);
            const double sDrive = smDrive.step(tDrive, controlCoef);
            const double sAsym = smAsym.step(tAsym, controlCoef);
            const double sTone = smTone.step(tTone, controlCoef);
            const double sF2 = smFilt2.step(tF2, controlCoef);
            const double sF2Res = smFilt2Res.step(tF2Res, controlCoef);
            const double sDisperse = smDisperse.step(tDisperse, controlCoef);
            const double sDensity = smDensity.step(tDensity, controlCoef);
            const double sWidth = smWidth.step(tWidth, controlCoef);
            const double sUnison = smUnison.step(tUnison, controlCoef);
            const double sDetune = smDetune.step(tDetune, controlCoef);
            const double sSubLvl = smSubLevel.step(tSubLvl, controlCoef);
            const double sSubWarm = smSubWarmth.step(tSubWarm, controlCoef);
            const double sSubSplit = smSubSplit.step(tSubSplit, controlCoef);
            const double sGenMix =
                hasValidPrint ? smGenMix.step(tGenMix, controlCoef) : smGenMix.step(0.0, controlCoef);
            const double sStrataPos = smStrataPos.step(tStrataPos, controlCoef);
            const double sStrataSpan = smStrataSpan.step(tStrataSpan, controlCoef);
            const double sStrataPitch = smStrataPitch.step(tStrataPitch, controlCoef);
            const double sStrataFine = smStrataFine.step(tStrataFine, controlCoef);
            const double sStrataFade = smStrataFade.step(tStrataFade, controlCoef);
            const double sStrataSplit = smStrataSplit.step(tStrataSplit, controlCoef);
            const double sPostDrive = smPostDrive.step(tPostDrive, controlCoef);
            const double sPostTone = smPostTone.step(tPostTone, controlCoef);
            const double sOutGain = smOutGain.step(tOutGain, controlCoef);
            const double sLimit = smLimit.step(targetLimit, controlCoef);
            const double sCeiling = smCeiling.step(targetCeiling, controlCoef);

            // Vector-smoothed Sub Phase (zero 360->0 wrap click)
            const double subPhaseRad = hba::dsp::frac(rawSubPhase / 360.0) * kTwoPi;
            const double scSub = smSubCos.step(std::cos(subPhaseRad), controlCoef);
            const double ssSub = smSubSin.step(std::sin(subPhaseRad), controlCoef);
            const double subNorm = std::hypot(scSub, ssSub);
            const double cSub = subNorm > 1.0e-5 ? (scSub / subNorm) : 1.0;
            const double sSub = subNorm > 1.0e-5 ? (ssSub / subNorm) : 0.0;

            if ((sampleIndex & 3u) == 0u) {
                const double q1 = law::filt1Q(sF1Res);
                cF1 = hba::dsp::SvfCoefs::make(sF1, q1, osRate);
                if (filt1Mode == Filt1Mode::formant) {
                    const double vPos = std::clamp(std::log2(sF1 / 80.0) / 7.0, 0.0, 1.0) * 4.0;
                    const int v0 = std::clamp(static_cast<int>(vPos), 0, 3);
                    const double vf = vPos - static_cast<double>(v0);
                    const auto& a = law::kFormantVowels[static_cast<std::size_t>(v0)];
                    const auto& b = law::kFormantVowels[static_cast<std::size_t>(v0 + 1)];
                    const double qBoost = 0.75 + 1.35 * sF1Res;
                    for (std::size_t k = 0; k < 3u; ++k) {
                        const double hz = a.hz[k] * std::pow(b.hz[k] / a.hz[k], vf);
                        const double q = (a.q[k] + (b.q[k] - a.q[k]) * vf) * qBoost;
                        cFormant[k] = hba::dsp::SvfCoefs::make(hz, q, osRate);
                        formGain[k] = a.gain[k] + (b.gain[k] - a.gain[k]) * vf;
                    }
                }
                const double q2 = law::filt2Q(sF2Res);
                const double stereoOff = law::filt2StereoFactor(sWidth);
                const double f2L = std::clamp(sF2 / stereoOff, 40.0, 0.44 * osRate);
                const double f2R = std::clamp(sF2 * stereoOff, 40.0, 0.44 * osRate);
                if (filt2Mode == Filt2Mode::peak) {
                    const double qPk = 1.2 + 6.5 * sF2Res;
                    cF2L = hba::dsp::SvfCoefs::make(f2L, qPk, osRate);
                    cF2R = hba::dsp::SvfCoefs::make(f2R, qPk, osRate);
                } else {
                    cF2L = hba::dsp::SvfCoefs::make(f2L, q2, osRate);
                    cF2R = hba::dsp::SvfCoefs::make(f2R, q2, osRate);
                }
                if (filt2Mode == Filt2Mode::dualNotch) {
                    const double q2Hi = 0.9 + sF2Res * 9.0;
                    cF2HiL = hba::dsp::SvfCoefs::make(std::clamp(sF2 * 1.52, 80.0, 0.44 * osRate), q2Hi, osRate);
                    cF2HiR = hba::dsp::SvfCoefs::make(std::clamp(sF2 * 1.78, 80.0, 0.44 * osRate), q2Hi, osRate);
                } else if (filt2Mode == Filt2Mode::phaser) {
                    f2Phaser[0].setFreq(f2L, osRate);
                    f2Phaser[1].setFreq(f2R, osRate);
                }
                cSubSplit = hba::dsp::butterworth(sSubSplit, sampleRate);
                cStrataSplit = hba::dsp::butterworth(sStrataSplit, sampleRate);
                const double dispBase = law::disperseBaseHz(sF1);
                for (int s = 0; s < kDisperseStages; ++s) {
                    disperseAp[0][static_cast<std::size_t>(s)].setFreq(law::disperseStageHz(dispBase, s, false, sWidth),
                                                                       sampleRate);
                    disperseAp[1][static_cast<std::size_t>(s)].setFreq(law::disperseStageHz(dispBase, s, true, sWidth),
                                                                       sampleRate);
                }
            }
            ++sampleIndex;

            const int soundingNote = std::clamp(
                static_cast<int>(std::lround(isPoly4 ? lowestPolyMidi : static_cast<double>(activeNote + octSt))), 0,
                127);

            if (effectiveAmpEnv > 1.0e-6) {
                inSilentSleep = false;
                tailSilentSamples = 0;
                tailTotalSamples = 0;
            } else if (!inSilentSleep) {
                const int minQuietSamples = limiter.latency() + decimatorLatency + 1024;
                const int maxTailSamples = static_cast<int>(sampleRate * 4.0);
                if (tailSilentSamples >= minQuietSamples || tailTotalSamples >= maxTailSamples) {
                    if (tailTotalSamples >= maxTailSamples)
                        limiter.reset();
                    inSilentSleep = true;
                }
            }

            if (effectiveAmpEnv <= 1.0e-6 && inSilentSleep) {
                left[n] = 0.0f;
                right[n] = 0.0f;
                if (taps.sub)
                    taps.sub[n] = 0.0f;
                if (taps.gen1)
                    taps.gen1[n] = 0.0f;
                if (taps.gen2)
                    taps.gen2[n] = 0.0f;
                if (n == numSamples - 1)
                    publishTelemetry(params, liveCfgs, clk, src, modSends, modPhases, routeSends, sums, sF1, sF1Res,
                                     sF1Key, sDrive, sAsym, sTone, sF2, sF2Res, sGenMix, sStrataPos, sStrataSpan,
                                     sStrataPitch, sStrataFine, sStrataFade, sStrataSplit, sPostDrive, sPostTone,
                                     sDisperse, sDensity, sWidth, sUnison, sDetune, sSubLvl, sSubWarm, sSubSplit,
                                     rawSubPhase, currentPrint, 0, false, wantPadNote, soundingNote, baseHz, bpm, 0.0f,
                                     0.0f, 0.0f, 0.0f, 1.0f);
                continue;
            }

            // 1. Clean Phase-Locked Mono Sub + Small-Speaker Harmonic Translation
            const double masterInc = baseHz / sampleRate;
            const double subTheta = kTwoPi * masterPhase;
            const double subFund = std::sin(subTheta);
            const double warmRaw = 0.34 * std::sin(2.0 * subTheta) + 0.14 * std::sin(3.0 * subTheta);
            subWarmthLpState += subWarmthCoef * (warmRaw - subWarmthLpState);
            const double subPre = (subFund + sSubWarm * subWarmthLpState) * (1.0 / (1.0 + 0.25 * sSubWarm));
            const double subClean = subRotator.processCosSin(subPre, cSub, sSub) * sSubLvl * 0.58;
            masterPhase = hba::dsp::frac(masterPhase + masterInc);

            // 2. Read Gen 2 Strata (Full Poly 4 per-voice OR Mono, Mipmapped & Click-Free!)
            double strataRawL = 0.0, strataRawR = 0.0;
            const double polyNorm = isPoly4 ? (1.0 / std::sqrt(std::max(1.0, polyEnvSqSum))) : 1.0;
            const double pitchStTotal = sStrataPitch + sStrataFine * 0.01;
            if (hasValidPrint && sGenMix > 1.0e-4) {
                const auto& slot = *currentPrint;
                if (strataDir == StrataDir::scrub && sStrataFade != scrubFadeMs) {
                    scrubFadeMs = sStrataFade;
                    scrubCoef =
                        hba::dsp::onePoleCoef(std::clamp(sStrataFade * 0.001 * 1.4, 0.004, 0.12), 1.0 / sampleRate);
                }
                const auto readVoiceStrata = [&](StrataHead& curH, StrataHead& oldH, double vMidi, double vGain) {
                    const double trackOffset = strataKeytrack ? (vMidi - static_cast<double>(slot.rootMidiNote)) : 0.0;
                    const double pitchRatio = std::exp2((trackOffset + pitchStTotal) / 12.0);
                    float curL = 0.0f, curR = 0.0f;
                    readStrataSlot(slot, curH, pitchRatio, sStrataPos, sStrataSpan, strataDir, sStrataFade, scrubCoef,
                                   curL, curR);
                    double l = static_cast<double>(curL);
                    double r = static_cast<double>(curR);
                    if (printXfade < 1.0 && prints.previous() != nullptr && prints.previous()->valid()) {
                        const auto& oldSlot = *prints.previous();
                        const double oldOff =
                            strataKeytrack ? (vMidi - static_cast<double>(oldSlot.rootMidiNote)) : 0.0;
                        const double oldRatio = std::exp2((oldOff + pitchStTotal) / 12.0);
                        float oldL = 0.0f, oldR = 0.0f;
                        readStrataSlot(oldSlot, oldH, oldRatio, sStrataPos, sStrataSpan, strataDir, sStrataFade,
                                       scrubCoef, oldL, oldR);
                        const double ang = printXfade * (kPi * 0.5);
                        l = std::sin(ang) * l + std::cos(ang) * static_cast<double>(oldL);
                        r = std::sin(ang) * r + std::cos(ang) * static_cast<double>(oldR);
                    }
                    strataRawL += l * vGain;
                    strataRawR += r * vGain;
                };

                if (!isPoly4) {
                    readVoiceStrata(strataHead, prevStrataHead, totalMidi, 1.0);
                } else {
                    for (int pi = 0; pi < kMaxPolyVoices; ++pi) {
                        auto& pv = polyVoices[static_cast<std::size_t>(pi)];
                        if (pv.ampEnv.value <= 1.0e-6)
                            continue;
                        const double vGain = pv.ampEnv.value * ((1.0 - velAmt) + velAmt * pv.vel) * polyNorm;
                        readVoiceStrata(pv.strataHead, pv.prevStrataHead, pv.smNote.value() + sBend, vGain);
                    }
                }
                if (printXfade < 1.0)
                    printXfade = std::min(1.0, printXfade + xfadeStep);
            }

            // 3. Gen 0 (Oversampled 7-Voice Reese/Sync/TZFM/Virus Grain Core) + Gen 1 (Filter 1 -> Drive -> Filter 2)
            std::array<float, hba::dsp::kMaxOversampling> bufL{}, bufR{};
            const double driveGain = 1.0 + std::pow(sDrive, 1.45) * 14.0;
            const double driveMakeup = 1.0 / std::pow(driveGain, 0.42);
            const double asymBias = sAsym * 0.45 * sDrive;
            const bool activeIsSpecialDrive =
                (activeDriveType == DriveType::rateFollow || law::isSpiceDrive(activeDriveType));
            const bool prevIsSpecialDrive =
                (prevDriveType == DriveType::rateFollow || law::isSpiceDrive(prevDriveType));
            const auto toShaper = law::toShaperModel(activeDriveType);
            const auto fromShaper = prevIsSpecialDrive ? toShaper : law::toShaperModel(prevDriveType);
            const auto adaaTo = activeIsSpecialDrive ? fromShaper : toShaper;

            std::array<double, kNumVoices> vWeight{};
            std::array<double, kNumVoices> vPanGainL{};
            std::array<double, kNumVoices> vPanGainR{};
            double weightNorm = 0.0;
            const double panScale = 0.25 + 0.75 * sWidth;
            for (int v = 0; v < kNumVoices; ++v) {
                const auto vi = static_cast<std::size_t>(v);
                const int distFromCenter = std::abs(v - 3);
                double w = 1.0;
                if (distFromCenter == 1)
                    w = 0.45 + 0.55 * sUnison;
                else if (distFromCenter == 2)
                    w = std::clamp((sUnison - 0.15) * 1.15, 0.0, 0.88);
                else if (distFromCenter == 3)
                    w = std::clamp((sUnison - 0.35) * 1.35, 0.0, 0.78);
                vWeight[vi] = w;
                const double pan = kVoicePan[vi] * panScale;
                vPanGainL[vi] = w * std::sqrt(0.5 * (1.0 - pan));
                vPanGainR[vi] = w * std::sqrt(0.5 * (1.0 + pan));
                weightNorm += w * w;
            }
            const double voiceScale = 0.42 / std::sqrt(std::max(1.0, weightNorm));

            std::array<double, kNumVoices> vInc{};
            std::array<std::array<double, kNumVoices>, kMaxPolyVoices> polyInc{};
            if (!isPoly4) {
                for (int v = 0; v < kNumVoices; ++v) {
                    const auto vi = static_cast<std::size_t>(v);
                    const double cents = kDetuneOffsets[vi] * sDetune * (0.28 + 0.72 * sUnison);
                    vInc[vi] = std::clamp((baseHz * std::exp2(cents / 1200.0)) / osRate, 1.0e-6, 0.45);
                }
            } else {
                for (int pi = 0; pi < kMaxPolyVoices; ++pi) {
                    const auto& pv = polyVoices[static_cast<std::size_t>(pi)];
                    if (pv.ampEnv.value <= 1.0e-6)
                        continue;
                    const double vHz = std::clamp(hba::dsp::midiToHz(pv.smNote.value() + sBend), 18.0, 4200.0);
                    for (int v = 0; v < kNumVoices; ++v) {
                        const auto vi = static_cast<std::size_t>(v);
                        const double cents = kDetuneOffsets[vi] * sDetune * (0.28 + 0.72 * sUnison);
                        polyInc[static_cast<std::size_t>(pi)][vi] =
                            std::clamp((vHz * std::exp2(cents / 1200.0)) / osRate, 1.0e-6, 0.45);
                    }
                }
            }

            const double syncRatio = 1.0 + 6.8 * std::pow(sTone, 1.35);
            // Smooth continuous TZFM harmonic weights (1x / 2x / 3x — zero step clicks when modulating Tone!)
            const double fmW1 = std::clamp(1.0 - sTone * 2.0, 0.0, 1.0);
            const double fmW2 = 1.0 - std::abs(sTone * 2.0 - 1.0);
            const double fmW3 = std::clamp(sTone * 2.0 - 1.0, 0.0, 1.0);
            const double fmIndex = sTone * 4.5;
            const double foldDrive = 1.0 + sTone * 5.2;
            const double grainRatio = 1.5 + 9.5 * std::pow(sTone, 1.35);

            // Key-tracked Rate+Follow clock increment at osRate (folds cleanly at musical multiples of baseHz)
            const double rateMult = std::exp2(6.5 - 5.2 * sDrive); // ~90x down to ~2.5x fundamental
            const double rateInc = std::clamp((baseHz * rateMult) / osRate, 1.0e-5, 1.0);

            const bool isResculpt = (strataRoute == StrataRoute::resculpt && hasValidPrint && sGenMix > 1.0e-4);
            const double mixAng = sGenMix * (kPi * 0.5);
            const double cMix = std::cos(mixAng);
            const double sMix = std::sin(mixAng);

            const auto evalOscBank = [&](std::array<double, kNumVoices>& vPh, std::array<double, kNumVoices>& sPh,
                                         std::array<double, kNumVoices>& sDr, std::array<double, kNumVoices>& fmPh,
                                         const std::array<double, kNumVoices>& incs, double gainScale, double& accL,
                                         double& accR) noexcept LN_NONBLOCKING {
                for (int v = 0; v < kNumVoices; ++v) {
                    const auto vi = static_cast<std::size_t>(v);
                    if (vWeight[vi] <= 1.0e-4)
                        continue;

                    const double inc = incs[vi];
                    double p = vPh[vi] + inc;
                    bool wrapped = false;
                    double wrapFrac = 0.0;
                    if (p >= 1.0) {
                        p -= 1.0;
                        wrapped = true;
                        wrapFrac = p / inc;
                    }
                    vPh[vi] = p;

                    double sig = 0.0;
                    switch (coreMode) {
                    case CoreMode::analogReese: {
                        const double saw = hba::dsp::polyBlepSaw(p, inc);
                        const double tri = 1.0 - 4.0 * std::abs(p - 0.5);
                        const double octP = hba::dsp::frac(p * 2.0);
                        const double octSaw = hba::dsp::polyBlepSaw(octP, std::min(0.45, inc * 2.0));
                        sig = (1.0 - 0.45 * sTone) * (0.72 * saw + 0.28 * tri) +
                              0.45 * sTone * (0.75 * saw + 0.25 * octSaw);
                        break;
                    }
                    case CoreMode::hyperSaw: {
                        const double saw = hba::dsp::polyBlepSaw(p, inc);
                        const double pw = std::clamp(0.50 - 0.34 * sTone + 0.05 * kDetuneOffsets[vi], 0.10, 0.90);
                        const double pulse = hba::dsp::polyBlepPulse(p, inc, pw);
                        sig = saw * (1.0 - 0.45 * sTone) + pulse * (0.45 * sTone);
                        break;
                    }
                    case CoreMode::pulseReese: {
                        const double pw = std::clamp(0.50 - 0.38 * sTone + 0.04 * kDetuneOffsets[vi], 0.07, 0.93);
                        const double pulse = hba::dsp::polyBlepPulse(p, inc, pw);
                        const double saw = hba::dsp::polyBlepSaw(p, inc);
                        sig = 0.70 * pulse + 0.30 * saw;
                        break;
                    }
                    case CoreMode::softSync: {
                        const double sInc = std::min(0.42, inc * syncRatio);
                        if (wrapped)
                            sDr[vi] = -sDr[vi];
                        double sp = sPh[vi] + sDr[vi] * sInc;
                        if (sp >= 1.0) {
                            sp = 2.0 - sp;
                            sDr[vi] = -1.0;
                        } else if (sp <= 0.0) {
                            sp = -sp;
                            sDr[vi] = 1.0;
                        }
                        sPh[vi] = std::clamp(sp, 0.0, 1.0);
                        const double tri = 2.0 * sPh[vi] - 1.0;
                        const double shaped = std::tanh(tri * (2.1 + 1.6 * sTone));
                        const double edge = std::sin(kPi * tri * (1.0 + 0.85 * sTone));
                        sig = 0.74 * shaped + 0.26 * edge;
                        break;
                    }
                    case CoreMode::hardSync: {
                        const double sInc = std::min(0.45, inc * syncRatio);
                        double sp = sPh[vi] + sInc;
                        double blep = 0.0;
                        if (sp >= 1.0) {
                            sp -= 1.0;
                            blep -= hba::dsp::polyBlep(sp, sInc);
                        }
                        if (wrapped) {
                            const double preVal = 2.0 * sp - 1.0;
                            sp = wrapFrac * sInc;
                            const double postVal = 2.0 * sp - 1.0;
                            const double jump = (postVal - preVal) * 0.5;
                            blep += jump * hba::dsp::polyBlep(p, inc);
                        }
                        sPh[vi] = sp;
                        sig = (2.0 * sp - 1.0) + blep;
                        break;
                    }
                    case CoreMode::tzfm: {
                        const double mInc = std::min(0.45, inc * (1.0 + 0.002 * kDetuneOffsets[vi]));
                        fmPh[vi] = hba::dsp::frac(fmPh[vi] + mInc);
                        const double th = kTwoPi * fmPh[vi];
                        const double mod = fmW1 * std::sin(th) + fmW2 * std::sin(2.0 * th) + fmW3 * std::sin(3.0 * th);
                        sig = std::sin(kTwoPi * p + fmIndex * mod);
                        break;
                    }
                    case CoreMode::subFold: {
                        const double baseWave = 0.72 * std::sin(kTwoPi * p) + 0.28 * (1.0 - 4.0 * std::abs(p - 0.5));
                        sig = 0.65 * hba::dsp::Buchla259Shaper::eval(baseWave * foldDrive) +
                              0.35 * std::sin(baseWave * foldDrive * 1.4);
                        break;
                    }
                    case CoreMode::virusGrain: {
                        const double win = 0.5 - 0.5 * std::cos(kTwoPi * p);
                        const double carrier = std::sin(kTwoPi * p * grainRatio + 0.15 * kDetuneOffsets[vi]);
                        const double fund = std::sin(kTwoPi * p);
                        sig = std::tanh((0.38 * fund + 0.88 * win * carrier) * (1.1 + 0.65 * sTone));
                        break;
                    }
                    }

                    accL += sig * vPanGainL[vi] * gainScale;
                    accR += sig * vPanGainR[vi] * gainScale;
                }
            };

            for (int k = 0; k < osFactor; ++k) {
                double sumL = 0.0, sumR = 0.0;
                if (!isPoly4) {
                    evalOscBank(voicePhase, slavePhase, slaveDir, fmModPhase, vInc, 1.0, sumL, sumR);
                } else {
                    for (int pi = 0; pi < kMaxPolyVoices; ++pi) {
                        auto& pv = polyVoices[static_cast<std::size_t>(pi)];
                        if (pv.ampEnv.value <= 1.0e-6)
                            continue;
                        const double pvVel = (1.0 - velAmt) + velAmt * pv.vel;
                        evalOscBank(pv.voicePhase, pv.slavePhase, pv.slaveDir, pv.fmModPhase,
                                    polyInc[static_cast<std::size_t>(pi)], pv.ampEnv.value * pvVel * polyNorm, sumL,
                                    sumR);
                    }
                }

                double xL = sumL * voiceScale;
                double xR = sumR * voiceScale;
                if (isResculpt) {
                    // Re-Sculpt mode: feed Gen 2 Strata directly into Filter 1 -> Drive -> Filter 2 -> Disperse ->
                    // Density!
                    xL = cMix * xL + sMix * strataRawL;
                    xR = cMix * xR + sMix * strataRawR;
                }

                // Filter 1 (oversampled)
                const auto applyF1 = [&](int ch, double x) noexcept -> double {
                    const auto ci = static_cast<std::size_t>(ch);
                    switch (filt1Mode) {
                    case Filt1Mode::lp24: {
                        const double s1 = hba::dsp::softS1Limit(f1A[ci].lowpass(cF1, std::tanh(x * 1.15) * 0.92), 1.38);
                        return f1B[ci].lowpass(cF1, s1);
                    }
                    case Filt1Mode::postPole1:
                        return f1PostP1[ci].process(x, hba::dsp::SvfCoefs::prewarp(sF1, osRate), sF1Res, 4, true, 1.0);
                    case Filt1Mode::variSlope:
                        return f1VariSlope[ci].process(x, sF1, sF1Res, std::clamp(sTone, 0.0, 1.0), osRate, 0);
                    case Filt1Mode::stagger5:
                        return f1Stagger5[ci].process(x, sF1, sF1Res, osRate);
                    case Filt1Mode::bp12:
                        return f1A[ci].bandpass(cF1, x) * 1.35;
                    case Filt1Mode::notch:
                        return f1A[ci].notch(cF1, x);
                    case Filt1Mode::formant: {
                        double out = 0.0;
                        for (std::size_t fi = 0; fi < 3u; ++fi)
                            out += f1Formant[ci][fi].bandpass(cFormant[fi], x) * formGain[fi];
                        return out * 1.85 + x * 0.16;
                    }
                    case Filt1Mode::comb:
                        return f1Comb[ci].process(x, sF1, sF1Res, osRate);
                    case Filt1Mode::freqShift: {
                        const double shiftHz = law::freqShiftHz(sF1);
                        const double sign = (ch == 0) ? 1.0 : -1.0;
                        const double rateFix = hilbertCoefs.sampleRate / osRate;
                        return f1FreqShift[ci].process(x, shiftHz * sign * rateFix, sF1Res * 0.68, hilbertCoefs, 1.0);
                    }
                    }
                    return x;
                };
                xL = applyF1(0, xL);
                xR = applyF1(1, xR);

                // ADAA2 Inter-stage Nonlinear Shaper / Spice Stompbox / Key-Tracked Rate+Follow
                double dryL = 0.0, dryR = 0.0;
                const double wetAdaaL =
                    shaper[0].process(xL, driveGain, asymBias, fromShaper, adaaTo, shaperXfade, dryL);
                const double wetAdaaR =
                    shaper[1].process(xR, driveGain, asymBias, fromShaper, adaaTo, shaperXfade, dryR);
                const double adaaOutL = shaperDc[0].process(wetAdaaL) * driveMakeup * 1.18;
                const double adaaOutR = shaperDc[1].process(wetAdaaR) * driveMakeup * 1.18;

                const bool needRate = (activeDriveType == DriveType::rateFollow) ||
                                      (shaperXfade < 1.0 && prevDriveType == DriveType::rateFollow);
                double rfL = adaaOutL, rfR = adaaOutR;
                if (needRate) {
                    ratePhase += rateInc;
                    if (ratePhase >= 1.0) {
                        ratePhase -= std::floor(ratePhase);
                        rateHold[0] = xL;
                        rateHold[1] = xR;
                    }
                    rfL = std::tanh((rateHold[0] + asymBias * 0.3) * (1.0 + 1.8 * sDrive)) * 1.08;
                    rfR = std::tanh((rateHold[1] + asymBias * 0.3) * (1.0 + 1.8 * sDrive)) * 1.08;
                }

                double toOutL = adaaOutL, toOutR = adaaOutR;
                if (activeDriveType == DriveType::rateFollow) {
                    toOutL = rfL;
                    toOutR = rfR;
                } else if (law::isSpiceDrive(activeDriveType)) {
                    const auto sm = (activeDriveType == DriveType::curry) ? hba::dsp::SpiceModel::curry
                                                                          : hba::dsp::SpiceModel::chili;
                    toOutL = spiceDrive[0].process(xL, sDrive, sm) * 1.12;
                    toOutR = spiceDrive[1].process(xR, sDrive, sm) * 1.12;
                }

                double wetOutL = toOutL;
                double wetOutR = toOutR;
                if (shaperXfade < 1.0) {
                    double fromOutL = adaaOutL, fromOutR = adaaOutR;
                    if (prevDriveType == DriveType::rateFollow) {
                        fromOutL = rfL;
                        fromOutR = rfR;
                    } else if (law::isSpiceDrive(prevDriveType)) {
                        const auto sm = (prevDriveType == DriveType::curry) ? hba::dsp::SpiceModel::curry
                                                                            : hba::dsp::SpiceModel::chili;
                        fromOutL = prevSpiceDrive[0].process(xL, sDrive, sm) * 1.12;
                        fromOutR = prevSpiceDrive[1].process(xR, sDrive, sm) * 1.12;
                    }
                    wetOutL = fromOutL * (1.0 - shaperXfade) + toOutL * shaperXfade;
                    wetOutR = fromOutR * (1.0 - shaperXfade) + toOutR * shaperXfade;
                    shaperXfade = std::min(1.0, shaperXfade + shaperStep);
                }
                const double dBlend = std::clamp(sDrive * 1.25, 0.0, 1.0);
                xL = dryL * (1.0 - dBlend) + wetOutL * dBlend;
                xR = dryR * (1.0 - dBlend) + wetOutR * dBlend;

                // Filter 2 (post-distortion liquid Reese canyons / 12-pole phaser / peak!)
                const auto applyF2 = [&](int ch, double x, const hba::dsp::SvfCoefs& c) noexcept -> double {
                    const auto ci = static_cast<std::size_t>(ch);
                    switch (filt2Mode) {
                    case Filt2Mode::notch:
                        return f2A[ci].notch(c, x);
                    case Filt2Mode::dualNotch: {
                        const double n1 = f2A[ci].notch(c, x);
                        const auto& cHi = (ch == 0) ? cF2HiL : cF2HiR;
                        return f2B[ci].notch(cHi, n1);
                    }
                    case Filt2Mode::lp12:
                        return f2A[ci].lowpass(c, x);
                    case Filt2Mode::bp12:
                        return f2A[ci].bandpass(c, x) * 1.30;
                    case Filt2Mode::phaser:
                        return f2Phaser[ci].process(x, sF2Res);
                    case Filt2Mode::peak: {
                        const double boost = 0.6 + 3.8 * sF2Res;
                        return x + boost * f2A[ci].bandpass(c, x);
                    }
                    }
                    return x;
                };
                xL = applyF2(0, xL, cF2L);
                xR = applyF2(1, xR, cF2R);

                bufL[static_cast<std::size_t>(k)] = static_cast<float>(hba::dsp::softGuard(xL, 2.2, 3.8));
                bufR[static_cast<std::size_t>(k)] = static_cast<float>(hba::dsp::softGuard(xR, 2.2, 3.8));
            }

            // Downsample Gen-1 sculpted stereo signal & LR4 high-pass above subSplit!
            double g1L = preSculptHp[0].process(cSubSplit, static_cast<double>(decimators[0].process(bufL.data())));
            double g1R = preSculptHp[1].process(cSubSplit, static_cast<double>(decimators[1].process(bufR.data())));

            // Elastic 6-stage allpass Dispersion
            if (sDisperse > 1.0e-4) {
                double dL = g1L, dR = g1R;
                for (int s = 0; s < kDisperseStages; ++s) {
                    dL = disperseAp[0][static_cast<std::size_t>(s)].process(dL);
                    dR = disperseAp[1][static_cast<std::size_t>(s)].process(dR);
                }
                g1L = g1L * (1.0 - sDisperse) + dL * sDisperse;
                g1R = g1R * (1.0 - sDisperse) + dR * sDisperse;
            }

            // 3-Band Controlled Density (phase-coherent LR4 glue)
            if (sDensity > 1.0e-4) {
                double loL = 0.0, midL = 0.0, hiL = 0.0;
                double loR = 0.0, midR = 0.0, hiR = 0.0;
                densitySplit[0].process(cBandLo, cBandHi, g1L, loL, midL, hiL);
                densitySplit[1].process(cBandLo, cBandHi, g1R, loR, midR, hiR);

                const std::array<double, 3> mag{
                    std::max(std::abs(loL), std::abs(loR)),
                    std::max(std::abs(midL), std::abs(midR)),
                    std::max(std::abs(hiL), std::abs(hiR)),
                };
                constexpr std::array<double, 3> kTarget{0.24, 0.28, 0.20};
                std::array<double, 3> gain{1.0, 1.0, 1.0};
                for (std::size_t b = 0; b < 3u; ++b) {
                    const double coef = mag[b] > bandEnv[b] ? densityAtk : densityRel;
                    bandEnv[b] += coef * (mag[b] - bandEnv[b]);
                    const double ratio = kTarget[b] / std::max(bandEnv[b], 0.035);
                    const double shaped = std::clamp(std::pow(ratio, 0.45), 0.38, 1.85);
                    gain[b] = 1.0 + sDensity * (shaped - 1.0);
                }
                g1L = std::tanh((loL * gain[0] + midL * gain[1] + hiL * gain[2]) * 1.08) * 0.96;
                g1R = std::tanh((loR * gain[0] + midR * gain[1] + hiR * gain[2]) * 1.08) * 0.96;
            }

            // 4. Gen 2 Post-Sculpt & Blend (in Re-Sculpt mode, Strata already went through the rack above!)
            double midTopL = g1L, midTopR = g1R;
            double g2Mon = 0.0;
            if (hasValidPrint && sGenMix > 1.0e-4) {
                if (isResculpt) {
                    // Apply optional Post Drive & Post Tone polish on the re-sculpted output
                    const double pGain = 1.0 + sPostDrive * 4.5;
                    double pL = postShaper[0].process(g1L * pGain) / std::pow(pGain, 0.45);
                    double pR = postShaper[1].process(g1R * pGain) / std::pow(pGain, 0.45);
                    if (std::abs(sPostTone) > 1.0e-4) {
                        const double lpL = postTiltLp[0].lowpass(cPostTilt, pL);
                        const double lpR = postTiltLp[1].lowpass(cPostTilt, pR);
                        pL = lpL * (1.0 - 0.35 * sPostTone) + (pL - lpL) * (1.0 + 0.55 * sPostTone);
                        pR = lpR * (1.0 - 0.35 * sPostTone) + (pR - lpR) * (1.0 + 0.55 * sPostTone);
                    }
                    midTopL = strataHp[0].process(cSubSplit, pL);
                    midTopR = strataHp[1].process(cSubSplit, pR);
                    g2Mon = 0.5 * (midTopL + midTopR);
                } else {
                    const double pGain = 1.0 + sPostDrive * 4.5;
                    double g2L = postShaper[0].process(strataRawL * pGain) / std::pow(pGain, 0.45);
                    double g2R = postShaper[1].process(strataRawR * pGain) / std::pow(pGain, 0.45);
                    if (std::abs(sPostTone) > 1.0e-4) {
                        const double lpL = postTiltLp[0].lowpass(cPostTilt, g2L);
                        const double lpR = postTiltLp[1].lowpass(cPostTilt, g2R);
                        g2L = lpL * (1.0 - 0.35 * sPostTone) + (g2L - lpL) * (1.0 + 0.55 * sPostTone);
                        g2R = lpR * (1.0 - 0.35 * sPostTone) + (g2R - lpR) * (1.0 + 0.55 * sPostTone);
                    }
                    g2L = strataHp[0].process(cSubSplit, g2L);
                    g2R = strataHp[1].process(cSubSplit, g2R);
                    g2Mon = 0.5 * (g2L + g2R);

                    double g1LoL = 0.0, g1HiL = 0.0, g1LoR = 0.0, g1HiR = 0.0;
                    double g2LoL = 0.0, g2HiL = 0.0, g2LoR = 0.0, g2HiR = 0.0;
                    g1BandSplit[0].process(cStrataSplit, g1L, g1LoL, g1HiL);
                    g1BandSplit[1].process(cStrataSplit, g1R, g1LoR, g1HiR);
                    g2BandSplit[0].process(cStrataSplit, g2L, g2LoL, g2HiL);
                    g2BandSplit[1].process(cStrataSplit, g2R, g2LoR, g2HiR);

                    if (strataBlend == StrataBlend::hiStrata) {
                        midTopL = g1LoL + (cMix * g1HiL + sMix * g2HiL);
                        midTopR = g1LoR + (cMix * g1HiR + sMix * g2HiR);
                    } else if (strataBlend == StrataBlend::loStrata) {
                        midTopL = (cMix * g1LoL + sMix * g2LoL) + g1HiL;
                        midTopR = (cMix * g1LoR + sMix * g2LoR) + g1HiR;
                    } else {
                        midTopL = cMix * g1L + sMix * g2L;
                        midTopR = cMix * g1R + sMix * g2R;
                    }
                }
            }

            // Stereo width strictly above subSplit (sub band stays 100% mono!)
            const double midSig = 0.5 * (midTopL + midTopR);
            const double sideClean = postSideHp.process(cSubSplit, 0.5 * (midTopL - midTopR)) * (sWidth * 1.45);
            const double outEnv = isPoly4 ? 1.0 : (monoEnvVal * velocityGain);
            const double subEnv = isPoly4 ? (polyMaxEnv * lowestPolyVel) : (monoEnvVal * velocityGain);
            const double subOut = subClean * subEnv;
            double outL = ((midSig + sideClean) * outEnv + subOut) * sOutGain;
            double outR = ((midSig - sideClean) * outEnv + subOut) * sOutGain;

            limiter.process(outL, outR, sCeiling, sLimit);
            minLimGain = std::min(minLimGain, limiter.gain());

            const double clipKnee = sLimit * std::min(sCeiling, 0.98) + (1.0 - sLimit) * 2.0;
            const double clipCeil = sLimit * std::min(std::max(sCeiling * 1.02, 0.99), 1.0) + (1.0 - sLimit) * 4.0;
            hba::dsp::softClipLinked(outL, outR, clipKnee, clipCeil);

            if (effectiveAmpEnv <= 1.0e-6) {
                ++tailTotalSamples;
                if (std::max(std::abs(outL), std::abs(outR)) > 1.0e-6)
                    tailSilentSamples = 0;
                else
                    ++tailSilentSamples;
            }

            left[n] = static_cast<float>(outL);
            right[n] = static_cast<float>(outR);
            if (taps.sub)
                taps.sub[n] = static_cast<float>(subOut * sOutGain);
            if (taps.gen1)
                taps.gen1[n] = static_cast<float>(0.5 * (g1L + g1R) * outEnv * sOutGain);
            if (taps.gen2)
                taps.gen2[n] = static_cast<float>(g2Mon * outEnv * sOutGain);

            blockPeakL = std::max(blockPeakL, std::abs(left[n]));
            blockPeakR = std::max(blockPeakR, std::abs(right[n]));
            blockSubPk = std::max(blockSubPk, static_cast<float>(std::abs(subOut)));
            rmsSum += 0.5 * (outL * outL + outR * outR);

            if ((sampleIndex % 8u) == 0u) {
                const auto si = static_cast<std::size_t>(scopeWrite);
                tel.scope[si] = 0.5f * (left[n] + right[n]);
                tel.subScope[si] = static_cast<float>(subOut);
                scopeWrite = (scopeWrite + 1) % TelemetrySnapshot::kScopePoints;
            }

            if (n == numSamples - 1) {
                const float rmsVal = static_cast<float>(std::sqrt(rmsSum / static_cast<double>(numSamples)));
                publishTelemetry(params, liveCfgs, clk, src, modSends, modPhases, routeSends, sums, sF1, sF1Res, sF1Key,
                                 sDrive, sAsym, sTone, sF2, sF2Res, sGenMix, sStrataPos, sStrataSpan, sStrataPitch,
                                 sStrataFine, sStrataFade, sStrataSplit, sPostDrive, sPostTone, sDisperse, sDensity,
                                 sWidth, sUnison, sDetune, sSubLvl, sSubWarm, sSubSplit, rawSubPhase, currentPrint,
                                 activeVoicesNow, effectiveAmpEnv > 1.0e-3, wantPadNote, soundingNote, baseHz, bpm,
                                 blockPeakL, blockPeakR, rmsVal, blockSubPk, static_cast<float>(minLimGain));
            }
        }
    }

    void publishTelemetry(const Params& params, const ModConfigs& liveCfgs, const hba::dsp::LaneClock& clk,
                          const ModSourceValues& src, const std::array<float, kModCount>& modSends,
                          const std::array<float, kModCount>& modPhases,
                          const std::array<float, kModSlotCount>& routeSends,
                          const std::array<double, kModDestCount>& sums, double sF1, double sF1Res, double sF1Key,
                          double sDrive, double sAsym, double sTone, double sF2, double sF2Res, double sGenMix,
                          double sStrataPos, double sStrataSpan, double sStrataPitch, double sStrataFine,
                          double sStrataFade, double sStrataSplit, double sPostDrive, double sPostTone,
                          double sDisperse, double sDensity, double sWidth, double sUnison, double sDetune,
                          double sSubLvl, double sSubWarm, double sSubSplit, double rawSubPhase,
                          const PrintBuffer* currentPrint, int numActiveVoices, bool isSounding, bool isPadOn,
                          int soundingNote, double baseHz, double bpm, float pkL, float pkR, float rmsVal, float subPk,
                          float limGain) noexcept LN_NONBLOCKING {
        tel.peakL = pkL;
        tel.peakR = pkR;
        tel.rms = rmsVal;
        tel.subPeak = subPk;
        tel.limiterGain = limGain;
        tel.gainReductionDb =
            limGain < 0.9999f ? static_cast<float>(20.0 * std::log10(std::max<double>(limGain, 1e-6))) : 0.0f;

        tel.activeNote = soundingNote;
        tel.currentHz = static_cast<float>(baseHz);
        tel.activeVoices = numActiveVoices;
        tel.sounding = isSounding;
        tel.padActive = isPadOn;
        tel.bpm = bpm;
        tel.sampleRate = sampleRate;
        tel.oversampling = osFactor;

        // Populate full ModulationState for studio kit controls & curve editors!
        tel.mod.modValue = modSends;
        tel.mod.modPhase = modPhases;
        for (int m = 0; m < kModCount; ++m) {
            const auto mi = static_cast<std::size_t>(m);
            const auto lt = hba::dsp::resolveLaneTime(liveCfgs, m);
            tel.mod.modTime[mi] = lt;
            double cVal = clk.hostPpq;
            if (lt.mode == hba::dsp::LaneMode::freeRun)
                cVal = clk.freeSec;
            else if (lt.mode == hba::dsp::LaneMode::freeRetrig)
                cVal = clk.noteSec;
            else if (lt.mode == hba::dsp::LaneMode::retrig || lt.mode == hba::dsp::LaneMode::oneShot)
                cVal = clk.notePpq;
            tel.mod.modClock[mi] = cVal;
        }
        for (std::size_t s = 0; s < kModSourceCount; ++s)
            tel.mod.source[s] = static_cast<float>(src[s]);
        tel.mod.route = routeSends;

        tel.mod.effective = params.values;
        for (std::size_t d = 0; d < kModDests.size(); ++d) {
            const auto& info = kModDests[d];
            tel.mod.effective[static_cast<std::size_t>(info.param)] =
                static_cast<float>(displayValue(info, applyModulation(info, params[info.param], sums[d])));
        }
        // Overwrite smoothed & XY-pad-offset effective values so graphs & dots reflect true played audio!
        const auto setEff = [&](ParamId id, double v) noexcept {
            tel.mod.effective[static_cast<std::size_t>(id)] = static_cast<float>(v);
        };
        setEff(ParamId::filt1Hz, sF1);
        setEff(ParamId::filt1Res, sF1Res);
        setEff(ParamId::filt1Keytrack, sF1Key);
        setEff(ParamId::drive, sDrive);
        setEff(ParamId::asym, sAsym);
        setEff(ParamId::tone, sTone);
        setEff(ParamId::filt2Hz, sF2);
        setEff(ParamId::filt2Res, sF2Res);
        setEff(ParamId::genMix, sGenMix);
        setEff(ParamId::strataPos, sStrataPos);
        setEff(ParamId::strataSpan, sStrataSpan);
        setEff(ParamId::strataPitch, sStrataPitch);
        setEff(ParamId::strataFine, sStrataFine);
        setEff(ParamId::strataFade, sStrataFade);
        setEff(ParamId::strataSplit, sStrataSplit);
        setEff(ParamId::postDrive, sPostDrive);
        setEff(ParamId::postTone, sPostTone);
        setEff(ParamId::disperse, sDisperse);
        setEff(ParamId::density, sDensity);
        setEff(ParamId::width, sWidth);
        setEff(ParamId::unison, sUnison);
        setEff(ParamId::detune, sDetune);
        setEff(ParamId::subLevel, sSubLvl);
        setEff(ParamId::subWarmth, sSubWarm);
        setEff(ParamId::subSplit, sSubSplit);
        setEff(ParamId::subPhase, hba::dsp::frac(rawSubPhase / 360.0) * 360.0);

        const std::array<double, kNumVoices>* phases = &voicePhase;
        const StrataHead* dispHead = &strataHead;
        if (currentPlayMode == PlayMode::poly4) {
            double loudest = 1.0e-6;
            for (const auto& pv : polyVoices) {
                if (pv.ampEnv.value > loudest) {
                    loudest = pv.ampEnv.value;
                    phases = &pv.voicePhase;
                    dispHead = &pv.strataHead;
                }
            }
        }
        for (int v = 0; v < kNumVoices; ++v)
            tel.voicePhases[static_cast<std::size_t>(v)] = static_cast<float>((*phases)[static_cast<std::size_t>(v)]);

        if (currentPrint != nullptr && currentPrint->valid()) {
            const auto& slot = *currentPrint;
            tel.hasPrint = true;
            tel.generation = slot.generation;
            tel.printRootMidi = slot.rootMidiNote;
            const double totalLen = static_cast<double>(slot.length);
            const double winLen = std::max(256.0, totalLen * sStrataSpan);
            const double maxStart = std::max(0.0, totalLen - winLen);
            const double winStart = sStrataPos * maxStart;
            tel.loopStartNorm = static_cast<float>(winStart / totalLen);
            tel.loopEndNorm = static_cast<float>(std::min(1.0, (winStart + winLen) / totalLen));
            tel.playheadNorm = static_cast<float>(std::clamp((winStart + dispHead->cursor) / totalLen, 0.0, 1.0));
        } else {
            tel.hasPrint = false;
            tel.generation = 0;
            tel.printRootMidi = 29;
            tel.loopStartNorm = 0.0f;
            tel.loopEndNorm = 1.0f;
            tel.playheadNorm = 0.0f;
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize, int oversamplingFactor) {
    impl_->prepare(sampleRate, maxBlockSize, oversamplingFactor);
}
void Engine::reset() noexcept LN_NONBLOCKING { impl_->reset(); }
void Engine::noteOn(int midiNote, float velocity) noexcept LN_NONBLOCKING { impl_->noteOn(midiNote, velocity); }
void Engine::noteOff(int midiNote) noexcept LN_NONBLOCKING { impl_->noteOff(midiNote); }
void Engine::pitchBend(float semitones) noexcept LN_NONBLOCKING { impl_->pitchBendSt = semitones; }
void Engine::setModWheel(float norm01) noexcept LN_NONBLOCKING {
    impl_->modWheel = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::setTimbre(float norm01) noexcept LN_NONBLOCKING {
    impl_->timbreCtrl = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::setAftertouch(float norm01) noexcept LN_NONBLOCKING {
    impl_->aftertouch = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::sustain(bool down) noexcept LN_NONBLOCKING { impl_->sustain(down); }
void Engine::allNotesOff() noexcept LN_NONBLOCKING { impl_->allNotesOff(); }
void Engine::setModCurves(const ModCurves& curves) noexcept LN_NONBLOCKING { impl_->modCurves = curves; }
void Engine::setRoutes(const ModRoutes& routes) noexcept LN_NONBLOCKING { impl_->modRoutes = routes; }
void Engine::publishPrint(const PrintBuffer& buffer) { publishPrint(std::make_shared<const PrintBuffer>(buffer)); }

void Engine::publishPrint(PrintHandle buffer) {
    if (buffer && !buffer->valid())
        return;
    impl_->prints.writable() = std::move(buffer);
    impl_->prints.publish();
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     AudioTaps taps) noexcept LN_NONBLOCKING {
    impl_->process(params, transport, left, right, numSamples, taps);
}

int Engine::latencySamples() const noexcept LN_NONBLOCKING {
    return impl_->limiter.latency() + impl_->decimatorLatency;
}
int Engine::oversamplingFactor() const noexcept LN_NONBLOCKING { return impl_->osFactor; }
const TelemetrySnapshot& Engine::telemetry() const noexcept LN_NONBLOCKING { return impl_->tel; }

PrintBuffer Engine::renderPrint(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                double sampleRate, double bpm, int soundingRootMidi, const PrintBuffer* prevPrint,
                                bool stackGeneration, const RenderCancelFn& cancelled) {
    PrintBuffer out;
    const double sr = std::clamp(sampleRate, 22050.0, 96000.0);
    const double safeBpm = std::clamp(bpm, 40.0, 300.0);
    const int barIdx = std::clamp(params.choice(ParamId::printBars), 0, 2);
    const int bars = kPrintBarCounts[static_cast<std::size_t>(barIdx)];
    const double quarters = static_cast<double>(bars) * 4.0;
    const double seconds = quarters * (60.0 / safeBpm);
    const int targetSamples =
        std::clamp(static_cast<int>(std::lround(seconds * sr)), 4096, PrintBuffer::kMaxPrintSamples);

    const bool isStack = (stackGeneration && prevPrint != nullptr && prevPrint->valid());
    // Pitch invariant: always bake at exact sounding pitch with octave neutralized so live octave/keytrack never
    // doubles!
    const int actualRoot = isStack ? prevPrint->rootMidiNote : std::clamp(soundingRootMidi, 12, 84);

    Engine baker;
    baker.prepare(sr, 512, 8); // 8x oversampled bake!
    baker.setModCurves(curves);

    // Strip routes targeting bake-locked parameters so prints stay strictly sub-clean, unity-gained, and
    // pitch-invariant.
    ModRoutes bakeRoutes = routes;
    for (auto& r : bakeRoutes) {
        if (!r.active())
            continue;
        const ParamId dp = modDestInfo(r.dest).param;
        if (dp == ParamId::subLevel || dp == ParamId::genMix || dp == ParamId::strataPitch ||
            dp == ParamId::strataFine || dp == ParamId::outputGain) {
            r.amount = 0.0f;
        }
    }
    baker.setRoutes(bakeRoutes);

    Params bakeParams = params;
    bakeParams[ParamId::subLevel] = 0.0f;   // Keep print strictly sub-clean; live engine injects locked mono sub
    bakeParams[ParamId::outputGain] = 0.0f; // Unity bake gain
    bakeParams[ParamId::padTouch] = 0.0f;
    bakeParams[ParamId::padHold] = 0.0f;
    bakeParams[ParamId::padX] = 0.5f;
    bakeParams[ParamId::padY] = 0.5f;
    bakeParams[ParamId::octave] = 2.0f; // "0 oct": zero double-octave shift!
    bakeParams[ParamId::playMode] = static_cast<float>(PlayMode::mono);
    bakeParams[ParamId::glide] = 0.0f;   // Zero pitch glide swoop baked into loop start!
    bakeParams[ParamId::attack] = 1.0f;  // Instant settle: zero fade-in dip baked into loop start!
    bakeParams[ParamId::sustain] = 1.0f; // Full sustain throughout the captured pass!
    bakeParams[ParamId::ampVelocity] = 0.0f;

    int nextGen = 2;
    if (isStack) {
        baker.publishPrint(*prevPrint);
        // True multi-generation neuro re-sculpt: feed prevPrint back through Filter 1 -> Drive -> Filter 2 -> Disperse
        // -> Density!
        bakeParams[ParamId::genMix] = 1.0f;
        bakeParams[ParamId::strataRoute] = static_cast<float>(StrataRoute::resculpt);
        bakeParams[ParamId::strataKeytrack] = 1.0f;
        bakeParams[ParamId::strataPitch] =
            0.0f; // Keep strataPitch non-destructive so stacking never double-transposes!
        bakeParams[ParamId::strataFine] = 0.0f;
        nextGen = prevPrint->generation + 1;
    } else {
        bakeParams[ParamId::genMix] = 0.0f;
        bakeParams[ParamId::strataRoute] = static_cast<float>(StrataRoute::parallel);
        nextGen = 2;
    }

    // Settle envelope, smoothers, and decimator latency before capturing exact bar-locked audio
    baker.noteOn(actualRoot, 0.95f);
    std::vector<float> warmL(512, 0.0f), warmR(512, 0.0f);
    const int warmBlocks = std::max(3, static_cast<int>((0.05 * sr) / 512.0));
    for (int b = 0; b < warmBlocks; ++b)
        baker.process(bakeParams, {safeBpm, 0.0, false}, warmL.data(), warmR.data(), 512);
    // Keep smoothers and decimator warm, but restart retrig/envelope clock & Gen-3 playback head cleanly at bar 0!
    baker.impl_->noteSamples = 0;
    baker.impl_->strataHead = {};

    out.left.assign(static_cast<std::size_t>(targetSamples), 0.0f);
    out.right.assign(static_cast<std::size_t>(targetSamples), 0.0f);
    const double qPerSample = safeBpm / (60.0 * sr);
    int pos = 0;
    while (pos < targetSamples) {
        if (cancelled && cancelled())
            return {};
        const int chunk = std::min(512, targetSamples - pos);
        const double ppq = static_cast<double>(pos) * qPerSample;
        baker.process(bakeParams, {safeBpm, ppq, true}, out.left.data() + pos, out.right.data() + pos, chunk);
        pos += chunk;
    }

    // Peak-normalize to 0.78 (-2.15 dBFS, capped at 6x) so Gen 2..N matches Gen 1 headroom cleanly
    float pk = 0.0f;
    for (int i = 0; i < targetSamples; ++i) {
        const auto ii = static_cast<std::size_t>(i);
        pk = std::max(pk, std::max(std::abs(out.left[ii]), std::abs(out.right[ii])));
    }
    if (pk > 1.0e-4f) {
        const float normGain = std::min(6.0f, 0.78f / pk);
        for (int i = 0; i < targetSamples; ++i) {
            const auto ii = static_cast<std::size_t>(i);
            out.left[ii] *= normGain;
            out.right[ii] *= normGain;
        }
    }

    out.length = targetSamples;
    out.sampleRate = sr;
    out.rootMidiNote = actualRoot;
    out.generation = nextGen;
    out.label = "GEN " + std::to_string(nextGen) + " \xc2\xb7 " + hba::core::midiNoteName(actualRoot, false) +
                " \xc2\xb7 " + std::to_string(bars) + "b";
    out.finalize();
    return out;
}

bool Engine::renderOffline(const Params& params, const ModRoutes& routes, const ModCurves& curves, double sampleRate,
                           double bpm, int midiNote, int bars, const PrintBuffer* printBuf, std::vector<float>& outLeft,
                           std::vector<float>& outRight, int oversamplingFactor, float velocity,
                           const RenderCancelFn& cancelled) {
    const double sr = std::clamp(sampleRate, 22050.0, 96000.0);
    const double safeBpm = std::clamp(bpm, 40.0, 300.0);
    const double seconds = static_cast<double>(std::clamp(bars, 1, 8)) * 4.0 * (60.0 / safeBpm);
    const int total = std::max(512, static_cast<int>(std::lround(seconds * sr)));

    Engine eng;
    eng.prepare(sr, 512, oversamplingFactor);
    eng.setModCurves(curves);
    eng.setRoutes(routes);
    if (printBuf != nullptr && printBuf->valid())
        eng.publishPrint(*printBuf);

    Params p = params;
    p[ParamId::padTouch] = 0.0f;
    p[ParamId::padHold] = 0.0f;

    outLeft.assign(static_cast<std::size_t>(total), 0.0f);
    outRight.assign(static_cast<std::size_t>(total), 0.0f);
    eng.noteOn(midiNote, velocity);
    const int releaseAt = std::max(512, total - static_cast<int>(0.08 * sr));
    const double qPerSample = safeBpm / (60.0 * sr);
    bool released = false;

    int pos = 0;
    while (pos < total) {
        if (cancelled && cancelled())
            return false;
        const int chunk = std::min(512, total - pos);
        if (!released && pos >= releaseAt) {
            eng.noteOff(midiNote);
            released = true;
        }
        eng.process(p, {safeBpm, static_cast<double>(pos) * qPerSample, true}, outLeft.data() + pos,
                    outRight.data() + pos, chunk);
        pos += chunk;
    }
    return true;
}

} // namespace ln
