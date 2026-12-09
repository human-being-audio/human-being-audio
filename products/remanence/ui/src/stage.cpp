// SPDX-License-Identifier: AGPL-3.0-or-later
// Remanence's playable stage:
//   - Top row: Live tape/dub summary on the left, Modulation source strip on the right.
//   - Left hero: Interactive 4-Head Tape Transport & Dub Echo Timeline:
//       * Tactile top pills: SEND THROW, FREEZE, BRAKE (tap to latch, press-and-hold > 220 ms for
//         momentary performance trigger!), and TAPE BUS.
//       * Direct transport strip between reels: SYNC toggle, TIME/DIV drag/scroll pill, PATTERN
//         cycle pill, and ROUTING cycle pill — full timing control without leaving the Stage.
//       * Twin spinning magnetic reels: press-and-hold on either reel to thumb-brake the capstan!
//       * 4 playback heads H1..H4: 2D draggable (horizontal = delay time / beat division in both
//         Free and Sync modes, vertical = head level), quick-click to punch a head on/off like a
//         Space Echo switch, scroll wheel to mix, double-click to reset, right-click for mod menu.
//       * Open timeline drag: 2D Delay Time / Division (X) x Dub Feedback (Y).
//   - Right hero: Live Jiles-Atherton Ferromagnetic B-H Hysteresis Loop:
//       * Clickable/scrollable Formulation (Ferric/Chrome/Metal/Worn) and Speed (3.75..30 IPS)
//         pills right in the header.
//       * 2D draggable Drive x Bias plane with precision hover crosshairs, scroll-wheel Drive,
//         double-click reset, live magnetic flux dot (H, M), and live FLUX knee meter.
//   - Bottom strip: Five clickable stations (Tape, Heads, Dub Loop, Tone, Output) with live
//     mini-pictures, smooth hover pills, active accent bar, and keyboard/screen-reader Hotspots.
#include "panels.h"
#include "pictures.h"

#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

namespace rm::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::Hotspot;
using hba::kit::Trace;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kHeroY = 50.0f, kHeroH = 242.0f;
constexpr float kTransportX = kMarginX, kTransportW = 736.0f;
constexpr float kBhX = kTransportX + kTransportW + 16.0f, kBhW = kMarginX + kStageW - kBhX;
constexpr float kMiniY = 304.0f, kMiniH = 44.0f, kStationLine = 358.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Tape", Focus::tape},
    {"Heads", Focus::heads},
    {"Dub Loop", Focus::dub},
    {"Tone", Focus::tone},
    {"Output", Focus::output},
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

// Map a desired base tap time (ms) at current host BPM to the nearest musical beat division index (0..11).
int nearestBeatIndex(double baseMs, double bpm) {
    const double safeBpm = std::clamp(bpm, 20.0, 400.0);
    const double targetLog = std::log(std::clamp(baseMs, 15.0, 2400.0));
    int best = 0;
    double bestErr = 1.0e9;
    for (std::size_t i = 0; i < choices::headBeatQuarters.size(); ++i) {
        const double beatMs = std::clamp(choices::headBeatQuarters[i] * (60000.0 / safeBpm), 20.0, 2000.0);
        const double err = std::abs(std::log(beatMs) - targetLog);
        if (err < bestErr) {
            bestErr = err;
            best = static_cast<int>(i);
        }
    }
    return best;
}

// Set base delay timing cleanly in either Tempo Sync (beat division) or Free (ms) mode.
void applyBaseTiming(Context& ctx, double baseMs) {
    if (flagOf(ctx, ParamId::headSync)) {
        const double bpm = std::max(20.0, static_cast<double>(ctx.model.visuals().engine.bpm));
        const int idx = nearestBeatIndex(baseMs, bpm);
        ctx.model.set(ParamId::headBeats, static_cast<float>(idx));
    } else {
        const double clamped = std::clamp(baseMs, 20.0, 2000.0);
        ctx.model.set(ParamId::head1Time, ctx.model.throughRoutes(ParamId::head1Time, clamped));
    }
}

double currentBaseMs(const Context& ctx) {
    const double bpm = std::max(20.0, static_cast<double>(ctx.model.visuals().engine.bpm));
    if (!flagOf(ctx, ParamId::headSync))
        return std::clamp(static_cast<double>(ctx.model.get(ParamId::head1Time)), 20.0, 2000.0);
    const auto idx = static_cast<std::size_t>(std::clamp(choiceOf(ctx, ParamId::headBeats), 0, 11));
    return std::clamp(choices::headBeatQuarters[idx] * (60000.0 / bpm), 20.0, 2000.0);
}

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::tape:
        return choiceText(ctx, ParamId::formulation) + "  " + choiceText(ctx, ParamId::speed);
    case Focus::heads: {
        const std::string t = flagOf(ctx, ParamId::headSync) ? choiceText(ctx, ParamId::headBeats)
                                                             : m.format(ParamId::head1Time, m.get(ParamId::head1Time));
        return choiceText(ctx, ParamId::headPattern) + "  " + t;
    }
    case Focus::dub:
        return choiceText(ctx, ParamId::routing) + "  " +
               (flagOf(ctx, ParamId::freeze)
                    ? std::string("Frozen")
                    : (flagOf(ctx, ParamId::brake) ? std::string("Braked") : pct(m.get(ParamId::feedback))));
    case Focus::tone:
        return (flagOf(ctx, ParamId::subLock) ? (hzText(m.get(ParamId::subAnchor)) + " sub  ")
                                              : std::string("Full  ")) +
               m.format(ParamId::tilt, m.get(ParamId::tilt));
    case Focus::output:
        return pct(m.get(ParamId::mix)) + (flagOf(ctx, ParamId::mixLock) ? " lock  " : " mix  ") +
               m.format(ParamId::outputGain, m.get(ParamId::outputGain));
    default:
        return {};
    }
}

// Tactile stage pill toggle. When `momentaryHold` is true, a quick tap (< 220 ms) latches ON/OFF,
// while pressing and holding (> 220 ms) acts as a momentary performance trigger that springs back
// OFF on release — ideal for live tape brakes, send throws, and sound-on-sound slices.
class PillToggle final : public Panel {
  public:
    PillToggle(Context& ctx, ParamId id, const char* label, unsigned activeCol, bool momentaryHold = false)
        : Panel(ctx), id_(id), label_(label), activeCol_(activeCol), momentaryHold_(momentaryHold) {}

    ~PillToggle() override {
        if (gestureOpen_) {
            context_.model.end(id_);
            gestureOpen_ = false;
        }
    }

    void tick() override {
        if (!isDrawing())
            return;
        const float v = context_.model.get(id_);
        const float k = v * 7.0f + (hovered_ ? 1.0f : 0.0f) + (held_ ? 2.0f : 0.0f);
        if (k != drawnKey_) {
            drawnKey_ = k;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const bool on = flagOf(context_, id_);
        const float w = width(), h = height();
        canvas.setColor(on ? hba::ui::colour::withAlpha(activeCol_, 0.22f) : t.inkA(hovered_ ? 0.09f : 0.04f));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, px(4.0f));
        canvas.setColor(on ? activeCol_ : t.inkA(hovered_ ? 0.30f : 0.14f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, px(4.0f), 1.0f);
        caps(canvas, context_, label_, 0.0f, (h - px(10.0f)) * 0.5f, px(10.0f), on ? 0.96f : (hovered_ ? 0.84f : 0.62f),
             7.8f, visage::Font::kCenter, w, on ? activeCol_ : t.ink);
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.isRightButton()) {
            hba::kit::showControlMenu(context_, *this, static_cast<int>(id_), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        wasOnBeforePress_ = flagOf(context_, id_);
        held_ = true;
        pressTime_ = std::chrono::steady_clock::now();
        const bool next = !wasOnBeforePress_;
        context_.model.begin(id_);
        context_.model.set(id_, next ? 1.0f : 0.0f);
        if (!momentaryHold_ || wasOnBeforePress_) {
            context_.model.end(id_);
            gestureOpen_ = false;
        } else {
            gestureOpen_ = true;
        }
        redraw();
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (!held_ || !e.isLeftButton())
            return;
        held_ = false;
        if (gestureOpen_) {
            const auto elapsedMs =
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - pressTime_)
                    .count();
            // Press-and-hold (> 220 ms) behaves as a momentary performance trigger.
            if (elapsedMs >= 220 && !wasOnBeforePress_)
                context_.model.set(id_, 0.0f);
            context_.model.end(id_);
            gestureOpen_ = false;
        }
        redraw();
    }

  private:
    ParamId id_;
    const char* label_;
    unsigned activeCol_;
    bool momentaryHold_ = false;
    bool hovered_ = false;
    bool held_ = false;
    bool wasOnBeforePress_ = false;
    bool gestureOpen_ = false;
    std::chrono::steady_clock::time_point pressTime_{};
    float drawnKey_ = -1.0f;
};

// Clickable & scrollable choice selector pill (Formulation, Speed, Pattern, Routing) directly on Stage.
class ChoicePill final : public Panel {
  public:
    ChoicePill(Context& ctx, ParamId id, int count, unsigned accentCol, Focus openFocus)
        : Panel(ctx), id_(id), count_(count), accentCol_(accentCol), openFocus_(openFocus) {}

