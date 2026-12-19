// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/engine.h"

#include "ln/dsp_law.h"

#include <hba/core/note_name.h>
#include <hba/dsp/member_notes.h>
#include <hba/dsp/adaa.h>
#include <hba/dsp/adsr.h>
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
#include <hba/dsp/voice_allocator.h>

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
        const double win = 0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(i + 1) / 16.0);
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
    if (leftIn == nullptr || len < 1024 || !std::isfinite(sr) || sr < 8000.0)
        return fallbackMidi;

    // Pick the loudest ~120 ms analysis window (skipping leading silence/attack).
    const int winLen = std::min(len, std::max(2048, static_cast<int>(sr * 0.12)));

    // Scan up to 8 candidate offsets when buffer exceeds winLen to find a strong sustained segment.
    int bestStart = 0;
    double bestEnergy = 0.0;
    const int maxStart = std::max(0, len - winLen);
    const int candidates = maxStart > 0 ? 8 : 1;
    for (int k = 0; k < candidates; ++k) {
        const int st = candidates > 1 ? ((maxStart * k) / (candidates - 1)) : 0;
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

    // 2-pole cascaded 500 Hz low-pass + decimation to ~12 kHz so YIN runs O(N^2) ~16..256x faster with identical
    // accuracy.
    const int dec = std::max(1, static_cast<int>(std::floor(sr / 12000.0)));
    const double effSr = sr / static_cast<double>(dec);
    const int decLen = winLen / dec;
    const int minLag = std::max(8, static_cast<int>(std::floor(effSr / 380.0)));
    const int maxLag = std::min(decLen / 2 - 2, static_cast<int>(std::ceil(effSr / 27.5)));
    if (maxLag <= minLag + 4)
        return fallbackMidi;

    std::vector<double> mono(static_cast<std::size_t>(decLen), 0.0);
    const double lpCoef = hba::dsp::onePoleCoef(1.0 / (kTwoPi * 500.0), 1.0 / sr);
    double lp1 = 0.0, lp2 = 0.0;
    int outIdx = 0;
    for (int i = 0; i < decLen * dec; ++i) {
        const double raw = 0.5 * (static_cast<double>(leftIn[bestStart + i]) +
                                  static_cast<double>(rightIn ? rightIn[bestStart + i] : leftIn[bestStart + i]));
        lp1 += lpCoef * (raw - lp1);
        lp2 += lpCoef * (lp1 - lp2);
        if ((i % dec) == (dec - 1))
            mono[static_cast<std::size_t>(outIdx++)] = lp2;
    }

    const int nCompare = decLen - maxLag - 1;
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
    const double hz = effSr / (static_cast<double>(bestTau) + shift);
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
constexpr std::array<double, kNumVoices> kVoicePan{-0.85, 0.72, -0.42, 0.0, 0.42, -0.72, 0.85};
constexpr std::array<double, kNumVoices> kInitPhases{0.0, 0.371, 0.719, 0.143, 0.583, 0.867, 0.241};

inline float hermiteRead(const float* buf, int length, double pos) noexcept HBA_NONBLOCKING {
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
inline void readMipStereo(const PrintBuffer& slot, double pos, double mipLevel, float& outL,
                          float& outR) noexcept HBA_NONBLOCKING {
    if (mipLevel <= 1.0e-4 || slot.mipLeft[0].empty()) {
        outL = hermiteRead(slot.left.data(), slot.length, pos);
        outR = hermiteRead(slot.right.data(), slot.length, pos);
        return;
    }
    const double lvl = std::clamp(mipLevel, 0.0, static_cast<double>(PrintBuffer::kMipLevels - 1));
    const int lo = std::clamp(static_cast<int>(std::floor(lvl)), 0, PrintBuffer::kMipLevels - 1);
    const int hi = std::min(lo + 1, PrintBuffer::kMipLevels - 1);
    const double frac = lvl - static_cast<double>(lo);

    const auto readLevel = [&](int level, float& l, float& r) noexcept HBA_NONBLOCKING {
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

// Continuous triangle-wave reflection inside [0, maxPos] so grains never hard-clamp to DC or wrap-click at edges.
inline double mirrorPos(double p, double maxPos) noexcept HBA_NONBLOCKING {
    if (maxPos <= 1.0)
        return 0.0;
    if (p >= 0.0 && p <= maxPos)
        return p;
    const double period = 2.0 * maxPos;
    const double m = p - std::floor(p / period) * period;
    const double r = m <= maxPos ? m : (period - m);
    return std::clamp(r, 0.0, maxPos);
}

// The Freeze scan aperture: one definition, so grain spawning and telemetry agree.
struct FreezeWindow {
    double maxPos = 1.0;
    double refFootprint = 1.0;
    double maxOrigin = 0.0;
    double originBase = 0.0;
    double scanLo = 0.0;
    double scanLen = 0.0;
};

inline FreezeWindow computeFreezeWindow(double totalLen, double slotSr, double pos01, double span01,
                                        double durationSec) noexcept HBA_NONBLOCKING {
    FreezeWindow fw;
    fw.maxPos = std::max(1.0, totalLen - 2.0);
    fw.refFootprint = std::min(fw.maxPos * 0.85, durationSec * slotSr);
    fw.maxOrigin = std::max(0.0, fw.maxPos - fw.refFootprint);
    fw.originBase = std::clamp(pos01, 0.0, 1.0) * fw.maxOrigin;
    const double traverseLen =
        std::max(64.0, std::min(std::max(64.0, fw.maxPos), totalLen * std::clamp(span01, 0.05, 1.0)));
    fw.scanLen = std::min(fw.maxOrigin, traverseLen);
    fw.scanLo = (fw.originBase + fw.scanLen <= fw.maxOrigin) ? fw.originBase : std::max(0.0, fw.maxOrigin - fw.scanLen);
    return fw;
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

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : delay)
            x = 0.0;
        writePos = 0;
        lpState = 0.0;
    }

    double process(double x, double hz, double res01, double sr) noexcept HBA_NONBLOCKING {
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

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& st : stages)
            st.reset();
        fbState = 0.0;
    }

    void setFreq(double hz, double sr) noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < static_cast<std::size_t>(kPhaserStages); ++i)
            stages[i].setFreq(std::clamp(hz * law::kPhaserRatios[i], 40.0, 0.44 * sr), sr);
    }

    double process(double x, double res01) noexcept HBA_NONBLOCKING {
        const double fb = std::clamp(res01 * 0.74, 0.0, 0.76);
        double y = hba::dsp::softGuard(x - fb * fbState, 2.0, 3.5);
        for (auto& st : stages)
            y = st.process(y);
        fbState = y;
        return 0.62 * x + 0.46 * y;
    }
};

// Release falls to this and the envelope frees itself: the output is silent from there.
constexpr double kAmpEnvFreeLevel = 1.0e-5;
// Once Poly 4's voices are free its filters may ring on (self-oscillation, Post-P1 noise): this long after, a
// gate fades them with this time constant and sleeps the rack when it is down to kTailGateFloor.
constexpr double kPolyTailHoldSeconds = 0.5;
constexpr double kPolyTailFadeSeconds = 0.08;
constexpr double kTailGateFloor = 1.0e-5;

// The attack aims at 1.05; the decay glides on toward the sustain level at its own rate however long the note is held.
inline constexpr hba::dsp::AdsrShape kAmpEnvShape{
    .attackAim = 1.05, .snapToSustain = false, .freeLevel = kAmpEnvFreeLevel};

} // namespace

// The shared rack and each independently swept string use the same filter models.
struct FirstFilter {
    std::array<hba::dsp::SvfState, 2> f1A{}, f1B{};
    std::array<hba::dsp::TptPostPole1Ladder, 2> f1PostP1{};
    std::array<hba::dsp::StaggeredFilter5, 2> f1Stagger5{};

    std::array<hba::dsp::FreqShifterVoice, 2> f1FreqShift{};
    std::array<hba::dsp::VariSlopeFilter, 2> f1VariSlope{};
    std::array<std::array<hba::dsp::SvfState, 3>, 2> f1Formant{};
    std::array<CombUnit, 2> f1Comb{};
    hba::dsp::SvfCoefs cF1{}, cF1B{};
    hba::dsp::StaggeredFilter5::Coefs cStagger5{};
    hba::dsp::VariSlopeFilter::Coefs cVariSlope{};
    std::array<hba::dsp::SvfCoefs, 3> cFormant{};
    std::array<double, 3> formGain{1.0, 0.7, 0.3};

    void resetMode(Filt1Mode mode) noexcept HBA_NONBLOCKING {
        for (int c = 0; c < 2; ++c) {
            const auto ci = static_cast<std::size_t>(c);
            switch (mode) {
            case Filt1Mode::lp24:
            case Filt1Mode::bp12:
            case Filt1Mode::notch:
                f1A[ci].reset();
                f1B[ci].reset();
                break;
            case Filt1Mode::postPole1:
                f1PostP1[ci].reset(0x5A170001u + static_cast<std::uint32_t>(c) * 919u);
                break;
            case Filt1Mode::variSlope:
                f1VariSlope[ci].reset();
                break;
            case Filt1Mode::stagger5:
                f1Stagger5[ci].reset();
                break;
            case Filt1Mode::formant:
                for (auto& fm : f1Formant[ci])
                    fm.reset();
                break;
            case Filt1Mode::comb:
                f1Comb[ci].reset();
                break;
            case Filt1Mode::freqShift:
                f1FreqShift[ci].reset();
                break;
            }
        }
    }

    void reset() noexcept HBA_NONBLOCKING {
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
        }
    }
    void tune(Filt1Mode filt1Mode, double sF1, double sF1Res, double osRate) noexcept HBA_NONBLOCKING {
        if (filt1Mode == Filt1Mode::lp24) {
            cF1 = hba::dsp::SvfCoefs::make(sF1, law::filt1Lp24Q1(sF1Res), osRate);
            cF1B = hba::dsp::SvfCoefs::make(sF1, law::filt1Lp24Q2(sF1Res), osRate);
        } else if (filt1Mode == Filt1Mode::bp12 || filt1Mode == Filt1Mode::notch || filt1Mode == Filt1Mode::postPole1) {
            const double q1 = law::filt1Q(sF1Res);
            cF1 = hba::dsp::SvfCoefs::make(sF1, q1, osRate);
        } else if (filt1Mode == Filt1Mode::variSlope) {
            cVariSlope = hba::dsp::VariSlopeFilter::Coefs::make(sF1, sF1Res, osRate, 0);
        } else if (filt1Mode == Filt1Mode::stagger5) {
            cStagger5 = hba::dsp::StaggeredFilter5::Coefs::make(sF1, sF1Res, osRate);
        } else if (filt1Mode == Filt1Mode::formant) {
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
    }
    double process(int ch, double x, Filt1Mode filt1Mode, double sF1, double sF1Res, double osRate, double variSlopeVal,
                   const hba::dsp::HilbertCoefs& hilbertCoefs, double freqShiftRateFix) noexcept HBA_NONBLOCKING {
        const auto ci = static_cast<std::size_t>(ch);
        switch (filt1Mode) {
        case Filt1Mode::lp24: {
            const double s1 = hba::dsp::softS1Limit(f1A[ci].lowpass(cF1, std::tanh(x * 1.15) * 0.92), 1.38);
            return f1B[ci].lowpass(cF1B, s1);
        }
        case Filt1Mode::postPole1:
            return f1PostP1[ci].process(x, cF1.g, sF1Res, 4, true, 1.0);
        case Filt1Mode::variSlope:
            return f1VariSlope[ci].process(x, cVariSlope, variSlopeVal, 0);
        case Filt1Mode::stagger5:
            return f1Stagger5[ci].process(x, cStagger5);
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
            const double sign = (ch == 0) ? 1.0 : -1.0;
            return f1FreqShift[ci].process(x, law::freqShiftHz(sF1) * freqShiftRateFix * sign, sF1Res * 0.68,
                                           hilbertCoefs, 1.0);
        }
        }
        return x;
    }
};

struct Engine::Impl {
    double sampleRate = 48000.0;
    int osFactor = 4;
    double osRate = 192000.0;
    double controlCoef = 0.01;
    double xfadeStep = 0.001;
    double shaperStep = 0.001;
    double densityAtk = 0.01;
    double densityRel = 0.001;
    double freqShiftRateFix = 1.0;
    double tailDecayCoef = 0.999;
    double grainFadeStep = 0.004;
    double freezeNormCoef = 0.02;

    hba::dsp::SampleExchange<PrintHandle> prints;
    double printXfade = 1.0;

    std::array<hba::dsp::Decimator, 2> decimators{};
    std::array<hba::dsp::Oversampler, 2> strataUp{};
    int decimatorLatency = 0;
    bool wasResculpt = false;

    // Gen-0 voice oscillator phases
    double masterPhase = 0.0;
    std::array<double, kNumVoices> voicePhase = kInitPhases;
    std::array<double, kNumVoices> slavePhase = kInitPhases;
    std::array<double, kNumVoices> fmModPhase = kInitPhases;
    std::array<double, kNumVoices> fmPrev{};
    double subWarmthLpState = 0.0;
    hba::dsp::PhaseRotator subRotator{};
    std::array<hba::dsp::Lr4Highpass, 2> preSculptHp{};
    hba::dsp::Lr4Highpass postSideHp{};

    // Gen-1 Filters, Shaper, Dispersion & 3-band Density (stereo)
    FirstFilter first{};
    hba::dsp::HilbertCoefs hilbertCoefs{};
    std::array<hba::dsp::MultiShaperAdaa2, 2> shaper{};
    std::array<hba::dsp::DcBlocker, 2> shaperDc{};
    std::array<hba::dsp::SpiceOverdrive, 2> spiceDrive{};
    std::array<hba::dsp::SpiceOverdrive, 2> prevSpiceDrive{};
    // Key-tracked Rate+Follow state (stereo)
    std::array<double, 2> rateHold{0.0, 0.0};
    double ratePhase = 0.0;

    DriveType activeDriveType = DriveType::tube;
    DriveType prevDriveType = DriveType::tube;
    Filt1Mode prevFilt1Mode = Filt1Mode::lp24;
    Filt2Mode prevFilt2Mode = Filt2Mode::dualNotch;
    StrataDir activeStrataDir = StrataDir::pingPong;
    StrataDir prevStrataDir = StrataDir::pingPong;
    bool strataDirInit = false;
    double strataDirXfade = 1.0;
    double shaperXfade = 1.0;
    bool filtCoefsValid = false;

    std::array<hba::dsp::SvfState, 2> f2A{}, f2B{};
    std::array<PhaserUnit, 2> f2Phaser{};
    std::array<std::array<hba::dsp::SvfState, kDisperseStages>, 2> disperseAp{};
    std::array<hba::dsp::ThreeBandSplit, 2> densitySplit{};
    std::array<double, 3> bandEnv{0.15, 0.15, 0.15};

    // Gen-2 Strata playback, 16-grain Freeze synthesizer & Post-sculpt
    static constexpr int kMaxGrains = 16;
    struct Grain {
        bool active = false;
        bool dying = false;
        double readPos = 0.0;
        double phase = 0.0;
        double phaseInc = 0.0;
        double shape = 0.5;
        double dir = 1.0;
        double panL = 1.0;
        double panR = 1.0;
        double panVis = 0.0;
        double coh = 0.0;
        double fadeOut = 1.0;
        double lastEnv = 0.0;
        std::uint64_t bornSeq = 0;
    };
    struct GrainParams {
        double durationSec = 0.085;
        double overlap = 2.0;
        double stretch = 0.0;
        double shape = 0.5;
        double spray = 0.0;
        double reverseProb = 0.0;
        double spread = 0.0;
        bool sync = false;
    };
    struct StrataHead {
        double cursor = 0.0;
        double pingDir = 1.0;
        bool loopInit = false;
        double absPos = 0.0;
        double jumpFromPos = 0.0;
        double jumpFromDir = 1.0;
        double jumpXfade = 1.0;
        double scrubPos = 0.0;
        bool scrubInit = false;
        bool freezeInit = false;
        double freezeScan = 0.0;
        double freezeOrigin = 0.0;
        double freezeHopTimer = 0.0;
        double freezeNorm = 1.0;
        std::uint64_t grainSeq = 0;
        std::uint32_t grainRng = 0x9E3779B9u;
        std::array<Grain, kMaxGrains> grains{};
    };
    StrataHead strataHead{};
    StrataHead prevStrataHead{};
    StrataHead dirFadeHead{};
    double scrubFadeMs = -1.0;
    double scrubCoef = 1.0;
    std::array<hba::dsp::DcBlocker, 2> freezeDc{};
    std::array<hba::dsp::Adaa2<hba::dsp::TanhShaper>, 2> postShaper{};
    std::array<double, 2> postDryPrev{0.0, 0.0};
    bool postDryInit = false;
    bool disperseActive = false;
    std::array<hba::dsp::SvfState, 2> postTiltLp{};
    std::array<hba::dsp::Lr4Highpass, 2> strataHp{};
    std::array<hba::dsp::Lr4Split, 2> strataResculptSplit{};
    std::array<hba::dsp::Lr4Split, 2> g1BandSplit{};
    std::array<hba::dsp::Lr4Split, 2> g2BandSplit{};
    hba::dsp::Limiter limiter{};

    // Note / envelope / expression state (Mono / Legato + 4-Voice Polyphonic pool with per-voice Strata!)
    struct PolyVoice {
        int midiNote = 29;
        int channel = 0; // 0: global / non-member, 2..16: MPE member channel
        bool gate = false;
        bool sustained = false;
        double vel = 0.9;
        hba::dsp::Adsr ampEnv{kAmpEnvShape};
        std::uint64_t age = 0;
        hba::dsp::Smoother smNote{};
        hba::dsp::Smoother smBend{};
        hba::dsp::Smoother smPressure{};
        hba::dsp::Smoother smSlide{};
        FirstFilter filter{};
        bool tuned = false;
        std::array<double, kNumVoices> voicePhase = kInitPhases;
        std::array<double, kNumVoices> slavePhase = kInitPhases;
        std::array<double, kNumVoices> fmModPhase = kInitPhases;
        std::array<double, kNumVoices> fmPrev{};
        StrataHead strataHead{};
        StrataHead prevStrataHead{};
        StrataHead dirFadeHead{};

