// SPDX-License-Identifier: GPL-3.0-or-later
// How many points an editor's picture of a filter response is drawn with. A comb's teeth stand closer than that many
// points towards the top of a log axis, and are narrower: read each point at pictureHz() (filter_response.h,
// dual_response.h), which finds the crest of the tooth the point covers.
#pragma once

#include "nonblocking.h"

#include <cmath>

namespace hba::dsp {

inline constexpr int kPicturePoints = 512;

// What separates two of the points, as a ratio of frequencies, on a log axis from lowHz to highHz.
inline double pictureStep(double lowHz, double highHz, int points = kPicturePoints) noexcept HBA_NONBLOCKING {
    return std::pow(highHz / lowHz, 1.0 / (points - 1));
}

} // namespace hba::dsp
