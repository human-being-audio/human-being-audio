// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Time: how Speed, Grain and Smooth carry a voice through its source, which the engine plays and the Time page
// draws. Stretch and Beats read the source in grains at the key's pitch while a time head moves through it at
// Speed, each grain asked for by where the head is (the position-addressed grain of Bungee's API). A grain's edges
// are raised-cosine fades, and each grain fades in over exactly the ticks the one before fades out, so their gains
// always sum to one: rise(x) + rise(1 - x) = 1. Smooth runs from the sampler's cyclic splice (fades of 11% of a
// grain, laid where the head is: the flutter of hardware time compression) to overlap-add with Hann windows, each
// grain moved onto the waveform the one before is playing (WSOLA, hba/dsp/extrema_ola.h).
#pragma once

#include "vn/params.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>

namespace vn::stretch {

inline constexpr int kGrainSlots = 4;
// A grain never shorter than this many converter ticks, so its fades always have room.
inline constexpr double kMinGrainTicks = 8.0;
// The shortest fade a cut takes: a Beats transient cutting the grains before it, a choke, an end.
inline constexpr double kCutSeconds = 0.003;
// The widest WSOLA search, in seconds of source either side of where the head asks.
inline constexpr double kSearchSeconds = 0.012;

// The fraction of a grain each fade takes: 11% at Smooth 0 (the cyclic splice), half (Hann) at 100%.
inline double fadeShare(double smooth) noexcept HBA_NONBLOCKING { return 0.11 + 0.39 * std::clamp(smooth, 0.0, 1.0); }

// Beats plays its tails with Hann grains, aligned: there Smooth sets how much of the gap after a hit they fill.
inline constexpr double kBeatsFadeShare = 0.5;

// The raised-cosine fade, 0 at x = 0 to 1 at x = 1.
inline double rise(double x) noexcept HBA_NONBLOCKING {
    return 0.5 - 0.5 * std::cos(std::numbers::pi * std::clamp(x, 0.0, 1.0));
}

// A grain's gain `t` ticks into its `len`, fading in over `in` ticks and out over `out` (in + out <= len).
inline double window(double t, double len, double in, double out) noexcept HBA_NONBLOCKING {
    if (!(t >= 0.0) || t >= len)
        return 0.0;
    double g = 1.0;
    if (in > 0.0 && t < in)
        g *= rise(t / in);
    const double left = len - t;
    if (out > 0.0 && left < out)
        g *= rise(left / out);
    return g;
}

// How far either side of where the head asks the next grain may move to meet the waveform playing, in source
// samples: none at Smooth 0 (the cyclic splice), kSearchSeconds at 100%.
inline double searchRadius(double smooth, double sourceRate) noexcept HBA_NONBLOCKING {
    const double s = std::clamp(smooth, 0.0, 1.0);
    return s * s * kSearchSeconds * sourceRate;
}

// Fit: the speed at which the whole source lasts `fit`'s beats at `bpm` (1 when Fit is Off).
inline double fitSpeed(double sourceSeconds, int fit, double bpm) noexcept HBA_NONBLOCKING {
    const double beats =
        kTimeFitBeats[static_cast<std::size_t>(std::clamp(fit, 0, static_cast<int>(kTimeFitBeats.size()) - 1))];
    if (beats <= 0.0 || !(sourceSeconds > 0.0) || !(bpm > 0.0))
        return 1.0;
    return sourceSeconds * bpm / (60.0 * beats);
}

// The fastest a window plays, Fit and Speed together. Onsets are at least 60 ms apart (vault.cpp), so Beats' hits
// then come at least 3.75 ms apart: a hit, its tail and the grains it cuts (kCutSeconds) fit in kGrainSlots.
inline constexpr double kMaxSpeed = 16.0;

inline double playSpeed(double speed, double fit) noexcept HBA_NONBLOCKING {
    return std::clamp(speed * fit, 0.0, kMaxSpeed);
}

// Does Time act in this play mode? Wavescan and Loop Synth are oscillators: their time is the note's pitch.
inline bool timeActs(PlayMode mode) noexcept HBA_NONBLOCKING {
    return mode == PlayMode::chromatic || mode == PlayMode::slice;
}

inline bool usesEngine(const Params& p) noexcept HBA_NONBLOCKING {
    return timeActs(static_cast<PlayMode>(p.choice(ParamId::playMode))) && p.choice(ParamId::engine) != 0;
}

// The time a voice plays: the one set where Time acts, Varispeed elsewhere.
inline TimeMode timeOf(PlayMode mode, TimeMode set) noexcept HBA_NONBLOCKING {
    return timeActs(mode) ? set : TimeMode::varispeed;
}

// Keeping a hit whole would play past a stopped head or a scrub back into the previous hit.
inline TimeMode grainMode(TimeMode mode, Direction direction, double speed) noexcept HBA_NONBLOCKING {
    if (mode == TimeMode::beats &&
        (speed == 0.0 || direction == Direction::reverse || direction == Direction::pingPong))
        return TimeMode::stretch;
    return mode;
}

// Freeze shrinks the window to a grain only under Varispeed; Stretch and Beats freeze by holding the time head.
inline bool freezeShrinks(const Params& p) noexcept HBA_NONBLOCKING {
    return !usesEngine(p) && p.on(ParamId::freeze) &&
           timeOf(static_cast<PlayMode>(p.choice(ParamId::playMode)),
                  static_cast<TimeMode>(p.choice(ParamId::timeMode))) == TimeMode::varispeed;
}

// Beats: how loud the tail fills the gap after a hit, from how far the head is through the hit's segment (0..1):
// none at Smooth 0 (gated chops), held to the next hit at 100%, and between, faded out by Smooth's share of it.
inline double tailLevel(double through, double smooth) noexcept HBA_NONBLOCKING {
    return rise((1.25 * std::clamp(smooth, 0.0, 1.0) - std::clamp(through, 0.0, 1.0)) / 0.25);
}

// Beats: a hit's fade-in where it cuts into the grains before it (a hit at a note's start has none).
inline constexpr double kHitFadeSeconds = 0.0005;

// Beats: how long each tail grain is, from the Grain length and the hit's segment (each in the same unit): at most
// half the segment, so the tail loops the segment's end and never reaches back into its attack.
inline double tailLength(double grain, double segment, double shortest) noexcept HBA_NONBLOCKING {
    return std::max(shortest, std::min(grain, 0.5 * segment));
}

// One grain as the Time page draws it.
struct PlannedGrain {
    enum class Kind : std::uint8_t { grain, hit, tail };
    double outStart = 0.0, outLength = 0.0; // seconds of output
    double srcStart = 0.0;                  // seconds of source from the window's start, where it starts reading
    double fadeIn = 0.0, fadeOut = 0.0;     // seconds of output
    Kind kind = Kind::grain;
    double level = 1.0; // a tail's level at its middle
};

// The grains a note plays over `seconds` of output through one pass of a window `window` seconds long, at the root
// key (a grain reads a second of source a second), laid as the engine lays them before WSOLA moves each one (by at
// most searchRadius): Stretch a grain each hop along the time head; Beats a whole hit at the window's start and at
// each of `onsets` (seconds from the window's start, sorted), then tails looping the end of its segment until the
// head reaches the next. Varispeed has no grains. Returns how many were written.
inline int plan(TimeMode mode, double seconds, double window, double speed, double grainSeconds, double smooth,
                bool once, std::span<const double> onsets, std::span<PlannedGrain> out) noexcept HBA_NONBLOCKING {
    if (mode == TimeMode::varispeed || out.empty() || !(seconds > 0.0) || !(window > 0.0))
        return 0;
    constexpr double kShortest = 0.001;
    const double sp = std::max(0.0, speed);
    const double len = std::max(kShortest, grainSeconds);
    const auto cap = static_cast<int>(out.size());
    const double never = 1.0e30;
    const double end = sp > 0.0 ? window / sp : never; // when the head reaches the window's end
    int n = 0;
    if (mode == TimeMode::stretch) {
        const double share = fadeShare(smooth);
        double t = 0.0, in = 0.0;
        while (t < std::min(seconds, end) && n < cap) {
            const double at = sp * t;
            double l = len;
            if (once)
                l = std::min(l, window - at);
            if (l < kShortest)
                break;
            out[static_cast<std::size_t>(n++)] = {t, l, at, in, share * l, PlannedGrain::Kind::grain, 1.0};
            t += l - share * l;
            in = share * l;
        }
        return n;
    }
    // Beats.
    std::size_t k = 0;
    double segA = 0.0;
    while (n < cap) {
        while (k < onsets.size() && onsets[k] <= segA + 1.0e-9)
            ++k;
        const double segB = k < onsets.size() ? std::min(onsets[k], window) : window;
        const double seg = std::max(kShortest, segB - segA);
        const double tHit = sp > 0.0 ? segA / sp : 0.0;
        const double tNext = sp > 0.0 ? segB / sp : never;
        if (tHit >= seconds)
            break;
        const double tail = tailLength(len, seg, kShortest);
        const double hitOut = kBeatsFadeShare * tail;
        out[static_cast<std::size_t>(n++)] = {
            tHit,   std::min(seg, tNext - tHit), segA, segA > 0.0 ? kHitFadeSeconds : 0.0,
            hitOut, PlannedGrain::Kind::hit,     1.0};
        const double radius = std::min(searchRadius(1.0, 1.0), 0.5 * seg);
        const double at = std::max(segA, segB - tail - radius);
        double t = tHit + seg - hitOut, in = hitOut;
        const double stop = std::min(tNext, std::min(seconds, once ? end : never));
        while (t < stop && n < cap) {
            const double middle = sp * (t + 0.5 * tail) - segA;
            out[static_cast<std::size_t>(n++)] = {t,
                                                  std::min(tail, tNext - t),
                                                  at,
                                                  in,
                                                  kBeatsFadeShare * tail,
                                                  PlannedGrain::Kind::tail,
                                                  tailLevel(middle / seg, smooth)};
            t += tail - kBeatsFadeShare * tail;
            in = kBeatsFadeShare * tail;
        }
        if (segB >= window || tNext >= seconds)
            break;
        segA = segB;
    }
    return n;
}

} // namespace vn::stretch
