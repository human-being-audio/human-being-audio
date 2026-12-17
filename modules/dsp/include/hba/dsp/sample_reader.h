// SPDX-License-Identifier: GPL-3.0-or-later
// A stored file read at any position and any rate, band-limited: Kaiser-windowed sinc interpolation whose cutoff
// falls as the read speeds up, so a grain, a frame or an attack read faster than the file's own rate (pitched up,
// or a file at a higher rate than the output) does not alias, and a slower or fractional read does not image.
// What every sample engine reads with (hba/dsp/sample_view.h). Nothing is stored per file.
//
// At rates up to one the kernel has its cutoff at the file's Nyquist; at a rate r above one it is r times wider with
// its cutoff at Nyquist / r. It has 2 * kHalfTaps taps where the read's own sample rate (the file's, over r where r is
// above one) is under three times the highest frequency the read must keep, `keepHz` (20 kHz at pitch 1, in the
// file's Hz); above three times, 2 x 8, and above four and a half, 2 x 4: each keeps 0..keepHz flat to 0.01 dB and
// rejects what would fold back under it as well (kernelFor). Where the view carries octave levels a read at rate r
// takes level k = floor(log2 r) (at most the levels there are), so its kernel is never more than twice as wide;
// with no levels the kernel widens up to kMaxRate and folds back only beyond it. A read on a whole frame at a rate
// up to one is that frame's sample exactly. The weights are normalised to sum to one, so a constant reads as itself
// at every fractional position. Frames outside [first, frames) read as zero; inside a loop (`fold`) the kernel's taps
// continue round it, so a loop shorter than the kernel still reads only itself.
//
// A level's samples are made from frames up to kLevelReach of its samples either side (sample_view.h), so near a
// bound they hold what lies past it. A read whose taps at level k would take such a sample takes the highest level
// below whose taps do not, down to level 0, where the cut and the fold are exact: it crosses from one level to the
// next over kLevelFade of the upper level's samples, inside the clear part, so the change is never a step. Away from
// the bounds a read is its level's alone, exactly as without them. Near a bound a read faster than kMaxRate takes
// level 0 and folds back as it would with no levels.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/sample_view.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hba::dsp {

namespace sample_reader_detail {

inline double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 64; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
        if (term < 1.0e-17 * sum)
            break;
    }
    return sum;
}

} // namespace sample_reader_detail

class SampleReader {
  public:
    static constexpr int kHalfTaps = 12;
    // The fastest read the kernel widens for; faster reads are band-limited as this one.
    static constexpr double kMaxRate = 16.0;
    // Kaiser beta: about 70 dB of stop band, the pass band flat to about 0.41 of the read's sample rate.
    static constexpr double kBeta = 7.0;
    static constexpr int kTableResolution = 512; // table points per tap
    // The furthest a level's filter may reach, in that level's samples (sample_view.h), and how many of them a read
    // crosses over in as it nears a bound and takes the level below. The fade is within the reach, so no two
    // crossings overlap and a read never takes more than two levels.
    static constexpr int kLevelReach = 64;
    static constexpr int kLevelFade = 8;
    // Beyond this many frames from zero no view reaches: 2^52, where a double still holds every frame.
    static constexpr double kFarFrames = 4503599627370496.0;

    static constexpr int kKernels = 3;
    static constexpr std::array<int, kKernels> kHalfTapsOf{kHalfTaps, 8, 4};

    struct Table {
        // value and slope at each point, from 0 to the kernel's half-width in taps, for each kernel
        std::array<std::array<float, kHalfTaps * kTableResolution + 2>, kKernels> value{};
        std::array<std::array<float, kHalfTaps * kTableResolution + 2>, kKernels> slope{};
    };

    // The highest frequency of the file a read keeps flat unless told otherwise: what is heard at pitch 1.
    static constexpr double kKeepHz = 20000.0;

    // Which kernel a read whose own sample rate is `readRate` Hz takes: the shortest that keeps 0..keepHz flat.
    static int kernelFor(double readRate, double keepHz) noexcept HBA_NONBLOCKING {
        const double ratio = readRate / std::max(keepHz, 1.0);
        return ratio >= 4.5 ? 2 : ratio >= 3.0 ? 1 : 0;
    }

    // Builds (once for the process) and binds the kernel. May allocate; call before the first read.
    void prepare() { table_ = &sharedTable(); }
    bool prepared() const noexcept HBA_NONBLOCKING { return table_ != nullptr; }