        void reset() noexcept HBA_NONBLOCKING {
            midiNote = 29;
            channel = 0;
            gate = false;
            sustained = false;
            vel = 0.9;
            ampEnv.reset();
            age = 0;
            smNote.reset();
            smBend.reset();
            smPressure.reset();
            smSlide.reset();
            tuned = false;
            voicePhase = kInitPhases;
            slavePhase = kInitPhases;
            fmModPhase = kInitPhases;
            for (auto& x : fmPrev)
                x = 0.0;
            strataHead = {};
            prevStrataHead = {};
            dirFadeHead = {};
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
    double tailGate = 1.0;

    std::array<int, kMaxHeldNotes> noteStack{};
    std::array<int, kMaxHeldNotes> noteChannel{};
    int noteCount = 0;
    int activeNote = 29;
    int activeChannel = 0;
    int lastDroneChoice = 5;
    bool hasReceivedMidi = false;
    bool gate = false;
    bool sustainDown = false;
    double rawVelocity = 0.95;
    hba::dsp::Adsr ampEnv{kAmpEnvShape};
    double pitchBendSt = 0.0;
    double modWheel = 0.0;
    double timbreCtrl = 0.5;
    double aftertouch = 0.0;
    struct MemberExpression {
        double bend = 0.0;
        double pressure = 0.0;
        double slide = 0.0;
        bool sustain = false;
    };
    std::array<MemberExpression, 17> memberExpr{};
    hba::dsp::KeyPressures notePressure{};
    double memberBendRangeSt = 48.0;
    double noteRandom = 0.0;
    std::uint32_t noteCounter = 0;
    bool padNoteActive = false;

    // Smoothers (one per continuous modulation destination + base params)
    hba::dsp::Smoother smNoteMidi{}, smSubVel{}, smBend{}, smPadX{}, smPadY{};
    hba::dsp::Smoother smFilt1{}, smFilt1Res{}, smFilt1Keytrack{}, smDrive{}, smAsym{}, smTone{}, smFilt2{},
        smFilt2Res{}, smDisperse{}, smDensity{}, smWidth{}, smUnison{}, smDetune{}, smSubLevel{}, smSubWarmth{},
        smSubSplit{}, smSubCos{}, smSubSin{}, smGenMix{}, smStrataPos{}, smStrataSpan{}, smStrataPitch{},
        smStrataFine{}, smStrataFade{}, smStrataSplit{}, smPostDrive{}, smPostTone{}, smOutGain{}, smLimit{},
        smCeiling{}, smGrainLen{}, smGrainOverlap{}, smGrainStretch{}, smGrainShape{}, smGrainSpray{}, smGrainReverse{},
        smGrainSpread{};

    // Modulation matrix & curves
    ModCurves modCurves = defaultModCurves();
    ModRoutes modRoutes = defaultRoutes();
    std::array<int, kModSlotCount> activeSlots{};
    int activeSlotCount = 0;
    bool hasModFeedback = false;
    bool hasPolyExprRoutes = false;
    std::array<int, kModSlotCount> voiceSlots{};
    int voiceSlotCount = 0;
    bool fingerFilter = false;
    bool fingerSpread = false;
    static constexpr bool fingerDestination(ParamId id) noexcept {
        return id == ParamId::outputGain || id == ParamId::tone || id == ParamId::filt1Hz || id == ParamId::filt1Res ||
               id == ParamId::detune || id == ParamId::drive || id == ParamId::strataPos;
    }
    std::array<double, kModCount> prevModSends{};

    // Cached ADSR/glide one-pole & steady-state trig/pow values (zero transcendentals in steady state)
    double lastGlideSec = -1.0, cachedGlideCoef = 1.0;
    double lastAtkSec = -1.0, cachedAtkCoef = 1.0;
    double lastDecSec = -1.0, cachedDecCoef = 1.0;
    double lastRelSec = -1.0, cachedRelCoef = 1.0;
    double lastGenMix = -1.0, cachedCMix = 1.0, cachedSMix = 0.0;
    double lastDriveVal = -1.0, cachedDriveGain = 1.0, cachedDriveMakeup = 1.0;
    double lastUnison = -1.0, lastWidth = -1.0, cachedVoiceScale = 0.0;
    std::array<double, kNumVoices> cachedVWeight{};
    std::array<double, kNumVoices> cachedVPanGainL{};
    std::array<double, kNumVoices> cachedVPanGainR{};
    double lastDetScale = -1.0;
    std::array<double, kNumVoices> cachedDetRatio{1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0};
    double lastToneVal = -1.0;
    CoreMode lastToneCore = CoreMode::analogReese;
    double cachedSoftSyncRatio = 1.0, cachedHardSyncRatio = 1.0, cachedGrainFormant1 = 2.8;

    // Clocks
    double freePpq = 0.0;
    double releasePpq = -1.0;
    std::uint64_t freeSamples = 0;
    std::uint64_t noteSamples = 0;
    std::uint64_t sampleIndex = 0;
    int scopeWrite = 0;

    // Persistent filter coefficients for bit-exact block-size invariance
    hba::dsp::SvfCoefs cF2L{}, cF2R{}, cF2HiL{}, cF2HiR{}, cSubSplit{}, cBandLo{}, cBandHi{}, cPostTilt{},
        cStrataSplit{};
    std::array<std::array<hba::dsp::SvfCoefs, kDisperseStages>, 2> cDisperse{};
    double subWarmthCoef = 0.05;
    TelemetrySnapshot tel{};

    static int memberChannel(int channel) noexcept HBA_NONBLOCKING {
        return (channel >= 2 && channel <= 16) ? channel : 0;
    }

    bool pedalHolds(int channel) const noexcept HBA_NONBLOCKING {
        return sustainDown || (channel > 0 && memberExpr[static_cast<std::size_t>(channel)].sustain);
    }

    double voicePressureTarget(int note, int channel) const noexcept HBA_NONBLOCKING {
        const double memP = channel > 0 ? memberExpr[static_cast<std::size_t>(channel)].pressure : 0.0;
        const double polyP = notePressure.get(note, channel);
        return std::clamp(std::max(aftertouch, std::max(memP, polyP)), 0.0, 1.0);
    }

    double voiceSlideTarget(int channel) const noexcept HBA_NONBLOCKING {
        const double gSlide = (timbreCtrl - 0.5) * 2.0;
        const double mSlide = channel > 0 ? memberExpr[static_cast<std::size_t>(channel)].slide : 0.0;
        return std::clamp(gSlide + mSlide, -1.0, 1.0);
    }

    void rebuildActiveRoutes() noexcept HBA_NONBLOCKING {
        activeSlotCount = 0;
        hasModFeedback = false;
        hasPolyExprRoutes = false;
        voiceSlotCount = 0;
        fingerFilter = fingerSpread = false;
        for (int i = 0; i < kModSlotCount; ++i) {
            const auto& r = modRoutes[static_cast<std::size_t>(i)];
            if (r.active()) {
                activeSlots[static_cast<std::size_t>(activeSlotCount++)] = i;
                const bool srcIsMod = (r.source >= ModSource::mod1 && r.source <= ModSource::mod6);
                const ParamId dp = modDestInfo(r.dest).param;
                const bool dstIsMod = (dp == ParamId::motion || (dp >= ParamId::mod1On && dp <= ParamId::mod6Swing));
                if (srcIsMod && dstIsMod)
                    hasModFeedback = true;
                const bool usesPolySrc = (r.source == ModSource::pressure || r.source == ModSource::slide ||
                                          r.via == ModSource::pressure || r.via == ModSource::slide);
                if (usesPolySrc && fingerDestination(dp)) {
                    voiceSlots[static_cast<std::size_t>(voiceSlotCount++)] = i;
                    fingerFilter |= dp == ParamId::filt1Hz || dp == ParamId::filt1Res;
                    fingerSpread |= dp == ParamId::detune;
                }
                if (usesPolySrc && (dp == ParamId::outputGain || dp == ParamId::tone))
                    hasPolyExprRoutes = true;
            }
        }
    }

    void setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING {
        modRoutes = routes;
        rebuildActiveRoutes();
    }

    void evalActiveRoutes(const ModSourceValues& src, std::array<double, kModDestCount>& sums,
                          std::array<float, kModSlotCount>* sends = nullptr) const noexcept HBA_NONBLOCKING {
        for (auto& x : sums)
            x = 0.0;
        if (sends != nullptr)
            for (auto& x : *sends)
                x = 0.0f;
        for (int ai = 0; ai < activeSlotCount; ++ai) {
            const auto slot = static_cast<std::size_t>(activeSlots[static_cast<std::size_t>(ai)]);
            const auto& r = modRoutes[slot];
            const double val = routeSend(r, src);
            if (sends != nullptr)
                (*sends)[slot] = static_cast<float>(val);
            const auto di = static_cast<std::size_t>(r.dest);
            if (di < sums.size())
                sums[di] += val;
        }
    }

    void resetFilt2State(Filt2Mode mode) noexcept HBA_NONBLOCKING {
        for (int c = 0; c < 2; ++c) {
            const auto ci = static_cast<std::size_t>(c);
            if (mode == Filt2Mode::phaser) {
                f2Phaser[ci].reset();
            } else {
                f2A[ci].reset();
                f2B[ci].reset();
            }
        }
    }

    void resetRackState() noexcept HBA_NONBLOCKING {
        first.reset();
        for (auto& pv : polyVoices)
            pv.filter.reset();
        for (auto& dec : decimators)
            dec.reset();
        for (auto& up : strataUp)
            up.reset();
        for (auto& hp : preSculptHp)
            hp.reset();
        postSideHp.reset();
        for (int c = 0; c < 2; ++c) {
            const auto ci = static_cast<std::size_t>(c);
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
            strataResculptSplit[ci].reset();
            g1BandSplit[ci].reset();
            g2BandSplit[ci].reset();
            freezeDc[ci].reset();
        }
        postDryPrev = {0.0, 0.0};
        postDryInit = false;
        disperseActive = false;
        rateHold = {0.0, 0.0};
        ratePhase = 0.0;
        bandEnv = {0.15, 0.15, 0.15};
        limiter.reset();
    }

    void prepare(double sr, int /*maxBlock*/, int factor) {
        sampleRate = (std::isfinite(sr) && sr >= 22050.0) ? std::min(sr, 384000.0) : 48000.0;
        osFactor = (factor == 2 || factor == 4 || factor == 8) ? factor : 4;
        osRate = sampleRate * static_cast<double>(osFactor);
        controlCoef = hba::dsp::onePoleCoef(kControlSec, 1.0 / sampleRate);
        subWarmthCoef = hba::dsp::onePoleCoef(1.0 / (kTwoPi * 360.0), 1.0 / sampleRate);
        xfadeStep = 1.0 / std::max(1.0, kPrintXfadeSec * sampleRate);
        shaperStep = 1.0 / std::max(1.0, 0.008 * osRate);
        densityAtk = hba::dsp::onePoleCoef(0.006, 1.0 / sampleRate);
        densityRel = hba::dsp::onePoleCoef(0.075, 1.0 / sampleRate);
        tailDecayCoef = std::exp(-1.0 / std::max(1.0, kPolyTailFadeSeconds * sampleRate));
        grainFadeStep = 1.0 / std::max(1.0, 0.005 * sampleRate);
        freezeNormCoef = hba::dsp::onePoleCoef(0.0015, 1.0 / sampleRate);

        for (auto& dec : decimators)
            dec.prepare(osFactor);
        for (auto& up : strataUp)
            up.prepare(osFactor);
        decimatorLatency = decimators[0].latencySamples();
        for (auto& comb : first.f1Comb)
            comb.prepare(osRate);
        for (auto& pv : polyVoices)
            for (auto& comb : pv.filter.f1Comb)
                comb.prepare(osRate);
        hilbertCoefs = hba::dsp::HilbertCoefs::make(osRate);
        freqShiftRateFix = hilbertCoefs.sampleRate / osRate;
        for (int c = 0; c < 2; ++c) {
            shaperDc[static_cast<std::size_t>(c)].prepare(12.0, osRate);
            spiceDrive[static_cast<std::size_t>(c)].prepare(osRate);
            prevSpiceDrive[static_cast<std::size_t>(c)].prepare(osRate);
            freezeDc[static_cast<std::size_t>(c)].prepare(25.0, sampleRate);
        }
        subRotator.prepare(sampleRate);
        limiter.prepare(sampleRate);
        cBandLo = hba::dsp::butterworth(260.0, sampleRate);
        cBandHi = hba::dsp::butterworth(2800.0, sampleRate);
        cPostTilt = hba::dsp::butterworth(900.0, sampleRate);
        cStrataSplit = hba::dsp::butterworth(460.0, sampleRate);
        rebuildActiveRoutes();
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        resetRackState();
        subRotator.reset();

        masterPhase = 0.0;
        voicePhase = kInitPhases;
        slavePhase = kInitPhases;
        fmModPhase = kInitPhases;
        for (auto& x : fmPrev)
            x = 0.0;
        subWarmthLpState = 0.0;
        strataHead = {};
        prevStrataHead = {};
        dirFadeHead = {};
        scrubFadeMs = -1.0;
        scrubCoef = 1.0;
        wasResculpt = false;
        filtCoefsValid = false;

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
        tailGate = 1.0;

        noteCount = 0;
        noteChannel = {};
        activeNote = 29;
        activeChannel = 0;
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
        memberExpr = {};
        notePressure = {};
        noteRandom = 0.0;
        noteCounter = 0;
        padNoteActive = false;
        for (auto& x : prevModSends)
            x = 0.0;
        lastGlideSec = lastAtkSec = lastDecSec = lastRelSec = -1.0;
        lastGenMix = lastDriveVal = lastUnison = lastWidth = lastDetScale = lastToneVal = -1.0;

        smNoteMidi.reset();
        smSubVel.reset();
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
        smGrainLen.reset();
        smGrainOverlap.reset();
        smGrainStretch.reset();
        smGrainShape.reset();
        smGrainSpray.reset();
        smGrainReverse.reset();
        smGrainSpread.reset();
        activeStrataDir = StrataDir::pingPong;
        prevStrataDir = StrataDir::pingPong;
        strataDirInit = false;
        strataDirXfade = 1.0;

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

    void triggerNote(int note, float vel, bool resetClock, bool overlapping = false) noexcept HBA_NONBLOCKING {
        activeNote = std::clamp(note, 12, 96);
        rawVelocity = std::clamp(static_cast<double>(vel), 0.0, 1.0);
        const bool wasSilent = (!gate && ampEnv.level() < 0.02);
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
        if (wasSilent) {
            masterPhase = 0.0;
            voicePhase = kInitPhases;
            slavePhase = kInitPhases;
            fmModPhase = kInitPhases;
            for (auto& x : fmPrev)
                x = 0.0;
            strataHead.cursor = 0.0;
            strataHead.pingDir = 1.0;
            strataHead.loopInit = false;
            strataHead.absPos = 0.0;
            strataHead.jumpXfade = 1.0;
            strataHead.freezeInit = false;
            strataHead.freezeScan = 0.0;
            strataHead.freezeOrigin = 0.0;
            strataHead.freezeHopTimer = 0.0;
            strataHead.freezeNorm = 1.0;
            for (auto& g : strataHead.grains)
                g.active = false;
            dirFadeHead = {};
            strataDirXfade = 1.0;
        }
        if (snapPitch)
            smNoteMidi.reset();
        if (resetClock && !isLegatoHold)
            noteSamples = 0;
    }

    void allocPolyVoice(int note, float vel, int channel = 0) noexcept HBA_NONBLOCKING {
        const int clamped = std::clamp(note, 12, 96);
        const double vNorm = std::clamp(static_cast<double>(vel), 0.0, 1.0);
        const int ch = memberChannel(channel);

        const std::size_t chosen = hba::dsp::chooseVoice(
            polyVoices,
            [&](const PolyVoice& pv) {
                return pv.midiNote == clamped && pv.channel == ch && (pv.gate || pv.ampEnv.level() > 1.0e-4);
            },
            [](const PolyVoice& pv) { return !pv.gate && pv.ampEnv.level() < 1.0e-4; },
            // Released voices before held ones, the oldest first.
            [](const PolyVoice& pv) { return (pv.gate ? 1.0e9 : 0.0) + static_cast<double>(pv.age); });
        auto& pv = polyVoices[chosen];
        const bool wasQuiet = pv.ampEnv.level() < 0.02;
        pv.midiNote = clamped;
        pv.channel = ch;
        pv.vel = vNorm;
        pv.gate = true;
        pv.sustained = false;
        pv.ampEnv.trigger();
        pv.age = ++voiceAgeCounter;
        if (wasQuiet) {
            pv.voicePhase = kInitPhases;
            pv.slavePhase = kInitPhases;
            pv.fmModPhase = kInitPhases;
            for (auto& x : pv.fmPrev)
                x = 0.0;
            pv.strataHead = {};
            pv.prevStrataHead = {};
            pv.dirFadeHead = {};
            pv.smBend.reset();
            pv.smPressure.reset();
            pv.smSlide.reset();
            pv.tuned = false;
            pv.filter.resetMode(prevFilt1Mode);
        }
        if (wasQuiet || currentGlideMode == GlideMode::legato)
            pv.smNote.reset();
    }

    void noteOn(int note, float vel, int channel = 0) noexcept HBA_NONBLOCKING {
        hasReceivedMidi = true;
        const int ch = memberChannel(channel);
        if (dronePolyActive) {
            dronePolyActive = false;
            const int clamped = std::clamp(note, 12, 96);
            if (polyVoices[0].gate && (polyVoices[0].midiNote != clamped || polyVoices[0].channel != ch)) {
                polyVoices[0].gate = false;
                polyVoices[0].ampEnv.release();
            }
        }
        if (ch)
            notePressure.set(note, 0.f, ch);
        const bool overlapping = (noteCount > 0) || (pedalHolds(activeChannel) && gate);
        noteOffFromStack(note, ch);
        if (noteCount < kMaxHeldNotes) {
            noteStack[static_cast<std::size_t>(noteCount)] = note;
            noteChannel[static_cast<std::size_t>(noteCount++)] = ch;
        } else {
            noteStack[kMaxHeldNotes - 1] = note;
            noteChannel[kMaxHeldNotes - 1] = ch;
        }
        activeChannel = ch;
        allocPolyVoice(note, vel, ch);
        triggerNote(note, vel, true, overlapping);
    }

    void noteOffFromStack(int note, int ch) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < noteCount; ++i) {
            if (noteStack[static_cast<std::size_t>(i)] == note && noteChannel[static_cast<std::size_t>(i)] == ch) {
                for (int j = i; j < noteCount - 1; ++j) {
                    noteStack[static_cast<std::size_t>(j)] = noteStack[static_cast<std::size_t>(j + 1)];
                    noteChannel[static_cast<std::size_t>(j)] = noteChannel[static_cast<std::size_t>(j + 1)];
                }
                --noteCount;
                break;
            }
        }
    }

    void noteOff(int note, int channel = 0) noexcept HBA_NONBLOCKING {
        const int ch = memberChannel(channel);
        noteOffFromStack(note, ch);
        const int clamped = std::clamp(note, 12, 96);
        for (auto& pv : polyVoices) {
            if (pv.gate && pv.midiNote == clamped && pv.channel == ch) {
                if (pedalHolds(ch))
                    pv.sustained = true;
                else {
                    pv.gate = false;
                    pv.ampEnv.release();
                }
            }
        }
        if (noteCount > 0) {
            activeNote = std::clamp(noteStack[static_cast<std::size_t>(noteCount - 1)], 12, 96);
            activeChannel = noteChannel[static_cast<std::size_t>(noteCount - 1)];
        } else if (!pedalHolds(activeChannel) && !padNoteActive) {
            if (gate) {
                gate = false;
                ampEnv.release();
            }
        }
    }

    void sustain(bool down) noexcept HBA_NONBLOCKING {
        sustainDown = down;
        if (!down) {
            for (auto& pv : polyVoices) {
                if (pv.sustained && !pedalHolds(pv.channel)) {
                    pv.sustained = false;
                    pv.gate = false;
                    pv.ampEnv.release();
                }
            }
            if (noteCount == 0 && !padNoteActive && gate && !pedalHolds(activeChannel)) {
                gate = false;
                ampEnv.release();
            }
        }
    }

    void setChannelSustain(int channel, bool down) noexcept HBA_NONBLOCKING {
        const int ch = memberChannel(channel);
        if (ch == 0)
            return;
        memberExpr[static_cast<std::size_t>(ch)].sustain = down;
        if (!down) {
            for (auto& pv : polyVoices) {
                if (pv.sustained && pv.channel == ch && !pedalHolds(ch)) {
                    pv.sustained = false;
                    pv.gate = false;
                    pv.ampEnv.release();
                }
            }
            if (noteCount == 0 && !padNoteActive && gate && activeChannel == ch && !pedalHolds(ch)) {
                gate = false;
                ampEnv.release();
            }
        }
    }

