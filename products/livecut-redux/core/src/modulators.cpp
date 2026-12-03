// SPDX-License-Identifier: GPL-3.0-or-later
#include "lc/modulators.h"

namespace lc {

hba::dsp::Curve triangleCurve() noexcept {
    using hba::dsp::Segment;
    return hba::dsp::curves::make({{0.0f, -1.0f, 0.0f, Segment::smooth}, {0.5f, 1.0f, 0.0f, Segment::smooth}});
}

ModCurves defaultModCurves() noexcept { return {triangleCurve(), triangleCurve()}; }

} // namespace lc
