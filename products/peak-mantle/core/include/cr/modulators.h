// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "cr/modulation.h"
#include "cr/params.h"

#include <hba/core/motion.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

#include <array>

namespace cr {

using Curve = hba::dsp::Curve;
using ModCurves = std::array<Curve, kModCount>;

ModCurves defaultModCurves() noexcept;

struct Motion {
    using Matrix = cr::Matrix;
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

inline ModConfigs runModulators(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                const hba::dsp::LaneClock& clock, ModSourceValues& sources, double& motion,
                                hba::core::ModPlayback<Motion>& playback) noexcept HBA_NONBLOCKING {
    return hba::core::runModulators<Motion>(params, routes, curves, clock, sources, motion, &playback);
}

} // namespace cr
