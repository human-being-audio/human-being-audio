// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Enhanced GPU generative canvas for Subprint 2.0's five XY performance worlds.
#pragma once

#include "ln/engine.h"
#include "ln/ui/model.h"

#include <visage/graphics.h>

#include <array>

namespace ln::ui {

struct StrataMotion {
    float x = 0.5f;
    float y = 0.5f;
    float phase = 0.0f;
    float rms = 0.0f;
    float subPeak = 0.0f;
    float filt1Hz = 960.0f;
    float filt1Res = 0.32f;
    float filt2Hz = 1750.0f;
    float filt2Res = 0.50f;
    float drive = 0.36f;
    float tone = 0.44f;
    float genMix = 0.0f;
    float disperse = 0.26f;
    float density = 0.40f;
    float width = 0.72f;
    float subWarmth = 0.32f;
    float subSplit = 105.0f;
    float subPhase = 0.0f;
    float playheadNorm = 0.0f;
    float loopStart = 0.0f;
    float loopEnd = 1.0f;
    int generation = 0;
    bool hasPrint = false;
    bool sounding = false;
    bool isFreeze = false;
    int activeGrainCount = 0;
    std::array<TelemetrySnapshot::GrainVisual, TelemetrySnapshot::kMaxVisualGrains> grains{};
    Filt1Mode filt1Mode = Filt1Mode::lp24;
    Filt2Mode filt2Mode = Filt2Mode::dualNotch;
    double osRate = 192000.0;
    std::array<float, Visuals::kScopePoints> scope{};
    std::array<float, Visuals::kSpectrumBands> spectrumDb{};
    std::array<float, 7> voicePhases{};
    std::array<float, PrintBuffer::kWaveformPoints> printPeaks{};
};

void drawStrataArt(visage::Canvas& canvas, int program, float x, float y, float w, float h, const StrataMotion& m,
                   float scale, float alpha = 1.0f);

} // namespace ln::ui
