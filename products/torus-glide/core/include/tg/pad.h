// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The XY Manifold Pad's six worlds: what each one's X and Y do to the sound while the pad is touched or held. The
// engine applies them after the routes, to the values the routes left (so `played` includes them), and the editor
// draws them from the same function. The pad's position is also two modulation sources (Pad X, Pad Y) that any
// route can read, touched or not.
#pragma once

#include "tg/params.h"

#include <algorithm>
#include <cmath>

namespace tg::pad {

// Below this engagement (the smoothed touch, 0..1) a world does nothing at all.
inline constexpr double kEngaged = 1.0e-4;

// The cycle's signed speed for the Spiral and Mobius worlds' X (0..1): 0 plays `minVel` (backwards), 25% stops
// the spiral exactly, 50% plays it bar-locked (x1), 100% plays `maxVel`. Spiral spans -2x..+3x, Mobius
// -1.5x..+2.5x.
inline double velocityCurve(double x, double minVel, double maxVel) noexcept HBA_NONBLOCKING {
    if (x < 0.25)
        return minVel * (1.0 - 4.0 * x);
    if (x < 0.50)
        return 4.0 * (x - 0.25);
    return 1.0 + (maxVel - 1.0) * 2.0 * (x - 0.50);
}
inline constexpr double kSpiralMinVel = -2.0, kSpiralMaxVel = 3.0;
inline constexpr double kMobiusMinVel = -1.5, kMobiusMaxVel = 2.5;

// What a world does besides moving parameters.
struct Moves {
    double velocity = 1.0; // the Spiral (or Mobius) cycle's speed: 1 is bar-locked
    double shimmer = 0.0;  // Void's extra reverb send and feedback, 0..1
};

// Moves `played` by `program` at engagement `amount` (0..1), position `x`, `y` (0..1). `played` is what the routes
// left, not yet held to the ranges (applySumsUnclamped); hold it after (clampDestinations), as the engine does.
inline Moves apply(PadProgram program, double amount, double x, double y, Params& played) noexcept HBA_NONBLOCKING {
    Moves out;
    if (!(amount > kEngaged))
        return out;
    const double a = std::clamp(amount, 0.0, 1.0);
    const auto get = [&played](ParamId id) noexcept HBA_NONBLOCKING { return static_cast<double>(played[id]); };
    const auto put = [&played](ParamId id, double v) noexcept HBA_NONBLOCKING { played[id] = static_cast<float>(v); };
    double bellOct = 0.0, filterOct = 0.0, resAdd = 0.0, driveAdd = 0.0;
    switch (program) {
    case PadProgram::spiral:
        out.velocity = 1.0 + a * (velocityCurve(x, kSpiralMinVel, kSpiralMaxVel) - 1.0);
        bellOct = a * (y - 0.5) * 3.2;
        filterOct = a * (y - 0.45) * 3.4;
        put(ParamId::space, get(ParamId::space) + a * y * 0.35);
        break;
    case PadProgram::mobius: {
        out.velocity = 1.0 + a * (velocityCurve(x, kMobiusMinVel, kMobiusMaxVel) - 1.0);
        const double g = get(ParamId::gravity);
        put(ParamId::gravity, g + a * (y - g));
        put(ParamId::space, get(ParamId::space) + a * (0.18 + 0.55 * y));
        put(ParamId::width, get(ParamId::width) + a * 0.35 * y);
        filterOct = a * (y - 0.4) * 2.2;
        break;
    }
    case PadProgram::copedent: {
        const double m = get(ParamId::morph);
        put(ParamId::morph, m + a * (x - std::clamp(m, 0.0, 1.0)));
        const double s = get(ParamId::stagger);
        put(ParamId::stagger, s + a * (y - s));
        filterOct = a * (y - 0.4) * 2.6;
        put(ParamId::space, get(ParamId::space) + a * y * 0.42);
        break;
    }
    case PadProgram::abyss: {
        bellOct = -a * x * 2.2;
        const double sa = get(ParamId::subAnchor);
        put(ParamId::subAnchor, sa + a * (1.0 - sa) * (0.35 + 0.65 * x));
        const double sw = get(ParamId::subWarmth);
        put(ParamId::subWarmth, sw + a * (0.90 - sw) * x);
        driveAdd = a * (0.72 * y - 0.10);
        filterOct = a * ((y - 0.5) * 3.2 - 0.8 * x);
        resAdd = a * 0.32 * y;
        break;
    }
    case PadProgram::risset: {
        const double g = get(ParamId::rissetGate);
        put(ParamId::rissetGate, g + a * (0.96 * x - g));
        filterOct = a * (y - 0.45) * 3.2;
        resAdd = a * 0.38 * y;
        const double bw = get(ParamId::bellWidth);
        put(ParamId::bellWidth, bw + a * (0.40 + 0.55 * y - bw));
        break;
    }
    case PadProgram::voidSpace: {
        const double s = get(ParamId::space);
        put(ParamId::space, s + a * (0.18 + 0.82 * x - s));
        out.shimmer = a * (0.25 + 0.75 * x);
        put(ParamId::detune, get(ParamId::detune) + a * 22.0 * y);
        const double w = get(ParamId::width);
        put(ParamId::width, w + a * (1.0 - w) * (0.4 + 0.6 * y));
        filterOct = a * (y - 0.35) * 2.4;
        break;
    }
    }
    if (bellOct != 0.0)
        put(ParamId::bellCenter, get(ParamId::bellCenter) * std::exp2(bellOct));
    if (filterOct != 0.0)
        put(ParamId::filterHz, get(ParamId::filterHz) * std::exp2(filterOct));
    if (resAdd != 0.0)
        put(ParamId::filterRes, get(ParamId::filterRes) + resAdd);
    if (driveAdd != 0.0)
        put(ParamId::drive, get(ParamId::drive) + driveAdd);
    return out;
}

} // namespace tg::pad
