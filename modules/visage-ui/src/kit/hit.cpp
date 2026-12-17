// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/hit.h"

#include <hba/core/value_text.h>

#include <algorithm>
#include <cmath>

namespace hba::kit::hit {

namespace grid = hba::dsp::hit;

float axisSeconds(float longestSeconds) {
    for (float s : {0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f})
        if (longestSeconds <= s)
            return s;
    return 10.0f;
}

std::vector<GridLine> timeLines(float seconds) {
    std::vector<GridLine> out;
    for (float ms : {5.0f, 20.0f, 100.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f}) {
        if (ms * 0.001f > seconds * 1.001f)
            break;
        out.push_back({ms * 0.001f,
                       ms < 1000.0f ? std::to_string(static_cast<int>(ms)) + " ms"
                                    : std::to_string(static_cast<int>(ms / 1000.0f)) + " s",
                       false});
    }
    return out;
}

float heatLevel(float db) { return std::clamp((db + 66.0f) / 66.0f, 0.0f, 1.0f); }

visage::Gradient heatRamp(float hueDegrees) {
    return visage::Gradient::fromSampleFunction(256, [hueDegrees](float v) {
        const float l = 0.13f + 0.85f * std::pow(v, 1.7f);
        const float c = 0.2f * std::sin(3.14159265f * std::min(1.0f, std::pow(v, 1.2f) * 1.08f)) + 0.02f;
        const float h = hueDegrees + 25.0f * std::max(0.0f, v - 0.75f) / 0.25f; // warming toward white
        const float alpha = std::pow(std::clamp(v * 1.7f, 0.0f, 1.0f), 1.4f);
        return visage::Color(hba::ui::colour::withAlpha(oklchArgb(h, l, c), alpha));
    });
}

const visage::Gradient& faintRamp() {
    static const visage::Gradient faint = visage::Gradient::fromSampleFunction(256, [](float v) {
        const float alpha = std::clamp(v * 2.5f, 0.0f, 1.0f) * 0.32f * v;
        return visage::Color(hba::ui::colour::withAlpha(Theme{}.ink, alpha));
    });
    return faint;
}

void paintHeat(visage::Canvas& canvas, const Graph& g, const Axis& time, const grid::Cells& db, float seconds,
               const visage::Gradient& ramp, float lift) {
    // Column u sits at the axis unit u * sqrt(seconds / axis seconds): linear across the quad. Only the columns
    // that start inside the plot.
    const float reach = time.unit(seconds);
    int columns = grid::kColumns;
    while (columns > 1 && reach * static_cast<float>(columns - 1) / grid::kColumns >= 1.0f)
        --columns;
    const float x0 = g.toX(0.0f);
    const float x1 = g.toX(reach * static_cast<float>(columns) / grid::kColumns);
    const float yTop = g.toY(1.0f + lift), yBottom = g.toY(lift);
    visage::HeatMapData heat(columns, grid::kRows);
    for (int c = 0; c < columns; ++c)
        for (int r = 0; r < grid::kRows; ++r) // the texture's first row is the top: the highest frequency
            heat.set(c, grid::kRows - 1 - r, heatLevel(db[static_cast<std::size_t>(c * grid::kRows + r)]));
    canvas.setColor(visage::Brush::horizontal(ramp));
    if (lift == 0.0f) {
        canvas.heatMap(heat, x0, yTop, x1 - x0, yBottom - yTop);
        return;
    }
    canvas.saveState();
    canvas.trimClampBounds(g.plotX(), g.plotY(), g.plotW(), g.plotH());
    canvas.heatMap(heat, x0, yTop, x1 - x0, yBottom - yTop);
    canvas.restoreState();
}

// The studio's value text (hba/core/value_text.h): "1.23 kHz", "0.4 ms", "1.20 s", never a "0 ms" that isn't.
std::string hzText(double hz) { return hba::core::formatValueText(hz, {hba::core::Unit::hz}); }
std::string timeText(double seconds) { return hba::core::formatValueText(seconds * 1000.0, {hba::core::Unit::ms}); }
std::string dbText(double db) { return hba::core::formatValueText(db, {hba::core::Unit::dB}); }

Layer::Layer(Context& context, std::function<void(visage::Canvas&)> paint, std::function<float()> key)
    : context_(context), paint_(std::move(paint)), key_(std::move(key)) {
    setIgnoresMouseEvents(true, false);
    context_.live.push_back(this);
}

Layer::~Layer() { std::erase(context_.live, static_cast<Live*>(this)); }

void Layer::tick() {
    if (!isDrawing())
        return;
    const float k = key_();
    if (k != drawn_) {
        drawn_ = k;
        redraw();
    }
}

Playhead::Playhead(Context& context, Graph& graph, std::function<float()> axisSeconds, std::function<float()> sinceHit)
    : context_(context), graph_(graph), axisSeconds_(std::move(axisSeconds)), sinceHit_(std::move(sinceHit)) {
    setIgnoresMouseEvents(true, false);
    context_.live.push_back(this);
}

Playhead::~Playhead() { std::erase(context_.live, static_cast<Live*>(this)); }

void Playhead::tick() {
    if (!isDrawing())
        return;
    const float t = sinceHit_ ? sinceHit_() : -1.0f;
    if (std::abs(t - shown_) > 1.0e-4f) {
        shown_ = t;
        redraw();
    }
}

void Playhead::draw(visage::Canvas& canvas) {
    if (shown_ < 0.0f)
        return;
    const float x = graph_.toX(timeAxis(axisSeconds_()).unit(shown_)); // the playhead has the graph's bounds
    if (x > graph_.plotX() + graph_.plotW())
        return;
    canvas.setColor(context_.theme.inkA(0.35f));
    canvas.rectangle(x, graph_.plotY(), std::max(1.0f, context_.px(1.0f)), graph_.plotH());
}

} // namespace hba::kit::hit
