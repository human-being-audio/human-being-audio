// SPDX-License-Identifier: AGPL-3.0-or-later
// Real-time lock-free telemetry snapshot pushed from Engine to UI for Voronoi cell glows,
// orbiting playhead, live voice tendrils, zoomed grain waveform, spectrum, and meters.
#pragma once

#include "ts/modulation.h"
#include "ts/params.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>

namespace ts {

inline constexpr int kTelemetryMaxGrains = 24;
inline constexpr int kTelemetryMaxVoices = 12;
inline constexpr int kTelemetryWavePts = 128;
inline constexpr int kTelemetrySpecBins = 32;

struct GrainDot {
    int cellIndex = -1;
    int voiceIndex = -1;
    float x = 0.5f;        // cell position X in current map projection
    float y = 0.5f;        // cell position Y in current map projection
    float amp = 0.0f;      // instantaneous windowed amplitude (0..1)
    float pan = 0.0f;      // -1..+1 stereo placement
    float timeNorm = 0.0f; // normalized sample timeline position (0..1) for waveform strip pips
    bool shimmer = false;
};

struct VoiceOrb {
    bool active = false;
    int midiNote = 60;
    float x = 0.5f;       // voice cursor X (includes Orbit + MPE Slide/Bend offset)
    float y = 0.5f;       // voice cursor Y
    float env = 0.0f;     // amp envelope 0..1
    float pitchHz = 0.0f; // played MIDI pitch
};

struct TelemetrySnapshot {
    float peakL = 0.0f;
    float peakR = 0.0f;
    float rmsDb = -100.0f;
    float limiterGrDb = 0.0f;
    float subCorrelation = 1.0f;
    float cpuLoad = 0.0f;

    float cursorX = 0.42f; // primary cursor after modulation
    float cursorY = 0.45f;
    float orbitX = 0.42f; // live orbiting playhead X in [0, 1]
    float orbitY = 0.45f; // live orbiting playhead Y in [0, 1]
    float orbitPhase = 0.0f;
    float effectiveRadius = 0.16f;
    float effectiveCutoffHz = 4800.0f;
    float ampEnvPeak = 0.0f;
    float modEnvPeak = 0.0f;

    int activeVoices = 0;
    int activeGrainCount = 0;
    int activeCellIndex = 0;
    int frozenCell = -1;
    int lastMidiNote = 48;
    bool active = false;
    float sampleRate = 48000.0f;
    int oversampling = 1;
    float activeCellF0Hz = 220.0f;
    float activeCellBright = 0.5f;
    float activeCellTrans = 0.0f;
    std::uint64_t terrainGeneration = 0u;
    bool hasUserSample = false;

    std::array<GrainDot, kTelemetryMaxGrains> grains{};
    std::array<VoiceOrb, kTelemetryMaxVoices> voices{};
    std::array<float, kTelemetryWavePts> grainWave{};
    std::array<float, kTelemetryWavePts> grainWindow{};
    std::array<float, kTelemetrySpecBins> spectrum{};

    ModSends modSends{};
    std::array<float, kModSourceCount> source{};
    std::array<float, kModCount> modPhases{};
    std::array<float, kModCount> modValues{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
    Params modulated{};
};

} // namespace ts
