// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Sendust's stage, played live:
//   - The Echo Field: the echo's time across, Feedback up, both on true axes. Its contours are how long a quiet
//     repeat rings (rm/tape.h's loop math, for this Pattern, Routing, Varispeed, Smear and the dub filter's peak);
//     the bloom above them starts at the lowest Feedback the loop can grow from: 100%, or lower with Dub Resonance
//     up, where one head grows and several hold on a little past it. One handle sets time
//     and feedback together; the motor's light shows where the tape is now and glides there with the motor's
//     inertia, bending the pitch as a real transport does.
//   - The Tape Loop: what is on the tape, round the loop past the record head and the four playback heads, from
//     the engine's own history. Hold it to put a thumb on the reel; the wheel bends Varispeed.
//   - Perform pads: Throw, Kick, Reverse, Freeze and Brake. A tap latches, a hold plays for as long as it is held;
//     Kick only hits.
//   - The six stations below open the deck's pages.
#include "panels.h"
#include "pictures.h"

#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/learn.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>

#include <algorithm>
#include <array>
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

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kHeroY = 50.0f, kHeroH = 242.0f;
constexpr float kFieldX = kMarginX, kFieldW = 700.0f;
constexpr float kLoopX = kFieldX + kFieldW + 16.0f, kLoopW = 324.0f;
constexpr float kPadsX = kLoopX + kLoopW + 12.0f, kPadsW = kMarginX + kStageW - kPadsX;
constexpr float kMiniY = 304.0f, kMiniH = 44.0f, kStationLine = 358.0f;
constexpr float kFeedbackMax = 1.15f;
constexpr Axis kTimeAxis{20.0f, 2000.0f, true};

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Tape", Focus::tape},
    {"Heads", Focus::heads},
    {"Dub Loop", Focus::dub},
    {"Space", Focus::space},
    {"Tone", Focus::tone},
    {"Output", Focus::output},
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

double hostBpm(const Context& ctx) {
    return std::clamp(static_cast<double>(ctx.model.visuals().engine.bpm), 20.0, 400.0);
}

// A division's echo time at the host's tempo, as the engine plays it.
double divisionMs(int index, double bpm) {
    const auto i = static_cast<std::size_t>(std::clamp(index, 0, static_cast<int>(choices::headBeats.size()) - 1));
    return std::clamp(choices::headBeatQuarters[i] * 60000.0 / bpm, 20.0, 2000.0);
}

int nearestDivision(double ms, double bpm) {
    int best = 0;
    double bestErr = 1.0e9;
    for (int i = 0; i < static_cast<int>(choices::headBeats.size()); ++i) {
        const double err = std::abs(std::log(divisionMs(i, bpm)) - std::log(std::max(ms, 1.0)));
        if (err < bestErr - 1.0e-9) {
            bestErr = err;
            best = i;
        }
    }
    return best;
}

// The echo's time as set: Tap Time, or the division at the host's tempo.
double setEchoMs(const Context& ctx) {
    return flagOf(ctx, ParamId::headSync)
               ? divisionMs(choiceOf(ctx, ParamId::headBeats), hostBpm(ctx))
               : std::clamp(static_cast<double>(ctx.model.get(ParamId::head1Time)), 20.0, 2000.0);
}

// The tape's speed against the speed it recorded at, as it plays: Varispeed with its modulation.
double tapeRatio(const Context& ctx) {
    const double st = static_cast<double>(ctx.model.played(static_cast<int>(ParamId::varispeed)));
    return std::exp2(std::clamp(st, -12.0, 12.0) / 12.0);
}

// Where each head's repeat lands for an echo set at `setMs`: the pattern at the tape's speed, as rm/tape.h's
// headDelayTimesMs plays it.
std::array<double, kHeadCount> headTimesAt(const Context& ctx, double setMs) {
    const auto& ratios = headRatios(static_cast<HeadPattern>(choiceOf(ctx, ParamId::headPattern)));
    const double baseMs = setMs / tapeRatio(ctx);
    std::array<double, kHeadCount> out{};
    for (std::size_t i = 0; i < kHeadCount; ++i)
        out[i] = std::clamp(baseMs * ratios[i], kHeadMinMs, kHeadMaxMs);
    return out;
}

// One pass of the loop from each head: its time, and the smear's.
std::array<double, kHeadCount> loopTimesAt(const Context& ctx, double setMs) {
    auto out = headTimesAt(ctx, setMs);
    const double smear = smearDelayMs(static_cast<double>(ctx.model.played(static_cast<int>(ParamId::smear))));
    for (double& t : out)
        t += smear;
    return out;
}

// Each head's part in the loop's strongest mode, as the engine normalises it (rm/tape.h's loopModeAt): the
// pattern's scan and the bound worked out once for a picture, and at each echo time the one that holds.
class LoopTaps {
  public:
    explicit LoopTaps(const Context& ctx)
        : routing_(static_cast<DubRouting>(choiceOf(ctx, ParamId::routing))),
          pattern_(static_cast<HeadPattern>(choiceOf(ctx, ParamId::headPattern))) {
        const double cf = static_cast<double>(ctx.model.played(static_cast<int>(ParamId::crossFeed)));
        spaced_ = loopMode(routing_, cf, pattern_).taps;
        pressed_ = kroneckerBoundMode(cf).taps;
    }

    const std::array<double, kHeadCount>& at(const Context& ctx, double setMs) const {
        return loopPressed(routing_, pattern_, headTimesAt(ctx, setMs)) ? pressed_ : spaced_;
    }

  private:
    DubRouting routing_;
    HeadPattern pattern_;
    std::array<double, kHeadCount> spaced_{}, pressed_{};
};

