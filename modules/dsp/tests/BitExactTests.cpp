// SPDX-License-Identifier: GPL-3.0-or-later
// Primitives made faster must play the same bits as the implementations they replaced, kept here as they were.
#include <hba/dsp/adaa.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/stn.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <random>
#include <vector>

namespace before {

using hba::dsp::Adaa2;
using hba::dsp::AsymMiddleShaper;
using hba::dsp::AsymSoftShaper;
using hba::dsp::Buchla259Shaper;
using hba::dsp::dbToGain;
using hba::dsp::DelayLine;
using hba::dsp::evalShaper;
using hba::dsp::halfBand;
using hba::dsp::halfBandUp;
using hba::dsp::HardClipShaper;
using hba::dsp::kMaxOversampling;
using hba::dsp::kPi;
namespace decimator_coefs = hba::dsp::decimator_coefs;
using hba::dsp::ModuloWrapShaper;
using hba::dsp::MovingMinimum;
using hba::dsp::onePoleCoef;
using hba::dsp::ParabolicClipShaper;
using hba::dsp::RectifierShaper;
using hba::dsp::ShaperModel;
using hba::dsp::SineFoldShaper;
using hba::dsp::SoftBounceShaper;
using hba::dsp::SoftShaper;
using hba::dsp::TanhShaper;
using hba::dsp::TapeShaper;
using hba::dsp::TriangleFoldShaper;

// As the products compile it: the stereo sums without fused multiply-adds, the mono sums with them where the
// processor has them (arm64) and without elsewhere (x86).
class TruePeakDetector {
  public:
    static constexpr int kPhases = 4;
    static constexpr int kDelay = 28;
    static constexpr int kWidth = 2 * kDelay;

    TruePeakDetector() {
        constexpr int length = kPhases * kWidth + 1;
        constexpr double centre = kPhases * kDelay;
        constexpr double beta = 7.0;
        const auto bessel = [](double x) {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 50; ++k) {
                term *= (x / (2.0 * k)) * (x / (2.0 * k));
                sum += term;
            }
            return sum;
        };
        const double invI0Beta = 1.0 / bessel(beta);
        const auto h = [&](int t) {
            const double x = (t - centre) / kPhases;
            const double sinc = x == 0.0 ? 1.0 : std::sin(kPi * x) / (kPi * x);
            const double r = (t - centre) / centre;
            return sinc * bessel(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) * invI0Beta;
        };
        for (int r = 1; r < kPhases; ++r)
            for (int j = 0; j < kWidth; ++j) {
                const int m = kWidth - 1 - j;
                const int t = r + kPhases * m;
                taps_[static_cast<std::size_t>(r - 1)][static_cast<std::size_t>(j)] =
                    t < length ? static_cast<float>(h(t)) : 0.0f;
            }
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        for (auto& h : history_)
            for (auto& x : h)
                x = 0.0f;
        pos_ = 0;
    }

    double process(double left, double right) noexcept HBA_NONBLOCKING {
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
        pos_ = pos_ + 1 == kWidth ? 0 : pos_ + 1;
        const std::size_t w = static_cast<std::size_t>(pos_);
        history_[0][w] = history_[0][w + kWidth] = static_cast<float>(std::isfinite(left) ? left : 0.0);
        history_[1][w] = history_[1][w + kWidth] = static_cast<float>(std::isfinite(right) ? right : 0.0);
        const auto* l = history_[0].data() + w + 1;
        const auto* r = history_[1].data() + w + 1;
        constexpr auto centre = kWidth - 1 - kDelay;
        float peak = std::max(std::abs(l[centre]), std::abs(r[centre]));
        // The six sums are independent. Interleave them without reordering a single FIR's taps.
        std::array<float, kPhases - 1> leftSum{}, rightSum{};
        for (std::size_t j = 0; j < kWidth; ++j) {
            for (std::size_t phase = 0; phase < taps_.size(); ++phase) {
                leftSum[phase] += taps_[phase][j] * l[j];
                rightSum[phase] += taps_[phase][j] * r[j];
            }
        }
        for (std::size_t phase = 0; phase < taps_.size(); ++phase) {
            peak = std::max(peak, std::abs(leftSum[phase]));
            peak = std::max(peak, std::abs(rightSum[phase]));
        }
        return peak;
    }

    double processMono(double sample) noexcept HBA_NONBLOCKING {
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
        pos_ = pos_ + 1 == kWidth ? 0 : pos_ + 1;
        const std::size_t w = static_cast<std::size_t>(pos_);
        auto& h = history_[0];
        h[w] = h[w + kWidth] = static_cast<float>(std::isfinite(sample) ? sample : 0.0);
        const float* window = h.data() + w + 1;
        float peak = std::abs(window[kWidth - 1 - kDelay]);
        for (const auto& phase : taps_) {
            float v = 0.0f;
            for (std::size_t j = 0; j < kWidth; ++j)
#if defined(__FP_FAST_FMAF)
                v = std::fma(phase[j], window[j], v);
#else
                v += phase[j] * window[j];
#endif
            peak = std::max(peak, std::abs(v));
        }
        return peak;
    }

  private:
    std::array<std::array<float, kWidth>, kPhases - 1> taps_{};
    std::array<std::array<float, 2 * kWidth + 1>, 2> history_{};
    int pos_ = 0;
};

class Limiter {
  public:
    static constexpr double kLookaheadSeconds = 0.0015;
    static constexpr double kReleaseSeconds = 0.08;
    static constexpr double kMarginDb = 0.05;
    static constexpr std::size_t kMaxDelayed = 4;

