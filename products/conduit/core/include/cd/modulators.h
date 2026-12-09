// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "cd/curve.h"
#include "cd/params.h"

#include <hba/dsp/lane_math.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace cd {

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

using ModConfigs = std::array<hba::dsp::LaneConfig, kModCount>;

inline ModConfigs modConfigs(const Params& params) noexcept HBA_NONBLOCKING {
    return hba::dsp::laneConfigs<kModCount, ModField>(params, kModRateQuarters);
}

inline hba::dsp::LaneTime modTime(const Params& params, int mod) noexcept {
    return hba::dsp::resolveLaneTime(modConfigs(params), mod);
}

} // namespace cd
