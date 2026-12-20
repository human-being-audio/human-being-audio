// SPDX-License-Identifier: GPL-3.0-or-later
// C^2-smooth soft clippers and a 4x true-peak look-ahead limiter after
// Geraint Luff's design (https://signalsmith-audio.co.uk/writing/2022/limiter/).
#pragma once

#include <span>
#include <hba/dsp/control.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace hba::dsp {

// Identity below `knee`, then a C^2-smooth tanh shoulder asymptoting to `bound`. Non-finite input
// returns 0.
inline constexpr double kSoftClipKnee = 0.8;

inline double softClip(double x, double knee = kSoftClipKnee, double bound = 1.0) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(x))
        return 0.0;
    const double a = std::abs(x);
    if (a <= knee) return x;
    const double range = bound - knee;
    if (range <= 1.0e-12)
        return x < 0.0 ? -bound : bound;
    const double y = knee + range * std::tanh((a - knee) / range);
    return x < 0.0 ? -y : y;
}

// Linked stereo soft clip using a single gain derived from max(|L|, |R|).
inline double softClipLinked(double& left, double& right, double knee = kSoftClipKnee,
                             double bound = 1.0) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(left))
        left = 0.0;
    if (!std::isfinite(right))
        right = 0.0;
    const double peak = std::max(std::abs(left), std::abs(right));
    if (peak <= knee)
        return 1.0;
    const double gain = softClip(peak, knee, bound) / peak;
    left *= gain;
    right *= gain;
    return gain;
}

// First antiderivative F1(u) = integral_0^u softClip(s, knee, 1.0) ds for ADAA1 clipping.
// Even, C^3-smooth, overflow-free for arbitrarily large |u|.
inline double softClipUnitF1(double u, double knee = kSoftClipKnee) noexcept HBA_NONBLOCKING {
    const double a = std::abs(u);
    if (a <= knee)
        return 0.5 * a * a;
    const double r = 1.0 - knee;
    if (r <= 1.0e-12)
        return 0.5 * knee * knee + knee * (a - knee);
    const double t = a - knee;
    const double z = t / r;
    const double logCosh = z - kLn2 + std::log1p(std::exp(-2.0 * z));
    return 0.5 * knee * knee + knee * t + r * r * logCosh;
}

// First-order anti-aliased (ADAA1) C^2 soft clipper with exact 0.5-sample delay.
// Below `kneeRatio * bound` on both consecutive samples, reduces bit-identically to
// `0.5 * (x + prevX)` independent of `bound`, so linear bypass / path alignment stays exact.
class SoftClipAdaa1 {
  public:
    void reset() noexcept HBA_NONBLOCKING { prevX_ = 0.0; }

    double process(double x, double kneeRatio = kSoftClipKnee, double bound = 1.0) noexcept HBA_NONBLOCKING {
        if (!std::isfinite(x))
            x = 0.0;
        const double x0 = prevX_;
        prevX_ = x;
        const double safeBound = std::isfinite(bound) ? std::max(bound, 1.0e-9) : 1.0;
        const double k = std::isfinite(kneeRatio) ? std::clamp(kneeRatio, 0.0, 1.0) : kSoftClipKnee;
        const double knee = k * safeBound;
        if (std::abs(x) <= knee && std::abs(x0) <= knee)
            return 0.5 * (x + x0);

        const double invBound = 1.0 / safeBound;
        const double u0 = x0 * invBound;
        const double u1 = x * invBound;
        const double du = u1 - u0;
        if (std::abs(du) < 1.0e-6)
            return safeBound * softClip(0.5 * (u0 + u1), k, 1.0);
        return safeBound * ((softClipUnitF1(u1, k) - softClipUnitF1(u0, k)) / du);
    }

  private:
    double prevX_ = 0.0;
};