    void prepare(double sampleRate, double releaseSeconds = kReleaseSeconds) {
        const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 1.0) : 48000.0;
        const double rel = std::isfinite(releaseSeconds) ? std::max(releaseSeconds, 1.0e-6) : kReleaseSeconds;
        lookahead_ = std::max(1, static_cast<int>(std::lround(kLookaheadSeconds * sr)));
        delay_ = lookahead_ - 1 + TruePeakDetector::kDelay;
        for (auto& d : delays_)
            d.prepare(delay_);
        hold_.prepare(lookahead_);
        box_.assign(static_cast<std::size_t>(lookahead_), 1.0);
        releaseCoef_ = onePoleCoef(rel, 1.0 / sr);
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        for (auto& d : delays_)
            d.clear();
        detector_.reset();
        hold_.reset();
        for (auto& x : box_)
            x = 1.0;
        boxSum_ = static_cast<double>(lookahead_);
        boxPos_ = 0;
        released_ = 1.0;
        previousRequired_ = 1.0;
        gain_ = 1.0;
    }

    int latency() const noexcept HBA_NONBLOCKING { return delay_; }
    double gain() const noexcept HBA_NONBLOCKING { return gain_; }

    template <std::size_t N>
    void process(double& left, double& right, std::array<double, N>& delayed, double ceiling,
                 double amount) noexcept HBA_NONBLOCKING {
        static_assert(N <= kMaxDelayed);
        if (box_.empty())
            return;
        if (!std::isfinite(left))
            left = 0.0;
        if (!std::isfinite(right))
            right = 0.0;
        const double safeCeiling = std::isfinite(ceiling) ? std::max(1.0e-6, ceiling) : 1.0;
        const double target = safeCeiling * marginGain_;
        const double peak = detector_.process(left, right);
        const double required = peak > target ? target / peak : 1.0;
        const double covering = std::min(required, previousRequired_);
        previousRequired_ = required;

        const double held = hold_.process(covering);
        released_ = held < released_ ? held : released_ + releaseCoef_ * (held - released_);

        boxSum_ += released_ - box_[static_cast<std::size_t>(boxPos_)];
        box_[static_cast<std::size_t>(boxPos_)] = released_;
        boxPos_ = boxPos_ + 1 == lookahead_ ? 0 : boxPos_ + 1;
        if (boxPos_ == 0) {
            // Periodically re-sum to eliminate accumulated floating-point drift.
            double exact = 0.0;
            for (double v : box_)
                exact += v;
            boxSum_ = exact;
        }
        const double smooth = std::clamp(boxSum_ / lookahead_, 0.0, 1.0);

        const double safeAmount = std::isfinite(amount) ? std::clamp(amount, 0.0, 1.0) : 1.0;
        gain_ = 1.0 - safeAmount * (1.0 - smooth);
        left = delays_[0].process(left) * gain_;
        right = delays_[1].process(right) * gain_;
        for (std::size_t i = 0; i < N; ++i)
            delayed[i] = delays_[2 + i].process(delayed[i]);
    }

    void process(double& left, double& right, double ceiling, double amount) noexcept HBA_NONBLOCKING {
        std::array<double, 0> none{};
        process(left, right, none, ceiling, amount);
    }

  private:
    double marginGain_ = dbToGain(-kMarginDb);
    TruePeakDetector detector_;
    MovingMinimum hold_;
    std::array<DelayLine<double>, 2 + kMaxDelayed> delays_{};
    std::vector<double> box_;
    double boxSum_ = 1.0;
    int boxPos_ = 0;
    int lookahead_ = 1;
    int delay_ = 0;
    double releaseCoef_ = 1.0;
    double released_ = 1.0;
    double previousRequired_ = 1.0;
    double gain_ = 1.0;
};

class MultiShaperAdaa2 {
  public:
    void reset() noexcept HBA_NONBLOCKING {
        fold_.reset();
        sine_.reset();
        tube_.reset();
        buchla_.reset();
        clip_.reset();
        parabolic_.reset();
        asymSoft_.reset();
        asymTube_.reset();
        wrap_.reset();
        rectifier_.reset();
        bounce_.reset();
        tape_.reset();
        soft_.reset();
        x1_ = 0.0;
        u1_ = 0.0;
        u2_ = 0.0;
        offset1_ = 0.0;
        offset2_ = 0.0;
        activeTo_ = ShaperModel::fold;
        activeFrom_ = ShaperModel::fold;
        primed_ = false;
    }

    // Advances the 1-sample dry alignment register while bypassing shaping.
    double bypass(double x) noexcept HBA_NONBLOCKING {
        const double dry = x1_;
        x1_ = x;
        primed_ = false;
        return dry;
    }

    // Processes `u = gain * x + offset` with crossfade `mix` (0 = `from`, 1 = `to`),
    // returning both the centroid-bias-cancelled shaped output and exact 1-sample dry.
    double process(double x, double gain, double offset, ShaperModel from, ShaperModel to, double mix,
                   double& outDry) noexcept HBA_NONBLOCKING {
        const double dry = x1_;
        x1_ = x;
        outDry = dry;
        const double u = gain * x + offset;

        if (!primed_) {
            activeTo_ = to;
            activeFrom_ = from;
            u1_ = gain * dry + offset;
            u2_ = u1_;
            offset1_ = offset;
            offset2_ = offset;
            primeModel(to, u1_, u2_);
            if (mix < 1.0 && from != to)
                primeModel(from, u1_, u2_);
            primed_ = true;
        } else {
            const ShaperModel prevTo = activeTo_;
            const ShaperModel prevFrom = activeFrom_;
            if (to != prevTo) {
                if (to != prevFrom)
                    primeModel(to, u1_, u2_);
                activeTo_ = to;
            }
            if (mix < 1.0 && from != prevFrom) {
                if (from != prevTo && from != to)
                    primeModel(from, u1_, u2_);
                activeFrom_ = from;
            }
        }

        const double offsetCentroid = (offset + offset1_ + offset2_) * (1.0 / 3.0);
        double wet = tickModel(to, u) - evalShaper(to, offsetCentroid);
        if (mix < 1.0 && from != to) {
            const double wetFrom = tickModel(from, u) - evalShaper(from, offsetCentroid);
            wet = mix * wet + (1.0 - mix) * wetFrom;
        } else {
            activeFrom_ = activeTo_;
        }

        u2_ = u1_;
        u1_ = u;
        offset2_ = offset1_;
        offset1_ = offset;
        return wet;
    }

