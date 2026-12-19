// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Drawn modulation curves and per-route response maps, delegating to hba_dsp.
#pragma once

#include <hba/dsp/curve.h>

namespace ln {

using hba::dsp::addPoint;
using hba::dsp::Curve;
using hba::dsp::CurvePoint;
using hba::dsp::evaluate;
using hba::dsp::kMaxCurvePoints;
using hba::dsp::movePoint;
using hba::dsp::removePoint;
using hba::dsp::Segment;

using hba::dsp::addMapPoint;
using hba::dsp::evaluateMap;
using hba::dsp::kMaxMapPoints;
using hba::dsp::MapCurve;
using hba::dsp::mapSource;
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

} // namespace ln
