// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Subprint's six Motion modulators, as the studio's shared Motion reads them (hba/core/motion.h).
#pragma once

#include "ln/curve.h"
#include "ln/modulation.h"
#include "ln/params.h"

#include <hba/core/motion.h>
#include <hba/dsp/lane_math.h>

#include <array>

namespace ln {

using hba::dsp::LaneClock;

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

struct Motion {
    using Matrix = ModMatrix;
    static constexpr int count = kModCount;
    static constexpr auto& rates = kModRateQuarters;
    static constexpr ParamId scale = ParamId::motion;
    using Field = ModField;
    static constexpr ModSource source(int mod) noexcept { return modulatorSource(mod); }
};

using ModConfigs = hba::core::ModConfigs<Motion>;

inline ModConfigs modConfigs(const Params& params) noexcept HBA_NONBLOCKING {
    return hba::core::modConfigs<Motion>(params);
}

inline hba::dsp::LaneTime modTime(const Params& params, int mod) noexcept HBA_NONBLOCKING {
    return hba::core::modTime<Motion>(params, mod);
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

// What the modulation does to a patch at a place on its modulators' clock: what a picture draws of a sound the engine
// is not playing.
ModulationState modulationAt(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                             const LaneClock& clock, double velocity, int note) noexcept;

} // namespace ln
