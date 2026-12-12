// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "hl/params.h"

#include <hba/dsp/dual_response.h>

namespace hl {

using hba::dsp::dual::dualFilterMagnitudeDb;
using hba::dsp::dual::filterMagnitudeDb;
using hba::dsp::dual::FilterSpec;
using hba::dsp::dual::kCombMaxDelay;
using hba::dsp::dual::kPi;
using hba::dsp::dual::kTwoPi;

} // namespace hl
