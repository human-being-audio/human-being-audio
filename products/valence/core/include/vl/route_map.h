// SPDX-License-Identifier: AGPL-3.0-or-later
// A route's response map as the engine reads it every sample: exactly what the editor draws
// (hba::dsp::mapSource) at a table's cost. The map is baked into 256 linear steps, and every step within
// half a step of a breakpoint (a hold's jump, a corner) or bending more than kTolerance away from its chord
// is evaluated exactly instead, so steps fire where they are drawn and corners are where they are drawn.
#pragma once

#include "vl/nonblocking.h"

#include <hba/dsp/curve.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace vl {

class RouteMap {
  public:
    static constexpr int kSteps = 256;
    // How far (of the -1..1 swing) an interpolated step may stray from the map before it is evaluated
    // exactly. Checked at a quarter, half and three quarters of each step when the map is built.
    static constexpr double kTolerance = 5.0e-4;

    // Rebuilds the table; no allocation, so the audio thread may call it when a route's map changes.
    void build(const hba::dsp::MapCurve& map, bool bipolar) noexcept VL_NONBLOCKING {
        map_ = map;
        bipolar_ = bipolar;
        straight_ = map.count <= 0;
        exactSteps_ = 0;
        if (straight_)
            return;
        for (int i = 0; i <= kSteps; ++i)
            table_[static_cast<std::size_t>(i)] = static_cast<float>(at(static_cast<double>(i) / kSteps));
        exact_.fill(0);
        // Every step within half a step of a breakpoint (its own and the nearer neighbour: a breakpoint on an
        // edge marks both).
        const int count = std::min(map.count, hba::dsp::kMaxMapPoints);
        for (int p = 0; p < count; ++p) {
            const double cell = static_cast<double>(map.points[static_cast<std::size_t>(p)].x) * kSteps;
            const int lo = std::clamp(static_cast<int>(std::floor(cell - 0.5)), 0, kSteps - 1);
            const int hi = std::clamp(static_cast<int>(std::floor(cell + 0.5)), 0, kSteps - 1);
            for (int i = lo; i <= hi; ++i)
                exact_[static_cast<std::size_t>(i)] = 1;
        }
        // Every step whose straight line strays from the curve.
        for (int i = 0; i < kSteps; ++i) {
            if (exact_[static_cast<std::size_t>(i)] != 0)
                continue;
            const double a = static_cast<double>(table_[static_cast<std::size_t>(i)]);
            const double b = static_cast<double>(table_[static_cast<std::size_t>(i + 1)]);
            for (double f : {0.25, 0.5, 0.75}) {
                if (std::abs(a + (b - a) * f - at((static_cast<double>(i) + f) / kSteps)) > kTolerance) {
                    exact_[static_cast<std::size_t>(i)] = 1;
                    break;
                }
            }
        }
        for (const auto e : exact_)
            exactSteps_ += e;
    }

    // What the route sends for a source value (0..1, or -1..1 for a bipolar source): the source itself
    // while the map is empty.
    double operator()(double source) const noexcept VL_NONBLOCKING {
        if (straight_)
            return source;
        if (!std::isfinite(source))
            return 0.0;
        const double x = std::clamp(bipolar_ ? 0.5 * (source + 1.0) : source, 0.0, 1.0) * kSteps;
        const int i = std::min(static_cast<int>(x), kSteps - 1);
        if (exact_[static_cast<std::size_t>(i)] != 0)
            return hba::dsp::mapSource(map_, source, bipolar_);
        const double f = x - static_cast<double>(i);
        const double a = static_cast<double>(table_[static_cast<std::size_t>(i)]);
        return a + (static_cast<double>(table_[static_cast<std::size_t>(i + 1)]) - a) * f;
    }

    // How many of the 256 steps are evaluated exactly (for tests and for judging the cost).
    int exactSteps() const noexcept VL_NONBLOCKING { return exactSteps_; }

  private:
    double at(double x01) const noexcept VL_NONBLOCKING {
        return static_cast<double>(hba::dsp::evaluateMap(map_, static_cast<float>(x01)));
    }

    hba::dsp::MapCurve map_{};
    std::array<float, kSteps + 1> table_{};
    std::array<std::uint8_t, kSteps> exact_{};
    int exactSteps_ = 0;
    bool straight_ = true, bipolar_ = false;
};

} // namespace vl
