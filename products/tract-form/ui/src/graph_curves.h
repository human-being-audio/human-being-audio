// SPDX-License-Identifier: AGPL-3.0-or-later
// What each module does, drawn from the laws the engine runs (core's tf/*_law.h, held to the engine by
// tests/engine/PictureTruthTests.cpp): the deck pages' displays and the stations' small pictures read these.
// The filters, the bank and the tract are their small-signal responses (every saturator at its unit slope),
// at the rate the engine runs them, for the note it is playing.
#pragma once

#include "tf/params.h"

#include <array>
#include <cstddef>

namespace tf::ui {

template <std::size_t N> using GraphCurve = std::array<float, N>;

inline constexpr std::size_t kSparkPoints = 192; // enough for PD's 16th harmonic and a 5 % pulse
inline constexpr std::size_t kShapePoints = 160;
inline constexpr std::size_t kSculptPoints = 768;
inline constexpr float kSculptTop = 64.0f;
inline constexpr float kSculptRangeDb = 30.0f;
// The filter's response in dB, drawn over Cutoff's own Hz range (28 Hz..18 kHz); room above 0 dB for
// Drive's +24 dB and a resonant peak.
inline constexpr float kFilterFloorDb = -36.0f;
inline constexpr float kFilterCeilingDb = 30.0f;
// The vocal tract's response in dB re its input, from deep sub (40 Hz) through singing formants (10 kHz).
inline constexpr float kTractLowHz = 40.0f;
inline constexpr float kTractHighHz = 10000.0f;
inline constexpr float kTractFloorDb = -36.0f;
inline constexpr float kTractCeilingDb = 24.0f;
// The note the pictures assume before any has played: F1.
inline constexpr float kPictureF0 = 43.6535f;

// Where the engine runs and the note it is tracking.
struct EngineRate {
    double f0 = kPictureF0;      // Hz
    double sampleRate = 48000.0; // the host's
    int factor = 4;              // Quality's
    double os() const { return sampleRate * static_cast<double>(factor); }
};
// From what the model reports (f0 0 before any note: F1).
EngineRate engineRate(float hz, double sampleRate, int factor);

// One cycle of a reese voice: its model bent by Shape, phase-modulated by the master.
GraphCurve<kSparkPoints> voicePeriod(VoiceModel model, float ratio, float phaseDegrees, float pmIndex, float shape);

struct FilterSettings {
    FilterType type = FilterType::ladder;
    float cutoff = 680.0f;   // Hz (base at C2)
    float keytrack = 0.40f;  // 0..1
    float resonance = 0.24f; // 0..1
    float drive = 0.18f;     // Filter drive, 0..1
    FilterRouting routing = FilterRouting::serial;
    Filter2Type type2 = Filter2Type::off;
    float cutoff2 = 2400.0f; // Filter 2 Hz
    float res2 = 0.25f;      // Filter 2 resonance 0..1
    float mix = 0.50f;       // Dual-filter mix / Split crossover
};
// Filter 1 response over Cutoff's Hz range, in dB, held to kFilterFloorDb..kFilterCeilingDb.
GraphCurve<kShapePoints> filterResponse(const FilterSettings& s, const EngineRate& rate);
// Filter 2 standalone response and the exact Dual-Filter composite response (Serial/Parallel/Inter-Fold/Split).
GraphCurve<kShapePoints> filter2ResponseCurve(const FilterSettings& s, const EngineRate& rate);
GraphCurve<kShapePoints> filterCompositeResponse(const FilterSettings& s, const EngineRate& rate);
// In the Pre position, the Clean low-pass two octaves above Cutoff that bounds the fold.
GraphCurve<kShapePoints> filterBoundResponse(float cutoffHz, float keytrack, const EngineRate& rate);
// The cutoff handle in Hz on the curve (for Notch: on its wall at 0.9 x cutoff).
inline constexpr float kNotchHandleRatio = 0.9f;
float filterHandleHz(const FilterSettings& s, const EngineRate& rate);
float filterHandleDb(const FilterSettings& s, const EngineRate& rate);
float filter2HandleHz(const FilterSettings& s, const EngineRate& rate);
float filter2HandleDb(const FilterSettings& s, const EngineRate& rate);
// Back from the handle: the base Cutoff (Hz) whose handle sits at `hz`, and the Resonance whose curve passes
// through `db` there.
float filterCutoffAt(FilterType type, float hz, float keytrack, const EngineRate& rate);
float filterResonanceFor(const FilterSettings& s, float db, const EngineRate& rate);
float filter2CutoffAt(Filter2Type type, float hz, float keytrack, const EngineRate& rate);
float filter2ResonanceFor(const FilterSettings& s, float db, const EngineRate& rate);

struct SculptSettings {
    SculptMode mode = SculptMode::bell;
    float first = 6.0f; // Sculpt, harmonics
    int count = 3;
    float spread = 2.0f;
    float depth = 0.0f;
    float resonance = 0.5f;
    float width = 0.0f;
};
// The bank's response over harmonics 1..kSculptTop, in dB, held to +-kSculptRangeDb. Channel A: Phaser,
// Comb and Disperse move channel B's centres the other way by the same 2^(0.035 Width).
GraphCurve<kSculptPoints> sculptResponse(const SculptSettings& s, const EngineRate& rate);
// Group delay in milliseconds for Disperse mode (clamped to 0..kDisperseTopMs for graphing).
inline constexpr float kDisperseTopMs = 45.0f;
GraphCurve<kSculptPoints> sculptDisperseMs(const SculptSettings& s, const EngineRate& rate);
float sculptHandleDisperseMs(const SculptSettings& s, const EngineRate& rate);
// Cytomic Butterworth high-shelf Air response in dB over harmonics 1..kSculptTop.
GraphCurve<kSculptPoints> sculptAirResponse(float air, const EngineRate& rate);
// The band handle: channel A's first band (Comb: its pitch, kept within 25 Hz..0.40 fo), on the curve.
float sculptHandleHarmonic(const SculptSettings& s, const EngineRate& rate);
float sculptHandleDb(const SculptSettings& s, const EngineRate& rate);
// Back from the handle: the Sculpt whose first band sits at `harmonic`, and (Bell) the Depth whose curve
// passes through `db` at the first band.
float sculptFirstAt(const SculptSettings& s, float harmonic);
float sculptDepthFor(const SculptSettings& s, float db, const EngineRate& rate);

struct TractSettings {
    VocalTractMode mode = VocalTractMode::tube;
    int vowelA = 5, vowelB = 2;
    float x = 0.32f, y = 0.48f, shift = -2.0f, q = 0.45f, amount = 0.42f;
};
// Exact small-signal response of the active VocalTractMode (Tube / Formant / Cavity), in dB, over
// kTractLowHz..kTractHighHz.
GraphCurve<kShapePoints> formantResponse(const TractSettings& s, const EngineRate& rate);
// Primary singing formant peak frequency (Hz) and curve level (dB) for the Size/Focus handle.
float formantF1Hz(const TractSettings& s, const EngineRate& rate);
float formantF1Db(const TractSettings& s, const EngineRate& rate);

GraphCurve<kShapePoints> foldTransfer(FoldType type, float drive, float asym, float extent);
// One cycle of a unit sine at f0 through the fold, mixed in at Warp, after the fold's DC blocker.
GraphCurve<kSparkPoints> foldOnSine(FoldType type, float drive, float asym, float warp, const EngineRate& rate);

// The engine's crossovers, as gains (0..1). The side is high-passed twice at the crossover (before and
// after the growl clipper): a Linkwitz-Riley 4 squared. The growl is high-passed at the split (Linkwitz-
// Riley 4) and again by two Butterworth 4s at 1.1 x the split after the clipper; the sub is the split's
// low-pass. `h` and `split` are in harmonics of the note.
float sideGainAt(float hz, float xover);
float growlGainAt(float h, float split);
float subGainAt(float h, float split);
// The split in harmonics of the note as the engine plays it: kept within 30..400 Hz (f0 0: as set).
float splitHarmonic(float split, float f0);
// One cycle of the sub as the output plays it against the master's cycle (x from 0 to 1): Warmth's 2nd and
// 3rd harmonics through the sub's LR4 low-pass at the split, run ahead by Fit. The oscillator at unit level.
GraphCurve<kShapePoints> subAtOutputCycle(float warmth, float fitDegrees, float subSplit, const EngineRate& rate,
                                          float subFuse = 1.0f, bool downOct = false);

} // namespace tf::ui
