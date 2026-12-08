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
// The filter's response in dB, drawn over Reach's own range of harmonics so the cutoff sits where Reach
// puts it; room above 0 dB for Drive's +24 dB and a resonant peak.
inline constexpr float kFilterFloorDb = -36.0f;
inline constexpr float kFilterCeilingDb = 30.0f;
// The tract's response in dB re its input, over the formants' range in Hz.
inline constexpr float kTractLowHz = 60.0f;
inline constexpr float kTractHighHz = 8000.0f;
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
    FilterType type = FilterType::clean;
    float reach = 66.7f;     // harmonics
    float resonance = 0.25f; // 0..1
    float drive = 0.0f;      // Filter drive, 0..1
    FilterRouting routing = FilterRouting::serial;
    Filter2Type type2 = Filter2Type::off;
    float cutoff2 = 24.0f;   // Filter 2 harmonics
    float res2 = 0.30f;      // Filter 2 resonance 0..1
    float mix = 0.50f;       // Dual-filter mix / Split crossover
};
// Filter 1 response over Reach's range of harmonics, in dB, held to kFilterFloorDb..kFilterCeilingDb.
GraphCurve<kShapePoints> filterResponse(const FilterSettings& s, const EngineRate& rate);
// Filter 2 standalone response and the exact Dual-Filter composite response (Serial/Parallel/Inter-Fold/Split).
GraphCurve<kShapePoints> filter2ResponseCurve(const FilterSettings& s, const EngineRate& rate);
GraphCurve<kShapePoints> filterCompositeResponse(const FilterSettings& s, const EngineRate& rate);
// In the Pre position, the Clean low-pass at 4 x Reach that bounds the fold.
GraphCurve<kShapePoints> filterBoundResponse(float reach, const EngineRate& rate);
// The cutoff handle: on the curve at the cutoff (held at 0.45 fo), or for the Notch on its wall at 0.9 x the
// cutoff, where the response rises with Resonance (at the cutoff it is the null). Its height is the filter's
// own level there, which the curve shows unless the cutoff is past the host's Nyquist (there the decimator
// takes it, and the handle stays above the floor so that it can still be set).
inline constexpr float kNotchHandleRatio = 0.9f;
float filterHandleHarmonic(const FilterSettings& s, const EngineRate& rate);
float filterHandleDb(const FilterSettings& s, const EngineRate& rate);
float filter2HandleHarmonic(const FilterSettings& s, const EngineRate& rate);
float filter2HandleDb(const FilterSettings& s, const EngineRate& rate);
// Back from the handle: the Reach whose handle sits at `harmonic`, and the Resonance whose curve passes
// through `db` there (0 below the lowest, 1 above the highest; Clean has none).
float filterReachAt(FilterType type, float harmonic);
float filterResonanceFor(const FilterSettings& s, float db, const EngineRate& rate);
float filter2CutoffAt(Filter2Type type, float harmonic);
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
    TractMode mode = TractMode::vowel;
    int vowelA = 0, vowelB = 0;
    float morph = 0.0f, shift = 0.0f, q = 0.5f, amount = 1.0f;
};
// (1 - Tract) + Tract x comp x the formants, in dB, over kTractLowHz..kTractHighHz.
GraphCurve<kShapePoints> formantResponse(const TractSettings& s, const EngineRate& rate);
// The first formant in Hz (as the engine clamps it) and the curve's level there.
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
GraphCurve<kShapePoints> subAtOutputCycle(float warmth, float fitDegrees, float subSplit, const EngineRate& rate);

} // namespace tf::ui
