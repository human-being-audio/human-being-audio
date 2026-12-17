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
    // of the file that is heard: kKeepHz over the pitch it is played at. Returns how many frames it weighed, over
    // every level it read: what the read cost.
    int read(const SampleView& view, const SampleBounds& bounds, double position, double rate, const LoopSpan& fold,
             float& left, float& right, double keepHz = kKeepHz) const noexcept HBA_NONBLOCKING {
        left = right = 0.0f;
        if (table_ == nullptr || !std::isfinite(position))
            return 0;
        const double speed = std::abs(std::isfinite(rate) ? rate : 1.0);
        const double keep = std::isfinite(keepHz) ? keepHz : kKeepHz;
        const Plan& plan = planFor(view, speed, keep);
        const int top = plan.top;
        if (top == 0)
            return readLevel(view, bounds, 0, plan.level[0], position, fold, left, right);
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
            weight[static_cast<std::size_t>(clear)] = levelWeight(plan.level[static_cast<std::size_t>(clear)], room);
            if (weight[static_cast<std::size_t>(clear)] >= 1.0)
                break;
        }
        int taps =
            readLevel(view, bounds, clear, plan.level[static_cast<std::size_t>(clear)], position, fold, left, right);
        for (int k = clear + 1; k <= top; ++k) {
            const double w = weight[static_cast<std::size_t>(k)];
            if (w <= 0.0)
                continue;
            float l = 0.0f, r = 0.0f;
            taps += readLevel(view, bounds, k, plan.level[static_cast<std::size_t>(k)], position, fold, l, r);
            left += static_cast<float>(w) * (l - left);
            right += static_cast<float>(w) * (r - right);
        }
        return taps;
    }

    int read(const SampleView& view, double position, double rate, const LoopSpan& fold, float& left, float& right,
             double keepHz = kKeepHz) const noexcept HBA_NONBLOCKING {
        return read(view, boundsOf(view), position, rate, fold, left, right, keepHz);
    }

    int read(const SampleView& view, double position, double rate, float& left,
             float& right) const noexcept HBA_NONBLOCKING {
        return read(view, boundsOf(view), position, rate, LoopSpan{}, left, right);
    }

    // How many frames a read at `rate` weighs clear of every bound and loop: what it costs there.
    int taps(const SampleView& view, double rate, double keepHz = kKeepHz) const noexcept HBA_NONBLOCKING {
        const double speed = std::abs(std::isfinite(rate) ? rate : 1.0);
        const double keep = std::isfinite(keepHz) ? keepHz : kKeepHz;
        const Plan& plan = planFor(view, speed, keep);
        return static_cast<int>(2.0 * plan.level[static_cast<std::size_t>(plan.top)].reach);
    }

    // One of two reads made together: where it reads, what it may take, and what it gives.
    struct Request {
        const SampleBounds* bounds = nullptr;
        const LoopSpan* fold = nullptr;
        double position = 0.0;
        float left = 0.0f, right = 0.0f;
        int taps = 0;
    };

    // Two reads at one rate and keep, each exactly what read() gives it: where both take one level, every tap inside
    // the bounds and none folded, their sums run side by side, as neither waits on the other's.
    void read(const SampleView& view, double rate, double keepHz, Request& x,
              Request& y) const noexcept HBA_NONBLOCKING {
        if (table_ != nullptr && std::isfinite(x.position) && std::isfinite(y.position)) {
            const double speed = std::abs(std::isfinite(rate) ? rate : 1.0);
            const double keep = std::isfinite(keepHz) ? keepHz : kKeepHz;
            const Plan& plan = planFor(view, speed, keep);
            Fast fx, fy;
            if (single(view, plan, x, fx) && single(view, plan, y, fy)) {
                sumPair(fx, fy, x, y);
                return;
            }
        }
        x.taps = read(view, *x.bounds, x.position, rate, *x.fold, x.left, x.right, keepHz);
        y.taps = read(view, *y.bounds, y.position, rate, *y.fold, y.left, y.right, keepHz);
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
    // What a read at one speed takes at level k: worked out once for the speed, the keep and the view's rate.
    struct LevelPlan {
        double scaleK = 1.0, r = 1.0, scale = 1.0, reach = 0.0;
        int kernelIndex = 0;
    };
    struct Plan {
        double rate = -1.0, speed = -1.0, keep = -1.0;
        int levels = -1, top = 0;
        std::array<LevelPlan, SampleView::kMaxLevels + 1> level{};
    };

    const Plan& planFor(const SampleView& view, double speed, double keep) const noexcept HBA_NONBLOCKING {
        if (plan_.rate == view.rate && plan_.speed == speed && plan_.keep == keep && plan_.levels == view.levels)
            return plan_;
        plan_.rate = view.rate;
        plan_.speed = speed;
        plan_.keep = keep;
        plan_.levels = view.levels;
        plan_.top = levelFor(view, speed);
        for (int k = 0; k <= plan_.top; ++k) {
            LevelPlan& l = plan_.level[static_cast<std::size_t>(k)];
            l.scaleK = std::ldexp(1.0, -k);
            l.r = std::clamp(speed * l.scaleK, 1.0, kMaxRate);
            l.kernelIndex = kernelFor(view.rate * l.scaleK / l.r, keep);
            l.reach = kHalfTapsOf[static_cast<std::size_t>(l.kernelIndex)] * l.r;
            l.scale = 1.0 / l.r;
        }
        return plan_;
    }

    // How much of a read at level k is the level's own, `room` level-0 frames from the nearer bound: 1 where its taps
    // and what made them are clear of it by kLevelFade of the level's samples, 0 where they reach it.
    static double levelWeight(const LevelPlan& l, double room) noexcept HBA_NONBLOCKING {
        const double clearance = room * l.scaleK - l.reach - kLevelReach;
        return std::clamp(clearance / kLevelFade, 0.0, 1.0);
    }

    // A level's read with every tap inside the bounds and none folded: its frames, where it is, its taps.
    struct Fast {
        const float* a = nullptr;
        const float* b = nullptr;
        double pos = 0.0, scale = 1.0;
        std::int64_t first = 0;
        int taps = 0, kernelIndex = 0;
        bool stereo = false;
        // At a rate of one each tap is a whole tap from the next, so its table point is the next's kTableResolution
        // points along at the same fraction: the taps before the read's position (`before` of them) from `below`, the
        // rest from `above`.
        bool unit = false;
        int before = 0;
        std::int64_t below = 0, above = 0;
        double belowT = 0.0, aboveT = 0.0;
    };
    // What a level's read is: nothing to read, one frame exactly, a fast one, or one that folds or meets a bound.
    enum class Kind : std::uint8_t { none, frame, fast, general };
    struct Setup {
        Fast fast{};
        std::int64_t start = 0, end = 0, firstTap = 0, lastTap = -1, ia = 0, period = 0;
        bool mirror = false;
        std::size_t frame = 0;
    };

    // Whether a request reads one level alone, the fast way, as read() would: its setup in `out`.
    bool single(const SampleView& view, const Plan& plan, const Request& q, Fast& out) const noexcept HBA_NONBLOCKING {
        int clear = 0;
        if (plan.top > 0) {
            double lo = static_cast<double>(q.bounds->first), hi = static_cast<double>(q.bounds->frames);
            if (q.fold->active()) {
                lo = std::max(lo, q.fold->a);
                hi = std::min(hi, q.fold->b);
            }
            const double room = std::min(q.position - lo, hi - 1.0 - q.position);
            clear = plan.top;
            for (; clear > 0; --clear)
                if (levelWeight(plan.level[static_cast<std::size_t>(clear)], room) >= 1.0)
                    break;
            // A level above the clear one with any weight is blended in: not a read of one level.
            for (int k = clear + 1; k <= plan.top; ++k)
                if (levelWeight(plan.level[static_cast<std::size_t>(k)], room) > 0.0)
                    return false;
        }
        Setup setup;
        if (setupLevel(view, *q.bounds, clear, plan.level[static_cast<std::size_t>(clear)], q.position, *q.fold,
                       setup) != Kind::fast)
            return false;
        out = setup.fast;
        return true;
    }

    Kind setupLevel(const SampleView& view, const SampleBounds& bounds, int k, const LevelPlan& plan, double position,
                    const LoopSpan& fold, Setup& s) const noexcept HBA_NONBLOCKING {
        const double scaleK = plan.scaleK;
        const float* a = k == 0 ? side(view, 0) : view.level[static_cast<std::size_t>(k - 1)][0];
        const float* b =
            k == 0 ? side(view, 1) : view.level[static_cast<std::size_t>(k - 1)][view.channels > 1 ? 1 : 0];
        if (a == nullptr || b == nullptr)
            return Kind::none;
        const double pos = position * scaleK;
        using Index = std::int64_t;
        s.start = k == 0 ? static_cast<Index>(bounds.first)
                         : static_cast<Index>((bounds.first + (std::size_t{1} << k) - 1) >> k);
        s.end = static_cast<Index>(bounds.frames >> k);
        // Far outside the view a read takes nothing, and the taps' indices stay within a 64-bit count.
        if (!(pos > -kFarFrames && pos < kFarFrames))
            return Kind::none;
        s.firstTap = static_cast<Index>(std::ceil(pos - plan.reach));
        s.lastTap = static_cast<Index>(std::floor(pos + plan.reach));
        if (fold.active()) {
            s.ia = static_cast<Index>(std::llround(std::clamp(fold.a * scaleK, -kFarFrames, kFarFrames)));
            const auto ib = static_cast<Index>(std::llround(std::clamp(fold.b * scaleK, -kFarFrames, kFarFrames)));
            s.period = std::max(Index{1}, ib - s.ia);
            s.mirror = fold.wrap == LoopWrap::pingPong;
            if (s.firstTap >= s.ia && s.lastTap < s.ia + s.period)
                s.period = 0; // the whole kernel is inside: nothing to fold
        }
        if (s.period == 0 && (s.lastTap < s.start || s.firstTap >= s.end))
            return Kind::none;
        s.fast = {a,
                  b,
                  pos,
                  plan.scale,
                  s.firstTap,
                  static_cast<int>(s.lastTap - s.firstTap + 1),
                  plan.kernelIndex,
                  view.channels > 1};
        if (plan.scale == 1.0 && s.fast.taps <= kUnitTaps) {
            // The distances are exact (each tap is within a kernel of the position), so is each times the table's
            // resolution, and so each tap's point and fraction are what kernel() finds for it.
            Fast& f = s.fast;
            f.unit = true;
            const double first = (pos - static_cast<double>(s.firstTap)) * kTableResolution;
            const double next = (static_cast<double>(s.firstTap + 1) - pos) * kTableResolution;
            f.before = static_cast<int>(std::min<Index>(f.taps, static_cast<Index>(std::floor(pos)) - s.firstTap + 1));
            f.below = static_cast<Index>(first);
            f.belowT = first - static_cast<double>(f.below);
            const double after = next + kTableResolution * (f.before - 1);
            f.above = static_cast<Index>(after);
            f.aboveT = after - static_cast<double>(f.above);
        }
        const double base = std::floor(pos);
        if (plan.r <= 1.0 && pos == base && s.period == 0) {
            if (base >= static_cast<double>(s.start) && base < static_cast<double>(s.end)) {
                s.frame = static_cast<std::size_t>(base);
                return Kind::frame;
            }
            return Kind::none;
        }
        return s.period == 0 && s.firstTap >= s.start && s.lastTap < s.end ? Kind::fast : Kind::general;
    }

    // One fast read's sums.
    int sum(const Fast& f, float& left, float& right) const noexcept HBA_NONBLOCKING {
        double sumL = 0.0, sumR = 0.0, weights = 0.0;
        if (f.unit) {
            std::array<double, kUnitTaps> w;
            weigh(f, w.data());
            if (f.stereo)
                add<true>(f, w.data(), 0, f.taps, weights, sumL, sumR);
            else
                add<false>(f, w.data(), 0, f.taps, weights, sumL, sumR);
        } else {
            for (int n = 0; n < f.taps; ++n)
                tap(f, n, weights, sumL, sumR);
        }
        finish(f, weights, sumL, sumR, left, right);
        return f.taps;
    }

    // Two fast reads' sums, side by side: each the same sums in the same order as alone.
    void sumPair(const Fast& x, const Fast& y, Request& qx, Request& qy) const noexcept HBA_NONBLOCKING {
        double wx = 0.0, lx = 0.0, rx = 0.0, wy = 0.0, ly = 0.0, ry = 0.0;
        if (x.unit && y.unit && x.stereo == y.stereo) {
            std::array<double, kUnitTaps> kx, ky;
            weigh(x, kx.data());
            weigh(y, ky.data());
            if (x.stereo)
                addPair<true>(x, y, kx.data(), ky.data(), wx, lx, rx, wy, ly, ry);
            else
                addPair<false>(x, y, kx.data(), ky.data(), wx, lx, rx, wy, ly, ry);
        } else {
            const int both = std::min(x.taps, y.taps);
            for (int n = 0; n < both; ++n) {
                tap(x, n, wx, lx, rx);
                tap(y, n, wy, ly, ry);
            }
            for (int n = both; n < x.taps; ++n)
                tap(x, n, wx, lx, rx);
            for (int n = both; n < y.taps; ++n)
                tap(y, n, wy, ly, ry);
        }
        finish(x, wx, lx, rx, qx.left, qx.right);
        finish(y, wy, ly, ry, qy.left, qy.right);
        qx.taps = x.taps;
        qy.taps = y.taps;
    }

    // The most taps a read at a rate of one takes: a kernel's width and one.
    static constexpr int kUnitTaps = 2 * kHalfTaps + 1;

    // A read at a rate of one's weight for each tap, as tap() finds it: its table point steps a whole tap each.
    void weigh(const Fast& f, double* w) const noexcept HBA_NONBLOCKING {
        const auto ki = static_cast<std::size_t>(f.kernelIndex);
        const float* value = table_->value[ki].data();
        const float* slope = table_->slope[ki].data();
        const std::int64_t end = kHalfTapsOf[ki] * kTableResolution;
        for (int n = 0; n < f.before; ++n) {
            const std::int64_t at = f.below - kTableResolution * n;
            const auto j = static_cast<std::size_t>(at);
            w[n] = at < end ? static_cast<double>(value[j]) + f.belowT * static_cast<double>(slope[j]) : 0.0;
        }
        for (int n = f.before; n < f.taps; ++n) {
            const std::int64_t at = f.above + kTableResolution * (n - f.before);
            const auto j = static_cast<std::size_t>(at);
            w[n] = at < end ? static_cast<double>(value[j]) + f.aboveT * static_cast<double>(slope[j]) : 0.0;
        }
    }

    template <bool Stereo>
    static void add(const Fast& f, const double* w, int from, int to, double& weights, double& sumL,
                    double& sumR) noexcept HBA_NONBLOCKING {
        const float* a = f.a + f.first;
        const float* b = f.b + f.first;
        for (int n = from; n < to; ++n) {
            weights += w[n];
            sumL += w[n] * static_cast<double>(a[n]);
            if constexpr (Stereo)
                sumR += w[n] * static_cast<double>(b[n]);
        }
    }

    template <bool Stereo>
    static void addPair(const Fast& x, const Fast& y, const double* kx, const double* ky, double& wx, double& lx,
                        double& rx, double& wy, double& ly, double& ry) noexcept HBA_NONBLOCKING {
        const float* xa = x.a + x.first;
        const float* xb = x.b + x.first;
        const float* ya = y.a + y.first;
        const float* yb = y.b + y.first;
        const int both = std::min(x.taps, y.taps);
        for (int n = 0; n < both; ++n) {
            wx += kx[n];
            lx += kx[n] * static_cast<double>(xa[n]);
            if constexpr (Stereo)
                rx += kx[n] * static_cast<double>(xb[n]);
            wy += ky[n];
            ly += ky[n] * static_cast<double>(ya[n]);
            if constexpr (Stereo)
                ry += ky[n] * static_cast<double>(yb[n]);
        }
        add<Stereo>(x, kx, both, x.taps, wx, lx, rx);
        add<Stereo>(y, ky, both, y.taps, wy, ly, ry);
    }

    void tap(const Fast& f, int n, double& weights, double& sumL, double& sumR) const noexcept HBA_NONBLOCKING {
        const std::int64_t i = f.first + n;
        const double w = kernel(std::abs(static_cast<double>(i) - f.pos) * f.scale, f.kernelIndex);
        weights += w;
        const auto at = static_cast<std::size_t>(i);
        sumL += w * static_cast<double>(f.a[at]);
        if (f.stereo)
            sumR += w * static_cast<double>(f.b[at]);
    }

    static void finish(const Fast& f, double weights, double sumL, double sumR, float& left,
                       float& right) noexcept HBA_NONBLOCKING {
        left = right = 0.0f;
        if (weights <= 1.0e-9)
            return;
        left = static_cast<float>(sumL / weights);
        right = f.stereo ? static_cast<float>(sumR / weights) : left;
    }

    // One level's read: level 0 is the file itself.
    int readLevel(const SampleView& view, const SampleBounds& bounds, int k, const LevelPlan& plan, double position,
                  const LoopSpan& fold, float& left, float& right) const noexcept HBA_NONBLOCKING {
        left = right = 0.0f;
        Setup s;
        switch (setupLevel(view, bounds, k, plan, position, fold, s)) {
        case Kind::none:
            return 0;
        case Kind::frame:
            left = s.fast.a[s.frame];
            right = s.fast.stereo ? s.fast.b[s.frame] : left;
            return 1;
        case Kind::fast:
            return sum(s.fast, left, right);
        case Kind::general:
            break;
        }
        using Index = std::int64_t;
        const Fast& f = s.fast;
        const Index ia = s.ia, period = s.period, start = s.start, end = s.end;
        double sumL = 0.0, sumR = 0.0, weights = 0.0;
        for (Index i = s.firstTap; i <= s.lastTap; ++i) {
            const double w = kernel(std::abs(static_cast<double>(i) - f.pos) * f.scale, f.kernelIndex);
            weights += w;
            Index j = i;
            if (period > 0) {
                if (s.mirror) {
                    const Index m = ((i - ia) % (2 * period) + 2 * period) % (2 * period);
                    j = ia + (m < period ? m : 2 * period - 1 - m);
                } else {
                    j = ia + ((i - ia) % period + period) % period;
                }
            }
            if (j < start || j >= end)
                continue;
            const auto at = static_cast<std::size_t>(j);
            sumL += w * static_cast<double>(f.a[at]);
            if (f.stereo)
                sumR += w * static_cast<double>(f.b[at]);
        }
        finish(f, weights, sumL, sumR, left, right);
        return f.taps;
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
    mutable Plan plan_{};
};

} // namespace hba::dsp
