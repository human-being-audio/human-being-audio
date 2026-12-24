// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include <hba/kit/graph.h>

namespace sk::ui {

using hba::kit::Axis;
using hba::kit::Graph;

inline constexpr Axis kFrequency{20.0f, 20000.0f, true};
inline constexpr Axis kBarTime{0.0f, 1.0f};
inline constexpr Axis kWarpAxis{-1.0f, 1.0f};
inline constexpr Axis kPhaseAxis{-1.0f, 2.0f};
inline constexpr Axis kDbAxis{-90.0f, 0.0f};

// Shared invalidation key for stage displays, mini-previews, and deck graphs.
TransformSettings fieldSettings(Context& ctx);
float phaseFactor(Model& model);
float phaseExample(float u, float scale, float center);
float toneGainDb(float hz, float pivot, float tilt, double sampleRate);
float pictureKey(const Context& ctx);

// Shared wavelet curve used by the Stage Phase card, Station mini-preview, and Phase deck graph.
void drawWavelet(visage::Canvas& canvas, float x, float y, float w, float h, float phaseScale, float center,
                 unsigned colour, float lineWidth, float glowAlpha);

// Canonical hba::kit::Graph configurations (axes, GPU Traces, HeatMap spectrogram, handles, and hover describe).
void warpFieldGraph(Context& ctx, Graph& graph, bool compact);
void warpCurveGraph(Context& ctx, Graph& graph);
void phaseScaleGraph(Context& ctx, Graph& graph);
void bounceGraph(Context& ctx, Graph& graph);
void spaceGraph(Context& ctx, Graph& graph);
void outputGraph(Context& ctx, Graph& graph);

} // namespace sk::ui
