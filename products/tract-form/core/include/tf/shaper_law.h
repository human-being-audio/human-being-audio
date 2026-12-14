// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "tf/params.h"

#include <hba/dsp/dual_shaper.h>

namespace tf {

using hba::dsp::dual::AdaaShaper;
using hba::dsp::dual::evalShaperTransfer;
using hba::dsp::dual::shaperF1;
using hba::dsp::dual::shaperRaw;
inline constexpr double kShaperHandleInput = 12. / 128.;

} // namespace tf
