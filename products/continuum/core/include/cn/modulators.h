// SPDX-License-Identifier: AGPL-3.0-or-later
// Continuum's six unified modulators, reading the shared lane timing in hba/dsp/lane_math.h.
#pragma once

#include "cn/curve.h"
#include "cn/params.h"

#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace cn {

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

using ModConfigs = std::array<hba::dsp::LaneConfig, kModCount>;

inline ModConfigs modConfigs(const Params& params) noexcept HBA_NONBLOCKING {
    return hba::dsp::laneConfigs<kModCount, ModField>(params, kModRateQuarters);
}

inline hba::dsp::LaneTime modTime(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneTime(modConfigs(params), mod);
}
inline double modPhase(const Params& params, int mod, const LaneClock& clock) noexcept {
    return hba::dsp::resolveLanePhase(modConfigs(params), mod, clock);
}

} // namespace cn
