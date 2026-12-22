// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/curve.h>

namespace bn {

using hba::dsp::addMapPoint;
using hba::dsp::addPoint;
using hba::dsp::Curve;
using hba::dsp::CurvePoint;
using hba::dsp::evaluate;
using hba::dsp::evaluateMap;
using hba::dsp::kMaxCurvePoints;
using hba::dsp::kMaxMapPoints;
using hba::dsp::MapCurve;
using hba::dsp::mapSource;
using hba::dsp::movePoint;
using hba::dsp::removePoint;
using hba::dsp::Segment;
using hba::dsp::straightMap;

namespace maps {
using hba::dsp::maps::make;
} // namespace maps

namespace curves {
using hba::dsp::curves::make;
using hba::dsp::curves::rampDown;
using hba::dsp::curves::rampUp;
using hba::dsp::curves::sine;
using hba::dsp::curves::square;
using hba::dsp::curves::triangle;
} // namespace curves

} // namespace bn