  private:
    void primeModel(ShaperModel model, double u1, double u2) noexcept HBA_NONBLOCKING {
        switch (model) {
        case ShaperModel::fold:
            fold_.prime(u1, u2);
            return;
        case ShaperModel::sine:
            sine_.prime(u1, u2);
            return;
        case ShaperModel::tube:
            tube_.prime(u1, u2);
            return;
        case ShaperModel::buchla:
            buchla_.prime(u1, u2);
            return;
        case ShaperModel::clip:
            clip_.prime(u1, u2);
            return;
        case ShaperModel::parabolic:
            parabolic_.prime(u1, u2);
            return;
        case ShaperModel::asymSoft:
            asymSoft_.prime(u1, u2);
            return;
        case ShaperModel::asymTube:
            asymTube_.prime(u1, u2);
            return;
        case ShaperModel::wrap:
            wrap_.prime(u1, u2);
            return;
        case ShaperModel::rectifier:
            rectifier_.prime(u1, u2);
            return;
        case ShaperModel::bounce:
            bounce_.prime(u1, u2);
            return;
        case ShaperModel::tape:
            tape_.prime(u1, u2);
            return;
        case ShaperModel::soft:
            soft_.prime(u1, u2);
            return;
        }
    }

    double tickModel(ShaperModel model, double u) noexcept HBA_NONBLOCKING {
        switch (model) {
        case ShaperModel::fold:
            return fold_.process(u);
        case ShaperModel::sine:
            return sine_.process(u);
        case ShaperModel::tube:
            return tube_.process(u);
        case ShaperModel::buchla:
            return buchla_.process(u);
        case ShaperModel::clip:
            return clip_.process(u);
        case ShaperModel::parabolic:
            return parabolic_.process(u);
        case ShaperModel::asymSoft:
            return asymSoft_.process(u);
        case ShaperModel::asymTube:
            return asymTube_.process(u);
        case ShaperModel::wrap:
            return wrap_.process(u);
        case ShaperModel::rectifier:
            return rectifier_.process(u);
        case ShaperModel::bounce:
            return bounce_.process(u);
        case ShaperModel::tape:
            return tape_.process(u);
        case ShaperModel::soft:
            return soft_.process(u);
        }
        return u;
    }

    Adaa2<TriangleFoldShaper> fold_{};
    Adaa2<SineFoldShaper> sine_{};
    Adaa2<TanhShaper> tube_{};
    Adaa2<Buchla259Shaper> buchla_{};
    Adaa2<HardClipShaper> clip_{};
    Adaa2<ParabolicClipShaper> parabolic_{};
    Adaa2<AsymSoftShaper> asymSoft_{};
    Adaa2<AsymMiddleShaper> asymTube_{};
    Adaa2<ModuloWrapShaper> wrap_{};
    Adaa2<RectifierShaper> rectifier_{};
    Adaa2<SoftBounceShaper> bounce_{};
    Adaa2<TapeShaper> tape_{};
    Adaa2<SoftShaper> soft_{};

    double x1_ = 0.0;
    double u1_ = 0.0;
    double u2_ = 0.0;
    double offset1_ = 0.0;
    double offset2_ = 0.0;
    ShaperModel activeTo_ = ShaperModel::fold;
    ShaperModel activeFrom_ = ShaperModel::fold;
    bool primed_ = false;
};

inline std::array<float, 3> stnFuzzyMasks(float mH, float mV, float focus01) noexcept {
    const float eps = 1.0e-12f;
    const float denom = mH + mV + eps;
    const float rS = mH / denom;
    const float rT = mV / denom;
    const float f = std::clamp(focus01, 0.0f, 1.0f);
    const float beta1 = 0.62f + 0.14f * f;
    const float beta2 = 0.84f + 0.08f * f;
    const float span = std::max(beta2 - beta1, 0.04f);
    const auto raisedCos = [&](float r) noexcept -> float {
        if (r <= beta1)
            return 0.0f;
        if (r >= beta2)
            return 1.0f;
        const float u = (r - beta1) / span;
        return 0.5f - 0.5f * std::cos(static_cast<float>(kPi) * u);
    };
    float mS = raisedCos(rS);
    float mT = raisedCos(rT);
    const float stSum = mS + mT;
    if (stSum > 1.0f) {
        const float inv = 1.0f / stSum;
        mS *= inv;
        mT *= inv;
    }
    const float mN = std::max(0.0f, 1.0f - mS - mT);
    return {mS, mT, mN};
}