    void releaseChannel(int channel) noexcept HBA_NONBLOCKING {
        const int ch = memberChannel(channel);
        if (ch == 0)
            return;
        memberExpr[static_cast<std::size_t>(ch)].sustain = false;
        int kept = 0;
        for (int i = 0; i < noteCount; ++i) {
            const auto from = static_cast<std::size_t>(i);
            if (noteChannel[from] == ch)
                continue;
            noteStack[static_cast<std::size_t>(kept)] = noteStack[from];
            noteChannel[static_cast<std::size_t>(kept++)] = noteChannel[from];
        }
        noteCount = kept;
        for (auto& pv : polyVoices) {
            if (pv.channel == ch && (pv.gate || pv.sustained)) {
                pv.gate = false;
                pv.sustained = false;
                pv.ampEnv.release();
            }
        }
        if (noteCount > 0) {
            activeNote = std::clamp(noteStack[static_cast<std::size_t>(noteCount - 1)], 12, 96);
            activeChannel = noteChannel[static_cast<std::size_t>(noteCount - 1)];
        } else if (activeChannel == ch && !padNoteActive && gate) {
            gate = false;
            ampEnv.release();
        }
    }

    void resetChannels() noexcept HBA_NONBLOCKING {
        memberExpr = {};
        notePressure = {};
        activeChannel = 0;
        for (int i = 0; i < noteCount; ++i)
            noteChannel[static_cast<std::size_t>(i)] = 0;
        for (auto& pv : polyVoices) {
            pv.channel = 0;
            pv.smBend.reset();
        }
    }

    void allNotesOff() noexcept HBA_NONBLOCKING {
        noteCount = 0;
        sustainDown = false;
        for (auto& m : memberExpr)
            m.sustain = false;
        activeChannel = 0;
        padNoteActive = false;
        gate = false;
        ampEnv.release();
        for (auto& pv : polyVoices) {
            pv.gate = false;
            pv.sustained = false;
            pv.ampEnv.release();
        }
    }

    // Mipmapped, click-free equal-power Strata reader with Forward, Reverse, Ping-Pong, Scrub, and 16-Grain Freeze.
    void readStrataSlot(const PrintBuffer& slot, StrataHead& head, double pitchRatio, double pos01, double span01,
                        StrataDir dir, double fadeMs, double scrubInertia, const GrainParams& grain, float& outL,
                        float& outR) noexcept HBA_NONBLOCKING {
        const double totalLen = static_cast<double>(slot.length);
        const double winLen =
            std::min(totalLen, std::max(std::min(256.0, totalLen), totalLen * std::clamp(span01, 0.05, 1.0)));
        const double maxStart = std::max(0.0, totalLen - winLen);
        const double winStart = std::clamp(pos01, 0.0, 1.0) * maxStart;
        const double slotSr = slot.sampleRate > 8000.0 ? slot.sampleRate : sampleRate;
        const double srScale = slotSr / sampleRate;
        const double step = std::clamp(pitchRatio * srScale, 0.125, 8.0);
        const double mipLevel =
            step <= 1.0 ? 0.0 : std::clamp(std::log2(step), 0.0, static_cast<double>(PrintBuffer::kMipLevels - 1));
        const double fadeSamples = std::clamp(fadeMs, 2.0, 80.0) * 0.001 * slotSr;

        if (dir == StrataDir::freeze) {
            // 16-grain output-time granular engine: decoupled chromatic pitch & duration, continuous time-stretch,
            // exact active-cloud stereo variance normalization (zero overlap automation blasts or WSOLA cliffs),
            // 2/3-stage bandlimited stereo WSOLA phase alignment, C1 Pluck/Sine/Tukey window, anti-comb Spray,
            // golden-ratio Weyl Reverse & Stereo Pan — zero mid-grain Doppler or clicks!
            head.scrubInit = false;
            head.loopInit = false;
            head.jumpXfade = 1.0;
            const FreezeWindow fw = computeFreezeWindow(totalLen, slotSr, pos01, span01, grain.durationSec);
            const double grainOutSamples = std::max(0.006 * sampleRate, grain.durationSec * sampleRate);

            if (!head.freezeInit) {
                head.freezeInit = true;
                head.freezeScan = 0.0;
                head.freezeOrigin = fw.originBase;
                head.freezeHopTimer = 0.0;
                head.freezeNorm = 1.0;
                head.grainSeq = 0;
                head.grainRng = 0x9E3779B9u;
                for (auto& g : head.grains)
                    g.active = false;
            }

            if (std::abs(grain.stretch) > 1.0e-5 && fw.scanLen > 1.0e-6) {
                head.freezeScan += grain.stretch * srScale;
                if (head.freezeScan >= fw.scanLen || head.freezeScan <= -fw.scanLen)
                    head.freezeScan = std::fmod(head.freezeScan, fw.scanLen);
            }

            double spawnOrigin = fw.originBase;
            if (fw.scanLen > 1.0e-6) {
                double rel = (fw.originBase - fw.scanLo) + head.freezeScan;
                if (rel > fw.scanLen || rel < 0.0)
                    rel -= std::floor(rel / fw.scanLen) * fw.scanLen;
                spawnOrigin = std::clamp(fw.scanLo + rel, 0.0, fw.maxOrigin);
            }
            head.freezeOrigin = spawnOrigin;

            const double targetHop = std::max(32.0, grainOutSamples / std::clamp(grain.overlap, 0.25, 8.0));
            if (head.freezeHopTimer > targetHop)
                head.freezeHopTimer = targetHop;

            const auto nextRand01 = [&]() noexcept HBA_NONBLOCKING -> double {
                std::uint32_t x = head.grainRng;
                x ^= x << 13;
                x ^= x >> 17;
                x ^= x << 5;
                head.grainRng = x == 0u ? 0x9E3779B9u : x;
                return static_cast<double>(head.grainRng & 0x00FFFFFFu) / 16777216.0;
            };

            if (head.freezeHopTimer <= 0.0) {
                int freeIdx = -1;
                int oldestIdx = -1;
                bool anyDying = false;
                std::uint64_t oldestSeq = ~0ull;
                for (int gi = 0; gi < kMaxGrains; ++gi) {
                    const auto& g = head.grains[static_cast<std::size_t>(gi)];
                    if (!g.active) {
                        freeIdx = gi;
                        break;
                    }
                    if (g.dying) {
                        anyDying = true;
                    } else if (g.bornSeq < oldestSeq) {
                        oldestSeq = g.bornSeq;
                        oldestIdx = gi;
                    }
                }
                // Cap simultaneous voice-steals to 1 dying grain so rapid grainLen drops never murder the cloud.
                if (freeIdx < 0 && !anyDying && oldestIdx >= 0)
                    head.grains[static_cast<std::size_t>(oldestIdx)].dying = true;

                if (freeIdx >= 0) {
                    auto& g = head.grains[static_cast<std::size_t>(freeIdx)];
                    const std::uint64_t seq = head.grainSeq++;
                    constexpr double kPhi = 0.6180339887498949;
                    const double weyl = hba::dsp::frac(static_cast<double>(seq + 1u) * kPhi);
                    const double revWeyl = hba::dsp::frac(static_cast<double>(seq) * kPhi + 0.5);
                    const bool rev =
                        (grain.reverseProb >= 0.999) || (grain.reverseProb > 1.0e-4 && revWeyl < grain.reverseProb);

                    const double sprayAmp = grain.spray * grain.spray * std::min(0.35 * fw.maxPos, 0.45 * slotSr);
                    const double sprayOff = sprayAmp > 0.5 ? ((nextRand01() * 2.0 - 1.0) * sprayAmp) : 0.0;
                    double gStart = mirrorPos(spawnOrigin + sprayOff, fw.maxPos);
                    const double gDir = rev ? -1.0 : 1.0;
                    if (rev)
                        gStart = mirrorPos(gStart + std::min(fw.maxPos * 0.5, grainOutSamples * step), fw.maxPos);

                    // 2/3-stage joint-stereo bandlimited WSOLA phase alignment whenever an active same-direction grain
                    // overlaps (low Spray): correlates L+R jointly, preserves reflected parity, and records measured
                    // coherence so even mid-cloud overlap drops stay phase-aligned and gain-exact!
                    double gCoh = 0.0;
                    if (grain.spray < 0.40 && fw.maxPos >= 128.0) {
                        Grain* refG = nullptr;
                        for (auto& og : head.grains) {
                            if (og.active && !og.dying && og.dir == gDir &&
                                (refG == nullptr || og.bornSeq > refG->bornSeq))
                                refG = &og;
                        }
                        if (refG == nullptr) {
                            gCoh = 1.0;
                        } else {
                            const double span2 = 2.0 * fw.maxPos;
                            const auto wrap2 = [span2](double p) noexcept HBA_NONBLOCKING -> double {
                                if (p >= 0.0 && p < span2)
                                    return p;
                                return std::clamp(p - std::floor(p / span2) * span2, 0.0, span2);
                            };
                            const double rootHz = std::clamp(hba::dsp::midiToHz(slot.rootMidiNote), 24.0, 2000.0);
                            const double maxPeriod = std::max(32.0, std::min(2048.0, fw.maxPos * 0.25));
                            const double period = std::clamp(slotSr / rootHz, 32.0, maxPeriod);
                            const double refRaw = wrap2(refG->readPos);
                            constexpr int kTaps = 12;
                            // Non-uniform full-cycle offsets: locks 40 Hz fundamental AND 1..4 kHz midrange without
                            // periodic-stride aliasing!
                            constexpr std::array<double, kTaps> kTapFrac{0.0,  0.015, 0.04, 0.08, 0.14, 0.22,
                                                                         0.33, 0.45,  0.58, 0.71, 0.84, 0.96};

                            int mipIdx = -1;
                            int mipDiv = 1;
                            if (period >= 384.0 && !slot.mipLeft[2].empty() &&
                                slot.mipLeft[2].size() == slot.mipRight[2].size()) {
                                mipIdx = 2;
                                mipDiv = 8;
                            } else if (period >= 192.0 && !slot.mipLeft[1].empty() &&
                                       slot.mipLeft[1].size() == slot.mipRight[1].size()) {
                                mipIdx = 1;
                                mipDiv = 4;
                            } else if (period >= 96.0 && !slot.mipLeft[0].empty() &&
                                       slot.mipLeft[0].size() == slot.mipRight[0].size()) {
                                mipIdx = 0;
                                mipDiv = 2;
                            }
                            const auto& cLeft =
                                mipIdx >= 0 ? slot.mipLeft[static_cast<std::size_t>(mipIdx)] : slot.left;
                            const auto& cRight =
                                mipIdx >= 0 ? slot.mipRight[static_cast<std::size_t>(mipIdx)] : slot.right;
                            const int cLen = mipIdx >= 0 ? static_cast<int>(cLeft.size()) : slot.length;
                            const double invMipDiv = 1.0 / static_cast<double>(mipDiv);

                            const auto stereoCoarse = [&](double pos, double& oL, double& oR) noexcept HBA_NONBLOCKING {
                                const int idx =
                                    std::clamp(static_cast<int>(mirrorPos(pos, fw.maxPos) * invMipDiv), 0, cLen - 1);
                                const auto ui = static_cast<std::size_t>(idx);
                                oL = static_cast<double>(cLeft[ui]);
                                oR = static_cast<double>(cRight[ui]);
                            };
                            const auto stereoBase = [&](double pos, double& oL, double& oR) noexcept HBA_NONBLOCKING {
                                const int idx =
                                    std::clamp(static_cast<int>(mirrorPos(pos, fw.maxPos)), 0, slot.length - 1);
                                const auto ui = static_cast<std::size_t>(idx);
                                oL = static_cast<double>(slot.left[ui]);
                                oR = static_cast<double>(slot.right[ui]);
                            };

                            // Stage 1: Coarse search across ±0.5 period on pre-filtered bandlimited mipmap
                            const double coarseStride =
                                std::max(static_cast<double>(mipDiv), period / static_cast<double>(kTaps));
                            std::array<double, kTaps> refCL{}, refCR{};
                            double refCE = 0.0;
                            for (int k = 0; k < kTaps; ++k) {
                                const auto ku = static_cast<std::size_t>(k);
                                stereoCoarse(refRaw + gDir * (static_cast<double>(k) * coarseStride), refCL[ku],
                                             refCR[ku]);
                                refCE += refCL[ku] * refCL[ku] + refCR[ku] * refCR[ku];
                            }
                            double bestOff = 0.0;
                            constexpr int kCoarseSteps = 24;
                            const double coarseStep = period / static_cast<double>(kCoarseSteps);
                            if (refCE > 1.0e-8) {
                                double bestScore = -2.0;
                                for (int s = 0; s < kCoarseSteps; ++s) {
                                    const double off =
                                        (static_cast<double>(s) / static_cast<double>(kCoarseSteps) - 0.5) * period;
                                    const double candRaw = wrap2(gStart + off);
                                    double dot = 0.0, candE = 0.0;
                                    for (int k = 0; k < kTaps; ++k) {
                                        const auto ku = static_cast<std::size_t>(k);
                                        double cL = 0.0, cR = 0.0;
                                        stereoCoarse(candRaw + gDir * (static_cast<double>(k) * coarseStride), cL, cR);
                                        dot += refCL[ku] * cL + refCR[ku] * cR;
                                        candE += cL * cL + cR * cR;
                                    }
                                    if (candE > 1.0e-8) {
                                        const double score = dot / std::sqrt(refCE * candE);
                                        if (score > bestScore) {
                                            bestScore = score;
                                            bestOff = off;
                                        }
                                    }
                                }
                            }

                            // Stage 2 (& Stage 3 when coarseStep > 4): Full-rate broadband stereo refinement
                            std::array<double, kTaps> refFL{}, refFR{};
                            double refFE = 0.0;
                            for (int k = 0; k < kTaps; ++k) {
                                const auto ku = static_cast<std::size_t>(k);
                                stereoBase(refRaw + gDir * (kTapFrac[ku] * period), refFL[ku], refFR[ku]);
                                refFE += refFL[ku] * refFL[ku] + refFR[ku] * refFR[ku];
                            }
                            if (refFE > 1.0e-8) {
                                double bestScore = -2.0;
                                double bestCand = wrap2(gStart + bestOff);
                                const auto refineAround = [&](double centerOff, double halfSpan,
                                                              int steps) noexcept HBA_NONBLOCKING -> double {
                                    double localBestOff = centerOff;
                                    for (int s = 0; s < steps; ++s) {
                                        const double u =
                                            steps > 1 ? (static_cast<double>(s) / static_cast<double>(steps - 1)) : 0.5;
                                        const double off = centerOff + (u * 2.0 - 1.0) * halfSpan;
                                        const double candRaw = wrap2(gStart + off);
                                        double dot = 0.0, candE = 0.0;
                                        for (int k = 0; k < kTaps; ++k) {
                                            const auto ku = static_cast<std::size_t>(k);
                                            double cL = 0.0, cR = 0.0;
                                            stereoBase(candRaw + gDir * (kTapFrac[ku] * period), cL, cR);
                                            dot += refFL[ku] * cL + refFR[ku] * cR;
                                            candE += cL * cL + cR * cR;
                                        }
                                        if (candE > 1.0e-8) {
                                            const double score = dot / std::sqrt(refFE * candE);
                                            if (score > bestScore) {
                                                bestScore = score;
                                                localBestOff = off;
                                                bestCand = candRaw;
                                            }
                                        }
                                    }
                                    return localBestOff;
                                };
                                bestOff = refineAround(bestOff, coarseStep, 9);
                                if (coarseStep > 4.0)
                                    bestOff = refineAround(bestOff, coarseStep * 0.25, 5);
                                if (bestScore > -1.5) {
                                    gStart = bestCand;
                                    gCoh = std::clamp(bestScore, 0.0, 1.0);
                                    if (refG->coh < gCoh)
                                        refG->coh = gCoh;
                                }
                            }
                        }
                    }

                    const double sideSign = ((seq & 1u) != 0u) ? 1.0 : -1.0;
                    const double pan = sideSign * (0.45 + 0.55 * weyl) * grain.spread;
                    const double panAng = (pan + 1.0) * (kPi * 0.25);

                    g.active = true;
                    g.dying = false;
                    g.readPos = gStart;
                    g.phase = 0.0;
                    g.phaseInc = 1.0 / grainOutSamples;
                    g.shape = grain.shape;
                    g.dir = gDir;
                    g.panL = std::cos(panAng) * 1.4142135623730951;
                    g.panR = std::sin(panAng) * 1.4142135623730951;
                    g.panVis = pan;
                    g.coh = gCoh;
                    g.fadeOut = 1.0;
                    g.lastEnv = 0.0;
                    g.bornSeq = seq;

                    double hop = targetHop;
                    if (!grain.sync && grain.spray > 1.0e-4) {
                        const double j = (nextRand01() * 2.0 - 1.0) * (0.14 * grain.spray);
                        hop = std::max(32.0, hop * (1.0 + j));
                    }
                    head.freezeHopTimer += hop;
                } else {
                    head.freezeHopTimer = 8.0;
                }
            }
            head.freezeHopTimer -= 1.0;

            double accL = 0.0, accR = 0.0;
            double cohFwdL = 0.0, cohFwdR = 0.0;
            double cohRevL = 0.0, cohRevR = 0.0;
            double incohPowL = 0.0, incohPowR = 0.0;
            for (auto& g : head.grains) {
                if (!g.active)
                    continue;
                const double w = law::grainWindow(g.phase, g.shape) * g.fadeOut;
                g.lastEnv = w;
                if (w > 1.0e-6) {
                    const double pos = mirrorPos(g.readPos, fw.maxPos);
                    float gL = 0.0f, gR = 0.0f;
                    readMipStereo(slot, pos, mipLevel, gL, gR);
                    const double wL = w * g.panL;
                    const double wR = w * g.panR;
                    accL += wL * static_cast<double>(gL);
                    accR += wR * static_cast<double>(gR);
                    const double c = g.coh;
                    const double u2 = 1.0 - c * c;
                    if (g.dir >= 0.0) {
                        cohFwdL += wL * c;
                        cohFwdR += wR * c;
                    } else {
                        cohRevL += wL * c;
                        cohRevR += wR * c;
                    }
                    incohPowL += wL * wL * u2;
                    incohPowR += wR * wR * u2;
                }
                g.readPos += g.dir * step;
                g.phase += g.phaseInc;
                if (g.dying) {
                    g.fadeOut -= grainFadeStep;
                    if (g.fadeOut <= 0.0)
                        g.active = false;
                }
                if (g.phase >= 1.0)
                    g.active = false;
            }

            const double varL = cohFwdL * cohFwdL + cohRevL * cohRevL + incohPowL;
            const double varR = cohFwdR * cohFwdR + cohRevR * cohRevR + incohPowR;
            const double cloudAmp = std::sqrt(0.5 * (varL + varR));
            const double targetNorm = 1.0 / std::max(1.0, cloudAmp);
            head.freezeNorm += freezeNormCoef * (targetNorm - head.freezeNorm);

            accL *= head.freezeNorm;
            accR *= head.freezeNorm;
            outL = static_cast<float>(hba::dsp::softGuard(accL, 1.8, 3.0));
            outR = static_cast<float>(hba::dsp::softGuard(accR, 1.8, 3.0));
            head.cursor = spawnOrigin - winStart;
            return;
        }

        head.freezeInit = false;

        if (dir == StrataDir::scrub) {
            head.loopInit = false;
            head.jumpXfade = 1.0;
            const double targetPos = std::clamp(pos01, 0.0, 0.9999) * (totalLen - 2.0);
            double prevScrub = targetPos;
            if (!head.scrubInit) {
                head.scrubPos = targetPos;
                head.scrubInit = true;
            } else {
                prevScrub = head.scrubPos;
                head.scrubPos += scrubInertia * (targetPos - head.scrubPos);
            }
            const double readPos = std::clamp(head.scrubPos, 0.0, totalLen - 2.0);
            head.cursor = readPos - winStart;
            const double scrubStep = std::clamp(std::abs(readPos - prevScrub), 1.0, 8.0);
            const double scrubMip = scrubStep <= 1.0 ? 0.0
                                                     : std::clamp(std::log2(scrubStep), 0.0,
                                                                  static_cast<double>(PrintBuffer::kMipLevels - 1));
            readMipStereo(slot, readPos, scrubMip, outL, outR);
            return;
        }

        const double maxBufPos = std::max(1.0, totalLen - 2.0);
        const auto blendWindowJump = [&](float& sL, float& sR) noexcept HBA_NONBLOCKING {
            if (head.jumpXfade < 1.0) {
                float jL = 0.0f, jR = 0.0f;
                readMipStereo(slot, head.jumpFromPos, mipLevel, jL, jR);
                const double ang = head.jumpXfade * (kPi * 0.5);
                sL = static_cast<float>(std::sin(ang) * static_cast<double>(sL) +
                                        std::cos(ang) * static_cast<double>(jL));
                sR = static_cast<float>(std::sin(ang) * static_cast<double>(sR) +
                                        std::cos(ang) * static_cast<double>(jR));
                head.jumpFromPos = mirrorPos(head.jumpFromPos + step * head.jumpFromDir, maxBufPos);
                head.jumpXfade = std::min(1.0, head.jumpXfade + xfadeStep);
            }
        };

        if (dir == StrataDir::pingPong) {
            // Pitch-true absolute buffer reader: modulating strataPos/Span moves the loop window cleanly with a
            // non-retriggering 15 ms equal-power crossfade instead of Doppler pitch-warbling or zippering!
            head.scrubInit = false;
            const double lo = winStart;
            const double limit = std::max(4.0, winLen - 2.0);
            const double hi = lo + limit;
            if (!head.loopInit) {
                head.loopInit = true;
                head.absPos = lo;
                head.pingDir = 1.0;
                head.jumpXfade = 1.0;
            }
            const double prevDir = head.pingDir;
            const double nextPos = head.absPos + step * prevDir;
            const double naturalMargin = step * 2.0 + 2.0;
            const bool overtakeLow = (nextPos < lo) && (prevDir > 0.0 || nextPos < lo - naturalMargin);
            const bool overtakeHigh = (nextPos > hi) && (prevDir < 0.0 || nextPos > hi + naturalMargin);
            if (overtakeLow || overtakeHigh) {
                if (head.jumpXfade >= 1.0) {
                    head.jumpFromPos = std::clamp(nextPos, 0.0, maxBufPos);
                    head.jumpFromDir = prevDir;
                    head.jumpXfade = 0.0;
                    // Jump cleanly to the interior center of [lo, hi] for maximum runway from moving edges
                    head.absPos = lo + 0.5 * limit;
                    head.pingDir = overtakeLow ? 1.0 : -1.0;
                } else {
                    // Preserve in-flight crossfade at exact pitch-true step until fade finishes
                    head.absPos = mirrorPos(nextPos, maxBufPos);
                }
            } else if (nextPos >= hi) {
                head.absPos = std::max(lo, hi - (nextPos - hi));
                head.pingDir = -1.0;
            } else if (nextPos < lo) {
                head.absPos = std::min(hi, lo + (lo - nextPos));
                head.pingDir = 1.0;
            } else {
                head.absPos = nextPos;
            }
            const double local = std::clamp(head.absPos - lo, 0.0, limit);
            head.cursor = local;
            float sL = 0.0f, sR = 0.0f;
            readMipStereo(slot, head.absPos, mipLevel, sL, sR);
            blendWindowJump(sL, sR);
            outL = sL;
            outR = sR;
            return;
        }

        // Seamless pitch-true Forward / Reverse equal-power loop with effective period = winLen - effFade:
        head.scrubInit = false;
        const double fadeLen = std::min(winLen * 0.44, fadeSamples);
        const double loopPeriod = std::max(64.0, winLen - fadeLen);
        const double effFade = std::min(fadeLen, std::max(0.0, winLen - loopPeriod));
        const double lo = winStart;
        const double hi = lo + loopPeriod;
        const double dirSign = (dir == StrataDir::reverse) ? -1.0 : 1.0;
        if (!head.loopInit) {
            head.loopInit = true;
            head.absPos = (dir == StrataDir::reverse) ? std::max(lo, hi - step) : lo;
            head.jumpXfade = 1.0;
        }
        const double prevPos = head.absPos;
        const double nextPos = prevPos + dirSign * step;
        const double naturalMargin = step * 2.0 + 2.0;
        const bool naturalWrapFwd = (dir != StrataDir::reverse) && (nextPos >= hi && nextPos <= hi + naturalMargin);
        const bool naturalWrapRev = (dir == StrataDir::reverse) && (nextPos < lo && nextPos >= lo - naturalMargin);
        // Trigger Forward overtake right at lo + effFade (where loop-wrap blend gA == 1.0, gB == 0.0) so jumpFromPos
        // matches the previous sample continuously without stepping across the effFade tail!
        const bool fwdEdgeCatch =
            (dir != StrataDir::reverse) && (effFade > 4.0) && (prevPos >= lo + effFade) && (nextPos < lo + effFade);
        if (naturalWrapFwd) {
            head.absPos = lo + std::fmod(nextPos - lo, loopPeriod);
        } else if (naturalWrapRev) {
            head.absPos = hi - std::fmod(lo - nextPos, loopPeriod);
        } else if (fwdEdgeCatch || nextPos < lo || nextPos >= hi) {
            // Window edge overtook the playhead: trigger ONE clean 15 ms crossfade into the interior
            if (head.jumpXfade >= 1.0) {
                const double prevLocal = prevPos - lo;
                const bool wasInTail =
                    (dir != StrataDir::reverse) && (effFade > 4.0) && (prevLocal >= 0.0) && (prevLocal < effFade * 0.5);
                head.jumpFromPos =
                    std::clamp(wasInTail ? (lo + loopPeriod + std::max(0.0, prevLocal)) : nextPos, 0.0, maxBufPos);
                head.jumpFromDir = dirSign;
                head.jumpXfade = 0.0;
                const double midTarget = lo + std::clamp(0.5 * loopPeriod, effFade + 16.0, loopPeriod - 16.0);
                head.absPos = std::clamp(midTarget, lo, hi);
            } else {
                head.absPos = mirrorPos(nextPos, maxBufPos);
            }
        } else {
            head.absPos = nextPos;
        }

        const bool inWindow = (head.absPos >= lo && head.absPos <= hi);
        const double local = std::clamp(head.absPos - lo, 0.0, loopPeriod);
        head.cursor = local;
        float sL = 0.0f, sR = 0.0f;
        readMipStereo(slot, head.absPos, mipLevel, sL, sR);
        if (inWindow && effFade > 4.0 && local < effFade) {
            const double u = local / effFade;
            const double gA = std::sin(u * (kPi * 0.5));
            const double gB = std::cos(u * (kPi * 0.5));
            float wL = 0.0f, wR = 0.0f;
            readMipStereo(slot, lo + std::clamp(loopPeriod + local, 0.0, winLen - 1.0), mipLevel, wL, wR);
            sL = static_cast<float>(gA * static_cast<double>(sL) + gB * static_cast<double>(wL));
            sR = static_cast<float>(gA * static_cast<double>(sR) + gB * static_cast<double>(wR));
        }
        blendWindowJump(sL, sR);
        outL = sL;
        outR = sR;
    }

