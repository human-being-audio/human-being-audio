// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "hl/params.h"

#include <hba/dsp/dual_shaper.h>

namespace hl {

using hba::dsp::dual::AdaaShaper;
using hba::dsp::dual::evalShaperTransfer;
using hba::dsp::dual::shaperF1;
using hba::dsp::dual::shaperRaw;

} // namespace hl