template <int MaxN = 2048> class RealFft {
  public:
    static constexpr int kDefaultSize = MaxN < 1024 ? MaxN : 1024;

    RealFft() noexcept { prepare(kDefaultSize); }

    void prepare(int fftSize) noexcept {
        int n = 64;
        while (n < fftSize && n < MaxN)
            n <<= 1;
        size_ = n;
        const int half = n / 2;
        invSize_ = 1.0f / static_cast<float>(n);
        int bits = 0;
        for (int tmp = n; tmp > 1; tmp >>= 1)
            ++bits;
        swapCount_ = 0;
        for (int i = 0; i < n; ++i) {
            int rev = 0;
            int x = i;
            for (int b = 0; b < bits; ++b) {
                rev = (rev << 1) | (x & 1);
                x >>= 1;
            }
            if (i < rev)
                swaps_[static_cast<std::size_t>(swapCount_++)] = {static_cast<std::uint16_t>(i),
                                                                  static_cast<std::uint16_t>(rev)};
        }
        for (int k = 0; k < half; ++k) {
            const double angle = -hba::dsp::kTwoPi * static_cast<double>(k) / static_cast<double>(n);
            twiddleRe_[static_cast<std::size_t>(k)] = static_cast<float>(std::cos(angle));
            twiddleIm_[static_cast<std::size_t>(k)] = static_cast<float>(std::sin(angle));
        }
    }

    int size() const noexcept { return size_; }
    int numBins() const noexcept { return size_ / 2 + 1; }

    void transformComplex(float* re, float* im, bool inverse) const noexcept {
        const int n = size_;
        for (int t = 0; t < swapCount_; ++t) {
            const auto [i, j] = swaps_[static_cast<std::size_t>(t)];
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
        const float imSign = inverse ? -1.0f : 1.0f;
        const auto stage = [&](int len) noexcept {
            const int halfLen = len >> 1;
            const int stride = n / len;
            for (int start = 0; start < n; start += len) {
                int twIdx = 0;
                for (int k = 0; k < halfLen; ++k) {
                    const float wr = twiddleRe_[static_cast<std::size_t>(twIdx)];
                    const float wi = imSign * twiddleIm_[static_cast<std::size_t>(twIdx)];
                    twIdx += stride;
                    const int even = start + k;
                    const int odd = even + halfLen;
                    const float orVal = re[odd];
                    const float oiVal = im[odd];
                    const float tr = wr * orVal - wi * oiVal;
                    const float ti = wr * oiVal + wi * orVal;
                    re[odd] = re[even] - tr;
                    im[odd] = im[even] - ti;
                    re[even] += tr;
                    im[even] += ti;
                }
            }
        };
        stage(2);
        stage(4);
        stage(8);
        for (int len = 16; len <= n; len <<= 1)
            stage(len);
        if (inverse) {
            const float scale = invSize_;
            for (int i = 0; i < n; ++i) {
                re[i] *= scale;
                im[i] *= scale;
            }
        }
    }

    void forwardStereo(const float* timeL, const float* timeR, float* reL, float* imL, float* reR, float* imR,
                       float* scratchRe, float* scratchIm) const noexcept {
        for (int i = 0; i < size_; ++i) {
            scratchRe[i] = timeL[i];
            scratchIm[i] = timeR[i];
        }
        transformComplex(scratchRe, scratchIm, false);
        const int half = size_ / 2;
        reL[0] = scratchRe[0];
        imL[0] = 0.0f;
        reR[0] = scratchIm[0];
        imR[0] = 0.0f;
        reL[half] = scratchRe[half];
        imL[half] = 0.0f;
        reR[half] = scratchIm[half];
        imR[half] = 0.0f;
        for (int k = 1; k < half; ++k) {
            const int nk = size_ - k;
            const float zr1 = scratchRe[k];
            const float zi1 = scratchIm[k];
            const float zr2 = scratchRe[nk];
            const float zi2 = scratchIm[nk];
            reL[k] = 0.5f * (zr1 + zr2);
            imL[k] = 0.5f * (zi1 - zi2);
            reR[k] = 0.5f * (zi1 + zi2);
            imR[k] = 0.5f * (zr2 - zr1);
        }
    }

    void inverseStereo(const float* reL, const float* imL, const float* reR, const float* imR, float* timeL,
                       float* timeR) const noexcept {
        const int half = size_ / 2;
        timeL[0] = reL[0];
        timeR[0] = reR[0];
        timeL[half] = reL[half];
        timeR[half] = reR[half];
        for (int k = 1; k < half; ++k) {
            const int nk = size_ - k;
            const float rl = reL[k];
            const float il = imL[k];
            const float rr = reR[k];
            const float ir = imR[k];
            timeL[k] = rl - ir;
            timeR[k] = il + rr;
            timeL[nk] = rl + ir;
            timeR[nk] = rr - il;
        }
        transformComplex(timeL, timeR, true);
    }

  private:
    int swapCount_ = 0;
    int size_ = kDefaultSize;
    float invSize_ = 1.0f / static_cast<float>(kDefaultSize);
    struct Swap {
        std::uint16_t first, second;
    };
    std::array<Swap, MaxN / 2> swaps_{};
    std::array<float, MaxN / 2> twiddleRe_{};
    std::array<float, MaxN / 2> twiddleIm_{};
};

template <int MaxN = 2048> class StereoStft {
  public:
    static constexpr int kMaxBins = MaxN / 2 + 1;
    static constexpr int kDefaultSize = MaxN < 1024 ? MaxN : 1024;
    struct FrameBuffers {
        float* reL = nullptr;
        float* imL = nullptr;
        float* reR = nullptr;
        float* imR = nullptr;
        const float* scReL = nullptr;
        const float* scImL = nullptr;
        const float* scReR = nullptr;
        const float* scImR = nullptr;
        int numBins = 0;
        int fftSize = 0;
        int hopSize = 0;
        bool hasSidechain = false;
    };
    StereoStft() noexcept { prepare(kDefaultSize); }
    void prepare(int fftSize) noexcept {
        fft_.prepare(fftSize);
        size_ = fft_.size();
        hop_ = size_ / 4;
        mask_ = size_ - 1;
        const double invN = 1.0 / static_cast<double>(size_);
        for (int i = 0; i < size_; ++i) {
            const float w =
                static_cast<float>(0.5 * (1.0 - std::cos(hba::dsp::kTwoPi * static_cast<double>(i) * invN)));
            anaWin_[static_cast<std::size_t>(i)] = w;
            synWin_[static_cast<std::size_t>(i)] = w * (2.0f / 3.0f);
        }
        reset();
    }
    void reset() noexcept {
        for (auto* a : {&inL_, &inR_, &scInL_, &scInR_, &outL_, &outR_})
            for (auto& x : *a)
                x = 0.0f;
        pos_ = 0;
        hopCounter_ = 0;
    }
    template <typename FrameFn>
    void processSample(float inL, float inR, float scL, float scR, bool analyzeSidechain, float& outL, float& outR,
                       FrameFn&& processFrame) noexcept {
        const auto p = static_cast<std::size_t>(pos_);
        outL = outL_[p];
        outR = outR_[p];
        outL_[p] = 0.0f;
        outR_[p] = 0.0f;
        inL_[p] = std::isfinite(inL) ? inL : 0.0f;
        inR_[p] = std::isfinite(inR) ? inR : 0.0f;
        scInL_[p] = std::isfinite(scL) ? scL : 0.0f;
        scInR_[p] = std::isfinite(scR) ? scR : 0.0f;
        pos_ = (pos_ + 1) & mask_;
        ++hopCounter_;
        if (hopCounter_ >= hop_) {
            hopCounter_ = 0;
            for (int i = 0; i < size_; ++i) {
                const auto idx = static_cast<std::size_t>((pos_ + i) & mask_);
                const float w = anaWin_[static_cast<std::size_t>(i)];
                timeL_[static_cast<std::size_t>(i)] = inL_[idx] * w;
                timeR_[static_cast<std::size_t>(i)] = inR_[idx] * w;
            }
            fft_.forwardStereo(timeL_.data(), timeR_.data(), reL_.data(), imL_.data(), reR_.data(), imR_.data(),
                               scratchRe_.data(), scratchIm_.data());
            if (analyzeSidechain) {
                for (int i = 0; i < size_; ++i) {
                    const auto idx = static_cast<std::size_t>((pos_ + i) & mask_);
                    const float w = anaWin_[static_cast<std::size_t>(i)];
                    timeL_[static_cast<std::size_t>(i)] = scInL_[idx] * w;
                    timeR_[static_cast<std::size_t>(i)] = scInR_[idx] * w;
                }
                fft_.forwardStereo(timeL_.data(), timeR_.data(), scReL_.data(), scImL_.data(), scReR_.data(),
                                   scImR_.data(), scratchRe_.data(), scratchIm_.data());
            }
            FrameBuffers fb{reL_.data(),
                            imL_.data(),
                            reR_.data(),
                            imR_.data(),
                            analyzeSidechain ? scReL_.data() : nullptr,
                            analyzeSidechain ? scImL_.data() : nullptr,
                            analyzeSidechain ? scReR_.data() : nullptr,
                            analyzeSidechain ? scImR_.data() : nullptr,
                            fft_.numBins(),
                            size_,
                            hop_,
                            analyzeSidechain};
            processFrame(fb);
            fft_.inverseStereo(reL_.data(), imL_.data(), reR_.data(), imR_.data(), timeL_.data(), timeR_.data());
            for (int i = 0; i < size_; ++i) {
                const auto idx = static_cast<std::size_t>((pos_ + i) & mask_);
                const float w = synWin_[static_cast<std::size_t>(i)];
                outL_[idx] += timeL_[static_cast<std::size_t>(i)] * w;
                outR_[idx] += timeR_[static_cast<std::size_t>(i)] * w;
            }
        }
    }

  private:
    RealFft<MaxN> fft_{};
    int size_ = kDefaultSize, hop_ = kDefaultSize / 4, mask_ = kDefaultSize - 1, pos_ = 0, hopCounter_ = 0;
    std::array<float, MaxN> anaWin_{}, synWin_{}, inL_{}, inR_{}, scInL_{}, scInR_{}, outL_{}, outR_{};
    std::array<float, MaxN> timeL_{}, timeR_{}, scratchRe_{}, scratchIm_{};
    std::array<float, kMaxBins> reL_{}, imL_{}, reR_{}, imR_{}, scReL_{}, scImL_{}, scReR_{}, scImR_{};
};

} // namespace before

