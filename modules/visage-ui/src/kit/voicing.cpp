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

// Two 22px controls placed side by side on a single row of the voicing column.
class SplitRow final : public visage::Frame {
  public:
    SplitRow(Context& ctx, std::unique_ptr<visage::Frame> left, std::unique_ptr<visage::Frame> right,
             float leftWidth = 132.0f)
        : ctx_(ctx), left_(std::move(left)), right_(std::move(right)), leftWidth_(leftWidth) {
        addChild(left_.get());
        addChild(right_.get());
    }
    void resized() override {
        const float split = std::min(ctx_.px(leftWidth_), width());
        left_->setBounds(0.0f, 0.0f, split, height());
        right_->setBounds(split, 0.0f, width() - split, height());
    }

  private:
    Context& ctx_;
    std::unique_ptr<visage::Frame> left_;
    std::unique_ptr<visage::Frame> right_;
    float leftWidth_;
};

// A compact inline numeric parameter matching Chooser's 22px height (used for A4 reference pitch beside OCTAVE):
// vertical drag (Shift for fine), mouse wheel, arrow keys, click without drag or Return to type, double-click resets.
class InlineValue final : public ParamFrame {
  public:
    InlineValue(Context& context, int id, std::string caption) : ParamFrame(context, id), caption_(std::move(caption)) {
        setCursorStyle(visage::MouseCursor::VerticalResize);
    }

    void tick() override {
        if (!isDrawing())
            return;
        hover_.target = active() ? 1.0f : 0.0f;
        if (hover_.step(context_.dt, 0.05f))
            redraw();
        ParamFrame::tick();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        moved_ = false;
        downPos_ = e.position;
        ParamFrame::mouseDown(e);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (std::abs(e.position.x - downPos_.x) > context_.px(2.5f) ||
            std::abs(e.position.y - downPos_.y) > context_.px(2.5f)) {
            moved_ = true;
        }
        ParamFrame::mouseDrag(e);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        const bool wasClick = !moved_ && !e.isCancelled() && !e.shouldTriggerPopup() && e.repeatClickCount() < 2;
        ParamFrame::mouseUp(e);
        if (wasClick)
            typeValue();
    }

    bool keyPress(const visage::KeyEvent& key) override {
        if (!key.isMainModifier() && !key.isShiftDown() && key.keyCode() == visage::KeyCode::Return) {
            if (!key.isRepeat()) {
                keyboardUsed();
                typeValue();
            }
            return true;
        }
        return ParamFrame::keyPress(key);
    }

  private:
    void typeValue() {
        if (!context_.editText)
            return;
        const float valX = valueX_;
        const float boxW = std::max(context_.px(64.0f), width() - valX);
        context_.editText(*this, valX - context_.px(4.0f), -context_.px(1.0f), boxW, height() + context_.px(2.0f),
                          this->text(), 12.0f, [this](const std::string& typed) {
                              if (const auto parsed = context_.model.parse(id(), typed)) {
                                  context_.settle(id());
                                  commit(*parsed);
                                  redraw();
                              }
                          });
    }

    void paint(visage::Canvas& canvas) override {
        const auto& ctx = context_;
        const float h = height();
        const float cw = caps(canvas, ctx, caption_, 0.0f, (h - ctx.px(12.0f)) * 0.5f, ctx.px(12.0f), 0.5f);
        valueX_ = cw + ctx.px(10.0f);
        const std::string shown = this->text();
        const float vw = textWidth(ctx, shown, 12.5f, Weight::medium);
        hba::kit::text(canvas, ctx, shown, valueX_, 0.0f, std::max(vw + ctx.px(6.0f), width() - valueX_), h, 12.5f,
                       0.92f + 0.08f * hover_.value, Weight::medium);
    }

    std::string caption_;
    visage::Point downPos_{};
    float valueX_ = 0.0f;
    bool moved_ = false;
    Smooth hover_;
};

constexpr std::string_view kTuningHelp =
    "Microtuning: follows a connected ODDSound MTS-ESP master automatically, or load a Scala .scl scale and optional "
    ".kbm keyboard map (saved inside your session and overriding MTS-ESP until reset).";

