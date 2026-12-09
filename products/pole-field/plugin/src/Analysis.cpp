// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Analysis.h"

#include <algorithm>
#include <cmath>

namespace pf {

namespace {
void atomicMax(std::atomic<float>& slot, float v) noexcept {
    float cur = slot.load(std::memory_order_relaxed);
    while (v > cur && !slot.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {
    }
}
} // namespace

Analysis::Analysis() = default;

void Analysis::push(const float* inLeft, const float* inRight, const float* outLeft, const float* outRight,
                    int numSamples) noexcept {
    in_.pushChannels({inLeft, inRight}, numSamples);
    float pL = 0.0f, pR = 0.0f;
    if (outLeft != nullptr)
        for (int i = 0; i < numSamples; ++i)
            pL = std::max(pL, std::abs(outLeft[i]));
    if (outRight != nullptr)
        for (int i = 0; i < numSamples; ++i)
            pR = std::max(pR, std::abs(outRight[i]));
    if (pL > 0.0f)
        atomicMax(outPeakL_, pL);
    if (pR > 0.0f)
        atomicMax(outPeakR_, pR);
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
    float inL = heldInPeakL_, inR = heldInPeakR_;
    heldInPeakL_ = heldInPeakR_ = 0.0f;
    in_.drainQueue(0, 1, inL, inR);
    in_.computeSpectrum(0, 1, sampleRate, seconds, visuals.inputSpectrumDb);
    in_.updatePeakMeters(inL, inR, seconds, visuals.inPeakDbLeft, visuals.inPeakDbRight);
    const float outL = outPeakL_.exchange(0.0f, std::memory_order_relaxed);
    const float outR = outPeakR_.exchange(0.0f, std::memory_order_relaxed);
    const float fall = Analyzer::kMeterFallDbPerSecond * seconds;
    outPeakDbL_ = std::max(Analyzer::linearToDb(outL), outPeakDbL_ - fall);
    outPeakDbR_ = std::max(Analyzer::linearToDb(outR), outPeakDbR_ - fall);
    visuals.peakDbLeft = outPeakDbL_;
    visuals.peakDbRight = outPeakDbR_;
    visuals.engine = telemetry_.read();
    visuals.gainReductionDb = visuals.engine.gainReductionDb;
    visuals.latencySamples = latency_.load(std::memory_order_relaxed);
    std::rotate(visuals.envHistory.begin(), visuals.envHistory.begin() + 1, visuals.envHistory.end());
    visuals.envHistory.back() = visuals.engine.envLevel;
}

} // namespace pf
