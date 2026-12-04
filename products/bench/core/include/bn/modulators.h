// SPDX-License-Identifier: AGPL-3.0-or-later
// Bench's six unified modulators, reading the shared lane timing in hba/dsp/lane_math.h.
#pragma once

#include "bn/curve.h"
#include "bn/modulation.h"
#include "bn/params.h"

#include <hba/core/motion.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace bn {

using hba::dsp::LaneClock;
using hba::dsp::laneHash;

inline double modShapeValue(ModShape shape, double phase, int mod) noexcept HBA_NONBLOCKING {
    if (shape == ModShape::drift)
        return hba::dsp::laneDrift(phase, mod, 0);
    return hba::dsp::laneWaveform(shape, phase, mod);
}

using ModCurves = std::array<Curve, kModCount>;

inline ModCurves defaultModCurves() noexcept {
    ModCurves curves;
    curves.fill(curves::sine());
    return curves;
}

// What the shared modulators (hba/core/motion.h) need of Bench. The engine runs the matrix's first pass itself
// (its routes move a modulator's speed, swing, phase, depth and rate, and Motion stays in 0..1), so only the lanes
// are read through this.
struct Motion {
    using Matrix = ModMatrix;
    static constexpr int count = kModCount;
    static constexpr auto& rates = kModRateQuarters;
    static constexpr ParamId scale = ParamId::motion;
    // A setting's parameter: the modulator's block is in its own order (ModField).
    static constexpr ParamId param(int mod, hba::core::ModField field) noexcept {
        constexpr std::array<ModField, hba::core::kModFieldCount> kOwn{
            ModField::on,     ModField::rate,  ModField::phase, ModField::depth, ModField::shape,
            ModField::follow, ModField::ratio, ModField::mode,  ModField::hz,    ModField::sustain,
            ModField::loop,   ModField::feel,  ModField::speed, ModField::swing};
        return modParam(mod, kOwn[static_cast<std::size_t>(field)]);
    }
    static constexpr ModSource source(int mod) noexcept { return modulatorSource(mod); }
};

namespace detail {
// Motion::param names each shared field's parameter ("mod1Depth"), and Params::choice keeps Feel inside the lane
// feels (modConfigs clamped it itself before it was the shared one).
constexpr bool motionMatches() {
    for (int m = 0; m < kModCount; ++m) {
        for (int f = 0; f < hba::core::kModFieldCount; ++f) {
            const auto key = spec(Motion::param(m, static_cast<hba::core::ModField>(f))).key;
            const auto name = hba::core::kModFieldNames[static_cast<std::size_t>(f)];
            if (key.size() != name.size() + 4 || key.substr(0, 3) != "mod" || key[3] != static_cast<char>('1' + m) ||
                key.substr(4) != name)
                return false;
        }
        if (static_cast<int>(spec(modParam(m, ModField::feel)).max + 0.5f) >=
            static_cast<int>(hba::dsp::kLaneFeelFactors.size()))
            return false;
    }
    return true;
}
} // namespace detail
static_assert(detail::motionMatches(), "the shared modulators read Bench's parameters as modConfigs did");

using ModConfigs = hba::core::ModConfigs<Motion>;

inline ModConfigs modConfigs(const Params& params) noexcept HBA_NONBLOCKING {
    return hba::core::modConfigs<Motion>(params);
}

inline hba::dsp::LaneTime modTime(const Params& params, int mod) noexcept {
    return hba::core::modTime<Motion>(params, mod);
}
inline int modLeader(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneSource(modConfigs(params), mod);
}
inline double modLengthQuarters(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneLengthQuarters(modConfigs(params), mod);
}
inline bool modUsesFreeClock(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneUsesFreeClock(modConfigs(params), mod);
}
inline double modRateHz(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneRateHz(modConfigs(params), mod);
}
inline double modPhase(const Params& params, int mod, const LaneClock& clock) noexcept {
    return hba::dsp::resolveLanePhase(modConfigs(params), mod, clock);
}
inline double modSend(const Params& params, const ModCurves& curves, int mod, const LaneClock& clock) noexcept {
    return hba::dsp::evaluateLaneSend(modConfigs(params), curves, mod, clock,
                                      static_cast<double>(params[ParamId::motion]));
}

} // namespace bn
