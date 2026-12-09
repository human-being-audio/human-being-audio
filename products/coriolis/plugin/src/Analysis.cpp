// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Analysis.h"

#include <algorithm>
#include <cmath>

namespace co {

namespace {
void updatePeakDb(float peakLinear, float seconds, float& peakDb) {
    const float instant = peakLinear > 1.0e-5f ? 20.0f * std::log10(peakLinear) : -100.0f;
    const float decayed = peakDb - 24.0f * std::max(0.0f, seconds);
    peakDb = std::clamp(std::max(instant, decayed), -100.0f, 12.0f);
}
} // namespace

Analysis::Analysis() = default;

void Analysis::update(ui::Visuals& visuals, float seconds) {
    visuals.engine = telemetry_.read();
    updatePeakDb(visuals.engine.outPeakL, seconds, visuals.peakDbLeft);
    updatePeakDb(visuals.engine.outPeakR, seconds, visuals.peakDbRight);
    visuals.gainReductionDb = visuals.engine.gainReductionDb;
    std::rotate(visuals.envHistory.begin(), visuals.envHistory.begin() + 1, visuals.envHistory.end());
    visuals.envHistory.back() = visuals.engine.envLevel;
}

} // namespace co