    // The level a read at `rate` takes from `view`.
    static int levelFor(const SampleView& view, double rate) noexcept HBA_NONBLOCKING {
        const double r = std::abs(rate);
        if (view.levels <= 0 || !(r >= 2.0))
            return 0;
        const int k = static_cast<int>(std::floor(std::log2(r)));
        return std::clamp(k, 0, std::min(view.levels, SampleView::kMaxLevels));
    }

    // Reads both sides at `position` (absolute level-0 frames) moving `rate` frames per output sample (its magnitude
    // sets the band limit); a mono view gives the same to both. Only `bounds` is read (the view's own unless the
    // caller keeps another), and with `fold` active the taps stay inside its loop. `keepHz` is the highest frequency
    // of the file that is heard: kKeepHz over the pitch it is played at.
    void read(const SampleView& view, const SampleBounds& bounds, double position, double rate, const LoopSpan& fold,
              float& left, float& right, double keepHz = kKeepHz) const noexcept HBA_NONBLOCKING {
        left = right = 0.0f;
        if (table_ == nullptr || !std::isfinite(position))
            return;
        const double speed = std::abs(std::isfinite(rate) ? rate : 1.0);
        const double keep = std::isfinite(keepHz) ? keepHz : kKeepHz;
        const int top = levelFor(view, speed);
        if (top == 0) {
            readLevel(view, bounds, 0, position, speed, fold, keep, left, right);
            return;
        }
        // What the level filters must stay clear of: the loop where the read folds in it, else the bounds.
        double lo = static_cast<double>(bounds.first), hi = static_cast<double>(bounds.frames);
        if (fold.active()) {
            lo = std::max(lo, fold.a);
            hi = std::min(hi, fold.b);
        }
        const double room = std::min(position - lo, hi - 1.0 - position);
        std::array<double, SampleView::kMaxLevels + 1> weight{};
        int clear = top;
        for (; clear > 0; --clear) {
            weight[static_cast<std::size_t>(clear)] = levelWeight(view, clear, speed, keep, room);
            if (weight[static_cast<std::size_t>(clear)] >= 1.0)
                break;
        }
        readLevel(view, bounds, clear, position, speed, fold, keep, left, right);
        for (int k = clear + 1; k <= top; ++k) {
            const double w = weight[static_cast<std::size_t>(k)];
            if (w <= 0.0)
                continue;
            float l = 0.0f, r = 0.0f;
            readLevel(view, bounds, k, position, speed, fold, keep, l, r);
            left += static_cast<float>(w) * (l - left);
            right += static_cast<float>(w) * (r - right);
        }
    }

    void read(const SampleView& view, double position, double rate, const LoopSpan& fold, float& left, float& right,
              double keepHz = kKeepHz) const noexcept HBA_NONBLOCKING {
        read(view, boundsOf(view), position, rate, fold, left, right, keepHz);
    }

    void read(const SampleView& view, double position, double rate, float& left,
              float& right) const noexcept HBA_NONBLOCKING {
        read(view, boundsOf(view), position, rate, LoopSpan{}, left, right);
    }

    // Kernel k at `taps` taps from its centre (0 beyond its half-width): what read() weighs a frame by, before the
    // weights are normalised.
    double kernel(double taps, int k = 0) const noexcept HBA_NONBLOCKING {
        const auto ki = static_cast<std::size_t>(k);
        const double x = taps * kTableResolution;
        if (!(x < static_cast<double>(kHalfTapsOf[ki] * kTableResolution)))
            return 0.0;
        const auto i = static_cast<std::size_t>(x);
        const double t = x - static_cast<double>(i);
        return static_cast<double>(table_->value[ki][i]) + t * static_cast<double>(table_->slope[ki][i]);
    }

    static const Table& sharedTable() {
        static const Table table = build();
        return table;
    }

  private:
    // How much of a read at level k is the level's own, `room` level-0 frames from the nearer bound: 1 where its taps
    // and what made them are clear of it by kLevelFade of the level's samples, 0 where they reach it.
    double levelWeight(const SampleView& view, int k, double speed, double keep,
                       double room) const noexcept HBA_NONBLOCKING {
        const double scaleK = std::ldexp(1.0, -k);
        const double r = std::clamp(speed * scaleK, 1.0, kMaxRate);
        const int half = kHalfTapsOf[static_cast<std::size_t>(kernelFor(view.rate * scaleK / r, keep))];
        const double clearance = room * scaleK - half * r - kLevelReach;
        return std::clamp(clearance / kLevelFade, 0.0, 1.0);
    }