    void process(const Params& params, const Transport& transport, float* left, float* right,
                 int numSamples) noexcept HBA_NONBLOCKING {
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

        // A press on the pad plays only when the player turns Touch Play on: off, it moves the notes being played.
        const bool wantPadNote =
            (params.on(ParamId::padTouch) && params.on(ParamId::touchPlay)) || params.on(ParamId::padHold);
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

        const double bpm = std::isfinite(transport.bpm) ? std::clamp(transport.bpm, 20.0, 400.0) : 172.0;
        const double transportPpq = std::isfinite(transport.ppq) ? transport.ppq : 0.0;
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
        const bool grainSync = params.on(ParamId::grainSync);
        const auto playMode = static_cast<PlayMode>(std::clamp(params.choice(ParamId::playMode), 0, 2));
        const auto glideMode = static_cast<GlideMode>(std::clamp(params.choice(ParamId::glideMode), 0, 1));
        if (!strataDirInit || inSilentSleep) {
            if (!strataDirInit || strataDir != activeStrataDir) {
                if (strataDir == StrataDir::freeze) {
                    freezeDc[0].reset();
                    freezeDc[1].reset();
                }
            }
            activeStrataDir = strataDir;
            prevStrataDir = strataDir;
            strataDirXfade = 1.0;
            strataDirInit = true;
        } else if (strataDir != activeStrataDir) {
            prevStrataDir = activeStrataDir;
            activeStrataDir = strataDir;
            strataDirXfade = 0.0;
            dirFadeHead = strataHead;
            for (auto& pv : polyVoices)
                pv.dirFadeHead = pv.strataHead;
            if (activeStrataDir == StrataDir::freeze) {
                strataHead.freezeInit = false;
                for (auto& pv : polyVoices)
                    pv.strataHead.freezeInit = false;
                if (prevStrataDir != StrataDir::freeze) {
                    freezeDc[0].reset();
                    freezeDc[1].reset();
                }
            }
        }
        if (filt1Mode != prevFilt1Mode) {
            first.resetMode(filt1Mode);
            for (auto& pv : polyVoices)
                pv.filter.resetMode(filt1Mode);
            prevFilt1Mode = filt1Mode;
            filtCoefsValid = false;
        }
        if (filt2Mode != prevFilt2Mode) {
            resetFilt2State(filt2Mode);
            prevFilt2Mode = filt2Mode;
            filtCoefsValid = false;
        }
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
                pv.channel = 0;
                pv.vel = 0.92;
                pv.gate = true;
                pv.sustained = false;
                pv.ampEnv.trigger();
                pv.age = ++voiceAgeCounter;
                if (pv.ampEnv.level() < 0.02) {
                    pv.smNote.reset();
                    pv.smBend.reset();
                    pv.smPressure.reset();
                    pv.smSlide.reset();
                }
            }
        } else if (isPoly4 && !wantPadNote && noteCount == 0 && !sustainDown) {
            dronePolyActive = false;
            for (auto& pv : polyVoices) {
                if (pv.gate && !pedalHolds(pv.channel)) {
                    pv.gate = false;
                    pv.ampEnv.release();
                }
            }
        }

        if (driveType != activeDriveType) {
            if (law::isSpiceDrive(activeDriveType))
                prevSpiceDrive = spiceDrive;
            if (law::isSpiceDrive(driveType)) {
                spiceDrive[0].reset();
                spiceDrive[1].reset();
            }
            if (driveType == DriveType::rateFollow) {
                rateHold = {0.0, 0.0};
                ratePhase = 1.0;
            }
            prevDriveType = activeDriveType;
            activeDriveType = driveType;
            shaperXfade = 0.0;
        }

        const double targetCeiling = hba::dsp::dbToGain(static_cast<double>(params[ParamId::ceiling]));
        const double targetLimit = params.on(ParamId::limit) ? 1.0 : 0.0;

        float blockSubPk = 0.0f;
        double rmsSum = 0.0;
        double minLimGain = 1.0;

        const auto* currentPrint = prints.current().get();
        const bool hasValidPrint = currentPrint != nullptr && currentPrint->valid();
        const ModConfigs baseModCfgs = modConfigs(params);
        bool anyModOn = false;
        for (const auto& cfg : baseModCfgs)
            anyModOn = anyModOn || cfg.on;

        bool fastSleep = inSilentSleep && !hasModFeedback && !gate && !ampEnv.active() && ampEnv.level() <= 1.0e-6;
        if (fastSleep && isPoly4) {
            for (const auto& pv : polyVoices) {
                if (pv.gate || pv.ampEnv.active() || pv.ampEnv.level() > 1.0e-6) {
                    fastSleep = false;
                    break;
                }
            }
        }
        int startSample = 0;
        if (fastSleep && numSamples > 1) {
            for (int i = 0; i < numSamples; ++i) {
                left[i] = 0.0f;
                right[i] = 0.0f;
            }
            const auto skip = static_cast<std::uint64_t>(numSamples - 1);
            if (!transport.playing)
                freePpq += quartersPerSample * static_cast<double>(skip);
            freeSamples += skip;
            noteSamples += skip;
            sampleIndex += skip;
            startSample = numSamples - 1;
        }

