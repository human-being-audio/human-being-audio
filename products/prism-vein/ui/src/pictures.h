// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the pictures draw, from the formulas the engine plays (pv/resonator.h) and the values as played: the stage's
// and the deck's pictures share these, so a mini picture and a page never disagree.
#pragma once

#include "theme.h"

#include "pv/resonator.h"

#include <hba/kit/graph.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace pv::ui {

// The frequency axis every spectral picture shares: the analyser's columns exactly.
inline hba::kit::Axis frequencyAxis() {
    return hba::kit::Axis{static_cast<float>(kSpectrumLowHz), static_cast<float>(spectrumBinHz(kSpectrumBins - 1)),
                          true};
}

inline float toDb(double gain) { return static_cast<float>(20.0 * std::log10(std::max(gain, 1.0e-9))); }

// The sound as a picture draws it: the parameters and the chord's voices as played (telemetry while it sounds; at
// rest, the routes with nothing heard), the rate and Spin's turn.
struct Now {
    Params played = Params::defaults();
    Voices voices{};
    double fs = 48000.0;
    double spinCycles = 0.0;
    bool sounding = false;
};
inline Now nowOf(const Context& ctx) {
    Now n;
    n.played = ctx.model.playedParams();
    n.voices = ctx.model.playedVoices();
    n.fs = ctx.model.sampleRate();
    n.spinCycles = ctx.model.visuals().spinCycles;
    n.sounding = ctx.model.sounding();
    return n;
}

// A handle's value: what plays now for its dot, and for its ring where the routes play it at rest, which is what
// dragging it stores through.
inline float handleValue(const Context& ctx, ParamId id, bool played) {
    return played ? ctx.model.played(static_cast<int>(id)) : ctx.model.restParams()[id];
}

inline ModeTable modesOf(const Now& n) {
    ModeTable t;
    buildModes(n.voices, latticeShape(n.played, n.spinCycles), n.fs, t);
    return t;
}
inline CombTable combsOf(const Now& n) {
    CombTable t;
    buildCombs(n.voices, latticeShape(n.played, n.spinCycles), n.fs, t);
    return t;
}

// A response across `axis` at `points` evenly spaced positions, in dB (the two sides' power average).
template <class Fn> std::vector<float> sampled(const hba::kit::Axis& axis, int points, Fn&& gainAt) {
    std::vector<float> out(static_cast<std::size_t>(points));
    for (int i = 0; i < points; ++i) {
        const double hz = axis.value(static_cast<float>(i) / static_cast<float>(points - 1));
        out[static_cast<std::size_t>(i)] = toDb(gainAt(hz));
    }
    return out;
}

inline double latticeGain(const ModeTable& modes, double hz, double fs) {
    std::complex<double> l, r;
    latticeResponse(modes, hz, fs, l, r);
    return std::sqrt(0.5 * (std::norm(l) + std::norm(r)));
}

// The Lattice's response sampled across `axis` (dB) with every sounding mode's own peak kept: a resonance narrower
// than the sampling is drawn at its true height, in the column it falls in.
inline std::vector<float> latticeCurve(const hba::kit::Axis& axis, int points, const ModeTable& modes, double fs) {
    auto out = sampled(axis, points, [&](double hz) { return latticeGain(modes, hz, fs); });
    for (int i = 0; i < modes.count; ++i) {
        const Mode& m = modes.mode[static_cast<std::size_t>(i)];
        const float u = axis.unit(static_cast<float>(m.hz));
        if ((m.gainL == 0.0 && m.gainR == 0.0) || u < 0.0f || u > 1.0f)
            continue;
        auto& v = out[static_cast<std::size_t>(std::lround(u * static_cast<float>(points - 1)))];
        v = std::max(v, toDb(latticeGain(modes, m.hz, fs)));
    }
    return out;
}

// The Lattice's loudest peak (dB): the response at the loudest sounding mode's frequency.
inline float latticeTopDb(const ModeTable& modes, double fs) {
    double top = 1.0e-9;
    for (int i = 0; i < modes.count; ++i) {
        const Mode& m = modes.mode[static_cast<std::size_t>(i)];
        if (m.gainL != 0.0 || m.gainR != 0.0)
            top = std::max(top, latticeGain(modes, m.hz, fs));
    }
    return toDb(top);
}
inline double combGain(const CombTable& combs, double hz, double fs) {
    std::complex<double> l, r;
    combBankResponse(combs, hz, fs, l, r);
    return std::sqrt(0.5 * (std::norm(l) + std::norm(r)));
}

// The note name and octave of a frequency, as a player reads a partial ("C4").
std::string noteOf(double hz);

} // namespace pv::ui
