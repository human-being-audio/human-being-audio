// SPDX-License-Identifier: GPL-3.0-or-later
// A hit's onsets found in a stored file as the head reaches them, and how a sample engine keeps each attack whole.
//
// Nothing is stored per file: OnsetFinder measures the file's energy in half-millisecond cells around where it is
// asked and keeps those cells, and the onsets it found among them, while the head moves on; a query past what it
// holds scans ahead in the direction asked, so a head moving one frame a call costs a lookup, not a scan. A changed
// file, rate or view drops what it no longer holds. Each cell holds two energies: the samples', and their first
// differences', which weigh the top of the spectrum so a hat or a snare over a ringing kick still rises. An onset is
// a cell where either, over the next millisecond, rises kOnsetRiseDb over the loudest cell of the kOnsetBeforeCells
// before it (the loudest, not the mean, so a low sine's own swing within its period is no rise), louder than
// kOnsetFloorDb, with no other rise in the 20 ms before; its frame is the first in it that clears that level. Frames
// outside the view's [first, frames) count as silence.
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
#include <vector>

namespace hba::dsp {

inline constexpr double kOnsetCellSeconds = 0.0005;
inline constexpr int kOnsetBeforeCells = 24; // 12 ms: more than half a period of anything above 42 Hz
inline constexpr int kOnsetQuietCells = 40;  // 20 ms
inline constexpr double kOnsetRiseDb = 8.0;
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
    // The onsets held at once; fewer than this many fit in any 0.6 s of file.
    static constexpr int kMaxKnown = 32;
    // How far a scan reaches past what was asked, in cells (32 ms).
    static constexpr long kScanAhead = 64;

    // Room for `cells` half-millisecond cells (4096: two seconds of file). Allocates.
    void prepare(std::size_t cells = 4096) {
        energy_.assign(2 * std::max<std::size_t>(cells, 512), 0.0f);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        c0_ = c1_ = 0;
        k0_ = k1_ = 0;
        known_ = 0;
        key_ = {};
    }

    // The first onset strictly after `from` up to `to`, in the direction from one to the other: going forward the
    // smallest onset frame in (from, to], going backward the largest in [to, from). kNone when there is none.
    double next(const SampleView& view, double from, double to) noexcept HBA_NONBLOCKING {
        if (!bind(view) || !std::isfinite(from) || !std::isfinite(to) || from == to)
            return kNone;
        const bool forward = to > from;
        const double lo = std::min(from, to);
        const double hi = std::max(from, to);
        const long a = cellOf(lo) - 1;
        const long b = cellOf(hi) + 1;
        if (a < k0_ || b >= k1_ || k1_ <= k0_)
            rescan(view, forward ? a : a - kScanAhead, forward ? b + kScanAhead : b);
        double found = kNone;
        for (int i = 0; i < known_; ++i) {
            const double at = onsets_[static_cast<std::size_t>(i)];
            if (forward) {
                if (at > from && at <= to) {
                    found = at;
                    break;
                }
            } else if (at < from && at >= to) {
                found = at;
            }
        }
        return found;
    }

    // The cell length in frames for the view's rate.
    long cellFrames() const noexcept HBA_NONBLOCKING { return cell_; }

  private:
    struct Key {
        const float* a = nullptr;
        const float* b = nullptr;
        int channels = 0;
        std::size_t first = 0;
        std::size_t frames = 0;
        double rate = 0.0;
    };

    long cellOf(double frame) const noexcept HBA_NONBLOCKING {
        return static_cast<long>(std::floor(frame / static_cast<double>(cell_)));
    }

    // Keeps the energy the view still reads as it was; any change drops the onsets found.
    bool bind(const SampleView& view) noexcept HBA_NONBLOCKING {
        if (energy_.empty() || !readable(view))
            return false;
        const Key now{view.channel[0], view.channels > 1 ? view.channel[1] : nullptr,
                      view.channels,   view.first,
                      view.frames,     view.rate};
        if (now.a != key_.a || now.b != key_.b || now.channels != key_.channels || now.rate != key_.rate) {
            cell_ = std::max(1L, static_cast<long>(std::lround(kOnsetCellSeconds * view.rate)));
            c0_ = c1_ = 0;
            k0_ = k1_ = 0;
        } else if (now.frames != key_.frames || now.first != key_.first) {
            const long below = static_cast<long>(std::min(now.frames, key_.frames)) / cell_;
            const long above = (static_cast<long>(std::max(now.first, key_.first)) + cell_ - 1) / cell_;
            c1_ = std::clamp(below, c0_, c1_);
            c0_ = std::clamp(above, c0_, c1_);
            k0_ = k1_ = 0;
        }
        key_ = now;
        return true;
    }