    void tick() override {
        if (!isDrawing())
            return;
        const float k = context_.model.get(id_) * 13.0f + (hovered_ ? 1.0f : 0.0f);
        if (k != drawnKey_) {
            drawnKey_ = k;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const float w = width(), h = height();
        canvas.setColor(hovered_ ? hba::ui::colour::withAlpha(accentCol_, 0.14f) : t.inkA(0.04f));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, px(4.0f));
        canvas.setColor(hovered_ ? hba::ui::colour::withAlpha(accentCol_, 0.65f) : t.inkA(0.14f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, px(4.0f), 1.0f);
        const std::string label = choiceText(context_, id_);
        caps(canvas, context_, label, 0.0f, (h - px(10.0f)) * 0.5f, px(10.0f), hovered_ ? 0.98f : 0.84f, 7.8f,
             visage::Font::kCenter, w, hovered_ ? t.ink : accentCol_);
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.isRightButton()) {
            hba::kit::showControlMenu(context_, *this, static_cast<int>(id_), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        context_.setFocus(openFocus_);
        const int dir = e.isShiftDown() ? -1 : 1;
        stepChoice(dir, false);
    }
    bool mouseWheel(const visage::MouseEvent& e) override {
        if (e.wheel_delta_y == 0.0f)
            return false;
        stepChoice(e.wheel_delta_y > 0.0f ? 1 : -1, true);
        return true;
    }

  private:
    void stepChoice(int delta, bool nudge) {
        const int cur = choiceOf(context_, id_);
        const int next = (cur + delta + count_) % count_;
        if (nudge)
            context_.model.beginNudge(id_);
        else
            context_.model.begin(id_);
        context_.model.set(id_, static_cast<float>(next));
        context_.model.end(id_);
        redraw();
    }

    ParamId id_;
    int count_;
    unsigned accentCol_;
    Focus openFocus_;
    bool hovered_ = false;
    float drawnKey_ = -1.0f;
};

// Interactive Stage Delay Timing pill: displays `1/8.` in Sync mode or `250 ms` in Free mode.
// Drag horizontally/vertically, scroll wheel, or click left/right edges to adjust delay timing live!
class TimingPill final : public Panel {
  public:
    explicit TimingPill(Context& ctx) : Panel(ctx) {}

    ~TimingPill() override {
        if (dragging_) {
            context_.model.end(dragParam_);
            dragging_ = false;
        }
    }

    void tick() override {
        if (!isDrawing())
            return;
        Key k;
        k(context_.model.get(ParamId::headSync))(context_.model.get(ParamId::headBeats))(
            context_.model.get(ParamId::head1Time))(hovered_ ? 1.0f : 0.0f)(dragging_ ? 1.0f : 0.0f);
        if (k.asFloat() != drawnKey_) {
            drawnKey_ = k.asFloat();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const float w = width(), h = height();
        const bool hot = hovered_ || dragging_;
        canvas.setColor(hot ? hba::ui::colour::withAlpha(oxideColour(), 0.16f) : t.inkA(0.05f));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, px(4.0f));
        canvas.setColor(hot ? oxideColour() : hba::ui::colour::withAlpha(oxideColour(), 0.35f));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, px(4.0f), 1.0f);
        const std::string label =
            flagOf(context_, ParamId::headSync)
                ? choiceText(context_, ParamId::headBeats)
                : context_.model.format(ParamId::head1Time, context_.model.get(ParamId::head1Time));
        caps(canvas, context_, label, 0.0f, (h - px(10.0f)) * 0.5f, px(10.0f), hot ? 1.0f : 0.90f, 8.0f,
             visage::Font::kCenter, w, hot ? t.ink : oxideColour());
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        const ParamId pid = flagOf(context_, ParamId::headSync) ? ParamId::headBeats : ParamId::head1Time;
        if (e.isRightButton()) {
            hba::kit::showControlMenu(context_, *this, static_cast<int>(pid), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        context_.setFocus(Focus::heads);
        dragParam_ = pid;
        dragging_ = true;
        moved_ = false;
        startX_ = e.position.x;
        startY_ = e.position.y;
        startBaseMs_ = currentBaseMs(context_);
        startBeatIdx_ = choiceOf(context_, ParamId::headBeats);
        context_.model.begin(dragParam_);
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (!dragging_)
            return;
        const float dx = e.position.x - startX_;
        const float dy = startY_ - e.position.y;
        if (!moved_ && std::hypot(dx, dy) < px(3.0f))
            return;
        moved_ = true;
        const float delta = dx + dy;
        if (dragParam_ == ParamId::headBeats) {
            const int step = static_cast<int>(std::lround(delta / std::max(px(18.0f), 8.0f)));
            const int next = std::clamp(startBeatIdx_ + step, 0, static_cast<int>(choices::headBeats.size()) - 1);
            context_.model.set(ParamId::headBeats, static_cast<float>(next));
        } else {
            const double scale = e.isShiftDown() ? 0.25 : 1.0;
            const double nextMs = std::clamp(startBaseMs_ * std::pow(2.0, (delta * scale) / px(90.0f)), 20.0, 2000.0);
            context_.model.set(ParamId::head1Time, context_.model.throughRoutes(ParamId::head1Time, nextMs));
        }
        redraw();
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (!dragging_ || !e.isLeftButton())
            return;
        dragging_ = false;
        if (!moved_) {
            // Simple click on left/right half steps timing down/up cleanly.
            const int dir = e.position.x < width() * 0.5f ? -1 : 1;
            if (dragParam_ == ParamId::headBeats) {
                const int next = std::clamp(startBeatIdx_ + dir, 0, static_cast<int>(choices::headBeats.size()) - 1);
                context_.model.set(ParamId::headBeats, static_cast<float>(next));
            } else {
                const double factor = dir > 0 ? 1.15 : (1.0 / 1.15);
                const double nextMs = std::clamp(startBaseMs_ * factor, 20.0, 2000.0);
                context_.model.set(ParamId::head1Time, context_.model.throughRoutes(ParamId::head1Time, nextMs));
            }
        }
        context_.model.end(dragParam_);
        redraw();
    }
    bool mouseWheel(const visage::MouseEvent& e) override {
        if (e.wheel_delta_y == 0.0f)
            return false;
        const int dir = e.wheel_delta_y > 0.0f ? 1 : -1;
        if (flagOf(context_, ParamId::headSync)) {
            const int cur = choiceOf(context_, ParamId::headBeats);
            const int next = std::clamp(cur + dir, 0, static_cast<int>(choices::headBeats.size()) - 1);
            context_.model.beginNudge(static_cast<int>(ParamId::headBeats));
            context_.model.set(ParamId::headBeats, static_cast<float>(next));
            context_.model.end(ParamId::headBeats);
        } else {
            const double factor = e.isShiftDown() ? (dir > 0 ? 1.02 : 1.0 / 1.02) : (dir > 0 ? 1.08 : 1.0 / 1.08);
            const double nextMs = std::clamp(currentBaseMs(context_) * factor, 20.0, 2000.0);
            context_.model.beginNudge(static_cast<int>(ParamId::head1Time));
            context_.model.set(ParamId::head1Time, context_.model.throughRoutes(ParamId::head1Time, nextMs));
            context_.model.end(ParamId::head1Time);
        }
        redraw();
        return true;
    }

  private:
    bool hovered_ = false;
    bool dragging_ = false;
    bool moved_ = false;
    ParamId dragParam_ = ParamId::headBeats;
    float startX_ = 0.0f, startY_ = 0.0f;
    double startBaseMs_ = 250.0;
    int startBeatIdx_ = 5;
    float drawnKey_ = -1.0f;
};

// Right-hero interactive Jiles-Atherton ferromagnetic B-H hysteresis plane:
//   - Clickable/scrollable Formulation and Speed pills in the header.
//   - Drag horizontally for Tape Bias (-100%..+100%), vertically for Tape Drive (0%..100%).
//   - Double-click resets Drive & Bias; scroll wheel nudges Drive.
class BhHysteresisView final : public Panel {
  public:
    BhHysteresisView(Context& ctx, std::shared_ptr<Pictured> pictured)
        : Panel(ctx), pictured_(std::move(pictured)),
          formPill_(ctx, ParamId::formulation, static_cast<int>(choices::formulation.size()), oxideColour(),
                    Focus::tape),
          speedPill_(ctx, ParamId::speed, static_cast<int>(choices::speed.size()), oxideColour(), Focus::tape) {
        addChild(&formPill_);
        addChild(&speedPill_);
    }

    ~BhHysteresisView() override {
        if (dragging_) {
            context_.model.endPair(ParamId::drive, ParamId::bias);
            dragging_ = false;
        }
    }

    void resized() override {
        const float pillH = px(18.0f), y = px(7.0f);
        const float spdW = px(58.0f), formW = px(56.0f), gap = px(5.0f);
        const float spdX = width() - px(10.0f) - spdW;
        speedPill_.setBounds(spdX, y, spdW, pillH);
        formPill_.setBounds(spdX - gap - formW, y, formW, pillH);
    }

    void tick() override {
        if (!isDrawing())
            return;
        const auto& e = context_.model.visuals().engine;
        // Eases toward the target and lands on it, so a picture at rest stops changing. Silence is a plain 0: a flux
        // times 0 is -0 half the time, which the key tells apart from 0.
        const auto ease = [this](float& v, float target, float rate) {
            v = std::abs(target - v) < 1.0e-4f ? target : v + (target - v) * std::min(1.0f, context_.dt * rate);
        };
        ease(fluxH_, e.active ? e.tapeFluxH : 0.0f, 24.0f);
        ease(fluxM_, e.active ? e.tapeFluxM : 0.0f, 24.0f);
        ease(satLevel_, e.active ? e.tapeSatLevel : 0.0f, 18.0f);

        Key k;
        k(pictured_->key())(fluxH_)(fluxM_)(std::round(satLevel_ * 100.0f))(hovered_ ? 1.0f : 0.0f)(
            dragging_ ? 1.0f : 0.0f)(e.active ? 1.0f : 0.0f);
        if (k.asFloat() != drawnKey_) {
            drawnKey_ = k.asFloat();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const Pictures& now = pictured_->now();
        const float w = width(), h = height();

        // Subtle dark instrument frame (brightens gently on hover/drag for clear tactile affordance)
        canvas.setColor(t.inkA(dragging_ ? 0.045f : (hovered_ ? 0.038f : 0.03f)));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, px(6.0f));
        canvas.setColor(t.inkA(dragging_ ? 0.24f : (hovered_ ? 0.16f : 0.09f)));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, px(6.0f), 1.0f);

        // Header eyebrow (Formulation & Speed live as interactive ChoicePills on the right)
        caps(canvas, context_,
             "JILES\xe2\x80\x93"
             "ATHERTON B\xe2\x80\x93H HYSTERESIS",
             px(12.0f), px(9.5f), px(12.0f), 0.52f, 8.0f);

        const float padX = px(28.0f), padTop = px(30.0f), padBot = px(30.0f);
        const float plotX = padX, plotY = padTop;
        const float plotW = std::max(10.0f, w - padX * 2.0f);
        const float plotH = std::max(10.0f, h - padTop - padBot);
        const float cx = plotX + plotW * 0.5f;
        const float cy = plotY + plotH * 0.5f;

        // Axes H (horizontal) & M (vertical)
        hline(canvas, plotX, cy, plotW, 1.0f, t.inkA(0.14f));
        vline(canvas, cx, plotY, plotH, 1.0f, t.inkA(0.14f));
        hline(canvas, plotX, plotY + plotH * 0.25f, plotW, 1.0f, t.inkA(0.05f));
        hline(canvas, plotX, plotY + plotH * 0.75f, plotW, 1.0f, t.inkA(0.05f));
        vline(canvas, plotX + plotW * 0.25f, plotY, plotH, 1.0f, t.inkA(0.05f));
        vline(canvas, plotX + plotW * 0.75f, plotY, plotH, 1.0f, t.inkA(0.05f));

        caps(canvas, context_, "+M", cx + px(4.0f), plotY + px(2.0f), px(10.0f), 0.42f, 7.8f);
        caps(canvas, context_, "+H", plotX + plotW - px(22.0f), cy - px(12.0f), px(10.0f), 0.42f, 7.8f,
             visage::Font::kRight, px(20.0f));

        // Normalize B-H coordinates into plot bounds
        float maxH = 0.5f, maxM = 0.5f;
        for (std::size_t i = 0; i < kBhPoints; ++i) {
            maxH = std::max(maxH, std::abs(now.bhH[i]));
            maxM = std::max(maxM, std::abs(now.bhM[i]));
        }
        maxH *= 1.12f;
        maxM *= 1.12f;
        const auto ptOf = [&](float H, float M) {
            const float x = cx + std::clamp(H / maxH, -1.0f, 1.0f) * (plotW * 0.48f);
            const float y = cy - std::clamp(M / maxM, -1.0f, 1.0f) * (plotH * 0.46f);
            return visage::Point{x, y};
        };

        // Subtle ghost unity line
        canvas.setColor(t.inkA(0.10f));
        canvas.segment(plotX + plotW * 0.14f, plotY + plotH * 0.86f, plotX + plotW * 0.86f, plotY + plotH * 0.14f, 1.0f,
                       true);

        // Ferromagnetic B-H closed hysteresis loop (Oxide Gold-Ochre -> Copper-Amber at high drive)
        const unsigned loopCol = hba::ui::colour::lerpArgb(oxideColour(), fluxColour(), static_cast<float>(now.drive));
        const float thick = std::max(1.5f, px(2.1f));
        const float glowThick = std::max(3.5f, px(5.5f));
        for (std::size_t i = 0; i < kBhPoints; ++i) {
            const std::size_t j = (i + 1) % kBhPoints;
            const auto a = ptOf(now.bhH[i], now.bhM[i]);
            const auto b = ptOf(now.bhH[j], now.bhM[j]);
            canvas.setColor(hba::ui::colour::withAlpha(loopCol, 0.18f));
            canvas.segment(a.x, a.y, b.x, b.y, glowThick, true);
            canvas.setColor(loopCol);
            canvas.segment(a.x, a.y, b.x, b.y, thick, true);
        }

        // Live magnetic flux operating point when audio is active
        if (context_.model.sounding()) {
            const auto livePt = ptOf(fluxH_, fluxM_);
            canvas.setColor(hba::ui::colour::withAlpha(fluxColour(), 0.28f));
            canvas.circle(livePt.x - px(7.0f), livePt.y - px(7.0f), px(14.0f));
            canvas.setColor(t.ink);
            canvas.circle(livePt.x - px(3.0f), livePt.y - px(3.0f), px(6.0f));
        }

        // Draggable Drive x Bias reticle (+ subtle precision crosshairs on hover/drag)
        const float rx = plotX + (0.5f + 0.42f * static_cast<float>(now.bias)) * plotW;
        const float ry = plotY + (1.0f - (0.08f + 0.84f * static_cast<float>(now.drive))) * plotH;
        if (hovered_ || dragging_) {
            hline(canvas, plotX, ry, plotW, 1.0f, hba::ui::colour::withAlpha(loopCol, 0.22f));
            vline(canvas, rx, plotY, plotH, 1.0f, hba::ui::colour::withAlpha(loopCol, 0.22f));
        }
        const float rr = px(dragging_ ? 6.5f : (hovered_ ? 5.5f : 4.5f));
        canvas.setColor(t.bg);
        canvas.circle(rx - rr, ry - rr, rr * 2.0f);
        canvas.setColor(dragging_ || hovered_ ? t.ink : loopCol);
        canvas.ring(rx - rr, ry - rr, rr * 2.0f, std::max(1.5f, px(1.8f)));

        // Bottom-left Drive / Bias readout
        char buf[48];
        std::snprintf(buf, sizeof buf, "DRIVE %d%%  \xc2\xb7  BIAS %+d%%",
                      static_cast<int>(std::lround(now.drive * 100.0)),
                      static_cast<int>(std::lround(now.bias * 100.0)));
        caps(canvas, context_, buf, px(12.0f), h - px(18.0f), px(11.0f), 0.50f, 7.8f);

        // Bottom-right live FLUX ferromagnetic saturation knee meter
        const float barW = px(78.0f);
        const float barH = px(4.0f);
        const float barX = w - px(12.0f) - barW;
        const float barY = h - px(14.5f);
        caps(canvas, context_, "FLUX", barX - px(34.0f), h - px(18.0f), px(11.0f), 0.48f, 7.6f, visage::Font::kRight,
             px(30.0f));
        canvas.setColor(t.inkA(0.10f));
        canvas.roundedRectangle(barX, barY, barW, barH, px(2.0f));
        const float sat = std::clamp(satLevel_, 0.0f, 1.0f);
        if (sat > 0.01f) {
            const unsigned satCol = hba::ui::colour::lerpArgb(oxideColour(), fluxColour(), sat);
            canvas.setColor(satCol);
            canvas.roundedRectangle(barX, barY, barW * sat, barH, px(2.0f));
        }
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.isRightButton()) {
            hba::kit::showControlMenu(context_, *this, static_cast<int>(ParamId::drive), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        context_.setFocus(Focus::tape);
        if (e.repeatClickCount() >= 2) {
            context_.model.beginPair(ParamId::drive, ParamId::bias);
            context_.model.set(ParamId::drive, context_.model.param(static_cast<int>(ParamId::drive)).def);
            context_.model.set(ParamId::bias, context_.model.param(static_cast<int>(ParamId::bias)).def);
            context_.model.endPair(ParamId::drive, ParamId::bias);
            redraw();
            return;
        }
        dragging_ = true;
        context_.model.beginPair(ParamId::drive, ParamId::bias);
        pickAt(e.position);
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragging_)
            pickAt(e.position);
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (!dragging_ || !e.isLeftButton())
            return;
        dragging_ = false;
        context_.model.endPair(ParamId::drive, ParamId::bias);
        redraw();
    }
    bool mouseWheel(const visage::MouseEvent& e) override {
        if (e.wheel_delta_y == 0.0f)
            return false;
        const float step = (e.wheel_delta_y > 0.0f ? 1.0f : -1.0f) * (e.isShiftDown() ? 0.01f : 0.04f);
        context_.model.beginNudge(static_cast<int>(ParamId::drive));
        const float next = std::clamp(context_.model.get(ParamId::drive) + step, 0.0f, 1.0f);
        context_.model.set(ParamId::drive, next);
        context_.model.end(ParamId::drive);
        redraw();
        return true;
    }

  private:
    void pickAt(visage::Point pt) {
        const float padX = px(28.0f), padTop = px(30.0f), padBot = px(30.0f);
        const float plotW = std::max(10.0f, width() - padX * 2.0f);
        const float plotH = std::max(10.0f, height() - padTop - padBot);
        const float ux = std::clamp((pt.x - padX) / plotW, 0.0f, 1.0f);
        const float uy = std::clamp(1.0f - (pt.y - padTop) / plotH, 0.0f, 1.0f);
        const double bias = std::clamp((static_cast<double>(ux) - 0.5) / 0.42, -1.0, 1.0);
        const double drive = std::clamp((static_cast<double>(uy) - 0.08) / 0.84, 0.0, 1.0);
        context_.model.set(ParamId::bias, context_.model.throughRoutes(ParamId::bias, bias));
        context_.model.set(ParamId::drive, context_.model.throughRoutes(ParamId::drive, drive));
        redraw();
    }

    std::shared_ptr<Pictured> pictured_;
    ChoicePill formPill_, speedPill_;
    float fluxH_ = 0.0f, fluxM_ = 0.0f, satLevel_ = 0.0f;
    bool hovered_ = false, dragging_ = false;
    float drawnKey_ = -1.0f;
};

// Left-hero interactive 4-Head Tape Transport & Dub Echo Timeline:
//   - Press & hold either spinning tape reel to physically thumb-brake the capstan motor!
//   - Drag any head H1..H4 in 2D: horizontal moves delay timing (Free ms OR Tempo Sync beat
//     divisions!), vertical mixes that head's level; quick-click toggles that head on/off.
//   - Drag open timeline space in 2D: horizontal moves delay timing, vertical adjusts Dub Feedback.
//   - Direct transport strip between the reels: SYNC, TIME/DIV, PATTERN, and ROUTING pills.
class TapeTransportView final : public Panel {
  public:
    TapeTransportView(Context& ctx, std::shared_ptr<Pictured> pictured)
        : Panel(ctx), pictured_(std::move(pictured)),
          sendPill_(ctx, ParamId::sendThrow, "SEND THROW", oxideColour(), true),
          freezePill_(ctx, ParamId::freeze, "FREEZE", dubColour(), true),
          brakePill_(ctx, ParamId::brake, "BRAKE", fluxColour(), true),
          busPill_(ctx, ParamId::tapeInDry, "TAPE BUS", oxideColour(), false),
          syncPill_(ctx, ParamId::headSync, "SYNC", oxideColour(), false), timePill_(ctx),
          patternPill_(ctx, ParamId::headPattern, static_cast<int>(choices::headPattern.size()), oxideColour(),
                       Focus::heads),
          routingPill_(ctx, ParamId::routing, static_cast<int>(choices::routing.size()), dubColour(), Focus::dub) {
        addChild(&sendPill_);
        addChild(&freezePill_);
        addChild(&brakePill_);
        addChild(&busPill_);
        addChild(&syncPill_);
        addChild(&timePill_);
        addChild(&patternPill_);
        addChild(&routingPill_);
    }

    ~TapeTransportView() override {
        if (thumbBraking_) {
            context_.model.end(ParamId::brake);
            thumbBraking_ = false;
        }
        if (dragHead_ >= 0) {
            context_.model.endPair(dragTimeParam_, headLevelParam(dragHead_));
            dragHead_ = -1;
        }
        if (draggingTimeFb_) {
            context_.model.endPair(dragTimeParam_, ParamId::feedback);
            draggingTimeFb_ = false;
        }
    }

    void resized() override {
        const float pillH = px(20.0f);
        const float y = px(7.0f);
        const float busW = px(70.0f), brakeW = px(56.0f), freezeW = px(58.0f), sendW = px(82.0f), gap = px(5.0f);
        float x = width() - px(12.0f) - busW;
        busPill_.setBounds(x, y, busW, pillH);
        x -= gap + brakeW;
        brakePill_.setBounds(x, y, brakeW, pillH);
        x -= gap + freezeW;
        freezePill_.setBounds(x, y, freezeW, pillH);
        x -= gap + sendW;
        sendPill_.setBounds(x, y, sendW, pillH);

        // Centered tactile transport strip between the two spinning reels
        const float stripY = px(35.0f), stripH = px(18.0f), sGap = px(6.0f);
        const float syncW = px(44.0f), timeW = px(68.0f), patW = px(68.0f), routW = px(80.0f);
        const float totalW = syncW + timeW + patW + routW + sGap * 3.0f;
        float sx = (width() - totalW) * 0.5f;
        syncPill_.setBounds(sx, stripY, syncW, stripH);
        sx += syncW + sGap;
        timePill_.setBounds(sx, stripY, timeW, stripH);
        sx += timeW + sGap;
        patternPill_.setBounds(sx, stripY, patW, stripH);
        sx += patW + sGap;
        routingPill_.setBounds(sx, stripY, routW, stripH);
    }

    void tick() override {
        if (!isDrawing())
            return;
        const auto& e = context_.model.visuals().engine;
        const double ipsSpeed = 0.45 + 0.55 * static_cast<double>(choiceOf(context_, ParamId::speed));
        const float motor = flagOf(context_, ParamId::brake) ? std::min(e.motorSpeed, 0.95f) : e.motorSpeed;
        // The reels turn and the drift reads only while the tape carries sound: a silent editor holds still.
        if (motor > 0.005f && e.active) {
            reelAngle_ +=
                context_.dt * static_cast<float>(ipsSpeed) * motor * (flagOf(context_, ParamId::freeze) ? 0.15f : 1.1f);
        }
        for (std::size_t h = 0; h < kHeadCount; ++h) {
            const float target = e.active ? std::clamp(e.headLevel[h] * 2.4f, 0.0f, 1.0f) : 0.0f;
            const float step = (target - headGlow_[h]) * std::min(1.0f, context_.dt * 18.0f);
            headGlow_[h] = std::abs(target - headGlow_[h]) < 0.002f ? target : headGlow_[h] + step;
        }

        Key k;
        k(pictured_->key())(std::floor(reelAngle_ * 20.0f))(e.active ? std::round(e.capstanDrift * 1000.0f) : 0.0f)(
            e.tankGain)(std::round(e.motorSpeed * 50.0f))(hovered_ ? 1.0f : 0.0f)(hoverReel_ ? 1.0f : 0.0f)(
            thumbBraking_ ? 1.0f : 0.0f)(static_cast<float>(hoverHead_ + 2))(static_cast<float>(dragHead_ + 2))(
            draggingTimeFb_ ? 1.0f : 0.0f);
        for (float g : headGlow_)
            k(g);
        if (k.asFloat() != drawnKey_) {
            drawnKey_ = k.asFloat();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const Pictures& now = pictured_->now();
        const auto& e = context_.model.visuals().engine;
        const float w = width(), h = height();

        canvas.setColor(t.inkA(dragHead_ >= 0 || draggingTimeFb_ ? 0.045f : (hovered_ ? 0.036f : 0.03f)));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, px(6.0f));
        canvas.setColor(t.inkA(dragHead_ >= 0 || draggingTimeFb_ ? 0.22f : (hovered_ ? 0.15f : 0.09f)));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, px(6.0f), 1.0f);

        caps(canvas, context_, "4-HEAD TAPE TRANSPORT  \xc2\xb7  DUB ECHO MATRIX", px(14.0f), px(10.0f), px(12.0f),
             0.54f, 8.2f);

        // Twin counter-rotating magnetic reels (press-and-hold on either reel to thumb-brake!)
        const float reelY = px(54.0f), reelR = px(19.0f);
        const float leftReelX = px(48.0f), rightReelX = w - px(48.0f);
        const auto drawReel = [&](float rx, float ry, unsigned col) {
            const bool brk = thumbBraking_ || flagOf(context_, ParamId::brake);
            const unsigned ringCol = brk ? fluxColour() : col;
            if (hoverReel_ || thumbBraking_) {
                canvas.setColor(hba::ui::colour::withAlpha(ringCol, thumbBraking_ ? 0.22f : 0.10f));
                canvas.circle(rx - reelR - px(2.0f), ry - reelR - px(2.0f), (reelR + px(2.0f)) * 2.0f);
            }
            canvas.setColor(hba::ui::colour::withAlpha(ringCol, (hoverReel_ || brk) ? 0.65f : 0.28f));
            canvas.ring(rx - reelR, ry - reelR, reelR * 2.0f, std::max(1.0f, px(1.5f)));
            canvas.setColor(hba::ui::colour::withAlpha(ringCol, 0.60f));
            canvas.ring(rx - px(5.0f), ry - px(5.0f), px(10.0f), std::max(1.0f, px(1.2f)));
            for (int spoke = 0; spoke < 3; ++spoke) {
                const float a = reelAngle_ + static_cast<float>(spoke) * (2.0f * std::numbers::pi_v<float> / 3.0f);
                canvas.segment(rx + std::cos(a) * px(6.0f), ry + std::sin(a) * px(6.0f),
                               rx + std::cos(a) * (reelR - px(2.0f)), ry + std::sin(a) * (reelR - px(2.0f)),
                               std::max(1.0f, px(1.1f)), true);
            }
        };
        drawReel(leftReelX, reelY, oxideColour());
        drawReel(rightReelX, reelY, dubColour());

        // Taut oxide tape ribbon spanning across the 4 playback heads
        const float tapeX0 = leftReelX + reelR + px(8.0f);
        const float tapeX1 = rightReelX - reelR - px(8.0f);
        const float tapeW = std::max(20.0f, tapeX1 - tapeX0);
        const float tapeY = px(74.0f);
        hline(canvas, tapeX0, tapeY, tapeW, std::max(1.5f, px(2.0f)), hba::ui::colour::withAlpha(oxideColour(), 0.40f));

        // Delay timeline plot area beneath the tape ribbon
        const float plotX = px(32.0f), plotY = px(88.0f);
        const float plotW = w - px(64.0f), plotH = h - px(122.0f);
        const float baseLineY = plotY + plotH;
        const float maxMs = (dragHead_ >= 0 || draggingTimeFb_) ? dragLockedMaxMs_ : maxTimelineMs(now);
        const auto xOfMs = [&](double ms) {
            return plotX + std::clamp(static_cast<float>(ms) / maxMs, 0.0f, 1.0f) * plotW;
        };

        // Time grid ticks
        hline(canvas, plotX, baseLineY, plotW, 1.0f, t.inkA(0.14f));
        for (int g = 0; g <= 4; ++g) {
            const float u = static_cast<float>(g) * 0.25f;
            const float gx = plotX + u * plotW;
            vline(canvas, gx, plotY, plotH, 1.0f, t.inkA(g == 0 ? 0.14f : 0.05f));
            caps(canvas, context_, msText(static_cast<double>(u * maxMs)), gx - px(24.0f), baseLineY + px(4.0f),
                 px(10.0f), 0.38f, 7.8f, visage::Font::kCenter, px(48.0f));
        }

        // Feedback regeneration echo ghost bars in slate-teal
        const double fb = now.freeze ? 0.96 : std::min(now.feedback, 0.96);
        if (fb > 0.04) {
            for (int echo = 1; echo <= 5; ++echo) {
                const double gain = std::pow(fb, static_cast<double>(echo));
                if (gain < 0.05)
                    break;
                for (std::size_t hd = 0; hd < kHeadCount; ++hd) {
                    const double lvl = now.headLvl[hd] * gain;
                    if (lvl < 0.04)
                        continue;
                    const double tMs = now.headMs[hd] + static_cast<double>(echo) * now.headMs[0];
                    if (tMs > static_cast<double>(maxMs))
                        continue;
                    const float ex = xOfMs(tMs);
                    const float eh = std::max(2.0f, static_cast<float>(lvl) * plotH * 0.85f);
                    canvas.setColor(hba::ui::colour::withAlpha(dubColour(), static_cast<float>(gain) * 0.32f));
                    canvas.rectangle(ex - px(1.5f), baseLineY - eh, px(3.0f), eh);
                }
            }
        }

        // Draw the 4 primary playback heads (H1..H4) + interactive hover/drag rings
        const std::array<const char*, kHeadCount> headNames{"H1", "H2", "H3", "H4"};
        for (std::size_t hd = 0; hd < kHeadCount; ++hd) {
            const float hx = xOfMs(now.headMs[hd]);
            const float lvl = static_cast<float>(now.headLvl[hd]);
            const float hh = std::max(2.0f, lvl * plotH * 0.90f);
            const bool hot = static_cast<int>(hd) == hoverHead_ || static_cast<int>(hd) == dragHead_;
            const unsigned col =
                hd == 0 ? oxideColour()
                        : hba::ui::colour::lerpArgb(oxideColour(), dubColour(), static_cast<float>(hd) / 3.0f);
            // Head block sitting on the tape ribbon (outlined when muted so it stays grabbable)
            if (lvl > 0.01f) {
                canvas.setColor(hba::ui::colour::withAlpha(col, hot ? 0.95f : (0.35f + 0.55f * lvl)));
                canvas.roundedRectangle(hx - px(6.0f), tapeY - px(6.0f), px(12.0f), px(12.0f), px(2.0f));
            } else {
                canvas.setColor(t.bg);
                canvas.roundedRectangle(hx - px(6.0f), tapeY - px(6.0f), px(12.0f), px(12.0f), px(2.0f));
                canvas.setColor(hba::ui::colour::withAlpha(col, hot ? 0.90f : 0.40f));
                canvas.roundedRectangleBorder(hx - px(6.0f), tapeY - px(6.0f), px(12.0f), px(12.0f), px(2.0f), 1.2f);
            }
            // Glow halo when head plays audio
            if (headGlow_[hd] > 0.03f) {
                canvas.setColor(hba::ui::colour::withAlpha(col, headGlow_[hd] * 0.35f));
                canvas.circle(hx - px(11.0f), baseLineY - hh - px(11.0f), px(22.0f));
            }
            // Bar + cap
            canvas.setColor(hba::ui::colour::withAlpha(col, hot ? 0.72f : (0.28f + 0.58f * lvl)));
            canvas.rectangle(hx - px(4.0f), baseLineY - hh, px(8.0f), hh);
            canvas.setColor(hot ? t.ink : col);
            canvas.circle(hx - px(3.5f), baseLineY - hh - px(3.5f), px(7.0f));
            if (hot) {
                canvas.setColor(t.inkA(0.85f));
                canvas.ring(hx - px(7.0f), baseLineY - hh - px(7.0f), px(14.0f), std::max(1.2f, px(1.5f)));
            }
            caps(canvas, context_, headNames[hd], hx - px(14.0f), tapeY - px(18.0f), px(10.0f), hot ? 0.98f : 0.72f,
                 7.8f, visage::Font::kCenter, px(28.0f), hot ? t.ink : col);
        }

        // Bottom status line: shows live motor RPM during Brake, reel hint, or 2D head drag prompt
        char buf[112];
        const int activeHd = dragHead_ >= 0 ? dragHead_ : hoverHead_;
        if (flagOf(context_, ParamId::brake) || e.motorSpeed < 0.96f) {
            std::snprintf(buf, sizeof buf, "CAPSTAN BRAKE  \xc2\xb7  MOTOR %d%% RPM  \xc2\xb7  %s",
                          static_cast<int>(std::lround(e.motorSpeed * 100.0f)),
                          choiceText(context_, ParamId::speed).c_str());
        } else if (hoverReel_) {
            std::snprintf(buf, sizeof buf, "REEL THUMB-BRAKE  \xc2\xb7  PRESS & HOLD TO SLOW CAPSTAN");
        } else if (activeHd >= 0 && activeHd < static_cast<int>(kHeadCount)) {
            const std::string tLabel =
                (flagOf(context_, ParamId::headSync) && activeHd == 0)
                    ? (choiceText(context_, ParamId::headBeats) + " (" + msText(now.headMs[0]) + ")")
                    : msText(now.headMs[static_cast<std::size_t>(activeHd)]);
            std::snprintf(buf, sizeof buf,
                          "HEAD %d  \xc2\xb7  %s  \xc2\xb7  LEVEL %d%%  \xc2\xb7  DRAG X TIME / Y MIX / CLICK MUTE",
                          activeHd + 1, tLabel.c_str(),
                          static_cast<int>(std::lround(now.headLvl[static_cast<std::size_t>(activeHd)] * 100.0)));
        } else if (e.active) {
            std::snprintf(
                buf, sizeof buf, "%s  \xc2\xb7  %s  \xc2\xb7  FEEDBACK %d%%  \xc2\xb7  DRIFT %+.1f%%",
                choiceText(context_, ParamId::routing).c_str(), choiceText(context_, ParamId::headPattern).c_str(),
                static_cast<int>(std::lround(now.feedback * 100.0)), static_cast<double>(e.capstanDrift * 100.0f));
        } else {
            std::snprintf(buf, sizeof buf, "%s  \xc2\xb7  %s  \xc2\xb7  FEEDBACK %d%%",
                          choiceText(context_, ParamId::routing).c_str(),
                          choiceText(context_, ParamId::headPattern).c_str(),
                          static_cast<int>(std::lround(now.feedback * 100.0)));
        }
        caps(canvas, context_, buf, px(14.0f), h - px(18.0f), px(11.0f),
             (flagOf(context_, ParamId::brake) || activeHd >= 0 || hoverReel_) ? 0.82f : 0.48f, 7.8f,
             visage::Font::kLeft, 0.0f, flagOf(context_, ParamId::brake) ? fluxColour() : t.ink);
    }

    void mouseEnter(const visage::MouseEvent& e) override {
        hovered_ = true;
        hoverReel_ = onReel(e.position);
        hoverHead_ = hoverReel_ ? -1 : headAt(e.position);
        redraw();
    }
    void mouseMove(const visage::MouseEvent& e) override {
        const bool reel = onReel(e.position);
        const int h = reel ? -1 : headAt(e.position);
        if (h != hoverHead_ || reel != hoverReel_) {
            hoverReel_ = reel;
            hoverHead_ = h;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        hoverReel_ = false;
        hoverHead_ = -1;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        // Press & hold either spinning reel for tactile thumb-braking!
        if (onReel(e.position) && e.isLeftButton()) {
            thumbBraking_ = true;
            context_.model.begin(ParamId::brake);
            context_.model.set(ParamId::brake, 1.0f);
            redraw();
            return;
        }
        const int hitHead = headAt(e.position);
        if (e.isRightButton()) {
            const ParamId target = hitHead >= 0 ? headLevelParam(hitHead) : ParamId::feedback;
            hba::kit::showControlMenu(context_, *this, static_cast<int>(target), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        context_.setFocus(Focus::heads);
        dragTimeParam_ = flagOf(context_, ParamId::headSync) ? ParamId::headBeats : ParamId::head1Time;
        dragStartX_ = e.position.x;
        dragStartY_ = e.position.y;
        dragStartBaseMs_ = currentBaseMs(context_);
        dragLockedMaxMs_ = maxTimelineMs(pictured_->now());
        dragMoved_ = false;

        if (hitHead >= 0) {
            dragHead_ = hitHead;
            dragStartHeadLvl_ = static_cast<double>(context_.model.get(headLevelParam(dragHead_)));
            context_.model.beginPair(dragTimeParam_, headLevelParam(dragHead_));
        } else {
            draggingTimeFb_ = true;
            context_.model.beginPair(dragTimeParam_, ParamId::feedback);
            pickTimeFeedback(e.position, false);
        }
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (thumbBraking_)
            return;
        const float dx = e.position.x - dragStartX_;
        const float dy = e.position.y - dragStartY_;
        if (!dragMoved_ && std::hypot(dx, dy) >= px(3.5f))
            dragMoved_ = true;
        if (!dragMoved_)
            return;
        if (dragHead_ >= 0)
            pickHead2D(e.position, dragHead_, e.isShiftDown());
        else if (draggingTimeFb_)
            pickTimeFeedback(e.position, e.isShiftDown());
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        if (thumbBraking_) {
            thumbBraking_ = false;
            context_.model.set(ParamId::brake, 0.0f);
            context_.model.end(ParamId::brake);
            redraw();
            return;
        }
        if (dragHead_ >= 0) {
            const int hd = dragHead_;
            if (!dragMoved_) {
                // Quick-click a head block on the tape ribbon to punch it on/off like a Space Echo switch!
                const ParamId pid = headLevelParam(hd);
                const float cur = context_.model.get(pid);
                if (cur > 0.04f) {
                    savedHeadLvl_[static_cast<std::size_t>(hd)] = cur;
                    context_.model.set(pid, 0.0f);
                } else {
                    const float restore = savedHeadLvl_[static_cast<std::size_t>(hd)] > 0.08f
                                              ? savedHeadLvl_[static_cast<std::size_t>(hd)]
                                              : 0.75f;
                    context_.model.set(pid, restore);
                }
            }
            context_.model.endPair(dragTimeParam_, headLevelParam(hd));
            dragHead_ = -1;
            redraw();
            return;
        }
        if (draggingTimeFb_) {
            draggingTimeFb_ = false;
            context_.model.endPair(dragTimeParam_, ParamId::feedback);
            redraw();
        }
    }
    bool mouseWheel(const visage::MouseEvent& e) override {
        if (e.wheel_delta_y == 0.0f)
            return false;
        const int hitHead = headAt(e.position);
        const ParamId pid = hitHead >= 0 ? headLevelParam(hitHead) : ParamId::feedback;
        const auto& info = context_.model.param(static_cast<int>(pid));
        const float step =
            (e.wheel_delta_y > 0.0f ? 1.0f : -1.0f) * (e.isShiftDown() ? 0.01f : 0.04f) * (info.max - info.min);
        context_.model.beginNudge(static_cast<int>(pid));
        const float next = std::clamp(context_.model.get(pid) + step, info.min, info.max);
        context_.model.set(pid, next);
        context_.model.end(pid);
        redraw();
        return true;
    }

  private:
    static float maxTimelineMs(const Pictures& now) {
        const double maxHeadMs = std::max({now.headMs[0], now.headMs[1], now.headMs[2], now.headMs[3], 400.0});
        return static_cast<float>(std::min(4400.0, maxHeadMs * 1.25));
    }

    bool onReel(visage::Point pt) const {
        const float reelY = px(54.0f), reelR = px(22.0f);
        const float leftReelX = px(48.0f), rightReelX = width() - px(48.0f);
        return std::hypot(pt.x - leftReelX, pt.y - reelY) <= reelR ||
               std::hypot(pt.x - rightReelX, pt.y - reelY) <= reelR;
    }

    int headAt(visage::Point pt) const {
        const float plotX = px(32.0f), plotY = px(88.0f);
        const float plotW = std::max(10.0f, width() - px(64.0f));
        const float plotH = std::max(10.0f, height() - px(122.0f));
        if (pt.y < px(60.0f) || pt.y > plotY + plotH + px(8.0f))
            return -1;
        const Pictures& now = pictured_->now();
        const float maxMs = maxTimelineMs(now);
        const float hitR = px(15.0f);
        int best = -1;
        float bestDist = hitR;
        for (std::size_t hd = 0; hd < kHeadCount; ++hd) {
            const float hx = plotX + std::clamp(static_cast<float>(now.headMs[hd]) / maxMs, 0.0f, 1.0f) * plotW;
            const float dist = std::abs(pt.x - hx);
            if (dist < bestDist) {
                bestDist = dist;
                best = static_cast<int>(hd);
            }
        }
        return best;
    }

    // 2D Head drag: horizontal slides delay timing (Free ms OR Sync beat divisions!),
    // vertical adjusts head level smoothly relative to where you grabbed (so dragging a head
    // block horizontally across the ribbon never snaps its level to 100%).
    void pickHead2D(visage::Point pt, int hd, bool fine) {
        const float dx = pt.x - dragStartX_;
        const float dy = dragStartY_ - pt.y;
        const double sens = fine ? 0.25 : 1.0;
        if (std::abs(dx) > px(4.0f)) {
            const double nextBaseMs =
                std::clamp(dragStartBaseMs_ * std::pow(2.0, (dx * sens) / px(120.0f)), 20.0, 2000.0);
            applyBaseTiming(context_, nextBaseMs);
        }
        if (std::abs(dy) > px(3.0f)) {
            const float plotH = std::max(10.0f, height() - px(122.0f));
            const double nextLvl = std::clamp(dragStartHeadLvl_ + (dy * sens) / (plotH * 0.90), 0.0, 1.0);
            const ParamId pid = headLevelParam(hd);
            context_.model.set(pid, context_.model.throughRoutes(pid, nextLvl));
        }
        redraw();
    }

    void pickTimeFeedback(visage::Point pt, bool fine) {
        const float plotY = px(88.0f);
        const float plotH = std::max(10.0f, height() - px(122.0f));
        const float dx = pt.x - dragStartX_;
        const double sens = fine ? 0.25 : 1.0;
        if (std::abs(dx) > px(4.0f)) {
            const double nextBaseMs =
                std::clamp(dragStartBaseMs_ * std::pow(2.0, (dx * sens) / px(120.0f)), 20.0, 2000.0);
            applyBaseTiming(context_, nextBaseMs);
        }
        const float uy = std::clamp(1.0f - (pt.y - plotY) / plotH, 0.0f, 1.0f);
        context_.model.set(ParamId::feedback,
                           context_.model.throughRoutes(ParamId::feedback, static_cast<double>(uy) * 1.15));
        redraw();
    }

    std::shared_ptr<Pictured> pictured_;
    PillToggle sendPill_, freezePill_, brakePill_, busPill_, syncPill_;
    TimingPill timePill_;
    ChoicePill patternPill_, routingPill_;
    std::array<float, kHeadCount> headGlow_{};
    std::array<float, kHeadCount> savedHeadLvl_{0.90f, 0.65f, 0.45f, 0.30f};
    float reelAngle_ = 0.0f;
    int hoverHead_ = -1, dragHead_ = -1;
    bool hovered_ = false, hoverReel_ = false, thumbBraking_ = false, draggingTimeFb_ = false, dragMoved_ = false;
    ParamId dragTimeParam_ = ParamId::headBeats;
    float dragStartX_ = 0.0f, dragStartY_ = 0.0f, dragLockedMaxMs_ = 1200.0f;
    double dragStartBaseMs_ = 250.0, dragStartHeadLvl_ = 0.8;
    float drawnKey_ = -1.0f;
};

class Stage final : public Panel {
  public:
    Stage(Context& ctx, std::shared_ptr<Pictured> pictured)
        : Panel(ctx), pictured_(std::move(pictured)),
          sourceStrip_(std::make_unique<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                    static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                    static_cast<int>(ModSource::env), static_cast<int>(ModSource::key),
                                    static_cast<int>(ModSource::bend), static_cast<int>(ModSource::wheel),
                                    static_cast<int>(ModSource::slide), static_cast<int>(ModSource::pressure),
                                    hba::kit::kNoSource})),
          transport_(ctx, pictured_), bh_(ctx, pictured_) {
        addChild(sourceStrip_.get());
        addChild(&transport_);
        addChild(&bh_);
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            stations_.push_back(&add<Hotspot>(
                ctx,
                [&ctx, st] {
                    return std::string(st.name) + " page" + (ctx.focus == st.focus ? ", open" : "") + ", " +
                           stationValue(ctx, st.focus);
                },
                [&ctx, st] { ctx.setFocus(st.focus); }));
            stations_.back()->setRow(&stations_);
        }
    }

    void resized() override {
        sourceStrip_->setBounds(px(560.0f), px(12.0f), px(660.0f), px(26.0f));
        transport_.setBounds(px(kTransportX), px(kHeroY), px(kTransportW), px(kHeroH));
        bh_.setBounds(px(kBhX), px(kHeroY), px(kBhW), px(kHeroH));
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i) {
            stations_[static_cast<std::size_t>(i)]->setBounds(stationX(i) - colW * 0.5f, px(kMiniY - 4.0f), colW,
                                                              px(kStationLine + 44.0f - kMiniY));
        }
    }

