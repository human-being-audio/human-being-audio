// SPDX-License-Identifier: GPL-3.0-or-later
// Modulation pages: the drawn curve (points snap to sixteenths across and to `valueSteps` levels up
// and down, both grids drawn), the shape shelf (factory moves and the player's own), and the matrix
// (every slot as source, destination and a bipolar amount, with a live dot while it sounds).
#pragma once

#include "context.h"

#include <hba/dsp/curve.h>

#include <memory>
#include <vector>

namespace hba::kit {

std::unique_ptr<Panel> makeCurveEditor(Context& context, int curve, int valueSteps = 8);
std::unique_ptr<Panel> makeMatrixEditor(Context& context);
std::unique_ptr<Panel> makeShapeShelf(Context& context, int curve);

// The factory shelf: the moves a bass or a pad reaches for (pumps, wobs, ducks, gates, ramps, stutters).
const std::vector<Shape>& factoryShapes();

} // namespace hba::kit
