// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Every value as the engine plays it. While a hit sounds: what the engine reports (each parameter with its
// routes applied, and the hit as Voice::trigger built it: the kit slot, Tight, Force, Zero-X). At rest: the set
// values moved by the routes as a full-velocity hit on the active slot would take them (the macros where they
// are set, Velocity 1, the slot's note, each envelope at its start, a Retrig or Free R LFO at its start, a Sync or
// Free LFO and Random at 0), and the hit built from them with the same dt::kick formulas the engine calls. Every
// picture draws from these and applies nothing of its own, so no move is counted twice; a handle stores the set value
// that plays where the pointer is.
#pragma once

#include "theme.h"

#include "dt/kick.h"

#include <hba/dsp/envelope_curve.h>

#include <cstdio>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dt::ui {

// The next full-velocity hit on the active slot, before it is built: every parameter as it takes them, and what
// each destination's routes add (in the destination's own domain: octaves or units). A slot is struck on MIDI
// note 36 + its index (a pad, Strike, or the key in Kit mode), which the Note source reads.
struct Rest {
    Params played = Params::defaults();
    std::array<double, kModDestCount> sums{};
};
inline Rest rest(const Context& ctx) {
    Params set = Params::defaults();
    for (std::size_t i = 0; i < kParamCount; ++i)
        set.values[i] = ctx.model.get(static_cast<ParamId>(i));
    ModRoutes routes{};
    for (int s = 0; s < kModSlotCount; ++s)
        routes[static_cast<std::size_t>(s)] = ctx.model.modRoute(s);
    ModCurves curves{};
    for (int m = 0; m < kModulatorCount; ++m)
        curves[static_cast<std::size_t>(m)] = ctx.model.modCurve(m);
    const int note = 36 + set.choice(ParamId::activeSlot);
    auto sources = restingSources(set, kFullVelocity, note, envSend(set, curves, 0, 0.0), envSend(set, curves, 1, 0.0));
    sources[static_cast<std::size_t>(ModSource::lfo)] = lfoAtHit(set, curves[static_cast<std::size_t>(Modulator::lfo)]);
    Rest r;
    r.sums = modSums(routes, sources);
    r.played = hba::core::modulatedParams(set, kModDests, r.sums);
    return r;
}
inline Params restParams(const Context& ctx) { return rest(ctx).played; }

// A kit slot's scales, morphed toward the next slot as the hit does.
struct SlotScales {
    double tuneSt = 0.0, length = 1.0, click = 1.0, drive = 1.0, level = 1.0;
};
inline SlotScales slotScales(const ComposePattern& pat, int slot, double morph) {
    const auto& a = pat.slots[static_cast<std::size_t>(std::clamp(slot, 0, kKitSlots - 1))];
    const auto& b = pat.slots[static_cast<std::size_t>((std::clamp(slot, 0, kKitSlots - 1) + 1) % kKitSlots)];
    const auto mix = [morph](float x, float y) {
        return static_cast<double>(x) + (static_cast<double>(y) - static_cast<double>(x)) * morph;
    };
    return {mix(a.tuneOffsetSt, b.tuneOffsetSt), mix(a.lengthScale, b.lengthScale), mix(a.clickScale, b.clickScale),
            mix(a.driveScale, b.driveScale), mix(a.levelScale, b.levelScale)};
}

// One hit, as played or as the next one will be.
struct Hit {
    Params p = Params::defaults(); // every parameter as it plays
    hba::dsp::PreparedEnvelope pitch, amp;
    double baseHz = 52.0, startHz = 52.0, lengthSec = 0.145, sweep = 0.0, force = 1.0, velocity = 1.0;
    double endY = 0.0, startPhaseRad = 0.0, boxDepthDb = 0.0;
    double semis = 0.0; // Tune's move to the base pitch: the slot's offset (and the note's, in Chromatic)
    SlotScales slot{};
    int slotIndex = 0;
    bool sounding = false;

