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
    const bool live = live_.load(std::memory_order_acquire);
    const TelemetrySnapshot t = telemetry_.read();

    core_.updatePeakMeters(peakLeft, peakRight, seconds, visuals.peakDbLeft, visuals.peakDbRight);
    const bool hasAudio = peakLeft > 1.0e-5f || peakRight > 1.0e-5f || t.sounding || visuals.peakDbLeft > -99.9f ||
                          visuals.peakDbRight > -99.9f;
    if (!live || !hasAudio) {
        silentSeconds_ += seconds;
    } else {
        silentSeconds_ = 0.0f;
        spectrumIdle_ = false;
    }

    if (live && !spectrumIdle_) {
        core_.computeStereo(left, right, visuals.gonioLeft, visuals.gonioRight, visuals.correlation);
        core_.computeSpectrum(left, right, sr, seconds, visuals.spectrumDb);
        if (!hasAudio && silentSeconds_ > 3.5f) {
            visuals.gonioLeft.fill(0.0f);
            visuals.gonioRight.fill(0.0f);
            visuals.correlation = 0.0f;
            visuals.spectrumDb.fill(-100.0f);
            spectrumIdle_ = true;
        }
    }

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
    visuals.activeGrainCount = t.activeGrainCount;
    visuals.grains = t.grains;
    if (live)
        visuals.mod = t.mod;
}

} // namespace ln
