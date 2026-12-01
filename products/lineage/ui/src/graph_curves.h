// SPDX-License-Identifier: AGPL-3.0-or-later
// Curve evaluation helpers turning exact ln::law DSP responses into plot arrays
// for Lineage's Stage mini-curves and interactive Deck Graphs.
#pragma once

#include "ln/dsp_law.h"
#include "ln/params.h"

#include <array>
#include <cstddef>

namespace ln::ui {

inline constexpr std::size_t kCurvePoints = 192;
inline constexpr float kFreqMinHz = 20.0f;
inline constexpr float kFreqMaxHz = 20000.0f;
inline constexpr float kFilterFloorDb = -30.0f;
inline constexpr float kFilterCeilingDb = 24.0f;

std::array<float, kCurvePoints> coreWaveCurve(CoreMode mode, float tone01, float phaseOffset = 0.0f);
std::array<float, kCurvePoints> filt1DbCurve(Filt1Mode mode, float cutoffHz, float res01, float tone01, double osRate);
std::array<float, kCurvePoints> filt2DbCurve(Filt2Mode mode, float cutoffHz, float res01, float width01, bool right,
                                             double osRate);
std::array<float, kCurvePoints> shaperTransferCurve(DriveType dt, float drive01, float asym);
std::array<float, kCurvePoints> lr4LowpassDbCurve(float splitHz, double sampleRate);
std::array<float, kCurvePoints> lr4HighpassDbCurve(float splitHz, double sampleRate);
std::array<float, kCurvePoints> dispersePhaseNormCurve(float filt1Hz, float disperse01, float width01, bool right,
                                                       double sampleRate);
std::array<float, kCurvePoints> subWaveCurve(float subLevel, float subWarmth, float subPhaseDeg);

} // namespace ln::ui
