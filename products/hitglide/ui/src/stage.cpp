// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hitglide's playable mouse-first 2027 Stage:
//   - Top row: Live ballistic telemetry readout on the left, Modulation source strip on the right.
//   - Left hero (Ballistic Trajectory Instrument):
//       * Tactile performance pills: FIRE (momentary hold), LATCH, TOUCH (Kaoss ribbon play), FREEZE, REV.
//       * Direct physics pills: Shape, Trigger, Span, and Target Note stepper (zero accidental double-click reset).
//       * Giant interactive trajectory canvas: 30 Hz Temporal-Fusion Horizon, dynamics-scaled solved hit pillars
//         compressing into an oscillating fused waveform ribbon, Beat-1 lock bar, live sweeping playhead,
//         floating drag HUD pill, note guide ticks, and 3 direct handles + open-canvas 2D bend.
//       * Bottom-right WAV & MIDI drag-out pills (pre-rendered on hover for instant DAW drop).
//   - Right hero (Fusion Core & Transient Sculptor):
//       * Clickable Source, Kit/Sample (click to audition or browse sample), and Carrier Tone pills.
//       * Upper waveform strip: live captured transient, dropped audio sample (with drag-and-drop highlight),
//         or internal kit hit; click badge to audition; LOAD & PIN LIVE pills; Last-4 Hit History chips (1 2 3 4);
//         draggable Hit Offset & PSOLA bracket.
//       * Lower 2D Performance Pad: Filter Cutoff (X) x Fusion Carrier (Y), Touch-Play live ribbon support,
//         harmonic phase-lock resonance ring, scroll-wheel Sub Anchor, chord badge & live mono sub correlation.
//   - Bottom strip: Six clickable live-preview stations (Trajectory, Capture, Fusion, Filter, Space, Output) with
//   Hotspots.
#include "panels.h"
#include "pictures.h"

#include <hba/core/note_name.h>
#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>
#include <hba/kit/touch.h>
#include <hba/ui/controls.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace rc::ui {

namespace {

using hba::kit::Hotspot;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kHeroY = 50.0f, kHeroH = 242.0f;
constexpr float kTrajX = kMarginX, kTrajW = 784.0f;
constexpr float kCoreX = kTrajX + kTrajW + 16.0f, kCoreW = kMarginX + kStageW - kCoreX;
constexpr float kMiniY = 304.0f, kMiniH = 44.0f, kStationLine = 358.0f;

struct Station {
    const char* name;
    Focus focus;
};

// Touch Play fires the phrase while the press lasts: FIRE held inside the drag's own undo step.
hba::kit::TouchAudition::Sound fireWhilePressed(Context& ctx) {
    return [&ctx](bool on, int) {
        if (on) {
            ctx.model.beginJoined(ParamId::fire);
            ctx.model.set(ParamId::fire, 1.0f);
        } else {
            ctx.model.set(ParamId::fire, 0.0f);
            ctx.model.end(ParamId::fire);
        }
    };
}

hba::kit::TouchAudition::Setup touchPlaySetup() { return {.touchPlay = static_cast<int>(ParamId::touchPlay)}; }
constexpr std::array<Station, kStationCount> kStations{{
    {"Trajectory", Focus::trajectory},
    {"Capture", Focus::capture},
    {"Fusion", Focus::fusion},
    {"Filter", Focus::filter},
    {"Space", Focus::space},
    {"Output", Focus::output},
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

std::string truncateLabel(const std::string& s, std::size_t maxChars) {
    if (s.size() <= maxChars)
        return s;
    if (maxChars <= 2)
        return s.substr(0, maxChars);
    return s.substr(0, maxChars - 1) + "\xe2\x80\xa6";
}

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::trajectory:
        return choiceText(ctx, ParamId::shape) + "  " + choiceText(ctx, ParamId::span);
    case Focus::capture: {
        const auto src = static_cast<SourceMode>(choiceOf(ctx, ParamId::source));
        if (src == SourceMode::sample && m.hasUserSample()) {
            const std::string n = m.userSampleName();
            return "Sample  " + truncateLabel(n.empty() ? "Loaded" : n, 12);
        }
        return (flagOf(ctx, ParamId::freeze) ? std::string("Frozen  ") : (choiceText(ctx, ParamId::source) + "  ")) +
               choiceText(ctx, ParamId::kitHit);
    }
    case Focus::fusion: {
        const int midi = static_cast<int>(std::lround(m.get(ParamId::targetNote)));
        std::string line = hba::core::midiNoteName(midi) + "  " + choiceText(ctx, ParamId::carrierTone);
        if (choiceOf(ctx, ParamId::chordMode) != 0)
            line += " \xc2\xb7 " + choiceText(ctx, ParamId::chordMode);
        return line;
    }
    case Focus::filter:
        return choiceText(ctx, ParamId::filterModel) + "  " + hzText(m.get(ParamId::filterCutoff));
    case Focus::space:
        return pct(m.get(ParamId::spaceMix)) + "  " + m.format(ParamId::spaceDecay, m.get(ParamId::spaceDecay));
    case Focus::output:
        return pct(m.get(ParamId::mix)) + (flagOf(ctx, ParamId::mixLock) ? " lock  " : " mix  ") +
               m.format(ParamId::outputGain, m.get(ParamId::outputGain));
    default:
        return {};
    }
}

// Tactile toggle pill (supports pure momentary hold for FIRE, or clean latch toggle for LATCH/TOUCH/FREEZE/REV).
class PillToggle final : public Panel {
  public:
    PillToggle(Context& ctx, ParamId id, const char* label, unsigned activeCol, bool pureMomentary = false)
        : Panel(ctx), id_(id), label_(label), activeCol_(activeCol), pureMomentary_(pureMomentary) {}

    ~PillToggle() override { releaseMomentary(); }

    void tick() override {
        if (!isDrawing())
            return;
        const float v = context_.model.get(id_);
        const bool on = v >= 0.5f;
        const bool changed = (on != on_) || hover_.step(context_.dt, 0.08f) || glow_.step(context_.dt, 0.09f);
        on_ = on;
        glow_.target = on ? 1.0f : 0.0f;
        if (changed)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const float r = px(4.0f);
        const float g = glow_.value;
        const float h = hover_.value;
        const unsigned bg = hba::ui::colour::lerpArgb(t.inkA(0.05f + 0.04f * h),
                                                      hba::ui::colour::withAlpha(activeCol_, 0.24f + 0.08f * h), g);
        const unsigned border = hba::ui::colour::lerpArgb(t.inkA(0.14f + 0.14f * h), activeCol_, g);
        canvas.setColor(bg);
        canvas.roundedRectangle(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r);
        canvas.setColor(border);
        canvas.roundedRectangleBorder(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r, 1.0f);

        // Status LED dot
        const float dotR = px(2.3f);
        const float dotX = px(6.5f);
        const float dotY = height() * 0.5f;
        canvas.setColor(hba::ui::colour::lerpArgb(t.inkA(0.28f), activeCol_, g));
        canvas.circle(dotX - dotR, dotY - dotR, dotR * 2.0f);

        const unsigned ink = hba::ui::colour::lerpArgb(t.inkA(0.68f + 0.20f * h), t.ink, g);
        canvas.setColor(ink);
        canvas.text(label_, hba::kit::font(context_, 9.0f, Weight::semibold), visage::Font::kCenter, px(9.0f), 0.0f,
                    width() - px(11.0f), height());
    }

    void mouseEnter(const visage::MouseEvent&) override { hover_.target = 1.0f; }
    void mouseExit(const visage::MouseEvent&) override { hover_.target = 0.0f; }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.isRightButton()) {
            hba::kit::showControlMenu(context_, *this, static_cast<int>(id_), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        auto& m = context_.model;
        if (pureMomentary_) {
            if (!holding_) {
                holding_ = true;
                m.begin(id_);
                m.set(id_, 1.0f);
            }
        } else {
            m.begin(id_);
            m.set(id_, m.get(id_) >= 0.5f ? 0.0f : 1.0f);
            m.end(id_);
        }
        redraw();
    }

    void mouseUp(const visage::MouseEvent&) override { releaseMomentary(); }

  private:
    void releaseMomentary() {
        if (!holding_)
            return;
        holding_ = false;
        context_.model.set(id_, 0.0f);
        context_.model.end(id_);
        redraw();
    }

    ParamId id_;
    const char* label_;
    unsigned activeCol_;
    bool pureMomentary_ = false;
    bool holding_ = false;
    bool on_ = false;
    Smooth hover_{0.0f};
    Smooth glow_{0.0f};
};

// Click/wheel pill for choice parameters (zero double-click reset so live rapid stepping stays smooth!).
class CyclePill final : public Panel {
  public:
    CyclePill(Context& ctx, ParamId id, const char* prefix = nullptr, unsigned accentCol = 0,
              std::function<void()> onStepped = {})
        : Panel(ctx), id_(id), prefix_(prefix), accentCol_(accentCol), onStepped_(std::move(onStepped)) {}

    void setCustomLabel(std::function<std::string()> fn) { customLabel_ = std::move(fn); }
    void setOnAltClick(std::function<bool()> fn) { altClick_ = std::move(fn); }

    void tick() override {
        if (!isDrawing())
            return;
        const int cur = choiceOf(context_, id_);
        const std::string lbl = customLabel_ ? customLabel_() : std::string{};
        const bool changed = (cur != lastChoice_) || (lbl != lastCustom_) || hover_.step(context_.dt, 0.08f);
        lastChoice_ = cur;
        lastCustom_ = lbl;
        if (changed)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const float r = px(4.0f);
        const float h = hover_.value;
        const unsigned tint = accentCol_ != 0 ? accentCol_ : t.accent;
        canvas.setColor(t.inkA(0.045f + 0.045f * h));
        canvas.roundedRectangle(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r);
        canvas.setColor(hba::ui::colour::lerpArgb(t.inkA(0.14f), tint, 0.35f * h));
        canvas.roundedRectangleBorder(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r, 1.0f);

        std::string label = customLabel_ ? customLabel_() : choiceText(context_, id_);
        if (label.empty())
            label = choiceText(context_, id_);
        if (prefix_ != nullptr && prefix_[0] != '\0')
            label = std::string(prefix_) + " " + label;
        canvas.setColor(t.inkA(0.76f + 0.20f * h));
        canvas.text(label, hba::kit::font(context_, 9.4f, Weight::medium), visage::Font::kCenter, px(4.0f), 0.0f,
                    width() - px(8.0f), height());
    }

