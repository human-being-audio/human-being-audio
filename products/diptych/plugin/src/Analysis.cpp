// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Analysis.h"

#include <algorithm>

namespace dp {

Analysis::Analysis() = default;

void Analysis::push(const float* inLeft, const float* inRight, const float* outLeft, const float* outRight,
                    int numSamples) noexcept {
    in_.pushChannels({inLeft, inRight}, numSamples);
    out_.pushChannels({outLeft, outRight}, numSamples);
}

void Analysis::setTelemetry(const TelemetrySnapshot& snapshot) noexcept {
    telemetry_.publish(snapshot);
    inPeakL_.publishPeak(snapshot.inPeakL);
    inPeakR_.publishPeak(snapshot.inPeakR);
}

void Analysis::update(ui::Visuals& visuals, float seconds) {
    const double sampleRate = sampleRate_.load(std::memory_order_relaxed);
    float rawInL = 0.0f, rawInR = 0.0f, outL = 0.0f, outR = 0.0f;
    in_.drainQueue(0, 1, rawInL, rawInR);
    out_.drainQueue(0, 1, outL, outR);
    in_.computeSpectrum(0, 1, sampleRate, seconds, visuals.inputSpectrumDb);
    const float inL = inPeakL_.takePeak();
    const float inR = inPeakR_.takePeak();
    in_.updatePeakMeters(inL, inR, seconds, visuals.inPeakDbLeft, visuals.inPeakDbRight);
    out_.updatePeakMeters(outL, outR, seconds, visuals.peakDbLeft, visuals.peakDbRight);
    visuals.engine = telemetry_.read();
    visuals.gainReductionDb = visuals.engine.gainReductionDb;
    visuals.latencySamples = latency_.load(std::memory_order_relaxed);
    std::rotate(visuals.envHistory.begin(), visuals.envHistory.begin() + 1, visuals.envHistory.end());
    visuals.envHistory.back() = visuals.engine.envLevel;
}

} // namespace dp
