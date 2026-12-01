#include "Analysis.h"

#include <algorithm>
#include <cmath>

namespace tf {

void Analysis::push(const float* masterIn, const float* subIn, const float* growlIn, const float* leftIn,
                    const float* rightIn, int numSamples) noexcept {
    core_.pushChannels({masterIn, subIn, growlIn, leftIn, rightIn}, numSamples);
}

void Analysis::setStatus(const Status& status) noexcept { status_.publish(status); }

// Two periods of the master sine, starting at its most recent rising zero
// crossing that still leaves two full periods of history after it.
void Analysis::updateScope(ui::Visuals& visuals, double sampleRate, float hz) const {
    const double period = hz > 10.0f ? sampleRate / static_cast<double>(hz) : 0.0;
    const double span = 2.0 * period;
    if (period <= 0.0 || span + period + 2.0 >= kHistorySize) {
        visuals.scopeMaster.fill(0.0f);
        visuals.scopeSub.fill(0.0f);
        visuals.scopeGrowl.fill(0.0f);
        visuals.scopeOut.fill(0.0f);
        return;
    }

    const int latestStart = static_cast<int>(std::ceil(span)) + 1;
    double startAgo = latestStart;
    for (int ago = latestStart; ago < latestStart + static_cast<int>(period) + 1; ++ago) {
        const float before = core_.history(master, ago);
        const float after = core_.history(master, ago - 1);
        if (before <= 0.0f && after > 0.0f) {
            startAgo = static_cast<double>(ago) - static_cast<double>(before / (before - after));
            break;
        }
    }

    const auto read = [&](Channel channel, double ago) {
        const int whole = static_cast<int>(std::floor(ago));
        const auto fraction = static_cast<float>(ago - whole);
        return core_.history(channel, whole) * (1.0f - fraction) + core_.history(channel, whole + 1) * fraction;
    };
    for (int i = 0; i < ui::Visuals::kScopePoints; ++i) {
        const double ago = std::max(0.0, startAgo - span * i / ui::Visuals::kScopePoints);
        const auto index = static_cast<std::size_t>(i);
        visuals.scopeMaster[index] = read(master, ago);
        visuals.scopeSub[index] = read(sub, ago);
        visuals.scopeGrowl[index] = read(growl, ago);
        visuals.scopeOut[index] = 0.5f * (read(left, ago) + read(right, ago));
    }
}

void Analysis::update(ui::Visuals& visuals, float seconds) {
    float peakLeft = 0.0f, peakRight = 0.0f;
    core_.drainQueue(left, right, peakLeft, peakRight);

    const double sampleRate = sampleRate_.load(std::memory_order_relaxed);
    const Status status = status_.read();
    const float hz = status.hz;

    updateScope(visuals, sampleRate, hz);
    core_.computeStereo(left, right, visuals.gonioLeft, visuals.gonioRight, visuals.correlation);
    core_.computeSpectrum(left, right, sampleRate, seconds, visuals.spectrumDb);
    core_.updatePeakMeters(peakLeft, peakRight, seconds, visuals.peakDbLeft, visuals.peakDbRight);

    visuals.gainReductionDb = status.gainReductionDb;
    visuals.growlClipDb = status.growlClipDb;
    visuals.squashMakeupDb = status.squashMakeupDb;
    visuals.bpm = status.bpm;
    visuals.oversampling = status.oversampling;
    visuals.sampleRate = sampleRate;
    visuals.hz = hz;
    visuals.note = status.note;
    visuals.gate = status.gate;
    if (status.live)
        visuals.mod = status.modulation; // before the engine has run, the model fills it from the knobs
}

} // namespace tf
