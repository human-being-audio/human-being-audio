// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The pictures the stage and the deck share: the scene's eight controls as faders, the sound as the ear hears it, and
// the last few seconds of either as lanes.
#pragma once

#include "theme.h"

#include <hba/kit/graph.h>

namespace st::ui {

inline constexpr hba::kit::Axis kFrequency{kSpectrumLowHz, kSpectrumHighHz, true};

// Eight faders: each handle is a control as set, its dot where it plays.
void knobsGraph(Context& ctx, hba::kit::Graph& graph);
// The spectrum in its three parts, the splits between them to drag, each part's level, the attacks and the pitch.
void soundGraph(Context& ctx, hba::kit::Graph& graph);

enum class Lanes { knobs, heard };
void lanesGraph(Context& ctx, hba::kit::Graph& graph, Lanes lanes);

} // namespace st::ui
