// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the stage and the deck both draw, from the engine's own rules: the loop window, the converter's steps at
// rest, the converter readout and the filter's anchor pole.
#pragma once

#include "theme.h"

#include "vn/biquad.h"
#include "vn/dac_law.h"
#include "vn/loop_law.h"
#include "vn/stretch_law.h"
#include "vn/zplane_law.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace vn::ui {

// A stretch of the source, as fractions of its length.
struct Span {
    float a = 0.0f, b = 1.0f;
};

inline double sourceLength(const SampleData& s) { return static_cast<double>(std::max(s.length, kMinLoopSamples + 1)); }

// The part of the source a key reads (the whole source, or in Slice mode its slice), as fractions of the source.
inline Span regionOf(const SampleData* s, PlayMode mode, int slice) {
    if (s == nullptr)
        return {};
    const loop::Window r = loop::region(*s, mode, slice);
    const double len = sourceLength(*s);
    return {static_cast<float>(r.a / len), static_cast<float>(r.b / len)};
}

// The window a key plays as set, Zero Lock included, in samples (before modulation), `walked` samples into Step's walk.
inline loop::Window windowSamples(const SampleData& s, const Params& p, int slice, double walked = 0.0) {
    const auto mode = static_cast<PlayMode>(p.choice(ParamId::playMode));
    const loop::Window r = loop::region(s, mode, slice);
    const loop::Window w = loop::window(s, r, static_cast<double>(p[ParamId::start]),
                                        static_cast<double>(p[ParamId::loopLength]), stretch::freezeShrinks(p), walked);
    return p.on(ParamId::zeroLock) ? loop::zeroLocked(s, w, r) : w;
}

// A window's seam as the engine plays it: the window that follows (Step's walks on), and the crossfade into it.
struct Seam {
    loop::Window window, next;
    double walked = 0.0; // how far Step has walked in `next`
    double fade = 0.0;
};

inline Seam seamOf(const SampleData& s, const Params& p, int slice, double walked = 0.0) {
    const auto dir = static_cast<Direction>(p.choice(ParamId::direction));
    const double amount = stretch::usesEngine(p) ? 0.0 : static_cast<double>(p[ParamId::loopXfade]);
    const loop::Window w = windowSamples(s, p, slice, walked);
    if (dir != Direction::step)
        return {w, w, walked, loop::crossfade(w, dir, amount)};
    const loop::Window r = loop::region(s, static_cast<PlayMode>(p.choice(ParamId::playMode)), slice);
    const double width = loop::width(s, r, static_cast<double>(p[ParamId::loopLength]), stretch::freezeShrinks(p));
    const double on = loop::walkOn(r, static_cast<double>(p[ParamId::start]), width, walked, w);
    const loop::Window next = windowSamples(s, p, slice, on);
    return {w, next, on, loop::stepCrossfade(w, next, amount)};
}

// The same window as fractions of the source.
inline Span windowOf(const SampleData* s, const Params& p, int slice) {
    if (s == nullptr)
        return {};
    const loop::Window w = windowSamples(*s, p, slice);
    const double len = sourceLength(*s);
    return {static_cast<float>(w.a / len), static_cast<float>(w.b / len)};
}

inline void setParam(Context& ctx, ParamId id, float value) {
    ctx.model.begin(id);
    ctx.model.set(id, value);
    ctx.model.end(id);
}

inline bool timeActs(const Context& ctx) {
    return stretch::timeActs(static_cast<PlayMode>(choiceOf(ctx, ParamId::playMode)));
}

// Whether a voice plays the source's frames (Wavescan on a scan table) rather than a window of it.
inline bool scansFrames(const SampleData* s, const Params& p) {
    return s != nullptr && s->scan() && static_cast<PlayMode>(p.choice(ParamId::playMode)) == PlayMode::wavescan;
}

inline bool scansFrames(const Context& ctx) {
    const auto rest = ctx.model.restParams();
    return scansFrames(ctx.model.sourceData(rest.choice(ParamId::source)), rest);
}

inline bool usesEngine(const Context& ctx) { return choiceOf(ctx, ParamId::engine) != 0 && timeActs(ctx); }

inline std::string engineSummary(const Context& ctx) {
    if (timeActs(ctx))
        return std::string(choices::engine[static_cast<std::size_t>(choiceOf(ctx, ParamId::engine))]);
    return scansFrames(ctx) ? "Wavescan" : "Loop Synth";
}

inline bool classicGrains(const Context& ctx) {
    return choiceOf(ctx, ParamId::engine) == 0 && timeActs(ctx) &&
           static_cast<TimeMode>(choiceOf(ctx, ParamId::timeMode)) != TimeMode::varispeed;
}

