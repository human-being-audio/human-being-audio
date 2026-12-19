// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tf/params.h"

#include <hba/dsp/dual_response.h>

namespace tf {

using hba::dsp::dual::dualFilterMagnitudeDb;
using hba::dsp::dual::filterMagnitudeDb;
using hba::dsp::dual::FilterSpec;
using hba::dsp::dual::kCombMaxDelay;
using hba::dsp::dual::kPi;
using hba::dsp::dual::kTwoPi;

} // namespace tf
