// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Precision's linear-phase splits as they play: one channel's history (LinearSplitLine) and the kernels every channel
// is read through (RingKernel), designed by cr/crest.h.
#pragma once

#include "cr/crest.h"
#include "fixed_delay.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <utility>

namespace cr::detail {

// How many products run side by side: enough for the compiler to keep every SIMD unit busy.
inline constexpr int kLanes = 16;

// A ring's length for a kernel of `half` taps each side, in whole groups of lanes.
constexpr int ringLength(int half) noexcept HBA_NONBLOCKING { return (2 * half + kLanes) / kLanes * kLanes; }

// Symmetric taps against a ring. They are held twice in a row, so that the product runs straight along the ring
// wherever its newest sample lies.
template <int MaxHalf> class RingKernel {
  public:
    // `centre` is the age of the ring's sample that the centre tap reads.
    template <int TapsHalf>
    void set(const law::SplitTaps<TapsHalf>& taps, int centre, int length) noexcept HBA_NONBLOCKING {
        length_ = length;
        const int half = std::min(taps.half, centre);
        for (int i = 0; i < length; ++i) {
            const int m = std::abs(length - 1 - i - centre);
            const double tap = m <= half ? taps.tap[static_cast<std::size_t>(m)] : 0.0;
            twice_[static_cast<std::size_t>(i)] = tap;
            twice_[static_cast<std::size_t>(i + length)] = tap;
        }
    }

    double play(const double* ring, int newest) const noexcept HBA_NONBLOCKING {
        const double* taps = twice_.data() + (length_ - 1 - newest);
        std::array<double, kLanes> lanes{};
        for (int i = 0; i < length_; i += kLanes)
            for (int lane = 0; lane < kLanes; ++lane)
                lanes[static_cast<std::size_t>(lane)] += ring[i + lane] * taps[i + lane];
        double sum = 0.0;
        for (const double lane : lanes)
            sum += lane;
        return sum;
    }

  private:
    std::array<double, 2 * static_cast<std::size_t>(ringLength(MaxHalf))> twice_{};
    int length_ = kLanes;
};

template <int MaxLength> class MovingAverage {
  public:
    void reset(int length) noexcept HBA_NONBLOCKING {
        length_ = length;
        for (auto& x : ring_)
            x = 0.0;
        sum_ = 0.0;
        written_ = 0.0;
        pos_ = 0;
    }
    double process(double x) noexcept HBA_NONBLOCKING {
        sum_ += x - std::exchange(ring_[static_cast<std::size_t>(pos_)], x);
        written_ += x;
        if (++pos_ == length_) {
            // The ring now holds just what was added since it last came round, so rounding never builds up.
            pos_ = 0;
            sum_ = std::exchange(written_, 0.0);
        }
        return sum_ / static_cast<double>(length_);
    }

  private:
    std::array<double, MaxLength> ring_{};
    double sum_ = 0.0;
    double written_ = 0.0;
    int length_ = 1;
    int pos_ = 0;
};

// One channel of a stage's splits: a low split (law::designLowSplit) and windowed sincs of up to `SincHalf` taps each
// side, centred on the same sample.
template <int LowHalf, int SincHalf, int MaxDelay> class LinearSplitLine {
  public:
    // `lowHalf` and `sincHalf` are the longest its kernels are.
    void prepare(double sampleRate, int lowHalf, int sincHalf) noexcept HBA_NONBLOCKING {
        step_ = law::lowSplitStep(sampleRate);
        lowLength_ = ringLength(lowHalf);
        sincHalf_ = sincHalf;
        sincLength_ = ringLength(sincHalf);
        delay_.setDelay(lowHalf * step_ + 2 * (step_ - 1) - sincHalf);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        delay_.reset();
        for (auto& average : averages_)
            average.reset(step_);
        for (std::size_t i = 0; i < static_cast<std::size_t>(step_ * lowLength_); ++i)
            low_[i] = 0.0;
        for (std::size_t i = 0; i < static_cast<std::size_t>(sincLength_); ++i)
            sinc_[i] = 0.0;
        row_ = 0;
        lowPos_ = 0;
        sincPos_ = 0;
    }

    // Takes the next sample and returns the one its splits are now centred on.
    double push(double x) noexcept HBA_NONBLOCKING {
        if (++row_ >= step_) {
            row_ = 0;
            lowPos_ = lowPos_ + 1 == lowLength_ ? 0 : lowPos_ + 1;
        }
        sincPos_ = sincPos_ + 1 == sincLength_ ? 0 : sincPos_ + 1;
        sinc_[static_cast<std::size_t>(sincPos_)] = delay_.process(x);
        for (auto& average : averages_)
            x = average.process(x);
        low_[static_cast<std::size_t>(row_ * lowLength_ + lowPos_)] = x;
        const int centre = sincPos_ - sincHalf_;
        return sinc_[static_cast<std::size_t>(centre < 0 ? centre + sincLength_ : centre)];
    }

    double low(const RingKernel<LowHalf>& taps) const noexcept HBA_NONBLOCKING {
        return taps.play(low_.data() + row_ * lowLength_, lowPos_);
    }
    double sinc(const RingKernel<SincHalf>& taps) const noexcept HBA_NONBLOCKING {
        return taps.play(sinc_.data(), sincPos_);
    }

  private:
    static constexpr int kMaxStep = law::lowSplitStep(law::kMaxSplitRate);

    FixedDelay<MaxDelay> delay_{};
    std::array<MovingAverage<kMaxStep>, 4> averages_{};
    // The samples a low split's taps meet at once lie `step_` apart, so each of the `step_` sets has a ring to itself.
    std::array<double, static_cast<std::size_t>(kMaxStep* ringLength(LowHalf))> low_{};
    std::array<double, static_cast<std::size_t>(ringLength(SincHalf))> sinc_{};
    int step_ = 1;
    int row_ = 0;
    int lowLength_ = kLanes;
    int lowPos_ = 0;
    int sincHalf_ = 0;
    int sincLength_ = kLanes;
    int sincPos_ = 0;
};

} // namespace cr::detail
