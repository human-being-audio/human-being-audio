// SPDX-License-Identifier: AGPL-3.0-or-later
// Lineage's six unified modulators, reading the shared lane timing in hba/dsp/lane_math.h.
#pragma once

#include "ln/curve.h"
#include "ln/modulation.h"
#include "ln/params.h"

#include <hba/core/motion.h>
#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace ln {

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

// What the shared modulators (hba/core/motion.h) need of Lineage. The engine runs the matrix's first pass itself
// (every sample, from its list of active routes, and only while a modulator is on), so only the lanes are read
// through this.
struct Motion {
    using Matrix = ModMatrix;
    static constexpr int count = kModCount;
    static constexpr auto& rates = kModRateQuarters;
    static constexpr ParamId scale = ParamId::motion;
    static constexpr ParamId param(int mod, hba::core::ModField field) noexcept {
        return modParam(mod, static_cast<ModField>(field));
    }
    static constexpr ModSource source(int mod) noexcept { return modulatorSource(mod); }
};

namespace detail {
// Motion::param names each shared field's parameter ("mod1Depth"): ModField is in the shared order.
constexpr bool motionMatches() {
    for (int m = 0; m < kModCount; ++m)
        for (int f = 0; f < hba::core::kModFieldCount; ++f) {
            const auto key = spec(Motion::param(m, static_cast<hba::core::ModField>(f))).key;
            const auto name = hba::core::kModFieldNames[static_cast<std::size_t>(f)];
            if (key.size() != name.size() + 4 || key.substr(0, 3) != "mod" || key[3] != static_cast<char>('1' + m) ||
                key.substr(4) != name)
                return false;
        }
    return true;
}
} // namespace detail
static_assert(kModFieldCount == hba::core::kModFieldCount && detail::motionMatches(),
              "the shared modulators read Lineage's parameters as modConfigs did");

using ModConfigs = hba::core::ModConfigs<Motion>;

// The shared lanes, with Feel kept inside the lane feels: Params::choice does not clamp, and the shared
// modConfigs leaves that to it.
inline ModConfigs modConfigs(const Params& params) noexcept HBA_NONBLOCKING {
    ModConfigs mods = hba::core::modConfigs<Motion>(params);
    for (auto& cfg : mods)
        cfg.feel = std::clamp(cfg.feel, 0, static_cast<int>(hba::dsp::kLaneFeelFactors.size()) - 1);
    return mods;
}

inline hba::dsp::LaneTime modTime(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneTime(modConfigs(params), mod);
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

} // namespace ln
