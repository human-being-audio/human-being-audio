// SPDX-License-Identifier: GPL-3.0-or-later
// Primitives made faster must play the same bits as the implementations they replaced, kept here as they were.
#include <hba/dsp/adaa.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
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

class LocalOversampler {
  public:
    static int localFactor(int domainFactor, int targetRate = kMaxOversampling) noexcept HBA_NONBLOCKING {
        const int dom =
            (domainFactor == 2 || domainFactor == 4 || domainFactor == 8 || domainFactor == 16) ? domainFactor : 1;
        const int target =
            (targetRate == 2 || targetRate == 4 || targetRate == 8 || targetRate == 16) ? targetRate : kMaxOversampling;
        return dom >= 2 && dom < target ? target / dom : 1;
    }

    void prepare(int domainFactor, int targetRate = kMaxOversampling) {
        domain_ =
            (domainFactor == 2 || domainFactor == 4 || domainFactor == 8 || domainFactor == 16) ? domainFactor : 1;
        factor_ = localFactor(domain_, targetRate);
        up4_.set_coefs(decimator_coefs::k4.data());
        up8_.set_coefs(decimator_coefs::k8.data());
        up16_.set_coefs(decimator_coefs::k16.data());
        down4_.set_coefs(decimator_coefs::k4.data());
        down8_.set_coefs(decimator_coefs::k8.data());
        down16_.set_coefs(decimator_coefs::k16.data());
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        up4_.clear_buffers();
        up8_.clear_buffers();
        up16_.clear_buffers();
        down4_.clear_buffers();
        down8_.clear_buffers();
        down16_.clear_buffers();
    }
    int factor() const noexcept HBA_NONBLOCKING { return factor_; }

    void up(float x, float* out) noexcept HBA_NONBLOCKING {
        out[0] = x;
        int n = 1;
        int rate = domain_;
        // Not zeroed: each pass reads only the n elements it has just copied in.
        std::array<float, kMaxOversampling> in;
        while (n < factor_) {
            rate *= 2;
            for (int i = 0; i < n; ++i)
                in[static_cast<std::size_t>(i)] = out[i];
            for (int i = 0; i < n; ++i) {
                const float v = in[static_cast<std::size_t>(i)];
                if (rate == 4)
                    halfBandUp(up4_, v, out + 2 * i);
                else if (rate == 8)
                    halfBandUp(up8_, v, out + 2 * i);
                else
                    halfBandUp(up16_, v, out + 2 * i);
            }
            n *= 2;
        }
    }

    float down(float* in) noexcept HBA_NONBLOCKING {
        int n = factor_;
        int rate = domain_ * factor_;
        while (n > 1) {
            for (int i = 0; i < n / 2; ++i) {
                if (rate == 4)
                    in[i] = halfBand(down4_, in + 2 * i);
                else if (rate == 8)
                    in[i] = halfBand(down8_, in + 2 * i);
                else
                    in[i] = halfBand(down16_, in + 2 * i);
            }
            n /= 2;
            rate /= 2;
        }
        return in[0];
    }

  private:
    int domain_ = 1, factor_ = 1;
    hiir::Upsampler2xFpu<5> up4_;
    hiir::Upsampler2xFpu<3> up8_;
    hiir::Upsampler2xFpu<2> up16_;
    hiir::Downsampler2xFpu<5> down4_;
    hiir::Downsampler2xFpu<3> down8_;
    hiir::Downsampler2xFpu<2> down16_;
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

TEST_CASE("The limiter plays the bits it played before", "[dsp]") {
    constexpr std::size_t n = 60000;
    const auto left = hostile(n, 21);
    const auto right = hostile(n, 22);
    before::Limiter oldLimiter;
    hba::dsp::Limiter newLimiter;
    oldLimiter.prepare(48000.0);
    newLimiter.prepare(48000.0);
    std::size_t diffs = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (i == 41234) {
            oldLimiter.reset();
            newLimiter.reset();
        }
        double oldL = left[i], oldR = right[i], newL = left[i], newR = right[i];
        std::array<double, 1> oldSide{left[n - 1 - i]}, newSide{left[n - 1 - i]};
        oldLimiter.process(oldL, oldR, oldSide, 0.5, 0.8);
        newLimiter.process(newL, newR, newSide, 0.5, 0.8);
        diffs += bits(oldL) != bits(newL) || bits(oldR) != bits(newR) || bits(oldSide[0]) != bits(newSide[0]) ||
                 bits(oldLimiter.gain()) != bits(newLimiter.gain());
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

TEST_CASE("The local oversampler lifts and lowers the bits it did before at every rate", "[dsp]") {
    std::mt19937_64 rng(41);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    for (const int domain : {1, 2, 4, 8, 16, 3}) {
        for (const int target : {2, 4, 8, 16, 5}) {
            before::LocalOversampler oldOs;
            hba::dsp::LocalOversampler newOs;
            oldOs.prepare(domain, target);
            newOs.prepare(domain, target);
            REQUIRE(oldOs.factor() == newOs.factor());
            std::array<float, hba::dsp::kMaxOversampling> oldUp{}, newUp{};
            std::size_t diffs = 0;
            for (int i = 0; i < 6000; ++i) {
                if (i == 3001) {
                    oldOs.reset();
                    newOs.reset();
                }
                float x = unit(rng) * (i % 1500 < 200 ? 1.0e-39f : 1.0f);
                if (i % 1201 == 0)
                    x = std::numeric_limits<float>::quiet_NaN();
                oldOs.up(x, oldUp.data());
                newOs.up(x, newUp.data());
                for (int k = 0; k < newOs.factor(); ++k)
                    diffs += bits(oldUp[static_cast<std::size_t>(k)]) != bits(newUp[static_cast<std::size_t>(k)]);
                diffs += bits(oldOs.down(oldUp.data())) != bits(newOs.down(newUp.data()));
            }
            CAPTURE(domain, target);
            CHECK(diffs == 0);
        }
    }
}
