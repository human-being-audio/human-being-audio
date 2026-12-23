// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pictures.h"

#include <hba/core/note_name.h>

#include <visage/graphics.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

namespace st::ui {

namespace {
using hba::kit::Graph;

float knobAt(const Context& ctx, int k) { return ctx.model.played(static_cast<int>(knobParam(k))); }

std::string percent(float value) {
    char text[8];
    std::snprintf(text, sizeof text, "%d%%", static_cast<int>(std::lround(value * 100.0f)));
    return text;
}

// The last seconds of one lane across a box, newest at its right edge.
void drawLane(visage::Canvas& canvas, visage::GraphData& data, const std::array<float, Visuals::kHistory>& lane,
              float x, float y, float w, float h, float thickness, unsigned colour) {
    data.setNumPoints(static_cast<int>(lane.size()));
    for (std::size_t i = 0; i < lane.size(); ++i)
        data[static_cast<int>(i)] = 1.0f - std::clamp(lane[i], 0.0f, 1.0f);
    canvas.setColor(colour);
    canvas.graphLine(data, x, y, w, h, thickness);
}
} // namespace

void knobsGraph(Context& ctx, Graph& graph) {
    graph.setInsets(14.0f, 34.0f, 14.0f, 40.0f);
    for (int k = 0; k < kKnobCount; ++k) {
        const ParamId id = knobParam(k);
        auto handle = hba::kit::handleY(ctx.model, "Knob " + std::to_string(k + 1), id);
        handle.fixedX = (static_cast<float>(k) + 0.5f) / static_cast<float>(kKnobCount);
        graph.addHandle(std::move(handle));
    }
    graph.watch = [&ctx] { return ctx.model.wiredKey(); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    const auto data = std::make_shared<std::array<visage::GraphData, kKnobCount>>();
    graph.onPaint = [&ctx, data](visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx.theme;
        hba::kit::drawCaption(canvas, g, "SCENE CONTROLS");
        const float column = g.plotW() / static_cast<float>(kKnobCount);
        const float w = column - g.px(14.0f);
        for (int k = 0; k < kKnobCount; ++k) {
            const auto i = static_cast<std::size_t>(k);
            const float x = g.plotX() + column * static_cast<float>(k) + g.px(7.0f);
            const float set = ctx.model.restParams()[knobParam(k)], played = knobAt(ctx, k);
            canvas.setColor(t.inkA(0.035f));
            canvas.roundedRectangle(x, g.plotY(), w, g.plotH(), g.px(5.0f));
            hline(canvas, x, g.toY(0.5f), w, 1.0f, t.inkA(0.10f)); // the scene's own default
            // From where it is set to where it plays.
            const float top = g.toY(std::max(set, played)), bottom = g.toY(std::min(set, played));
            canvas.setColor(t.accentA(0.22f));
            canvas.rectangle(x, top, w, std::max(1.0f, bottom - top));
            drawLane(canvas, (*data)[i], ctx.model.visuals().knobs[i], x, g.plotY(), w, g.plotH(), g.px(1.4f),
                     t.accentA(0.55f));
            hline(canvas, x, g.toY(played) - g.px(1.0f), w, g.px(2.0f), t.accent);
            const float under = g.plotY() + g.plotH();
            text(canvas, ctx, std::to_string(k + 1), x, under + g.px(8.0f), w * 0.4f, g.px(16.0f), 12.0f, 0.72f,
                 Weight::semibold, visage::Font::kLeft);
            text(canvas, ctx, percent(played), x + w * 0.35f, under + g.px(8.0f), w * 0.65f, g.px(16.0f), 11.5f, 0.9f,
                 Weight::medium, visage::Font::kRight);
        }
    };
}

void soundGraph(Context& ctx, Graph& graph) {
    graph.setInsets(12.0f, 34.0f, 12.0f, 40.0f);
    for (const auto& [id, name] :
         {std::pair{ParamId::lowSplit, "Low split"}, std::pair{ParamId::highSplit, "High split"}}) {
        auto handle = hba::kit::handleX(ctx.model, name, id);
        handle.fixedY = 0.5f;
        handle.xUnit = [](float hz) { return kFrequency.unit(hz); };
        handle.xValue = [](float unit) { return kFrequency.value(unit); };
        graph.addHandle(std::move(handle));
    }
    graph.watch = [&ctx] { return ctx.model.wiredKey() + (ctx.model.visuals().engine.heard.frame > 0 ? 0.5f : 0.0f); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    graph.onPaint = [&ctx](visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx.theme;
        const auto& heard = ctx.model.visuals().engine.heard;
        hba::kit::drawCaption(canvas, g, "WHAT IT HEARS");
        const float low = kFrequency.unit(ctx.model.played(static_cast<int>(ParamId::lowSplit)));
        const float high = kFrequency.unit(ctx.model.played(static_cast<int>(ParamId::highSplit)));
        const float base = g.plotY() + g.plotH();
        const float w = g.plotW() / static_cast<float>(kSpectrumBands);
        for (std::size_t b = 0; b < heard.spectrum.size(); ++b) {
            const float unit = (static_cast<float>(b) + 0.5f) / static_cast<float>(kSpectrumBands);
            const float level = unit < low ? heard.low : unit < high ? heard.mid : heard.high;
            const float h = heard.spectrum[b] * g.plotH();
            canvas.setColor(t.accentA(0.30f + 0.65f * level));
            canvas.rectangle(g.plotX() + w * static_cast<float>(b) + 0.5f, base - h, std::max(1.0f, w - g.px(1.5f)), h);
        }
        hline(canvas, g.plotX(), base, g.plotW(), 1.0f, t.inkA(0.14f));
        for (const float split : {low, high})
            vline(canvas, g.toX(split), g.plotY(), g.plotH(), g.px(1.0f), t.inkA(0.30f));
        // An attack lights the top edge, fading as Onset falls.
        if (heard.onset > 0.01f)
            hline(canvas, g.plotX(), g.plotY(), g.plotW(), g.px(3.0f), t.accentA(heard.onset));
        const std::array<std::tuple<const char*, float, float, float>, 3> parts{
            {{"LOW", 0.0f, low, heard.low}, {"MID", low, high, heard.mid}, {"HIGH", high, 1.0f, heard.high}}};
        for (const auto& [name, from, to, level] : parts) {
            const float x = g.toX(from), width = g.toX(to) - x;
            canvas.setColor(t.inkA(0.07f));
            canvas.rectangle(x + g.px(2.0f), base + g.px(7.0f), std::max(0.0f, width - g.px(4.0f)), g.px(3.0f));
            canvas.setColor(t.accent);
            canvas.rectangle(x + g.px(2.0f), base + g.px(7.0f), std::max(0.0f, width - g.px(4.0f)) * level, g.px(3.0f));
            caps(canvas, ctx, name, x, base + g.px(16.0f), g.px(12.0f), 0.68f, 9.0f, visage::Font::kCenter, width);
        }
        if (heard.frame == 0) {
            text(canvas, ctx, "No sound yet", g.plotX(), g.toY(0.72f), g.plotW(), g.px(20.0f), 14.0f, 0.86f,
                 Weight::medium, visage::Font::kCenter);
            text(canvas, ctx, "Choose a track as this plug-in's sidechain in your host.", g.plotX(),
                 g.toY(0.72f) + g.px(22.0f), g.plotW(), g.px(18.0f), 11.5f, 0.66f, Weight::regular,
                 visage::Font::kCenter);
        } else if (heard.pitch >= 0.0f) {
            text(canvas, ctx, hba::core::midiNoteName(static_cast<int>(std::lround(heard.pitch)), false), g.plotX(),
                 g.px(8.0f), g.plotW(), g.px(18.0f), 14.0f, 0.95f, Weight::semibold, visage::Font::kRight);
        }
    };
}

void lanesGraph(Context& ctx, Graph& graph, Lanes lanes) {
    graph.setInsets(66.0f, 6.0f, 48.0f, 6.0f);
    graph.watch = [&ctx] { return ctx.model.wiredKey(); };
    graph.animate = [&ctx] { return ctx.model.sounding(); };
    const auto data = std::make_shared<std::array<visage::GraphData, 8>>();
    graph.onPaint = [&ctx, data, lanes](visage::Canvas& canvas, Graph& g) {
        const auto& t = ctx.theme;
        const auto& visuals = ctx.model.visuals();
        const auto& history = lanes == Lanes::knobs ? visuals.knobs : visuals.heard;
        const float pitch = g.plotH() / 8.0f;
        for (std::size_t i = 0; i < history.size(); ++i) {
            const float y = g.plotY() + pitch * static_cast<float>(i) + g.px(3.0f), h = pitch - g.px(6.0f);
            const ModSource source = kHeardSources[i];
            const std::string name =
                lanes == Lanes::knobs ? "Knob " + std::to_string(i + 1) : std::string(modSourceInfo(source).name);
            const float now = lanes == Lanes::knobs ? knobAt(ctx, static_cast<int>(i)) : history[i].back();
            text(canvas, ctx, name, 0.0f, y, g.px(60.0f), h, 11.0f, 0.72f, Weight::medium, visage::Font::kLeft);
            hline(canvas, g.plotX(), y + h, g.plotW(), 1.0f, t.inkA(0.08f));
            drawLane(canvas, (*data)[i], history[i], g.plotX(), y, g.plotW(), h, g.px(1.4f), t.accentA(0.85f));
            std::string value = percent(now);
            if (lanes == Lanes::heard && source == ModSource::pitch)
                value = visuals.engine.heard.pitch >= 0.0f
                            ? hba::core::midiNoteName(static_cast<int>(std::lround(visuals.engine.heard.pitch)), false)
                            : "None";
            text(canvas, ctx, value, g.plotX() + g.plotW() + g.px(8.0f), y, g.px(40.0f), h, 11.0f, 0.9f, Weight::medium,
                 visage::Font::kRight);
        }
    };
}

} // namespace st::ui
