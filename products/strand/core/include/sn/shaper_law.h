// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "sn/params.h"

#include <hba/dsp/dual_shaper.h>

namespace sn {

using hba::dsp::dual::AdaaShaper;
using hba::dsp::dual::evalShaperTransfer;
using hba::dsp::dual::shaperF1;
using hba::dsp::dual::shaperRaw;
inline constexpr double kShaperHandleInput = 12. / 128.;

} // namespace sn
