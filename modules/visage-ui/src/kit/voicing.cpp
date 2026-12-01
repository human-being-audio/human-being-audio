// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/voicing.h"

#include <hba/core/param_math.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace hba::kit {

namespace {
// The glide's time axis: the square root of the time over the longest glide, so the short glides a bass
// lives on get most of the width.
float glideUnit(float seconds, float longest) { return std::sqrt(std::clamp(seconds / longest, 0.0f, 1.0f)); }
} // namespace

void voicingColumn(Page& page, const Voicing& v) {
    if (v.mode >= 0)
        page.chooser(v.mode, "VOICE");
    if (v.glideMode >= 0)
        page.chooser(v.glideMode, "PORTAMENTO");
    if (v.bend >= 0)
        page.chooser(v.bend, "BEND");
    if (v.octave >= 0)
        page.chooser(v.octave, "OCTAVE");
    if (v.quality >= 0)
        page.chooser(v.quality, "QUALITY");
}

Graph& glideGraph(Page& page, const Voicing& v, float x, float y, float w, float h) {
    Context& ctx = page.context();
    auto& g = page.own<Graph>(ctx);
    {
        auto before = std::move(page.onLayout);
        page.onLayout = [&page, &g, before = std::move(before), x, y, w, h] {
            if (before)
                before();
            g.setBounds(page.px(x), page.px(y), page.px(w), page.px(h));
        };
    }
    g.setInsets(10.0f, 20.0f, 10.0f, 16.0f);
    const int glide = v.glide, mode = v.glideMode;
    const auto progress = v.glideProgress;
    if (glide < 0)
        return g;
    const auto& spec = ctx.model.param(glide);
    const float longest = std::max(spec.max, 1.0e-6f);
    const auto trace = std::make_shared<Trace>();
    g.onPaint = [&ctx, glide, mode, longest, trace, progress](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        std::string caption = "Glide";
        if (mode >= 0)
            caption += "  \xc2\xb7  " + choiceName(ctx, mode);
        drawCaption(canvas, graph, caption);
        const float line = std::max(1.0f, graph.px(0.8f));
        // Ticks at a quarter, half and the whole of the longest glide, read in the parameter's own units.
        for (float u : {0.25f, 0.5f, 0.75f, 1.0f}) {
            const float xx = graph.toX(u);
            vline(canvas, xx, graph.plotY(), graph.plotH(), line, t.inkA(u == 1.0f ? 0.1f : 0.05f));
            text(canvas, ctx, ctx.model.format(glide, u * u * longest), xx - graph.px(40.0f),
                 graph.plotY() + graph.plotH() + graph.px(2.0f), graph.px(u == 1.0f ? 40.0f : 80.0f), graph.px(13.0f),
                 9.5f, 0.42f, Weight::regular, u == 1.0f ? visage::Font::kRight : visage::Font::kCenter);
        }
        // Where the pitch arrives (the note played) and where it starts (an octave below).
        hline(canvas, graph.plotX(), graph.toY(1.08f / 1.16f), graph.plotW(), line, t.inkA(0.12f));
        hline(canvas, graph.plotX(), graph.toY(0.08f / 1.16f), graph.plotW(), line, t.inkA(0.06f));
        const float time = ctx.model.get(glide);
        std::array<float, 160> pitch{};
        for (std::size_t i = 0; i < pitch.size(); ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(pitch.size() - 1);
            const float at = u * u * longest;
            pitch[i] = time <= 1.0e-6f ? 1.0f
                       : progress      ? std::clamp(progress(at, time), 0.0f, 1.0f)
                                       : std::clamp(at / time, 0.0f, 1.0f);
        }
        trace->set(pitch, -0.08f, 1.08f);
        trace->draw(canvas, graph, Trace::Look::light, 0.0f);
    };
    g.watch = [&ctx, mode] { return mode >= 0 ? ctx.model.get(mode) * 3.0f : 0.0f; };
    Graph::Handle arrival;
    arrival.name = "Glide";
    arrival.x = glide;
    arrival.fixedY = 1.08f / 1.16f; // on the line the pitch arrives at
    arrival.xUnit = [longest](float seconds) { return glideUnit(seconds, longest); };
    arrival.xValue = [longest](float u) { return u * u * longest; };
    g.addHandle(std::move(arrival));
    return g;
}

std::string voicingSummary(const Context& ctx, const Voicing& v) {
    std::string out;
    const auto add = [&out](const std::string& part) {
        if (part.empty())
            return;
        if (!out.empty())
            out += "  \xc2\xb7  ";
        out += part;
    };
    if (v.mode >= 0)
        add(choiceName(ctx, v.mode));
    if (v.glide >= 0 && ctx.model.get(v.glide) > 0.0f)
        add(ctx.model.format(v.glide, ctx.model.get(v.glide)));
    if (v.bend >= 0)
        add(choiceName(ctx, v.bend));
    if (v.quality >= 0)
        add(choiceName(ctx, v.quality));
    return out;
}

} // namespace hba::kit
