// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Analysis.h"

#include <algorithm>

namespace pf {

Analysis::Analysis() = default;

void Analysis::push(const float* inLeft, const float* inRight, const float* outLeft, const float* outRight,
                    int numSamples) noexcept {
    in_.pushChannels({inLeft, inRight}, numSamples);
    out_.pushChannels({outLeft, outRight}, numSamples);
}

void Analysis::snapshotInput(std::vector<float>& destination, double& outSampleRate) {
    // The drained peaks are kept for the meter's next update, so a capture never hides a peak from it.
    in_.drainQueue(0, 1, heldInPeakL_, heldInPeakR_);
    outSampleRate = sampleRate_.load(std::memory_order_relaxed);
    destination.resize(static_cast<std::size_t>(kHistorySize));
    for (int i = 0; i < kHistorySize; ++i)
        destination[static_cast<std::size_t>(i)] =
            0.5f * (in_.history(0, kHistorySize - 1 - i) + in_.history(1, kHistorySize - 1 - i));
}

void Analysis::update(ui::Visuals& visuals, float seconds) {
    const double sampleRate = sampleRate_.load(std::memory_order_relaxed);
    float inL = heldInPeakL_, inR = heldInPeakR_, outL = 0.0f, outR = 0.0f;
    heldInPeakL_ = heldInPeakR_ = 0.0f;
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

} // namespace pf
