// SPDX-License-Identifier: AGPL-3.0-or-later
// The manifold as the engine plays it, for the pictures: the parameters as played (Model::playedParams: what the
// engine reports while it sounds, the next note as the routes will start it at rest), the chords, the root as
// played and the engine's rate; and the formulas the engine renders with (tg/manifold.h), read from them.
#pragma once

#include "position.h"
#include "theme.h"

#include "tg/manifold.h"
#include "tg/pad.h"

#include <hba/dsp/limiter.h>
#include <hba/dsp/crossover.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace tg::ui {

struct Now {
    Params played = Params::defaults();
    SceneMatrix matrix{};
    double rootMidi = 41.0;
    double sampleRate = 48000.0;
    Mode mode = Mode::spiral;
};

inline Now manifoldNow(const Context& ctx) {
    Now n;
    n.played = ctx.model.playedParams();
    n.matrix = ctx.model.sceneMatrix();
    n.rootMidi = ctx.model.rootMidi();
    n.sampleRate = ctx.model.sampleRate();
    n.mode = manifold::modeOf(n.played);
    return n;
}

inline manifold::Position positionAlong(const Now& n, double x) { return positionAlong(n.played, n.rootMidi, x); }

// Where the engine is along that cycle now; at rest, where the next note starts: the Spiral's cycle at its start
// (a picture at rest stands still), on the chords the morph the routes play (Möbius' turn within its cycle).
inline double positionNow(const Context& ctx) {
    const auto& v = ctx.model.visuals();
    const auto mode = static_cast<Mode>(choiceOf(ctx, ParamId::mode));
    if (mode == Mode::spiral)
        return ctx.model.sounding() ? static_cast<double>(v.barPhase) : 0.0;
    if (ctx.model.sounding())
        return static_cast<double>(v.morphPos);
    const double morph = ctx.model.restParams()[ParamId::morph];
    return mode == Mode::mobius ? morph - std::floor(morph) : std::clamp(morph, 0.0, 1.0);
}

// The values at rest as a Now (the root and the chords as they are).
inline Now restNow(const Context& ctx) {
    Now n = manifoldNow(ctx);
    n.played = ctx.model.restParams();
    n.mode = manifold::modeOf(n.played);
    return n;
}
// Where a handle sits: its ring where the next note starts (at rest), its dot where the engine plays it now.
inline Now handleNow(const Context& ctx, bool played) { return played ? manifoldNow(ctx) : restNow(ctx); }

// The value to set so that `id` plays `target` at rest: through the routes and the pad's world (Model::
// throughRoutes), the nearest it can reach. What every handle stores, so the ring lands under the pointer.
inline float storeThroughRoutes(const Context& ctx, ParamId id, double target) {
    return ctx.model.throughRoutes(id, target);
}

// How far the pad's world is in: the engine's smoothed touch while it sounds, at rest 1 while the pad is touched or
// latched (where the next note starts it), else 0.
inline double padAmountNow(const Context& ctx, bool played = true) {
    if (played && ctx.model.sounding())
        return static_cast<double>(ctx.model.visuals().padAmount);
    return flagOf(ctx, ParamId::padTouch) || flagOf(ctx, ParamId::padHold) ? 1.0 : 0.0;
}

// The Void world's shimmer (pad::Moves): more loop gain and more of the halo in the mix.
inline double shimmerNow(const Context& ctx, bool played = true) {
    if (static_cast<PadProgram>(choiceOf(ctx, ParamId::padProgram)) != PadProgram::voidSpace)
        return 0.0;
    Params scratch = Params::defaults();
    return pad::apply(PadProgram::voidSpace, padAmountNow(ctx, played),
                      std::clamp(static_cast<double>(ctx.model.get(ParamId::padX)), 0.0, 1.0),
                      std::clamp(static_cast<double>(ctx.model.get(ParamId::padY)), 0.0, 1.0), scratch)
        .shimmer;
}

// The halo as the engine runs it (engine.cpp): four delay lines about 41 ms apart on average, fed back through a
// Hadamard matrix at `feedback` per pass, in the mix at `mix`. Space and the Void world's shimmer set both.
struct Halo {
    double feedback = 0.24, mix = 0.0, meanDelay = 0.041;
    double t60() const { return meanDelay * 3.0 / -std::log10(feedback); }
    // The tail's level `seconds` after the sound (the loop gain over the mean delay), linear.
    double at(double seconds) const { return mix * std::pow(feedback, seconds / meanDelay); }
};
inline Halo haloOf(double space, double shimmer, double sampleRate) {
    Halo h;
    h.feedback = std::clamp(0.24 + 0.48 * space + 0.10 * shimmer, 0.24, 0.80);
    h.mix = std::pow(std::max(0.0, space), 1.25) * (0.48 + 0.20 * shimmer);
    h.meanDelay = (29.73 + 37.15 + 43.98 + 53.27) * 0.25e-3 + 40.0 / sampleRate;
    return h;
}

