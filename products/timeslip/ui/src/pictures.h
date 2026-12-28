// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include <hba/kit/graph.h>

namespace tl::ui {

using hba::kit::Axis;
using hba::kit::Graph;

inline constexpr Axis kFrequency{20.0f, 20000.0f, true};
inline constexpr Axis kCycleAxis{0.0f, 1.0f};
inline constexpr Axis kSpeedAxis{-2.0f, 2.0f};
inline constexpr Axis kGateAxis{0.0f, 1.0f};
inline constexpr Axis kFilterDbAxis{-24.0f, 24.0f};
inline constexpr Axis kCrossDbAxis{-36.0f, 6.0f};
inline constexpr Axis kSpectrumDbAxis{-90.0f, 0.0f};
inline constexpr Axis kTransferAxis{-1.0f, 1.0f};

float pictureKey(Context& ctx);

void spliceGraph(Context& ctx, Graph& graph);
void velocityGraph(Context& ctx, Graph& graph);
void crossoverGraph(Context& ctx, Graph& graph);
void gateGraph(Context& ctx, Graph& graph);
void toneGraph(Context& ctx, Graph& graph);
void outputGraph(Context& ctx, Graph& graph);

} // namespace tl::ui