// 4x Kaiser-windowed-sinc true-peak detector. process() returns the linear inter-sample peak of a stereo
// frame as it stood kDelay samples ago.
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
        // fir[phase][j] weighs the sample j places after the oldest in an output's window.
        std::array<std::array<float, kWidth>, kPhases - 1> fir{};
        for (int r = 1; r < kPhases; ++r)
            for (int j = 0; j < kWidth; ++j) {
                const int m = kWidth - 1 - j;
                const int t = r + kPhases * m;
                fir[static_cast<std::size_t>(r - 1)][static_cast<std::size_t>(j)] =
                    t < length ? static_cast<float>(h(t)) : 0.0f;
            }
        for (std::size_t phase = 0; phase < fir.size(); ++phase)
            for (std::size_t i = 0; i < taps_[phase].size(); ++i)
                taps_[phase][i] = fir[phase][kWidth - 1 - i % kWidth];
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        for (auto& channel : sums_)
            for (auto& phase : channel)
                for (auto& s : phase)
                    s = 0.0f;
        for (auto& h : history_)
            for (auto& x : h)
                x = 0.0f;
        pos_ = 0;
    }

    double process(double left, double right) noexcept HBA_NONBLOCKING {
        const std::size_t now = advance();
        const float l = static_cast<float>(std::isfinite(left) ? left : 0.0);
        const float r = static_cast<float>(std::isfinite(right) ? right : 0.0);
        history_[0][now] = l;
        history_[1][now] = r;
        const std::size_t centre = (now + kWidth - kDelay) % kWidth;
        float peak = std::max(std::abs(history_[0][centre]), std::abs(history_[1][centre]));
        for (std::size_t phase = 0; phase < taps_.size(); ++phase)
            addTerm(sums_[0][phase].data(), sums_[1][phase].data(), taps_[phase].data() + (kWidth - now), l, r);
        for (std::size_t phase = 0; phase < taps_.size(); ++phase) {
            peak = std::max(peak, std::abs(sums_[0][phase][now]));
            peak = std::max(peak, std::abs(sums_[1][phase][now]));
            sums_[0][phase][now] = 0.0f;
            sums_[1][phase][now] = 0.0f;
        }
        return peak;
    }

    // For a detector that only ever hears one channel.
    double processMono(double sample) noexcept HBA_NONBLOCKING {
        const std::size_t now = advance();
        const float x = static_cast<float>(std::isfinite(sample) ? sample : 0.0);
        history_[0][now] = x;
        float peak = std::abs(history_[0][(now + kWidth - kDelay) % kWidth]);
        auto& sums = sums_[0];
        const std::size_t first = kWidth - now;
        addTerm(sums[0].data(), sums[1].data(), sums[2].data(), taps_[0].data() + first, taps_[1].data() + first,
                taps_[2].data() + first, x);
        for (auto& phase : sums) {
            peak = std::max(peak, std::abs(phase[now]));
            phase[now] = 0.0f;
        }
        return peak;
    }

  private:
    std::size_t advance() noexcept HBA_NONBLOCKING {
        const auto now = static_cast<std::size_t>(pos_);
        pos_ = pos_ + 1 == kWidth ? 0 : pos_ + 1;
        return now;
    }

    // An output's FIR sum adds its terms oldest sample first, one as each sample arrives, so the kWidth sums in
    // flight are independent of each other. Whether a multiply and an add fuse is fixed here, not left to the
    // optimiser, which fuses `a += b * c` in some inlinings and optimisation levels and not in others: the stereo sums
    // never fuse, and the mono sums fuse where the processor has FMA (arm64, not x86).
    static void addTerm(float* __restrict left, float* __restrict right, const float* __restrict taps, float l,
                        float r) noexcept HBA_NONBLOCKING {
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
        for (std::size_t s = 0; s < kWidth; ++s) {
            left[s] = left[s] + taps[s] * l;
            right[s] = right[s] + taps[s] * r;
        }
    }
    static void addTerm(float* __restrict a, float* __restrict b, float* __restrict c, const float* __restrict ta,
                        const float* __restrict tb, const float* __restrict tc, float x) noexcept HBA_NONBLOCKING {
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
        for (std::size_t s = 0; s < kWidth; ++s) {
#if defined(__FP_FAST_FMAF)
            a[s] = std::fma(ta[s], x, a[s]);
            b[s] = std::fma(tb[s], x, b[s]);
            c[s] = std::fma(tc[s], x, c[s]);
#else
            a[s] = a[s] + ta[s] * x;
            b[s] = b[s] + tb[s] * x;
            c[s] = c[s] + tc[s] * x;
#endif
        }
    }

    // Reversed and written twice: while slot `now` completes, slot s of the sums takes taps_[phase][kWidth - now + s].
    std::array<std::array<float, 2 * kWidth>, kPhases - 1> taps_{};
    // sums_[channel][phase][slot]: the partial sum of the output that completes when `now` reaches slot.
    std::array<std::array<std::array<float, kWidth>, kPhases - 1>, 2> sums_{};
    std::array<std::array<float, kWidth>, 2> history_{};
    int pos_ = 0;
};

// Offline peak of a complete interleaved stereo render, including the FIR tail.
inline double stereoTruePeak(std::span<const float> samples) {
    TruePeakDetector meter;
    double peak = 0.0;
    for (std::size_t i = 1; i < samples.size(); i += 2)
        peak = std::max(peak, meter.process(samples[i - 1], samples[i]));
    for (int i = 0; i < TruePeakDetector::kWidth; ++i)
        peak = std::max(peak, meter.process(0.0, 0.0));
    return peak;
}