    void mouseEnter(const visage::MouseEvent&) override { hover_.target = 1.0f; }
    void mouseExit(const visage::MouseEvent&) override { hover_.target = 0.0f; }

    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        if (altClick_ && altClick_())
            return;
        step(e.isShiftDown() ? -1 : 1);
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (hba::kit::WheelSteps::notches(e) == 0.0f)
            return false;
        const int dir = wheelSteps_.step(e);
        if (dir == 0)
            return true;
        auto& m = context_.model;
        const int count = std::max(1, static_cast<int>(m.param(id_).choices.size()));
        const int next = (choiceOf(context_, id_) + dir + count) % count;
        m.beginNudge(id_);
        m.set(id_, static_cast<float>(next));
        m.end(id_);
        if (onStepped_)
            onStepped_();
        redraw();
        return true;
    }

  private:
    hba::kit::WheelSteps wheelSteps_{*this};
    void step(int dir) {
        auto& m = context_.model;
        const int count = std::max(1, static_cast<int>(m.param(id_).choices.size()));
        const int next = (choiceOf(context_, id_) + dir + count) % count;
        m.begin(id_);
        m.set(id_, static_cast<float>(next));
        m.end(id_);
        if (onStepped_)
            onStepped_();
        redraw();
    }

    ParamId id_;
    const char* prefix_;
    unsigned accentCol_;
    std::function<void()> onStepped_;
    std::function<std::string()> customLabel_;
    std::function<bool()> altClick_;
    int lastChoice_ = -1;
    std::string lastCustom_;
    Smooth hover_{0.0f};
};

// Compact drag-out export pill (WAV or MIDI): pre-renders WAV on hover so drag into Live is instant!
class ExportPill final : public Panel {
  public:
    ExportPill(Context& ctx, const char* label, unsigned tint, std::function<hba::kit::DragOut::Status()> statusFn,
               std::function<void()> prepareFn, std::function<void()> dragFn)
        : Panel(ctx), label_(label), tint_(tint), statusFn_(std::move(statusFn)), prepareFn_(std::move(prepareFn)),
          dragFn_(std::move(dragFn)) {}

    void tick() override {
        if (!isDrawing())
            return;
        const auto st = statusFn_ ? statusFn_() : hba::kit::DragOut::Status{true, false, false, {}};
        const bool changed = (st.ready != last_.ready) || (st.working != last_.working) ||
                             (st.failed != last_.failed) || hover_.step(context_.dt, 0.08f);
        last_ = st;
        if (changed)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const float r = px(3.5f);
        const float h = hover_.value;
        const unsigned bg =
            last_.ready ? hba::ui::colour::withAlpha(tint_, 0.11f + 0.10f * h) : t.inkA(0.045f + 0.045f * h);
        const unsigned border =
            last_.working ? apexColour()
                          : (last_.ready ? hba::ui::colour::lerpArgb(hba::ui::colour::withAlpha(tint_, 0.45f), tint_, h)
                                         : t.inkA(0.14f + 0.14f * h));
        canvas.setColor(bg);
        canvas.roundedRectangle(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r);
        canvas.setColor(border);
        canvas.roundedRectangleBorder(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r, 1.0f);

        const unsigned dotCol = last_.working ? apexColour() : (last_.ready ? tint_ : t.inkA(0.32f));
        const float dotR = px(2.0f);
        canvas.setColor(dotCol);
        canvas.circle(px(5.5f) - dotR, height() * 0.5f - dotR, dotR * 2.0f);

        canvas.setColor(t.inkA(0.72f + 0.24f * h));
        canvas.text(label_, hba::kit::font(context_, 8.2f, Weight::semibold), visage::Font::kCenter, px(8.0f), 0.0f,
                    width() - px(10.0f), height());
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hover_.target = 1.0f;
        if (prepareFn_)
            prepareFn_();
    }
    void mouseExit(const visage::MouseEvent&) override { hover_.target = 0.0f; }

    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        pressed_ = true;
        dragged_ = false;
        pressAt_ = e.position;
        if (prepareFn_)
            prepareFn_();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!pressed_ || dragged_)
            return;
        const float dx = e.position.x - pressAt_.x;
        const float dy = e.position.y - pressAt_.y;
        if (dx * dx + dy * dy >= px(4.0f) * px(4.0f)) {
            // A phrase the press set rendering is dragged out as soon as it is ready.
            if (const auto status = statusFn_(); !status.ready) {
                if (!status.failed && prepareFn_)
                    prepareFn_();
                return;
            }
            dragged_ = true;
            pressed_ = false;
            redraw();
#if defined(__linux__)
            hba::ui::releasePointerForFileDrag(*this, e);
#endif
            if (dragFn_)
                dragFn_();
        }
    }

    void mouseUp(const visage::MouseEvent&) override {
        if (pressed_ && !dragged_ && prepareFn_)
            prepareFn_();
        pressed_ = false;
        dragged_ = false;
    }

  private:
    const char* label_;
    unsigned tint_;
    std::function<hba::kit::DragOut::Status()> statusFn_;
    std::function<void()> prepareFn_;
    std::function<void()> dragFn_;
    hba::kit::DragOut::Status last_{};
    visage::Point pressAt_{};
    bool pressed_ = false;
    bool dragged_ = false;
    Smooth hover_{0.0f};
};

// Target Pitch pill right in the Stage header: drag vertically or scroll wheel to step semitones cleanly!
class PitchPill final : public Panel {
  public:
    explicit PitchPill(Context& ctx) : Panel(ctx) {}
    ~PitchPill() override { finishDrag(); }

    void tick() override {
        if (!isDrawing())
            return;
        const float cur = context_.model.get(ParamId::targetNote);
        const bool changed = (std::abs(cur - lastVal_) > 0.005f) || hover_.step(context_.dt, 0.08f);
        lastVal_ = cur;
        if (changed)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const float r = px(4.0f);
        const float h = hover_.value;
        const unsigned bg = hba::ui::colour::withAlpha(crimsonColour(), 0.14f + 0.10f * h);
        const unsigned border =
            hba::ui::colour::lerpArgb(hba::ui::colour::withAlpha(crimsonColour(), 0.55f), crimsonColour(), h);
        canvas.setColor(bg);
        canvas.roundedRectangle(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r);
        canvas.setColor(border);
        canvas.roundedRectangleBorder(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r, 1.0f);

        const float midi = context_.model.get(ParamId::targetNote);
        const std::string txt = "PITCH " + context_.model.format(ParamId::targetNote, midi);
        canvas.setColor(t.ink);
        canvas.text(txt, hba::kit::font(context_, 9.4f, Weight::semibold), visage::Font::kCenter, px(4.0f), 0.0f,
                    width() - px(8.0f), height());
    }

    void mouseEnter(const visage::MouseEvent&) override { hover_.target = 1.0f; }
    void mouseExit(const visage::MouseEvent&) override { hover_.target = 0.0f; }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.isRightButton()) {
            hba::kit::showControlMenu(context_, *this, static_cast<int>(ParamId::targetNote), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        dragging_ = true;
        moved_ = false;
        dragStartY_ = e.position.y;
        dragStartVal_ = context_.model.get(ParamId::targetNote);
        context_.model.begin(ParamId::targetNote);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!dragging_)
            return;
        const float dy = dragStartY_ - e.position.y;
        if (std::abs(dy) > 2.5f)
            moved_ = true;
        const float step = e.isShiftDown() ? 0.05f : 0.25f;
        float next = std::clamp(dragStartVal_ + dy * step, 24.0f, 84.0f);
        if (!e.isShiftDown())
            next = std::round(next);
        context_.model.set(ParamId::targetNote, next);
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!dragging_)
            return;
        if (!moved_) {
            const float cur = std::round(context_.model.get(ParamId::targetNote));
            const float next = std::clamp(cur + (e.isShiftDown() ? -1.0f : 1.0f), 24.0f, 84.0f);
            context_.model.set(ParamId::targetNote, next);
        }
        finishDrag();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (hba::kit::WheelSteps::notches(e) == 0.0f)
            return false;
        const int by = wheelSteps_.step(e);
        if (by == 0)
            return true;
        const float next =
            std::clamp(std::round(context_.model.get(ParamId::targetNote)) + static_cast<float>(by), 24.0f, 84.0f);
        context_.model.beginNudge(ParamId::targetNote);
        context_.model.set(ParamId::targetNote, next);
        context_.model.end(ParamId::targetNote);
        redraw();
        return true;
    }

  private:
    hba::kit::WheelSteps wheelSteps_{*this};
    void finishDrag() {
        if (!dragging_)
            return;
        dragging_ = false;
        context_.model.end(ParamId::targetNote);
    }

    float lastVal_ = -1.0f;
    bool dragging_ = false;
    bool moved_ = false;
    float dragStartY_ = 0.0f;
    float dragStartVal_ = 41.0f;
    Smooth hover_{0.0f};
};

// Left Hero: Playable Ballistic Trajectory Canvas with direct handles, Touch Play, HUD & WAV/MIDI drag-out.
class BallisticHero final : public Panel {
  public:
    BallisticHero(Context& ctx, std::shared_ptr<Pictured> pictured)
        : Panel(ctx), pictured_(std::move(pictured)), fireBtn_(ctx, ParamId::fire, "FIRE", crimsonColour(), true),
          latchBtn_(ctx, ParamId::latch, "LATCH", apexColour(), false),
          touchBtn_(ctx, ParamId::touchPlay, "TOUCH", crimsonColour(), false),
          freezeBtn_(ctx, ParamId::freeze, "FREEZE", fusionColour(), false),
          revBtn_(ctx, ParamId::reverse, "REV", fusionColour(), false),
          shapePill_(ctx, ParamId::shape, nullptr, crimsonColour()),
          trigPill_(ctx, ParamId::trigger, nullptr, fusionColour()),
          spanPill_(ctx, ParamId::span, nullptr, apexColour()), pitchPill_(ctx),
          wavPill_(
              ctx, "WAV \xe2\x86\x97", fusionColour(), [&ctx] { return ctx.model.wavExportStatus(); },
              [&ctx] { ctx.model.renderPhraseWav(); }, [&ctx] { ctx.model.dragPhraseWav(); }),
          midiPill_(
              ctx, "MIDI \xe2\x86\x97", apexColour(), [] { return hba::kit::DragOut::Status{true, false, false, {}}; },
              {}, [&ctx] { ctx.model.dragPhraseMidi(); }),
          touch_(ctx.model, touchPlaySetup(), fireWhilePressed(ctx)) {
        addChild(&fireBtn_);
        addChild(&latchBtn_);
        addChild(&touchBtn_);
        addChild(&freezeBtn_);
        addChild(&revBtn_);
        addChild(&shapePill_);
        addChild(&trigPill_);
        addChild(&spanPill_);
        addChild(&pitchPill_);
        addChild(&wavPill_);
        addChild(&midiPill_);
    }

