// SPDX-License-Identifier: AGPL-3.0-or-later
// What each module does, drawn from the same formulas the engine runs: the deck pages' displays and the
// stations' small pictures read these.
#pragma once

#include "tf/params.h"

#include <array>
#include <cstddef>

namespace tf::ui {

template <std::size_t N> using GraphCurve = std::array<float, N>;

inline constexpr std::size_t kSparkPoints = 192; // enough for PD's 16th harmonic and a 5 % pulse
inline constexpr std::size_t kShapePoints = 160;
inline constexpr float kSculptTop = 64.0f;
inline constexpr float kSculptRangeDb = 30.0f;
inline constexpr std::size_t kSculptPoints = 768;
// The filter's response in dB, drawn over Reach's own range of harmonics so the
// cutoff sits where Reach's normalised value puts it.
inline constexpr float kFilterFloorDb = -36.0f;
inline constexpr float kFilterCeilingDb = 18.0f;

float harmonicPosition(float harmonic);
GraphCurve<kShapePoints> subPeriod(float subWarmth);
// One cycle of a reese voice: its model bent by Shape, phase-modulated by the master.
GraphCurve<kSparkPoints> voicePeriod(VoiceModel model, float ratio, float phaseDegrees, float pmIndex, float shape);
GraphCurve<kShapePoints> filterResponse(FilterType type, float reach, float resonance);
GraphCurve<kShapePoints> formantResponse(int vowelA, int vowelB, float morph, float shiftSt, float qAmt);
GraphCurve<kShapePoints> foldTransfer(FoldType type, float drive, float asym, float extent);
// The engine's crossovers, as gains (0..1). The side is high-passed twice at the crossover (before and
// after the growl clipper): a Linkwitz-Riley 4 squared. The growl is high-passed at the split (Linkwitz-
// Riley 4) and again by two Butterworth 4s at 1.1 x the split after the clipper; the sub is the split's
// low-pass. `h` and `split` are in harmonics of the note.
float sideGainAt(float hz, float xover);
float growlGainAt(float h, float split);
float subGainAt(float h, float split);
// The split in harmonics of the note as the engine plays it: kept within 30..400 Hz (f0 0: as set).
float splitHarmonic(float split, float f0);
GraphCurve<kSculptPoints> sculptResponse(float sculpt, int count, float spread, float depth, float resonance,
                                         SculptMode mode);

} // namespace tf::ui
