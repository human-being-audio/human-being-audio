// SPDX-License-Identifier: GPL-3.0-or-later
// The hit picture: a one-shot (a drum, a kick) as frequency over time, measured from what the engine renders
// (hba/dsp/hit_grid.h) and painted as a heat map in the product's hue, under the lines its formulas draw and the
// handles that move them, with a playhead on the engine's own clock. The product renders and measures its hit
// off the audio thread and owns the Graph, its handles, its formula lines and its hover text; the kit paints
// the ground, the grid and the playhead the same way for every product.
#pragma once

#include "graph.h"

#include <hba/dsp/hit_grid.h>

#include <functional>
#include <string>
#include <vector>

namespace hba::kit::hit {

// The time axis for a hit whose longest layer lasts `longestSeconds`, in steps (0.25, 0.5, 1, 2, 4, 8, 10 s) so
// it doesn't shift under a drag. Square-root, like the grid's columns: the attack gets the room.
float axisSeconds(float longestSeconds);
inline Axis timeAxis(float seconds) { return Axis{0.0f, seconds, false, true}; }
inline Axis frequencyAxis() { return Axis{hba::dsp::hit::kLowHz, hba::dsp::hit::kHighHz, true}; }
std::vector<GridLine> timeLines(float seconds); // 5 ms, 20 ms, 100 ms, 250 ms, 500 ms, 1 s ... up to `seconds`

// A measured level as the heat map's value: 0 at -66 dB re the hit's loudest cell, 1 at it (dB is already how
// loud it sounds; the ramp does the rest).
float heatLevel(float db);
// The colours, by level, in the product's hue (OKLCH, so each step looks as far as the last): dim and nearly
// clear at the floor, like smoke; the hue at full chroma when loud; warm white only at the loudest.
visage::Gradient heatRamp(float hueDegrees);
// The same rise in ink, faint: the rest of the hit behind the layer in focus.
const visage::Gradient& faintRamp();

// Paints one layer's cells (dB re the loudest, hba::dsp::hit::Cells), measured over `seconds`, across `graph`'s
// plot on the time axis `time` (square-root columns on a square-root axis lie linearly across one GPU quad,
// interpolated between the measured cells). Paint the grid after it (drawGrid backs its labels). `lift` draws the rows
// that much of the frequency axis higher (a pitch's log over the axis's), cut at the plot.
void paintHeat(visage::Canvas& canvas, const Graph& graph, const Axis& time, const hba::dsp::hit::Cells& db,
               float seconds, const visage::Gradient& ramp, float lift = 0.0f);

// Hover text: "185 Hz", "4.9 kHz"; "80 ms", "1.20 s"; "-31 dB".
std::string hzText(double hz);
std::string timeText(double seconds);
std::string dbText(double db);

// A picture drawn under (or over) another, redrawn only when its own key changes: a hit's measured ground
// changes when a new render arrives, not with every frame a hit sounds. Mouse-transparent.
class Layer final : public visage::Frame, public Live {
  public:
    Layer(Context& context, std::function<void(visage::Canvas&)> paint, std::function<float()> key);
    ~Layer() override;
    void tick() override;
    void draw(visage::Canvas& canvas) override { paint_(canvas); }

  private:
    Context& context_;
    std::function<void(visage::Canvas&)> paint_;
    std::function<float()> key_;
    float drawn_ = -1.0e30f;
};

// A thin line over the picture at the engine's time since the hit (`sinceHit`: seconds to the end of the block it
// last played, negative when nothing sounds), on its own frame so the picture under it doesn't redraw. Give it
// the graph's bounds. It moves in steps of the host's buffer, exactly where the sound is.
class Playhead final : public visage::Frame, public Live {
  public:
    Playhead(Context& context, Graph& graph, std::function<float()> axisSeconds, std::function<float()> sinceHit);
    ~Playhead() override;
    void tick() override;
    void draw(visage::Canvas& canvas) override;

  private:
    Context& context_;
    Graph& graph_;
    std::function<float()> axisSeconds_, sinceHit_;
    float shown_ = -1.0f;
};

} // namespace hba::kit::hit