    double v(ParamId id) const { return static_cast<double>(p[id]); }
    // The sweep's pitch at `seconds` into the hit, before the Berger glide (Membrane's modes follow this).
    double sweepAt(double seconds) const {
        return kick::pitchHz(pitch, std::clamp(seconds / std::max(1.0e-4, lengthSec), 0.0, 1.0), baseHz, endY, sweep);
    }
    // The voice's level at `seconds`: the envelope times velocity and the slot's level (what drives the glide).
    double levelAt(double seconds) const { return envelopeAt(seconds) * velocity * slot.level; }
    // The Berger glide at `seconds`: how far the level lifts the pitch (Membrane strongly, the others slightly).
    double glideAt(double seconds) const { return kick::bergerGlide(core(), v(ParamId::tension), levelAt(seconds)); }
    // The fundamental's frequency at `seconds` into the hit, as the oscillator turns (kick::glidedPitchHz, which the
    // truth tests hold to the engine's zero crossings).
    double pitchAt(double seconds) const {
        return kick::glidedPitchHz(pitch, std::clamp(seconds / std::max(1.0e-4, lengthSec), 0.0, 1.0), baseHz, endY,
                                   sweep, core(), v(ParamId::tension), levelAt(seconds));
    }
    // The amplitude envelope at `seconds` (before velocity and the slot's level).
    double envelopeAt(double seconds) const {
        if (seconds >= lengthSec)
            return 0.0;
        return kick::envelope(amp, seconds, lengthSec, startPhaseRad, v(ParamId::envAttack), v(ParamId::envPunch),
                              v(ParamId::envTail));
    }
    // The shaper's drive as it plays: Drive times the slot's drive scale.
    double drive() const { return std::clamp(v(ParamId::drive) * slot.drive, 0.0, 1.0); }
    CoreTopology core() const { return static_cast<CoreTopology>(p.choice(ParamId::coreTopology)); }
};

inline double lastNodeY(const hba::dsp::EnvelopeCurve& c) {
    const int last = std::clamp(c.count, 1, hba::dsp::kMaxEnvNodes) - 1;
    return static_cast<double>(c.nodes[static_cast<std::size_t>(last)].y);
}

// The next hit, built as Voice::trigger builds it (Humanize left out, as the preview leaves it out).
inline Hit restHit(const Context& ctx) {
    Hit h;
    h.p = restParams(ctx);
    h.pitch.prepare(ctx.model.pitchCurve());
    h.amp.prepare(ctx.model.ampCurve());
    h.slotIndex = h.p.choice(ParamId::activeSlot);
    h.slot = slotScales(ctx.model.pattern(), h.slotIndex, h.v(ParamId::slotMorph));
    h.force = h.v(ParamId::force);
    // Kit mode plays Tune moved by the slot; Chromatic also moves it by the note's distance from MIDI 36, and a
    // slot is struck on note 36 + its index.
    const bool chromatic = h.p.choice(ParamId::keyTrack) == static_cast<int>(KeyTrackMode::chromatic);
    h.semis = h.slot.tuneSt + (chromatic ? h.slotIndex : 0);
    h.baseHz = kick::baseHz(h.v(ParamId::tuneHz), h.semis, 0.0);
    h.lengthSec = kick::hitLengthSec(h.v(ParamId::lengthMs), h.slot.length, 1.0, h.v(ParamId::tight));
    h.endY = lastNodeY(ctx.model.pitchCurve());
    h.sweep = kick::sweepOctaves(h.v(ParamId::pitchDepth), h.v(ParamId::punchAmt), h.force);
    h.startPhaseRad = h.v(ParamId::startPhase) * (kick::kPi / 180.0);
    if (h.p.flag(ParamId::zeroCross))
        h.lengthSec = kick::zeroCrossLengthSec(h.pitch, h.lengthSec, h.baseHz, h.endY, h.sweep, h.startPhaseRad);
    h.startHz = kick::pitchHz(h.pitch, 0.0, h.baseHz, h.endY, h.sweep);
    h.boxDepthDb = kick::boxCutDepthDb(h.v(ParamId::boxCutDb), h.v(ParamId::tight));
    return h;
}

