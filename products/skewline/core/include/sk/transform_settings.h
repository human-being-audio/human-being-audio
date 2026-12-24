// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sk/giant_fft.h"
#include "sk/params.h"

#include <cmath>

namespace sk {
inline TransformSettings buildSettings(const Params& p, double sampleRate) noexcept HBA_NONBLOCKING {
    TransformSettings s{};
    s.padMode = p.choice(ParamId::padMode);
    s.taper = p[ParamId::taper];
    s.focus = p[ParamId::focus];
    s.cohesion = p[ParamId::cohesion];
    s.reorderMode = p.choice(ParamId::reorderMode);
    s.reorder = p[ParamId::reorder];
    s.seed = static_cast<int>(std::lround(p[ParamId::seed]));
    s.phaseScale = p[ParamId::phaseScale];
    s.phaseMix = p[ParamId::phaseMix];
    s.center = p[ParamId::center];
    s.shear = p[ParamId::shear];
    s.unfold = p[ParamId::unfold];
    s.bounce = p[ParamId::bounce];
    s.bounceRate = p[ParamId::bounceRate];
    s.bouncePhaseDeg = p[ParamId::bouncePhase];
    s.snap = p[ParamId::snap];
    s.snapDiv = p.choice(ParamId::snapDiv);
    for (std::size_t i = 0; i < kWarpPoints; ++i)
        s.warp[i] = p[kWarps[i]];
    s.stereoSpread = p[ParamId::stereoSpread];
    s.subPivotHz = p[ParamId::subPivot];
    s.crestSafe = p[ParamId::crestSafe];
    s.sampleRate = sampleRate;
    return s;
}

} // namespace sk