        for (int n = startSample; n < numSamples; ++n) {
            const bool lastSample = (n == numSamples - 1);
            const double ppq = transport.playing ? transportPpq + quartersPerSample * n : freePpq;
            if (!transport.playing)
                freePpq += quartersPerSample;
            else
                freePpq = ppq + quartersPerSample;
            const double freeSec = static_cast<double>(freeSamples) / sampleRate;
            const double noteSec = static_cast<double>(noteSamples) / sampleRate;
            const double notePpq = static_cast<double>(noteSamples) * quartersPerSample;
            if (!gate && releasePpq < 0.0 && ampEnv.releasing())
                releasePpq = notePpq;
            ++freeSamples;
            ++noteSamples;

            // --- Two-pass unified modulation matrix evaluation (supports Mod->Mod & Mod->Motion!) ---
            double leadPressure = voicePressureTarget(activeNote, activeChannel);
            double leadSlide = voiceSlideTarget(activeChannel);
            bool memberPlaying = false;
            if (isPoly4) {
                std::uint64_t bestHeldAge = 0;
                std::uint64_t bestAnyAge = 0;
                const PolyVoice* bestHeld = nullptr;
                const PolyVoice* bestAny = nullptr;
                for (const auto& pv : polyVoices) {
                    if (pv.ampEnv.level() <= 1.0e-6 && !pv.gate)
                        continue;
                    memberPlaying |= pv.channel > 0;
                    if (pv.gate && pv.age >= bestHeldAge) {
                        bestHeldAge = pv.age;
                        bestHeld = &pv;
                    }
                    if (pv.age >= bestAnyAge) {
                        bestAnyAge = pv.age;
                        bestAny = &pv;
                    }
                }
                const PolyVoice* lead = bestHeld != nullptr ? bestHeld : bestAny;
                if (lead != nullptr) {
                    leadPressure = voicePressureTarget(lead->midiNote, lead->channel);
                    leadSlide = voiceSlideTarget(lead->channel);
                }
            }
            ModSourceValues src{};
            src[static_cast<std::size_t>(ModSource::velocity)] = rawVelocity;
            src[static_cast<std::size_t>(ModSource::note)] = noteSourceValue(activeNote + octSt);
            src[static_cast<std::size_t>(ModSource::wheel)] = modWheel;
            src[static_cast<std::size_t>(ModSource::pressure)] = leadPressure;
            src[static_cast<std::size_t>(ModSource::slide)] = leadSlide;
            src[static_cast<std::size_t>(ModSource::random)] = noteRandom;
            for (int k = 0; k < kMacroCount; ++k)
                src[static_cast<std::size_t>(macroSource(k))] = static_cast<double>(params[macroParam(k)]);
            for (int m = 0; m < kModCount; ++m)
                src[static_cast<std::size_t>(modulatorSource(m))] = prevModSends[static_cast<std::size_t>(m)];

            // Pass 1: apply sources (including 1-sample-delayed modulators) to modulator timing/depth/motion
            std::array<double, kModDestCount> pass1Sums{};
            if (activeSlotCount > 0 && (anyModOn || lastSample))
                evalActiveRoutes(src, pass1Sums);
            const auto destVal1 = [&](ParamId id) noexcept -> double {
                const auto d = modDestFor(id);
                if (!d)
                    return static_cast<double>(params[id]);
                return applyModulation(modDestInfo(*d), static_cast<double>(params[id]),
                                       pass1Sums[static_cast<std::size_t>(*d)]);
            };

            ModConfigs liveCfgs = baseModCfgs;
            const hba::dsp::LaneClock clk{ppq, notePpq, freeSec, noteSec, releasePpq, noteCounter};
            std::array<float, kModCount> modSends{};
            std::array<float, kModCount> modPhases{};
            if (anyModOn || lastSample) {
                const double liveMotion = destVal1(ParamId::motion);
                for (int m = 0; m < kModCount; ++m) {
                    auto& cfg = liveCfgs[static_cast<std::size_t>(m)];
                    if (!cfg.on && !lastSample)
                        continue;
                    cfg.phaseDeg = hba::dsp::frac(destVal1(modParam(m, ModField::phase)) / 360.0) * 360.0;
                    cfg.depth = destVal1(modParam(m, ModField::depth));
                    cfg.hz = destVal1(modParam(m, ModField::hz));
                    cfg.sustain = destVal1(modParam(m, ModField::sustain));
                    cfg.speed = destVal1(modParam(m, ModField::speed));
                    cfg.swing = destVal1(modParam(m, ModField::swing));
                }
                for (int m = 0; m < kModCount; ++m) {
                    const auto mi = static_cast<std::size_t>(m);
                    const double send =
                        liveCfgs[mi].on ? hba::dsp::evaluateLaneSend(liveCfgs, modCurves, m, clk, liveMotion) : 0.0;
                    src[static_cast<std::size_t>(modulatorSource(m))] = send;
                    prevModSends[mi] = send;
                    modSends[mi] = static_cast<float>(send);
                    if (lastSample)
                        modPhases[mi] = static_cast<float>(hba::dsp::resolveLanePhase(liveCfgs, m, clk));
                }
            } else {
                for (auto& z : prevModSends)
                    z = 0.0;
            }

            // Pass 2: full matrix sums with all 6 modulators + expression + 8 macros
            std::array<float, kModSlotCount> routeSends{};
            std::array<double, kModDestCount> sums{};
            if (activeSlotCount > 0)
                evalActiveRoutes(src, sums, lastSample ? &routeSends : nullptr);
            // Pull member sends out of the common rack before clamping. Re-evaluate each
            // response curve (including via) for the actual finger, even when the lead is silent.
            const bool independent = memberPlaying && voiceSlotCount > 0;
            const bool splitFilter = independent && fingerFilter;
            if (independent) {
                for (int j = 0; j < voiceSlotCount; ++j) {
                    const auto& route = modRoutes[static_cast<std::size_t>(voiceSlots[static_cast<std::size_t>(j)])];
                    sums[static_cast<std::size_t>(route.dest)] -= routeSend(route, src);
                }
            }
            const auto eff = [&](ParamId id) noexcept -> double {
                const auto d = modDestFor(id);
                if (!d)
                    return static_cast<double>(params[id]);
                return applyModulation(modDestInfo(*d), static_cast<double>(params[id]),
                                       sums[static_cast<std::size_t>(*d)]);
            };

            // Amp ADSR & glide times (cached onePoleCoef: zero std::exp in steady state!)
            const double glideSec = eff(ParamId::glide) * 0.001;
            if (glideSec != lastGlideSec) {
                lastGlideSec = glideSec;
                cachedGlideCoef = glideSec > 1.0e-4 ? hba::dsp::onePoleCoef(glideSec, 1.0 / sampleRate) : 1.0;
            }
            const double atkSec = std::max(0.0005, eff(ParamId::attack) * 0.001);
            if (atkSec != lastAtkSec) {
                lastAtkSec = atkSec;
                cachedAtkCoef = hba::dsp::onePoleCoef(atkSec, 1.0 / sampleRate);
            }
            const double decSec = std::max(0.005, eff(ParamId::decay) * 0.001);
            if (decSec != lastDecSec) {
                lastDecSec = decSec;
                cachedDecCoef = hba::dsp::onePoleCoef(decSec, 1.0 / sampleRate);
            }
            const double relSec = std::max(0.005, eff(ParamId::release) * 0.001);
            if (relSec != lastRelSec) {
                lastRelSec = relSec;
                cachedRelCoef = hba::dsp::onePoleCoef(relSec, 1.0 / sampleRate);
            }
            const double glideCoef = cachedGlideCoef;
            const double atkCoef = cachedAtkCoef;
            const double decCoef = cachedDecCoef;
            const double susLvl = std::clamp(eff(ParamId::sustain), 0.0, 1.0);
            const double relCoef = cachedRelCoef;
            const double velAmt = std::clamp(eff(ParamId::ampVelocity), 0.0, 1.0);
            const double velocityGain = (1.0 - velAmt) + velAmt * rawVelocity;

            // The decay's rate carries on through the sustain stage.
            const hba::dsp::AdsrRates ampRates{atkCoef, decCoef, decCoef, relCoef};
            const double monoEnvVal = ampEnv.tick(ampRates, susLvl);

            double polyMaxEnv = 0.0;
            double polyEnvSqSum = 0.0;
            int polyActiveCount = 0;
            double lowestPolyMidi = static_cast<double>(activeNote + octSt);
            double lowestPolyBend = 0.0;
            double lowestPolyVel = velocityGain;
            if (isPoly4) {
                bool foundHeld = false;
                bool foundAny = false;
                double lowestHeldMidi = 1.0e9, lowestHeldBend = 0.0, lowestHeldVel = velocityGain;
                double lowestAnyMidi = 1.0e9, lowestAnyBend = 0.0, lowestAnyVel = velocityGain;
                for (int pi = 0; pi < kMaxPolyVoices; ++pi) {
                    auto& pv = polyVoices[static_cast<std::size_t>(pi)];
                    const double pvEnv = pv.ampEnv.tick(ampRates, susLvl);
                    if (pvEnv > 1.0e-6) {
                        const double pMidi = pv.smNote.step(static_cast<double>(pv.midiNote + octSt), glideCoef);
                        const double pBend = pv.smBend.step(
                            pv.channel > 0 ? memberExpr[static_cast<std::size_t>(pv.channel)].bend : 0.0, controlCoef);
                        (void)pv.smPressure.step(voicePressureTarget(pv.midiNote, pv.channel), controlCoef);
                        (void)pv.smSlide.step(voiceSlideTarget(pv.channel), controlCoef);
                        polyMaxEnv = std::max(polyMaxEnv, pvEnv);
                        polyEnvSqSum += pvEnv * pvEnv;
                        if (pvEnv > 1.0e-3)
                            ++polyActiveCount;
                        const double pvVel = (1.0 - velAmt) + velAmt * pv.vel;
                        if (pv.gate && (!foundHeld || pMidi < lowestHeldMidi)) {
                            foundHeld = true;
                            lowestHeldMidi = pMidi;
                            lowestHeldBend = pBend;
                            lowestHeldVel = pvVel;
                        }
                        if (!foundAny || pMidi < lowestAnyMidi) {
                            foundAny = true;
                            lowestAnyMidi = pMidi;
                            lowestAnyBend = pBend;
                            lowestAnyVel = pvVel;
                        }
                    }
                }
                if (foundHeld) {
                    lowestPolyMidi = lowestHeldMidi;
                    lowestPolyBend = lowestHeldBend;
                    lowestPolyVel = lowestHeldVel;
                } else if (foundAny) {
                    lowestPolyMidi = lowestAnyMidi;
                    lowestPolyBend = lowestAnyBend;
                    lowestPolyVel = lowestAnyVel;
                }
            }
            const double effectiveAmpEnv = isPoly4 ? polyMaxEnv : monoEnvVal;
            const int activeVoicesNow = isPoly4 ? polyActiveCount : (monoEnvVal > 1.0e-4 ? 1 : 0);

            if (effectiveAmpEnv > 1.0e-6) {
                inSilentSleep = false;
                tailSilentSamples = 0;
                tailTotalSamples = 0;
                tailGate = 1.0;
            } else if (!inSilentSleep) {
                const int minQuietSamples = limiter.latency() + decimatorLatency + 1024;
                const int maxTailSamples = static_cast<int>(sampleRate * 4.0);
                if (tailSilentSamples >= minQuietSamples || tailTotalSamples >= maxTailSamples ||
                    tailGate < kTailGateFloor) {
                    if (tailTotalSamples >= maxTailSamples || tailGate < kTailGateFloor)
                        resetRackState();
                    inSilentSleep = true;
                    tailGate = 1.0;
                }
            }

            if (effectiveAmpEnv <= 1.0e-6 && inSilentSleep) {
                ++sampleIndex;
                left[n] = 0.0f;
                right[n] = 0.0f;
                if (lastSample) {
                    const double restMidi =
                        (isPoly4 ? lowestPolyMidi : static_cast<double>(activeNote + octSt)) + pitchBendSt;
                    const double restHz = std::clamp(hba::dsp::midiToHz(restMidi), 18.0, 4200.0);
                    const int restNote = std::clamp(static_cast<int>(std::lround(restMidi)), 0, 127);
                    const double rF1Key = std::clamp(eff(ParamId::filt1Keytrack), 0.0, 1.0);
                    const double rF1 =
                        law::filt1EffectiveHz(std::clamp(eff(ParamId::filt1Hz), 24.0, 18000.0), rF1Key, restMidi);
                    const double rGrainLen = std::clamp(eff(ParamId::grainLen), law::kGrainMinMs, law::kGrainMaxMs);
                    const double rGrainOverlap = std::clamp(eff(ParamId::grainOverlap), 0.25, 8.0);
                    const double rGrainStretch = std::clamp(eff(ParamId::grainStretch), -2.0, 2.0);
                    const double rGrainShape = std::clamp(eff(ParamId::grainShape), 0.0, 1.0);
                    const double rGrainSpray = std::clamp(eff(ParamId::grainSpray), 0.0, 1.0);
                    const double rGrainReverse = std::clamp(eff(ParamId::grainReverse), 0.0, 1.0);
                    const double rGrainSpread = std::clamp(eff(ParamId::grainSpread), 0.0, 1.0);
                    const GrainParams restGrain{law::grainDurationSec(rGrainLen, grainSync, bpm),
                                                rGrainOverlap,
                                                rGrainStretch,
                                                rGrainShape,
                                                rGrainSpray,
                                                rGrainReverse,
                                                rGrainSpread,
                                                grainSync};
                    publishTelemetry(
                        params, liveCfgs, clk, src, modSends, modPhases, routeSends, sums, rF1,
                        std::clamp(eff(ParamId::filt1Res), 0.0, 0.96), rF1Key,
                        std::clamp(eff(ParamId::drive), 0.0, 1.0), std::clamp(eff(ParamId::asym), -1.0, 1.0),
                        std::clamp(eff(ParamId::tone), 0.0, 1.0), std::clamp(eff(ParamId::filt2Hz), 55.0, 16000.0),
                        std::clamp(eff(ParamId::filt2Res), 0.0, 0.95),
                        hasValidPrint ? std::clamp(eff(ParamId::genMix), 0.0, 1.0) : 0.0,
                        std::clamp(eff(ParamId::strataPos), 0.0, 1.0), std::clamp(eff(ParamId::strataSpan), 0.05, 1.0),
                        std::clamp(eff(ParamId::strataPitch), -24.0, 24.0),
                        std::clamp(eff(ParamId::strataFine), -100.0, 100.0),
                        std::clamp(eff(ParamId::strataFade), 2.0, 80.0),
                        std::clamp(eff(ParamId::strataSplit), 140.0, 2400.0),
                        std::clamp(eff(ParamId::postDrive), 0.0, 1.0), std::clamp(eff(ParamId::postTone), -1.0, 1.0),
                        std::clamp(eff(ParamId::disperse), 0.0, 1.0), std::clamp(eff(ParamId::density), 0.0, 1.0),
                        std::clamp(eff(ParamId::width), 0.0, 1.0), std::clamp(eff(ParamId::unison), 0.0, 1.0),
                        std::clamp(eff(ParamId::detune), 0.0, 80.0), std::clamp(eff(ParamId::subLevel), 0.0, 1.0),
                        std::clamp(eff(ParamId::subWarmth), 0.0, 1.0), std::clamp(eff(ParamId::subSplit), 55.0, 220.0),
                        eff(ParamId::subPhase), rGrainLen, restGrain, strataDir, currentPrint, 0, false, wantPadNote,
                        restNote, restHz, bpm, 0.0f, 0.0f, 1.0f);
                }
                continue;
            }

            // XY Performance World offsets (centered at 0.5 -> zero offset!)
            const double px = smPadX.step(static_cast<double>(params[ParamId::padX]), controlCoef);
            const double py = smPadY.step(static_cast<double>(params[ParamId::padY]), controlCoef);
            const double dx = (px - 0.5) * 2.0;
            const double dy = (py - 0.5) * 2.0;

            double padFilt1Oct = 0.0, padFilt2Oct = 0.0, padDrive = 0.0, padRes1 = 0.0, padRes2 = 0.0;
            double padTone = 0.0, padDetune = 0.0, padWidth = 0.0, padDisperse = 0.0, padDensity = 0.0;
            double padSubWarm = 0.0, padSubPhase = 0.0, padGenMix = 0.0, padStrataPos = 0.0, padStrataSpan = 0.0;
            double padGrainLenOct = 0.0;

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
                if (strataDir == StrataDir::freeze)
                    padGrainLenOct = -dy * 1.4;
                else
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

            // Pitch & base frequency (smooth lowest-note Poly 4 sub tracking & velocity too!)
            const double monoMemberBend =
                activeChannel > 0 ? memberExpr[static_cast<std::size_t>(activeChannel)].bend : 0.0;
            const double targetSubMidi = isPoly4 ? (lowestPolyMidi + lowestPolyBend)
                                                 : (static_cast<double>(activeNote + octSt) + monoMemberBend);
            const double sNote = smNoteMidi.step(targetSubMidi, isPoly4 ? std::min(glideCoef, controlCoef) : glideCoef);
            const double sSubVel = smSubVel.step(lowestPolyVel, controlCoef);
            const double sBend = smBend.step(pitchBendSt, controlCoef);
            const double totalMidi = sNote + sBend;
            const double baseHz = std::clamp(hba::dsp::midiToHz(totalMidi), 18.0, 4200.0);
            const int soundingNote = std::clamp(static_cast<int>(std::lround(targetSubMidi)), 0, 127);

            // Effective targets combining matrix + XY pad
            const double tF1Key = std::clamp(eff(ParamId::filt1Keytrack), 0.0, 1.0);
            const double tF1Base =
                std::clamp(padFilt1Oct != 0.0 ? eff(ParamId::filt1Hz) * std::exp2(padFilt1Oct) : eff(ParamId::filt1Hz),
                           24.0, 18000.0);
            const double tF2 =
                std::clamp(padFilt2Oct != 0.0 ? eff(ParamId::filt2Hz) * std::exp2(padFilt2Oct) : eff(ParamId::filt2Hz),
                           55.0, 16000.0);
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
            const double tGrainLen = std::clamp(
                padGrainLenOct != 0.0 ? eff(ParamId::grainLen) * std::exp2(padGrainLenOct) : eff(ParamId::grainLen),
                law::kGrainMinMs, law::kGrainMaxMs);
            const double tGrainOverlap = std::clamp(eff(ParamId::grainOverlap), 0.25, 8.0);
            const double tGrainStretch = std::clamp(eff(ParamId::grainStretch), -2.0, 2.0);
            const double tGrainShape = std::clamp(eff(ParamId::grainShape), 0.0, 1.0);
            const double tGrainSpray = std::clamp(eff(ParamId::grainSpray), 0.0, 1.0);
            const double tGrainReverse = std::clamp(eff(ParamId::grainReverse), 0.0, 1.0);
            const double tGrainSpread = std::clamp(eff(ParamId::grainSpread), 0.0, 1.0);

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
            const double sGrainLen = smGrainLen.step(tGrainLen, controlCoef);
            const double sGrainOverlap = smGrainOverlap.step(tGrainOverlap, controlCoef);
            const double sGrainStretch = smGrainStretch.step(tGrainStretch, controlCoef);
            const double sGrainShape = smGrainShape.step(tGrainShape, controlCoef);
            const double sGrainSpray = smGrainSpray.step(tGrainSpray, controlCoef);
            const double sGrainReverse = smGrainReverse.step(tGrainReverse, controlCoef);
            const double sGrainSpread = smGrainSpread.step(tGrainSpread, controlCoef);
            const GrainParams grainParams{law::grainDurationSec(sGrainLen, grainSync, bpm),
                                          sGrainOverlap,
                                          sGrainStretch,
                                          sGrainShape,
                                          sGrainSpray,
                                          sGrainReverse,
                                          sGrainSpread,
                                          grainSync};

            // Vector-smoothed Sub Phase (zero 360->0 wrap click)
            const double subPhaseRad = hba::dsp::frac(rawSubPhase / 360.0) * kTwoPi;
            const double scSub = smSubCos.step(std::cos(subPhaseRad), controlCoef);
            const double ssSub = smSubSin.step(std::sin(subPhaseRad), controlCoef);
            const double subNorm = std::hypot(scSub, ssSub);
            const double cSub = subNorm > 1.0e-5 ? (scSub / subNorm) : 1.0;
            const double sSub = subNorm > 1.0e-5 ? (ssSub / subNorm) : 0.0;

            if (!filtCoefsValid || (sampleIndex & 3u) == 0u) {
                filtCoefsValid = true;
                first.tune(filt1Mode, sF1, sF1Res, osRate);
                const double stereoOff = law::filt2StereoFactor(sWidth);
                const double f2L = std::clamp(sF2 / stereoOff, 40.0, 0.44 * osRate);
                const double f2R = std::clamp(sF2 * stereoOff, 40.0, 0.44 * osRate);
                if (filt2Mode == Filt2Mode::phaser) {
                    f2Phaser[0].setFreq(f2L, osRate);
                    f2Phaser[1].setFreq(f2R, osRate);
                } else if (filt2Mode == Filt2Mode::peak) {
                    const double qPk = 1.2 + 6.5 * sF2Res;
                    cF2L = hba::dsp::SvfCoefs::make(f2L, qPk, osRate);
                    cF2R = hba::dsp::SvfCoefs::make(f2R, qPk, osRate);
                } else {
                    const double q2 = law::filt2Q(sF2Res);
                    cF2L = hba::dsp::SvfCoefs::make(f2L, q2, osRate);
                    cF2R = hba::dsp::SvfCoefs::make(f2R, q2, osRate);
                    if (filt2Mode == Filt2Mode::dualNotch) {
                        const double q2Hi = 0.9 + sF2Res * 9.0;
                        cF2HiL = hba::dsp::SvfCoefs::make(std::clamp(sF2 * 1.52, 80.0, 0.44 * osRate), q2Hi, osRate);
                        cF2HiR = hba::dsp::SvfCoefs::make(std::clamp(sF2 * 1.78, 80.0, 0.44 * osRate), q2Hi, osRate);
                    }
                }
                cSubSplit = hba::dsp::butterworth(sSubSplit, sampleRate);
                if (hasValidPrint && sGenMix > 1.0e-5 && strataRoute == StrataRoute::parallel &&
                    strataBlend != StrataBlend::full) {
                    cStrataSplit = hba::dsp::butterworth(sStrataSplit, sampleRate);
                }
            }
            // Update Disperse coefficients immediately on engage (never stale on 3 of 4 samples) and reset when
            // bypassed
            if (sDisperse > 1.0e-5) {
                if (!disperseActive || (sampleIndex & 3u) == 0u) {
                    const double dispBase = law::disperseBaseHz(sF1);
                    const double dispQ = law::disperseStageQ(sDisperse);
                    for (int s = 0; s < kDisperseStages; ++s) {
                        const auto su = static_cast<std::size_t>(s);
                        cDisperse[0][su] = hba::dsp::SvfCoefs::make(
                            law::disperseStageHz(dispBase, s, false, sWidth, sDisperse, sampleRate), dispQ, sampleRate);
                        cDisperse[1][su] = hba::dsp::SvfCoefs::make(
                            law::disperseStageHz(dispBase, s, true, sWidth, sDisperse, sampleRate), dispQ, sampleRate);
                    }
                }
                disperseActive = true;
            } else if (disperseActive) {
                for (std::size_t ci = 0; ci < 2u; ++ci)
                    for (auto& ap : disperseAp[ci])
                        ap.reset();
                disperseActive = false;
            }
            ++sampleIndex;

            // 1. Clean Phase-Locked Mono Sub + Small-Speaker Harmonic Translation (Chebyshev harmonics)
            const double masterInc = baseHz / sampleRate;
            const double subTheta = kTwoPi * masterPhase;
            const double subFund = std::sin(subTheta);
            double subPre = subFund;
            if (sSubWarm > 1.0e-6) {
                const double subCos = std::cos(subTheta);
                const double sin2 = 2.0 * subFund * subCos;
                const double sin3 = subFund * (3.0 - 4.0 * subFund * subFund);
                const double warmRaw = 0.34 * sin2 + 0.14 * sin3;
                subWarmthLpState += subWarmthCoef * (warmRaw - subWarmthLpState);
                subPre = (subFund + sSubWarm * subWarmthLpState) * (1.0 / (1.0 + 0.25 * sSubWarm));
            } else {
                subWarmthLpState *= (1.0 - subWarmthCoef);
            }
            const double subClean = subRotator.processCosSin(subPre, cSub, sSub) * sSubLvl * 0.45;
            masterPhase = hba::dsp::frac(masterPhase + masterInc);

            std::array<double, kMaxPolyVoices> polyExprGain{1.0, 1.0, 1.0, 1.0};
            std::array<double, kMaxPolyVoices> polyToneVal{sTone, sTone, sTone, sTone};
            std::array<double, kMaxPolyVoices> cutoff{}, resonance{}, spread{}, push{}, positions{};
            positions.fill(sStrataPos);
            if (independent) {
                auto local = src;
                for (std::size_t idx = 0; idx < polyVoices.size(); ++idx) {
                    auto& v = polyVoices[idx];
                    if (v.ampEnv.level() <= 1.e-6)
                        continue;
                    local[static_cast<std::size_t>(ModSource::pressure)] = v.smPressure.value();
                    local[static_cast<std::size_t>(ModSource::slide)] = v.smSlide.value();
                    auto localSums = sums;
                    for (int j = 0; j < voiceSlotCount; ++j) {
                        const auto& route =
                            modRoutes[static_cast<std::size_t>(voiceSlots[static_cast<std::size_t>(j)])];
                        localSums[static_cast<std::size_t>(route.dest)] += routeSend(route, local);
                    }
                    const auto moved = [&](ParamId id) noexcept {
                        const auto d = *modDestFor(id);
                        return applyModulation(modDestInfo(d), static_cast<double>(params[id]),
                                               localSums[static_cast<std::size_t>(d)]);
                    };
                    const auto delta = [&](ParamId id) noexcept { return moved(id) - eff(id); };
                    polyExprGain[idx] = hba::dsp::dbToGain(delta(ParamId::outputGain));
                    polyToneVal[idx] = std::clamp(sTone + delta(ParamId::tone), 0.0, 1.0);
                    positions[idx] = std::clamp(sStrataPos + delta(ParamId::strataPos), 0.0, 1.0);
                    push[idx] = delta(ParamId::drive);
                    spread[idx] = std::clamp(sDetune + delta(ParamId::detune), 0.0, 80.0);
                    if (splitFilter) {
                        resonance[idx] = std::clamp(sF1Res + delta(ParamId::filt1Res), 0.0, 0.96);
                        cutoff[idx] = std::clamp(sF1 * moved(ParamId::filt1Hz) / eff(ParamId::filt1Hz), 24.0, 18000.0);
                        if (!v.tuned || (sampleIndex & 3u) == 0u) {
                            v.filter.tune(filt1Mode, cutoff[idx], resonance[idx], osRate);
                            v.tuned = true;
                        }
                    }
                }
            } else if (isPoly4 && hasPolyExprRoutes) {
                constexpr auto kOutDest = *modDestFor(ParamId::outputGain);
                constexpr auto kToneDest = *modDestFor(ParamId::tone);
                const auto& outInfo = modDestInfo(kOutDest);
                const auto& toneInfo = modDestInfo(kToneDest);
                double sharedOutMod = 0.0;
                double sharedToneMod = 0.0;
                for (int ai = 0; ai < activeSlotCount; ++ai) {
                    const auto& r = modRoutes[static_cast<std::size_t>(activeSlots[static_cast<std::size_t>(ai)])];
                    const bool usesPolySrc = (r.source == ModSource::pressure || r.source == ModSource::slide ||
                                              r.via == ModSource::pressure || r.via == ModSource::slide);
                    if (!usesPolySrc)
                        continue;
                    if (r.dest == kOutDest)
                        sharedOutMod += routeSend(r, src);
                    else if (r.dest == kToneDest)
                        sharedToneMod += routeSend(r, src);
                }
                const double baseOutDb =
                    std::clamp(applyModulation(outInfo, static_cast<double>(params[ParamId::outputGain]),
                                               sums[static_cast<std::size_t>(kOutDest)]),
                               -18.0, 6.0);
                ModSourceValues pvSrc = src;
                for (int pi = 0; pi < kMaxPolyVoices; ++pi) {
                    const auto& pv = polyVoices[static_cast<std::size_t>(pi)];
                    if (pv.ampEnv.level() <= 1.0e-6)
                        continue;
                    pvSrc[static_cast<std::size_t>(ModSource::pressure)] = pv.smPressure.value();
                    pvSrc[static_cast<std::size_t>(ModSource::slide)] = pv.smSlide.value();
                    double vOutMod = 0.0;
                    double vToneMod = 0.0;
                    for (int ai = 0; ai < activeSlotCount; ++ai) {
                        const auto& r = modRoutes[static_cast<std::size_t>(activeSlots[static_cast<std::size_t>(ai)])];
                        const bool usesPolySrc = (r.source == ModSource::pressure || r.source == ModSource::slide ||
                                                  r.via == ModSource::pressure || r.via == ModSource::slide);
                        if (!usesPolySrc)
                            continue;
                        if (r.dest == kOutDest)
                            vOutMod += routeSend(r, pvSrc);
                        else if (r.dest == kToneDest)
                            vToneMod += routeSend(r, pvSrc);
                    }
                    const double vOutDb =
                        std::clamp(applyModulation(outInfo, static_cast<double>(params[ParamId::outputGain]),
                                                   sums[static_cast<std::size_t>(kOutDest)] - sharedOutMod + vOutMod),
                                   -18.0, 6.0);
                    polyExprGain[static_cast<std::size_t>(pi)] = hba::dsp::dbToGain(vOutDb - baseOutDb);
                    const double vTone = std::clamp(
                        applyModulation(toneInfo, static_cast<double>(params[ParamId::tone]),
                                        sums[static_cast<std::size_t>(kToneDest)] - sharedToneMod + vToneMod) +
                            padTone,
                        0.0, 1.0);
                    polyToneVal[static_cast<std::size_t>(pi)] = vTone;
                }
            }

            // 2. Read Gen 2 Strata (Full Poly 4 per-voice OR Mono, Mipmapped & Click-Free!)
            double strataRawL = 0.0, strataRawR = 0.0;
            const double polyNorm = isPoly4 ? (1.0 / std::sqrt(std::max(1.0, polyEnvSqSum))) : 1.0;
            const double pitchStTotal = sStrataPitch + sStrataFine * 0.01;
            if (hasValidPrint && sGenMix > 1.0e-5) {
                const auto& slot = *currentPrint;
                const bool fadingDir = strataDirXfade < 1.0;
                if ((activeStrataDir == StrataDir::scrub || (fadingDir && prevStrataDir == StrataDir::scrub)) &&
                    sStrataFade != scrubFadeMs) {
                    scrubFadeMs = sStrataFade;
                    scrubCoef =
                        hba::dsp::onePoleCoef(std::clamp(sStrataFade * 0.001 * 1.4, 0.004, 0.12), 1.0 / sampleRate);
                }
                double strataCurL = 0.0, strataCurR = 0.0;
                double strataPrevL = 0.0, strataPrevR = 0.0;
                const auto readVoiceStrata = [&](StrataHead& curH, StrataHead& oldH, StrataHead& dirH, double vMidi,
                                                 double vGain, double position) {
                    const double trackOffset = strataKeytrack ? (vMidi - static_cast<double>(slot.rootMidiNote)) : 0.0;
                    const double pitchRatio = std::exp2((trackOffset + pitchStTotal) / 12.0);
                    float curL = 0.0f, curR = 0.0f;
                    readStrataSlot(slot, curH, pitchRatio, position, sStrataSpan, activeStrataDir, sStrataFade,
                                   scrubCoef, grainParams, curL, curR);
                    double l = static_cast<double>(curL);
                    double r = static_cast<double>(curR);
                    if (printXfade < 1.0 && prints.previous() != nullptr && prints.previous()->valid()) {
                        const auto& oldSlot = *prints.previous();
                        const double oldOff =
                            strataKeytrack ? (vMidi - static_cast<double>(oldSlot.rootMidiNote)) : 0.0;
                        const double oldRatio = std::exp2((oldOff + pitchStTotal) / 12.0);
                        float oldL = 0.0f, oldR = 0.0f;
                        readStrataSlot(oldSlot, oldH, oldRatio, position, sStrataSpan, activeStrataDir, sStrataFade,
                                       scrubCoef, grainParams, oldL, oldR);
                        const double ang = printXfade * (kPi * 0.5);
                        l = std::sin(ang) * l + std::cos(ang) * static_cast<double>(oldL);
                        r = std::sin(ang) * r + std::cos(ang) * static_cast<double>(oldR);
                    }
                    strataCurL += l * vGain;
                    strataCurR += r * vGain;
                    if (fadingDir) {
                        float prevL = 0.0f, prevR = 0.0f;
                        readStrataSlot(slot, dirH, pitchRatio, position, sStrataSpan, prevStrataDir, sStrataFade,
                                       scrubCoef, grainParams, prevL, prevR);
                        strataPrevL += static_cast<double>(prevL) * vGain;
                        strataPrevR += static_cast<double>(prevR) * vGain;
                    }
                };

                if (!isPoly4) {
                    readVoiceStrata(strataHead, prevStrataHead, dirFadeHead, totalMidi, 1.0, sStrataPos);
                } else {
                    for (int pi = 0; pi < kMaxPolyVoices; ++pi) {
                        auto& pv = polyVoices[static_cast<std::size_t>(pi)];
                        if (pv.ampEnv.level() <= 1.0e-6)
                            continue;
                        const double vGain = pv.ampEnv.level() * ((1.0 - velAmt) + velAmt * pv.vel) * polyNorm *
                                             polyExprGain[static_cast<std::size_t>(pi)];
                        readVoiceStrata(pv.strataHead, pv.prevStrataHead, pv.dirFadeHead,
                                        pv.smNote.value() + sBend + pv.smBend.value(), vGain,
                                        positions[static_cast<std::size_t>(pi)]);
                    }
                }
                if (activeStrataDir == StrataDir::freeze) {
                    // Strip sub-25 Hz DC pulses from ultra-short asymmetric grains before Re-Sculpt Drive/Filter 1!
                    strataCurL = freezeDc[0].process(strataCurL);
                    strataCurR = freezeDc[1].process(strataCurR);
                }
                if (fadingDir) {
                    if (prevStrataDir == StrataDir::freeze) {
                        strataPrevL = freezeDc[0].process(strataPrevL);
                        strataPrevR = freezeDc[1].process(strataPrevR);
                    }
                    const double dAng = strataDirXfade * (kPi * 0.5);
                    strataRawL = std::sin(dAng) * strataCurL + std::cos(dAng) * strataPrevL;
                    strataRawR = std::sin(dAng) * strataCurR + std::cos(dAng) * strataPrevR;
                    strataDirXfade = std::min(1.0, strataDirXfade + xfadeStep);
                } else {
                    strataRawL = strataCurL;
                    strataRawR = strataCurR;
                }
                if (printXfade < 1.0)
                    printXfade = std::min(1.0, printXfade + xfadeStep);
            }

            // 3. Gen 0 (Oversampled 7-Voice Reese/Sync/TZFM/Formant Grain Core) + Gen 1 (Filter 1 -> Drive -> Filter 2)
            std::array<float, hba::dsp::kMaxOversampling> bufL{}, bufR{};
            std::array<float, hba::dsp::kMaxOversampling> strataUpL{}, strataUpR{};
            const bool isResculpt = (strataRoute == StrataRoute::resculpt && hasValidPrint && sGenMix > 1.0e-5);
            if (isResculpt && !wasResculpt) {
                strataUp[0].reset();
                strataUp[1].reset();
            }
            wasResculpt = isResculpt;
            if (isResculpt) {
                // HIIR half-band upsampling into osRate prevents zero-order-hold imaging inside Filter 1 & ADAA2!
                strataUp[0].up(static_cast<float>(strataRawL), strataUpL.data());
                strataUp[1].up(static_cast<float>(strataRawR), strataUpR.data());
            }

            if (sGenMix != lastGenMix) {
                lastGenMix = sGenMix;
                const double mixAng = sGenMix * (kPi * 0.5);
                cachedCMix = std::cos(mixAng);
                cachedSMix = std::sin(mixAng);
            }
            const double cMix = cachedCMix;
            const double sMix = cachedSMix;
            const bool needOscBank = (!isResculpt || cMix > 1.0e-6);

            if (sDrive != lastDriveVal) {
                lastDriveVal = sDrive;
                cachedDriveGain = 1.0 + std::pow(sDrive, 1.45) * 14.0;
                cachedDriveMakeup = 1.0 / std::pow(cachedDriveGain, 0.42);
            }
            const double driveGain = cachedDriveGain;
            const double driveMakeup = cachedDriveMakeup;
            const double adaaGainScale = driveMakeup * 1.18;
            const double asymBias = sAsym * 0.45 * sDrive;
            const double dBlend = std::clamp(sDrive * 1.25, 0.0, 1.0);
            const bool activeIsSpecialDrive =
                (activeDriveType == DriveType::rateFollow || law::isSpiceDrive(activeDriveType));
            const bool prevIsSpecialDrive =
                (prevDriveType == DriveType::rateFollow || law::isSpiceDrive(prevDriveType));
            const auto toShaper = law::toShaperModel(activeDriveType);
            const auto fromShaper = prevIsSpecialDrive ? toShaper : law::toShaperModel(prevDriveType);
            const auto adaaTo = activeIsSpecialDrive ? fromShaper : toShaper;
            const bool needAdaa =
                (sDrive > 1.0e-6) && (!activeIsSpecialDrive || (shaperXfade < 1.0 && !prevIsSpecialDrive));
            const bool needRate = (sDrive > 1.0e-6) && ((activeDriveType == DriveType::rateFollow) ||
                                                        (shaperXfade < 1.0 && prevDriveType == DriveType::rateFollow));
            const double rfScale = 1.0 + 1.8 * sDrive;
            const double rfBias = asymBias * 0.3;
            const double rfDcOffset = needRate ? (std::tanh(rfBias * rfScale) * 1.08) : 0.0;
            const double rateInc =
                needRate ? std::clamp((baseHz * std::exp2(6.5 - 5.2 * sDrive)) / osRate, 1.0e-5, 1.0) : 0.0;
            const double f2PeakBoost = 0.6 + 3.8 * sF2Res;
            const double variSlopeVal = std::clamp(sTone, 0.0, 1.0);

            std::array<double, kNumVoices> vInc{};
            std::array<std::array<double, kNumVoices>, kMaxPolyVoices> polyInc{};

            if (needOscBank) {
                if (sUnison != lastUnison || sWidth != lastWidth) {
                    lastUnison = sUnison;
                    lastWidth = sWidth;
                    double weightNorm = 0.0;
                    const double panScale = 0.20 + 0.72 * sWidth;
                    for (int v = 0; v < kNumVoices; ++v) {
                        const auto vi = static_cast<std::size_t>(v);
                        const int distFromCenter = std::abs(v - 3);
                        double w = 1.15;
                        if (distFromCenter == 1)
                            w = 0.50 + 0.50 * sUnison;
                        else if (distFromCenter == 2)
                            w = std::clamp((sUnison - 0.15) * 1.10, 0.0, 0.84);
                        else if (distFromCenter == 3)
                            w = std::clamp((sUnison - 0.35) * 1.25, 0.0, 0.74);
                        cachedVWeight[vi] = w;
                        const double pan = kVoicePan[vi] * panScale;
                        cachedVPanGainL[vi] = w * std::sqrt(0.5 * (1.0 - pan));
                        cachedVPanGainR[vi] = w * std::sqrt(0.5 * (1.0 + pan));
                        weightNorm += w * w;
                    }
                    cachedVoiceScale = 0.88 / std::sqrt(std::max(1.0, weightNorm));
                }

                // Compute symmetric detune ratios only when detune/unison moves (zero exp2 in steady state!)
                const double detScale = sDetune * (0.28 + 0.72 * sUnison) / 1200.0;
                if (detScale != lastDetScale) {
                    lastDetScale = detScale;
                    cachedDetRatio[3] = 1.0;
                    for (int d = 1; d <= 3; ++d) {
                        const double r = std::exp2(kDetuneOffsets[static_cast<std::size_t>(3 + d)] * detScale);
                        cachedDetRatio[static_cast<std::size_t>(3 + d)] = r;
                        cachedDetRatio[static_cast<std::size_t>(3 - d)] = 1.0 / r;
                    }
                }
                const double invOsRate = 1.0 / osRate;
                if (!isPoly4) {
                    const double bScale = baseHz * invOsRate;
                    for (int v = 0; v < kNumVoices; ++v)
                        vInc[static_cast<std::size_t>(v)] =
                            std::clamp(bScale * cachedDetRatio[static_cast<std::size_t>(v)], 1.0e-6, 0.45);
                } else {
                    for (int pi = 0; pi < kMaxPolyVoices; ++pi) {
                        const auto& pv = polyVoices[static_cast<std::size_t>(pi)];
                        if (pv.ampEnv.level() <= 1.0e-6)
                            continue;
                        const double vScale =
                            std::clamp(hba::dsp::midiToHz(pv.smNote.value() + sBend + pv.smBend.value()), 18.0,
                                       4200.0) *
                            invOsRate;
                        const auto idx = static_cast<std::size_t>(pi);
                        const double scale = spread[idx] * (0.28 + 0.72 * sUnison) / 1200.0;
                        for (std::size_t v = 0; v < kNumVoices; ++v) {
                            const double ratio =
                                independent && fingerSpread ? std::exp2(kDetuneOffsets[v] * scale) : cachedDetRatio[v];
                            polyInc[idx][v] = std::clamp(vScale * ratio, 1.e-6, 0.45);
                        }
                    }
                }
            }
            const auto& vWeight = cachedVWeight;
            const auto& vPanGainL = cachedVPanGainL;
            const auto& vPanGainR = cachedVPanGainR;
            const double voiceScale = cachedVoiceScale;

            if (sTone != lastToneVal || coreMode != lastToneCore) {
                lastToneVal = sTone;
                lastToneCore = coreMode;
                cachedSoftSyncRatio = (coreMode == CoreMode::softSync) ? (1.6 + 7.5 * std::pow(sTone, 1.15)) : 1.0;
                cachedHardSyncRatio = (coreMode == CoreMode::hardSync) ? (1.0 + 5.2 * std::pow(sTone, 1.25)) : 1.0;
                cachedGrainFormant1 = (coreMode == CoreMode::virusGrain) ? (2.8 + 10.5 * std::pow(sTone, 1.2)) : 2.8;
            }
            struct ToneParams {
                double tone = 0.0;
                double softSyncRatio = 1.0;
                double hardSyncRatio = 1.0;
                double grainFormant1 = 2.8;
                double softDrive = 1.4;
                double grainGain = 1.1;
                double analogWarp = 0.42;
                double fmW1 = 1.0;
                double fmW2 = 0.0;
                double fmW3 = 0.0;
                double fmFb = 0.25;
                double fmIndex = 0.65;
                double foldDrive = 1.2;
            };
            const auto makeToneParams = [&](double tv, bool useCached) noexcept -> ToneParams {
                ToneParams tp;
                tp.tone = tv;
                if (useCached) {
                    tp.softSyncRatio = cachedSoftSyncRatio;
                    tp.hardSyncRatio = cachedHardSyncRatio;
                    tp.grainFormant1 = cachedGrainFormant1;
                } else {
                    tp.softSyncRatio = (coreMode == CoreMode::softSync) ? (1.6 + 7.5 * std::pow(tv, 1.15)) : 1.0;
                    tp.hardSyncRatio = (coreMode == CoreMode::hardSync) ? (1.0 + 5.2 * std::pow(tv, 1.25)) : 1.0;
                    tp.grainFormant1 = (coreMode == CoreMode::virusGrain) ? (2.8 + 10.5 * std::pow(tv, 1.2)) : 2.8;
                }
                tp.softDrive = 1.4 + 1.1 * tv;
                tp.grainGain = 1.1 + 0.45 * tv;
                tp.analogWarp = 0.42 * (1.0 - tv);
                tp.fmW1 = std::clamp(1.0 - tv * 2.0, 0.0, 1.0);
                tp.fmW2 = 1.0 - std::abs(tv * 2.0 - 1.0);
                tp.fmW3 = std::clamp(tv * 2.0 - 1.0, 0.0, 1.0);
                tp.fmFb = 0.25 + 0.55 * tv;
                tp.fmIndex = 0.65 + 3.4 * tv;
                tp.foldDrive = 1.2 + 4.0 * tv;
                return tp;
            };
            const ToneParams sharedTone = makeToneParams(sTone, true);
            std::array<ToneParams, kMaxPolyVoices> polyToneParams{sharedTone, sharedTone, sharedTone, sharedTone};
            if (isPoly4 && hasPolyExprRoutes) {
                for (int pi = 0; pi < kMaxPolyVoices; ++pi) {
                    const double tv = polyToneVal[static_cast<std::size_t>(pi)];
                    if (std::abs(tv - sTone) > 1.0e-5)
                        polyToneParams[static_cast<std::size_t>(pi)] = makeToneParams(tv, false);
                }
            }

            const auto evalOscBank = [&](std::array<double, kNumVoices>& vPh, std::array<double, kNumVoices>& sPh,
                                         std::array<double, kNumVoices>& fmPh, std::array<double, kNumVoices>& fmFbSt,
                                         const std::array<double, kNumVoices>& incs, const ToneParams& tp,
                                         double gainScale, double& accL, double& accR) noexcept HBA_NONBLOCKING {
                const double tone = tp.tone;
                const double softSyncRatio = tp.softSyncRatio;
                const double hardSyncRatio = tp.hardSyncRatio;
                const double grainFormant1 = tp.grainFormant1;
                const double softDrive = tp.softDrive;
                const double grainGain = tp.grainGain;
                const double analogWarp = tp.analogWarp;
                const double fmW1 = tp.fmW1;
                const double fmW2 = tp.fmW2;
                const double fmW3 = tp.fmW3;
                const double fmFb = tp.fmFb;
                const double fmIndex = tp.fmIndex;
                const double foldDrive = tp.foldDrive;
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
                    const double th = kTwoPi * p;
                    const double invInc = 1.0 / std::max(inc, 1.0e-6);

                    double sig = 0.0;
                    switch (coreMode) {
                    case CoreMode::analogReese: {
                        // Phase-warped analog saw + warm fundamental chest + subtle dual-saw & octave sheen
                        const double warpGuard = std::clamp((0.40 - 3.0 * inc) / 0.10, 0.0, 1.0);
                        const double bent = p + (analogWarp * warpGuard / kTwoPi) * std::sin(th);
                        const double bentSaw = (2.0 * bent - 1.0) - hba::dsp::polyBlep(p, inc);
                        const double p2 = hba::dsp::frac(p + 0.37 + 0.05 * kDetuneOffsets[vi]);
                        const double saw2 = hba::dsp::polyBlepSaw(p2, inc);
                        const double octP = hba::dsp::frac(p * 2.0);
                        const double octSaw = hba::dsp::polyBlepSaw(octP, std::min(0.45, inc * 2.0));
                        const double body = std::sin(th);
                        sig = (0.76 * bentSaw + 0.22 * (1.0 - 0.5 * tone) * body + 0.28 * tone * saw2 +
                               0.18 * tone * octSaw) *
                              0.85;
                        break;
                    }
                    case CoreMode::hyperSaw: {
                        // HyperSaw: dual phase-staggered PolyBLEP saw swarm (14 effective saws) + body!
                        const double saw = hba::dsp::polyBlepSaw(p, inc);
                        const double p2 = hba::dsp::frac(p + 0.31 + 0.07 * kDetuneOffsets[vi]);
                        const double saw2 = hba::dsp::polyBlepSaw(p2, inc);
                        const double body = std::sin(th);
                        sig = (0.78 * saw + 0.52 * tone * saw2 + 0.20 * (1.0 - tone) * body) * 0.85;
                        break;
                    }
                    case CoreMode::pulseReese: {
                        // DC-corrected per-voice staggered PWM HyperPulse anchored by a warm PolyBLEP saw bed
                        const double pw = std::clamp(0.50 - 0.36 * tone + 0.045 * kDetuneOffsets[vi], 0.09, 0.91);
                        const double pulse = hba::dsp::polyBlepPulse(p, inc, pw) - (2.0 * pw - 1.0);
                        const double saw = hba::dsp::polyBlepSaw(p, inc);
                        sig = 0.62 * pulse + 0.38 * saw;
                        break;
                    }
                    case CoreMode::softSync: {
                        // Warm fundamental PolyBLEP saw + zero-DC phase-centered Hann-windowed resonant formant sync
                        const double saw = hba::dsp::polyBlepSaw(p, inc);
                        const double vRatio =
                            std::min(0.36 * invInc, softSyncRatio * (1.0 + 0.025 * kDetuneOffsets[vi]));
                        const double win = 0.5 - 0.5 * std::cos(th);
                        const double a = (p - 0.5) * kTwoPi * vRatio;
                        const double h2Guard = std::clamp((0.44 - 2.0 * vRatio * inc) / 0.10, 0.0, 1.0);
                        const double formant =
                            std::tanh((std::sin(a) + (0.45 * h2Guard) * std::sin(2.0 * a)) * softDrive);
                        sig = (0.46 * saw + 0.74 * win * formant) * 0.90;
                        break;
                    }
                    case CoreMode::hardSync: {
                        // Full symmetric 2-sample PolyBLEP hard sync slave anchored by a 38% fundamental saw!
                        const double vRatio = hardSyncRatio * (1.0 + 0.025 * kDetuneOffsets[vi]);
                        const double sInc = std::min(0.45, inc * vRatio);
                        double sp = 0.0;
                        double blep = 0.0;
                        if (wrapped) {
                            const double tMaster = 1.0 - wrapFrac;
                            const double spAtResetRaw = sPh[vi] + tMaster * sInc;
                            double spAtReset = spAtResetRaw;
                            if (spAtResetRaw >= 1.0) {
                                spAtReset = spAtResetRaw - 1.0;
                                const double spPostSlave = std::min(sPh[vi] + sInc - 1.0, sInc);
                                blep -= hba::dsp::polyBlep(spPostSlave, sInc);
                            }
                            sp = wrapFrac * sInc;
                            blep -= spAtReset * hba::dsp::polyBlep(p, inc);
                        } else {
                            sp = sPh[vi] + sInc;
                            const bool slaveWrapped = (sp >= 1.0);
                            if (slaveWrapped)
                                sp -= 1.0;
                            if (p > 1.0 - inc) {
                                const double tNextMaster = (1.0 - p) / inc;
                                const double spNextRaw = sp + tNextMaster * sInc;
                                if (spNextRaw >= 1.0) {
                                    blep -= hba::dsp::polyBlep(sp, sInc);
                                    blep -= (spNextRaw - 1.0) * hba::dsp::polyBlep(p, inc);
                                } else {
                                    if (slaveWrapped)
                                        blep -= hba::dsp::polyBlep(sp, sInc);
                                    blep -= spNextRaw * hba::dsp::polyBlep(p, inc);
                                }
                            } else {
                                blep -= hba::dsp::polyBlep(sp, sInc);
                            }
                        }
                        sPh[vi] = sp;
                        const double syncSlave = (2.0 * sp - 1.0) + blep;
                        const double sawAnchor = hba::dsp::polyBlepSaw(p, inc);
                        sig = 0.38 * sawAnchor + 0.68 * syncSlave;
                        break;
                    }
                    case CoreMode::tzfm: {
                        // 2-operator self-feedback TZFM anchored by a warm saw carrier bed
                        const double mInc = std::min(0.45, inc * (1.0 + 0.0025 * kDetuneOffsets[vi]));
                        fmPh[vi] = hba::dsp::frac(fmPh[vi] + mInc);
                        const double fbGuard = std::clamp((0.36 - 5.0 * inc) / 0.12, 0.0, 1.0);
                        const double mTh = kTwoPi * fmPh[vi] + (fmFb * fbGuard) * fmFbSt[vi];
                        const double s1 = std::sin(mTh);
                        const double c1 = std::cos(mTh);
                        const double s2 = 2.0 * s1 * c1;
                        const double s3 = s1 * (3.0 - 4.0 * s1 * s1);
                        const double mod = fmW1 * s1 + fmW2 * s2 + fmW3 * s3;
                        fmFbSt[vi] = 0.5 * (fmFbSt[vi] + mod);
                        const double fmIndexEff = std::min(fmIndex, std::max(0.0, 0.34 * invInc - 2.0));
                        const double fmSig = std::sin(th + fmIndexEff * mod);
                        const double sawAnchor = hba::dsp::polyBlepSaw(p, inc);
                        sig = 0.28 * sawAnchor + 0.78 * fmSig;
                        break;
                    }
                    case CoreMode::subFold: {
                        // Clean bandlimited sine + saw into Nyquist-guarded Buchla 259 wavefolder + warm fundamental
                        const double saw = hba::dsp::polyBlepSaw(p, inc);
                        const double fund = std::sin(th);
                        const double baseWave = 0.78 * fund + 0.22 * saw;
                        const double driveEff = std::min(foldDrive, std::max(1.0, 0.36 * invInc));
                        const double folded = 0.68 * hba::dsp::Buchla259Shaper::eval(baseWave * driveEff) +
                                              0.32 * std::sin(baseWave * driveEff * 1.25);
                        sig = 0.35 * fund + 0.72 * folded;
                        break;
                    }
                    case CoreMode::virusGrain: {
                        // Formant Grain: dual Hann-windowed harmonic formant bursts + warm chest
                        const double f1 = std::min(0.34 * invInc, grainFormant1 * (1.0 + 0.03 * kDetuneOffsets[vi]));
                        const double f2 = std::min(0.38 * invInc, f1 * 2.15);
                        const double win = 0.5 - 0.5 * std::cos(th);
                        const double a1 = th * f1 + 0.15 * kDetuneOffsets[vi];
                        const double a2 = th * f2 - 0.12 * kDetuneOffsets[vi];
                        const double h1Guard = std::clamp((0.44 - 2.0 * f1 * inc) / 0.10, 0.0, 1.0);
                        const double h2Guard = std::clamp((0.44 - 2.0 * f2 * inc) / 0.10, 0.0, 1.0);
                        const double f2Guard = std::clamp((0.44 - f2 * inc) / 0.08, 0.0, 1.0);
                        const double c1 = std::sin(a1) + (0.40 * h1Guard) * std::sin(2.0 * a1);
                        const double c2 = (std::sin(a2) + (0.30 * h2Guard) * std::sin(2.0 * a2)) * f2Guard;
                        const double saw = hba::dsp::polyBlepSaw(p, inc);
                        const double fund = 0.38 * std::sin(th) + 0.24 * saw;
                        sig = std::tanh((fund + win * (0.64 * c1 + 0.46 * c2)) * grainGain);
                        break;
                    }
                    }

                    accL += sig * vPanGainL[vi] * gainScale;
                    accR += sig * vPanGainR[vi] * gainScale;
                }
            };

