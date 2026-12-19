// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "rm/modulation.h"
#include "rm/modulators.h"
#include "rm/params.h"

#include <array>

namespace rm {

// What is on the tape, as the peak written in each bin, from the write head back past the longest head.
inline constexpr int kTapeHistoryBins = 360;
inline constexpr double kTapeHistoryBinMs = 12.0;

struct TelemetrySnapshot {
    float sampleRate = 48000.0f;
    float bpm = 172.0f;
    bool active = false;
    int note = 60;
    bool noteHeld = false;

    float envLevel = 0.0f;
    float duckGain = 1.0f;
    float tapeFluxH = 0.0f;    // live magnetic field H (normalized)
    float tapeFluxM = 0.0f;    // live magnetization M / Ms
    float tapeSatLevel = 0.0f; // VU-smoothed saturation knee readout [0..1]
    float motorSpeed = 1.0f;   // capstan motor speed [0..1] (1 = running, 0 = braked)
    float capstanDrift = 0.0f; // instantaneous wow+flutter pitch bend
    float tankGain = 1.0f;     // PassiveEnergyTank loop gain
    std::array<float, kHeadCount> headLevel{};
    std::array<float, kHeadCount> headMs{}; // each head's time now, as the motor plays it (ms)
    float tapeMs = 250.0f;                  // the base echo time now: Tap Time as the motor plays it (ms)
    float tapePitch = 0.0f;                 // the echoes' pitch from the motor's motion now (semitones)
    float reverseMix = 0.0f;                // how far the heads read backwards [0..1]
    float springLevel = 0.0f;               // the spring's return, peak per block
    std::array<float, kTapeHistoryBins> tapeHistory{};
    int tapeHistoryHead = 0; // the bin written next; the newest is the one before it

    float inPeakL = 0.0f;
    float inPeakR = 0.0f;
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    float gainReductionDb = 0.0f;

    std::array<float, kParamCount> played{};
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<float, kModCount> modPhase{};
    std::array<float, kModCount> modValue{};
    std::array<double, kModCount> modClock{};
};

} // namespace rm