// Microtuning selector row in the voicing column: displays active scale / MTS-ESP state and opens a menu
// to load Scala .scl / .kbm files or reset to 12-TET / MTS-ESP.
class TuningChooser final : public visage::Frame,
                            public Live,
                            public hba::ui::ActionControl,
                            public hba::ui::HasNoMenu {
  public:
    explicit TuningChooser(Context& ctx) : context_(ctx) {
        setAcceptsKeystrokes(true);
        context_.live.push_back(this);
        sync();
    }
    ~TuningChooser() override {
        context_.leaveTip(*this);
        std::erase(context_.live, static_cast<Live*>(this));
    }

    void tick() override {
        if (!isDrawing())
            return;
        hover_.target = hovered_ ? 1.0f : 0.0f;
        if (hover_.step(context_.dt, 0.05f))
            redraw();
        if (sync())
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        Chooser::paintChooser(canvas, context_, "TUNING", shown_, height(), hover_.value);
        if (focusCue_.visible)
            hba::ui::drawKeyboardFocus(canvas, *this, context_.scale);
    }

    void activate() override { showMenu(); }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        context_.hoverTip(*this, -1, kTuningHelp);
    }
    void mouseMove(const visage::MouseEvent&) override { context_.hoverTip(*this, -1, kTuningHelp); }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        context_.leaveTip(*this);
    }
    void mouseDown(const visage::MouseEvent& e) override {
        context_.hideTip();
        if (!e.shouldTriggerPopup() && !press_.keep(context_, e))
            showMenu();
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (press_.lift(*this, e))
            showMenu();
    }
    bool keyPress(const visage::KeyEvent& key) override {
        context_.hideTip();
        if (key.isMainModifier())
            return false;
        const auto code = key.keyCode();
        if (code == visage::KeyCode::Return || code == visage::KeyCode::Space) {
            if (!focusCue_.visible) {
                focusCue_.keyboardUsed();
                redraw();
            }
            if (!key.isRepeat())
                showMenu();
            return true;
        }
        return false;
    }
    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }

  private:
    bool sync() {
        const auto& t = context_.model.tuning;
        std::string next = t.label ? t.label() : std::string("12-TET");
        if (next == shown_)
            return false;
        shown_ = std::move(next);
        setName("TUNING, " + shown_);
        return true;
    }

    void showMenu() {
        const auto& t = context_.model.tuning;
        visage::PopupMenu menu;
        if (t.status)
            menu.addOption(100, t.status()).enable(false);
        menu.addBreak();
        menu.addOption(1, "Load Scala scale (.scl)\xe2\x80\xa6").enable(static_cast<bool>(t.loadScl));
        menu.addOption(2, "Load keyboard map (.kbm)\xe2\x80\xa6").enable(static_cast<bool>(t.loadKbm));
        const bool custom = t.hasCustom && t.hasCustom();
        const bool mts = t.mtsOnline && t.mtsOnline();
        menu.addBreak();
        menu.addOption(3, mts ? "Use MTS-ESP (clear Scala)" : "Reset to 12-TET")
            .enable(custom && static_cast<bool>(t.reset));
        menu.onSelection() = [this](int choice) {
            const auto& actions = context_.model.tuning;
            if (choice == 1 && actions.loadScl)
                actions.loadScl();
            else if (choice == 2 && actions.loadKbm)
                actions.loadKbm();
            else if (choice == 3 && actions.reset)
                actions.reset();
            if (sync())
                redraw();
        };
        context_.showMenu(menu, *this, {0.0f, height()});
    }

    Context& context_;
    LiftedPress press_;
    std::string shown_;
    Smooth hover_;
    bool hovered_ = false;
    hba::ui::FocusVisibility focusCue_;
};
} // namespace

SessionChooser* renderQualityChooser(Page& page, int quality) {
    auto chooser = makeRenderQualityChooser(page.context(), quality);
    return chooser ? static_cast<SessionChooser*>(page.adopt(std::move(chooser))) : nullptr;
}

void voicingColumn(Page& page, const Voicing& v) {
    Context& ctx = page.context();
    page.group(kVoiceGroup);
    if (v.mode >= 0)
        page.chooser(v.mode, "VOICE");
    if (v.keys >= 0)
        page.chooser(v.keys, "KEYS");
    if (v.glideMode >= 0)
        page.chooser(v.glideMode, "PORTAMENTO");
    if (v.bend >= 0) {
        if (auto mpe = makeMpeChooser(ctx)) {
            page.leftFrame(
                page.own<SplitRow>(ctx, std::make_unique<Chooser>(ctx, v.bend, "BEND"), std::move(mpe), 132.0f), 22.0f);
        } else {
            page.chooser(v.bend, "BEND");
        }
    } else if (auto mpe = makeMpeChooser(ctx)) {
        page.leftFrame(*page.adopt(std::move(mpe)), 22.0f);
    }
    // A product with nothing to tune has its Quality with the voice.
    page.group(v.octave >= 0 || v.refPitch >= 0 || ctx.model.tuning.available() ? kTuningGroup : kVoiceGroup);
    if (v.octave >= 0) {
        if (v.refPitch >= 0) {
            page.leftFrame(page.own<SplitRow>(ctx, std::make_unique<Chooser>(ctx, v.octave, "OCTAVE"),
                                              std::make_unique<InlineValue>(ctx, v.refPitch, "A4"), 132.0f),
                           22.0f);
        } else {
            page.chooser(v.octave, "OCTAVE");
        }
    } else if (v.refPitch >= 0) {
        page.leftFrame(page.own<InlineValue>(ctx, v.refPitch, "A4"), 22.0f);
    }
    if (ctx.model.tuning.available())
        page.leftFrame(page.own<TuningChooser>(ctx), 22.0f);
    if (v.quality >= 0) {
        if (auto render = makeRenderQualityChooser(ctx, v.quality)) {
            page.leftFrame(page.own<SplitRow>(ctx, std::make_unique<Chooser>(ctx, v.quality, "QUALITY"),
                                              std::move(render), 132.0f),
                           22.0f);
        } else {
            page.chooser(v.quality, "QUALITY");
        }
    }
}

Graph& glideGraph(Page& page, const Voicing& v, float x, float y, float w, float h) {
    Context& ctx = page.context();
    auto& g = page.own<Graph>(ctx);
    page.group(kVoiceGroup);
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
    if (ctx.model.tuning.available()) {
        const auto label = ctx.model.tuning.label();
        if (!label.empty() && label != "12-TET")
            add(label);
    }
    if (v.refPitch >= 0) {
        const float hz = ctx.model.get(v.refPitch);
        if (std::abs(hz - ctx.model.param(v.refPitch).def) >= 0.05f)
            add("A4 " + ctx.model.format(v.refPitch, hz));
    }
    if (v.quality >= 0)
        add(choiceName(ctx, v.quality));
    return out;
}

} // namespace hba::kit
