// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include <hba/kit/graph.h>

namespace wk::ui {

using hba::kit::Axis;
using hba::kit::Graph;

inline constexpr Axis kFrequency{20.0f, 20000.0f, true};
inline constexpr Axis kUnitAxis{0.0f, 1.0f};
inline constexpr Axis kMachAxis{0.0f, 3.0f};
inline constexpr Axis kDbAxis{-90.0f, 0.0f};

// Shared LR4 Sub Pivot + 1 kHz Tilt response law matching WetTone DSP (verified by UiTests).
float toneGainDb(float hz, float pivot, float tilt, double sampleRate);

// Shared invalidation key for stage wavefield, mini-previews, and deck graphs.
float pictureKey(const Context& ctx);

// Canonical hba::kit::Graph configurations (live 2D GPU wavefield, physics curves, geometry, and tone).
void wavefieldStageGraph(Context& ctx, Graph& graph, bool compact);
void surfacePhysicsGraph(Context& ctx, Graph& graph);
void kineticMachGraph(Context& ctx, Graph& graph);
void clampGeometryGraph(Context& ctx, Graph& graph);
void pickupsToneGraph(Context& ctx, Graph& graph);
void outputGraph(Context& ctx, Graph& graph);

} // namespace wk::ui