namespace {

std::uint64_t bits(double x) { return std::bit_cast<std::uint64_t>(x); }
std::uint32_t bits(float x) { return std::bit_cast<std::uint32_t>(x); }

// Random passages at levels from -100 to +12 dBFS between silence, full-scale squares, denormals, values a float
// cannot hold, and NaN and infinity.
std::vector<double> hostile(std::size_t n, std::uint64_t seed) {
    std::mt19937_64 rng(seed);
    std::uniform_real_distribution<double> unit(-1.0, 1.0);
    std::vector<double> x(n);
    double level = 1.0;
    for (std::size_t i = 0; i < n; ++i) {
        if (i % 1024 == 0)
            level = std::pow(10.0, (-100.0 + 112.0 * 0.5 * (unit(rng) + 1.0)) / 20.0);
        x[i] = unit(rng) * level;
        switch ((i / 1024) % 9) {
        case 1:
            x[i] = 0.0;
            break;
        case 3:
            x[i] = (i / 7) % 2 ? 1.0 : -1.0;
            break;
        case 5:
            x[i] = unit(rng) * 1.0e-41;
            break;
        case 7:
            if (i % 97 == 0)
                x[i] = std::numeric_limits<double>::quiet_NaN();
            else if (i % 89 == 0)
                x[i] = i % 2 ? std::numeric_limits<double>::infinity() : -std::numeric_limits<double>::infinity();
            else if (i % 83 == 0)
                x[i] = i % 2 ? 1.0e300 : -3.4e38;
            else if (i % 79 == 0)
                x[i] = 5.0e-310;
            break;
        default:
            break;
        }
    }
    return x;
}

} // namespace

TEST_CASE("The true-peak detector plays the bits it played before, stereo and mono, through resets", "[dsp]") {
    constexpr std::size_t n = 120000;
    const auto left = hostile(n, 11);
    const auto right = hostile(n, 12);
    before::TruePeakDetector oldStereo, oldMono;
    hba::dsp::TruePeakDetector newStereo, newMono;
    std::size_t stereoDiffs = 0, monoDiffs = 0, firstDiff = n;
    for (std::size_t i = 0; i < n; ++i) {
        if (i % 25013 == 25012) {
            oldStereo.reset();
            newStereo.reset();
        }
        if (i % 31019 == 31018) {
            oldMono.reset();
            newMono.reset();
        }
        if (bits(oldStereo.process(left[i], right[i])) != bits(newStereo.process(left[i], right[i]))) {
            ++stereoDiffs;
            firstDiff = std::min(firstDiff, i);
        }
        if (bits(oldMono.processMono(right[i])) != bits(newMono.processMono(right[i]))) {
            ++monoDiffs;
            firstDiff = std::min(firstDiff, i);
        }
    }
    CAPTURE(firstDiff);
    CHECK(stereoDiffs == 0);
    CHECK(monoDiffs == 0);

    std::vector<float> interleaved(2 * 4096);
    for (std::size_t i = 0; i < interleaved.size(); ++i)
        interleaved[i] = static_cast<float>(left[30000 + i]);
    double oldPeak = 0.0;
    before::TruePeakDetector meter;
    for (std::size_t i = 1; i < interleaved.size(); i += 2)
        oldPeak = std::max(oldPeak, meter.process(interleaved[i - 1], interleaved[i]));
    for (int i = 0; i < before::TruePeakDetector::kWidth; ++i)
        oldPeak = std::max(oldPeak, meter.process(0.0, 0.0));
    CHECK(bits(hba::dsp::stereoTruePeak(interleaved)) == bits(oldPeak));
}