// Monotonic-queue sliding minimum over the last `window` values. prepare() allocates; process() does not.
class MovingMinimum {
public:
    void prepare(int window) {
        window_ = std::max(1, window);
        values_.assign(static_cast<std::size_t>(window_ + 1), 0.0);
        indices_.assign(static_cast<std::size_t>(window_ + 1), 0);
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        head_ = tail_ = 0;
        count_ = 0;
        index_ = 0;
    }
    double process(double x) noexcept HBA_NONBLOCKING {
        if (values_.empty() || indices_.empty())
            return std::isfinite(x) ? x : 1.0;
        if (!std::isfinite(x))
            x = 1.0;
        const int capacity = window_ + 1;
        while (count_ > 0) {
            const int back = tail_ == 0 ? capacity - 1 : tail_ - 1;
            if (values_[static_cast<std::size_t>(back)] < x) break;
            tail_ = back;
            --count_;
        }
        values_[static_cast<std::size_t>(tail_)] = x;
        indices_[static_cast<std::size_t>(tail_)] = index_;
        tail_ = tail_ + 1 == capacity ? 0 : tail_ + 1;
        ++count_;
        while (indices_[static_cast<std::size_t>(head_)] <= index_ - window_) {
            head_ = head_ + 1 == capacity ? 0 : head_ + 1;
            --count_;
        }
        ++index_;
        return values_[static_cast<std::size_t>(head_)];
    }

private:
    std::vector<double> values_;
    std::vector<long long> indices_;
    int window_ = 1, head_ = 0, tail_ = 0, count_ = 0;
    long long index_ = 0;
};

// Stereo-linked look-ahead true-peak limiter. prepare() allocates, so call it off the audio thread;
// process() is real-time safe and does nothing until prepare() has run. latency() is in samples.
// `ceiling` is a linear gain (the limiter aims kMarginDb below it), `amount` in 0..1 scales the gain
// reduction, and `delayed` carries up to kMaxDelayed extra signals through the same delay, ungained.
class Limiter {
public:
    static constexpr double kLookaheadSeconds = 0.0015;
    static constexpr double kReleaseSeconds = 0.08;
    static constexpr double kMarginDb = 0.08;
    static constexpr std::size_t kMaxDelayed = 4;

    void prepare(double sampleRate, double releaseSeconds = kReleaseSeconds) {
        const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 1.0) : 48000.0;
        const double rel = std::isfinite(releaseSeconds) ? std::max(releaseSeconds, 1.0e-6) : kReleaseSeconds;
        const int lookahead = std::max(1, static_cast<int>(std::lround(kLookaheadSeconds * sr)));
        delay_ = lookahead - 1 + TruePeakDetector::kDelay;
        for (auto& d : delays_) d.prepare(delay_);
        // Round both ends of the attack and settle four samples early. A gain corner at
        // the peak breaks the cancellation between the sinc taps on opposite sides.
        const int guard = std::min(4, lookahead - 1);
        const int attack = lookahead - guard;
        hold_.prepare(lookahead + guard);
        first_.prepare((attack + 1) / 2);
        second_.prepare(attack / 2 + 1);
        releaseCoef_ = onePoleCoef(rel, 1.0 / sr);
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        for (auto& d : delays_) d.clear();
        detector_.reset();
        hold_.reset();
        first_.reset();
        second_.reset();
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
        if (delay_ == 0)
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

        const double smooth = std::clamp(second_.step(first_.step(released_)), 0.0, 1.0);
        const double safeAmount = std::isfinite(amount) ? std::clamp(amount, 0.0, 1.0) : 1.0;
        gain_ = 1.0 - safeAmount * (1.0 - smooth);
        left = delays_[0].process(left) * gain_;
        right = delays_[1].process(right) * gain_;
        for (std::size_t i = 0; i < N; ++i) delayed[i] = delays_[2 + i].process(delayed[i]);
    }

    void process(double& left, double& right, double ceiling, double amount) noexcept HBA_NONBLOCKING {
        std::array<double, 0> none {};
        process(left, right, none, ceiling, amount);
    }

private:
  double marginGain_ = dbToGain(-kMarginDb);
  TruePeakDetector detector_;
  MovingMinimum hold_;
  std::array<DelayLine<double>, 2 + kMaxDelayed> delays_{};
  struct Average {
      std::vector<double> history;
      double sum = 0.0;
      std::size_t pos = 0;

      void prepare(int length) { history.resize(static_cast<std::size_t>(length)); }

      void reset() noexcept HBA_NONBLOCKING {
          for (auto& x : history)
              x = 1.0;
          sum = static_cast<double>(history.size());
          pos = 0;
      }

      double step(double x) noexcept HBA_NONBLOCKING {
          sum += x - history[pos];
          history[pos] = x;
          if (++pos == history.size()) {
              pos = 0;
              sum = 0.0;
              for (double value : history)
                  sum += value;
          }
          return sum / static_cast<double>(history.size());
      }
  };
  Average first_, second_;
  int delay_ = 0;
  double releaseCoef_ = 1.0;
  double released_ = 1.0;
  double previousRequired_ = 1.0;
  double gain_ = 1.0;
};

}  // namespace hba::dsp