// The hit sounding now (the newest), else the next one.
inline Hit playedHit(const Context& ctx) {
    const auto& t = ctx.model.visuals();
    if (!t.sounding || t.hit.count == 0)
        return restHit(ctx);
    Hit h;
    h.sounding = true;
    h.p.values = t.played;
    h.pitch.prepare(ctx.model.pitchCurve());
    h.amp.prepare(ctx.model.ampCurve());
    h.slotIndex = t.hit.slot;
    h.slot = slotScales(ctx.model.pattern(), h.slotIndex, h.v(ParamId::slotMorph));
    h.baseHz = t.hit.baseHz;
    h.startHz = t.hit.startHz;
    h.lengthSec = static_cast<double>(t.hit.lengthMs) * 0.001;
    h.sweep = t.hit.sweepOctaves;
    h.force = t.hit.force;
    h.velocity = t.hit.velocity;
    h.endY = lastNodeY(ctx.model.pitchCurve());
    h.startPhaseRad = h.v(ParamId::startPhase) * (kick::kPi / 180.0);
    // Box cut plays per sample (its routes move it through the hit); Tight is the hit's.
    h.boxDepthDb = kick::boxCutDepthDb(h.v(ParamId::boxCutDb), h.v(ParamId::tight));
    return h;
}

// A number that changes whenever anything a picture's rest values come from changes: every parameter (the
// macros among them), the routes and their maps, the modulators' curves, the kick's curves and the kit's slots.
inline float playedKey(const Context& ctx) {
    float k = 0.0f;
    for (std::size_t i = 0; i < kParamCount; ++i)
        k += ctx.model.get(static_cast<ParamId>(i)) * (static_cast<float>(i) * 0.37f + 1.0f);
    for (int s = 0; s < kModSlotCount; ++s) {
        const ModRoute r = ctx.model.modRoute(s);
        const float w = static_cast<float>(s + 1) * 1.618f;
        k += w * (static_cast<float>(r.source) * 1.3f + static_cast<float>(r.dest) * 0.7f + r.amount * 3.1f +
                  static_cast<float>(r.via) * 1.9f + static_cast<float>(r.map.count) * 0.11f);
        for (int i = 0; i < std::clamp(r.map.count, 0, hba::dsp::kMaxMapPoints); ++i)
            k +=
                w * (r.map.points[static_cast<std::size_t>(i)].x * 0.53f + r.map.points[static_cast<std::size_t>(i)].y);
    }
    for (int m = 0; m < kModulatorCount; ++m) {
        const auto c = ctx.model.modCurve(m);
        for (int i = 0; i < std::clamp(c.count, 0, hba::dsp::kMaxCurvePoints); ++i)
            k += static_cast<float>(m + 2) *
                 (c.points[static_cast<std::size_t>(i)].x * 0.29f + c.points[static_cast<std::size_t>(i)].y * 0.83f);
    }
    for (const auto& c : {ctx.model.pitchCurve(), ctx.model.ampCurve()})
        for (int i = 0; i < std::clamp(c.count, 0, hba::dsp::kMaxEnvNodes); ++i) {
            const auto& n = c.nodes[static_cast<std::size_t>(i)];
            k += static_cast<float>(i + 3) * (n.t * 0.41f + n.y * 0.97f + n.tension * 0.13f);
        }
    for (const auto& slot : ctx.model.pattern().slots)
        k += slot.tuneOffsetSt * 0.71f + slot.lengthScale * 1.3f + slot.clickScale * 1.7f + slot.driveScale * 1.9f +
             slot.levelScale * 2.3f;
    return k;
}

