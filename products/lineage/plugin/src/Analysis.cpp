// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Analysis.h"

namespace ln {

void Analysis::push(const float* leftIn, const float* rightIn, int numSamples) noexcept {
    core_.pushChannels({leftIn, rightIn}, numSamples);
}

void Analysis::setTelemetry(const TelemetrySnapshot& tel) noexcept {
    telemetry_.publish(tel);
    live_.store(true, std::memory_order_release);
}

void Analysis::update(ui::Visuals& visuals, float seconds) {
    float peakLeft = 0.0f, peakRight = 0.0f;
    core_.drainQueue(left, right, peakLeft, peakRight);

    const double sr = sampleRate_.load(std::memory_order_relaxed);
    core_.computeStereo(left, right, visuals.gonioLeft, visuals.gonioRight, visuals.correlation);
    core_.computeSpectrum(left, right, sr, seconds, visuals.spectrumDb);
    core_.updatePeakMeters(peakLeft, peakRight, seconds, visuals.peakDbLeft, visuals.peakDbRight);

    const TelemetrySnapshot t = telemetry_.read();
    visuals.scope = t.scope;
    visuals.subScope = t.subScope;
    visuals.voicePhases = t.voicePhases;
    visuals.rms = t.rms;
    visuals.subPeak = t.subPeak;
    visuals.gainReductionDb = t.gainReductionDb;
    visuals.note = t.sounding ? t.activeNote : -1;
    visuals.hz = t.currentHz;
    visuals.activeVoices = t.activeVoices;
    visuals.gate = t.sounding;
    visuals.padActive = t.padActive;
    visuals.bpm = t.bpm;
    visuals.sampleRate = sr;
    visuals.oversampling = t.oversampling;
    visuals.hasPrint = t.hasPrint;
    visuals.generation = t.generation;
    visuals.printRootMidi = t.printRootMidi;
    visuals.loopStartNorm = t.loopStartNorm;
    visuals.loopEndNorm = t.loopEndNorm;
    visuals.playheadNorm = t.playheadNorm;
    if (live_.load(std::memory_order_acquire))
        visuals.mod = t.mod;
}

} // namespace ln