TEST_CASE("The limiter preserves the dry and side delays and scales linked attenuation exactly", "[dsp]") {
    constexpr std::size_t n = 60000;
    const auto left = hostile(n, 21);
    const auto right = hostile(n, 22);
    before::Limiter oldLimiter;
    hba::dsp::Limiter newLimiter, full;
    oldLimiter.prepare(48000.0);
    newLimiter.prepare(48000.0);
    full.prepare(48000.0);
    REQUIRE(newLimiter.latency() == oldLimiter.latency());
    std::size_t diffs = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (i == 41234) {
            oldLimiter.reset();
            newLimiter.reset();
            full.reset();
        }
        double oldL = left[i], oldR = right[i], newL = left[i], newR = right[i];
        std::array<double, 1> oldSide{left[n - 1 - i]}, newSide{left[n - 1 - i]};
        oldLimiter.process(oldL, oldR, oldSide, 0.5, 0.0);
        double fullL = left[i], fullR = right[i];
        full.process(fullL, fullR, 0.5, 1.0);
        newLimiter.process(newL, newR, newSide, 0.5, 0.8);
        const double gain = 1.0 - 0.8 * (1.0 - full.gain());
        diffs += bits(oldL * gain) != bits(newL) || bits(oldR * gain) != bits(newR) ||
                 bits(oldSide[0]) != bits(newSide[0]) || bits(gain) != bits(newLimiter.gain());
    }
    CHECK(diffs == 0);
}

TEST_CASE("The shaper switcher plays the bits it played before through every model, crossfade and offset", "[dsp]") {
    using hba::dsp::ShaperModel;
    constexpr int models = 13;
    std::mt19937_64 rng(31);
    std::uniform_real_distribution<double> unit(-1.0, 1.0);
    before::MultiShaperAdaa2 oldShaper;
    hba::dsp::MultiShaperAdaa2 newShaper;
    oldShaper.reset();
    newShaper.reset();
    ShaperModel from = ShaperModel::tube, to = ShaperModel::tube;
    double mix = 1.0, gain = 1.0, offset = 0.0;
    std::size_t diffs = 0, checked = 0;
    for (int i = 0; i < 200000; ++i) {
        // Models change while the offset holds still, and change back within a crossfade every other passage.
        if (i % 4000 == 2500 || (i % 8000 == 2700)) {
            std::swap(from, to);
            if (i % 4000 == 2500)
                to = static_cast<ShaperModel>((i / 4000 + 5) % models);
            mix = 0.0;
        }
        if (i % 4000 == 0)
            gain = std::pow(10.0, 1.5 * (unit(rng) + 1.0) - 1.0);
        if (i % 4000 < 900) {
            offset = 0.6 * unit(rng);
        } else if (i % 4000 == 2000) {
            offset = -offset;
        } else if (i % 4000 == 3100) {
            offset = std::numeric_limits<double>::quiet_NaN();
        } else if (i % 4000 == 3101) {
            offset = 0.25;
        }
        mix = std::min(1.0, mix + 1.0 / 240.0);
        double x = unit(rng) * (i % 5000 < 300 ? 1.0e-3 : 1.5);
        if (i % 9973 == 0)
            x = std::numeric_limits<double>::infinity();
        if (i % 17011 == 17010) {
            oldShaper.reset();
            newShaper.reset();
        }
        if (i % 6007 < 40) {
            diffs += bits(oldShaper.bypass(x)) != bits(newShaper.bypass(x));
            ++checked;
            continue;
        }
        double oldDry = 0.0, newDry = 0.0;
        const double oldWet = oldShaper.process(x, gain, offset, from, to, mix, oldDry);
        const double newWet = newShaper.process(x, gain, offset, from, to, mix, newDry);
        diffs += bits(oldWet) != bits(newWet) || bits(oldDry) != bits(newDry);
        ++checked;
    }
    CHECK(checked == 200000);
    CHECK(diffs == 0);
}

TEST_CASE("RealFft plays the bits it played before across all sizes, directions and stereo packing", "[dsp]") {
    auto oldFft = std::make_unique<before::RealFft<65536>>();
    auto newFft = std::make_unique<hba::dsp::RealFft<65536>>();
    std::mt19937_64 rng(51);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);

    for (const int n : {64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536}) {
        oldFft->prepare(n);
        newFft->prepare(n);
        REQUIRE(oldFft->size() == newFft->size());
        const auto sz = static_cast<std::size_t>(n);
        const auto bins = static_cast<std::size_t>(n / 2 + 1);

        // 1. In-place complex forward and inverse transform.
        std::vector<float> oldRe(sz), oldIm(sz), newRe(sz), newIm(sz);
        for (std::size_t i = 0; i < sz; ++i) {
            oldRe[i] = newRe[i] = unit(rng) * (i % 19 == 0 ? 1.0e-3f : 1.5f);
            oldIm[i] = newIm[i] = unit(rng) * (i % 23 == 0 ? 0.0f : 1.5f);
        }
        oldFft->transformComplex(oldRe.data(), oldIm.data(), false);
        newFft->transformComplex(newRe.data(), newIm.data(), false);
        std::size_t fwdComplexDiffs = 0;
        for (std::size_t i = 0; i < sz; ++i)
            fwdComplexDiffs += bits(oldRe[i]) != bits(newRe[i]) || bits(oldIm[i]) != bits(newIm[i]);

        oldFft->transformComplex(oldRe.data(), oldIm.data(), true);
        newFft->transformComplex(newRe.data(), newIm.data(), true);
        std::size_t invComplexDiffs = 0;
        for (std::size_t i = 0; i < sz; ++i)
            invComplexDiffs += bits(oldRe[i]) != bits(newRe[i]) || bits(oldIm[i]) != bits(newIm[i]);

        // 2. Stereo forward and inverse (including aliased stereo inputs as SpectralEngine passes).
        std::vector<float> inL(sz), inR(sz), scRe(sz), scIm(sz);
        for (std::size_t i = 0; i < sz; ++i) {
            inL[i] = unit(rng);
            inR[i] = unit(rng);
        }
        std::vector<float> oReL(bins), oImL(bins), oReR(bins), oImR(bins);
        std::vector<float> nReL(bins), nImL(bins), nReR(bins), nImR(bins);
        oldFft->forwardStereo(inL.data(), inR.data(), oReL.data(), oImL.data(), oReR.data(), oImR.data(), scRe.data(),
                              scIm.data());
        newFft->forwardStereo(inL.data(), inR.data(), nReL.data(), nImL.data(), nReR.data(), nImR.data(), scRe.data(),
                              scIm.data());
        std::size_t fwdStereoDiffs = 0;
        for (std::size_t k = 0; k < bins; ++k)
            fwdStereoDiffs += bits(oReL[k]) != bits(nReL[k]) || bits(oImL[k]) != bits(nImL[k]) ||
                              bits(oReR[k]) != bits(nReR[k]) || bits(oImR[k]) != bits(nImR[k]);

        std::vector<float> oOutL(sz), oOutR(sz), nOutL(sz), nOutR(sz);
        oldFft->inverseStereo(oReL.data(), oImL.data(), oReR.data(), oImR.data(), oOutL.data(), oOutR.data());
        newFft->inverseStereo(nReL.data(), nImL.data(), nReR.data(), nImR.data(), nOutL.data(), nOutR.data());
        std::size_t invStereoDiffs = 0;
        for (std::size_t i = 0; i < sz; ++i)
            invStereoDiffs += bits(oOutL[i]) != bits(nOutL[i]) || bits(oOutR[i]) != bits(nOutR[i]);

        // Aliased L==R inverse stereo.
        oldFft->inverseStereo(oReL.data(), oImL.data(), oReL.data(), oImL.data(), oOutL.data(), oOutR.data());
        newFft->inverseStereo(nReL.data(), nImL.data(), nReL.data(), nImL.data(), nOutL.data(), nOutR.data());
        for (std::size_t i = 0; i < sz; ++i)
            invStereoDiffs += bits(oOutL[i]) != bits(nOutL[i]) || bits(oOutR[i]) != bits(nOutR[i]);

        // Aliased forwardStereo (scratchRe == timeL).
        std::vector<float> aL = inL, aR = inR, bL = inL, bR = inR;
        oldFft->forwardStereo(aL.data(), aR.data(), oReL.data(), oImL.data(), oReR.data(), oImR.data(), aL.data(),
                              aR.data());
        newFft->forwardStereo(bL.data(), bR.data(), nReL.data(), nImL.data(), nReR.data(), nImR.data(), bL.data(),
                              bR.data());
        for (std::size_t k = 0; k < bins; ++k)
            fwdStereoDiffs += bits(oReL[k]) != bits(nReL[k]) || bits(oImL[k]) != bits(nImL[k]) ||
                              bits(oReR[k]) != bits(nReR[k]) || bits(oImR[k]) != bits(nImR[k]);

        CAPTURE(n, fwdComplexDiffs, invComplexDiffs, fwdStereoDiffs, invStereoDiffs);
        CHECK(fwdComplexDiffs == 0);
        CHECK(invComplexDiffs == 0);
        CHECK(fwdStereoDiffs == 0);
        CHECK(invStereoDiffs == 0);
    }
}