    // One level's read: level 0 is the file itself.
    void readLevel(const SampleView& view, const SampleBounds& bounds, int k, double position, double speed,
                   const LoopSpan& fold, double keep, float& left, float& right) const noexcept HBA_NONBLOCKING {
        left = right = 0.0f;
        const double scaleK = std::ldexp(1.0, -k);
        const float* a = k == 0 ? side(view, 0) : view.level[static_cast<std::size_t>(k - 1)][0];
        const float* b =
            k == 0 ? side(view, 1) : view.level[static_cast<std::size_t>(k - 1)][view.channels > 1 ? 1 : 0];
        if (a == nullptr || b == nullptr)
            return;
        const bool stereo = view.channels > 1;
        const double pos = position * scaleK;
        const double r = std::clamp(speed * scaleK, 1.0, kMaxRate);
        const int kernelIndex = kernelFor(view.rate * scaleK / r, keep);
        const int half = kHalfTapsOf[static_cast<std::size_t>(kernelIndex)];
        using Index = std::int64_t;
        const Index start = k == 0 ? static_cast<Index>(bounds.first)
                                   : static_cast<Index>((bounds.first + (std::size_t{1} << k) - 1) >> k);
        const Index end = static_cast<Index>(bounds.frames >> k);
        const double reach = half * r;
        // Far outside the view a read takes nothing, and the taps' indices stay within a 64-bit count.
        if (!(pos > -kFarFrames && pos < kFarFrames))
            return;
        const auto firstTap = static_cast<Index>(std::ceil(pos - reach));
        const auto lastTap = static_cast<Index>(std::floor(pos + reach));

        Index ia = 0, period = 0;
        bool mirror = false;
        if (fold.active()) {
            ia = static_cast<Index>(std::llround(std::clamp(fold.a * scaleK, -kFarFrames, kFarFrames)));
            const auto ib = static_cast<Index>(std::llround(std::clamp(fold.b * scaleK, -kFarFrames, kFarFrames)));
            period = std::max(Index{1}, ib - ia);
            mirror = fold.wrap == LoopWrap::pingPong;
            if (firstTap >= ia && lastTap < ia + period)
                period = 0; // the whole kernel is inside: nothing to fold
        }
        if (period == 0 && (lastTap < start || firstTap >= end))
            return;

        const double base = std::floor(pos);
        if (r <= 1.0 && pos == base && period == 0) {
            if (base >= static_cast<double>(start) && base < static_cast<double>(end)) {
                const auto i = static_cast<std::size_t>(base);
                left = a[i];
                right = stereo ? b[i] : left;
            }
            return;
        }
        const double scale = 1.0 / r;
        double sumL = 0.0, sumR = 0.0, weights = 0.0;
        for (Index i = firstTap; i <= lastTap; ++i) {
            const double w = kernel(std::abs(static_cast<double>(i) - pos) * scale, kernelIndex);
            weights += w;
            Index j = i;
            if (period > 0) {
                if (mirror) {
                    const Index m = ((i - ia) % (2 * period) + 2 * period) % (2 * period);
                    j = ia + (m < period ? m : 2 * period - 1 - m);
                } else {
                    j = ia + ((i - ia) % period + period) % period;
                }
            }
            if (j < start || j >= end)
                continue;
            const auto at = static_cast<std::size_t>(j);
            sumL += w * static_cast<double>(a[at]);
            if (stereo)
                sumR += w * static_cast<double>(b[at]);
        }
        if (weights <= 1.0e-9)
            return;
        left = static_cast<float>(sumL / weights);
        right = stereo ? static_cast<float>(sumR / weights) : left;
    }

    static Table build() {
        Table t;
        const double norm = sample_reader_detail::besselI0(kBeta);
        for (std::size_t k = 0; k < kKernels; ++k) {
            const double half = kHalfTapsOf[k];
            const auto value = [norm, half](double x) {
                if (x >= half)
                    return 0.0;
                const double sinc = x == 0.0 ? 1.0 : std::sin(kPi * x) / (kPi * x);
                const double u = x / half;
                return sinc * sample_reader_detail::besselI0(kBeta * std::sqrt(std::max(0.0, 1.0 - u * u))) / norm;
            };
            const std::size_t n = t.value[k].size();
            for (std::size_t i = 0; i < n; ++i) {
                const double y0 = value(static_cast<double>(i) / kTableResolution);
                const double y1 = value(static_cast<double>(i + 1) / kTableResolution);
                t.value[k][i] = static_cast<float>(y0);
                t.slope[k][i] = static_cast<float>(y1 - y0);
            }
        }
        return t;
    }

    const Table* table_ = nullptr;
};

} // namespace hba::dsp