    ~BallisticHero() override { endActiveDrag(); }

    void resized() override {
        const float h = px(20.0f);
        const float y = px(8.0f);
        float x = px(12.0f);
        const float gap = px(5.0f);

        fireBtn_.setBounds(x, y, px(50.0f), h);
        x += px(50.0f) + gap;
        latchBtn_.setBounds(x, y, px(56.0f), h);
        x += px(56.0f) + gap;
        touchBtn_.setBounds(x, y, px(56.0f), h);
        x += px(56.0f) + gap;
        freezeBtn_.setBounds(x, y, px(60.0f), h);
        x += px(60.0f) + gap;
        revBtn_.setBounds(x, y, px(44.0f), h);

        float rx = width() - px(12.0f);
        const float pw = px(80.0f);
        rx -= pw;
        pitchPill_.setBounds(rx, y, pw, h);
        rx -= gap + px(64.0f);
        spanPill_.setBounds(rx, y, px(64.0f), h);
        rx -= gap + px(72.0f);
        trigPill_.setBounds(rx, y, px(72.0f), h);
        rx -= gap + px(68.0f);
        shapePill_.setBounds(rx, y, px(68.0f), h);

        // Bottom-right WAV & MIDI drag-out badges aligned cleanly under Beat 1
        const float exH = px(15.5f);
        const float exY = height() - px(19.0f);
        const float midiW = px(52.0f);
        const float wavW = px(52.0f);
        midiPill_.setBounds(width() - px(12.0f) - midiW, exY, midiW, exH);
        wavPill_.setBounds(width() - px(12.0f) - midiW - px(5.0f) - wavW, exY, wavW, exH);
    }