std::string ringsText(double seconds) {
    if (!std::isfinite(seconds))
        return "blooms";
    char buf[32];
    if (seconds >= 10.0)
        std::snprintf(buf, sizeof buf, "rings %.0f s", seconds);
    else if (seconds >= 1.0)
        std::snprintf(buf, sizeof buf, "rings %.1f s", seconds);
    else
        std::snprintf(buf, sizeof buf, "rings %.0f ms", seconds * 1000.0);
    return buf;
}

std::string timeText(const Context& ctx, double ms) {
    if (flagOf(ctx, ParamId::headSync))
        return std::string(choices::headBeats[static_cast<std::size_t>(nearestDivision(ms, hostBpm(ctx)))]);
    return msText(ms);
}

unsigned headColour(std::size_t h) {
    return h == 0 ? oxideColour() : hba::ui::colour::lerpArgb(oxideColour(), dubColour(), static_cast<float>(h) / 3.0f);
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
    case Focus::space:
        return "Spring " + pct(m.get(ParamId::spring)) + "  Smear " + pct(m.get(ParamId::smear));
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

// A switch in the Echo Field's header: a click flips it.
class PillToggle final : public Panel {
  public:
    PillToggle(Context& ctx, ParamId id, const char* label, unsigned activeCol)
        : Panel(ctx), id_(id), label_(label), activeCol_(activeCol) {}

    void tick() override {
        if (!isDrawing())
            return;
        const float k = context_.model.get(id_) * 7.0f + (hovered_ ? 1.0f : 0.0f);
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
        context_.model.begin(id_);
        context_.model.set(id_, flagOf(context_, id_) ? 0.0f : 1.0f);
        context_.model.end(id_);
        redraw();
    }

  private:
    ParamId id_;
    const char* label_;
    unsigned activeCol_;
    bool hovered_ = false;
    float drawnKey_ = -1.0f;
};

// A choice in the Echo Field's header: click steps it (Shift steps back), the wheel steps it.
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
        if (hba::kit::WheelSteps::notches(e) == 0.0f)
            return false;
        if (const int by = wheelSteps_.step(e); by != 0)
            stepChoice(by, true);
        return true;
    }

  private:
    hba::kit::WheelSteps wheelSteps_{*this};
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

// A perform pad. A tap latches it and a hold plays it for as long as it is held; a hit pad (the spring kick) plays
// only while held, so every press is one hit. Return or Space presses it, right-click opens its menu (MIDI learn
// included).
class PerformPad final : public Panel {
  public:
    enum class Mode { latchOrHold, hit };

    PerformPad(Context& ctx, ParamId id, const char* label, unsigned colour, Mode mode)
        : Panel(ctx), id_(id), label_(label), colour_(colour), mode_(mode),
          spot_(
              ctx, [this] { return std::string(label_) + (flagOf(context_, id_) ? ", on" : ", off"); },
              [this] {
                  press();
                  release(Let::tap);
              }) {
        addChild(&spot_);
    }

    // The editor closing mid-press lets go as the window losing focus does: nothing is left playing unheld.
    ~PerformPad() override {
        release(Let::cancel);
        finish();
    }

    void resized() override { spot_.setBounds(0.0f, 0.0f, width(), height()); }

    void tick() override {
        if (held_)
            heldFor_ += context_.dt;
        if (pending_ && (releaseIn_ -= context_.dt) <= 0.0f)
            finish();
        if (!isDrawing())
            return;
        light_.target = flagOf(context_, id_) ? 1.0f : 0.0f;
        const bool moving = light_.step(context_.dt, 0.035f);
        Key k;
        k(light_.value)(hovered_ ? 1.0 : 0.0)(held_ ? 1.0 : 0.0)(static_cast<double>(hba::kit::learnKey(context_)));
        if (moving || k.asFloat() != drawnKey_) {
            drawnKey_ = k.asFloat();
            spot_.sync();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const float w = width(), h = height(), r = px(6.0f);
        const float lit = light_.value;
        canvas.setColor(hba::ui::colour::lerpArgb(t.inkA(hovered_ ? 0.075f : 0.045f),
                                                  hba::ui::colour::withAlpha(colour_, 0.30f), lit));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, r);
        if (lit > 0.01f) {
            canvas.setColor(hba::ui::colour::withAlpha(colour_, 0.16f * lit));
            canvas.roundedRectangle(-px(3.0f), -px(3.0f), w + px(6.0f), h + px(6.0f), r + px(3.0f));
        }
        canvas.setColor(hba::ui::colour::lerpArgb(t.inkA(held_ ? 0.34f : (hovered_ ? 0.24f : 0.12f)), colour_, lit));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, r, std::max(1.0f, px(1.0f)));