inline const char* ordinal(int k) {
    static constexpr std::array<const char*, 7> kNames{"", "1st", "2nd", "3rd", "4th", "5th", "6th"};
    return kNames[static_cast<std::size_t>(std::clamp(k, 0, 6))];
}

// What the core adds above the fundamental at `seconds` into hit `h`: each line's frequency and level (0..1,
// relative to the fundamental), as Voice::renderSample computes it.
struct Line {
    double hz = 0.0;
    double level = 0.0;
    int index = 0; // the harmonic number, or the mode number
};
inline std::vector<Line> coreLines(const Hit& h, double seconds, double fs) {
    std::vector<Line> out;
    const double u = std::clamp(seconds / std::max(1.0e-4, h.lengthSec), 0.0, 1.0);
    // The partials ride the oscillator's phase (glided); the engine leaves out those whose unglided frequency
    // reaches 0.44 x the rate. Membrane's modes run at the unglided pitch.
    const double f0 = h.pitchAt(seconds), sweep = h.sweepAt(seconds);
    switch (h.core()) {
    case CoreTopology::harmonic:
        for (int k = 2; k <= kick::kHarmonicPartials; ++k) {
            const double a = h.v(static_cast<ParamId>(static_cast<int>(ParamId::harm2) + k - 2));
            if (a > 1.0e-5 && sweep * k < kick::kPartialLimit * fs) // the engine plays neither silent nor high ones
                out.push_back({f0 * k, a * kick::harmonicDecay(k, u, h.v(ParamId::harmTilt)), k});
        }
        break;
    case CoreTopology::membrane:
        for (int m = 1; m < kick::kMembraneModes; ++m) {
            const double f = sweep * kick::membraneRatio(m, h.v(ParamId::tension));
            if (f < kick::kPartialLimit * fs)
                out.push_back(
                    {f, kick::membraneLevel(m, h.v(ParamId::tension)) * std::exp(-seconds / kick::membraneDecaySec(m)),
                     m});
        }
        break;
    case CoreTopology::twinT:
        out.push_back({2.0 * f0, 0.25 * std::exp(-u * 3.5), 2});
        break;
    case CoreTopology::sine:
        break;
    }
    return out;
}

inline std::string lineName(CoreTopology core, int index) {
    char buf[32];
    if (core == CoreTopology::membrane)
        std::snprintf(buf, sizeof buf, "Mode %d", index + 1);
    else
        std::snprintf(buf, sizeof buf, "%s harmonic", ordinal(index));
    return buf;
}

// The first time the sweep is within a semitone of where it ends.
inline double settleSeconds(const Hit& h) {
    const double limit = h.baseHz * std::exp2(1.0 / 12.0);
    for (int i = 0; i <= 400; ++i) {
        const double t = h.lengthSec * static_cast<double>(i) / 400.0;
        if (h.pitchAt(t) <= limit)
            return t;
    }
    return h.lengthSec;
}

// The set value that plays `played` at rest: the routes' move taken back out (a ratio of 2^(reach x sum) for a
// destination in octaves, reach x sum added otherwise), from the routes' sum rather than from the clamped rest
// value, so a route that pins the rest value at its range's end still inverts. Kept in the parameter's range
// (wrapped, for a wrapping one).
inline double unmoved(const Context& ctx, ParamId id, double played) {
    const auto dest = modDestFor(id);
    if (!dest)
        return played;
    const auto& info = modDestInfo(*dest);
    const double sum = rest(ctx).sums[static_cast<std::size_t>(*dest)];
    if (sum == 0.0)
        return played;
    return info.scale == ModScale::octaves ? played / std::exp2(info.reach * sum) : played - info.reach * sum;
}
inline float storeFor(const Context& ctx, ParamId id, double played) {
    const auto& s = spec(id);
    const double stored = unmoved(ctx, id, played);
    const auto dest = modDestFor(id);
    if (dest && modDestInfo(*dest).scale == ModScale::wrap) {
        const double range = static_cast<double>(s.max - s.min);
        const double from = stored - static_cast<double>(s.min);
        return static_cast<float>(static_cast<double>(s.min) + from - range * std::floor(from / range));
    }
    return std::clamp(static_cast<float>(stored), s.min, s.max);
}

