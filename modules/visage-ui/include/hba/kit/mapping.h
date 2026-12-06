// SPDX-License-Identifier: GPL-3.0-or-later
// Responses: how each route bends its source before the amount. A macro (or any source) can open the
// filter over the first half of its travel and drive the saturator over the second, step through four
// settings, rise and fall again; each destination with its own curve. The response editor shows every
// destination one source moves, as curves over the source's travel on one shared axis, and draws the
// selected one: points snap to sixteenths across and eighths up (Shift is free), double-click adds or
// removes a point, dragging a line between points bends it. Shapes to start from sit beside it, with
// the route's depth.
#pragma once

#include "context.h"

#include <hba/dsp/curve.h>

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace hba::kit {

// The editor, laid over a whole deck page (it leaves the page's eyebrow and title showing).
std::unique_ptr<Panel> makeMappingEditor(Context& context);

// The response editor's title: the source it is showing ("Macro 1 · Tone").
std::string mappingTitle(const Context& context);

// A route's response drawn small (a matrix row's glyph, a list row): straight and faint when it has none.
void drawMapGlyph(visage::Canvas& canvas, const Context& context, const Route& route, bool bipolar, float x, float y,
                  float w, float h, float alpha);

// The response editor names each curve where it ends, on the right. Curves whose ends (heights in `ends`) lie within
// `gap` of each other share one label, at the topmost end, naming them all: the indices of their ends, top first. So
// no label sits beside a curve it does not name.
struct EndLabel {
    float y = 0.0f;
    std::vector<std::size_t> curves;
};
std::vector<EndLabel> endLabels(const std::vector<float>& ends, float gap);

// The names one label carries, as many as fit in `width` and "+N" for the rest: "Morph X, Morph Y +2".
std::string sharedName(const Context& context, const std::vector<std::string>& names, float width, float designSize);

// The shapes a response starts from, for a source of each polarity. "Straight" is the empty map.
struct MapShape {
    std::string name;
    hba::dsp::MapCurve unipolar, bipolar;
};
const std::vector<MapShape>& mapShapes();

} // namespace hba::kit
