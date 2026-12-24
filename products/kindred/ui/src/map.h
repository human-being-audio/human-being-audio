// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The map: every sound a dot in its family's colour where the model placed it, the ones the search and filters hide
// as faint ghosts. The pinned sound sits in its ring with lines to its kin, the kit's sounds carry their pads'
// numbers, the one playing pulses. Hover a dot for its card; click it to pin and hear it (with a pad's page open, to
// put it on that pad); drag it onto a pad, or out of the window to hand the file to the host; right-click for the
// rest. The wheel zooms about the pointer, a drag on empty ground pans, a double-click there shows the whole map.
// Arrow keys step to the nearest sound that way and play it; Return puts the pinned sound on the pad.
//
// Beside it the families' legend: each family's dot, name and how many the search lets through; a click hides or
// shows it, Alt-click shows it alone, and the star row shows only the starred.
#pragma once

#include "panels.h"

#include <functional>
#include <memory>

namespace kd::ui {

// Where the map hands a carried sound: the pad under a window point (-1: none) and what a release there does.
struct MapHooks {
    std::function<int(visage::Point window)> padAt;
    std::function<void(int pad, SoundId sound)> drop;
};

std::unique_ptr<visage::Frame> makeSoundMap(Context& context, MapHooks hooks);
std::unique_ptr<visage::Frame> makeFamilyLegend(Context& context);

// The maps, over the map: every map made so far with its folders and how many sounds it holds (or how far its mapping
// has come), the open one marked. A click opens one; on hover each offers Map Again and Forget (Forget asks first and
// keeps the sounds where they are). Map a Folder makes a new map; Stop Mapping ends the one under way. Up and Down
// step through them, Return opens, Escape closes. `close` hides it.
std::unique_ptr<visage::Frame> makeMapsSheet(Context& context, std::function<void()> close);
// What the model has to say until it is dismissed (files a mapping could not read, a kit's sounds that are not in
// this map), with Rebuild while that would mend it, on a bar it shows itself while there is something:
// noticeBarHeight() high, noticeBarGap() above the bottom of the map's box.
std::unique_ptr<visage::Frame> makeNoticeBar(Context& context);
float noticeBarHeight();
float noticeBarGap();

// The first steps, over the map while it holds no sounds and `covered` is false: what Kindred does with the player's
// own sounds in three steps, Map a Folder (with its progress while mapping), and Not Now, which puts it away until the
// editor opens again. Return maps a folder, Escape puts it away.
std::unique_ptr<visage::Frame> makeGuide(Context& context, std::function<bool()> covered);

// A map's pixel transform: the sounds' bounding box fitted to a plot, zoomed about a centre.
struct MapFrame {
    float minX = 0.0f, minY = 0.0f, spanX = 1.0f, spanY = 1.0f; // the sounds' bounding box
    float plotX = 0.0f, plotY = 0.0f, plotW = 1.0f, plotH = 1.0f;
    MapView view;
    visage::Point toScreen(float x, float y) const {
        const float u = (x - minX) / spanX, v = (y - minY) / spanY;
        return {plotX + plotW * (0.5f + (u - view.x) * view.zoom), plotY + plotH * (0.5f + (v - view.y) * view.zoom)};
    }
    // Back to the bounding box's 0..1.
    visage::Point toUnit(visage::Point p) const {
        return {view.x + ((p.x - plotX) / plotW - 0.5f) / view.zoom,
                view.y + ((p.y - plotY) / plotH - 0.5f) / view.zoom};
    }
};
// The view held so the map never leaves the plot: zoom 1..kMaxZoom, the centre where the edges stay inside.
inline constexpr float kMaxZoom = 48.0f;
MapView heldView(MapView view);

} // namespace kd::ui