            for (int k = 0; k < osFactor; ++k) {
                double sumL = 0.0, sumR = 0.0;
                if (needOscBank) {
                    if (!isPoly4) {
                        evalOscBank(voicePhase, slavePhase, fmModPhase, fmPrev, vInc, sharedTone, 1.0, sumL, sumR);
                    } else {
                        for (int pi = 0; pi < kMaxPolyVoices; ++pi) {
                            auto& pv = polyVoices[static_cast<std::size_t>(pi)];
                            if (pv.ampEnv.level() <= 1.0e-6)
                                continue;
                            const double pvVel = (1.0 - velAmt) + velAmt * pv.vel;
                            const auto idx = static_cast<std::size_t>(pi);
                            if (!splitFilter && push[idx] == 0.0) {
                                evalOscBank(pv.voicePhase, pv.slavePhase, pv.fmModPhase, pv.fmPrev, polyInc[idx],
                                            polyToneParams[idx],
                                            pv.ampEnv.level() * pvVel * polyNorm * polyExprGain[idx], sumL, sumR);
                                continue;
                            }
                            double voice_left = 0.0, voice_right = 0.0;
                            evalOscBank(pv.voicePhase, pv.slavePhase, pv.fmModPhase, pv.fmPrev, polyInc[idx],
                                        polyToneParams[idx], pv.ampEnv.level() * pvVel * polyNorm * polyExprGain[idx],
                                        voice_left, voice_right);
                            const auto articulate = [&](int side, double x) noexcept {
                                if (splitFilter)
                                    x = pv.filter.process(side, x * voiceScale, filt1Mode, cutoff[idx], resonance[idx],
                                                          osRate, polyToneVal[idx], hilbertCoefs, freqShiftRateFix) /
                                        voiceScale;
                                // Local drive excites the shared shaper. Pulling away cleans up this note alone.
                                if (push[idx] > 0.0) {
                                    const double g = 1.0 + 5.0 * push[idx];
                                    x += push[idx] * (std::tanh(g * x) / std::sqrt(g) - x);
                                } else if (push[idx] < 0.0)
                                    x *= 1.0 + 0.75 * push[idx];
                                return x;
                            };
                            sumL += articulate(0, voice_left);
                            sumR += articulate(1, voice_right);
                        }
                    }
                }

                double xL = sumL * voiceScale;
                double xR = sumR * voiceScale;
                if (isResculpt) {
                    xL = cMix * xL + sMix * static_cast<double>(strataUpL[static_cast<std::size_t>(k)]);
                    xR = cMix * xR + sMix * static_cast<double>(strataUpR[static_cast<std::size_t>(k)]);
                }

                // Filter 1 (oversampled, precomputed coefs — zero std::tan inside osFactor loop!)
                const auto applyF1 = [&](int ch, double x) noexcept -> double {
                    return first.process(ch, x, filt1Mode, sF1, sF1Res, osRate, variSlopeVal, hilbertCoefs,
                                         freqShiftRateFix);
                };
                if (!splitFilter) {
                    xL = applyF1(0, xL);
                    xR = applyF1(1, xR);
                } else if (isResculpt) {
                    xL = cMix * sumL * voiceScale +
                         applyF1(0, sMix * static_cast<double>(strataUpL[static_cast<std::size_t>(k)]));
                    xR = cMix * sumR * voiceScale +
                         applyF1(1, sMix * static_cast<double>(strataUpR[static_cast<std::size_t>(k)]));
                }

                // ADAA2 Inter-stage Nonlinear Shaper / Spice Stompbox / Key-Tracked Rate+Follow
                double dryL = 0.0, dryR = 0.0;
                double adaaOutL = 0.0, adaaOutR = 0.0;
                if (needAdaa) {
                    const double wetAdaaL =
                        shaper[0].process(xL, driveGain, asymBias, fromShaper, adaaTo, shaperXfade, dryL);
                    const double wetAdaaR =
                        shaper[1].process(xR, driveGain, asymBias, fromShaper, adaaTo, shaperXfade, dryR);
                    adaaOutL = shaperDc[0].process(wetAdaaL) * adaaGainScale;
                    adaaOutR = shaperDc[1].process(wetAdaaR) * adaaGainScale;
                } else {
                    dryL = shaper[0].bypass(xL);
                    dryR = shaper[1].bypass(xR);
                }

                if (sDrive > 1.0e-6) {
                    double rfL = adaaOutL, rfR = adaaOutR;
                    if (needRate) {
                        ratePhase += rateInc;
                        if (ratePhase >= 1.0) {
                            ratePhase -= std::floor(ratePhase);
                            rateHold[0] = xL;
                            rateHold[1] = xR;
                        }
                        rfL = std::tanh((rateHold[0] + rfBias) * rfScale) * 1.08 - rfDcOffset;
                        rfR = std::tanh((rateHold[1] + rfBias) * rfScale) * 1.08 - rfDcOffset;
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
                    xL = dryL * (1.0 - dBlend) + wetOutL * dBlend;
                    xR = dryR * (1.0 - dBlend) + wetOutR * dBlend;
                } else {
                    if (shaperXfade < 1.0)
                        shaperXfade = std::min(1.0, shaperXfade + shaperStep);
                    xL = dryL;
                    xR = dryR;
                }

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
                    case Filt2Mode::peak:
                        return x + f2PeakBoost * f2A[ci].bandpass(c, x);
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

            // True 100%-wet flat-magnitude 6-stage (12-pole) SVF allpass Dispersion — 0.0 dB flat, clickless turn-on!
            if (disperseActive) {
                const double dryL = g1L;
                const double dryR = g1R;
                for (int s = 0; s < kDisperseStages; ++s) {
                    const auto su = static_cast<std::size_t>(s);
                    g1L = disperseAp[0][su].allpass(cDisperse[0][su], g1L);
                    g1R = disperseAp[1][su].allpass(cDisperse[1][su], g1R);
                }
                const double wet = law::disperseWetMix(sDisperse);
                if (wet < 1.0) {
                    g1L = dryL + wet * (g1L - dryL);
                    g1R = dryR + wet * (g1R - dryR);
                }
            }

            // 3-Band Controlled Density (phase-coherent LR4 glue with warm 100-260 Hz chest anchor)
            if (sDensity > 1.0e-5) {
                double loL = 0.0, midL = 0.0, hiL = 0.0;
                double loR = 0.0, midR = 0.0, hiR = 0.0;
                densitySplit[0].process(cBandLo, cBandHi, g1L, loL, midL, hiL);
                densitySplit[1].process(cBandLo, cBandHi, g1R, loR, midR, hiR);

                const std::array<double, 3> mag{
                    std::max(std::abs(loL), std::abs(loR)),
                    std::max(std::abs(midL), std::abs(midR)),
                    std::max(std::abs(hiL), std::abs(hiR)),
                };
                constexpr std::array<double, 3> kTarget{0.34, 0.27, 0.20};
                std::array<double, 3> gain{1.0, 1.0, 1.0};
                for (std::size_t b = 0; b < 3u; ++b) {
                    const double coef = mag[b] > bandEnv[b] ? densityAtk : densityRel;
                    bandEnv[b] += coef * (mag[b] - bandEnv[b]);
                    const double ratio = kTarget[b] / std::max(bandEnv[b], 0.035);
                    const double shaped = std::clamp(std::pow(ratio, 0.45), 0.38, 1.85);
                    gain[b] = 1.0 + sDensity * (shaped - 1.0);
                }
                const double sumL = loL * gain[0] + midL * gain[1] + hiL * gain[2];
                const double sumR = loR * gain[0] + midR * gain[1] + hiR * gain[2];
                const double satL = sumL + sDensity * (std::tanh(sumL * 1.08) * 0.96 - sumL);
                const double satR = sumR + sDensity * (std::tanh(sumR * 1.08) * 0.96 - sumR);
                const double engFade = std::min(1.0, sDensity * 50.0);
                g1L = g1L + engFade * (satL - g1L);
                g1R = g1R + engFade * (satR - g1R);
            }

            // 4. Gen 2 Post-Sculpt & Blend (delay-matched ADAA2 postShaper, phase-coherent LR4 sub guard)
            double midTopL = g1L, midTopR = g1R;
            if (hasValidPrint && sGenMix > 1.0e-5) {
                const double pGain = 1.0 + sPostDrive * 4.5;
                const double pMakeup = sPostDrive > 1.0e-5 ? (1.0 / std::pow(pGain, 0.45)) : 1.0;
                const double pdBlend = std::min(1.0, sPostDrive * 20.0);
                const double genFade = std::min(1.0, sGenMix * 20.0);
                const auto applyPost = [&](double inL, double inR, double& oL, double& oR, double& dryOutL,
                                           double& dryOutR) noexcept {
                    if (!postDryInit) {
                        postDryPrev = {inL, inR};
                        postShaper[0].reset();
                        postShaper[1].reset();
                        (void)postShaper[0].process(inL);
                        (void)postShaper[1].process(inR);
                        postDryInit = true;
                    }
                    // Exact 1.0-sample dry delay matching Adaa2<TanhShaper> group delay (zero Nyquist comb notch!)
                    dryOutL = postDryPrev[0];
                    dryOutR = postDryPrev[1];
                    postDryPrev = {inL, inR};
                    if (sPostDrive > 1.0e-5) {
                        const double shL = postShaper[0].process(inL * pGain) * pMakeup;
                        const double shR = postShaper[1].process(inR * pGain) * pMakeup;
                        oL = dryOutL + pdBlend * (shL - dryOutL);
                        oR = dryOutR + pdBlend * (shR - dryOutR);
                    } else {
                        (void)postShaper[0].process(inL);
                        (void)postShaper[1].process(inR);
                        oL = dryOutL;
                        oR = dryOutR;
                    }
                    if (std::abs(sPostTone) > 1.0e-4) {
                        const double lpL = postTiltLp[0].lowpass(cPostTilt, oL);
                        const double lpR = postTiltLp[1].lowpass(cPostTilt, oR);
                        oL = lpL * (1.0 - 0.35 * sPostTone) + (oL - lpL) * (1.0 + 0.55 * sPostTone);
                        oR = lpR * (1.0 - 0.35 * sPostTone) + (oR - lpR) * (1.0 + 0.55 * sPostTone);
                    }
                };

                if (isResculpt) {
                    double pL = 0.0, pR = 0.0, dL = 0.0, dR = 0.0;
                    applyPost(g1L, g1R, pL, pR, dL, dR);
                    midTopL = dL + genFade * (pL - dL);
                    midTopR = dR + genFade * (pR - dR);
                    // Phase-coherent LR4 sub guard AFTER genFade blend: LP + HP is 0.0 dB allpass, attenuating LP by
                    // (1 - genFade * pdBlend) has zero phase-cancellation notch at any genMix or postDrive!
                    const double subStrip = genFade * pdBlend;
                    double rLoL = 0.0, rHiL = 0.0, rLoR = 0.0, rHiR = 0.0;
                    strataResculptSplit[0].process(cSubSplit, midTopL, rLoL, rHiL);
                    strataResculptSplit[1].process(cSubSplit, midTopR, rLoR, rHiR);
                    midTopL = rHiL + (1.0 - subStrip) * rLoL;
                    midTopR = rHiR + (1.0 - subStrip) * rLoR;
                } else {
                    double g2L = 0.0, g2R = 0.0, dL = 0.0, dR = 0.0;
                    applyPost(strataRawL, strataRawR, g2L, g2R, dL, dR);
                    g2L = strataHp[0].process(cSubSplit, g2L);
                    g2R = strataHp[1].process(cSubSplit, g2R);

                    if (strataBlend == StrataBlend::full) {
                        midTopL = cMix * g1L + sMix * g2L;
                        midTopR = cMix * g1R + sMix * g2R;
                    } else {
                        double g1LoL = 0.0, g1HiL = 0.0, g1LoR = 0.0, g1HiR = 0.0;
                        double g2LoL = 0.0, g2HiL = 0.0, g2LoR = 0.0, g2HiR = 0.0;
                        g1BandSplit[0].process(cStrataSplit, g1L, g1LoL, g1HiL);
                        g1BandSplit[1].process(cStrataSplit, g1R, g1LoR, g1HiR);
                        g2BandSplit[0].process(cStrataSplit, g2L, g2LoL, g2HiL);
                        g2BandSplit[1].process(cStrataSplit, g2R, g2LoR, g2HiR);

                        double splitL = g1L, splitR = g1R;
                        if (strataBlend == StrataBlend::hiStrata) {
                            splitL = g1LoL + (cMix * g1HiL + sMix * g2HiL);
                            splitR = g1LoR + (cMix * g1HiR + sMix * g2HiR);
                        } else {
                            splitL = (cMix * g1LoL + sMix * g2LoL) + g1HiL;
                            splitR = (cMix * g1LoR + sMix * g2LoR) + g1HiR;
                        }
                        midTopL = g1L + genFade * (splitL - g1L);
                        midTopR = g1R + genFade * (splitR - g1R);
                    }
                }
            } else {
                postDryInit = false;
            }

            // Stereo width strictly above subSplit (sub band stays 100% mono, center stays anchored!)
            const double midSig = 0.5 * (midTopL + midTopR);
            const double sideClean = postSideHp.process(cSubSplit, 0.5 * (midTopL - midTopR)) * (sWidth * 1.05);
            if (isPoly4 && effectiveAmpEnv <= 1.0e-6) {
                // Smoothly fade out Poly 4 self-oscillation / Post-P1 thermal noise tails before sleep (zero click!).
                if (filt1Mode == Filt1Mode::postPole1 ||
                    tailTotalSamples > static_cast<int>(sampleRate * kPolyTailHoldSeconds))
                    tailGate *= tailDecayCoef;
            }
            const double outEnv = isPoly4 ? tailGate : (monoEnvVal * velocityGain);
            const double subEnv = isPoly4 ? (polyMaxEnv * sSubVel) : (monoEnvVal * velocityGain);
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

            blockSubPk = std::max(blockSubPk, static_cast<float>(std::abs(subOut)));
            rmsSum += 0.5 * (outL * outL + outR * outR);

            if ((sampleIndex % 8u) == 0u) {
                const auto si = static_cast<std::size_t>(scopeWrite);
                tel.scope[si] = 0.5f * (left[n] + right[n]);
                scopeWrite = (scopeWrite + 1) % TelemetrySnapshot::kScopePoints;
            }

            if (lastSample) {
                const float rmsVal = static_cast<float>(std::sqrt(rmsSum / static_cast<double>(numSamples)));
                publishTelemetry(params, liveCfgs, clk, src, modSends, modPhases, routeSends, sums, sF1, sF1Res, sF1Key,
                                 sDrive, sAsym, sTone, sF2, sF2Res, sGenMix, sStrataPos, sStrataSpan, sStrataPitch,
                                 sStrataFine, sStrataFade, sStrataSplit, sPostDrive, sPostTone, sDisperse, sDensity,
                                 sWidth, sUnison, sDetune, sSubLvl, sSubWarm, sSubSplit, rawSubPhase, sGrainLen,
                                 grainParams, strataDir, currentPrint, activeVoicesNow, effectiveAmpEnv > 1.0e-3,
                                 wantPadNote, soundingNote, baseHz, bpm, rmsVal, blockSubPk,
                                 static_cast<float>(minLimGain));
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
                          double sSubLvl, double sSubWarm, double sSubSplit, double rawSubPhase, double sGrainLen,
                          const GrainParams& grain, StrataDir strataDir, const PrintBuffer* currentPrint,
                          int numActiveVoices, bool isSounding, bool isPadOn, int soundingNote, double baseHz,
                          double bpm, float rmsVal, float subPk, float limGain) noexcept HBA_NONBLOCKING {
        tel.rms = rmsVal;
        tel.subPeak = subPk;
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
        setEff(ParamId::grainLen, sGrainLen);
        setEff(ParamId::grainOverlap, grain.overlap);
        setEff(ParamId::grainStretch, grain.stretch);
        setEff(ParamId::grainShape, grain.shape);
        setEff(ParamId::grainSpray, grain.spray);
        setEff(ParamId::grainReverse, grain.reverseProb);
        setEff(ParamId::grainSpread, grain.spread);

        const std::array<double, kNumVoices>* phases = &voicePhase;
        const StrataHead* dispHead = &strataHead;
        if (currentPlayMode == PlayMode::poly4) {
            double loudest = 1.0e-6;
            for (const auto& pv : polyVoices) {
                if (pv.ampEnv.level() > loudest) {
                    loudest = pv.ampEnv.level();
                    phases = &pv.voicePhase;
                    dispHead = &pv.strataHead;
                }
            }
        }
        for (int v = 0; v < kNumVoices; ++v)
            tel.voicePhases[static_cast<std::size_t>(v)] = static_cast<float>((*phases)[static_cast<std::size_t>(v)]);

        tel.activeGrainCount = 0;
        if (currentPrint != nullptr && currentPrint->valid()) {
            const auto& slot = *currentPrint;
            tel.hasPrint = true;
            tel.generation = slot.generation;
            tel.printRootMidi = slot.rootMidiNote;
            const double totalLen = static_cast<double>(slot.length);
            const double winLen =
                std::min(totalLen, std::max(std::min(256.0, totalLen), totalLen * std::clamp(sStrataSpan, 0.05, 1.0)));
            const double maxStart = std::max(0.0, totalLen - winLen);
            const double winStart = std::clamp(sStrataPos, 0.0, 1.0) * maxStart;
            if (strataDir == StrataDir::freeze) {
                const double slotSr = slot.sampleRate > 8000.0 ? slot.sampleRate : sampleRate;
                const FreezeWindow fw =
                    computeFreezeWindow(totalLen, slotSr, sStrataPos, sStrataSpan, grain.durationSec);
                const bool liveFreeze = isSounding && sGenMix > 1.0e-5 && dispHead->freezeInit;
                if (std::abs(grain.stretch) > 1.0e-4) {
                    tel.loopStartNorm = static_cast<float>(fw.scanLo / totalLen);
                    tel.loopEndNorm =
                        static_cast<float>(std::min(1.0, (fw.scanLo + fw.scanLen + fw.refFootprint) / totalLen));
                } else {
                    const double anchor =
                        liveFreeze ? std::clamp(dispHead->freezeOrigin, 0.0, fw.maxOrigin) : fw.originBase;
                    tel.loopStartNorm = static_cast<float>(anchor / totalLen);
                    tel.loopEndNorm = static_cast<float>(std::min(1.0, (anchor + fw.refFootprint) / totalLen));
                }
                tel.playheadNorm = liveFreeze
                                       ? static_cast<float>(std::clamp(dispHead->freezeOrigin / totalLen, 0.0, 1.0))
                                       : tel.loopStartNorm;
                if (liveFreeze) {
                    int outCount = 0;
                    for (const auto& g : dispHead->grains) {
                        if (!g.active || g.lastEnv <= 1.0e-3)
                            continue;
                        if (outCount >= TelemetrySnapshot::kMaxVisualGrains)
                            break;
                        auto& gv = tel.grains[static_cast<std::size_t>(outCount++)];
                        gv.posNorm =
                            static_cast<float>(std::clamp(mirrorPos(g.readPos, fw.maxPos) / totalLen, 0.0, 1.0));
                        gv.env = static_cast<float>(std::clamp(g.lastEnv, 0.0, 1.0));
                        gv.pan = static_cast<float>(std::clamp(g.panVis, -1.0, 1.0));
                        gv.dir = static_cast<float>(g.dir);
                    }
                    tel.activeGrainCount = outCount;
                }
            } else {
                tel.loopStartNorm = static_cast<float>(winStart / totalLen);
                tel.loopEndNorm = static_cast<float>(std::min(1.0, (winStart + winLen) / totalLen));
                tel.playheadNorm = static_cast<float>(std::clamp((winStart + dispHead->cursor) / totalLen, 0.0, 1.0));
            }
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
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::noteOn(int midiNote, float velocity) noexcept HBA_NONBLOCKING { impl_->noteOn(midiNote, velocity, 0); }
void Engine::noteOff(int midiNote) noexcept HBA_NONBLOCKING { impl_->noteOff(midiNote, 0); }
void Engine::noteOn(int midiNote, float velocity, int channel) noexcept HBA_NONBLOCKING {
    impl_->noteOn(midiNote, velocity, channel);
}
void Engine::noteOff(int midiNote, int channel, float releaseVelocity) noexcept HBA_NONBLOCKING {
    if (channel >= 2) {
        for (auto& v : impl_->polyVoices)
            if (v.gate && v.midiNote == std::clamp(midiNote, 12, 96) && v.channel == channel)
                v.ampEnv.setReleaseVelocity(releaseVelocity);
        if (impl_->activeChannel == channel && impl_->activeNote == std::clamp(midiNote, 12, 96))
            impl_->ampEnv.setReleaseVelocity(releaseVelocity);
    }
    impl_->noteOff(midiNote, channel);
}
void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING {
    impl_->pitchBendSt = std::isfinite(semitones) ? std::clamp(static_cast<double>(semitones), -48.0, 48.0) : 0.0;
}
void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    impl_->modWheel = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.0;
}
void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING {
    impl_->timbreCtrl = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.5;
}
void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->aftertouch = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.0;
}
void Engine::sustain(bool down) noexcept HBA_NONBLOCKING { impl_->sustain(down); }
void Engine::setChannelBend(int channel, float semitones) noexcept HBA_NONBLOCKING {
    const int ch = Impl::memberChannel(channel);
    if (ch == 0)
        return;
    impl_->memberExpr[static_cast<std::size_t>(ch)].bend =
        std::isfinite(semitones) ? std::clamp(static_cast<double>(semitones), -96.0, 96.0) : 0.0;
}
void Engine::setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING {
    const int ch = Impl::memberChannel(channel);
    if (ch == 0)
        return;
    impl_->memberExpr[static_cast<std::size_t>(ch)].pressure =
        std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.0;
}
void Engine::setChannelSlide(int channel, float norm01) noexcept HBA_NONBLOCKING {
    const int ch = Impl::memberChannel(channel);
    if (ch == 0)
        return;
    const double s = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.5;
    impl_->memberExpr[static_cast<std::size_t>(ch)].slide = (s - 0.5) * 2.0;
}
void Engine::setChannelSustain(int channel, bool down) noexcept HBA_NONBLOCKING {
    impl_->setChannelSustain(channel, down);
}
void Engine::setNotePressure(int midiNote, float norm01, int member) noexcept HBA_NONBLOCKING {
    impl_->notePressure.set(midiNote, std::isfinite(norm01) ? std::clamp(norm01, 0.f, 1.f) : 0.f, member);
}
void Engine::clearNotePressures(int member) noexcept HBA_NONBLOCKING { impl_->notePressure.clear(member); }
void Engine::setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING {
    impl_->memberBendRangeSt = std::isfinite(semitones) ? std::clamp(static_cast<double>(semitones), 1.0, 48.0) : 48.0;
}
void Engine::releaseChannel(int channel) noexcept HBA_NONBLOCKING { impl_->releaseChannel(channel); }
void Engine::resetChannels() noexcept HBA_NONBLOCKING { impl_->resetChannels(); }
void Engine::allNotesOff() noexcept HBA_NONBLOCKING { impl_->allNotesOff(); }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->modCurves = curves; }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->setRoutes(routes); }
void Engine::publishPrint(const PrintBuffer& buffer) { publishPrint(std::make_shared<const PrintBuffer>(buffer)); }

void Engine::publishPrint(PrintHandle buffer) {
    if (buffer && !buffer->valid())
        return;
    impl_->prints.writable() = std::move(buffer);
    impl_->prints.publish();
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right,
                     int numSamples) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, left, right, numSamples);
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING {
    return impl_->limiter.latency() + impl_->decimatorLatency;
}

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    double releaseMs = static_cast<double>(params[ParamId::release]);
    if (const auto dest = modDestFor(ParamId::release))
        releaseMs = applyModulation(modDestInfo(*dest), releaseMs, ModMatrix::bounds(routes, *dest).second);
    // The release is a one-pole of time constant Release from at most full scale, cut where it frees itself.
    double seconds = std::max(0.005, releaseMs * 0.001) * -std::log(kAmpEnvFreeLevel);
    if (static_cast<PlayMode>(params.choice(ParamId::playMode)) == PlayMode::poly4)
        seconds += kPolyTailHoldSeconds + kPolyTailFadeSeconds * -std::log(kTailGateFloor);
    return seconds + static_cast<double>(latencySamples()) / impl_->sampleRate;
}
int Engine::oversamplingFactor() const noexcept HBA_NONBLOCKING { return impl_->osFactor; }
const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->tel; }

