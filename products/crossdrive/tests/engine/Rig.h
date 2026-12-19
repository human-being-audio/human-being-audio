// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the engine's tests share: a way to play it, signals to play, and its measured response.
#pragma once

#include "xd/circuit.h"
#include "xd/engine.h"

#include <hba/dsp/probe.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <memory>
#include <vector>

namespace rig {

inline constexpr double kTwoPi = 6.28318530717958647692;

struct Stereo {
    std::vector<float> l, r;
    explicit Stereo(int frames = 0)
        : l(static_cast<std::size_t>(frames), 0.0f), r(static_cast<std::size_t>(frames), 0.0f) {}
    int frames() const { return static_cast<int>(l.size()); }
};

// Parameters with nothing moving: every modulator off (the engine is given no routes besides).
inline xd::Params still() {
    auto p = xd::Params::defaults();
    p[xd::ParamId::motion] = 0.0f;
    p[xd::ParamId::mod1On] = 0.0f;
    p[xd::ParamId::limit] = 0.0f;
    return p;
}
inline std::unique_ptr<xd::Engine> makeEngine(double rate, int factor, const xd::ModRoutes& routes = {}) {
    auto engine = std::make_unique<xd::Engine>();
    engine->prepare(rate, 512, factor);
    engine->setRoutes(routes);
    return engine;
}

// Plays `in` through `engine` in blocks of `block`, the transport stopped.
inline Stereo play(xd::Engine& engine, const xd::Params& params, const Stereo& in, int block = 256) {
    Stereo out = in;
    for (int pos = 0; pos < in.frames(); pos += block) {
        const int n = std::min(block, in.frames() - pos);
        engine.process(params, xd::Transport{120.0, 0.0, false}, out.l.data() + pos, out.r.data() + pos, n);
    }
    return out;
}
inline Stereo play(const xd::Params& params, const Stereo& in, double rate = 48000.0, int factor = 4,
                   const xd::ModRoutes& routes = {}) {
    const auto engine = makeEngine(rate, factor, routes);
    return play(*engine, params, in);
}

} // namespace rig
