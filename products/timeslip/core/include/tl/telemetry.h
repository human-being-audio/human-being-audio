// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tl/modulation.h"
#include "tl/params.h"
#include "tl/timeslip_math.h"
#include "tl/traces.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <type_traits>

namespace tl {

struct PitchTrail {
    struct Point {
        float pitch = 0.0f, body = 0.0f;
    };
    static constexpr std::size_t capacity = 128;
    std::array<Point, capacity> points{};
    std::size_t next = 0, count = 0;

    void push(float pitch, float body) noexcept HBA_NONBLOCKING {
        points[next] = {pitch, body};
        next = (next + 1) % capacity;
        if (count < capacity)
            ++count;
    }
};

struct TelemetrySnapshot {
    PitchTrail trail{};
    TraceRoll traces{};
    float sampleRate = 48000.0f;
    int qualityFactor = 4;
    bool active = false;
    bool slotEngaged = true;
    int activeSlot = 0;
    int queuedSlot = -1;
    float cyclePhase = 0.0f;      // 0..1 live playhead X on the Time/Gate stage
    float readDelayNorm = 0.0f;   // 0..1 live causal delay Y (Left / mono)
    float readDelayNormR = 0.0f;  // 0..1 live causal delay Y (Right, differs with Stereo Slip)
    float platterVelocity = 1.0f; // live playback speed: +1.0 normal, +0.5 half, 0.0 freeze, -1.0 reverse
    float gateGain = 1.0f;        // 0..1 live coupled gate gain
    float airGain = 0.0f;
    float airHz = 8000.0f;
    float transientActivity = 0.0f;
    float quantProgress = 0.0f;
    float cycleQuarters = 4.0f;
    int note = -1;
    bool noteHeld = false;
    float envLevel = 0.0f;
    float inPeakL = 0.0f;
    float inPeakR = 0.0f;
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    float gainReductionDb = 0.0f;
    std::array<float, kBandCount> bandLevel{};
    std::array<float, kWaveBins> waveIn{};
    std::array<float, kWaveBins> waveOut{};
    std::array<float, kWaveBins> tapeHit{};
    bool hitRising = false;
    std::array<float, kParamCount> played{};
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    std::array<float, kModCount> modPhase{};
    std::array<float, kModCount> modValue{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
};
static_assert(std::is_trivially_copyable_v<TelemetrySnapshot>, "TelemetrySnapshot crosses a TelemetryChannel by copy");

} // namespace tl