// Sub Warmth on the sub as the engine runs it (engine.cpp, after the crossover's low side and Sub-Anchor): a
// saturated copy, small-signal 1 + 0.672 warmth (0.28 of tanh(2.4 x)), low-passed by a Butterworth at
// min(280 Hz, 2.6 Sub X-Over), faded in over warmth's first 5%. Read small-signal, as the floor is drawn.
inline std::complex<double> subWarmthResponse(const Params& played, double hz, double sampleRate) {
    const double warmth = std::clamp(static_cast<double>(played[ParamId::subWarmth]), 0.0, 1.0);
    const double blend = std::min(1.0, warmth * 20.0);
    if (blend <= 0.0)
        return {1.0, 0.0};
    const double sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
    const auto c = hba::dsp::butterworth(std::min(280.0, static_cast<double>(played[ParamId::subCutoff]) * 2.6), sr);
    const double w = std::tan(std::numbers::pi * std::clamp(hz / sr, 0.0, 0.4999999));
    const std::complex<double> s{0.0, w / std::max(c.g, 1.0e-12)};
    const std::complex<double> lp = 1.0 / (s * s + c.k * s + 1.0);
    return (1.0 - blend) + blend * (1.0 + 0.672 * warmth) * lp;
}

// The share of Width the pair's difference plays at in each mode (engine/src/modes.cpp): all of it on the Spiral,
// 0.65 on the Copedent, 0.55 on the Möbius.
inline double sideShare(Mode mode) {
    switch (mode) {
    case Mode::copedent:
        return 0.65;
    case Mode::mobius:
        return 0.55;
    case Mode::spiral:
        break;
    }
    return 1.0;
}

// What the crossover's high side and the filter do to the body at `hz`, and the crossover's low side, Sub Warmth and
// Sub-Anchor to the sub (linear gains).
struct Path {
    double body = 1.0, sub = 0.0;
};
inline Path pathAt(const Now& n, double hz) {
    const auto x = manifold::crossoverResponse(n.played, hz, n.sampleRate);
    return {std::abs(x.high) * std::abs(manifold::filterResponse(n.played, hz, n.sampleRate)),
            std::abs(x.low) * static_cast<double>(n.played[ParamId::subAnchor]) *
                std::abs(subWarmthResponse(n.played, hz, n.sampleRate))};
}

// The sub's floor at `hz`, 0..1 before Sub-Anchor and the crossover: the Sub-Anchor's bell about 52 Hz on the Spiral
// and the Möbius; on the Copedent the root voice's own sine at full level, whatever its pitch.
inline double subFloor(const Now& n, double hz) {
    return n.mode == Mode::copedent ? 1.0 : manifold::subAnchorWeight(hz);
}

// A line's level at the output (linear), before the envelope, the halo and the output gain: its body through the
// crossover and the filter and the Risset gate's `gate`, its sub through the crossover and Sub-Anchor (the engine's
// 0.75 + 0.25 gate on the sub), summed in power.
inline double lineLevel(const Now& n, const manifold::Line& line, double gate) {
    const Path path = pathAt(n, line.hz);
    const double body = line.level * path.body * gate;
    const double sub = line.sub * path.sub * (0.75 + 0.25 * gate);
    return std::sqrt(body * body + sub * sub);
}

// A line's identity across positions (a partial of a chord voice, a voice, a copy of one).
inline int lineKey(const manifold::Line& line) { return line.voice * kOctaveCount + std::max(0, line.partial); }

// The output's steady peak in dB for a peak `db` after the output gain: the limiter's -0.5 dB ceiling, or with it
// off the engine's linked soft clip (knee 0.88, bound 1).
inline double outputTransferDb(double db, bool limiter) {
    if (limiter)
        return std::min(db, 20.0 * std::log10(0.944));
    return 20.0 * std::log10(std::max(1.0e-9, hba::dsp::softClip(std::pow(10.0, db / 20.0), 0.88, 1.0)));
}

inline double hzToMidi(double hz) { return 69.0 + 12.0 * std::log2(std::max(hz, 1.0e-3) / 440.0); }
inline double midiToHz(double midi) { return 440.0 * std::exp2((midi - 69.0) / 12.0); }

} // namespace tg::ui