    void tick() override {
        if (!isDrawing())
            return;
        const float k = drawKey();
        if (k != syncedKey_) {
            syncedKey_ = k;
            for (auto* s : stations_)
                s->sync();
        }
        bool moving = false;
        for (std::size_t i = 0; i < glow_.size(); ++i) {
            glow_[i].target = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            moving = glow_[i].step(context_.dt, 0.06f) || moving;
        }
        if (moving || k != drawnKey_ || context_.model.sounding())
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = drawKey();
        const auto& t = context_.theme;
        canvas.setColor(t.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());

        drawSummary(canvas);
        drawMinis(canvas);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = stationAt(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        if (hover_ != -1) {
            hover_ = -1;
            redraw();
        }
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        const int st = stationAt(e.position.x, e.position.y);
        if (st >= 0)
            context_.setFocus(kStations[static_cast<std::size_t>(st)].focus);
    }

  private:
    float stationX(int i) const {
        return px(kMarginX + kStageW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
    }

    int stationAt(float x, float y) const {
        if (y < px(kMiniY - 6.0f) || y > px(kStationLine + 44.0f))
            return -1;
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        const int i = static_cast<int>(std::floor((x - px(kMarginX)) / colW));
        return i >= 0 && i < kStationCount ? i : -1;
    }

    float drawKey() {
        auto& m = context_.model;
        Key k;
        k(static_cast<double>(context_.focus))(m.wiredKey())(m.sounding() ? 1.0 : 0.0)(pictured_->key());
        for (const auto id : {ParamId::formulation, ParamId::speed, ParamId::headPattern, ParamId::headSync,
                              ParamId::headBeats, ParamId::routing, ParamId::freeze, ParamId::brake, ParamId::sendThrow,
                              ParamId::tapeInDry, ParamId::subLock, ParamId::mixLock})
            k(static_cast<double>(m.get(id)));
        const auto& v = m.visuals();
        for (const float db : {v.peakDbLeft, v.peakDbRight, v.inPeakDbLeft, v.inPeakDbRight})
            k(std::round(static_cast<double>(std::max(db, -90.0f))));
        return k.asFloat();
    }

    void drawSummary(visage::Canvas& canvas) {
        auto& m = context_.model;
        const std::string timeStr = flagOf(context_, ParamId::headSync)
                                        ? choiceText(context_, ParamId::headBeats)
                                        : m.format(ParamId::head1Time, m.get(ParamId::head1Time));
        std::string line = choiceText(context_, ParamId::formulation) + " " + choiceText(context_, ParamId::speed) +
                           "  \xc2\xb7  " + choiceText(context_, ParamId::headPattern) + " " + timeStr +
                           "  \xc2\xb7  " + choiceText(context_, ParamId::routing) + " " +
                           pct(m.get(ParamId::feedback));
        if (flagOf(context_, ParamId::brake))
            line += "  \xc2\xb7  Braked";
        else if (flagOf(context_, ParamId::freeze))
            line += "  \xc2\xb7  Frozen";
        else if (flagOf(context_, ParamId::tapeInDry))
            line += "  \xc2\xb7  Tape Bus";
        text(canvas, context_, line, px(kMarginX), px(16.0f), px(480.0f), px(18.0f), 12.6f, 0.82f, Weight::medium);
    }

    void drawMinis(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        auto& m = context_.model;
        const Pictures& p = pictured_->now();
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        const float w = colW - px(64.0f), h = px(kMiniH);
        const float line = std::max(1.0f, px(1.3f));

        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float bright = on ? 1.0f : lerp(0.52f, 0.88f, glow_[static_cast<std::size_t>(i)].value);
            const float x = stationX(i) - w * 0.5f, y = px(kMiniY);

            const auto curve = [&](const auto& values, float lo, float hi, unsigned colour) {
                auto& d = minis_[static_cast<std::size_t>(i)];
                const int n = static_cast<int>(values.size());
                if (d.numPoints() != n)
                    d.setNumPoints(n);
                for (int k = 0; k < n; ++k)
                    d[k] = std::clamp(1.0f - (values[static_cast<std::size_t>(k)] - lo) / (hi - lo), 0.04f, 0.96f);
                canvas.setColor(colour);
                canvas.graphLine(d, x, y, w, h, line);
            };

            switch (st.focus) {
            case Focus::tape: {
                // Miniature ferromagnetic B-H hysteresis loop
                float maxH = 0.5f, maxM = 0.5f;
                for (std::size_t k = 0; k < kBhPoints; ++k) {
                    maxH = std::max(maxH, std::abs(p.bhH[k]));
                    maxM = std::max(maxM, std::abs(p.bhM[k]));
                }
                const float cx = x + w * 0.5f, cy = y + h * 0.5f;
                const unsigned col = hba::ui::colour::withAlpha(oxideColour(), 0.92f * bright);
                canvas.setColor(col);
                for (std::size_t k = 0; k < kBhPoints; k += 2) {
                    const std::size_t nxt = (k + 2) % kBhPoints;
                    const float x0 = cx + (p.bhH[k] / (maxH * 1.1f)) * (w * 0.44f);
                    const float y0 = cy - (p.bhM[k] / (maxM * 1.1f)) * (h * 0.44f);
                    const float x1 = cx + (p.bhH[nxt] / (maxH * 1.1f)) * (w * 0.44f);
                    const float y1 = cy - (p.bhM[nxt] / (maxM * 1.1f)) * (h * 0.44f);
                    canvas.segment(x0, y0, x1, y1, line, true);
                }
                break;
            }
            case Focus::heads: {
                // Miniature 4-head tap bars
                const double maxHeadMs = std::max({p.headMs[0], p.headMs[1], p.headMs[2], p.headMs[3], 400.0});
                const float maxMs = static_cast<float>(std::min(4400.0, maxHeadMs * 1.25));
                hline(canvas, x, y + h - px(2.0f), w, 1.0f, t.inkA(0.14f * bright));
                for (std::size_t hd = 0; hd < kHeadCount; ++hd) {
                    const float bx = x + std::clamp(static_cast<float>(p.headMs[hd]) / maxMs, 0.04f, 0.96f) * w;
                    const float bh = std::max(px(3.0f), static_cast<float>(p.headLvl[hd]) * (h - px(6.0f)));
                    const unsigned col =
                        hd == 0 ? oxideColour()
                                : hba::ui::colour::lerpArgb(oxideColour(), dubColour(), static_cast<float>(hd) / 3.0f);
                    canvas.setColor(hba::ui::colour::withAlpha(col, 0.90f * bright));
                    canvas.rectangle(bx - px(2.5f), y + h - px(2.0f) - bh, px(5.0f), bh);
                }
                break;
            }
            case Focus::dub:
                curve(p.dubFilterDb, kFloorDb, kCeilingDb, hba::ui::colour::withAlpha(dubColour(), 0.92f * bright));
                break;
            case Focus::tone:
                curve(p.toneDb, kFloorDb, kCeilingDb, t.inkA(0.88f * bright));
                break;
            case Focus::output: {
                const auto& v = m.visuals();
                const auto bar = [&](float db, float row, unsigned colour) {
                    const float u = std::clamp((db + 60.0f) / 60.0f, 0.0f, 1.0f);
                    canvas.setColor(t.inkA(0.10f));
                    canvas.rectangle(x, y + row, w, px(3.0f));
                    canvas.setColor(colour);
                    canvas.rectangle(x, y + row, w * u, px(3.0f));
                };
                bar(std::max(v.inPeakDbLeft, v.inPeakDbRight), h * 0.28f, t.inkA(0.60f * bright));
                bar(std::max(v.peakDbLeft, v.peakDbRight), h * 0.64f,
                    hba::ui::colour::withAlpha(t.accent, 0.92f * bright));
                break;
            }
            default:
                break;
            }
        }
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float y = px(kStationLine);
        hline(canvas, px(kMarginX), y, px(kStageW), 1.0f, t.inkA(0.08f));
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == st.focus;
            const float glow = glow_[static_cast<std::size_t>(i)].value;
            const float cx = stationX(i);
            if (!on && glow > 0.01f) {
                canvas.setColor(t.inkA(0.04f * glow));
                canvas.roundedRectangle(cx - colW * 0.44f, px(kMiniY - 2.0f), colW * 0.88f,
                                        px(kStationLine + 42.0f - kMiniY), px(5.0f));
            }
            if (on) {
                const unsigned accent = st.focus == Focus::dub ? dubColour() : t.accent;
                canvas.setColor(accent);
                canvas.rectangle(cx - colW * 0.36f, y - px(1.0f), colW * 0.72f, px(2.0f));
            }
            text(canvas, context_, st.name, cx - colW * 0.5f, y + px(7.0f), colW, px(16.0f), 11.2f,
                 on ? 0.98f : lerp(0.58f, 0.90f, glow), on ? Weight::semibold : Weight::medium, visage::Font::kCenter);
            text(canvas, context_, stationValue(context_, st.focus), cx - colW * 0.5f, y + px(24.0f), colW, px(14.0f),
                 9.5f, on ? 0.74f : lerp(0.42f, 0.66f, glow), Weight::regular, visage::Font::kCenter);
        }
    }

    std::shared_ptr<Pictured> pictured_;
    std::unique_ptr<visage::Frame> sourceStrip_;
    TapeTransportView transport_;
    BhHysteresisView bh_;
    std::vector<Hotspot*> stations_;
    float syncedKey_ = -1.0f;
    std::array<Smooth, kStationCount> glow_{};
    std::array<visage::GraphData, kStationCount> minis_{};
    int hover_ = -1;
    float drawnKey_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context, std::shared_ptr<Pictured> pictured) {
    return std::make_unique<Stage>(context, std::move(pictured));
}

} // namespace rm::ui