    void tick() override {
        touch_.sync();
        if (!isDrawing())
            return;
        const auto& e = context_.model.visuals().engine;
        const float pk = pictured_->key();
        const bool animHover = hover_.step(context_.dt, 0.08f);
        const float liveKey = e.phraseActive ? (e.phraseProgress * 1000.0f + e.fusion * 37.0f) : 0.0f;
        const bool liveChanged = (std::abs(liveKey - lastLiveKey_) > 0.01f) || (e.phraseActive != lastPhraseActive_);
        const bool changed = (pk != lastPicKey_) || animHover || liveChanged || (hoverHandle_ != lastHoverHandle_);
        lastPicKey_ = pk;
        lastLiveKey_ = liveKey;
        lastPhraseActive_ = e.phraseActive;
        lastHoverHandle_ = hoverHandle_;
        if (changed)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const Pictures& now = pictured_->now();
        const Pictures& rest = pictured_->rest();
        const auto& e = context_.model.visuals().engine;
        const float r = px(6.0f);

        // Elevated dark-chrome instrument cavity
        canvas.setColor(t.field);
        canvas.roundedRectangle(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r);
        canvas.setColor(t.inkA(0.11f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r, 1.0f);
        hline(canvas, px(12.0f), px(35.0f), width() - px(24.0f), 1.0f, t.inkA(0.06f));

        const PlotRect pr = plotRect();
        const auto hzToY = [&](float hz) {
            const float u = kTrajAxis.unit(std::clamp(hz, kTrajLowHz, kTrajHighHz));
            return pr.b - u * pr.h;
        };
        const auto uToX = [&](float u) { return pr.l + std::clamp(u, 0.0f, 1.0f) * pr.w; };

        // Subtle fusion zone wash above 30 Hz temporal-fusion threshold
        const float y30 = hzToY(30.0f);
        canvas.setColor(
            hba::ui::colour::withAlpha(fusionColour(), 0.045f + 0.06f * (e.phraseActive ? e.fusion : 0.0f)));
        canvas.rectangle(pr.l, pr.t, pr.w, std::max(0.0f, y30 - pr.t));

        // Horizontal frequency guides
        constexpr std::array<std::pair<float, const char*>, 4> kGuides{
            {{4.0f, "4 Hz"}, {10.0f, "10 Hz"}, {100.0f, "100 Hz"}, {440.0f, "440 Hz"}}};
        for (const auto& [hz, lbl] : kGuides) {
            const float gy = hzToY(hz);
            hline(canvas, pr.l, gy, pr.w, 1.0f, t.inkA(0.055f));
            canvas.setColor(t.inkA(0.32f));
            canvas.text(lbl, hba::kit::font(context_, 8.2f, Weight::regular), visage::Font::kRight, px(2.0f),
                        gy - px(6.0f), pr.l - px(8.0f), px(12.0f));
        }

        // Subtle pitch note guide ticks along right edge when dragging Target Pitch
        if (dragMode_ == DragMode::pitch || hoverHandle_ == 3) {
            constexpr std::array<int, 7> kNotes{36, 41, 48, 53, 60, 67, 72};
            for (int midi : kNotes) {
                const float ny = hzToY(static_cast<float>(hba::dsp::midiToHz(static_cast<double>(midi))));
                hline(canvas, pr.r - px(26.0f), ny, px(26.0f), 1.0f, hba::ui::colour::withAlpha(apexColour(), 0.30f));
                canvas.setColor(hba::ui::colour::withAlpha(apexColour(), 0.65f));
                canvas.text(hba::core::midiNoteName(midi), hba::kit::font(context_, 7.6f, Weight::medium),
                            visage::Font::kRight, pr.r - px(52.0f), ny - px(5.5f), px(22.0f), px(11.0f));
            }
        }

        // Glowing 30 Hz Temporal-Fusion Horizon (dashed)
        const float dashW = px(6.0f);
        const float gapW = px(4.0f);
        canvas.setColor(hba::ui::colour::withAlpha(fusionColour(), 0.58f));
        for (float dx = pr.l; dx < pr.r; dx += dashW + gapW) {
            const float seg = std::min(dashW, pr.r - dx);
            canvas.rectangle(dx, y30 - 0.5f, seg, 1.2f);
        }
        canvas.setColor(fusionColour());
        canvas.text("30 Hz FUSION", hba::kit::font(context_, 8.4f, Weight::semibold), visage::Font::kLeft,
                    pr.l + px(6.0f), y30 - px(13.0f), px(96.0f), px(12.0f));

        // Vertical beat/quarter grid subdivisions
        for (int k = 1; k < 4; ++k) {
            const float gx = uToX(static_cast<float>(k) * 0.25f);
            vline(canvas, gx, pr.t, pr.h, 1.0f, t.inkA(0.05f));
        }

        // Solved Hit Pillars scaled by Ballistic Dynamics contour (crescendo ramps up; gravity bounce decays down!)
        const float pillarFloor = pr.b;
        for (int i = 0; i < now.traj.hitCount; ++i) {
            const float hu = now.traj.hitU[static_cast<std::size_t>(i)];
            const float hx = uToX(hu);
            const int idx = std::clamp(static_cast<int>(std::lround(hu * (hba::dsp::BallisticPreview::kPoints - 1))), 0,
                                       hba::dsp::BallisticPreview::kPoints - 1);
            const float rateHz = now.traj.hz[static_cast<std::size_t>(idx)];
            const float fAmt = static_cast<float>(hba::dsp::fusionAmountForHz(rateHz));
            const float hy = hzToY(rateHz);
            const float dynScale = static_cast<float>(
                std::clamp(ballisticDynamicsGain(static_cast<double>(hu), now.dynamics), 0.14, 1.22));
            const bool passed = e.phraseActive && (hu <= e.phraseProgress);
            const float distPlay = e.phraseActive ? std::abs(hu - e.phraseProgress) : 1.0f;
            const float flash = e.phraseActive ? std::max(0.0f, 1.0f - distPlay * 14.0f) : 0.0f;

            const unsigned col = hba::ui::colour::lerpArgb(
                hba::ui::colour::withAlpha(crimsonColour(), (0.26f + 0.36f * fAmt) * (0.45f + 0.55f * dynScale)),
                apexColour(), flash);
            canvas.setColor(passed ? hba::ui::colour::lerpArgb(crimsonColour(), apexColour(), flash) : col);
            const float rawTop = lerp(pillarFloor - px(18.0f), hy, 0.28f + 0.32f * fAmt);
            const float pillarH = std::max(px(4.0f), (pillarFloor - rawTop) * dynScale);
            canvas.segment(hx, pillarFloor, hx, pillarFloor - pillarH, std::max(1.0f, px(1.3f + 0.9f * flash)), true);
        }

        // Continuous ballistic trajectory curve + oscillating fused bass waveform ribbon above 30 Hz
        const float thick = std::max(1.6f, px(2.3f));
        for (int i = 1; i < hba::dsp::BallisticPreview::kPoints; ++i) {
            const float u0 = static_cast<float>(i - 1) / static_cast<float>(hba::dsp::BallisticPreview::kPoints - 1);
            const float u1 = static_cast<float>(i) / static_cast<float>(hba::dsp::BallisticPreview::kPoints - 1);
            const float f0 = now.traj.hz[static_cast<std::size_t>(i - 1)];
            const float f1 = now.traj.hz[static_cast<std::size_t>(i)];
            const float fus = static_cast<float>(hba::dsp::fusionAmountForHz(0.5 * (f0 + f1)));
            const float x0 = uToX(u0), y0 = hzToY(f0);
            const float x1 = uToX(u1), y1 = hzToY(f1);

            if (fus > 0.15f) {
                const float amp = px(5.5f) * fus * (e.phraseActive ? (1.0f + 0.45f * e.fusion) : 0.85f);
                const float ph0 = u0 * 92.0f + (e.phraseActive ? e.phraseProgress * 28.0f : 0.0f);
                const float ph1 = u1 * 92.0f + (e.phraseActive ? e.phraseProgress * 28.0f : 0.0f);
                const float w0 = std::sin(ph0) * amp;
                const float w1 = std::sin(ph1) * amp;
                canvas.setColor(hba::ui::colour::withAlpha(fusionColour(), 0.42f * fus));
                canvas.segment(x0, y0 + w0, x1, y1 + w1, std::max(1.0f, px(1.2f)), true);
            }

            const unsigned lineCol = hba::ui::colour::lerpArgb(crimsonColour(), t.ink, 0.22f * fus);
            canvas.setColor(lineCol);
            canvas.segment(x0, y0, x1, y1, thick, true);
        }

        // Locked BEAT 1 boundary vertical bar on right edge
        const bool landingFlash = e.phraseActive && e.phraseProgress > 0.92f;
        canvas.setColor(landingFlash ? apexColour() : hba::ui::colour::withAlpha(crimsonColour(), 0.72f));
        canvas.segment(pr.r, pr.t, pr.r, pr.b, px(landingFlash ? 2.8f : 2.0f), true);

        // Live animated playhead during performance
        if (e.phraseActive) {
            const float pxPos = uToX(e.phraseProgress);
            const float pyPos = hzToY(e.instHz);
            vline(canvas, pxPos, pr.t, pr.h, px(1.4f), hba::ui::colour::withAlpha(apexColour(), 0.50f));
            canvas.setColor(apexColour());
            canvas.circle(pxPos - px(4.5f), pyPos - px(4.5f), px(9.0f));
        }

        // Three direct interactive handles: Start Rate (left), Apex x Curve (middle), Target Pitch (right)
        const auto startPt = startHandlePos(rest, pr);
        const auto apexPt = apexHandlePos(rest, pr);
        const auto pitchPt = pitchHandlePos(rest, pr);

        if (dragMode_ != DragMode::none) {
            const visage::Point activePt =
                dragMode_ == DragMode::start ? startPt : (dragMode_ == DragMode::pitch ? pitchPt : apexPt);
            hline(canvas, pr.l, activePt.y, pr.w, 1.0f, t.inkA(0.11f));
            vline(canvas, activePt.x, pr.t, pr.h, 1.0f, t.inkA(0.11f));
        }

        drawHandle(canvas, startPt, "START", fusionColour(), hoverHandle_ == 1 || dragMode_ == DragMode::start);
        drawHandle(canvas, apexPt, "CURVE", crimsonColour(), hoverHandle_ == 2 || dragMode_ == DragMode::apexCurve);
        drawHandle(canvas, pitchPt, hba::core::midiNoteName(static_cast<int>(std::lround(rest.targetNote))).c_str(),
                   apexColour(), hoverHandle_ == 3 || dragMode_ == DragMode::pitch);

        // Floating precision cursor HUD pill while dragging any handle
        if (dragMode_ != DragMode::none) {
            char hud[96];
            visage::Point anchor = apexPt;
            if (dragMode_ == DragMode::start) {
                anchor = startPt;
                std::snprintf(hud, sizeof hud, "START %s  \xc2\xb7  %s",
                              choiceText(context_, ParamId::startRate).c_str(), hzText(rest.startHz).c_str());
            } else if (dragMode_ == DragMode::pitch) {
                anchor = pitchPt;
                std::snprintf(hud, sizeof hud, "%s  \xc2\xb7  %s  \xc2\xb7  N=%d",
                              hba::core::midiNoteName(static_cast<int>(std::lround(rest.targetNote))).c_str(),
                              hzText(rest.targetHz).c_str(), rest.traj.totalHits);
            } else {
                std::snprintf(hud, sizeof hud, "APEX %d%%  \xc2\xb7  CURVE %+d%%  \xc2\xb7  N=%d",
                              static_cast<int>(std::lround(rest.apex * 100.0)),
                              static_cast<int>(std::lround(rest.curve * 100.0)), rest.traj.totalHits);
            }
            const float hudW = px(176.0f);
            const float hudH = px(18.0f);
            const float hudX = std::clamp(anchor.x - hudW * 0.5f, pr.l + px(4.0f), pr.r - hudW - px(4.0f));
            const float hudY = (anchor.y - hudH - px(14.0f) > pr.t + px(2.0f)) ? (anchor.y - hudH - px(14.0f))
                                                                               : (anchor.y + px(14.0f));
            canvas.setColor(t.bgA(0.92f));
            canvas.roundedRectangle(hudX, hudY, hudW, hudH, px(4.0f));
            canvas.setColor(hba::ui::colour::withAlpha(crimsonColour(), 0.65f));
            canvas.roundedRectangleBorder(hudX, hudY, hudW, hudH, px(4.0f), 1.0f);
            canvas.setColor(t.ink);
            canvas.text(hud, hba::kit::font(context_, 8.4f, Weight::semibold), visage::Font::kCenter, hudX, hudY, hudW,
                        hudH);
        }

        // Bottom caption strip inside hero (leaves clean room on right for WAV & MIDI drag pills)
        char footer[144];
        const char* relTag = (now.release == ReleaseMode::snap)
                                 ? "   \xc2\xb7   B1 SNAP"
                                 : ((now.release == ReleaseMode::ring) ? "   \xc2\xb7   B1 RING" : "");
        std::snprintf(footer, sizeof footer,
                      "N = %d HITS   \xc2\xb7   %s \xe2\x86\x92 %s (%s)   \xc2\xb7   LOCK \xc2\xb1%.2f ms%s",
                      now.traj.totalHits, hzText(now.startHz).c_str(),
                      hba::core::midiNoteName(static_cast<int>(std::lround(now.targetNote))).c_str(),
                      hzText(now.targetHz).c_str(), static_cast<double>(e.landingErrMs), relTag);
        canvas.setColor(t.inkA(0.56f));
        canvas.text(footer, hba::kit::font(context_, 8.6f, Weight::medium), visage::Font::kLeft, pr.l, pr.b + px(4.0f),
                    pr.w - px(118.0f), px(14.0f));
    }

    void mouseEnter(const visage::MouseEvent&) override { hover_.target = 1.0f; }
    void mouseExit(const visage::MouseEvent&) override {
        hover_.target = 0.0f;
        hoverHandle_ = 0;
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = takesPress(e.position) ? hitTestHandle(e.position) : 0;
        if (h != hoverHandle_) {
            hoverHandle_ = h;
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.position.y < px(36.0f) || e.position.y > height() - px(21.0f))
            return;
        if (e.shouldTriggerPopup()) {
            const int hit = hitTestHandle(e.position);
            if (hit == 1) {
                const ParamId rate =
                    choiceOf(context_, ParamId::startRate) == 6 ? ParamId::startHz : ParamId::startRate;
                return hba::kit::showControlMenu(context_, *this, static_cast<int>(rate), e.position);
            }
            if (hit == 3)
                return hba::kit::showControlMenu(context_, *this, static_cast<int>(ParamId::targetNote), e.position);
            return hba::kit::showAxesMenu(context_, *this, static_cast<int>(ParamId::apex),
                                          static_cast<int>(ParamId::curve), e.position);
        }
        if (!e.isLeftButton())
            return;
        endActiveDrag();
        if (!takesPress(e.position))
            return;

        const int hit = hitTestHandle(e.position);
        if (hit == 1) {
            dragMode_ = DragMode::start;
            if (choiceOf(context_, ParamId::startRate) == 6)
                context_.model.begin(ParamId::startHz);
            else
                context_.model.begin(ParamId::startRate);
        } else if (hit == 3) {
            dragMode_ = DragMode::pitch;
            context_.model.begin(ParamId::targetNote);
        } else {
            dragMode_ = DragMode::apexCurve;
            context_.model.beginPair(ParamId::apex, ParamId::curve);
        }

        touch_.press();
        applyDrag(e.position, e.isShiftDown());
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragMode_ == DragMode::none)
            return;
        applyDrag(e.position, e.isShiftDown());
    }

