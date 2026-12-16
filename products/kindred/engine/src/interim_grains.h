// SPDX-License-Identifier: AGPL-3.0-or-later
// The interim Granular, Additive and Spectral: windowed grains laid where the cell's head is, each read at the pitch,
// so the head's speed and the pitch part. Each grain aligns on the one playing as WSOLA does, except in reverse. It
// stands behind the seam until the shared engines in hba/dsp play the pad tests as it does.
#pragma once

#include "band_read.h"
#include "seam.h"
#include <hba/dsp/extrema_ola.h>

#include <cmath>

namespace kd::detail {

class InterimGrains {
  public:
    struct Params {
        // The frames a jump of the head crosses over in.
        double crossing = 1;
        // The hit's Start in the file's frames: a grain is laid before it only where the head already is.
        double start = 0;
        // The two sides' mean over the whole file, which a grain aligns on.
        const float* mono = nullptr;
    };

    void prepare(double) {}
    void start(const SampleView&, const SampleHead& head, double, std::uint32_t) noexcept HBA_NONBLOCKING {
        readers_ = {};
        fresh_ = true;
        seam_ = false;
        next_ = head.position;
    }
    void render(const SampleView& v, const SampleHead& head, double rate, double pitch, const Params& p, float* left,
                float* right, int frames) noexcept HBA_NONBLOCKING {
        const Bounds b = bounds(v, head.step);
        const double ms = rate / 1000;
        pitch *= v.rate / rate;
        levels_ = v.levels;
        keepInside(b, pitch, p.crossing);
        if (fresh_) {
            fresh_ = false;
            readers_.lead = grain(b, pitch, ms, p, head.position, 0, inside(b, head.position));
        } else if (const double moved = head.position - next_; std::abs(moved) > .5) {
            // A loop's wrap that its seam grain already plays across needs no crossing.
            const bool wrapped = seam_ && std::abs(b.dir * moved + (b.loopB - b.loopA)) < 1.5;
            if (!wrapped) {
                readers_.cut(p.crossing);
                readers_.lead = grain(b, pitch, ms, p, head.position, p.crossing, inside(b, head.position));
            }
            seam_ = false;
        }
        for (int n = 0; n < frames; ++n) {
            const double at = head.position + n * head.step;
            steer(b, pitch, ms, p, at, head.step);
            double l = 0, r = 0;
            for (auto& g : readers_.all) {
                if (!g.active)
                    continue;
                if (const double w = g.gain(); w > 0) {
                    const auto x = readAt(v, g, pitch);
                    l += w * x.left;
                    r += w * x.right;
                }
                g.advance(b.dir * pitch);
            }
            if (right) {
                left[n] = static_cast<float>(l);
                right[n] = static_cast<float>(r);
            } else {
                left[n] = static_cast<float>(.5 * (l + r));
            }
        }
        next_ = head.position + frames * head.step;
    }

  private:
    // 40 ms grains, each fading out over its second half while the next, laid where the head is and moved within
    // 12 ms onto the waveform playing, fades in. Shorter grains smear a hit's body less; longer ones keep a pitched
    // sound's tone.
    static constexpr double kGrainMs = 40, kGrainFade = .5, kSearchMs = 12, kMinGrain = 8;

    // The view as the way the grains read sees it: u = dir x runs [lo, hi) whichever way they read, and a loop
    // [loopA, loopB) from where reading enters it to where it wraps.
    struct Bounds {
        double dir = 1, lo = 0, hi = 0, loopA = 0, loopB = 0;
        bool looping = false;
    };
    static Bounds bounds(const SampleView& v, double step) noexcept HBA_NONBLOCKING {
        const auto first = static_cast<double>(v.first), frames = static_cast<double>(v.frames);
        const bool looping = v.wrap == LoopWrap::loop && v.loopB > v.loopA;
        return std::signbit(step) ? Bounds{-1, 1 - frames, 1 - first, -v.loopB, -v.loopA, looping}
                                  : Bounds{1, first, frames, v.loopA, v.loopB, looping};
    }
    static bool inside(const Bounds& b, double at) noexcept HBA_NONBLOCKING {
        return b.looping && b.dir * at >= b.loopA - .5;
    }