    long capacity() const noexcept HBA_NONBLOCKING { return static_cast<long>(energy_.size() / 2); }

    // Cell c's energies: [0] the samples', [1] their differences'.
    float* energyRef(long c) noexcept HBA_NONBLOCKING {
        const long n = capacity();
        return energy_.data() + 2 * (((c % n) + n) % n);
    }

    double energyAt(long c, int kind) noexcept HBA_NONBLOCKING {
        return c >= c0_ && c < c1_ ? static_cast<double>(energyRef(c)[kind]) : 0.0;
    }

    // The power of frame i (kind 0) or of its difference from the frame before (kind 1), over the channels; 0
    // outside the view, and no difference across its first frame.
    static double power(const SampleView& view, long i, int kind) noexcept HBA_NONBLOCKING {
        double p = 0.0;
        for (int ch = 0; ch < view.channels; ++ch) {
            const float* x = view.channel[static_cast<std::size_t>(ch)];
            const double y = kind == 0 || i == static_cast<long>(view.first)
                                 ? (kind == 0 ? static_cast<double>(x[i]) : 0.0)
                                 : static_cast<double>(x[i]) - static_cast<double>(x[i - 1]);
            p += y * y;
        }
        return p / view.channels;
    }

    // The mean powers of the view over cell c (0 outside it).
    void measure(const SampleView& view, long c, float* out) const noexcept HBA_NONBLOCKING {
        out[0] = out[1] = 0.0f;
        const long from = std::max(c * cell_, static_cast<long>(view.first));
        const long to = std::min((c + 1) * cell_, static_cast<long>(view.frames));
        if (to <= from)
            return;
        double e = 0.0, d = 0.0;
        for (long i = from; i < to; ++i) {
            e += power(view, i, 0);
            d += power(view, i, 1);
        }
        out[0] = static_cast<float>(e / static_cast<double>(cell_));
        out[1] = static_cast<float>(d / static_cast<double>(cell_));
    }

    // Makes cells [lo, hi) valid, as many as fit.
    void ensure(const SampleView& view, long lo, long hi) noexcept HBA_NONBLOCKING {
        const long cap = capacity();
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

    // Finds the onsets in cells [a, b).
    void rescan(const SampleView& view, long a, long b) noexcept HBA_NONBLOCKING {
        b = std::min(b, a + capacity() - kOnsetQuietCells - kOnsetBeforeCells - 4);
        const long from = a - kOnsetQuietCells;
        ensure(view, from - kOnsetBeforeCells, b + 2);
        const double rise = std::pow(10.0, kOnsetRiseDb / 10.0);
        const double floor = std::pow(10.0, kOnsetFloorDb / 10.0);
        long lastRise = from - kOnsetQuietCells - 1;
        known_ = 0;
        k0_ = a;
        k1_ = b;
        for (long c = from; c < b; ++c) {
            int kind = -1;
            double level = 0.0;
            for (int k = 0; k < 2 && kind < 0; ++k) {
                double loudest = 0.0;
                for (long p = c - kOnsetBeforeCells; p < c; ++p)
                    loudest = std::max(loudest, energyAt(p, k));
                const double after = 0.5 * (energyAt(c, k) + energyAt(c + 1, k));
                if (after > floor && after > rise * loudest) {
                    kind = k;
                    level = std::max(loudest * rise, 0.01 * after);
                }
            }
            if (kind < 0)
                continue;
            if (c - lastRise > kOnsetQuietCells && c >= a) {
                if (known_ == kMaxKnown) {
                    k1_ = c;
                    break;
                }
                onsets_[static_cast<std::size_t>(known_++)] = refine(view, c, kind, level);
            }
            lastRise = c;
        }
    }

    // The first frame from cell c - 1 whose power (of the kind that rose) clears `level`.
    double refine(const SampleView& view, long c, int kind, double level) const noexcept HBA_NONBLOCKING {
        const long from = std::max((c - 1) * cell_, static_cast<long>(view.first));
        const long to = std::min((c + 2) * cell_, static_cast<long>(view.frames));
        for (long i = from; i < to; ++i)
            if (power(view, i, kind) > level)
                return static_cast<double>(i);
        return static_cast<double>(std::max(c * cell_, static_cast<long>(view.first)));
    }

    std::vector<float> energy_;
    long c0_ = 0, c1_ = 0; // cells whose energy is held
    long k0_ = 0, k1_ = 0; // cells whose onsets are known
    long cell_ = 24;
    std::array<double, kMaxKnown> onsets_{};
    int known_ = 0;
    Key key_{};
};

} // namespace hba::dsp