    void mouseUp(const visage::MouseEvent&) override { endActiveDrag(); }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const float turn = hba::kit::WheelSteps::notches(e);
        if (e.position.y < px(36.0f) || turn == 0.0f)
            return false;
        const int hit = hitTestHandle(e.position);
        auto& m = context_.model;
        if (hit == 3) {
            const int by = wheelSteps_.step(e);
            if (by == 0)
                return true;
            const float next =
                std::clamp(std::round(m.get(ParamId::targetNote)) + static_cast<float>(by), 24.0f, 84.0f);
            m.beginNudge(ParamId::targetNote);
            m.set(ParamId::targetNote, next);
            m.end(ParamId::targetNote);
        } else if (e.isShiftDown()) {
            const float next = std::clamp(m.get(ParamId::dynamics) + turn * 0.10f, -1.0f, 1.0f);
            m.beginNudge(ParamId::dynamics);
            m.set(ParamId::dynamics, next);
            m.end(ParamId::dynamics);
        } else {
            const float next = std::clamp(m.get(ParamId::curve) + turn * 0.08f, -1.0f, 1.0f);
            m.beginNudge(ParamId::curve);
            m.set(ParamId::curve, next);
            m.end(ParamId::curve);
        }
        redraw();
        return true;
    }

  private:
    hba::kit::WheelSteps wheelSteps_{*this};
    struct PlotRect {
        float l, t, w, h, r, b;
    };

    PlotRect plotRect() const {
        const float l = px(48.0f);
        const float t = px(44.0f);
        const float r = width() - px(22.0f);
        const float b = height() - px(22.0f);
        return {l, t, std::max(10.0f, r - l), std::max(10.0f, b - t), r, b};
    }

    // The handles are drawn, found and dragged where the values rest, clear of what a note's modulation adds.
    visage::Point startHandlePos(const Pictures& now, const PlotRect& pr) const {
        const float u = kTrajAxis.unit(std::clamp(static_cast<float>(now.startHz), kTrajLowHz, kTrajHighHz));
        return {pr.l + px(4.0f), pr.b - u * pr.h};
    }

    visage::Point pitchHandlePos(const Pictures& now, const PlotRect& pr) const {
        const float u = kTrajAxis.unit(std::clamp(static_cast<float>(now.targetHz), kTrajLowHz, kTrajHighHz));
        const float x = (now.shape == Shape::rebound) ? (pr.l + pr.w * 0.14f) : (pr.r - px(6.0f));
        return {x, pr.b - u * pr.h};
    }

    visage::Point apexHandlePos(const Pictures& now, const PlotRect& pr) const {
        const float ax = std::clamp(static_cast<float>(now.apex), 0.15f, 0.85f);
        const float uY = 0.5f + 0.42f * std::clamp(static_cast<float>(now.curve), -1.0f, 1.0f);
        return {pr.l + ax * pr.w, pr.b - uY * pr.h};
    }

    static constexpr float kHandleR = 6.5f;

    // In the plot, or on the part of a handle drawn past its edge.
    bool takesPress(visage::Point at) const {
        const PlotRect pr = plotRect();
        return (at.x >= pr.l && at.x <= pr.r && at.y >= pr.t && at.y <= pr.b) || handleWithin(at, px(kHandleR)) != 0;
    }

    int hitTestHandle(visage::Point p) const { return handleWithin(p, px(18.0f)); }

    int handleWithin(visage::Point p, float rad) const {
        const PlotRect pr = plotRect();
        const Pictures& rest = pictured_->rest();
        const auto dist2 = [](visage::Point a, visage::Point b) {
            const float dx = a.x - b.x, dy = a.y - b.y;
            return dx * dx + dy * dy;
        };
        if (dist2(p, pitchHandlePos(rest, pr)) <= rad * rad)
            return 3;
        if (dist2(p, startHandlePos(rest, pr)) <= rad * rad)
            return 1;
        if (dist2(p, apexHandlePos(rest, pr)) <= rad * rad)
            return 2;
        return 0;
    }

    void drawHandle(visage::Canvas& canvas, visage::Point p, const char* tag, unsigned col, bool active) const {
        const float rad = px(active ? kHandleR : 5.0f);
        if (active) {
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.25f));
            canvas.circle(p.x - rad * 1.9f, p.y - rad * 1.9f, rad * 3.8f);
        }
        canvas.setColor(context_.theme.bg);
        canvas.circle(p.x - rad, p.y - rad, rad * 2.0f);
        canvas.setColor(col);
        canvas.ring(p.x - rad, p.y - rad, rad * 2.0f, px(2.0f));
        if (active && dragMode_ == DragMode::none) {
            canvas.setColor(context_.theme.ink);
            canvas.text(tag, hba::kit::font(context_, 8.2f, Weight::semibold), visage::Font::kCenter, p.x - px(26.0f),
                        p.y - rad - px(14.0f), px(52.0f), px(12.0f));
        }
    }

    void applyDrag(visage::Point p, bool fine) {
        const PlotRect pr = plotRect();
        const float ux = std::clamp((p.x - pr.l) / pr.w, 0.0f, 1.0f);
        const float uy = std::clamp((pr.b - p.y) / pr.h, 0.0f, 1.0f);
        auto& m = context_.model;

        if (dragMode_ == DragMode::start) {
            const double hz = static_cast<double>(kTrajAxis.value(uy));
            if (choiceOf(context_, ParamId::startRate) == 6) {
                m.set(ParamId::startHz, m.throughRoutes(ParamId::startHz, std::clamp(hz, 2.0, 28.0)));
            } else {
                const double bpm = pictured_->rest().bpm;
                int best = 0;
                double bestErr = 1.0e9;
                for (int k = 0; k < 6; ++k) {
                    const double divHz = choices::startRatePerBeat[static_cast<std::size_t>(k)] * (bpm / 60.0);
                    const double err = std::abs(std::log(divHz) - std::log(std::max(hz, 1.0)));
                    if (err < bestErr) {
                        bestErr = err;
                        best = k;
                    }
                }
                m.set(ParamId::startRate, static_cast<float>(best));
            }
        } else if (dragMode_ == DragMode::pitch) {
            const double hz = static_cast<double>(kTrajAxis.value(uy));
            const double cents = static_cast<double>(m.restParams()[ParamId::fineTune]);
            const double midi = std::clamp(hba::dsp::hzToMidi(std::max(hz, 16.0)) - 0.01 * cents, 24.0, 84.0);
            const float note = m.throughRoutes(ParamId::targetNote, midi);
            m.set(ParamId::targetNote, fine ? note : std::round(note));
        } else if (dragMode_ == DragMode::apexCurve) {
            const double ap = std::clamp(static_cast<double>(ux), 0.15, 0.85);
            const double cv = std::clamp((static_cast<double>(uy) - 0.5) / 0.42, -1.0, 1.0);
            m.set(ParamId::apex, m.throughRoutes(ParamId::apex, ap));
            m.set(ParamId::curve, m.throughRoutes(ParamId::curve, cv));
        }
        redraw();
    }

    void endActiveDrag() {
        auto& m = context_.model;
        touch_.release();
        if (dragMode_ == DragMode::none)
            return;
        if (dragMode_ == DragMode::start) {
            if (choiceOf(context_, ParamId::startRate) == 6)
                m.end(ParamId::startHz);
            else
                m.end(ParamId::startRate);
        } else if (dragMode_ == DragMode::pitch) {
            m.end(ParamId::targetNote);
        } else if (dragMode_ == DragMode::apexCurve) {
            m.endPair(ParamId::apex, ParamId::curve);
        }
        dragMode_ = DragMode::none;
    }

    enum class DragMode { none, start, apexCurve, pitch };

    std::shared_ptr<Pictured> pictured_;
    PillToggle fireBtn_, latchBtn_, touchBtn_, freezeBtn_, revBtn_;
    CyclePill shapePill_, trigPill_, spanPill_;
    PitchPill pitchPill_;
    ExportPill wavPill_, midiPill_;

    DragMode dragMode_ = DragMode::none;
    int hoverHandle_ = 0;
    int lastHoverHandle_ = 0;
    float lastPicKey_ = -1.0f;
    float lastLiveKey_ = -1.0f;
    bool lastPhraseActive_ = false;
    Smooth hover_{0.0f};
    hba::kit::TouchAudition touch_;
};

// Right Hero: Live/Sample/Kit Waveform (with Last-4 Hit History, Load, Pin & Audition) + 2D Fusion Pad.
class FusionCoreHero final : public Panel {
  public:
    FusionCoreHero(Context& ctx, std::shared_ptr<Pictured> pictured)
        : Panel(ctx), pictured_(std::move(pictured)), sourcePill_(ctx, ParamId::source, nullptr, fusionColour()),
          kitPill_(ctx, ParamId::kitHit, nullptr, apexColour(), [&ctx] { ctx.model.auditionHit(); }),
          tonePill_(ctx, ParamId::carrierTone, nullptr, crimsonColour()),
          touch_(ctx.model, touchPlaySetup(), fireWhilePressed(ctx)) {
        kitPill_.setCustomLabel([&ctx] {
            if (static_cast<SourceMode>(choiceOf(ctx, ParamId::source)) == SourceMode::sample) {
                if (ctx.model.hasUserSample()) {
                    const std::string n = ctx.model.userSampleName();
                    return truncateLabel(n.empty() ? "Sample" : n, 11);
                }
                return std::string("Load sample\xe2\x80\xa6");
            }
            return choiceText(ctx, ParamId::kitHit);
        });
        kitPill_.setOnAltClick([&ctx] {
            if (static_cast<SourceMode>(choiceOf(ctx, ParamId::source)) == SourceMode::sample) {
                ctx.model.browseUserSample();
                return true;
            }
            return false;
        });
        addChild(&sourcePill_);
        addChild(&kitPill_);
        addChild(&tonePill_);
    }

    ~FusionCoreHero() override { endDrag(); }

    void resized() override {
        const float y = px(8.0f);
        const float h = px(20.0f);
        const float pad = px(12.0f);
        const float gap = px(6.0f);
        const float w = (width() - pad * 2.0f - gap * 2.0f) / 3.0f;
        sourcePill_.setBounds(pad, y, w, h);
        kitPill_.setBounds(pad + w + gap, y, w, h);
        tonePill_.setBounds(pad + (w + gap) * 2.0f, y, w, h);
    }

