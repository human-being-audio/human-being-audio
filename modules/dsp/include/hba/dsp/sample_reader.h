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
// continue round it, so a loop of whole frames shorter than the kernel still reads only itself. Where the loop
// begins or ends between frames a tap it carries lands between frames too, and takes the file's value there: read
// with the seam kernel (kSeamHalfTaps, kSeamBeta) from the frames round that point, those beside the loop included,
// so a seamless loop reads at its seam as the unlooped file does. PingPong turns half a frame inside each end
// (kPingPongTurn, sample_view.h), the taps as the positions.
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
    // What a tap carried between frames by a loop is read with: its error is under the reads' own, so a tap read
    // there differs from the frame it stands for by under -103 dB from 0 to 16 kHz at 48 kHz (the reads' own
    // kernel's is about -72 dB).
    static constexpr int kSeamHalfTaps = 20;
    static constexpr double kSeamBeta = 10.5;

    struct Table {
        // value and slope at each point, from 0 to the kernel's half-width in taps, for each kernel
        std::array<std::array<float, kHalfTaps * kTableResolution + 2>, kKernels> value{};
        std::array<std::array<float, kHalfTaps * kTableResolution + 2>, kKernels> slope{};
        std::array<float, kSeamHalfTaps * kTableResolution + 2> seamValue{}, seamSlope{};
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

    // While one is held, a tap a loop carries between frames is read once with the seam kernel for every read folded
    // in that loop, not once a read: the frames inside the bounds must not change meanwhile, as within an engine's
    // call (sample_view.h). Without one every read makes its own.
    class SeamScope {
      public:
        explicit SeamScope(SampleReader& reader) noexcept HBA_NONBLOCKING : reader_(reader) {
            reader_.forgetSeams();
            reader_.keeping_ = true;
        }
        ~SeamScope() noexcept HBA_NONBLOCKING {
            reader_.keeping_ = false;
            reader_.forgetSeams();
        }
        SeamScope(const SeamScope&) = delete;
        SeamScope& operator=(const SeamScope&) = delete;

      private:
        SampleReader& reader_;
    };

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

    // The frames a read folded in `loop` may take, [lo, hi), within its bounds: the loop's own where it begins and
    // ends on whole frames, and where either end lies between frames those the seam kernel reaches beside it too. Only
    // level 0 folds near the loop's ends, where no level's taps are clear of them.
    static void foldReach(const LoopSpan& loop, double& lo, double& hi) noexcept HBA_NONBLOCKING {
        const bool whole = loop.a == std::floor(loop.a) && loop.b == std::floor(loop.b);
        const double beside = whole ? 0.0 : kSeamHalfTaps + 1.0;
        lo = loop.a - beside;
        hi = loop.b + beside;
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
        // A loop that begins or ends between frames, its ends at the level's scale: read by readFolded.
        bool fractional = false;
        double loopA = 0.0, loopB = 0.0;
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
            const double loopA = std::clamp(fold.a * scaleK, -kFarFrames, kFarFrames);
            const double loopB = std::clamp(fold.b * scaleK, -kFarFrames, kFarFrames);
            s.mirror = fold.wrap == LoopWrap::pingPong;
            if (loopA == std::floor(loopA) && loopB == std::floor(loopB)) {
                s.ia = static_cast<Index>(std::llround(loopA));
                const auto ib = static_cast<Index>(std::llround(loopB));
                s.period = std::max(Index{1}, ib - s.ia);
                if (s.firstTap >= s.ia && s.lastTap < s.ia + s.period)
                    s.period = 0; // the whole kernel is inside: nothing to fold
            } else {
                s.fractional = true;
                s.loopA = loopA;
                s.loopB = loopB;
                const double first = static_cast<double>(s.firstTap), last = static_cast<double>(s.lastTap);
                const bool inside = s.mirror ? first >= loopA - kPingPongTurn && last <= loopB - kPingPongTurn
                                             : first >= loopA && last < loopB;
                s.period = inside ? 0 : 1;
            }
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
        if (s.fractional && s.period != 0)
            return readFolded(s, left, right);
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

    // What a read folded in a loop that begins or ends between frames takes beside the taps inside it: the level's
    // frames, its bounds and the loop at its scale.
    struct SeamSpan {
        const float* a = nullptr;
        const float* b = nullptr;
        bool stereo = false;
        std::int64_t start = 0, end = 0;
        double loopA = 0.0, loopB = 0.0;
        bool mirror = false;
    };
    static bool sameSpan(const SeamSpan& x, const SeamSpan& y) noexcept HBA_NONBLOCKING {
        return x.a == y.a && x.b == y.b && x.stereo == y.stereo && x.start == y.start && x.end == y.end &&
               x.loopA == y.loopA && x.loopB == y.loopB && x.mirror == y.mirror;
    }
    static SeamSpan spanOf(const Setup& s) noexcept HBA_NONBLOCKING {
        return {s.fast.a, s.fast.b, s.fast.stereo, s.start, s.end, s.loopA, s.loopB, s.mirror};
    }

    // A read whose taps cross a loop that begins or ends between frames. A tap outside the loop takes the file's
    // value at the point inside it that the loop puts there (a loop's length on, or mirrored where pingPong turns),
    // read at unit rate with the seam kernel from the frames round that point. Past the bounds, where there are no
    // frames, the loop's continuation stands in for them, made from the frames inside. Where the loop fills the
    // region between them, each continuation is read partly from the other, so the two are settled together (settle);
    // past kMade frames from a bound the integer fold's frames stand in. Each tap's value is the loop's, the bounds'
    // and the file's alone, whichever taps were taken before it.
    class Seam {
      public:
        Seam() = default;
        Seam(const Table& table, const SeamSpan& span) noexcept HBA_NONBLOCKING
            : table_(&table),
              s_(span),
              length_(span.loopB - span.loopA),
              firstFrame_(static_cast<std::int64_t>(std::ceil(span.loopA))),
              frames_(std::max<std::int64_t>(1, static_cast<std::int64_t>(std::ceil(span.loopB)) - firstFrame_)) {}

        const SeamSpan& span() const noexcept HBA_NONBLOCKING { return s_; }
        // Tap i of the outer read: whether the loop folds it, and if so the file's value where.
        bool folds(std::int64_t i) const noexcept HBA_NONBLOCKING {
            const auto x = static_cast<double>(i);
            return s_.mirror ? x < s_.loopA - kPingPongTurn || x > s_.loopB - kPingPongTurn
                             : x < s_.loopA || x >= s_.loopB;
        }
        // The first tap the loop folds past its end, and the first before its start, counting outward.
        std::int64_t firstAbove() const noexcept HBA_NONBLOCKING {
            return s_.mirror ? static_cast<std::int64_t>(std::floor(s_.loopB - kPingPongTurn)) + 1
                             : static_cast<std::int64_t>(std::ceil(s_.loopB));
        }
        std::int64_t firstBelow() const noexcept HBA_NONBLOCKING {
            return static_cast<std::int64_t>(std::ceil(s_.mirror ? s_.loopA - kPingPongTurn : s_.loopA)) - 1;
        }
        void tap(std::int64_t i, double& l, double& r) noexcept HBA_NONBLOCKING {
            std::int64_t base = 0;
            double t = 0.0;
            place(i, base, t);
            point(base, t, l, r, Depth::outer);
        }
        int work() const noexcept HBA_NONBLOCKING { return work_; }

      private:
        enum class Depth : std::uint8_t { outer, continuation };

        // Where the loop puts tap i, as a frame and the fraction past it: shift by whole loops, or mirror.
        void place(std::int64_t i, std::int64_t& base, double& t) const noexcept HBA_NONBLOCKING {
            const auto x = static_cast<double>(i);
            if (!s_.mirror) {
                double n = std::floor((x - s_.loopA) / length_);
                for (int pass = 0; pass < 2; ++pass) {
                    const double q = x - n * length_;
                    n += q < s_.loopA ? -1.0 : q >= s_.loopB ? 1.0 : 0.0;
                }
                shifted(i, -n * length_, base, t);
                return;
            }
            const double a = s_.loopA - kPingPongTurn, span = 2.0 * length_;
            const double n = std::floor((x - a) / span);
            if (x - a - n * span <= length_)
                shifted(i, -n * span, base, t);
            else
                mirrored(i, 2.0 * a + (n + 1.0) * span, base, t);
        }
        // Tap i at i + c, or at c - i, as a frame and a fraction shared by every tap moved by the same c.
        static void shifted(std::int64_t i, double c, std::int64_t& base, double& t) noexcept HBA_NONBLOCKING {
            const double whole = std::floor(c);
            base = i + static_cast<std::int64_t>(whole);
            t = c - whole;
        }
        static void mirrored(std::int64_t i, double c, std::int64_t& base, double& t) noexcept HBA_NONBLOCKING {
            const double whole = std::floor(c);
            base = static_cast<std::int64_t>(whole) - i;
            t = c - whole;
        }

        // The file's value at frame `base` plus `t`: the frame itself, or the kernel's sum round it.
        void point(std::int64_t base, double t, double& l, double& r, Depth depth) noexcept HBA_NONBLOCKING {
            if (t <= 0.0) {
                frame(base, l, r, depth);
                ++work_;
                return;
            }
            Weights& w = depth == Depth::outer ? outer_ : continuation_;
            weigh(w, t);
            double sumL = 0.0, sumR = 0.0;
            const std::int64_t from = base - kSeamHalfTaps + 1;
            work_ += 2 * kSeamHalfTaps;
            if (from >= s_.start && from + 2 * kSeamHalfTaps <= s_.end) {
                const float* a = s_.a + from;
                for (int n = 0; n < 2 * kSeamHalfTaps; ++n)
                    sumL += w.g[static_cast<std::size_t>(n)] * static_cast<double>(a[n]);
                if (s_.stereo) {
                    const float* b = s_.b + from;
                    for (int n = 0; n < 2 * kSeamHalfTaps; ++n)
                        sumR += w.g[static_cast<std::size_t>(n)] * static_cast<double>(b[n]);
                } else {
                    sumR = sumL;
                }
                l = sumL * w.norm;
                r = sumR * w.norm;
                return;
            }
            for (int n = 0; n < 2 * kSeamHalfTaps; ++n) {
                double fl = 0.0, fr = 0.0;
                frame(from + n, fl, fr, depth);
                sumL += w.g[static_cast<std::size_t>(n)] * fl;
                sumR += w.g[static_cast<std::size_t>(n)] * fr;
            }
            l = sumL * w.norm;
            r = sumR * w.norm;
        }

        // The seam kernel's weights about a point `t` past a frame, normalised, the last ones kept: the taps a loop
        // moves by the same distance share them.
        struct Weights {
            std::array<double, 2 * kSeamHalfTaps> g{};
            double t = -1.0, norm = 0.0;
        };
        void weigh(Weights& out, double t) const noexcept HBA_NONBLOCKING {
            if (t == out.t)
                return;
            out.t = t;
            double sum = 0.0;
            constexpr int half = kSeamHalfTaps;
            for (int n = 0; n < 2 * half; ++n) {
                const double d = n < half ? t + (half - 1 - n) : (n - half + 1) - t;
                const double x = d * kTableResolution;
                double w = 0.0;
                if (x < static_cast<double>(half * kTableResolution)) {
                    const auto j = static_cast<std::size_t>(x);
                    w = static_cast<double>(table_->seamValue[j]) +
                        (x - static_cast<double>(j)) * static_cast<double>(table_->seamSlope[j]);
                }
                out.g[static_cast<std::size_t>(n)] = w;
                sum += w;
            }
            out.norm = sum > 1.0e-9 ? 1.0 / sum : 0.0;
        }

        // A frame of the file, or past the bounds the loop's continuation there, made in order outward from the
        // bound; while one is made, the integer fold's frames past the bounds.
        void frame(std::int64_t j, double& l, double& r, Depth depth) noexcept HBA_NONBLOCKING {
            if (j >= s_.start && j < s_.end) {
                const auto at = static_cast<std::size_t>(j);
                l = static_cast<double>(s_.a[at]);
                r = s_.stereo ? static_cast<double>(s_.b[at]) : l;
                return;
            }
            const bool past = j >= s_.end;
            const std::int64_t m = past ? j - s_.end : s_.start - 1 - j;
            Side& side = past ? past_ : before_;
            if (depth == Depth::outer && m < kMade) {
                while (side.made <= m)
                    make(past, side);
                l = side.l[static_cast<std::size_t>(m)];
                r = side.r[static_cast<std::size_t>(m)];
                return;
            }
            loopFrame(j, l, r);
        }

        static constexpr int kMade = kSeamHalfTaps + 1;
        // Settling gains about 19 dB a pass on a loop longer than the kernel, at its own floor within 6 to 10 passes.
        // From two frames it contracts wherever the loop lies (0.81 a pass at worst), and 12 passes read a seamless
        // tone as well as 24. It stops once no frame moves by more than kSettled of the largest. Under two frames,
        // where a loop repeats at or above half the rate, a pass can grow what is left (1.16 at worst): one pass.
        static constexpr int kSettlePasses = 12;
        static constexpr double kSettled = 1.0e-6;
        // How many repeats a continuation frame looks through for one the bounds hold: enough for a loop of one frame.
        static constexpr int kRepeats = 2 * kSeamHalfTaps + 4;
        struct Side {
            std::array<double, kMade> l{}, r{};
            int made = 0;
        };

        // The next frame of the continuation past one bound: the file where the loop repeats it, the nearest repeat
        // (whole loops inward, or mirrored where pingPong turns) whose kernel the bounds hold. With none, both
        // continuations are settled at once.
        void make(bool past, Side& side) noexcept HBA_NONBLOCKING {
            std::int64_t base = 0;
            double t = 0.0;
            if (!source(past, side.made, base, t)) {
                settle();
                return;
            }
            double l = 0.0, r = 0.0;
            point(base, t, l, r, Depth::continuation);
            side.l[static_cast<std::size_t>(side.made)] = l;
            side.r[static_cast<std::size_t>(side.made)] = r;
            ++side.made;
        }

        // Where frame m of the continuation past one bound is read: the nearest repeat whose kernel the bounds hold,
        // or with none (false) the nearest.
        bool source(bool past, int m, std::int64_t& base, double& t) const noexcept HBA_NONBLOCKING {
            const std::int64_t j = past ? s_.end + m : s_.start - 1 - m;
            for (int k = 0; k < kRepeats; ++k) {
                repeat(j, past, k, base, t);
                if (t <= 0.0 ? base >= s_.start && base < s_.end
                             : base - kSeamHalfTaps + 1 >= s_.start && base + kSeamHalfTaps < s_.end)
                    return true;
            }
            repeat(j, past, 0, base, t);
            return false;
        }

        // Both continuations at once, where a frame of either has no repeat the bounds hold (a loop that fills the
        // region between them): each such frame read at its nearest repeat from the frames inside and both
        // continuations as they stand, starting from the integer fold, pass after pass until none moves. What it takes
        // from inside the bounds, and past kMade from the integer fold, is summed once.
        void settle() noexcept HBA_NONBLOCKING {
            struct From {
                std::int64_t base = 0;
                double t = 0.0, l = 0.0, r = 0.0;
                bool held = true;
            };
            std::array<std::array<From, kMade>, 2> from{};
            double peak = 0.0;
            for (std::size_t s = 0; s < 2; ++s) {
                const bool past = s == 0;
                Side& side = past ? past_ : before_;
                for (int m = side.made; m < kMade; ++m) {
                    From& f = from[s][static_cast<std::size_t>(m)];
                    f.held = source(past, m, f.base, f.t);
                    double l = 0.0, r = 0.0;
                    if (f.held) {
                        point(f.base, f.t, l, r, Depth::continuation);
                    } else {
                        fixedPart(f.base, f.t, f.l, f.r);
                        loopFrame(past ? s_.end + m : s_.start - 1 - m, l, r);
                    }
                    side.l[static_cast<std::size_t>(m)] = l;
                    side.r[static_cast<std::size_t>(m)] = r;
                    peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
                }
                side.made = kMade;
            }
            const int passes = length_ < 2.0 ? 1 : kSettlePasses;
            for (int pass = 0; pass < passes; ++pass) {
                double moved = 0.0;
                for (std::size_t s = 0; s < 2; ++s) {
                    Side& side = s == 0 ? past_ : before_;
                    for (std::size_t m = 0; m < static_cast<std::size_t>(kMade); ++m) {
                        const From& f = from[s][m];
                        if (f.held)
                            continue;
                        double l = f.l, r = f.r;
                        settledPart(f.base, f.t, l, r);
                        moved = std::max(moved, std::max(std::abs(l - side.l[m]), std::abs(r - side.r[m])));
                        side.l[m] = l;
                        side.r[m] = r;
                    }
                }
                if (moved <= kSettled * peak)
                    break;
            }
        }

        // Whether frame j is one of the first kMade past either bound, which settle.
        bool settles(std::int64_t j) const noexcept HBA_NONBLOCKING {
            return (j < s_.start && s_.start - 1 - j < kMade) || (j >= s_.end && j - s_.end < kMade);
        }

        // What the file's value at frame `base` plus `t` takes from the frames that do not settle, unnormalised.
        void fixedPart(std::int64_t base, double t, double& l, double& r) noexcept HBA_NONBLOCKING {
            l = r = 0.0;
            if (t <= 0.0) {
                if (!settles(base))
                    frame(base, l, r, Depth::continuation);
                ++work_;
                return;
            }
            weigh(continuation_, t);
            const Weights& w = continuation_;
            const std::int64_t from = base - kSeamHalfTaps + 1, to = from + 2 * kSeamHalfTaps;
            work_ += 2 * kSeamHalfTaps;
            const std::int64_t in = std::max(from, s_.start), out = std::min(to, s_.end);
            for (std::int64_t j = in; j < out; ++j) {
                const auto n = static_cast<std::size_t>(j - from), at = static_cast<std::size_t>(j);
                l += w.g[n] * static_cast<double>(s_.a[at]);
                if (s_.stereo)
                    r += w.g[n] * static_cast<double>(s_.b[at]);
            }
            if (!s_.stereo)
                r = l;
            for (std::int64_t j = from; j < to; ++j) {
                if ((j >= in && j < out) || settles(j))
                    continue;
                double fl = 0.0, fr = 0.0;
                loopFrame(j, fl, fr);
                l += w.g[static_cast<std::size_t>(j - from)] * fl;
                r += w.g[static_cast<std::size_t>(j - from)] * fr;
            }
        }

        // The same value with what it takes from the continuations as they stand added to its fixed part, normalised.
        void settledPart(std::int64_t base, double t, double& l, double& r) noexcept HBA_NONBLOCKING {
            if (t <= 0.0) {
                if (settles(base)) {
                    const bool past = base >= s_.end;
                    const Side& side = past ? past_ : before_;
                    const auto m = static_cast<std::size_t>(past ? base - s_.end : s_.start - 1 - base);
                    l += side.l[m];
                    r += side.r[m];
                }
                ++work_;
                return;
            }
            weigh(continuation_, t);
            const Weights& w = continuation_;
            const std::int64_t from = base - kSeamHalfTaps + 1, to = from + 2 * kSeamHalfTaps;
            const std::int64_t below = std::min(to, s_.start), above = std::min(to, s_.end + kMade);
            double sumL = 0.0, sumR = 0.0;
            for (std::int64_t j = std::max(from, s_.start - kMade); j < below; ++j) {
                const auto n = static_cast<std::size_t>(j - from), m = static_cast<std::size_t>(s_.start - 1 - j);
                sumL += w.g[n] * before_.l[m];
                sumR += w.g[n] * before_.r[m];
                ++work_;
            }
            for (std::int64_t j = std::max(from, s_.end); j < above; ++j) {
                const auto n = static_cast<std::size_t>(j - from), m = static_cast<std::size_t>(j - s_.end);
                sumL += w.g[n] * past_.l[m];
                sumR += w.g[n] * past_.r[m];
                ++work_;
            }
            l = (l + sumL) * w.norm;
            r = (r + sumR) * w.norm;
        }

        // Repeat k of frame j past a bound, inward: k + 1 loops on, or for pingPong mirrored where it turns (even k)
        // and then 2 loops on each other time.
        void repeat(std::int64_t j, bool past, int k, std::int64_t& base, double& t) const noexcept HBA_NONBLOCKING {
            const double inward = past ? -1.0 : 1.0;
            if (s_.mirror && k % 2 == 0)
                mirrored(j, 2.0 * ((past ? s_.loopB : s_.loopA) - kPingPongTurn) + inward * k * length_, base, t);
            else
                shifted(j, inward * (k + 1) * length_, base, t);
        }

        // A frame of the loop itself for a frame past the bounds the continuation has not reached: the integer fold.
        void loopFrame(std::int64_t j, double& l, double& r) const noexcept HBA_NONBLOCKING {
            const std::int64_t span = s_.mirror ? 2 * frames_ : frames_;
            const std::int64_t m = ((j - firstFrame_) % span + span) % span;
            const std::int64_t at = firstFrame_ + (m < frames_ ? m : 2 * frames_ - 1 - m);
            if (at < s_.start || at >= s_.end) {
                l = r = 0.0;
                return;
            }
            const auto i = static_cast<std::size_t>(at);
            l = static_cast<double>(s_.a[i]);
            r = s_.stereo ? static_cast<double>(s_.b[i]) : l;
        }

        const Table* table_ = nullptr;
        SeamSpan s_{};
        double length_ = 1.0;
        std::int64_t firstFrame_ = 0, frames_ = 1;
        Weights outer_{}, continuation_{};
        Side past_{}, before_{};
        int work_ = 0;
    };

    // The taps a loop carries between frames, kept for every read folded in it while a SeamScope is held: outward from
    // the first tap past each end, as far as a read from inside the loop reaches at the widest kernel.
    static constexpr int kSeamKept = kHalfTaps * static_cast<int>(kMaxRate) + 2;
    // The loops whose taps are kept at once: the one the reads fold in, one a crossing fades out of, and one more.
    static constexpr int kSeamLoops = 3;
    struct SeamKept {
        bool live = false;
        Seam seam{};
        std::int64_t above = 0, below = 0;
        int aboveMade = 0, belowMade = 0;
        std::array<double, kSeamKept> aboveL{}, aboveR{}, belowL{}, belowR{};

        // Folded tap i, made now if no read has taken it since the scope began.
        void take(std::int64_t i, double& l, double& r) noexcept HBA_NONBLOCKING {
            const bool up = i >= above;
            const std::int64_t m = up ? i - above : below - i;
            if (m < 0 || m >= kSeamKept) {
                seam.tap(i, l, r);
                return;
            }
            auto& sideL = up ? aboveL : belowL;
            auto& sideR = up ? aboveR : belowR;
            int& made = up ? aboveMade : belowMade;
            const std::int64_t from = up ? above : below, step = up ? 1 : -1;
            while (made <= m) {
                const auto at = static_cast<std::size_t>(made);
                seam.tap(from + step * made, sideL[at], sideR[at]);
                ++made;
            }
            l = sideL[static_cast<std::size_t>(m)];
            r = sideR[static_cast<std::size_t>(m)];
        }
    };

    SeamKept& keptFor(const Setup& s) const noexcept HBA_NONBLOCKING {
        const SeamSpan span = spanOf(s);
        for (auto& k : seams_)
            if (k.live && sameSpan(k.seam.span(), span))
                return k;
        SeamKept& k = seams_[static_cast<std::size_t>(nextSeam_)];
        nextSeam_ = (nextSeam_ + 1) % kSeamLoops;
        k.live = true;
        k.seam = Seam(*table_, span);
        k.above = k.seam.firstAbove();
        k.below = k.seam.firstBelow();
        k.aboveMade = k.belowMade = 0;
        return k;
    }

    int readFolded(const Setup& s, float& left, float& right) const noexcept HBA_NONBLOCKING {
        const Fast& f = s.fast;
        Seam alone{};
        SeamKept* kept = nullptr;
        if (keeping_)
            kept = &keptFor(s);
        else
            alone = Seam(*table_, spanOf(s));
        const Seam& seam = kept != nullptr ? kept->seam : alone;
        const int before = seam.work();
        double sumL = 0.0, sumR = 0.0, weights = 0.0;
        for (std::int64_t i = s.firstTap; i <= s.lastTap; ++i) {
            const double w = kernel(std::abs(static_cast<double>(i) - f.pos) * f.scale, f.kernelIndex);
            weights += w;
            if (w == 0.0)
                continue;
            if (!seam.folds(i)) {
                if (i < s.start || i >= s.end)
                    continue;
                const auto at = static_cast<std::size_t>(i);
                sumL += w * static_cast<double>(f.a[at]);
                if (f.stereo)
                    sumR += w * static_cast<double>(f.b[at]);
                continue;
            }
            double l = 0.0, r = 0.0;
            if (kept != nullptr)
                kept->take(i, l, r);
            else
                alone.tap(i, l, r);
            sumL += w * l;
            sumR += w * r;
        }
        finish(f, weights, sumL, sumR, left, right);
        return f.taps + seam.work() - before;
    }

    static Table build() {
        Table t;
        const auto fill = [](float* values, float* slopes, std::size_t n, double half, double beta) {
            const double norm = sample_reader_detail::besselI0(beta);
            const auto value = [norm, half, beta](double x) {
                if (x >= half)
                    return 0.0;
                const double sinc = x == 0.0 ? 1.0 : std::sin(kPi * x) / (kPi * x);
                const double u = x / half;
                return sinc * sample_reader_detail::besselI0(beta * std::sqrt(std::max(0.0, 1.0 - u * u))) / norm;
            };
            for (std::size_t i = 0; i < n; ++i) {
                const double y0 = value(static_cast<double>(i) / kTableResolution);
                const double y1 = value(static_cast<double>(i + 1) / kTableResolution);
                values[i] = static_cast<float>(y0);
                slopes[i] = static_cast<float>(y1 - y0);
            }
        };
        for (std::size_t k = 0; k < kKernels; ++k)
            fill(t.value[k].data(), t.slope[k].data(), t.value[k].size(), kHalfTapsOf[k], kBeta);
        fill(t.seamValue.data(), t.seamSlope.data(), t.seamValue.size(), kSeamHalfTaps, kSeamBeta);
        return t;
    }

    const Table* table_ = nullptr;
    mutable Plan plan_{};
    void forgetSeams() noexcept HBA_NONBLOCKING {
        for (auto& k : seams_)
            k.live = false;
        nextSeam_ = 0;
    }

    mutable std::array<SeamKept, kSeamLoops> seams_{};
    mutable int nextSeam_ = 0;
    bool keeping_ = false;
};

} // namespace hba::dsp
