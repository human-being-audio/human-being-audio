// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Analysis.h"

#include <algorithm>

namespace pf {

Analysis::Analysis() { envHistory_.fill(0.0f); }

void Analysis::push(const float* preInMono, const float* leftOut, const float* rightOut, int numSamples) noexcept {
    core_.pushChannels({leftOut, rightOut, preInMono}, numSamples, preIn, left, right);
}

void Analysis::setStatus(const Status& status) noexcept { status_.publish(status); }

void Analysis::snapshotInput(std::vector<float>& destination, double& outSampleRate) {
    float dummyL = 0.0f, dummyR = 0.0f;
    core_.drainQueue(left, right, dummyL, dummyR);
    outSampleRate = sampleRate_.load(std::memory_order_relaxed);
    destination.resize(static_cast<std::size_t>(kHistorySize));
    for (int i = 0; i < kHistorySize; ++i)
        destination[static_cast<std::size_t>(i)] = core_.history(preIn, kHistorySize - 1 - i);
}

void Analysis::update(ui::Visuals& visuals, float seconds) {
    float peakLeft = 0.0f, peakRight = 0.0f;
    core_.drainQueue(left, right, peakLeft, peakRight);

    const double sampleRate = sampleRate_.load(std::memory_order_relaxed);
    core_.computeStereo(left, right, visuals.gonioLeft, visuals.gonioRight, visuals.correlation);
    core_.computeSpectrum(left, right, sampleRate, seconds, visuals.spectrumDb);
    core_.updatePeakMeters(peakLeft, peakRight, seconds, visuals.peakDbLeft, visuals.peakDbRight);

    const Status status = status_.read();
    visuals.sampleRate = sampleRate;
    visuals.osFactor = status.osFactor;
    visuals.gainReductionDb = status.gainReductionDb;
    visuals.ppq = status.ppq;
    visuals.notePpq = status.notePpq;
    visuals.freeSec = status.freeSec;
    visuals.noteSec = status.noteSec;
    visuals.lanePhase = status.lanePhase;
    visuals.laneValue = status.laneValue;

    const auto& eff = status.effective;
    visuals.effMorphX = eff.morphX;
    visuals.effMorphY = eff.morphY;
    visuals.effMorphZ = eff.morphZ;
    visuals.effFreq = eff.freq;
    visuals.effRes = eff.res;
    visuals.effDrive = eff.drive;
    visuals.effTransform = eff.transform;
    visuals.effSpread = eff.spread;
    visuals.effFmAmount = eff.fmAmount;
    visuals.envLevel = eff.envLevel;
    visuals.midiShiftSt = eff.midiShiftSt;
    visuals.activeNote = eff.activeNote;

    // Shift scrolling envelope history left by one frame.
    std::rotate(envHistory_.begin(), envHistory_.begin() + 1, envHistory_.end());
    envHistory_.back() = visuals.envLevel;
    visuals.envHistory = envHistory_;
}

} // namespace pf