    static Frame readAt(const SampleView& v, const Reader& g, double pitch) noexcept HBA_NONBLOCKING {
        const auto k = g.octave;
        const auto& c = k > 0 ? v.level[static_cast<std::size_t>(k - 1)] : v.channel;
        // A level's sample j is the file's frame j 2^k: [first, frames) holds those from ceil(first / 2^k).
        const auto lo = static_cast<std::ptrdiff_t>((v.first + (std::size_t{1} << k) - 1) >> k),
                   hi = static_cast<std::ptrdiff_t>(v.frames >> k);
        const double q = std::ldexp(g.pos, -k), widen = std::ldexp(pitch, -k);
        return v.rate > 50000 ? read(kWide, c[0], c[1], lo, hi, q, widen) : read(kNarrow, c[0], c[1], lo, hi, q, widen);
    }

    // A grain whose read now runs past the view fades out by its edge.
    void keepInside(const Bounds& b, double pitch, double crossing) noexcept HBA_NONBLOCKING {
        for (auto& g : readers_.all) {
            if (!g.active || g.age < 0)
                continue;
            const double u = b.dir * g.pos;
            if (u + (g.len - g.age) * pitch > b.hi)
                g.cut(u < b.hi ? (b.hi - u) / pitch : crossing);
        }
    }

    // A grain at `at`, fading in over `in`. It reads inside the view, and inside the loop once the head is in it,
    // starting early enough near its edge to last whole, as a stretch repeats what it reads.
    int grain(const Bounds& b, double pitch, double ms, const Params& p, double at, double in,
              bool looped) noexcept HBA_NONBLOCKING {
        const double whole = std::max(kMinGrain, kGrainMs * ms);
        const double lo = looped ? std::max(b.lo, b.loopA) : b.lo, hi = looped ? std::min(b.hi, b.loopB) : b.hi;
        const double u0 = b.dir * at;
        double u = std::max(std::max(std::min(u0, hi - whole * pitch), std::min(u0, b.dir * p.start)), lo);
        // At the file's own pitch, on a whole frame, so that it reads the file's own samples.
        if (pitch == 1)
            u = std::floor(u);
        const double len = std::min(whole, (hi - u) / pitch);
        if (len < kMinGrain)
            return -1;
        in = std::min(in, .5 * len);
        return readers_.spawn(octaveFor(static_cast<std::size_t>(levels_), pitch), b.dir * u, len, in,
                              std::min(kGrainFade * len, len - in));
    }

    // The next grain once the youngest starts to fade. One that reads to the edge no sooner than the head gets there
    // needs none: it plays on to where the cell ends the sound, fading at most over a crossing. In a loop the next
    // starts the loop again as it fades, so that their crossing is the loop's seam.
    void steer(const Bounds& b, double pitch, double ms, const Params& p, double head,
               double step) noexcept HBA_NONBLOCKING {
        auto* young = readers_.leader();
        if ((young && young->age < young->len - young->out) || b.hi - b.lo < kMinGrain * pitch)
            return;
        const bool looped = inside(b, head);
        const double edge = looped ? std::min(b.hi, b.loopB) : b.hi;
        if (young && step != 0) {
            const double left = young->len - young->age;
            if (b.dir * young->pos + left * pitch >= edge - pitch && left >= (edge - b.dir * head) / std::abs(step)) {
                if (looped && !seam_) {
                    if (const int next = grain(b, pitch, ms, p, b.dir * b.loopA, young->out, true); next >= 0) {
                        readers_.lead = next;
                        seam_ = true;
                    }
                } else if (!looped) {
                    young->out = std::min(young->out, std::min(p.crossing, left));
                }
                return;
            }
        }
        double at = head;
        const double in = young ? young->out : 0;
        if (young && b.dir > 0 && p.mono) {
            // The template sits in the middle of the overlap, as Vernier's grains align.
            const double mid = std::max(0.0, .5 * in - 24.0);
            at = hba::dsp::bestWsolaAlignedStart(p.mono, static_cast<std::size_t>(b.hi), young->pos + mid * pitch,
                                                 pitch, at + mid * pitch, pitch, kSearchMs * ms) -
                 mid * pitch;
            at = std::clamp(at, b.lo, b.hi - 1);
        }
        if (const int next = grain(b, pitch, ms, p, at, in, looped); next >= 0)
            readers_.lead = next;
    }

    Readers readers_;
    int levels_ = 0;
    double next_ = 0;
    bool fresh_ = true, seam_ = false;
};
static_assert(SampleEngine<InterimGrains>);

} // namespace kd::detail