PrintBuffer Engine::renderPrint(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                double sampleRate, double bpm, int soundingRootMidi, const PrintBuffer* prevPrint,
                                bool stackGeneration, const RenderCancelFn& cancelled) {
    PrintBuffer out;
    const double sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 22050.0, 96000.0) : 48000.0;
    const double safeBpm = std::isfinite(bpm) ? std::clamp(bpm, 40.0, 300.0) : 172.0;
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
    baker.prepare(sr, 512, 8);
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
        // Preserve low-mid chest & stereo phase coherence across multi-generation stacks
        bakeParams[ParamId::subSplit] = std::min(bakeParams[ParamId::subSplit], 75.0f);
        bakeParams[ParamId::width] = std::min(bakeParams[ParamId::width], 0.65f);
        nextGen = prevPrint->generation + 1;
    } else {
        bakeParams[ParamId::genMix] = 0.0f;
        bakeParams[ParamId::strataRoute] = static_cast<float>(StrataRoute::parallel);
        nextGen = 2;
    }

    // Settle envelope, smoothers, and decimator latency ending seamlessly at bar boundary (ppq = quarters -> 0.0).
    // When stacking a Freeze cloud, warm up at least one full grain duration so bar 0 starts at full steady-state!
    const auto bakeDir = static_cast<StrataDir>(
        std::clamp(bakeParams.choice(ParamId::strataDir), 0, static_cast<int>(choices::strataDir.size()) - 1));
    const bool freezeStack = (isStack && bakeDir == StrataDir::freeze);
    double warmSec = 0.05;
    if (freezeStack) {
        const double gSec =
            law::grainDurationSec(bakeParams[ParamId::grainLen], bakeParams.on(ParamId::grainSync), safeBpm);
        warmSec = std::clamp(gSec * 1.15, 0.08, 0.55);
    }
    baker.noteOn(actualRoot, 0.95f);
    const double qPerSample = safeBpm / (60.0 * sr);
    std::vector<float> warmL(512, 0.0f), warmR(512, 0.0f);
    const int warmBlocks = std::max(3, static_cast<int>(std::ceil((warmSec * sr) / 512.0)));
    const int warmTotal = warmBlocks * 512;
    double warmStartPpq = quarters - static_cast<double>(warmTotal) * qPerSample;
    while (warmStartPpq < 0.0)
        warmStartPpq += quarters;
    for (int b = 0; b < warmBlocks; ++b) {
        const double wPpq = warmStartPpq + static_cast<double>(b * 512) * qPerSample;
        baker.process(bakeParams, {safeBpm, wPpq, true}, warmL.data(), warmR.data(), 512);
    }
    // Keep smoothers & decimator warm, restart retrig clock & Gen-3 head cleanly at bar 0, and drop exact latency!
    baker.impl_->noteSamples = 0;
    if (freezeStack) {
        // Carry active warmed-up grain cloud cleanly across sample 0 (zero fade-in hole or DC drop transient)
        baker.impl_->strataHead.freezeScan = 0.0;
        if (bakeParams[ParamId::grainOverlap] < 1.0f)
            baker.impl_->strataHead.freezeHopTimer = 0.0;
    } else {
        baker.impl_->strataHead = {};
    }

    const int latency = std::max(0, baker.latencySamples());
    const int totalRender = targetSamples + latency;
    std::vector<float> rawL(static_cast<std::size_t>(totalRender), 0.0f);
    std::vector<float> rawR(static_cast<std::size_t>(totalRender), 0.0f);
    int pos = 0;
    while (pos < totalRender) {
        if (cancelled && cancelled())
            return {};
        const int chunk = std::min(512, totalRender - pos);
        const double ppq = static_cast<double>(pos) * qPerSample;
        baker.process(bakeParams, {safeBpm, ppq, true}, rawL.data() + pos, rawR.data() + pos, chunk);
        pos += chunk;
    }
    out.left.assign(rawL.begin() + latency, rawL.begin() + latency + targetSamples);
    out.right.assign(rawR.begin() + latency, rawR.begin() + latency + targetSamples);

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
    const double sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 22050.0, 384000.0) : 48000.0;
    const double safeBpm = std::isfinite(bpm) ? std::clamp(bpm, 40.0, 300.0) : 172.0;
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