// How the window plays in time, in a few words: "Stretch · 50%", "Beats · Fit 1 bar", "Follows the key" where Time
// does not act. `compact` (a station tab): "Stretch 50%", the mode alone at 100%.
inline std::string timeSummary(const Context& ctx, bool compact = false) {
    const auto mode = static_cast<PlayMode>(choiceOf(ctx, ParamId::playMode));
    if (!stretch::timeActs(mode))
        return compact ? "Key" : "Follows the key";
    std::string text(choices::timeMode[static_cast<std::size_t>(choiceOf(ctx, ParamId::timeMode))]);
    const int fit = choiceOf(ctx, ParamId::timeFit);
    const float speed = ctx.model.get(ParamId::timeSpeed);
    if (speed == 0.0f && !flagOf(ctx, ParamId::freeze) && (usesEngine(ctx) || classicGrains(ctx)))
        return "Scrub";
    if (usesEngine(ctx)) {
        if (flagOf(ctx, ParamId::freeze))
            return "Frozen";
        if (compact)
            return fit > 0 ? std::string(choices::timeFit[static_cast<std::size_t>(fit)])
                           : ctx.model.format(ParamId::timeSpeed, speed);
        text = "Independent";
    }
    const std::string join = compact ? " " : "  \xc2\xb7  ";
    if (fit > 0)
        text += join + std::string(choices::timeFit[static_cast<std::size_t>(fit)]);
    else if (!compact || std::abs(speed - 1.0f) > 0.005f)
        text += join + ctx.model.format(ParamId::timeSpeed, speed);
    return text;
}

// "32.0 kHz  ·  12-bit µ-law  ·  Cubic"
inline std::string converterReadout(const Params& p) {
    char buf[96];
    const double clock = static_cast<double>(p[ParamId::dacClock]);
    const int bits = static_cast<int>(std::lround(p[ParamId::bits]));
    std::snprintf(buf, sizeof buf, "%.1f kHz  \xc2\xb7  %d-bit%s  \xc2\xb7  %s", clock / 1000.0, bits,
                  p.on(ParamId::muLaw) ? " \xc2\xb5-law" : "",
                  stretch::usesEngine(p)
                      ? "Engine"
                      : std::string(choices::interp[static_cast<std::size_t>(p.choice(ParamId::interp))]).c_str());
    return buf;
}

// The converter at rest: a sine held at the clock and quantised (the stairs), then through the output filter (the
// line), kTelemetryDacPts samples at the voices' rate `fs`, as the engine's telemetry shows a sounding voice.
inline void converterPreview(const Params& p, double fs, std::array<float, kTelemetryDacPts>& steps,
                             std::array<float, kTelemetryDacPts>& smooth) {
    const double clock = std::clamp(static_cast<double>(p[ParamId::dacClock]), dac::kMinClockHz, dac::kMaxClockHz);
    const double bits = static_cast<double>(p[ParamId::bits]);
    const bool mu = p.on(ParamId::muLaw);
    const auto recon = dac::reconDesign(static_cast<Recon>(p.choice(ParamId::recon)), clock, fs);
    const double hz = 1.35 * fs / static_cast<double>(kTelemetryDacPts);
    std::array<double, 2> z1{}, z2{};
    double tick = 1.0, held = 0.0;
    constexpr int kWarm = 3 * kTelemetryDacPts;
    for (int n = -kWarm; n < kTelemetryDacPts; ++n) {
        tick += clock / fs;
        if (tick >= 1.0) {
            tick -= std::floor(tick);
            const double t = static_cast<double>(n) / fs;
            held = dac::quantize(0.82 * std::sin(6.283185307179586 * hz * t), bits, mu);
        }
        double y = held;
        for (int i = 0; i < recon.count; ++i) {
            const Biquad& q = recon.sections[i];
            const double out = q.b0 * y + z1[static_cast<std::size_t>(i)];
            z1[static_cast<std::size_t>(i)] = q.b1 * y - q.a1 * out + z2[static_cast<std::size_t>(i)];
            z2[static_cast<std::size_t>(i)] = q.b2 * y - q.a2 * out;
            y = out;
        }
        if (n >= 0) {
            steps[static_cast<std::size_t>(n)] = static_cast<float>(held);
            smooth[static_cast<std::size_t>(n)] = static_cast<float>(y);
        }
    }
}

// The filter's anchor: its first section's pole frequency as set (the model's main resonance), which the deck's
// handle sits on, and back from a frequency to the Frequency that puts the anchor there.
inline double zAnchorHz(const zplane::Setting& set, double fs) {
    return zplane::geometry(zplane::model(set.model).sections[0], set, fs).f;
}
inline double zFreqForAnchor(const zplane::Setting& set, double hz, double fs) {
    zplane::Setting mid = set;
    mid.freq = 0.5;
    const double at = zAnchorHz(mid, fs);
    const double span = static_cast<double>(zplane::model(set.model).spanOct);
    if (!(at > 0.0) || !(span > 0.0))
        return set.freq;
    return std::clamp(0.5 + std::log2(std::max(hz, 1.0) / at) / span, 0.0, 1.0);
}

} // namespace vn::ui
