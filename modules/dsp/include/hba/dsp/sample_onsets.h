// SPDX-License-Identifier: GPL-3.0-or-later
// A hit's onsets found in a stored file as the head reaches them, and how a sample engine keeps each attack whole.
//
// Nothing is stored per file: OnsetFinder measures the file's energy in half-millisecond cells around where it is
// asked, a piece at a time, and keeps the onsets it found while the head moves on; a query past what it knows scans
// on from the end it starts at, in the direction asked, so a head moving one frame a call costs a lookup, not a
// scan, and a query of any reach is answered whole. A changed file, rate or view drops what it no longer holds. Each
// cell holds two energies: the samples', and their first differences', which weigh the top of the spectrum so a hat or
// a snare over a ringing kick still rises. Both are measured as at about kOnsetMeasureRate whatever the file's rate
// (each the mean of frames boxed to that rate), so a band-limited edge measures alike at 44.1 and 192 kHz and a cell
// costs the same; the onset's own frame is found at the file's rate.
//
// A rise is where either energy, over the next millisecond, clears kOnsetFloorDb and rises kOnsetOverWaveDb over the
// loudest cell of the kOnsetBeforeCells before it (the loudest, not the mean, so a sine's own swing within its period
// is no rise down to 42 Hz, and a swell slower than that a cell is none); cells rising within kOnsetChainCells of each
// other are one rise. A rise is a hit when it rises out of silence (a sound's start), or when it is no periodic
// wave's own and rises kOnsetRiseDb, or rises at all with a wave under it. A wave's own rise is one of three like it
// (the same energy, as loud within kOnsetRepeatDb) a period apart (within kOnsetRepeatSlack, up to
// kOnsetPeriodCells: 20 Hz; a pair whose third would fall past the view's end counts), or no kOnsetOverWaveDb louder
// than what such a run's wave held a period before it, or than what the sound held both one and two periods before
// it, for a period longer than the cells a rise looks back over (where a Reese's two saws line up after their edges
// drifted apart). So a held low saw, square, pulse or Reese, 20 to 200 Hz, is one onset, at its start, however its
// edges fall on the cells; and a hit over it is one wherever it falls on the cycle, even on an edge that hides it in
// the differences: a sine kick 13 dB over a saw within a millisecond after it, one with a click at worst at that
// edge, up to 4 ms before it (a sine kick within 10 dB of the saw, swelling through the edge's cancelling slope, can
// be found late or missed). Of hits within kOnsetQuietCells of each other, the first is the onset: a flam's grace
// note 8 dB under its stroke and the stroke are two, but two equal strokes 15 ms apart are one (the second rises
// less than kOnsetOverWaveDb over the first's tail), and a machine's roll of the same hit faster than 20 a second
// plays as the buzz it is, one onset. An onset's frame is the first, from the cell before its rise, that clears the
// level it rose to, the earliest of the rises with it. Frames outside the view's [first, frames) count as silence.
//
// The attack: where an engine starts (start()) or its head crosses an onset, it reads the file verbatim at the
// played pitch around the onset and crosses into its own resynthesis (attackGain). So a hit's first milliseconds are
// the file's own, whatever the engine does to the rest: no smeared attack, no pre-echo.
#pragma once

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/sample_view.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace hba::dsp {

inline constexpr double kOnsetCellSeconds = 0.0005;
inline constexpr double kOnsetMeasureRate = 48000.0;
inline constexpr int kOnsetBeforeCells = 24;  // 12 ms: more than half a period of a sine above 42 Hz
inline constexpr int kOnsetQuietCells = 20;   // 10 ms: a flam's two strokes are two onsets
inline constexpr int kOnsetPeriodCells = 106; // 53 ms: a 20 Hz period and its slack
inline constexpr double kOnsetRepeatSlack = 0.06;
inline constexpr double kOnsetRepeatDb = 4.0;
inline constexpr double kOnsetRiseDb = 8.0;
inline constexpr double kOnsetOverWaveDb = 4.0;
inline constexpr double kOnsetFloorDb = -70.0; // the mean square over the next millisecond, re full scale

inline constexpr double kAttackLeadSeconds = 0.0015;
inline constexpr double kAttackHoldSeconds = 0.015;
inline constexpr double kAttackFadeSeconds = 0.010;

// The verbatim read's gain where it reads `seconds` past the onset (negative before it), in seconds of the read
// itself (file frames over file rate times pitch): rising over kAttackLeadSeconds before the onset as a raised
// cosine, whole to kAttackHoldSeconds after it, falling over kAttackFadeSeconds. As a function of where the read is,
// it serves a reverse read as well: whole over the hit's loudest part, out over the lead below the onset. At a hit's
// start (`fromStart`) there is nothing before it to cross from: the read is whole from its first sample. The engine's
// own sound takes 1 - this.
inline double attackGain(double seconds, bool fromStart) noexcept HBA_NONBLOCKING {
    constexpr double pi = 3.14159265358979323846;
    if (!(seconds < kAttackHoldSeconds + kAttackFadeSeconds))
        return 0.0;
    if (seconds >= kAttackHoldSeconds)
        return 0.5 + 0.5 * std::cos(pi * (seconds - kAttackHoldSeconds) / kAttackFadeSeconds);
    if (seconds >= 0.0 || fromStart)
        return 1.0;
    if (seconds <= -kAttackLeadSeconds)
        return 0.0;
    return 0.5 - 0.5 * std::cos(pi * (seconds + kAttackLeadSeconds) / kAttackLeadSeconds);
}

class OnsetFinder {
  public:
    static constexpr double kNone = -1.0;
    // How far a scan reaches past what was asked in the direction asked, in cells (64 ms): a head moving on finds
    // the onsets ahead already known.
    static constexpr std::int64_t kScanAhead = 128;

    // Room for `cells` half-millisecond cells (4096: two seconds of file), kMinCells at least, rounded up to a power
    // of two, and for every rise and onset a scan over them can find. Allocates.
    static constexpr std::size_t kMinCells = 2048;
    void prepare(std::size_t cells = 4096) {
        std::size_t n = kMinCells;
        while (n < cells)
            n *= 2;
        energy_.assign(2 * n, 0.0f);
        // A scan reads fewer cells than the energy holds; the rises of one kind are more than kOnsetChainCells
        // apart, and onsets more than kOnsetQuietCells.
        events_.assign(2 * (n / (kOnsetChainCells + 1) + 1) + 2, Event{});
        found_.assign(n / (kOnsetQuietCells + 1) + 2, Onset{});
        // Twice what one scan finds: room is made from the far side, never at the cost of the onsets a query
        // starts among.
        known_.assign(2 * found_.size(), Onset{});
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        c0_ = c1_ = 0;
        k0_ = k1_ = 0;
        count_ = 0;
        key_ = {};
    }

    // The first onset strictly after `from` up to `to`, in the direction from one to the other: going forward the
    // smallest onset frame in (from, to], going backward the largest in [to, from). kNone when there is none. Any
    // range is answered whole: what it does not know it scans a piece at a time from the `from` end, keeping what
    // each piece finds beside what it knew, so a query that moves on with the head costs a lookup however far it
    // reaches.
    double next(const SampleView& view, double from, double to) noexcept HBA_NONBLOCKING {
        if (!bind(view) || !std::isfinite(from) || !std::isfinite(to) || from == to)
            return kNone;
        const bool forward = to > from;
        // Onsets lie in the view: nothing is scanned beyond it.
        const double lo = std::max(std::min(from, to), static_cast<double>(view.first) - 1.0);
        const double hi = std::min(std::max(from, to), static_cast<double>(view.frames));
        if (!(lo < hi))
            return kNone;
        // An onset's frame is found from the cell before its rise to its burst's end.
        const Cell a = cellOf(lo) - kOnsetBurstCells - 1;
        const Cell b = cellOf(hi) + 2;
        const Cell near = forward ? a : b;
        const Cell pieces = (b - a) / piece() + 8;
        for (Cell guard = 0; guard < pieces; ++guard) {
            // What it knows is kept where the query meets it or lies within a piece of it, so that queries spread
            // over a few seconds of file (a grain jittered, taps behind a head) share it.
            if (k1_ <= k0_ || a > k1_ + piece() || b < k0_ - piece())
                restart(near);
            if (k0_ > near) {
                extend(view, false, near);
                continue;
            }
            if (k1_ < near) {
                extend(view, true, near);
                continue;
            }
            if (forward) {
                const int i = above(from);
                if (i < count_)
                    return frameOf(i) <= to ? frameOf(i) : kNone;
                if (k1_ >= b)
                    return kNone;
                extend(view, true, b + kScanAhead);
            } else {
                const int i = below(from) - 1;
                if (i >= 0)
                    return frameOf(i) >= to ? frameOf(i) : kNone;
                if (k0_ <= a)
                    return kNone;
                extend(view, false, a - kScanAhead);
            }
        }
        return kNone;
    }

    // The cell length in frames for the view's rate.
    std::int64_t cellFrames() const noexcept HBA_NONBLOCKING { return cell_; }

  private:
    using Cell = std::int64_t;

    // An onset's frame and the cell its rise began in.
    struct Onset {
        double frame = 0.0;
        Cell cell = 0;
    };

    struct Key {
        const float* a = nullptr;
        const float* b = nullptr;
        int channels = 0;
        std::size_t first = 0;
        std::size_t frames = 0;
        double rate = 0.0;
    };

    // A frame's cell, clamped where a 64-bit count of cells holds it whatever the frame.
    Cell cellOf(double frame) const noexcept HBA_NONBLOCKING {
        constexpr double far = 4.0e15;
        return static_cast<Cell>(std::floor(std::clamp(frame / static_cast<double>(cell_), -far, far)));
    }

    // Keeps the energy the view still reads as it was; any change drops the onsets found.
    bool bind(const SampleView& view) noexcept HBA_NONBLOCKING {
        if (energy_.empty() || !readable(view))
            return false;
        const Key now{view.channel[0], view.channels > 1 ? view.channel[1] : nullptr,
                      view.channels,   view.first,
                      view.frames,     view.rate};
        if (now.a != key_.a || now.b != key_.b || now.channels != key_.channels || now.rate != key_.rate) {
            cell_ = std::max(Cell{1}, static_cast<Cell>(std::llround(kOnsetCellSeconds * view.rate)));
            box_ = std::max(Cell{1}, static_cast<Cell>(std::llround(view.rate / kOnsetMeasureRate)));
            c0_ = c1_ = 0;
            k0_ = k1_ = 0;
        } else if (now.frames != key_.frames || now.first != key_.first) {
            const Cell below = static_cast<Cell>(std::min(now.frames, key_.frames)) / cell_;
            const Cell above = (static_cast<Cell>(std::max(now.first, key_.first)) + cell_ - 1) / cell_;
            c1_ = std::clamp(below, c0_, c1_);
            c0_ = std::clamp(above, c0_, c1_);
            k0_ = k1_ = 0;
        }
        key_ = now;
        return true;
    }

    Cell capacity() const noexcept HBA_NONBLOCKING { return static_cast<Cell>(energy_.size() / 2); }
    // The most cells one scan decides: the energy it reads around them must fit.
    Cell piece() const noexcept HBA_NONBLOCKING { return capacity() - kContext; }

    // Cell c's energies: [0] the samples', [1] their differences'.
    float* energyRef(Cell c) noexcept HBA_NONBLOCKING { return energy_.data() + 2 * (c & (capacity() - 1)); }

    double energyAt(Cell c, int kind) noexcept HBA_NONBLOCKING {
        return c >= c0_ && c < c1_ ? static_cast<double>(energyRef(c)[kind]) : 0.0;
    }

    // The energies are measured as at about kOnsetMeasureRate whatever the file's rate: in boxes of box_ frames
    // within the view, each box's mean and its difference from the box before. So a band-limited edge spread over
    // the frames of a fast rate measures alike wherever it falls, and a cell costs no more than at 48 kHz.
    double boxMean(const float* x, Cell j) const noexcept HBA_NONBLOCKING {
        double sum = 0.0;
        for (Cell i = j * box_; i < (j + 1) * box_; ++i)
            sum += static_cast<double>(x[i]);
        return sum / static_cast<double>(box_);
    }

    // The power of frame i (kind 0) or of its difference from the frame before (kind 1), over the channels; no
    // difference across the view's first frame.
    static double power(const SampleView& view, Cell i, int kind) noexcept HBA_NONBLOCKING {
        double p = 0.0;
        for (int ch = 0; ch < view.channels; ++ch) {
            const float* x = view.channel[static_cast<std::size_t>(ch)];
            const double y = kind == 0 || i == static_cast<Cell>(view.first)
                                 ? (kind == 0 ? static_cast<double>(x[i]) : 0.0)
                                 : static_cast<double>(x[i]) - static_cast<double>(x[i - 1]);
            p += y * y;
        }
        return p / view.channels;
    }

    // The mean powers of the view over cell c, over the boxes that start in it (0 outside the view).
    void measure(const SampleView& view, Cell c, float* out) const noexcept HBA_NONBLOCKING {
        out[0] = out[1] = 0.0f;
        const Cell j0 = (c * cell_ + box_ - 1) / box_;
        const Cell j1 = ((c + 1) * cell_ + box_ - 1) / box_;
        const Cell lo = (static_cast<Cell>(view.first) + box_ - 1) / box_; // the first whole box in the view
        const Cell hi = static_cast<Cell>(view.frames) / box_;             // past the last
        const Cell from = std::max(j0, lo), to = std::min(j1, hi);
        if (to <= from)
            return;
        const double scale = 1.0 / static_cast<double>(box_);
        double e = 0.0, d = 0.0;
        for (int ch = 0; ch < view.channels; ++ch) {
            const float* x = view.channel[static_cast<std::size_t>(ch)];
            double last = from > lo ? boxMean(x, from - 1) : 0.0;
            if (from == lo) {
                last = boxMean(x, from);
                e += last * last;
            }
            const float* p = x + (from == lo ? from + 1 : from) * box_;
            const float* const stop = x + to * box_;
            const auto box = [&](const float* at) {
                if (box_ == 2)
                    return static_cast<double>(at[0] + at[1]) * scale;
                if (box_ == 4)
                    return static_cast<double>((at[0] + at[1]) + (at[2] + at[3])) * scale;
                float sum = 0.0f;
                for (Cell k = 0; k < box_; ++k)
                    sum += at[k];
                return static_cast<double>(sum) * scale;
            };
            // Two boxes a step, each into its own sums, so neither waits on the other's.
            double e1 = 0.0, d1 = 0.0;
            for (; p + box_ < stop; p += 2 * box_) {
                const double y0 = box_ == 1 ? static_cast<double>(p[0]) : box(p);
                const double y1 = box_ == 1 ? static_cast<double>(p[1]) : box(p + box_);
                e += y0 * y0;
                e1 += y1 * y1;
                d += (y0 - last) * (y0 - last);
                d1 += (y1 - y0) * (y1 - y0);
                last = y1;
            }
            if (p < stop) {
                const double y = box(p);
                e += y * y;
                d += (y - last) * (y - last);
            }
            e += e1;
            d += d1;
        }
        const double n = static_cast<double>(j1 - j0) * view.channels;
        out[0] = static_cast<float>(e / n);
        out[1] = static_cast<float>(d / n);
    }

    // Makes cells [lo, hi) valid, as many as fit.
    void ensure(const SampleView& view, Cell lo, Cell hi) noexcept HBA_NONBLOCKING {
        const Cell cap = capacity();
        hi = std::min(hi, lo + cap);
        if (c1_ <= c0_ || c1_ <= lo || c0_ >= hi)
            c0_ = c1_ = lo;
        while (c0_ > lo) {
            --c0_;
            measure(view, c0_, energyRef(c0_));
            if (c1_ - c0_ > cap)
                --c1_;
        }
        while (c1_ < hi) {
            measure(view, c1_, energyRef(c1_));
            ++c1_;
            if (c1_ - c0_ > cap)
                ++c0_;
        }
    }

    // A rise and the energy of its kind that rose: its first cell, kind, the loudest cell before it (`base`) and
    // the energy over its first millisecond (`now`), the most of that energy over kOnsetBurstCells from any of its
    // cells (wherever on the cells an edge falls) and how many cells it went on rising (`span`), whether it rose out
    // of silence, whether it rose kOnsetRiseDb over its base, and the period of the run of rises like it that it is
    // one of (0 if none).
    struct Event {
        Cell cell = 0;
        double base = 0.0, now = 0.0, burst = 0.0;
        Cell span = 0;
        Cell period = 0;
        int kind = 0;
        bool fromSilence = false, strong = false;
    };
    static constexpr int kOnsetBurstCells = 4;
    // Rises less than this many cells apart are one rise going on.
    static constexpr int kOnsetChainCells = 4;
    static constexpr Cell kRepeatSlackCells = static_cast<Cell>(kOnsetRepeatSlack * kOnsetPeriodCells) + 1;
    // How far a rise's verdict reads the rises before and after it: a period back to the runs before it, and theirs
    // a period back and two on (and the rises going on with the last onset a scan reports), with kSettleRises more
    // for a rise going on, or an edge's burst left out, where a scan starts or ends to come out as at any other.
    static constexpr Cell kSettleRises = 32;
    static constexpr Cell kReachBack = 2 * kOnsetPeriodCells + 2 + kSettleRises;
    static constexpr Cell kReachAhead = 2 * kOnsetPeriodCells + kRepeatSlackCells + kOnsetChainCells + 2 + kSettleRises;
    // How far before what it reports a scan starts deciding, so a hit's merging with the one before it is decided
    // as at any other scan.
    static constexpr Cell kSettle = 2 * kOnsetQuietCells;
    static constexpr Cell kContext = kSettle + kReachBack + kReachAhead + kOnsetBeforeCells + kOnsetBurstCells + 2;
    static_assert(static_cast<Cell>(kMinCells) > kContext + 2 * kScanAhead,
                  "kMinCells must hold a scan's context and twice how far it reaches ahead");

    static bool alike(const Event& x, const Event& y) noexcept HBA_NONBLOCKING {
        constexpr double db = kOnsetRepeatDb * 0.230258509299404568; // ln(10) / 10
        return x.kind == y.kind && std::abs(std::log(x.burst / y.burst)) <= db;
    }

    // The first of events_[0, count) at or after `cell`.
    int firstFrom(double cell, int count) const noexcept HBA_NONBLOCKING {
        int lo = 0, hi = count;
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            if (static_cast<double>(events_[static_cast<std::size_t>(mid)].cell) < cell)
                lo = mid + 1;
            else
                hi = mid;
        }
        return lo;
    }

    // An event like `like` within the slack of `cell`, among events_[0, count).
    bool eventNear(double cell, double slack, const Event& like, int count) const noexcept HBA_NONBLOCKING {
        for (int i = firstFrom(cell - slack, count); i < count; ++i) {
            const Event& e = events_[static_cast<std::size_t>(i)];
            if (static_cast<double>(e.cell) > cell + slack)
                break;
            if (alike(e, like))
                return true;
        }
        return false;
    }

    // The period of a run of three rises like event i a period apart that it starts or is within (the last is a
    // period on from one before it: echo() finds it), the third taken as there past the view's last rise; 0 if none.
    Cell runPeriod(int i, int count, Cell lastCell) const noexcept HBA_NONBLOCKING {
        const Event& e = events_[static_cast<std::size_t>(i)];
        for (int j = firstFrom(static_cast<double>(e.cell - kOnsetPeriodCells), count); j < count; ++j) {
            const Event& o = events_[static_cast<std::size_t>(j)];
            const Cell period = std::abs(e.cell - o.cell);
            if (o.cell > e.cell + kOnsetPeriodCells)
                break;
            if (j == i || period == 0 || !alike(o, e))
                continue;
            const double slack = std::max(2.0, kOnsetRepeatSlack * static_cast<double>(period));
            const double p = static_cast<double>(period);
            const double near = static_cast<double>(o.cell), self = static_cast<double>(e.cell);
            // o a period before e: one more after e; o a period after e: one more after o.
            const double third = (o.cell < e.cell ? self : near) + p;
            if (third - slack > static_cast<double>(lastCell) || eventNear(third, slack, e, count))
                return period;
        }
        return 0;
    }

    double burstAt(Cell c, int kind) noexcept HBA_NONBLOCKING {
        double sum = 0.0;
        for (Cell q = c; q < c + kOnsetBurstCells; ++q)
            sum += energyAt(q, kind);
        return sum;
    }

    // The most energy of event e's kind over a burst's length a period before any of its cells (within two).
    double echo(const Event& e, Cell period) noexcept HBA_NONBLOCKING {
        double most = 0.0;
        for (Cell d = -2; d <= e.span + 2; ++d)
            most = std::max(most, burstAt(e.cell - period + d, e.kind));
        return most;
    }

    // Whether event e's burst is no kOnsetOverWaveDb louder than what the sound held both a period and two periods
    // before it, for a period from kOnsetBeforeCells to kOnsetPeriodCells: the edge of a wave too slow for the cells
    // before a rise to hold its last edge, rising where none ran before it, as where a Reese's two saws line up.
    bool heldTwice(const Event& e, double over) noexcept HBA_NONBLOCKING {
        const double least = e.burst / over;
        for (Cell period = kOnsetBeforeCells; period <= kOnsetPeriodCells; ++period)
            if (echo(e, period) >= least && echo(e, 2 * period) >= least)
                return true;
        return false;
    }

    // Whether event i is a hit: out of silence; or no periodic wave's rise, being in no run, rising
    // kOnsetOverWaveDb over what every run in the period before it held a period before it and over what the
    // sound held twice before it (heldTwice), and either rising kOnsetRiseDb or over such a wave.
    bool hit(int i, int count) noexcept HBA_NONBLOCKING {
        const Event& e = events_[static_cast<std::size_t>(i)];
        if (e.fromSilence)
            return true;
        if (e.period != 0)
            return false;
        const double over = std::pow(10.0, kOnsetOverWaveDb / 10.0);
        bool wave = false;
        for (int j = firstFrom(static_cast<double>(e.cell - kOnsetPeriodCells), count); j < count; ++j) {
            const Event& o = events_[static_cast<std::size_t>(j)];
            if (o.cell > e.cell)
                break;
            if (o.period == 0)
                continue;
            wave = true;
            if (e.burst <= over * echo(e, o.period))
                return false;
        }
        if (heldTwice(e, over))
            return false;
        return e.strong || wave;
    }

    // The window of cells whose onsets are all known, emptied to start at `at`.
    void restart(Cell at) noexcept HBA_NONBLOCKING {
        k0_ = k1_ = at;
        count_ = 0;
    }

    double frameOf(int i) const noexcept HBA_NONBLOCKING { return known_[static_cast<std::size_t>(i)].frame; }

    // How many known onsets lie at or below `frame`, and below it: the first above it, and the last below it plus one.
    int above(double frame) const noexcept HBA_NONBLOCKING {
        int lo = 0, hi = count_;
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            if (frameOf(mid) <= frame)
                lo = mid + 1;
            else
                hi = mid;
        }
        return lo;
    }
    int below(double frame) const noexcept HBA_NONBLOCKING {
        int lo = 0, hi = count_;
        while (lo < hi) {
            const int mid = (lo + hi) / 2;
            if (frameOf(mid) < frame)
                lo = mid + 1;
            else
                hi = mid;
        }
        return lo;
    }

    // Scans one piece beyond the window toward `target`, up from its top or down from its bottom, and keeps what it
    // finds. Room is made from the far side; known_ holds twice what a piece can find, so the onsets a query starts
    // among, at most one within its reach of where it starts, are never what makes room.
    void extend(const SampleView& view, bool up, Cell target) noexcept HBA_NONBLOCKING {
        const Cell a = up ? k1_ : std::max(target, k0_ - piece());
        Cell b = up ? std::min(target, k1_ + piece()) : k0_;
        if (b <= a) {
            restart(target);
            return;
        }
        const Cell asked = b;
        const int n = scan(view, a, b);
        if (!up && b < asked) {
            // The scan ran out of room short of what is known (prepare sizes it so it never does): what it found
            // is all that is known.
            for (int i = 0; i < n; ++i)
                known_[static_cast<std::size_t>(i)] = found_[static_cast<std::size_t>(i)];
            count_ = n;
            k0_ = a;
            k1_ = b;
            return;
        }
        const int drop = std::clamp(count_ + n - static_cast<int>(known_.size()), 0, count_);
        if (up) {
            if (drop > 0)
                k0_ = std::max(k0_, known_[static_cast<std::size_t>(drop - 1)].cell + kOnsetBurstCells + 1);
            for (int i = drop; i < count_; ++i)
                known_[static_cast<std::size_t>(i - drop)] = known_[static_cast<std::size_t>(i)];
            count_ -= drop;
            for (int i = 0; i < n; ++i)
                known_[static_cast<std::size_t>(count_ + i)] = found_[static_cast<std::size_t>(i)];
            count_ += n;
            k1_ = b;
        } else {
            if (drop > 0)
                k1_ = known_[static_cast<std::size_t>(count_ - drop)].cell;
            count_ -= drop;
            for (int i = count_ - 1; i >= 0; --i)
                known_[static_cast<std::size_t>(i + n)] = known_[static_cast<std::size_t>(i)];
            for (int i = 0; i < n; ++i)
                known_[static_cast<std::size_t>(i)] = found_[static_cast<std::size_t>(i)];
            count_ += n;
            k0_ = a;
        }
    }

    // Finds the onsets in cells [a, b) into found_ and returns how many; b comes back where what was decided ends
    // (lower only where what a scan holds ran out first, which prepare's sizes rule out). A rise's verdict depends on
    // the rises kReachBack before and kReachAhead after it, so the scan reads that far beyond [a, b) and starts
    // deciding kSettle before a: its decisions do not depend on where it starts, and pieces side by side find what
    // one scan over them would.
    int scan(const SampleView& view, Cell a, Cell& b) noexcept HBA_NONBLOCKING {
        b = std::min(b, a + piece());
        const Cell from = a - kSettle - kReachBack;
        Cell end = b + kReachAhead;
        ensure(view, from - kOnsetBeforeCells, end + kOnsetBurstCells + 1);
        const double rise = std::pow(10.0, kOnsetRiseDb / 10.0);
        const double over = std::pow(10.0, kOnsetOverWaveDb / 10.0);
        const double floor = std::pow(10.0, kOnsetFloorDb / 10.0);
        // Each energy's rises on their own, so a wave's edge in one hides no hit rising in the other; and the
        // differences' against what came before but the burst of their last event out of sound (not silence), so a
        // hit just after a wave's edge rises over the wave, not over the edge.
        std::array<Cell, 2> lastRise{from - kOnsetChainCells - 1, from - kOnsetChainCells - 1};
        std::array<Cell, 2> lastEvent{from - kOnsetBeforeCells - kOnsetBurstCells,
                                      from - kOnsetBeforeCells - kOnsetBurstCells};
        std::array<int, 2> rising{-1, -1};
        const int most = static_cast<int>(events_.size());
        int count = 0;
        for (Cell c = from; c < end; ++c) {
            for (int k = 0; k < 2; ++k) {
                const auto kk = static_cast<std::size_t>(k);
                const auto counts = [&](Cell p) {
                    return k == 0 || p < lastEvent[kk] || p >= lastEvent[kk] + kOnsetBurstCells;
                };
                const double now = 0.5 * (energyAt(c, k) + energyAt(c + 1, k));
                // No rise over the cell before is no rise over the loudest.
                if (!(now > floor) || (counts(c - 1) && !(now > over * energyAt(c - 1, k))))
                    continue;
                double loudest = 0.0;
                for (Cell p = c - kOnsetBeforeCells; p < c; ++p)
                    if (counts(p))
                        loudest = std::max(loudest, energyAt(p, k));
                if (!(now > over * loudest))
                    continue;
                const bool going = c - lastRise[kk] <= kOnsetChainCells;
                lastRise[kk] = c;
                if (going) {
                    if (rising[kk] >= 0) {
                        Event& r = events_[static_cast<std::size_t>(rising[kk])];
                        r.strong = r.strong || now > rise * r.base;
                        r.burst = std::max(r.burst, burstAt(c, k));
                        r.span = c - r.cell;
                    }
                    continue;
                }
                rising[kk] = -1;
                // A rise whose burst the view's end cuts short is no event: it cannot be told from the wave's.
                if ((c + kOnsetBurstCells) * cell_ > static_cast<Cell>(view.frames))
                    continue;
                if (count == most) {
                    end = c;
                    b = std::min(b, c - kReachAhead);
                    break;
                }
                double before = 0.0;
                for (Cell p = c - kOnsetBeforeCells; p < c; ++p)
                    before = std::max(before, energyAt(p, 0));
                const bool fromSilence = before < floor;
                const bool strong = now > rise * loudest;
                rising[kk] = count;
                events_[static_cast<std::size_t>(count++)] =
                    Event{c, loudest, now, burstAt(c, k), 0, 0, k, fromSilence, strong};
                if (!fromSilence)
                    lastEvent[kk] = c;
            }
        }
        const Cell lastCell = static_cast<Cell>(view.frames) / cell_ - kOnsetBurstCells;
        for (int i = 0; i < count; ++i)
            events_[static_cast<std::size_t>(i)].period = runPeriod(i, count, lastCell);
        b = std::max(a, b);
        // Of the hits, the first of those within the quiet cells of each other is the onset, at the earliest frame
        // of those rising with it.
        int found = 0;
        Cell lastOnset = a - kSettle - kOnsetQuietCells - 1;
        for (int i = firstFrom(static_cast<double>(a - kSettle), count); i < count; ++i) {
            const Event& e = events_[static_cast<std::size_t>(i)];
            const bool with = e.cell - lastOnset <= kOnsetChainCells;
            if (e.cell >= b && !with)
                break;
            if ((e.cell - lastOnset <= kOnsetQuietCells && !with) || !hit(i, count))
                continue;
            const double cleared = std::max(e.base * (e.strong ? rise : over) / e.now, 0.01);
            if (with) {
                if (lastOnset >= a && found > 0) {
                    double& at = found_[static_cast<std::size_t>(found - 1)].frame;
                    at = std::min(at, refine(view, e.cell, e.kind, cleared));
                }
                continue;
            }
            lastOnset = e.cell;
            if (e.cell < a)
                continue;
            if (found == static_cast<int>(found_.size())) {
                b = e.cell;
                break;
            }
            found_[static_cast<std::size_t>(found++)] = Onset{refine(view, e.cell, e.kind, cleared), e.cell};
        }
        return found;
    }

    // The first frame from cell c - 1 whose power (of the kind that rose, frame by frame at the file's own rate)
    // clears the fraction `cleared` of that power over the millisecond the rise was measured on, within its burst.
    double refine(const SampleView& view, Cell c, int kind, double cleared) const noexcept HBA_NONBLOCKING {
        const Cell first = static_cast<Cell>(view.first);
        const Cell frames = static_cast<Cell>(view.frames);
        double now = 0.0;
        for (Cell i = std::max(c * cell_, first); i < std::min((c + 2) * cell_, frames); ++i)
            now += power(view, i, kind);
        const double level = cleared * now / static_cast<double>(2 * cell_);
        const Cell from = std::max((c - 1) * cell_, first);
        const Cell to = std::min((c + kOnsetBurstCells) * cell_, frames);
        for (Cell i = from; i < to; ++i)
            if (power(view, i, kind) > level)
                return static_cast<double>(i);
        return static_cast<double>(std::max(c * cell_, static_cast<Cell>(view.first)));
    }

    std::vector<float> energy_;
    std::vector<Event> events_;
    std::vector<Onset> found_, known_;
    Cell c0_ = 0, c1_ = 0; // cells whose energy is held
    Cell k0_ = 0, k1_ = 0; // cells whose onsets are all in known_
    Cell cell_ = 24;
    Cell box_ = 1;
    int count_ = 0;
    Key key_{};
};

} // namespace hba::dsp
