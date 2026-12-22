// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Phase Weld's six Motion modulators, as the studio's shared Motion reads them (hba/core/motion.h).
#pragma once

#include "cd/curve.h"
#include "cd/modulation.h"
#include "cd/params.h"

#include <hba/core/motion.h>
#include <hba/dsp/lane_math.h>

#include <array>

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

} // namespace cd