    void tick() override {
        touch_.sync();
        if (!isDrawing())
            return;
        const auto& e = context_.model.visuals().engine;
        const float pk = pictured_->key();
        const bool dragDrop = context_.model.fileDragActive();
        const float liveKey = (e.active ? (e.fusion * 100.0f + e.subCorr * 17.0f) : 0.0f) + e.hitWave[0] * 31.0f +
                              static_cast<float>(e.activeHitSlot * 7 + e.lockedHitSlot * 13 + e.hitSlotCount * 23 +
                                                 e.activeSourceKind * 41);
        const bool anim = hover_.step(context_.dt, 0.08f);
        const bool changed = (pk != lastPicKey_) || (std::abs(liveKey - lastLiveKey_) > 0.02f) ||
                             (e.capturedLive != lastCaptured_) || (dragDrop != lastDragDrop_) || anim;
        lastPicKey_ = pk;
        lastLiveKey_ = liveKey;
        lastCaptured_ = e.capturedLive;
        lastDragDrop_ = dragDrop;
        if (changed)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const Pictures& now = pictured_->now();
        const Pictures& rest = pictured_->rest();
        const auto& e = context_.model.visuals().engine;
        const float r = px(6.0f);

        canvas.setColor(t.field);
        canvas.roundedRectangle(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r);
        canvas.setColor(t.inkA(0.11f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, width() - 1.0f, height() - 1.0f, r, 1.0f);
        hline(canvas, px(12.0f), px(35.0f), width() - px(24.0f), 1.0f, t.inkA(0.06f));

        // Upper strip: Active Transient Waveform (Live / Sample / Kit) + Last-4 Hit Chips + Load / Pin
        const Rect waveR = waveRect();
        const bool dropHover = context_.model.fileDragActive();
        canvas.setColor(dropHover ? hba::ui::colour::withAlpha(crimsonColour(), 0.14f) : t.bg);
        canvas.roundedRectangle(waveR.x, waveR.y, waveR.w, waveR.h, px(4.0f));
        if (dropHover) {
            canvas.setColor(crimsonColour());
            canvas.roundedRectangleBorder(waveR.x, waveR.y, waveR.w, waveR.h, px(4.0f), px(1.5f));
        }
        const float midY = waveR.y + waveR.h * 0.5f;
        hline(canvas, waveR.x, midY, waveR.w, 1.0f, t.inkA(0.06f));

        // Determine active source presentation
        const bool isLive = (e.activeSourceKind == 1 && e.capturedLive);
        const bool isSample = (e.activeSourceKind == 2 && context_.model.hasUserSample());
        const unsigned waveCol = isLive ? fusionColour() : (isSample ? crimsonColour() : apexColour());

        // Draw 64-bin transient envelope
        const float binW = waveR.w / static_cast<float>(TelemetrySnapshot::kWaveBins);
        for (int b = 0; b < TelemetrySnapshot::kWaveBins; ++b) {
            const float amp = std::clamp(e.hitWave[static_cast<std::size_t>(b)], 0.0f, 1.0f);
            const float bh = std::max(1.0f, amp * waveR.h * 0.44f);
            canvas.setColor(hba::ui::colour::withAlpha(waveCol, 0.35f + 0.50f * amp));
            canvas.rectangle(waveR.x + static_cast<float>(b) * binW + 0.5f, midY - bh, std::max(1.0f, binW - 1.0f),
                             bh * 2.0f);
        }

        // Hit Offset start bar + PSOLA grain window overlay
        const GrainSpan grain = grainSpan(now.captureStartMs, now.grainWidth);
        canvas.setColor(hba::ui::colour::withAlpha(crimsonColour(), 0.14f));
        canvas.rectangle(waveR.x + grain.start * waveR.w, waveR.y, grain.length * waveR.w, waveR.h);
        vline(canvas, waveR.x + grainSpan(rest.captureStartMs, rest.grainWidth).start * waveR.w, waveR.y, waveR.h,
              px(1.8f), crimsonColour());

        if (dropHover) {
            canvas.setColor(t.ink);
            canvas.text("DROP AN AUDIO FILE", hba::kit::font(context_, 8.6f, Weight::semibold), visage::Font::kCenter,
                        waveR.x, waveR.y, waveR.w, waveR.h);
        } else {
            // Top-left clickable Audition badge with crisp vector play triangle
            const Rect audR = auditionBadgeRect(waveR);
            canvas.setColor(t.bgA(0.80f));
            canvas.roundedRectangle(audR.x, audR.y, audR.w, audR.h, px(3.0f));
            const unsigned badgeCol = isLive ? fusionColour() : (isSample ? crimsonColour() : t.inkA(0.76f));
            canvas.setColor(badgeCol);
            const float tx = audR.x + px(5.5f);
            const float ty = audR.y + audR.h * 0.5f;
            canvas.triangle(tx, ty - px(2.8f), tx + px(4.6f), ty, tx, ty + px(2.8f));
            const char* srcLbl = isLive ? "LIVE" : (isSample ? "SAMPLE" : "KIT");
            canvas.text(srcLbl, hba::kit::font(context_, 7.8f, Weight::semibold), visage::Font::kLeft,
                        audR.x + px(13.0f), audR.y, audR.w - px(15.0f), audR.h);

            // Top-right LOAD button + offset readout
            const Rect loadR = loadBadgeRect(waveR);
            canvas.setColor(t.bgA(0.82f));
            canvas.roundedRectangle(loadR.x, loadR.y, loadR.w, loadR.h, px(3.0f));
            canvas.setColor(t.inkA(0.22f));
            canvas.roundedRectangleBorder(loadR.x, loadR.y, loadR.w, loadR.h, px(3.0f), 1.0f);
            canvas.setColor(t.inkA(0.82f));
            canvas.text("LOAD", hba::kit::font(context_, 7.6f, Weight::semibold), visage::Font::kCenter, loadR.x,
                        loadR.y, loadR.w, loadR.h);

            const Rect offsetR = offsetReadoutRect(waveR);
            canvas.setColor(t.bgA(0.76f));
            canvas.roundedRectangle(offsetR.x, offsetR.y, offsetR.w, offsetR.h, px(3.0f));
            canvas.setColor(t.inkA(0.68f));
            canvas.text(msText(now.captureStartMs), hba::kit::font(context_, 7.8f, Weight::regular),
                        visage::Font::kCenter, offsetR.x, offsetR.y, offsetR.w, offsetR.h);

            // Bottom-left Last-4 Hit History chips + PIN button when Live/Auto source has captured hits
            const bool showLiveHistory =
                (e.hitSlotCount > 0) && (now.source == SourceMode::automatic || now.source == SourceMode::live);
            if (showLiveHistory) {
                for (int s = 0; s < 4; ++s) {
                    const Rect chip = hitSlotRect(waveR, s);
                    const bool active = (e.activeHitSlot == s);
                    const bool locked = (e.lockedHitSlot == s);
                    const float pk = e.hitSlotPeaks[static_cast<std::size_t>(s)];
                    canvas.setColor(locked
                                        ? hba::ui::colour::withAlpha(apexColour(), 0.28f)
                                        : (active ? hba::ui::colour::withAlpha(fusionColour(), 0.25f) : t.bgA(0.76f)));
                    canvas.roundedRectangle(chip.x, chip.y, chip.w, chip.h, px(2.5f));
                    canvas.setColor(locked ? apexColour()
                                           : (active ? fusionColour() : t.inkA(pk > 0.01f ? 0.24f : 0.09f)));
                    canvas.roundedRectangleBorder(chip.x, chip.y, chip.w, chip.h, px(2.5f), 1.0f);
                    char num[4];
                    std::snprintf(num, sizeof num, "%d", s + 1);
                    canvas.setColor(pk > 0.01f ? t.ink : t.inkA(0.32f));
                    canvas.text(num, hba::kit::font(context_, 7.6f, Weight::semibold), visage::Font::kCenter, chip.x,
                                chip.y, chip.w, chip.h);
                }
                const Rect pinR = pinBadgeRect(waveR);
                canvas.setColor(t.bgA(0.80f));
                canvas.roundedRectangle(pinR.x, pinR.y, pinR.w, pinR.h, px(2.5f));
                canvas.setColor(hba::ui::colour::withAlpha(fusionColour(), 0.50f));
                canvas.roundedRectangleBorder(pinR.x, pinR.y, pinR.w, pinR.h, px(2.5f), 1.0f);
                canvas.setColor(fusionColour());
                canvas.text("PIN", hba::kit::font(context_, 7.4f, Weight::semibold), visage::Font::kCenter, pinR.x,
                            pinR.y, pinR.w, pinR.h);
            }
        }

        // Lower box: 2D Filter Cutoff (X) x Fusion Carrier (Y) Sculpt Pad
        const Rect padR = padRect();
        canvas.setColor(t.bg);
        canvas.roundedRectangle(padR.x, padR.y, padR.w, padR.h, px(4.0f));
        canvas.setColor(t.inkA(0.09f));
        canvas.roundedRectangleBorder(padR.x, padR.y, padR.w, padR.h, px(4.0f), 1.0f);

        // Subtle grid
        hline(canvas, padR.x, padR.y + padR.h * 0.5f, padR.w, 1.0f, t.inkA(0.055f));
        vline(canvas, padR.x + padR.w * 0.5f, padR.y, padR.h, 1.0f, t.inkA(0.055f));

        // Soft glowing radial energy halo + tightening harmonic phase-lock ring at Cutoff x Fusion
        const auto [pxDot, pyDot] = dotAt(rest);
        const auto [pxNow, pyNow] = dotAt(now);

        hline(canvas, padR.x, pyDot, padR.w, 1.0f, hba::ui::colour::withAlpha(crimsonColour(), 0.22f));
        vline(canvas, pxDot, padR.y, padR.h, 1.0f, hba::ui::colour::withAlpha(crimsonColour(), 0.22f));

        const float liveFus = e.phraseActive ? std::clamp(e.fusion, 0.0f, 1.0f) : 0.0f;
        const float halo = px(18.0f + 12.0f * (e.phraseActive ? liveFus : 0.25f));
        canvas.setColor(hba::ui::colour::withAlpha(crimsonColour(), 0.16f + 0.14f * hover_.value));
        canvas.circle(pxNow - halo, pyNow - halo, halo * 2.0f);

        // Harmonic phase-lock ring tightens crisply onto the dot as Fusion crosses 30 Hz
        const float lockRad = px(16.0f - 7.5f * liveFus);
        canvas.setColor(hba::ui::colour::withAlpha(fusionColour(), 0.18f + 0.62f * liveFus));
        canvas.ring(pxNow - lockRad, pyNow - lockRad, lockRad * 2.0f, px(1.2f + 0.7f * liveFus));

        const float dotR = px(kDotR);
        canvas.setColor(t.bg);
        canvas.circle(pxDot - dotR, pyDot - dotR, dotR * 2.0f);
        canvas.setColor(crimsonColour());
        canvas.ring(pxDot - dotR, pyDot - dotR, dotR * 2.0f, px(2.0f));

        // Sub Anchor vertical bar on right inside edge of pad
        const float subH = std::clamp(static_cast<float>(now.subLevel), 0.0f, 1.0f) * (padR.h - px(16.0f));
        canvas.setColor(hba::ui::colour::withAlpha(fusionColour(), 0.65f));
        canvas.roundedRectangle(padR.x + padR.w - px(7.0f), padR.y + padR.h - px(8.0f) - subH, px(3.0f), subH,
                                px(1.5f));

        canvas.setColor(t.inkA(0.42f));
        canvas.text("CUTOFF \xc3\x97 FUSION", hba::kit::font(context_, 7.8f, Weight::semibold), visage::Font::kLeft,
                    padR.x + px(6.0f), padR.y + px(4.0f), px(120.0f), px(11.0f));
        canvas.text("WHEEL: SUB", hba::kit::font(context_, 7.8f, Weight::regular), visage::Font::kRight,
                    padR.x + padR.w - px(82.0f), padR.y + px(4.0f), px(72.0f), px(11.0f));

        // Footer: Live Fusion %, Sub Mono Correlation, Cutoff & active Chord badge
        char status[112];
        if (now.chord != ChordMode::mono) {
            std::snprintf(status, sizeof status, "FUS %d%%  \xc2\xb7  %s  \xc2\xb7  SUB %.2f  \xc2\xb7  %s",
                          static_cast<int>(std::lround(liveFus * 100.0f)),
                          choiceText(context_, ParamId::chordMode).c_str(), static_cast<double>(e.subCorr),
                          hzText(now.filterCutoffHz).c_str());
        } else {
            std::snprintf(status, sizeof status, "FUSION %d%%   \xc2\xb7   SUB %s %.2f   \xc2\xb7   %s",
                          static_cast<int>(std::lround(liveFus * 100.0f)), now.subLock ? "MONO" : "WIDE",
                          static_cast<double>(e.subCorr), hzText(now.filterCutoffHz).c_str());
        }
        canvas.setColor(t.inkA(0.56f));
        canvas.text(status, hba::kit::font(context_, 8.5f, Weight::medium), visage::Font::kLeft, padR.x,
                    height() - px(18.0f), padR.w, px(14.0f));
    }

    void mouseEnter(const visage::MouseEvent&) override { hover_.target = 1.0f; }
    void mouseExit(const visage::MouseEvent&) override { hover_.target = 0.0f; }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.position.y < px(36.0f))
            return;
        const Rect wr = waveRect();
        if (e.shouldTriggerPopup()) {
            if (e.position.y <= wr.y + wr.h)
                return hba::kit::showControlMenu(context_, *this, static_cast<int>(ParamId::captureStart), e.position);
            return hba::kit::showAxesMenu(context_, *this, static_cast<int>(ParamId::filterCutoff),
                                          static_cast<int>(ParamId::fusionDrive), e.position);
        }
        if (!e.isLeftButton())
            return;
        endDrag();
        if (contains(wr, e.position)) {
            // Check compact action badges inside waveform strip first
            if (contains(auditionBadgeRect(wr), e.position)) {
                context_.model.auditionHit();
                return;
            }
            if (contains(loadBadgeRect(wr), e.position)) {
                context_.model.browseUserSample();
                return;
            }
            if (contains(offsetReadoutRect(wr), e.position))
                return;
            const auto& eng = context_.model.visuals().engine;
            const auto srcMode = static_cast<SourceMode>(choiceOf(context_, ParamId::source));
            if (eng.hitSlotCount > 0 && (srcMode == SourceMode::automatic || srcMode == SourceMode::live)) {
                for (int s = 0; s < 4; ++s) {
                    if (contains(hitSlotRect(wr, s), e.position)) {
                        const int nextSlot = (eng.lockedHitSlot == s) ? -1 : s;
                        context_.model.selectHitSlot(nextSlot);
                        context_.model.auditionHit();
                        redraw();
                        return;
                    }
                }
                if (contains(pinBadgeRect(wr), e.position)) {
                    context_.model.pinLiveCapture();
                    redraw();
                    return;
                }
            }
            drag_ = Drag::offset;
            context_.model.begin(ParamId::captureStart);
            applyOffset(e.position);
        } else if (padTakesPress(e.position)) {
            if (e.repeatClickCount() >= 2 && !flagOf(context_, ParamId::touchPlay)) {
                auto& m = context_.model;
                m.beginPair(ParamId::filterCutoff, ParamId::fusionDrive);
                m.set(ParamId::filterCutoff, spec(ParamId::filterCutoff).def);
                m.set(ParamId::fusionDrive, spec(ParamId::fusionDrive).def);
                m.endPair(ParamId::filterCutoff, ParamId::fusionDrive);
                redraw();
                return;
            }
            drag_ = Drag::pad;
            context_.model.beginPair(ParamId::filterCutoff, ParamId::fusionDrive);
            touch_.press();
            applyPad(e.position);
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (drag_ == Drag::offset)
            applyOffset(e.position);
        else if (drag_ == Drag::pad)
            applyPad(e.position);
    }

