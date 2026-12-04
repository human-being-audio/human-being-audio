// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <hba/dsp/curve.h>

namespace cd {

using hba::dsp::addMapPoint;
using hba::dsp::Curve;
using hba::dsp::CurvePoint;
using hba::dsp::evaluate;
using hba::dsp::evaluateMap;
using hba::dsp::kMaxCurvePoints;
using hba::dsp::kMaxMapPoints;
using hba::dsp::MapCurve;
using hba::dsp::Segment;
using hba::dsp::straightMap;

namespace curves = hba::dsp::curves;

} // namespace cd