        const float led = px(5.0f);
        canvas.setColor(hba::ui::colour::lerpArgb(t.inkA(0.16f), colour_, lit));
        canvas.circle(w - px(12.0f) - led * 0.5f, px(10.0f) - led * 0.5f, led);
        caps(canvas, context_, label_, px(10.0f), px(6.0f), px(12.0f), lit > 0.5f ? 0.98f : 0.78f, 9.0f,
             visage::Font::kLeft, 0.0f, lit > 0.5f ? colour_ : hba::kit::kInk);
        if (hba::kit::drawLearnMark(canvas, context_, static_cast<int>(id_), px(10.0f), h - px(16.0f), px(10.0f)) ==
            0.0f) {
            caps(canvas, context_, mode_ == Mode::hit ? "HIT" : "TAP  \xc2\xb7  HOLD", px(10.0f), h - px(16.0f),
                 px(10.0f), 0.32f, 7.4f);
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
        if (held_)
            return; // a second button mid-press: only the first one's release ends it
        if (e.isRightButton()) {
            hba::kit::showControlMenu(context_, *this, static_cast<int>(id_), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        button_ = e.button_id;
        press();
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (!held_ || (e.button_id != button_ && !e.isCancelled()))
            return;
        release(e.isCancelled() ? Let::cancel : Let::up);
    }

  private:
    // How a press ended: a tap from the keyboard or a screen reader, the button let go, or the press taken away
    // (the window lost focus, or the editor closed).
    enum class Let { tap, up, cancel };

    // A hold is held this long; a hit stays on at least this long, so the engine reads it whatever the host's
    // block size (4096 samples at 44.1 kHz is 93 ms).
    static constexpr float kHoldSeconds = 0.22f, kHitSeconds = 0.15f;

    void press() {
        if (pending_)
            finish();
        if (open_)
            return;
        wasOn_ = flagOf(context_, id_);
        held_ = true;
        heldFor_ = 0.0f;
        context_.model.begin(id_);
        open_ = true;
        context_.model.set(id_, mode_ == Mode::hit || !wasOn_ ? 1.0f : 0.0f);
        redraw();
    }

    // A hold ends the pad's play; a tap leaves it latched; a press taken away puts the pad back as it was. A hit
    // lasts long enough for the engine to hear it.
    void release(Let how) {
        if (!held_)
            return;
        held_ = false;
        if (mode_ == Mode::hit)
            settleTo_ = 0.0f;
        else if (how == Let::cancel)
            settleTo_ = wasOn_ ? 1.0f : 0.0f;
        else
            settleTo_ = how == Let::up && !wasOn_ && heldFor_ >= kHoldSeconds ? 0.0f : -1.0f;
        releaseIn_ = mode_ == Mode::hit && how != Let::cancel ? kHitSeconds - heldFor_ : 0.0f;
        pending_ = true;
        if (releaseIn_ <= 0.0f)
            finish();
        redraw();
    }

    void finish() {
        pending_ = false;
        if (!open_)
            return;
        if (settleTo_ >= 0.0f)
            context_.model.set(id_, settleTo_);
        context_.model.end(id_);
        open_ = false;
    }

    ParamId id_;
    const char* label_;
    unsigned colour_;
    Mode mode_;
    Hotspot spot_;
    Smooth light_{};
    bool hovered_ = false, held_ = false, wasOn_ = false, open_ = false, pending_ = false;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    float heldFor_ = 0.0f, releaseIn_ = 0.0f, settleTo_ = -1.0f; // settleTo_ < 0: leave the pad as the press set it
    float drawnKey_ = -1.0f;
};

// The tape as a loop: what is on it, from the engine's history, passing the record head at the top and the four
// playback heads at their times round it. Holding it is a thumb on the reel (Brake); the wheel bends Varispeed.
class TapeLoop final : public Panel {
  public:
    TapeLoop(Context& ctx, std::shared_ptr<Pictured> pictured) : Panel(ctx), pictured_(std::move(pictured)) {}

    ~TapeLoop() override { letGo(); }

    void tick() override {
        if (!isDrawing())
            return;
        const auto& e = context_.model.visuals().engine;
        const auto heads = headMsNow();
        const double longest = std::max({heads[0], heads[1], heads[2], heads[3], 200.0});
        span_.target = static_cast<float>(std::clamp(longest * 1.18, 240.0, kTapeHistoryBins * kTapeHistoryBinMs));
        if (span_.value <= 0.0f)
            span_.snap(span_.target);
        const bool moving = span_.step(context_.dt, 0.12f, 0.5f);
        if (e.springLevel > 1.0e-3f)
            coil_ += context_.dt * 7.0f;
        // Silence on the tape looks the same wherever the write head is: only what is written moves the picture.
        bool written = false;
        const int bins = std::min(kTapeHistoryBins, static_cast<int>(span_.value / kTapeHistoryBinMs) + 1);
        for (int age = 0; age < bins && !written; ++age) {
            const int idx = ((e.tapeHistoryHead - 1 - age) % kTapeHistoryBins + kTapeHistoryBins) % kTapeHistoryBins;
            written = e.tapeHistory[static_cast<std::size_t>(idx)] > 2.0e-3f;
        }
        Key k;
        k(pictured_->key())(span_.value)(hovered_ ? 1.0 : 0.0)(braking_ ? 1.0 : 0.0)(
            written ? static_cast<double>(e.tapeHistoryHead) : -1.0)(std::round(e.springLevel * 400.0f))(e.reverseMix)(
            e.motorSpeed)(std::round(e.tapePitch * 20.0f))(e.tapeMs)(heads[0] + heads[1] + heads[2] + heads[3])(
            static_cast<double>(context_.model.get(ParamId::freeze)))(context_.model.get(ParamId::varispeed))(
            context_.model.get(ParamId::feedback))(context_.model.get(ParamId::headSync))(
            context_.model.get(ParamId::headBeats))(context_.model.get(ParamId::head1Time))(e.bpm);
        if (moving || k.asFloat() != drawnKey_) {
            drawnKey_ = k.asFloat();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        const auto& e = context_.model.visuals().engine;
        const float w = width(), h = height();
        const bool frozen = flagOf(context_, ParamId::freeze);
        const bool braked = flagOf(context_, ParamId::brake) || e.motorSpeed < 0.98f;

        canvas.setColor(t.inkA(braking_ ? 0.05f : (hovered_ ? 0.04f : 0.03f)));
        canvas.roundedRectangle(0.0f, 0.0f, w, h, px(6.0f));
        canvas.setColor(t.inkA(braking_ ? 0.22f : (hovered_ ? 0.14f : 0.08f)));
        canvas.roundedRectangleBorder(0.5f, 0.5f, w - 1.0f, h - 1.0f, px(6.0f), 1.0f);

        caps(canvas, context_, "TAPE LOOP", px(12.0f), px(9.0f), px(12.0f), 0.52f, 8.0f);
        std::string state = "RUNNING";
        unsigned stateCol = hba::kit::kInk;
        if (braked) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "BRAKE  %d%%", static_cast<int>(std::lround(e.motorSpeed * 100.0f)));
            state = buf;
            stateCol = fluxColour();
        } else if (frozen) {
            state = "SOUND ON SOUND";
            stateCol = dubColour();
        } else if (e.reverseMix > 0.5f) {
            state = "REVERSE";
            stateCol = oxideColour();
        }
        caps(canvas, context_, state, w - px(12.0f) - px(150.0f), px(9.0f), px(12.0f), 0.72f, 8.0f,
             visage::Font::kRight, px(150.0f), stateCol);

        const float cx = w * 0.5f, cy = h * 0.5f + px(14.0f);
        const float radius = std::max(px(30.0f), (h - px(44.0f)) * 0.5f - px(26.0f));
        const float span = std::max(span_.value, 1.0f);
        const auto angleAt = [span](double ms) {
            return static_cast<float>(-0.5 * std::numbers::pi + 2.0 * std::numbers::pi * ms / span);
        };

        // The tape, and what is written on it: the newest at the record head, older round the loop.
        canvas.setColor(t.inkA(braked ? 0.06f : 0.11f));
        canvas.ring(cx - radius, cy - radius, radius * 2.0f, std::max(1.0f, px(1.0f)));
        const unsigned ink = frozen ? dubColour() : oxideColour();
        const float bar = std::max(1.0f, px(1.6f));
        const int bins = std::min(kTapeHistoryBins, static_cast<int>(span / kTapeHistoryBinMs));
        for (int age = 0; age < bins; ++age) {
            const int idx = ((e.tapeHistoryHead - 1 - age) % kTapeHistoryBins + kTapeHistoryBins) % kTapeHistoryBins;
            const float level = e.tapeHistory[static_cast<std::size_t>(idx)];
            if (!(level > 2.0e-3f))
                continue;
            const float u = std::clamp((20.0f * std::log10(level) + 54.0f) / 54.0f, 0.0f, 1.0f);
            const double ms = (static_cast<double>(age) + 0.5) * kTapeHistoryBinMs;
            const float a = angleAt(ms);
            const float ca = std::cos(a), sa = std::sin(a);
            const float r0 = radius - u * px(7.0f), r1 = radius + u * px(20.0f);
            const float fade = 1.0f - 0.55f * static_cast<float>(ms / span);
            canvas.setColor(hba::ui::colour::withAlpha(ink, (0.22f + 0.70f * u) * fade));
            canvas.segment(cx + ca * r0, cy + sa * r0, cx + ca * r1, cy + sa * r1, bar, true);
        }

        // The spring, ringing inside the loop.
        if (e.springLevel > 1.0e-3f) {
            const float amp = std::min(px(5.0f), px(1.0f) + e.springLevel * px(28.0f));
            const float rr = radius * 0.80f;
            canvas.setColor(hba::ui::colour::withAlpha(dubColour(), std::min(0.7f, 0.2f + e.springLevel * 4.0f)));
            constexpr int kCoil = 96;
            for (int i = 0; i < kCoil; ++i) {
                const auto at = [&](int k) {
                    const float a = 2.0f * std::numbers::pi_v<float> * static_cast<float>(k) / kCoil;
                    const float rad = rr + amp * std::sin(a * 18.0f + coil_);
                    return visage::Point{cx + std::cos(a) * rad, cy + std::sin(a) * rad};
                };
                const auto p0 = at(i), p1 = at(i + 1);
                canvas.segment(p0.x, p0.y, p1.x, p1.y, std::max(1.0f, px(1.0f)), true);
            }
        }

        // The record head and the four playback heads, each lit by its level.
        const auto headBlock = [&](float a, unsigned colour, float alpha, const char* tag) {
            const float ca = std::cos(a), sa = std::sin(a);
            const float rb = radius + px(27.0f);
            const float tx = -sa * px(7.0f), ty = ca * px(7.0f);
            canvas.setColor(hba::ui::colour::withAlpha(colour, alpha));
            canvas.segment(cx + ca * rb - tx, cy + sa * rb - ty, cx + ca * rb + tx, cy + sa * rb + ty, px(4.0f), true);
            caps(canvas, context_, tag, cx + ca * (rb + px(12.0f)) - px(14.0f), cy + sa * (rb + px(12.0f)) - px(5.0f),
                 px(10.0f), std::max(alpha, 0.4f), 7.4f, visage::Font::kCenter, px(28.0f), colour);
        };
        headBlock(angleAt(0.0), t.ink, 0.85f, "REC");
        const auto heads = headMsNow();
        const auto& rest = pictured_->rest();
        static constexpr std::array<const char*, kHeadCount> kTags{"1", "2", "3", "4"};
        for (std::size_t hd = 0; hd < kHeadCount; ++hd) {
            const float lvl = static_cast<float>(std::clamp(rest.headLvl[hd], 0.0, 1.0));
            const float signal = std::clamp(e.headLevel[hd] * 3.0f, 0.0f, 1.0f);
            headBlock(angleAt(heads[hd]), headColour(hd), lvl < 0.01f ? 0.18f : 0.45f + 0.5f * std::max(lvl, signal),
                      kTags[hd]);
        }

        // What it is doing, in the middle.
        const double echoMs = setEchoMs(context_);
        const std::string big = timeText(context_, echoMs);
        text(canvas, context_, big, cx - radius, cy - px(24.0f), radius * 2.0f, px(26.0f), 21.0f, 0.95f,
             Weight::semibold, visage::Font::kCenter);
        const float fb = context_.model.played(static_cast<int>(ParamId::feedback));
        const double rings = loopT60Seconds(loopTimesAt(context_, echoMs), LoopTaps(context_).at(context_, echoMs),
                                            fb * pictured_->now().dubPeak);
        text(canvas, context_, pct(fb) + "  \xc2\xb7  " + (frozen ? std::string("held") : ringsText(rings)),
             cx - radius, cy + px(4.0f), radius * 2.0f, px(14.0f), 10.5f, 0.66f, Weight::regular,
             visage::Font::kCenter);
        std::string motor;
        const float vari = context_.model.get(ParamId::varispeed);
        if (std::abs(e.tapePitch) > 0.05f) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%s %+.1f ST", e.tapePitch > 0.0f ? "\xe2\x96\xb2" : "\xe2\x96\xbc",
                          static_cast<double>(e.tapePitch));
            motor = buf;
        } else if (std::abs(vari) > 0.01f) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "VARISPEED %+.1f ST", static_cast<double>(vari));
            motor = buf;
        }
        if (!motor.empty())
            caps(canvas, context_, motor, cx - radius, cy + px(22.0f), px(10.0f), 0.85f, 7.8f, visage::Font::kCenter,
                 radius * 2.0f, fluxColour());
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
        if (braking_)
            return; // a second button mid-press: only the first one's release lets go
        if (e.isRightButton()) {
            hba::kit::showControlMenu(context_, *this, static_cast<int>(ParamId::brake), e.position);
            return;
        }
        if (!e.isLeftButton() || flagOf(context_, ParamId::brake))
            return;
        braking_ = true;
        button_ = e.button_id;
        context_.model.begin(ParamId::brake);
        context_.model.set(ParamId::brake, 1.0f);
        redraw();
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (e.button_id != button_ && !e.isCancelled())
            return;
        letGo();
        redraw();
    }
    bool mouseWheel(const visage::MouseEvent& e) override {
        const float turn = hba::kit::WheelSteps::notches(e);
        if (turn == 0.0f)
            return false;
        const int tenths = wheelSteps_.add(turn * (e.isShiftDown() ? 1.0f : 10.0f)); // it is set in tenths
        if (tenths == 0)
            return true;
        const float next = std::round(context_.model.get(ParamId::varispeed) * 10.0f + static_cast<float>(tenths));
        context_.model.beginNudge(static_cast<int>(ParamId::varispeed));
        context_.model.set(ParamId::varispeed, std::clamp(next / 10.0f, -12.0f, 12.0f));
        context_.model.end(ParamId::varispeed);
        return true;
    }

  private:
    hba::kit::WheelSteps wheelSteps_{*this};
    // The thumb comes off the reel: on release, when the window loses focus mid-press and when the editor closes.
    void letGo() {
        if (!braking_)
            return;
        braking_ = false;
        context_.model.set(ParamId::brake, 0.0f);
        context_.model.end(ParamId::brake);
    }

    std::array<double, kHeadCount> headMsNow() const {
        const auto& e = context_.model.visuals().engine;
        if (e.active)
            return {e.headMs[0], e.headMs[1], e.headMs[2], e.headMs[3]};
        return pictured_->now().headMs;
    }

    std::shared_ptr<Pictured> pictured_;
    Smooth span_{};
    float coil_ = 0.0f;
    bool hovered_ = false, braking_ = false;
    visage::MouseButton button_ = visage::kMouseButtonNone;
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
          field_(ctx), syncPill_(ctx, ParamId::headSync, "SYNC", oxideColour()),
          patternPill_(ctx, ParamId::headPattern, static_cast<int>(choices::headPattern.size()), oxideColour(),
                       Focus::heads),
          routingPill_(ctx, ParamId::routing, static_cast<int>(choices::routing.size()), dubColour(), Focus::dub),
          loop_(ctx, pictured_),
          pads_{{{ctx, ParamId::dubThrow, "THROW", oxideColour(), PerformPad::Mode::latchOrHold},
                 {ctx, ParamId::kick, "KICK", dubColour(), PerformPad::Mode::hit},
                 {ctx, ParamId::reverse, "REVERSE", oxideColour(), PerformPad::Mode::latchOrHold},
                 {ctx, ParamId::freeze, "FREEZE", dubColour(), PerformPad::Mode::latchOrHold},
                 {ctx, ParamId::brake, "BRAKE", fluxColour(), PerformPad::Mode::latchOrHold}}} {
        addChild(sourceStrip_.get());
        addChild(&field_);
        addChild(&syncPill_);
        addChild(&patternPill_);
        addChild(&routingPill_);
        addChild(&loop_);
        for (auto& pad : pads_)
            addChild(&pad);
        buildField();
        for (int i = 0; i < kStationCount; ++i) {
            const auto& st = kStations[static_cast<std::size_t>(i)];
            stations_.push_back(&add<Hotspot>(
                ctx,
                [&ctx, st] {
                    return std::string(st.name) + " page" + (ctx.focus == st.focus ? ", open" : "") + ", " +
                           stationValue(ctx, st.focus);
                },
                [&ctx, st] { ctx.openStation(st.focus); }));
            stations_.back()->setRow(&stations_);
        }
    }

    void resized() override {
        sourceStrip_->setBounds(px(560.0f), px(12.0f), px(660.0f), px(26.0f));
        field_.setBounds(px(kFieldX), px(kHeroY), px(kFieldW), px(kHeroH));
        const float pillY = px(kHeroY + 5.0f), pillH = px(18.0f), right = kFieldX + kFieldW - 14.0f;
        routingPill_.setBounds(px(right - 84.0f), pillY, px(84.0f), pillH);
        patternPill_.setBounds(px(right - 84.0f - 6.0f - 76.0f), pillY, px(76.0f), pillH);
        syncPill_.setBounds(px(right - 84.0f - 6.0f - 76.0f - 6.0f - 48.0f), pillY, px(48.0f), pillH);
        loop_.setBounds(px(kLoopX), px(kHeroY), px(kLoopW), px(kHeroH));
        const float gap = 8.0f;
        const float padH = (kHeroH - gap * static_cast<float>(pads_.size() - 1)) / static_cast<float>(pads_.size());
        for (std::size_t i = 0; i < pads_.size(); ++i)
            pads_[i].setBounds(px(kPadsX), px(kHeroY + static_cast<float>(i) * (padH + gap)), px(kPadsW), px(padH));
        const float colW = px(kStageW / static_cast<float>(kStationCount));
        for (int i = 0; i < kStationCount; ++i) {
            stations_[static_cast<std::size_t>(i)]->setBounds(stationX(i) - colW * 0.5f, px(kMiniY - 4.0f), colW,
                                                              px(kStationLine + 44.0f - kMiniY));
        }
    }

    void tick() override {
        if (!isDrawing())
            return;
        stepMotor();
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
            context_.openStation(kStations[static_cast<std::size_t>(st)].focus);
    }

  private:
    static constexpr std::size_t kTrail = 28;

    // Where the motor has the tape now, in the field's units, and the last moments of its path.
    void stepMotor() {
        const auto& e = context_.model.visuals().engine;
        const float fb = context_.model.played(static_cast<int>(ParamId::feedback)) / kFeedbackMax;
        const float x =
            kTimeAxis.unit(e.active ? std::clamp(static_cast<float>(e.tapeMs * tapeRatio(context_)), 20.0f, 2000.0f)
                                    : static_cast<float>(setEchoMs(context_)));
        const visage::Point now{std::clamp(x, 0.0f, 1.0f), std::clamp(fb, 0.0f, 1.0f)};
        trailHead_ = (trailHead_ + 1) % kTrail;
        trail_[trailHead_] = now;
        if (trailCount_ < kTrail)
            trailCount_++;
        float reach = 0.0f;
        for (std::size_t i = 0; i < trailCount_; ++i)
            reach = std::max(reach, std::hypot(trail_[i].x - now.x, trail_[i].y - now.y));
        motorMoving_ = reach > 1.0e-4f || std::abs(e.tapePitch) > 0.02f;
    }

    void buildField() {
        auto& g = field_;
        g.setInsets(40.0f, 30.0f, 14.0f, 22.0f);
        g.plotOnly = true;
        const auto yUnit = [](float v) { return std::clamp(v / kFeedbackMax, 0.0f, 1.0f); };
        const auto yValue = [](float u) { return std::clamp(u, 0.0f, 1.0f) * kFeedbackMax; };
        {
            auto h = hba::kit::handle(context_.model, "Echo", ParamId::head1Time, ParamId::feedback);
            h.xUnit = [](float ms) { return kTimeAxis.unit(std::clamp(ms, 20.0f, 2000.0f)); };
            h.xValue = [](float u) { return kTimeAxis.value(u); };
            h.yUnit = yUnit;
            h.yValue = yValue;
            h.shown = [this] { return !flagOf(context_, ParamId::headSync); };
            g.addHandle(std::move(h));
        }
        {
            auto h = hba::kit::handle(context_.model, "Echo", ParamId::headBeats, ParamId::feedback);
            h.xUnit = [this](float index) {
                return kTimeAxis.unit(
                    static_cast<float>(divisionMs(static_cast<int>(std::lround(index)), hostBpm(context_))));
            };
            h.xValue = [this](float u) {
                return static_cast<float>(nearestDivision(kTimeAxis.value(u), hostBpm(context_)));
            };
            h.yUnit = yUnit;
            h.yValue = yValue;
            h.shown = [this] { return flagOf(context_, ParamId::headSync); };
            g.addHandle(std::move(h));
        }
        g.watch = [this] {
            Key k;
            k(pictured_->key())(hostBpm(context_))(context_.model.get(ParamId::headSync))(
                context_.model.get(ParamId::headPattern))(context_.model.get(ParamId::routing))(context_.model.played(
                static_cast<int>(ParamId::crossFeed)))(context_.model.played(static_cast<int>(ParamId::varispeed)))(
                context_.model.played(static_cast<int>(ParamId::smear)))(trail_[trailHead_].x)(trail_[trailHead_].y)(
                motorMoving_ ? 1.0 : 0.0)(std::round(context_.model.visuals().engine.tapePitch * 20.0f));
            return k.asFloat();
        };
        g.animate = [this] { return motorMoving_; };
        g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paintField(canvas, graph); };
        g.describe = [this](visage::Point u) {
            const double ms = kTimeAxis.value(u.x);
            const double fb = static_cast<double>(u.y) * kFeedbackMax;
            const double rings = loopT60Seconds(loopTimesAt(context_, ms), LoopTaps(context_).at(context_, ms),
                                                fb * pictured_->now().dubPeak);
            char buf[24];
            std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(fb * 100.0)));
            return timeText(context_, ms) + "  \xc2\xb7  " + buf + "  \xc2\xb7  " + ringsText(rings);
        };
    }

    void paintField(visage::Canvas& canvas, Graph& graph) {
        const auto& t = context_.theme;
        const auto& e = context_.model.visuals().engine;
        const bool sync = flagOf(context_, ParamId::headSync);
        const double bpm = hostBpm(context_);

        // Where the loop's strongest mode can pass unity it blooms, and the energy tank holds it at the edge instead of
        // letting it run away. Dub Resonance's peak lifts the loop above Feedback, so it can bloom below 100%.
        const double peak = pictured_->now().dubPeak;
        const float yBloom = graph.toY(std::clamp(static_cast<float>(1.0 / peak) / kFeedbackMax, 0.0f, 1.0f));
        canvas.setColor(hba::ui::colour::withAlpha(fluxColour(), 0.055f));
        canvas.rectangle(graph.plotX(), graph.plotY(), graph.plotW(), yBloom - graph.plotY());
        // With the Loop HPF near Dub Cutoff the filter passes less than unity, and the band can shrink to nothing.
        if (yBloom - graph.plotY() >= px(14.0f))
            caps(canvas, context_, "BLOOM", graph.plotX() + graph.plotW() - px(66.0f), graph.plotY() + px(4.0f),
                 px(10.0f), 0.55f, 7.6f, visage::Font::kRight, px(60.0f), fluxColour());

        std::vector<hba::kit::GridLine> xs;
        if (sync) {
            for (int i = 0; i < static_cast<int>(choices::headBeats.size()); ++i) {
                const std::string_view name = choices::headBeats[static_cast<std::size_t>(i)];
                const bool straight = name.find_first_of("T.") == std::string_view::npos;
                const double ms = divisionMs(i, bpm);
                if (i > 0 && ms <= divisionMs(i - 1, bpm) + 1.0e-6)
                    continue;
                xs.push_back({static_cast<float>(ms), straight ? std::string(name) : std::string(), straight});
            }
        } else {
            xs = {{20.0f, "20 ms", false},   {50.0f, "50 ms", false},   {100.0f, "100 ms", true},
                  {200.0f, "200 ms", false}, {500.0f, "500 ms", false}, {1000.0f, "1 s", true},
                  {2000.0f, "2 s", false}};
        }
        const std::vector<hba::kit::GridLine> ys{{0.0f, "0", false},
                                                 {0.25f, "25%", false},
                                                 {0.5f, "50%", false},
                                                 {0.75f, "75%", false},
                                                 {1.0f, "100%", true}};
        hba::kit::drawGrid(canvas, graph, kTimeAxis, xs, Axis{0.0f, kFeedbackMax}, ys);
        hba::kit::drawCaption(canvas, graph, "ECHO FIELD  \xc2\xb7  TIME \xc3\x97 FEEDBACK");

        // How long a quiet repeat rings, for this pattern, routing and dub filter: the field's contours.
        const LoopTaps loopTaps(context_);
        constexpr int kSteps = 96;
        const float thin = std::max(1.0f, px(1.0f));
        for (const double seconds : {0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0}) {
            float labelX = -1.0f, labelY = 0.0f;
            visage::Point prev{};
            for (int i = 0; i <= kSteps; ++i) {
                const float u = static_cast<float>(i) / kSteps;
                const double ms = kTimeAxis.value(u);
                const double fb =
                    loopFeedbackForT60(loopTimesAt(context_, ms), loopTaps.at(context_, ms), seconds) / peak;
                const float uy = static_cast<float>(fb) / kFeedbackMax;
                const visage::Point p{graph.toX(u), graph.toY(std::clamp(uy, 0.0f, 1.0f))};
                if (i > 0 && uy > 0.0f) {
                    canvas.setColor(hba::ui::colour::withAlpha(dubColour(), 0.30f));
                    canvas.segment(prev.x, prev.y, p.x, p.y, thin, true);
                }
                if (uy > 0.07f && uy < 0.84f)
                    labelX = p.x, labelY = p.y;
                prev = p;
            }
            if (labelX >= 0.0f) {
                char buf[16];
                std::snprintf(buf, sizeof buf, seconds < 1.0 ? "%.2g S" : "%.0f S", seconds);
                caps(canvas, context_, buf, labelX - px(34.0f), labelY - px(13.0f), px(10.0f), 0.62f, 7.4f,
                     visage::Font::kRight, px(32.0f), dubColour());
            }
        }

        // The four heads of this pattern, where their repeats land in time, by level.
        const auto& rest = pictured_->rest();
        // The field is in the time you set: what the tape plays is brought back by its speed.
        const double ratio = tapeRatio(context_);
        const auto heads =
            headTimesAt(context_, e.active ? static_cast<double>(e.tapeMs) * ratio : setEchoMs(context_));
        const float base = graph.toY(0.0f);
        for (std::size_t hd = 0; hd < kHeadCount; ++hd) {
            const float x = graph.toX(kTimeAxis.unit(static_cast<float>(heads[hd] * ratio)));
            const float lvl = static_cast<float>(std::clamp(rest.headLvl[hd], 0.0, 1.0));
            canvas.setColor(hba::ui::colour::withAlpha(headColour(hd), 0.25f + 0.6f * lvl));
            canvas.rectangle(x - px(1.5f), base - px(3.0f) - lvl * px(16.0f), px(3.0f), px(3.0f) + lvl * px(16.0f));
        }

        // The motor: where the tape is now, gliding to where the handle set it, with its pitch while it moves.
        const visage::Point now = trail_[trailHead_];
        for (std::size_t i = 1; i < trailCount_; ++i) {
            const auto& a = trail_[(trailHead_ + kTrail - i) % kTrail];
            const auto& b = trail_[(trailHead_ + kTrail - i + 1) % kTrail];
            const float fade = 1.0f - static_cast<float>(i) / static_cast<float>(kTrail);
            canvas.setColor(hba::ui::colour::withAlpha(fluxColour(), 0.55f * fade));
            canvas.segment(graph.toX(a.x), graph.toY(a.y), graph.toX(b.x), graph.toY(b.y),
                           std::max(1.0f, px(2.6f) * fade), true);
        }
        const float mx = graph.toX(now.x), my = graph.toY(now.y);
        canvas.setColor(hba::ui::colour::withAlpha(fluxColour(), 0.22f));
        canvas.circle(mx - px(9.0f), my - px(9.0f), px(18.0f));
        canvas.setColor(fluxColour());
        canvas.circle(mx - px(3.5f), my - px(3.5f), px(7.0f));
        if (std::abs(e.tapePitch) > 0.05f) {
            char buf[24];
            std::snprintf(buf, sizeof buf, "%+.1f ST", static_cast<double>(e.tapePitch));
            caps(canvas, context_, buf, mx + px(10.0f), my + px(6.0f), px(10.0f), 0.9f, 7.6f, visage::Font::kLeft, 0.0f,
                 fluxColour());
        }
        (void)t;
    }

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
                              ParamId::headBeats, ParamId::routing, ParamId::freeze, ParamId::brake, ParamId::reverse,
                              ParamId::tapeInDry, ParamId::subLock, ParamId::mixLock, ParamId::spring, ParamId::smear,
                              ParamId::springDecay, ParamId::varispeed, ParamId::shift})
            k(static_cast<double>(m.get(id)));
        const auto& v = m.visuals();
        for (const float db : {v.peakDbLeft, v.peakDbRight, v.inPeakDbLeft, v.inPeakDbRight})
            k(std::round(static_cast<double>(std::max(db, -90.0f))));
        return k.asFloat();
    }

    void drawSummary(visage::Canvas& canvas) {
        auto& m = context_.model;
        std::string line = choiceText(context_, ParamId::formulation) + " " + choiceText(context_, ParamId::speed) +
                           "  \xc2\xb7  " + choiceText(context_, ParamId::headPattern) + " " +
                           timeText(context_, setEchoMs(context_)) + "  \xc2\xb7  " +
                           choiceText(context_, ParamId::routing) + " " + pct(m.get(ParamId::feedback));
        if (flagOf(context_, ParamId::brake))
            line += "  \xc2\xb7  Braked";
        else if (flagOf(context_, ParamId::freeze))
            line += "  \xc2\xb7  Frozen";
        else if (flagOf(context_, ParamId::reverse))
            line += "  \xc2\xb7  Reverse";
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
                // The B-H loop on the Tape page's own fixed axes.
                const float cx = x + w * 0.5f, cy = y + h * 0.5f;
                canvas.setColor(hba::ui::colour::withAlpha(oxideColour(), 0.92f * bright));
                for (std::size_t k = 0; k < kBhPoints; k += 2) {
                    const std::size_t nxt = (k + 2) % kBhPoints;
                    canvas.segment(cx + p.bhH[k] * w * 0.46f, cy - p.bhM[k] * h * 0.46f, cx + p.bhH[nxt] * w * 0.46f,
                                   cy - p.bhM[nxt] * h * 0.46f, line, true);
                }
                break;
            }
            case Focus::heads: {
                const double maxHeadMs = std::max({p.headMs[0], p.headMs[1], p.headMs[2], p.headMs[3], 400.0});
                const float maxMs = static_cast<float>(std::min(4400.0, maxHeadMs * 1.25));
                hline(canvas, x, y + h - px(2.0f), w, 1.0f, t.inkA(0.14f * bright));
                for (std::size_t hd = 0; hd < kHeadCount; ++hd) {
                    const float bx = x + std::clamp(static_cast<float>(p.headMs[hd]) / maxMs, 0.04f, 0.96f) * w;
                    const float bh = std::max(px(3.0f), static_cast<float>(p.headLvl[hd]) * (h - px(6.0f)));
                    canvas.setColor(hba::ui::colour::withAlpha(headColour(hd), 0.90f * bright));
                    canvas.rectangle(bx - px(2.5f), y + h - px(2.0f) - bh, px(5.0f), bh);
                }
                break;
            }
            case Focus::dub:
                curve(p.dubFilterDb, kFloorDb, kCeilingDb, hba::ui::colour::withAlpha(dubColour(), 0.92f * bright));
                break;
            case Focus::space: {
                // The spring's ring: its level and how long it lasts across the mini's eight seconds.
                std::array<float, 64> ring{};
                const float level = 0.15f + 0.85f * m.get(ParamId::spring);
                const float decay = std::max(0.3f, m.get(ParamId::springDecay) * 0.001f);
                for (std::size_t k = 0; k < ring.size(); ++k) {
                    const float s = 8.0f * static_cast<float>(k) / static_cast<float>(ring.size() - 1);
                    const float env = level * std::pow(10.0f, -3.0f * s / decay);
                    ring[k] = 0.5f + 0.5f * env * std::sin(static_cast<float>(k) * 1.9f);
                }
                curve(ring, 0.0f, 1.0f, hba::ui::colour::withAlpha(dubColour(), 0.92f * bright));
                break;
            }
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
                const unsigned accent = st.focus == Focus::dub || st.focus == Focus::space ? dubColour() : t.accent;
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
    Graph field_;
    PillToggle syncPill_;
    ChoicePill patternPill_, routingPill_;
    TapeLoop loop_;
    std::array<PerformPad, 5> pads_;
    std::vector<Hotspot*> stations_;
    std::array<visage::Point, kTrail> trail_{};
    std::size_t trailHead_ = 0, trailCount_ = 0;
    bool motorMoving_ = false;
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