    void mouseUp(const visage::MouseEvent&) override { endDrag(); }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const float turn = hba::kit::WheelSteps::notches(e);
        if (e.position.y < px(36.0f) || turn == 0.0f)
            return false;
        auto& m = context_.model;
        if (e.position.y <= waveRect().y + waveRect().h + px(4.0f)) {
            const float next = std::clamp(m.get(ParamId::grainWidth) + turn * 0.10f, 0.50f, 2.50f);
            m.beginNudge(ParamId::grainWidth);
            m.set(ParamId::grainWidth, next);
            m.end(ParamId::grainWidth);
        } else {
            const float next = std::clamp(m.get(ParamId::subLevel) + turn * 0.06f, 0.0f, 1.0f);
            m.beginNudge(ParamId::subLevel);
            m.set(ParamId::subLevel, next);
            m.end(ParamId::subLevel);
        }
        redraw();
        return true;
    }

  private:
    struct Rect {
        float x, y, w, h;
    };

    static bool contains(const Rect& r, visage::Point p) {
        return p.x >= r.x && p.x <= r.x + r.w && p.y >= r.y && p.y <= r.y + r.h;
    }

    Rect waveRect() const { return {px(12.0f), px(42.0f), width() - px(24.0f), px(56.0f)}; }
    Rect padRect() const { return {px(12.0f), px(106.0f), width() - px(24.0f), height() - px(128.0f)}; }

    static constexpr float kDotR = 5.5f;

    visage::Point dotAt(const Pictures& now) const {
        const Rect pad = padRect();
        const float cxU = kFreqAxis.unit(static_cast<float>(now.filterCutoffHz));
        const float cyU = std::clamp(static_cast<float>(now.fusionDrive), 0.0f, 1.0f);
        return {pad.x + cxU * pad.w, pad.y + (1.0f - cyU) * pad.h};
    }

    // On the pad, or on the part of the dot drawn past its edge.
    bool padTakesPress(visage::Point at) const {
        const auto [x, y] = dotAt(pictured_->rest());
        return contains(padRect(), at) || std::hypot(at.x - x, at.y - y) <= px(kDotR);
    }

    Rect auditionBadgeRect(const Rect& wr) const { return {wr.x + px(4.0f), wr.y + px(3.0f), px(54.0f), px(13.0f)}; }
    Rect loadBadgeRect(const Rect& wr) const {
        return {wr.x + wr.w - px(40.0f), wr.y + px(3.0f), px(36.0f), px(13.0f)};
    }
    Rect offsetReadoutRect(const Rect& wr) const {
        const Rect load = loadBadgeRect(wr);
        const float w = px(40.0f);
        return {load.x - w - px(4.0f), load.y, w, load.h};
    }
    Rect hitSlotRect(const Rect& wr, int idx) const {
        const float w = px(15.0f);
        const float h = px(13.0f);
        return {wr.x + px(4.0f) + static_cast<float>(idx) * (w + px(3.0f)), wr.y + wr.h - h - px(3.0f), w, h};
    }
    Rect pinBadgeRect(const Rect& wr) const {
        const float h = px(13.0f);
        return {wr.x + px(4.0f) + 4.0f * px(18.0f) + px(2.0f), wr.y + wr.h - h - px(3.0f), px(28.0f), h};
    }

    void applyOffset(visage::Point p) {
        const Rect wr = waveRect();
        const double u =
            std::clamp(static_cast<double>(p.x - wr.x) / std::max(1.0, static_cast<double>(wr.w)), 0.0, 1.0);
        const double ms = std::clamp(static_cast<double>(kHitAxis.value(static_cast<float>(u))), 0.0, kMaxHitOffsetMs);
        context_.model.set(ParamId::captureStart, context_.model.throughRoutes(ParamId::captureStart, ms));
        redraw();
    }

    void applyPad(visage::Point p) {
        const Rect pr = padRect();
        const float ux = std::clamp((p.x - pr.x) / std::max(1.0f, pr.w), 0.0f, 1.0f);
        const float uy = std::clamp(1.0f - (p.y - pr.y) / std::max(1.0f, pr.h), 0.0f, 1.0f);
        const double hz = static_cast<double>(kFreqAxis.value(ux));
        auto& m = context_.model;
        m.set(ParamId::filterCutoff, m.throughRoutes(ParamId::filterCutoff, hz));
        m.set(ParamId::fusionDrive, m.throughRoutes(ParamId::fusionDrive, uy));
        redraw();
    }

    void endDrag() {
        touch_.release();
        if (drag_ == Drag::offset)
            context_.model.end(ParamId::captureStart);
        else if (drag_ == Drag::pad)
            context_.model.endPair(ParamId::filterCutoff, ParamId::fusionDrive);
        drag_ = Drag::none;
    }

    enum class Drag { none, offset, pad };

    std::shared_ptr<Pictured> pictured_;
    CyclePill sourcePill_, kitPill_, tonePill_;
    Drag drag_ = Drag::none;
    float lastPicKey_ = -1.0f;
    float lastLiveKey_ = -1.0f;
    bool lastCaptured_ = false;
    bool lastDragDrop_ = false;
    Smooth hover_{0.0f};
    hba::kit::TouchAudition touch_;
};

std::vector<int> stageSources() {
    std::vector<int> list;
    for (int m = 0; m < kModCount; ++m)
        list.push_back(static_cast<int>(modulatorSource(m)));
    for (const auto s : {ModSource::fusion, ModSource::env, ModSource::key, ModSource::bend, ModSource::wheel,
                         ModSource::slide, ModSource::pressure})
        list.push_back(static_cast<int>(s));
    list.push_back(hba::kit::kNoSource);
    return list;
}

