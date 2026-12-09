// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Analysis.h"

#include <algorithm>

namespace rc {

Analysis::Analysis() = default;

void Analysis::push(const float* outLeft, const float* outRight, int numSamples) noexcept {
    out_.pushChannels({outLeft, outRight}, numSamples);
}

void Analysis::update(ui::Visuals& visuals, float seconds) {
    const double sampleRate = sampleRate_.load(std::memory_order_relaxed);
    float outL = 0.0f, outR = 0.0f;
    out_.drainQueue(0, 1, outL, outR);
    out_.computeSpectrum(0, 1, sampleRate, seconds, visuals.spectrumDb);
    out_.updatePeakMeters(outL, outR, seconds, visuals.peakDbLeft, visuals.peakDbRight);
    visuals.engine = telemetry_.read();
    visuals.gainReductionDb = visuals.engine.gainReductionDb;
}

} // namespace rc
