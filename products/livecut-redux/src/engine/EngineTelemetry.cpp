// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/EngineTelemetry.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace livecut::engine {

int PhraseWaves::binOf(double units, int unitsPerBar) noexcept HBA_NONBLOCKING {
    if (!(units >= 0.0) || unitsPerBar <= 0)
        return -1;
    const auto bin = std::floor(units / static_cast<double>(unitsPerBar) * lc::kWaveBinsPerBar);
    return bin < static_cast<double>(lc::kWaveBins) ? static_cast<int>(bin) : -1;
}

void PhraseWaves::add(const Cutter& cutter, float inLeft, float inRight, float outLeft,
                      float outRight) noexcept HBA_NONBLOCKING {
    if (!cutter.isCutting())
        return;
    if (cutter.phraseNumber() != phrase) {
        clear();
        phrase = cutter.phraseNumber();
    }
    const auto bin = binOf(cutter.renderPhrasePosition(), cutter.activeUnitsPerBar());
    if (bin < 0)
        return;
    const auto at = static_cast<std::size_t>(bin);
    input[at] = std::max(input[at], std::max(std::abs(inLeft), std::abs(inRight)));
    output[at] = std::max(output[at], std::max(std::abs(outLeft), std::abs(outRight)));
}

void PhraseWaves::clear() noexcept HBA_NONBLOCKING {
    for (auto& x : input)
        x = 0.0f;
    for (auto& x : output)
        x = 0.0f;
}

void PhraseWaves::copyTo(lc::Telemetry& telemetry) const noexcept HBA_NONBLOCKING {
    telemetry.inputWave = input;
    telemetry.outputWave = output;
}

void SlicePeaks::clear() noexcept HBA_NONBLOCKING {
    if (cursor.frames > 0) {
        cursor = {};
        peaks = {};
    }
}

void SlicePeaks::add(lc::SliceCursor end, const float* left, const float* right, int frames) noexcept HBA_NONBLOCKING {
    if (end.age < 0 || end.age >= end.frames || frames <= 0) {
        clear();
        return;
    }
    const auto retain = [&](int age, float level) {
        const auto index = static_cast<std::uint64_t>(age) * peaks.size() / static_cast<unsigned>(end.frames);
        auto& bin = peaks[static_cast<std::size_t>(index)];
        if (level > bin.level)
            bin = {age, level};
    };
    const int count = std::min(frames, end.age + 1);
    if (cursor.serial != end.serial || cursor.age != end.age - count) {
        peaks = {};
    } else if (cursor.frames != end.frames) {
        // A tempo edit moves bin boundaries. Reposition measured maxima at
        // their original sample ages without interpolating unobserved peaks.
        const auto heard = peaks;
        peaks = {};
        for (const auto& peak : heard)
            if (peak.level > 0)
                retain(peak.age, peak.level);
    }
    cursor = end;
    for (int i = frames - count; i < frames; ++i) {
        const auto peak = std::abs(left[i]);
        retain(end.age - (frames - 1 - i), right ? std::max(peak, std::abs(right[i])) : peak);
    }
}

void SlicePeaks::copyTo(lc::SliceWave& wave) const noexcept HBA_NONBLOCKING {
    wave.cursor = cursor;
    for (std::size_t i = 0; i < peaks.size(); ++i)
        wave.peaks[i] = peaks[i].level;
}

double modClockOf(const lc::ModConfigs& mods, int mod, const lc::PhraseClock& at) noexcept HBA_NONBLOCKING {
    const auto time = lc::modTime(mods, mod);
    switch (time.mode) {
    case hba::dsp::LaneMode::freeRun:
        return at.freeSec;
    case hba::dsp::LaneMode::freeRetrig:
        return at.phraseSec;
    case hba::dsp::LaneMode::retrig:
    case hba::dsp::LaneMode::oneShot:
        return at.phrasePpq;
    case hba::dsp::LaneMode::sync:
        break;
    }
    return at.hostPpq;
}

void fillTelemetry(lc::Telemetry& t, const Cutter& cutter, const ModulationRuntime& runtime,
                   const HostFacts& facts) noexcept HBA_NONBLOCKING {
    t.playing = facts.playing;
    t.cutting = cutter.isCutting();
    t.engaged = facts.engaged;
    if (!facts.playing)
        t.status = lc::CutStatus::waiting;
    else if (!cutter.isTimingSupported())
        t.status = lc::CutStatus::barTooLong;
    else if (facts.streamError || cutter.error() != Cutter::Error::none)
        t.status = lc::CutStatus::error;
    else if (facts.released)
        t.status = lc::CutStatus::released;
    else
        t.status = t.cutting ? lc::CutStatus::cutting : lc::CutStatus::starting;
    t.gateGain = facts.gateGain;
    t.hostPpq = facts.hostPpq;
    t.bpm = facts.bpm;
    t.beatsPerBar = facts.beatsPerBar;
    t.sampleRate = facts.sampleRate;
    t.latency = facts.latency;

    t.breakTiming = cutter.breakTiming();
    cutter.reportPhrase(t.phrase);
    if (runtime.hasPhrase() && runtime.phrase().bar == t.phrase.bar) {
        t.phrase.startPpq = runtime.phrase().startPpq;
        t.phrase.bpm = runtime.phrase().bpm;
        t.phrase.freeSec = runtime.phrase().freeSec;
    }
    const auto carry = cutter.phraseCarry();
    t.phrase.fractureOrdinal = carry.fractureOrdinal;
    t.phrase.tapeSpinUp = carry.tapeSpinUp ? 1 : 0;
    t.phrase.loopHeard = carry.loopHeard ? 1 : 0;
    t.position = cutter.isCutting() ? cutter.logicalPositionInPhrase() : 0.0;

    t.inPeakL = facts.inPeakL;
    t.inPeakR = facts.inPeakR;
    t.outPeakL = facts.outPeakL;
    t.outPeakR = facts.outPeakR;
    t.limiterGr = facts.limiterGr;

    const auto& sources = runtime.sources();
    for (std::size_t i = 0; i < sources.size(); ++i)
        t.sources[i] = static_cast<float>(sources[i]);
    t.sends = runtime.sends();
    const auto played = runtime.played();
    for (std::size_t i = 0; i < lc::kParamCount; ++i)
        t.played[i] = played.values[i];
    t.mods = runtime.mods();
    const auto& clock = runtime.clock();
    for (int m = 0; m < lc::kModCount; ++m) {
        const auto i = static_cast<std::size_t>(m);
        t.modClock[i] = modClockOf(t.mods, m, clock);
        t.modSend[i] = static_cast<float>(sources[static_cast<std::size_t>(lc::modulatorSource(m))]);
        t.modPhase[i] = static_cast<float>(lc::modPhase(t.mods, m, clock));
    }
}

} // namespace livecut::engine