// Full Stage container: header telemetry + source strip + Ballistic Hero + Fusion Core Hero + 6 Live Stations.
class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx), pictured_(std::make_shared<Pictured>(ctx)), sourceStrip_(ctx, stageSources()),
          ballisticHero_(ctx, pictured_), fusionCore_(ctx, pictured_) {
        addChild(&sourceStrip_);
        addChild(&ballisticHero_);
        addChild(&fusionCore_);
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const Focus f = st.focus;
            const char* label = st.name;
            auto spot =
                std::make_unique<Hotspot>(ctx, [label] { return std::string(label); }, [&ctx, f] { ctx.setFocus(f); });
            spot->setRow(&spotRow_);
            addChild(spot.get());
            spotRow_.push_back(spot.get());
            spots_.push_back(std::move(spot));
        }
    }

    void resized() override {
        const float stripW = std::min(px(kStageW - 420.0f), sourceStrip_.contentWidth() + px(6.0f));
        sourceStrip_.setBounds(px(kMarginX + kStageW) - stripW, px(12.0f), stripW, px(26.0f));
        ballisticHero_.setBounds(px(kTrajX), px(kHeroY), px(kTrajW), px(kHeroH));
        fusionCore_.setBounds(px(kCoreX), px(kHeroY), px(kCoreW), px(kHeroH));

        const float slotW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i) {
            spots_[static_cast<std::size_t>(i)]->setBounds(px(kMarginX) + static_cast<float>(i) * slotW, px(kMiniY),
                                                           slotW, px(98.0f));
        }
    }

    void tick() override {
        if (!isDrawing())
            return;
        const float pk = pictured_->key();
        const int f = static_cast<int>(context_.focus);
        const auto& e = context_.model.visuals().engine;
        const float liveKey = e.active ? (e.outPeakL * 50.0f + e.fusion * 31.0f) : 0.0f;
        bool anim = false;
        for (int i = 0; i < kStationCount; ++i) {
            stationHover_[static_cast<std::size_t>(i)].target = (hoverStation_ == i) ? 1.0f : 0.0f;
            if (stationHover_[static_cast<std::size_t>(i)].step(context_.dt, 0.08f))
                anim = true;
        }
        const bool changed =
            (pk != lastPicKey_) || (f != lastFocus_) || (std::abs(liveKey - lastLiveKey_) > 0.02f) || anim;
        lastPicKey_ = pk;
        lastFocus_ = f;
        lastLiveKey_ = liveKey;
        if (changed)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const Pictures& now = pictured_->now();
        const auto& e = context_.model.visuals().engine;

        canvas.setColor(t.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());

        // Top-left live trajectory summary
        char head[128];
        std::snprintf(head, sizeof head, "%s  \xc2\xb7  %s  \xc2\xb7  %s \xe2\x86\x92 %s (%s)  \xc2\xb7  N=%d",
                      choiceText(context_, ParamId::shape).c_str(), choiceText(context_, ParamId::span).c_str(),
                      hzText(now.startHz).c_str(),
                      hba::core::midiNoteName(static_cast<int>(std::lround(now.targetNote))).c_str(),
                      hzText(now.targetHz).c_str(), now.traj.totalHits);
        caps(canvas, context_, head, px(kMarginX), px(18.0f), px(16.0f), 0.72f, 9.6f);

        // Six live-preview stations below the heroes
        const float slotW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool selected = (context_.focus == st.focus);
            const float hov = stationHover_[static_cast<std::size_t>(i)].value;
            const float x = px(kMarginX) + static_cast<float>(i) * slotW;
            const float innerX = x + px(6.0f);
            const float innerW = slotW - px(12.0f);

            if (selected || hov > 0.01f) {
                canvas.setColor(t.inkA(selected ? 0.055f : 0.032f * hov));
                canvas.roundedRectangle(x + px(2.0f), px(kMiniY - 2.0f), slotW - px(4.0f), px(98.0f), px(5.0f));
            }

            drawStationMini(canvas, i, innerX, px(kMiniY + 2.0f), innerW, px(kMiniH - 4.0f), now, e, selected);

            // Accent active hairline
            hline(canvas, innerX, px(kStationLine), innerW, selected ? px(1.8f) : 1.0f,
                  selected ? crimsonColour() : t.inkA(0.11f + 0.14f * hov));

            caps(canvas, context_, st.name, innerX, px(kStationLine + 6.0f), px(14.0f),
                 selected ? 0.96f : (0.58f + 0.24f * hov), 9.4f);

            canvas.setColor(t.inkA(selected ? 0.72f : 0.42f));
            canvas.text(stationValue(context_, st.focus), hba::kit::font(context_, 9.4f, Weight::regular),
                        visage::Font::kLeft, innerX, px(kStationLine + 21.0f), innerW, px(16.0f));
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int s = stationAt(e.position);
        if (s != hoverStation_) {
            hoverStation_ = s;
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override { hoverStation_ = -1; }

    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        const int s = stationAt(e.position);
        if (s >= 0 && s < kStationCount) {
            context_.setFocus(kStations[static_cast<std::size_t>(s)].focus);
            redraw();
        }
    }

  private:
    int stationAt(visage::Point p) const {
        if (p.y < px(kMiniY) || p.y > px(kMiniY + 98.0f))
            return -1;
        const float rel = p.x - px(kMarginX);
        if (rel < 0.0f || rel >= px(kStageW))
            return -1;
        const float slotW = px(kStageW / static_cast<float>(kStationCount));
        return std::clamp(static_cast<int>(rel / slotW), 0, kStationCount - 1);
    }

    void drawStationMini(visage::Canvas& canvas, int idx, float x, float y, float w, float h, const Pictures& now,
                         const TelemetrySnapshot& e, bool selected) {
        const unsigned col = selected ? crimsonColour() : context_.theme.inkA(0.45f);
        const unsigned sec = selected ? fusionColour() : context_.theme.inkA(0.25f);

        if (idx == 0) {
            const float y30 = y + h * (1.0f - kTrajAxis.unit(30.0f));
            hline(canvas, x, y30, w, 1.0f, hba::ui::colour::withAlpha(fusionColour(), 0.35f));
            for (int k = 2; k < hba::dsp::BallisticPreview::kPoints; k += 2) {
                const float u0 =
                    static_cast<float>(k - 2) / static_cast<float>(hba::dsp::BallisticPreview::kPoints - 1);
                const float u1 = static_cast<float>(k) / static_cast<float>(hba::dsp::BallisticPreview::kPoints - 1);
                const float y0 = y + h * (1.0f - kTrajAxis.unit(std::clamp(now.traj.hz[static_cast<std::size_t>(k - 2)],
                                                                           kTrajLowHz, kTrajHighHz)));
                const float y1 = y + h * (1.0f - kTrajAxis.unit(std::clamp(now.traj.hz[static_cast<std::size_t>(k)],
                                                                           kTrajLowHz, kTrajHighHz)));
                canvas.setColor(col);
                canvas.segment(x + u0 * w, y0, x + u1 * w, y1, px(1.5f), true);
            }
        } else if (idx == 1) {
            const float mid = y + h * 0.5f;
            const int bars = 32;
            const float bw = w / static_cast<float>(bars);
            for (int b = 0; b < bars; ++b) {
                const float amp = e.hitWave[static_cast<std::size_t>(b * 2)];
                const float bh = std::max(1.0f, amp * h * 0.45f);
                canvas.setColor(col);
                canvas.rectangle(x + static_cast<float>(b) * bw, mid - bh, std::max(1.0f, bw - 1.0f), bh * 2.0f);
            }
        } else if (idx == 2) {
            const float bw = (w - px(16.0f)) / 8.0f;
            for (int k = 0; k < 8; ++k) {
                const float amp = now.carrierHarmonics[static_cast<std::size_t>(k)] *
                                  static_cast<float>(0.35 + 0.65 * now.fusionDrive);
                const float bh = std::max(px(2.0f), amp * h * 0.85f);
                canvas.setColor(k == 0 ? sec : col);
                canvas.roundedRectangle(x + static_cast<float>(k) * bw + px(2.0f), y + h - bh,
                                        std::max(px(2.0f), bw - px(4.0f)), bh, px(1.0f));
            }
        } else if (idx == 3) {
            // The box runs past the thumbnail, so that a line along its edge keeps its width.
            const float pad = px(2.0f), tall = h + 2.0f * pad;
            if (filterLine_.numPoints() != kCurvePoints)
                filterLine_.setNumPoints(kCurvePoints);
            for (int k = 0; k < kCurvePoints; ++k)
                filterLine_[k] = (pad + (1.0f - dbUnit(now.filterRestDb[static_cast<std::size_t>(k)])) * h) / tall;
            canvas.setColor(col);
            canvas.graphLine(filterLine_, x, y - pad, w, tall, px(1.5f));
        } else if (idx == 4) {
            const float decayNorm = std::clamp(static_cast<float>(now.spaceDecayMs) / 3600.0f, 0.05f, 1.0f);
            for (int k = 1; k <= 24; ++k) {
                const float u0 = static_cast<float>(k - 1) / 24.0f;
                const float u1 = static_cast<float>(k) / 24.0f;
                const float a0 =
                    std::exp(-u0 * (3.8f / (0.25f + decayNorm))) * static_cast<float>(0.25 + 0.75 * now.spaceMix);
                const float a1 =
                    std::exp(-u1 * (3.8f / (0.25f + decayNorm))) * static_cast<float>(0.25 + 0.75 * now.spaceMix);
                canvas.setColor(sec);
                canvas.segment(x + u0 * w, y + h - a0 * h * 0.85f, x + u1 * w, y + h - a1 * h * 0.85f, px(1.5f), true);
            }
        } else {
            const auto& v = context_.model.visuals();
            const auto bar = [&](float db, float row) {
                canvas.setColor(context_.theme.inkA(0.10f));
                canvas.rectangle(x, y + row, w, px(3.0f));
                canvas.setColor(col);
                canvas.rectangle(x, y + row, w * std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f), px(3.0f));
            };
            bar(v.peakDbLeft, h * 0.28f);
            bar(v.peakDbRight, h * 0.64f);
        }
    }

    std::shared_ptr<Pictured> pictured_;
    hba::kit::SourceStrip sourceStrip_;
    BallisticHero ballisticHero_;
    FusionCoreHero fusionCore_;
    visage::GraphData filterLine_;
    std::vector<std::unique_ptr<Hotspot>> spots_;
    std::vector<Hotspot*> spotRow_;
    std::array<Smooth, kStationCount> stationHover_{};
    int hoverStation_ = -1;
    float lastPicKey_ = -1.0f;
    int lastFocus_ = -1;
    float lastLiveKey_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace rc::ui
