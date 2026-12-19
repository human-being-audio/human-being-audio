// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Pictures shared by the stage and the deck.
#pragma once

#include "panels.h"

#include <hba/kit/graph.h>

namespace tg::ui {

// The Spiral's bell over log frequency: the bell the partials pass under, the partials where they are (as dots
// on it, the chord's other voices beside), the sub-anchor floor; a handle on its peak for Bell Center and one
// on its shoulder for Bell Width, each storing the value that puts the bell where the pointer is.
void bellGraph(Context& ctx, hba::kit::Graph& graph, bool compact);

// The frequency axis the Spiral spans for its ratio: from the lowest floor to the top of the seventh step.
hba::kit::Axis spiralAxis(double ratioSemi);

} // namespace tg::ui
