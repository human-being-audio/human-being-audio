// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "rm/modulation.h"
#include "rm/modulators.h"
#include "rm/params.h"

#include <array>

namespace rm {

struct TelemetrySnapshot {
    float sampleRate = 48000.0f;
    float bpm = 172.0f;
    bool active = false;
    int note = 60;
    bool noteHeld = false;

    float envLevel = 0.0f;
    float duckGain = 1.0f;
    float sendGate = 1.0f;
    float tapeFluxH = 0.0f;    // live magnetic field H (normalized)
    float tapeFluxM = 0.0f;    // live magnetization M / Ms
    float tapeSatLevel = 0.0f; // VU-smoothed saturation knee readout [0..1]
    float motorSpeed = 1.0f;   // capstan motor speed [0..1] (1 = running, 0 = braked)
    float capstanDrift = 0.0f; // instantaneous wow+flutter pitch bend
    float tankGain = 1.0f;     // PassiveEnergyTank loop gain
    std::array<float, kHeadCount> headLevel{};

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
