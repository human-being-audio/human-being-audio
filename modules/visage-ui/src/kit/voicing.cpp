// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/voicing.h"

#include <hba/core/param_math.h>
#include <hba/core/render_quality.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace hba::kit {

namespace {
// The glide's time axis: the square root of the time over the longest glide, so the short glides a bass
// lives on get most of the width.
float glideUnit(float seconds, float longest) { return std::sqrt(std::clamp(seconds / longest, 0.0f, 1.0f)); }

constexpr std::string_view kRenderQualityHelp =
    "The Quality a bounce or export plays at when the host renders offline: a step above the one you play at, "
    "or the same.";

int liveStep(const Context& ctx, int quality) {
    const auto& spec = ctx.model.param(quality);
    return std::clamp(static_cast<int>(std::lround(ctx.model.get(quality))), 0,
                      std::max(0, static_cast<int>(spec.choices.size()) - 1));
}

std::unique_ptr<SessionChooser> makeRenderQualityChooser(Context& ctx, int quality) {
    if (!ctx.model.renderQuality || !ctx.model.setRenderQuality)
        return nullptr;
    return std::make_unique<SessionChooser>(
        ctx, "ON RENDER",
        [&ctx, quality] { return static_cast<int>(ctx.model.param(quality).choices.size()) - liveStep(ctx, quality); },
        [&ctx, quality](int position) {
            const auto& choices = ctx.model.param(quality).choices;
            const auto step = static_cast<std::size_t>(liveStep(ctx, quality) + position);
            return position == 0 || step >= choices.size() ? std::string("As live") : std::string(choices[step]);
        },
        [&ctx, quality] { return hba::core::renderChoicePosition(liveStep(ctx, quality), ctx.model.renderQuality()); },
        [&ctx, quality](int position) {
            ctx.model.setRenderQuality(hba::core::renderChoiceStep(liveStep(ctx, quality), position));
        },
        std::string(kRenderQualityHelp));
}

constexpr std::string_view kMpeHelp =
    "On: a note on each of channels 2 to 16 plays as its own voice, bent, pressed and slid by its own channel, as an "
    "MPE controller sends it; channel 1's bend, mod wheel and sustain still reach every voice. Off: every channel "
    "reaches every voice.";

std::unique_ptr<SessionChooser> makeMpeChooser(Context& ctx) {
    if (!ctx.model.mpe || !ctx.model.setMpe)
        return nullptr;
    return std::make_unique<SessionChooser>(
        ctx, "MPE", [] { return 2; }, [](int position) { return std::string(position == 0 ? "Off" : "On"); },
        [&ctx] { return ctx.model.mpe() ? 1 : 0; }, [&ctx](int position) { ctx.model.setMpe(position == 1); },
        std::string(kMpeHelp));
}

// The QUALITY with ON RENDER beside it, on the one line of the column.
class QualityRow final : public visage::Frame {
  public:
    QualityRow(Context& ctx, int quality, std::unique_ptr<SessionChooser> render)
        : ctx_(ctx), quality_(ctx, quality, "QUALITY"), render_(std::move(render)) {
        addChild(&quality_);
        addChild(render_.get());
    }
    void resized() override {
        const float split = std::min(ctx_.px(kQualityWidth), width());
        quality_.setBounds(0.0f, 0.0f, split, height());
        render_->setBounds(split, 0.0f, width() - split, height());
    }

  private:
    static constexpr float kQualityWidth = 132.0f;
    Context& ctx_;
    Chooser quality_;
    std::unique_ptr<SessionChooser> render_;
};
} // namespace

SessionChooser* renderQualityChooser(Page& page, int quality) {
    auto chooser = makeRenderQualityChooser(page.context(), quality);
    return chooser ? static_cast<SessionChooser*>(page.adopt(std::move(chooser))) : nullptr;
}

void voicingColumn(Page& page, const Voicing& v) {
    if (v.mode >= 0)
        page.chooser(v.mode, "VOICE");
    if (v.keys >= 0)
        page.chooser(v.keys, "KEYS");
    if (v.glideMode >= 0)
        page.chooser(v.glideMode, "PORTAMENTO");
    if (v.bend >= 0)
        page.chooser(v.bend, "BEND");
    if (auto mpe = makeMpeChooser(page.context()))
        page.leftFrame(*page.adopt(std::move(mpe)), 22.0f);
    if (v.octave >= 0)
        page.chooser(v.octave, "OCTAVE");
    if (v.quality >= 0) {
        if (auto render = makeRenderQualityChooser(page.context(), v.quality))
            page.leftFrame(page.own<QualityRow>(page.context(), v.quality, std::move(render)), 22.0f);
        else
            page.chooser(v.quality, "QUALITY");
    }
}

Graph& glideGraph(Page& page, const Voicing& v, float x, float y, float w, float h) {
    Context& ctx = page.context();
    auto& g = page.own<Graph>(ctx);
    page.place(g, x, y, w, h);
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
    if (v.keys >= 0)
        add(choiceName(ctx, v.keys));
    if (v.glide >= 0 && ctx.model.get(v.glide) > 0.0f)
        add(ctx.model.format(v.glide, ctx.model.get(v.glide)));
    if (v.bend >= 0)
        add(choiceName(ctx, v.bend));
    if (ctx.model.mpe && ctx.model.mpe())
        add("MPE");
    if (v.quality >= 0)
        add(choiceName(ctx, v.quality));
    return out;
}

} // namespace hba::kit