TEST_CASE("StereoStft plays the bits it played before through wraps, sidechain and resets", "[dsp]") {
    auto oldStft = std::make_unique<before::StereoStft<4096>>();
    auto newStft = std::make_unique<hba::dsp::StereoStft<4096>>();
    std::mt19937_64 rng(61);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);

    for (const int fftSize : {256, 1024, 4096}) {
        oldStft->prepare(fftSize);
        newStft->prepare(fftSize);
        const int frames = fftSize * 3 + 137;
        std::size_t outDiffs = 0, specDiffs = 0;
        const auto maxBins = static_cast<std::size_t>(fftSize / 2 + 1);
        std::vector<float> oSpec(maxBins * 4, 0.0f), nSpec(maxBins * 4, 0.0f);
        for (int i = 0; i < frames; ++i) {
            if (i == fftSize + 511) {
                oldStft->reset();
                newStft->reset();
            }
            float inL = unit(rng), inR = unit(rng), scL = unit(rng), scR = unit(rng);
            if (i % 997 == 0)
                inL = std::numeric_limits<float>::quiet_NaN();
            if (i % 1009 == 0)
                scR = std::numeric_limits<float>::infinity();
            const bool sc = (i / (fftSize / 4)) % 2 == 1;
            float oL = 0.0f, oR = 0.0f, nL = 0.0f, nR = 0.0f;
            std::size_t oLen = 0, nLen = 0;
            oldStft->processSample(inL, inR, scL, scR, sc, oL, oR, [&](auto& fb) noexcept {
                for (int k = 0; k < fb.numBins; ++k) {
                    const float g = 0.5f + 0.5f * static_cast<float>(k) / static_cast<float>(fb.numBins);
                    fb.reL[k] *= g;
                    fb.imL[k] *= g;
                    if (fb.hasSidechain) {
                        fb.reR[k] = 0.75f * fb.reR[k] + 0.25f * fb.scReR[k];
                        fb.imR[k] = 0.75f * fb.imR[k] + 0.25f * fb.scImR[k];
                    }
                    oSpec[oLen++] = fb.reL[k];
                    oSpec[oLen++] = fb.imR[k];
                }
            });
            newStft->processSample(inL, inR, scL, scR, sc, nL, nR, [&](auto& fb) noexcept {
                for (int k = 0; k < fb.numBins; ++k) {
                    const float g = 0.5f + 0.5f * static_cast<float>(k) / static_cast<float>(fb.numBins);
                    fb.reL[k] *= g;
                    fb.imL[k] *= g;
                    if (fb.hasSidechain) {
                        fb.reR[k] = 0.75f * fb.reR[k] + 0.25f * fb.scReR[k];
                        fb.imR[k] = 0.75f * fb.imR[k] + 0.25f * fb.scImR[k];
                    }
                    nSpec[nLen++] = fb.reL[k];
                    nSpec[nLen++] = fb.imR[k];
                }
            });
            outDiffs += bits(oL) != bits(nL) || bits(oR) != bits(nR);
            REQUIRE(oLen == nLen);
            for (std::size_t k = 0; k < oLen; ++k)
                specDiffs += bits(oSpec[k]) != bits(nSpec[k]);
        }
        CAPTURE(fftSize, outDiffs, specDiffs);
        CHECK(outDiffs == 0);
        CHECK(specDiffs == 0);
    }
}