// The Length to store so the next hit ends at `endSeconds` as it plays: through the slot's length, Tight and the
// routes. With Zero-X on, the end snaps to a zero crossing (up to 15 ms away): of the lengths around the pointer,
// the one whose snapped end lands nearest it (and of those, the nearest the pointer).
inline float lengthForEnd(const Context& ctx, double endSeconds) {
    const Hit h = restHit(ctx);
    const double shrink = std::max(0.05, h.slot.length * (1.0 - 0.42 * h.v(ParamId::tight)));
    double length = endSeconds;
    if (h.p.flag(ParamId::zeroCross)) {
        double best = std::numeric_limits<double>::max();
        for (int i = -100; i <= 100; ++i) { // +-25 ms in 0.25 ms steps: past the snap's reach either way
            const double candidate = std::clamp(endSeconds + static_cast<double>(i) * 2.5e-4, 0.038, 1.40);
            const double end = kick::zeroCrossLengthSec(h.pitch, candidate, h.baseHz, h.endY, h.sweep, h.startPhaseRad);
            const double miss = std::abs(end - endSeconds) + 1.0e-6 * std::abs(candidate - endSeconds);
            if (miss < best) {
                best = miss;
                length = candidate;
            }
        }
    }
    return storeFor(ctx, ParamId::lengthMs, length * 1000.0 / shrink);
}

// Tune to root: the Tune to store so the next hit's base pitch (Tune through the routes, then the slot's offset and,
// in Chromatic, its note) is the bass's root, or the octave of it nearest that Tune and its routes reach (a root
// above 120 Hz plays an octave down). Nothing when no octave fits.
inline std::optional<float> tuneForRoot(const Context& ctx, double rootHz) {
    if (!(rootHz > 0.0) || !std::isfinite(rootHz))
        return std::nullopt;
    const auto& s = spec(ParamId::tuneHz);
    const Hit h = restHit(ctx);
    const double played = rootHz * std::exp2(-h.semis / 12.0); // the Tune the base pitch needs, as it plays
    std::optional<float> best;
    double bestOctaves = 99.0;
    for (int k = -4; k <= 4; ++k) {
        const double p = played * std::exp2(static_cast<double>(k));
        const double stored = unmoved(ctx, ParamId::tuneHz, p);
        const bool reached = p >= static_cast<double>(s.min) && p <= static_cast<double>(s.max) &&
                             stored >= static_cast<double>(s.min) && stored <= static_cast<double>(s.max);
        if (reached && std::abs(k) < bestOctaves) {
            bestOctaves = std::abs(k);
            best = static_cast<float>(stored);
        }
    }
    return best;
}

// Sub-Link's two moves, each one undo step, each letting go of a control still gliding on its parameter first.
// Tune to root puts the next hit's base pitch on the bass's root (tuneForRoot); Match phase lines the last hit up
// with the bass (the model's solver).
inline void tuneToRoot(Context& ctx) {
    const auto& v = ctx.model.visuals();
    if (!v.scActive)
        return;
    const auto tune = tuneForRoot(ctx, static_cast<double>(v.scRootHz));
    if (!tune)
        return;
    ctx.settle(ParamId::tuneHz);
    ctx.model.begin(ParamId::tuneHz);
    ctx.model.set(ParamId::tuneHz, *tune);
    ctx.model.end(ParamId::tuneHz);
}
inline void matchPhase(Context& ctx) {
    if (!ctx.model.visuals().scActive)
        return;
    ctx.settle(ParamId::startPhase);
    ctx.model.matchSubLinkPhase();
}

} // namespace dt::ui
