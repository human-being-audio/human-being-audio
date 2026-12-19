// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the engine reports to the editor each block: the target it is moving toward, the partials it moved and where
// they are now, the spectra in and out, the echo's level and the modulation as it played.
#pragma once

#include "cn/dsp_law.h"
#include "cn/modulation.h"
#include "cn/modulators.h"
#include "cn/params.h"

#include <array>
#include <cstdint>

namespace cn {

inline constexpr int kSpectrumBins = 96;
// Every tone the engine moves toward (law::kMaxTones), so a Sidechain target is drawn from the whole set it plays.
inline constexpr int kShownTones = law::kMaxTones;
inline constexpr int kShownArcs = 48;
// The frequencies the pictures span, low to high.
inline constexpr float kPictureLowHz = 30.0f;
inline constexpr float kPictureHighHz = 18000.0f;

struct ShownArc {
    float fromHz = 0.0f;   // where the partial is in the input
    float towardHz = 0.0f; // the target tone it is heading for
    float playedHz = 0.0f; // where it plays now (after Glide, Shift, Stretch)
    float level = 0.0f;    // its amplitude, 1 for a full-scale sine on both sides
};

struct ShownTone {
    float hz = 0.0f;
    float weight = 0.0f;
};

struct TelemetrySnapshot {
    float sampleRate = 48000.0f;
    float bpm = 172.0f;
    int fftSize = 2048;
    int latency = 2048;
    bool active = false;

    // The target as it plays: its tones, and for a Notes target its pitch classes.
    std::array<ShownTone, kShownTones> tone{};
    int toneCount = 0;
    bool expressive = false; // the live finger field supplies the tones
    std::uint16_t classes = 0;
    std::uint16_t heldClasses = 0; // the notes MIDI holds (or latched), when they set the target
    int lowestHeld = -1;
    float bendSemitones = 0.0f;

    std::array<ShownArc, kShownArcs> arc{};
    int arcCount = 0;
    float tonalShare = 0.0f; // how much of the input's energy was in partials (0..1)

    // Log-frequency spectra from kPictureLowHz to kPictureHighHz, in dBFS.
    std::array<float, kSpectrumBins> spectrumIn{};
    std::array<float, kSpectrumBins> spectrumOut{};

    float echoLevel = 0.0f; // the echoes' peak this block
    float duckGain = 1.0f;
    float echoSeconds = 0.25f;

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

} // namespace cn