TEST_CASE("A frame's spectrum has the same bits whether its transform follows the samples in or waits for the last",
          "[dsp]") {
    constexpr int maxN = 8192;
    auto fft = std::make_unique<hba::dsp::RealFft<maxN>>();
    auto oldFft = std::make_unique<before::RealFft<maxN>>();
    auto frames = std::make_unique<hba::dsp::FrameAnalysis<maxN>>();
    std::mt19937_64 rng(592);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);

    for (const int n : {64, 256, 1024, 8192}) {
        fft->prepare(n);
        oldFft->prepare(n);
        frames->prepare(n);
        const auto sz = static_cast<std::size_t>(n);
        const auto bins = sz / 2 + 1;
        std::vector<float> window(sz);
        for (std::size_t i = 0; i < sz; ++i)
            window[i] = static_cast<float>(0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * static_cast<double>(i) / n));
        std::vector<float> pastL(sz, 0.0f), pastR(sz, 0.0f);
        std::vector<float> oReL(bins), oImL(bins), oReR(bins), oImR(bins), nReL(bins), nImL(bins), nReR(bins),
            nImR(bins);
        std::vector<float> timeL(sz), timeR(sz);
        std::size_t diffs = 0;
        int whole = 0;
        int sinceReset = 0;
        for (int i = 0; i < 4 * n + 3 * n / 16; ++i) {
            // Once, part way into a hop whose transform has begun.
            if (i == 2 * n + 3 * n / 16) {
                frames->reset();
                std::fill(pastL.begin(), pastL.end(), 0.0f);
                std::fill(pastR.begin(), pastR.end(), 0.0f);
                sinceReset = 0;
            }
            const float l = unit(rng) * (i % 7 == 0 ? 0.0f : 1.0f);
            const float r = i % 501 == 500 ? std::numeric_limits<float>::quiet_NaN() : unit(rng);
            pastL.push_back(l);
            pastR.push_back(std::isfinite(r) ? r : 0.0f);
            // The caller stops and starts asking ahead at times that have nothing to do with the hop.
            const bool ahead = (i / (n / 5)) % 3 != 1;
            ++sinceReset;
            const bool isWhole = frames->push(*fft, window.data(), l, r, ahead);
            REQUIRE(isWhole == (sinceReset % (n / 4) == 0));
            if (!isWhole)
                continue;
            ++whole;
            for (std::size_t j = 0; j < sz; ++j) {
                timeL[j] = pastL[pastL.size() - sz + j] * window[j];
                timeR[j] = pastR[pastR.size() - sz + j] * window[j];
            }
            oldFft->forwardStereo(timeL.data(), timeR.data(), oReL.data(), oImL.data(), oReR.data(), oImR.data(),
                                  timeL.data(), timeR.data());
            frames->spectrum(*fft, window.data(), nReL.data(), nImL.data(), nReR.data(), nImR.data());
            for (std::size_t k = 0; k < bins; ++k)
                diffs += bits(oReL[k]) != bits(nReL[k]) || bits(oImL[k]) != bits(nImL[k]) ||
                         bits(oReR[k]) != bits(nReR[k]) || bits(oImR[k]) != bits(nImR[k]);
        }
        CAPTURE(n, whole);
        CHECK(whole >= 15);
        CHECK(diffs == 0);
    }
}

TEST_CASE("The inverse transform with a gain for each bin has the bits of scaling the spectrum first", "[dsp]") {
    constexpr int maxN = 8192;
    auto fft = std::make_unique<hba::dsp::RealFft<maxN>>();
    auto oldFft = std::make_unique<before::RealFft<maxN>>();
    std::mt19937_64 rng(593);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    for (const int n : {64, 128, 512, 2048, 8192}) {
        fft->prepare(n);
        oldFft->prepare(n);
        const auto sz = static_cast<std::size_t>(n);
        const auto bins = sz / 2 + 1;
        std::array<std::vector<float>, 4> spectrum, scaled;
        std::vector<float> gain(bins), oldL(sz), oldR(sz), newL(sz), newR(sz);
        for (std::size_t k = 0; k < bins; ++k)
            gain[k] = k % 11 == 0 ? 0.0f : std::abs(unit(rng));
        for (std::size_t part = 0; part < spectrum.size(); ++part) {
            spectrum[part].resize(bins);
            scaled[part].resize(bins);
            for (std::size_t k = 0; k < bins; ++k) {
                spectrum[part][k] = unit(rng);
                scaled[part][k] = spectrum[part][k] * gain[k];
            }
        }
        oldFft->inverseStereo(scaled[0].data(), scaled[1].data(), scaled[2].data(), scaled[3].data(), oldL.data(),
                              oldR.data());
        fft->inverseStereo(spectrum[0].data(), spectrum[1].data(), spectrum[2].data(), spectrum[3].data(), gain.data(),
                           newL.data(), newR.data());
        std::size_t diffs = 0;
        for (std::size_t i = 0; i < sz; ++i)
            diffs += bits(oldL[i]) != bits(newL[i]) || bits(oldR[i]) != bits(newR[i]);
        CAPTURE(n);
        CHECK(diffs == 0);
    }
}

TEST_CASE("The sine, transient and noise shares have the bits they had one bin at a time", "[dsp]") {
    std::mt19937_64 rng(594);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    constexpr std::size_t count = 4097;
    std::vector<float> overTime(count), overFrequency(count), noise(count);
    for (const float focus : {-0.5f, 0.0f, 0.35f, 1.0f, 2.0f}) {
        for (std::size_t k = 0; k < count; ++k) {
            overTime[k] = k % 17 == 0 ? 0.0f : unit(rng);
            // Silence, ties, and the medians a tone and a click have.
            overFrequency[k] = k % 17 == 0 ? 0.0f : k % 19 == 0 ? overTime[k] : unit(rng) * unit(rng);
        }
        std::vector<std::array<float, 3>> expected(count);
        for (std::size_t k = 0; k < count; ++k)
            expected[k] = before::stnFuzzyMasks(overTime[k], overFrequency[k], focus);
        std::size_t diffs = 0;
        for (std::size_t k = 0; k < count; ++k) {
            const auto one = hba::dsp::stnFuzzyMasks(overTime[k], overFrequency[k], focus);
            for (std::size_t part = 0; part < one.size(); ++part)
                diffs += bits(one[part]) != bits(expected[k][part]);
        }
        // Over the medians themselves, as the splitters call it.
        hba::dsp::stnMasks(overTime.data(), overFrequency.data(), count, focus, overTime.data(), overFrequency.data(),
                           noise.data());
        for (std::size_t k = 0; k < count; ++k)
            diffs += bits(overTime[k]) != bits(expected[k][0]) || bits(overFrequency[k]) != bits(expected[k][1]) ||
                     bits(noise[k]) != bits(expected[k][2]);
        CAPTURE(focus);
        CHECK(diffs == 0);
    }
}
