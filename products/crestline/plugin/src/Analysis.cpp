// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Analysis.h"

#include <algorithm>

namespace cr {

Analysis::Analysis() = default;

void Analysis::push(const float* inLeft, const float* inRight, const float* outLeft, const float* outRight,
                    int numSamples) noexcept {
    in_.pushChannels({inLeft, inRight}, numSamples);
    out_.pushChannels({outLeft, outRight}, numSamples);
}

void Analysis::update(ui::Visuals& visuals, float seconds) {
    const double sampleRate = sampleRate_.load(std::memory_order_relaxed);
    float inL = 0.0f, inR = 0.0f, outL = 0.0f, outR = 0.0f;
    in_.drainQueue(0, 1, inL, inR);
    out_.drainQueue(0, 1, outL, outR);
    in_.computeSpectrum(0, 1, sampleRate, seconds, visuals.inputSpectrumDb);
    out_.computeSpectrum(0, 1, sampleRate, seconds, visuals.spectrumDb);
    in_.updatePeakMeters(inL, inR, seconds, visuals.inPeakDbLeft, visuals.inPeakDbRight);
    out_.updatePeakMeters(outL, outR, seconds, visuals.peakDbLeft, visuals.peakDbRight);
    visuals.engine = telemetry_.read();
    visuals.gainReductionDb = visuals.engine.gainReductionDb;
    visuals.latencySamples = latency_.load(std::memory_order_relaxed);
    std::rotate(visuals.envHistory.begin(), visuals.envHistory.begin() + 1, visuals.envHistory.end());
    visuals.envHistory.back() = visuals.engine.envLevel;
}

} // namespace cr
