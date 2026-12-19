// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the engine suites share: a dry run of the voices, a render, and the pitch a render plays.
#pragma once

#include "vn/engine.h"
#include "vn/sample.h"

#include <array>
#include <span>
#include <vector>

namespace vn::test {

constexpr int kStab = vn::kScanTableCount + 0;
constexpr int kJungleBreak = vn::kScanTableCount + 2;
constexpr int kDustyPad = vn::kScanTableCount + 3;
constexpr int kBlock = 256;

// A run with nothing after the voices: no effects, no drift, no spread, no sub.
inline vn::Params dryParams() {
    vn::Params p;
    p[vn::ParamId::chorusMix] = 0.0f;
    p[vn::ParamId::delayMix] = 0.0f;
    p[vn::ParamId::roomMix] = 0.0f;
    p[vn::ParamId::busDrive] = 0.0f;
    p[vn::ParamId::drift] = 0.0f;
    p[vn::ParamId::spread] = 0.0f;
    p[vn::ParamId::subLevel] = 0.0f;
    p[vn::ParamId::startRnd] = 0.0f;
    p[vn::ParamId::velToStart] = 0.0f;
    p[vn::ParamId::ampSustain] = 1.0f;
    p[vn::ParamId::quality] = 0.0f;
    return p;
}

struct Rendered {
    std::vector<float> left, right;
};

inline Rendered render(vn::Engine& engine, const vn::Params& p, int blocks, vn::Transport tr = {120.0, 0.0, false},
                       vn::Expression expr = {}) {
    Rendered r;
    std::array<float, kBlock> l{}, rr{};
    for (int b = 0; b < blocks; ++b) {
        engine.process(p, tr, expr, l.data(), rr.data(), kBlock);
        r.left.insert(r.left.end(), l.begin(), l.end());
        r.right.insert(r.right.end(), rr.begin(), rr.end());
    }
    return r;
}

inline double pitchOf(const std::vector<float>& x, std::size_t from, double rate) {
    const std::span<const float> tail(x.data() + from, x.size() - from);
    return vn::detectPitch(tail, rate);
}

} // namespace vn::test
