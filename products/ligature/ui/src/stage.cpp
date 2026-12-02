// SPDX-License-Identifier: AGPL-3.0-or-later
// The stage: the song as a strip of sections and the bridges between them, over the score of the one in focus. The
// score is the music as it goes out: the harmony (each chord's name, numeral and job, and the tension line), then a
// piano roll per part with every note where, how high and how loud it is sent (lg::playNote, as the engine plays
// it), the chords' voices joined to the next chord's so voice-leading shows, and the groove's cells on the ruler.
// Every part of it is a control: launch and fire from the strip, click a chord for its neighbourhood, drag a chord's
// edge or its tension, click a part for its page, pin a note.
#include "panels.h"
#include "score.h"

#include <hba/kit/graph.h>
#include <hba/kit/mod.h>
#include <hba/kit/play.h>
#include <hba/kit/controls.h>

#include <visage/ui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace lg::ui {

namespace {

using hba::kit::drawDescription;

// ---- Geometry (design pixels, inside the stage) --------------------------------------------------------
constexpr float kMargin = 20.0f;
constexpr float kStripY = 34.0f, kStripH = 66.0f;
constexpr float kStripRight = 1104.0f;
constexpr float kScoreY = 108.0f;
constexpr float kHeaderW = 108.0f; // the lane headers, left of the plots
constexpr float kPlotX = kMargin + kHeaderW + 8.0f;
constexpr float kPlotRight = 1260.0f;
constexpr float kRulerH = 16.0f;
constexpr float kHarmonyY = 18.0f, kHarmonyH = 58.0f;
constexpr std::array<Role, 4> kLaneRoles{Role::melody, Role::chords, Role::arp, Role::bass};
constexpr std::array<float, 4> kLaneY{80.0f, 134.0f, 202.0f, 248.0f};
constexpr std::array<float, 4> kLaneH{50.0f, 64.0f, 42.0f, 42.0f};

std::string bpmText(double bpm) {
    char out[24];
    if (std::abs(bpm - std::round(bpm)) < 0.05)
        std::snprintf(out, sizeof out, "%d BPM", static_cast<int>(std::lround(bpm)));
    else
        std::snprintf(out, sizeof out, "%.1f BPM", bpm);
    return out;
}

// A length in steps as a musician says it.
std::string noteValue(float steps) {
    struct V {
        float steps;
        const char* name;
    };
    static constexpr std::array<V, 12> kValues{{{0.5f, "1/32"},
                                                {1.0f, "1/16"},
                                                {1.5f, "dotted 1/16"},
                                                {2.0f, "1/8"},
                                                {3.0f, "dotted 1/8"},
                                                {4.0f, "1/4"},
                                                {6.0f, "dotted 1/4"},
                                                {8.0f, "1/2"},
                                                {12.0f, "dotted 1/2"},
                                                {16.0f, "1 bar"},
                                                {32.0f, "2 bars"},
                                                {64.0f, "4 bars"}}};
    for (const auto& v : kValues)
        if (std::abs(steps - v.steps) < 0.02f)
            return v.name;
    char out[24];
    std::snprintf(out, sizeof out, "%.2f beats", static_cast<double>(steps) / 4.0);
    return out;
}

std::string noteText(int pitch) {
    static constexpr std::array<const char*, 12> kNames{"C",  "C#", "D",  "D#", "E",  "F",
                                                        "F#", "G",  "G#", "A",  "A#", "B"};
    return std::string(kNames[static_cast<std::size_t>(mod12(pitch))]) + std::to_string(pitch / 12 - 1);
}

// "bar 2, beat 3" from steps into the item.
std::string whereText(float steps) {
    const int bar = static_cast<int>(std::floor(steps / 16.0f)) + 1;
    const float beat = std::fmod(steps, 16.0f) / 4.0f + 1.0f;
    char out[40];
    if (std::abs(beat - std::round(beat)) < 0.01f)
        std::snprintf(out, sizeof out, "bar %d, beat %d", bar, static_cast<int>(std::lround(beat)));
    else
        std::snprintf(out, sizeof out, "bar %d, beat %.2f", bar, static_cast<double>(beat));
    return out;
}

bool pressedShift(const visage::MouseEvent& e) { return e.isShiftDown(); }

// `s`, shortened with an ellipsis until it fits `width` pixels at `size`.
std::string fitText(const Context& ctx, const std::string& s, float size, float width,
                    Weight weight = Weight::regular) {
    if (textWidth(ctx, s, size, weight) <= width)
        return s;
    std::string out = s;
    while (!out.empty()) {
        out.pop_back();
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xc0u) == 0x80u) // whole UTF-8 characters
            out.pop_back();
        if (textWidth(ctx, out + "\xe2\x80\xa6", size, weight) <= width)
            return out + "\xe2\x80\xa6";
    }
    return {};
}

// ---------------------------------------------------------------------------------------------------------
// The transport: play the preview (or what the host plays), where it is, and what it is about to do.

class Transport final : public visage::Frame, public Live {
  public:
    explicit Transport(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~Transport() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        const auto k = key();
        if (k != drawn_) {
            drawn_ = k;
            redraw();
        }
        hover_.step(ctx_.dt, 0.08f);
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.model.telemetry();
        const auto& th = ctx_.theme;
        const float d = ctx_.px(22.0f), bx = 0.0f, by = (height() - d) * 0.5f;
        // The play button: a ring that lights while it plays; the host's transport owns it while the host plays.
        canvas.setColor(t.playing ? th.accentA(0.95f) : th.inkA(0.12f + 0.1f * hover_.value));
        canvas.circle(bx, by, d);
        canvas.setColor(t.playing ? th.bg : th.inkA(t.hostPlaying ? 0.3f : 0.9f));
        if (t.previewPlaying || t.hostPlaying)
            canvas.rectangle(bx + d * 0.34f, by + d * 0.34f, d * 0.32f, d * 0.32f);
        else
            canvas.triangleRight(bx + d * 0.38f, by + d * 0.28f, d * 0.44f);
        float x = d + ctx_.px(12.0f);
        const char* mode = t.hostPlaying ? "HOST" : (t.previewPlaying ? "PREVIEW" : "STOPPED");
        x += caps(canvas, ctx_, mode, x, 0.0f, height(), t.playing ? 0.95f : 0.45f, 9.5f, visage::Font::kLeft, 0.0f,
                  t.playing ? th.accent : hba::kit::kInk) +
             ctx_.px(14.0f);
        // Where the playhead is, in the playing item's bars and beats.
        char pos[24] = "-";
        if (t.playing) {
            const int bar = static_cast<int>(std::floor(t.stepInItem / 16.0f)) + 1;
            const int beat = static_cast<int>(std::floor(std::fmod(t.stepInItem, 16.0f) / 4.0f)) + 1;
            std::snprintf(pos, sizeof pos, "%d.%d", bar, beat);
        }
        x += tabular(canvas, ctx_, pos, x, 0.0f, height(), 13.0f, 0.95f, Weight::medium) + ctx_.px(10.0f);
        x += tabular(canvas, ctx_, bpmText(t.playing ? t.bpm : ctx_.song().bpm), x, 0.0f, height(), 11.0f, 0.55f) +
             ctx_.px(16.0f);
        const std::string ahead = upcoming();
        if (!ahead.empty())
            caps(canvas, ctx_, ahead, x, 0.0f, height(), 0.9f, 9.5f, visage::Font::kLeft, 0.0f, th.accent);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.position.x <= ctx_.px(26.0f) && !ctx_.model.telemetry().hostPlaying)
            ctx_.model.togglePreview(ctx_.item);
    }
    void mouseEnter(const visage::MouseEvent&) override { hover_.target = 1.0f; }
    void mouseExit(const visage::MouseEvent&) override { hover_.target = 0.0f; }

  private:
    // What the performance is about to do: "B lands in 3", "bridge in 1".
    std::string upcoming() const {
        const auto& t = ctx_.model.telemetry();
        const auto& p = t.performance;
        const Song& s = ctx_.song();
        if (!t.playing)
            return {};
        if (p.planActive && p.planTarget >= 0 && p.planTarget < static_cast<int>(s.sections.size())) {
            const std::string letter = sectionLetter(p.planTarget);
            if (t.barsToStart > 0 && p.planBridge >= 0)
                return "Bridge in " + std::to_string(t.barsToStart) + "  \xc2\xb7  " + letter + " lands in " +
                       std::to_string(std::max(1, t.barsToLand));
            if (t.barsToLand >= 0)
                return letter + " lands in " + std::to_string(std::max(1, t.barsToLand));
        }
        if (p.item.isBridge() && p.target >= 0 && p.target < static_cast<int>(s.sections.size())) {
            if (p.hold)
                return "Holding  \xc2\xb7  let go to land";
            if (t.barsToLand >= 0)
                return sectionLetter(p.target) + " lands in " + std::to_string(std::max(1, t.barsToLand));
        }
        return {};
    }

    float key() const {
        const auto& t = ctx_.model.telemetry();
        return (t.playing ? 1.0f : 0.0f) + (t.hostPlaying ? 2.0f : 0.0f) + (t.previewPlaying ? 4.0f : 0.0f) +
               std::floor(t.stepInItem / 4.0f) * 8.0f + static_cast<float>(t.barsToLand) * 0.37f +
               static_cast<float>(t.barsToStart) * 0.61f + (t.performance.hold ? 0.5f : 0.0f) +
               static_cast<float>(t.bpm) * 0.0013f + hover_.value * 0.01f +
               static_cast<float>(ctx_.song().bpm) * 0.0017f;
    }

    Context& ctx_;
    Smooth hover_;
    float drawn_ = -1.0f;
};

// ---------------------------------------------------------------------------------------------------------
// The song strip: a tile per section, a knot per bridge, in ring order.

class SongStrip final : public visage::Frame, public Live {
  public:
    explicit SongStrip(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~SongStrip() override {
        if (holding_ >= 0)
            ctx_.model.hold(holding_, false); // a held bridge is let go with the editor
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        if (pressedFire_ >= 0 && holding_ < 0 &&
            std::chrono::steady_clock::now() - pressedAt_ > std::chrono::milliseconds(230)) {
            holding_ = pressedFire_; // held past a tap: the bridge builds until it is let go
            ctx_.model.hold(holding_, true);
        }
        const float k = key();
        if (k != drawn_) {
            drawn_ = k;
            layout();
            redraw();
        }
    }

    void resized() override { layout(); }

    void draw(visage::Canvas& canvas) override {
        freshen();
        const Song& s = ctx_.song();
        for (const auto& slot : slots_) {
            if (slot.add)
                drawAdd(canvas, slot);
            else if (slot.item.isBridge())
                drawKnot(canvas, slot, s);
            else
                drawTile(canvas, slot, s);
        }
        if (!said_.empty())
            drawDescription(canvas, ctx_, said_, saidAt_.x, saidAt_.y, width());
    }

    void mouseDown(const visage::MouseEvent& e) override {
        freshen();
        const int i = hit(e.position);
        if (i < 0)
            return;
        const auto slot = slots_[static_cast<std::size_t>(i)];
        if (slot.add) {
            ctx_.edit([](Document& d) { d.addSection(); });
            return;
        }
        if (e.shouldTriggerPopup()) {
            menu(slot, e.position);
            return;
        }
        if (buttonHit(slot, e.position)) {
            if (slot.item.isBridge()) {
                pressedFire_ = slot.item.index;
                pressedAt_ = std::chrono::steady_clock::now();
            } else {
                ctx_.model.launch(slot.item.index, pressedShift(e)); // Shift skips the bridge
            }
            redraw();
            return;
        }
        if (e.repeatClickCount() >= 2 && !slot.item.isBridge()) {
            rename(slot);
            return;
        }
        ctx_.focusOn(slot.item);
    }

    void mouseUp(const visage::MouseEvent&) override { releaseFire(); }
    void mouseMove(const visage::MouseEvent& e) override {
        freshen();
        const int i = hit(e.position);
        std::string said = i >= 0 ? describe(slots_[static_cast<std::size_t>(i)], e.position) : std::string();
        if (i != hover_ || said != said_) {
            hover_ = i;
            said_ = std::move(said);
            saidAt_ = e.position;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        said_.clear();
        redraw();
    }

  private:
    struct Slot {
        ItemRef item;
        bool add = false;
        float x = 0.0f, w = 0.0f;
    };
    std::string describe(const Slot& slot, visage::Point at) const;
    std::string said_;
    visage::Point saidAt_{};

    void releaseFire() {
        if (pressedFire_ < 0)
            return;
        if (holding_ >= 0)
            ctx_.model.hold(holding_, false);
        else
            ctx_.model.fire(pressedFire_);
        holding_ = -1;
        pressedFire_ = -1;
        redraw();
    }

    // The slots are the song's: lay them out again whenever the song changed since (a section removed, an undo, a
    // follower's song arriving between ticks), so no slot names an item the song no longer has.
    void freshen() {
        if (laidOut_ != ctx_.doc().revision())
            layout();
    }

    void layout() {
        laidOut_ = ctx_.doc().revision();
        const Song& s = ctx_.song();
        slots_.clear();
        const auto order = stripOrder(s);
        const int sections = static_cast<int>(s.sections.size());
        const int knots = static_cast<int>(order.size()) - sections;
        const bool canAdd = sections < kMaxSections;
        const float gap = 8.0f, addW = canAdd ? 40.0f : 0.0f;
        const float avail = kStripRight - kMargin - addW - gap * static_cast<float>(order.size() - (canAdd ? 0 : 1));
        // Knots a little over half a tile; closer to a tile when the strip is full, so their names have room.
        const float ratio = sections >= 3 ? 0.78f : 0.62f;
        const float unit = avail / (static_cast<float>(sections) + ratio * static_cast<float>(knots));
        const float tileW = std::min(250.0f, unit), knotW = std::min(170.0f, unit * ratio);
        float x = kMargin;
        for (const ItemRef item : order) {
            const float w = item.isBridge() ? knotW : tileW;
            slots_.push_back({item, false, x, w});
            x += w + gap;
        }
        if (canAdd)
            slots_.push_back({ItemRef::section(0), true, x, addW});
    }

    int hit(visage::Point p) const {
        const float x = p.x / ctx_.scale;
        for (std::size_t i = 0; i < slots_.size(); ++i)
            if (x >= slots_[i].x && x <= slots_[i].x + slots_[i].w)
                return static_cast<int>(i);
        return -1;
    }

    // The round launch (or fire) button at a slot's right.
    visage::Point buttonCentre(const Slot& slot) const {
        const float cy = slot.item.isBridge() ? kStripH * 0.5f : 20.0f;
        return {ctx_.px(slot.x + slot.w - 20.0f), ctx_.px(cy)};
    }
    bool buttonHit(const Slot& slot, visage::Point p) const {
        const auto c = buttonCentre(slot);
        return std::hypot(p.x - c.x, p.y - c.y) <= ctx_.px(14.0f);
    }

    float px(float v) const { return ctx_.px(v); }

    void drawButton(visage::Canvas& canvas, const Slot& slot, bool lit, bool fire) const {
        const auto c = buttonCentre(slot);
        const float d = px(22.0f);
        const auto& th = ctx_.theme;
        canvas.setColor(lit ? th.accentA(0.95f) : th.inkA(0.14f));
        canvas.circle(c.x - d * 0.5f, c.y - d * 0.5f, d);
        canvas.setColor(lit ? th.bg : th.inkA(0.85f));
        if (fire) { // a bolt-like double chevron: fire, or hold to build
            canvas.triangleRight(c.x - d * 0.22f, c.y - d * 0.2f, d * 0.3f);
            canvas.triangleRight(c.x + d * 0.02f, c.y - d * 0.2f, d * 0.3f);
        } else {
            canvas.triangleRight(c.x - d * 0.12f, c.y - d * 0.22f, d * 0.4f);
        }
    }

    void drawTile(visage::Canvas& canvas, const Slot& slot, const Song& s) const {
        const auto& th = ctx_.theme;
        const auto& t = ctx_.model.telemetry();
        const auto& sec = s.sections[static_cast<std::size_t>(slot.item.index)];
        const float x = px(slot.x), y = px(2.0f), w = px(slot.w), h = px(kStripH - 4.0f), r = px(9.0f);
        const bool focused = ctx_.item == slot.item;
        const bool playing = t.playing && t.performance.item == slot.item;
        const bool queued = t.playing && t.performance.planActive && t.performance.planTarget == slot.item.index;
        const bool hovered = hover_ >= 0 && &slots_[static_cast<std::size_t>(hover_)] == &slot;
        canvas.setColor(colour::key(sec.key, focused ? 0.22f : (hovered ? 0.16f : 0.11f)));
        canvas.roundedRectangle(x, y, w, h, r);
        canvas.setColor(focused ? th.accentA(0.9f) : th.inkA(hovered ? 0.18f : 0.09f));
        canvas.roundedRectangleBorder(x, y, w, h, r, focused ? px(1.5f) : px(1.0f));
        if (queued) {
            const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ctx_.now) * 6.0f);
            canvas.setColor(th.accentA(0.35f + 0.5f * pulse));
            canvas.roundedRectangleBorder(x - px(2.0f), y - px(2.0f), w + px(4.0f), h + px(4.0f), r + px(2.0f),
                                          px(1.5f));
        }
        // The letter, the name, the key and length.
        const float badge = px(18.0f);
        canvas.setColor(colour::keyBright(sec.key, 0.95f));
        canvas.roundedRectangle(x + px(10.0f), y + px(10.0f), badge, badge, px(4.0f));
        text(canvas, ctx_, sectionLetter(slot.item.index), x + px(10.0f), y + px(10.0f), badge, badge, 11.0f, 1.0f,
             Weight::semibold, visage::Font::kCenter, th.bg);
        text(canvas, ctx_, fitText(ctx_, sec.name, 14.0f, w - px(70.0f), Weight::semibold), x + px(34.0f), y + px(8.0f),
             w - px(70.0f), px(20.0f), 14.0f, 0.96f, Weight::semibold);
        const std::string bars = std::to_string(sec.bars) + (sec.bars == 1 ? " bar" : " bars");
        const std::string full = keyName(sec.key) + "  \xc2\xb7  " + bars;
        const float room = w - px(44.0f);
        text(canvas, ctx_,
             textWidth(ctx_, full, 10.5f) <= room
                 ? full
                 : fitText(ctx_, keyShort(sec.key) + "  \xc2\xb7  " + bars, 10.5f, room),
             x + px(34.0f), y + px(27.0f), room, px(14.0f), 10.5f, 0.55f);
        // The harmonic rhythm: each chord as long as it plays, the one sounding lit.
        const float rx = x + px(10.0f), rw = w - px(20.0f), ry = y + h - px(13.0f), rh = px(5.0f);
        float beats = 0.0f;
        for (const auto& c : sec.chords)
            beats += c.beats;
        float at = 0.0f;
        const float playStep = playing ? t.stepInItem : -1.0f;
        for (const auto& c : sec.chords) {
            const float cx = rx + rw * at / std::max(1.0f, beats), cw = rw * c.beats / std::max(1.0f, beats);
            const bool now = playStep >= at * 4.0f && playStep < (at + c.beats) * 4.0f;
            canvas.setColor(now ? th.accentA(0.95f) : colour::keyBright(sec.key, 0.32f));
            canvas.roundedRectangle(cx + px(1.0f), ry, std::max(px(2.0f), cw - px(2.0f)), rh, px(2.0f));
            at += c.beats;
        }
        if (playing) { // how far through this pass
            const float u = t.stepInItem / static_cast<float>(std::max(1, sec.bars * kStepsPerBar));
            canvas.setColor(th.accentA(0.85f));
            canvas.rectangle(x + r, y + h - px(1.5f), (w - 2.0f * r) * std::clamp(u, 0.0f, 1.0f), px(1.5f));
        }
        drawButton(canvas, slot, playing || queued, false);
    }

    void drawKnot(visage::Canvas& canvas, const Slot& slot, const Song& s) const {
        const auto& th = ctx_.theme;
        const auto& t = ctx_.model.telemetry();
        const auto& b = s.bridges[static_cast<std::size_t>(slot.item.index)];
        const auto& from = s.sections[static_cast<std::size_t>(b.from)];
        const auto& to = s.sections[static_cast<std::size_t>(b.to)];
        const float h = px(46.0f), x = px(slot.x), y = px(kStripH * 0.5f) - h * 0.5f, w = px(slot.w);
        const bool focused = ctx_.item == slot.item;
        const bool playing = t.playing && t.performance.item == slot.item;
        const bool planned = t.playing && t.performance.planActive && t.performance.planBridge == slot.item.index;
        const bool hovered = hover_ >= 0 && &slots_[static_cast<std::size_t>(hover_)] == &slot;
        // The key turning: from the departure's tint to the arrival's.
        const float a = focused ? 0.26f : (hovered ? 0.2f : 0.14f);
        canvas.setColor(
            visage::Brush::horizontal(visage::Color(colour::key(from.key, a)), visage::Color(colour::key(to.key, a))));
        canvas.roundedRectangle(x, y, w, h, h * 0.5f);
        canvas.setColor(focused ? th.accentA(0.9f) : th.inkA(hovered ? 0.18f : 0.09f));
        canvas.roundedRectangleBorder(x, y, w, h, h * 0.5f, focused ? px(1.5f) : px(1.0f));
        if (playing) {
            const float u = t.stepInItem / static_cast<float>(std::max(1, t.playingBars * kStepsPerBar));
            canvas.setColor(th.accentA(0.85f));
            canvas.rectangle(x + h * 0.5f, y + h - px(1.5f), (w - h) * std::clamp(u, 0.0f, 1.0f), px(1.5f));
        }
        if (planned) {
            const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ctx_.now) * 6.0f);
            canvas.setColor(th.accentA(0.35f + 0.5f * pulse));
            canvas.roundedRectangleBorder(x - px(2.0f), y - px(2.0f), w + px(4.0f), h + px(4.0f), h * 0.5f + px(2.0f),
                                          px(1.5f));
        }
        const Route route = bridgeRoute(s, slot.item.index);
        const float room = w - px(50.0f);
        text(canvas, ctx_, fitText(ctx_, std::string(route.name), 12.0f, room, Weight::medium), x + px(16.0f),
             y + px(6.0f), room, px(18.0f), 12.0f, 0.95f, Weight::medium);
        const std::string bars = std::to_string(b.bars) + (b.bars == 1 ? " bar" : " bars");
        const std::string keys = keyShort(from.key) + " " + std::string(kArrow) + " " + keyShort(to.key);
        const std::string sub = textWidth(ctx_, bars + "  \xc2\xb7  " + keys, 10.0f) <= room
                                    ? bars + "  \xc2\xb7  " + keys
                                    : fitText(ctx_, bars, 10.0f, room);
        text(canvas, ctx_, sub, x + px(16.0f), y + px(24.0f), room, px(14.0f), 10.0f, 0.5f);
        drawButton(canvas, slot, playing || planned || holding_ == slot.item.index, true);
    }

    void drawAdd(visage::Canvas& canvas, const Slot& slot) const {
        const auto& th = ctx_.theme;
        const bool hovered = hover_ >= 0 && &slots_[static_cast<std::size_t>(hover_)] == &slot;
        const float x = px(slot.x), y = px(2.0f), w = px(slot.w), h = px(kStripH - 4.0f);
        canvas.setColor(th.inkA(hovered ? 0.3f : 0.14f));
        canvas.roundedRectangleBorder(x, y, w, h, px(9.0f), px(1.0f));
        const float c = px(5.0f);
        canvas.setColor(th.inkA(hovered ? 0.9f : 0.5f));
        canvas.rectangle(x + w * 0.5f - c, y + h * 0.5f - px(0.75f), 2.0f * c, px(1.5f));
        canvas.rectangle(x + w * 0.5f - px(0.75f), y + h * 0.5f - c, px(1.5f), 2.0f * c);
    }

    void rename(const Slot& slot) {
        const int index = slot.item.index;
        if (!ctx_.editText || slot.item.isBridge() || index < 0 ||
            index >= static_cast<int>(ctx_.song().sections.size()))
            return; // the menu was open while the song changed
        ctx_.editText(*this, px(slot.x + 32.0f), px(8.0f), px(slot.w - 70.0f), px(22.0f),
                      ctx_.song().sections[static_cast<std::size_t>(index)].name, 14.0f,
                      [this, index](const std::string& name) {
                          if (!name.empty() && index < static_cast<int>(ctx_.song().sections.size()))
                              ctx_.edit([index, name](Document& d) { d.setSectionName(index, name); });
                      });
    }

    void menu(const Slot& slot, visage::Point at) {
        visage::PopupMenu m;
        const int sections = static_cast<int>(ctx_.song().sections.size());
        if (slot.item.isBridge()) {
            m.addOption(1, "Fire");
            m.addOption(2, "Show the bridge");
        } else {
            m.addOption(1, "Launch");
            m.addOption(3, "Launch without the bridge");
            m.addOption(4, "Rename");
            m.addBreak();
            m.addOption(5, "Remove section").enable(sections > 1);
        }
        const Slot s = slot;
        m.onSelection() = [this, s, sections](int option) {
            switch (option) {
            case 1:
                if (s.item.isBridge())
                    ctx_.model.fire(s.item.index);
                else
                    ctx_.model.launch(s.item.index, false);
                break;
            case 2:
                ctx_.focusOn(s.item);
                break;
            case 3:
                ctx_.model.launch(s.item.index, true);
                break;
            case 4:
                rename(s);
                break;
            case 5: {
                const int index = s.item.index;
                ctx_.edit([index](Document& d) { d.removeSection(index); });
                ctx_.sectionRemoved(index, sections);
                break;
            }
            default:
                break;
            }
        };
        m.show(this, at);
    }

    float key() const {
        const auto& t = ctx_.model.telemetry();
        const auto& p = t.performance;
        float k = static_cast<float>(ctx_.doc().revision() % 100003) + static_cast<float>(ctx_.revision % 997) * 0.31f +
                  static_cast<float>(hover_) * 0.17f + static_cast<float>(holding_) * 0.23f +
                  static_cast<float>(pressedFire_) * 0.29f;
        if (t.playing) {
            k += 0.5f + t.stepInItem * 0.013f + static_cast<float>(p.item.index) * 3.0f +
                 (p.item.isBridge() ? 7.0f : 0.0f) + (p.planActive ? 11.0f + static_cast<float>(p.planTarget) : 0.0f);
            if (p.planActive || p.hold)
                k += static_cast<float>(ctx_.now); // the queued pulse
        }
        return k;
    }

    Context& ctx_;
    std::vector<Slot> slots_;
    int hover_ = -1;
    int pressedFire_ = -1, holding_ = -1;
    std::uint64_t laidOut_ = ~0ull;
    std::chrono::steady_clock::time_point pressedAt_{};
    float drawn_ = -1.0f;
};

// What the strip says under the pointer.
std::string SongStrip::describe(const Slot& slot, visage::Point at) const {
    const Song& s = ctx_.song();
    if (slot.add)
        return "Add a section (up to four): a bridge joins it to its neighbours";
    if (slot.item.isBridge()) {
        if (buttonHit(slot, at))
            return "Tap to fire this bridge (it lands on the Land grid); hold to build until you let go";
        const auto& b = s.bridges[static_cast<std::size_t>(slot.item.index)];
        const Route r = bridgeRoute(s, slot.item.index);
        return std::string(r.name) + ": " + std::to_string(b.bars) + (b.bars == 1 ? " bar" : " bars") + " from " +
               sectionLetter(b.from) + " to " + sectionLetter(b.to) + "  \xc2\xb7  click to edit";
    }
    if (buttonHit(slot, at))
        return "Launch " + sectionLetter(slot.item.index) + " through its bridge on the Land grid (Shift: straight in)";
    const auto& sec = s.sections[static_cast<std::size_t>(slot.item.index)];
    return sectionLetter(slot.item.index) + " " + sec.name + ": " + keyName(sec.key) + ", " + std::to_string(sec.bars) +
           (sec.bars == 1 ? " bar" : " bars") + "  \xc2\xb7  click to edit, double-click to rename";
}

// ---------------------------------------------------------------------------------------------------------
// The score: the harmony and the four parts of the item in focus, as played.

class ScoreView final : public visage::Frame, public Live {
  public:
    explicit ScoreView(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~ScoreView() override {
        std::erase(ctx_.live, static_cast<Live*>(this));
        endDrag();
    }

    void tick() override {
        const float k = key();
        if (k != drawn_) {
            drawn_ = k;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const Pattern& pattern = shownPattern(ctx_, ctx_.item);
        const auto& notes = scoreOf(ctx_).notes(ctx_, ctx_.item);
        total_ = std::max(1, pattern.totalSteps());
        drawHeaders(canvas, pattern);
        drawRuler(canvas, pattern);
        drawHarmony(canvas, pattern);
        for (std::size_t lane = 0; lane < kLaneRoles.size(); ++lane)
            drawLane(canvas, pattern, notes, lane);
        drawPlayhead(canvas);
        if (ctx_.pencil) { // the melody lane takes a drawn contour
            canvas.setColor(ctx_.theme.accentA(0.5f));
            canvas.roundedRectangleBorder(px(kPlotX), px(kLaneY[0]), px(plotW()), px(kLaneH[0]), px(5.0f),
                                          std::max(1.0f, px(1.0f)));
            const Rows r = laneRows(0);
            canvas.setColor(ctx_.theme.accentA(0.95f));
            for (std::size_t i = 0; i + 1 < stroke_.size(); ++i)
                canvas.segment(px(stepX(stroke_[i].first)), px(rowY(0, r, stroke_[i].second)),
                               px(stepX(stroke_[i + 1].first)), px(rowY(0, r, stroke_[i + 1].second)),
                               std::max(1.0f, px(2.0f)), true);
        }
        if (!said_.empty() && drag_ == Drag::none)
            drawDescription(canvas, ctx_, said_, saidAt_.x, saidAt_.y, width());
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (drag_ != Drag::none)
            return; // a second button mid-drag
        said_.clear();
        const float x = e.position.x / ctx_.scale, y = e.position.y / ctx_.scale;
        const Pattern& pattern = shownPattern(ctx_, ctx_.item);
        // The lane headers: mute and solo, or the part's page.
        if (x < kPlotX - 4.0f) {
            for (std::size_t lane = 0; lane < kLaneRoles.size(); ++lane) {
                if (y < kLaneY[lane] || y > kLaneY[lane] + kLaneH[lane])
                    continue;
                const Role role = kLaneRoles[lane];
                if (headerButton(lane, 0, x, y)) {
                    ctx_.edit([role](Document& d) { d.toggleMute(role); });
                } else if (headerButton(lane, 1, x, y)) {
                    ctx_.edit([role](Document& d) { d.toggleSolo(role); });
                } else {
                    ctx_.openPart(role);
                }
                return;
            }
            if (y >= kHarmonyY && y <= kHarmonyY + kHarmonyH)
                ctx_.setFocus(Focus::harmony);
            else if (y < kHarmonyY)
                ctx_.focusOn(ctx_.item);
            return;
        }
        if (y < kHarmonyY) { // the ruler: the groove's cells
            ctx_.setFocus(Focus::groove);
            return;
        }
        if (y <= kHarmonyY + kHarmonyH) {
            harmonyDown(e, pattern, x, y);
            return;
        }
        for (std::size_t lane = 0; lane < kLaneRoles.size(); ++lane) {
            if (y < kLaneY[lane] || y > kLaneY[lane] + kLaneH[lane])
                continue;
            laneDown(e, lane, x, y);
            return;
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        const float x = e.position.x / ctx_.scale, y = e.position.y / ctx_.scale;
        // A drag edits the item it began on; if that went away (a preset, an undo), it lets go.
        if (drag_ != Drag::none && (!validItem(ctx_.song(), dragItem_) || ctx_.doc().loadCount() != dragLoads_)) {
            endDrag();
            return;
        }
        if (drag_ == Drag::pencil) {
            addStroke(x, y);
            redraw();
        } else if (drag_ == Drag::boundary) {
            const float stepW = plotW() / static_cast<float>(total_);
            const float steps = (x - kPlotX) / stepW;
            const float grid = pressedShift(e) ? 1.0f : 4.0f; // beats, or sixteenths with Shift
            const float edge = std::round(steps / grid) * grid;
            const float leftBeats = (edge - dragSpanStart_) / 4.0f;
            const int section = dragItem_.index, left = dragIndex_;
            const bool first = !dragMoved_; // the document takes the step at the drag's first real change
            if (leftBeats != dragLast_) {
                dragLast_ = leftBeats;
                dragMoved_ = true;
                ctx_.model.editLive([section, left, leftBeats, first](Document& d) {
                    d.resizeChordBoundary(section, left, leftBeats, first);
                });
            }
        } else if (drag_ == Drag::tension) {
            const float u = std::clamp(1.0f - (y - tensionTop()) / tensionH(), 0.0f, 1.0f);
            const int section = dragItem_.index, index = dragIndex_;
            const bool first = !dragMoved_;
            if (std::abs(u - dragLast_) > 0.004f) {
                dragLast_ = u;
                dragMoved_ = true;
                ctx_.model.editLive(
                    [section, index, u, first](Document& d) { d.setChordTension(section, index, u, first); });
            }
        }
    }

    void mouseUp(const visage::MouseEvent&) override {
        if (drag_ == Drag::pencil && stroke_.size() >= 2 && validItem(ctx_.song(), dragItem_) &&
            ctx_.doc().loadCount() == dragLoads_) {
            const ItemRef item = dragItem_;
            const auto stroke = stroke_;
            ctx_.edit([item, stroke](Document& d) { d.applyMelodyContour(item, stroke); });
        }
        stroke_.clear();
        endDrag();
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const float x = e.position.x / ctx_.scale, y = e.position.y / ctx_.scale;
        std::string said = describe(x, y);
        const bool edge = boundaryAt(x, y) >= 0;
        setCursorStyle(edge ? visage::MouseCursor::HorizontalResize : visage::MouseCursor::Arrow);
        if (said != said_ || (!said.empty() && (e.position.x != saidAt_.x || e.position.y != saidAt_.y))) {
            said_ = std::move(said);
            saidAt_ = e.position;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        said_.clear();
        setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }

  private:
    enum class Drag { none, boundary, tension, pencil };

    // A point of a drawn contour: the step across the item and the pitch at that height of the melody lane.
    void addStroke(float x, float y) {
        const Rows r = laneRows(0);
        const float step =
            std::clamp((x - kPlotX) / plotW() * static_cast<float>(total_), 0.0f, static_cast<float>(total_));
        const int pitch = std::clamp(r.hi - static_cast<int>(std::floor((y - r.top) / r.rowH)), r.lo, r.hi);
        if (stroke_.empty() || std::abs(stroke_.back().first - step) >= 0.25f)
            stroke_.push_back({step, pitch});
    }

    float px(float v) const { return ctx_.px(v); }
    float plotW() const { return kPlotRight - kPlotX; }
    float stepX(float step) const { return kPlotX + step / static_cast<float>(total_) * plotW(); }
    float tensionTop() const { return kHarmonyY + 4.0f; }
    float tensionH() const { return 10.0f; }

    void endDrag() {
        drag_ = Drag::none;
        dragMoved_ = false;
        ctx_.dragging = false;
    }
    void startDrag(Drag kind) {
        drag_ = kind;
        dragMoved_ = false;
        dragItem_ = ctx_.item;
        dragLoads_ = ctx_.doc().loadCount();
        ctx_.dragging = true;
    }

    bool headerButton(std::size_t lane, int which, float x, float y) const {
        const float bx = kMargin + kHeaderW - 34.0f + static_cast<float>(which) * 18.0f;
        const float by = kLaneY[lane] + kLaneH[lane] - 18.0f;
        return x >= bx && x <= bx + 15.0f && y >= by && y <= by + 15.0f;
    }

    // The chord edge under the pointer (between chord i and i + 1 of a section), or -1.
    int boundaryAt(float x, float y) const {
        if (ctx_.item.isBridge() || y < kHarmonyY || y > kHarmonyY + kHarmonyH || total_ <= 0)
            return -1;
        const Pattern& pattern = shownPattern(ctx_, ctx_.item);
        for (std::size_t i = 0; i + 1 < pattern.spans.size(); ++i) {
            const auto& sp = pattern.spans[i];
            if (std::abs(stepX(sp.start + sp.dur) - x) <= 4.0f)
                return static_cast<int>(i);
        }
        return -1;
    }

    int spanAtX(const Pattern& pattern, float x) const {
        const float step = (x - kPlotX) / plotW() * static_cast<float>(total_);
        return pattern.spanAt(step);
    }

    void harmonyDown(const visage::MouseEvent& e, const Pattern& pattern, float x, float y) {
        const int edge = boundaryAt(x, y);
        if (edge >= 0 && !e.shouldTriggerPopup()) {
            startDrag(Drag::boundary);
            dragIndex_ = edge;
            dragSpanStart_ = pattern.spans[static_cast<std::size_t>(edge)].start;
            dragLast_ = -1.0f;
            return;
        }
        const int span = spanAtX(pattern, x);
        if (span < 0)
            return;
        // The tension line's dots: drag one up or down and the chord becomes the nearest one with that tension.
        if (!ctx_.item.isBridge() && !e.shouldTriggerPopup() && y <= tensionTop() + tensionH() + 3.0f) {
            const auto& sp = pattern.spans[static_cast<std::size_t>(span)];
            const float cx = stepX(sp.start + sp.dur * 0.5f);
            if (std::abs(cx - x) <= 10.0f) {
                startDrag(Drag::tension);
                dragIndex_ = span;
                dragLast_ = sp.tension;
                ctx_.selectChord(ctx_.item, span);
                return;
            }
        }
        if (e.shouldTriggerPopup()) {
            chordMenu(span, e.position);
            return;
        }
        if (e.repeatClickCount() >= 2 && !ctx_.item.isBridge()) {
            const int section = ctx_.item.index;
            ctx_.edit([section, span](Document& d) { d.splitChord(section, span); });
            return;
        }
        ctx_.selectChord(ctx_.item, span);
        ctx_.model.auditionChord(ctx_.item, span);
    }

    void chordMenu(int span, visage::Point at) {
        const ItemRef item = ctx_.item;
        const bool section = !item.isBridge();
        const auto& song = ctx_.song();
        bool locked = false;
        if (section) {
            const auto& chords = song.sections[static_cast<std::size_t>(item.index)].chords;
            locked = span < static_cast<int>(chords.size()) && chords[static_cast<std::size_t>(span)].locked;
        }
        visage::PopupMenu m;
        m.addOption(1, "New chord here");
        m.addOption(2, "Lock this chord").select(locked).enable(section);
        m.addBreak();
        m.addOption(3, "Split").enable(section);
        m.addOption(4, "Merge with the next").enable(section);
        m.addBreak();
        m.addOption(5, "Harmony: nudge").enable(section);
        m.addOption(6, "Harmony: twist").enable(section);
        m.addOption(7, "Harmony: rewrite").enable(section);
        m.addOption(8, "Lock the whole harmony").select(song.harmonyLocked);
        m.onSelection() = [this, item, span](int option) {
            const int s = item.index;
            switch (option) {
            case 1:
                ctx_.edit([item, span](Document& d) { d.mutateItemChord(item, span); });
                ctx_.model.auditionChord(item, span);
                break;
            case 2:
                ctx_.edit([item, span](Document& d) { d.toggleItemChordLock(item, span); });
                break;
            case 3:
                ctx_.edit([s, span](Document& d) { d.splitChord(s, span); });
                break;
            case 4:
                ctx_.edit([s, span](Document& d) { d.mergeChordWithNext(s, span); });
                break;
            case 5:
            case 6:
            case 7: {
                const auto m = static_cast<Mutation>(option - 5);
                ctx_.edit([s, m](Document& d) { d.mutateHarmony(s, m); });
                break;
            }
            case 8:
                ctx_.edit([](Document& d) { d.toggleHarmonyLock(); });
                break;
            default:
                break;
            }
        };
        m.show(this, at);
    }

    // A note under the pointer in a lane: its index in the score, or -1.
    int noteAt(std::size_t lane, float x, float y) {
        const auto& notes = scoreOf(ctx_).notes(ctx_, ctx_.item);
        const Role role = kLaneRoles[lane];
        const auto rows = laneRows(lane);
        for (std::size_t i = 0; i < notes.size(); ++i) {
            const auto& n = notes[i];
            if (n.role != role)
                continue;
            const float x0 = stepX(n.on), x1 = std::max(x0 + 3.0f, stepX(n.off));
            const float ny = rowY(lane, rows, n.pitch);
            if (x >= x0 - 1.0f && x <= x1 + 1.0f && std::abs(y - ny) <= std::max(3.0f, rows.rowH * 0.6f))
                return static_cast<int>(i);
        }
        return -1;
    }

    void laneDown(const visage::MouseEvent& e, std::size_t lane, float x, float y) {
        const Role role = kLaneRoles[lane];
        const ItemRef item = ctx_.item;
        // The pencil: a contour drawn over the melody lane becomes the melody's shape (one undo step on release).
        if (ctx_.pencil && role == Role::melody && !e.shouldTriggerPopup()) {
            startDrag(Drag::pencil);
            stroke_.clear();
            addStroke(x, y);
            return;
        }
        const int bar = std::clamp(static_cast<int>((x - kPlotX) / plotW() * static_cast<float>(total_) / 16.0f), 0,
                                   std::max(0, total_ / 16 - 1));
        if (e.shouldTriggerPopup()) {
            visage::PopupMenu m;
            m.addOption(1, "New take of bar " + std::to_string(bar + 1));
            m.addOption(2, "Keep bar " + std::to_string(bar + 1) + " (pin its notes)").enable(role != Role::chords);
            m.addOption(3, "Let bar " + std::to_string(bar + 1) + " change again");
            m.addBreak();
            m.addOption(4, "Clear every pin in this part");
            m.onSelection() = [this, item, role, bar](int option) {
                switch (option) {
                case 1:
                    ctx_.edit([item, role, bar](Document& d) { d.mutateBar(item, role, bar); });
                    break;
                case 2:
                    ctx_.edit([item, role, bar](Document& d) { d.pinBar(item, role, bar); });
                    break;
                case 3:
                    ctx_.edit([item, role, bar](Document& d) { d.clearBarPins(item, role, bar); });
                    break;
                case 4:
                    ctx_.edit([item, role](Document& d) {
                        d.clearPins(item, role);
                        d.clearBarSeeds(item, role);
                    });
                    break;
                default:
                    break;
                }
            };
            m.show(this, e.position);
            return;
        }
        // A note of the melody, arp or bass: pin it (mutations grow around a pinned note), or let it go.
        const int index = role == Role::chords ? -1 : noteAt(lane, x, y);
        if (index >= 0) {
            const auto& sn = scoreOf(ctx_).notes(ctx_, item)[static_cast<std::size_t>(index)];
            Note note;
            note.start = sn.writtenOn;
            note.dur = sn.writtenOff - sn.writtenOn;
            note.pitch = sn.writtenPitch;
            note.role = role;
            note.span = sn.span;
            ctx_.edit([item, note](Document& d) { d.togglePin(item, note); });
        }
        ctx_.openPart(role);
    }

    // ---- Drawing --------------------------------------------------------------------------------------

    struct Rows {
        int lo = 60, hi = 72;
        float rowH = 4.0f;
        float top = 0.0f;
    };

    Rows laneRows(std::size_t lane) {
        const auto [lo0, hi0] = scoreOf(ctx_).range(ctx_, ctx_.item, kLaneRoles[lane]);
        Rows r;
        r.lo = lo0 - 1;
        r.hi = hi0 + 1;
        const int minSpan = kLaneRoles[lane] == Role::bass ? 14 : 12;
        if (r.hi - r.lo < minSpan) {
            const int c = (r.hi + r.lo) / 2;
            r.lo = c - minSpan / 2;
            r.hi = r.lo + minSpan;
        }
        const float rows = static_cast<float>(r.hi - r.lo + 1);
        r.rowH = std::min(6.0f, (kLaneH[lane] - 8.0f) / rows);
        r.top = kLaneY[lane] + (kLaneH[lane] - r.rowH * rows) * 0.5f;
        return r;
    }
    float rowY(std::size_t, const Rows& r, int pitch) const {
        return r.top + (static_cast<float>(r.hi - pitch) + 0.5f) * r.rowH;
    }

    void drawHeaders(visage::Canvas& canvas, const Pattern& pattern) {
        const auto& th = ctx_.theme;
        const Song& s = ctx_.song();
        // What the score shows, over the headers.
        caps(canvas, ctx_, itemLetters(s, ctx_.item) + "  " + itemName(s, ctx_.item), px(kMargin), 0.0f, px(kRulerH),
             0.55f, 9.0f);
        // Harmony: the key (both keys for a bridge) and how far the voices move per loop.
        const float hy = px(kHarmonyY);
        text(canvas, ctx_, "Harmony", px(kMargin), hy + px(6.0f), px(kHeaderW), px(16.0f), 12.5f, 0.92f,
             Weight::medium);
        const std::string keys = pattern.bridge
                                     ? keyShort(pattern.key) + " " + std::string(kArrow) + " " + keyShort(pattern.toKey)
                                     : keyName(pattern.key);
        caps(canvas, ctx_, keys, px(kMargin), hy + px(24.0f), px(12.0f), 0.5f, 8.5f);
        int motion = 0;
        for (std::size_t i = 0; i + 1 < pattern.spans.size(); ++i) {
            const auto& a = pattern.spans[i].voicing;
            const auto& b = pattern.spans[i + 1].voicing;
            if (a.size() == b.size())
                for (std::size_t k = 0; k < a.size(); ++k)
                    motion += std::abs(a[k] - b[k]);
        }
        caps(canvas, ctx_, "Voices move " + std::to_string(motion) + " st", px(kMargin), hy + px(38.0f), px(12.0f),
             0.35f, 8.0f);
        for (std::size_t lane = 0; lane < kLaneRoles.size(); ++lane) {
            const Role role = kLaneRoles[lane];
            const auto& part = s.part(role);
            const bool open = isPartFocus(ctx_.focus) && focusRole(ctx_.focus) == role;
            const float y = px(kLaneY[lane]);
            if (open) {
                canvas.setColor(th.accentA(0.9f));
                canvas.rectangle(px(kMargin - 8.0f), y + px(4.0f), px(2.0f), px(kLaneH[lane] - 8.0f));
            }
            text(canvas, ctx_, partName(role), px(kMargin), y + px(2.0f), px(kHeaderW), px(16.0f), 12.5f,
                 partAudible(s, role) ? 0.92f : 0.4f, Weight::medium, visage::Font::kLeft,
                 open ? th.accent : hba::kit::kInk);
            caps(canvas, ctx_, styleNames(role).empty() ? std::string() : styleText(s, role), px(kMargin),
                 y + px(19.0f), px(12.0f), 0.42f, 8.0f);
            for (int which = 0; which < 2; ++which) {
                const bool on = which == 0 ? part.mute : part.solo;
                const float bx = px(kMargin + kHeaderW - 34.0f + static_cast<float>(which) * 18.0f);
                const float by = y + px(kLaneH[lane] - 18.0f);
                canvas.setColor(on ? (which == 0 ? th.inkA(0.85f) : th.accentA(0.9f)) : th.inkA(0.08f));
                canvas.roundedRectangle(bx, by, px(15.0f), px(15.0f), px(3.0f));
                text(canvas, ctx_, which == 0 ? "M" : "S", bx, by, px(15.0f), px(15.0f), 8.5f, on ? 1.0f : 0.55f,
                     Weight::semibold, visage::Font::kCenter, on ? th.bg : hba::kit::kInk);
            }
            if (part.locked)
                caps(canvas, ctx_, "Kept", px(kMargin), y + px(32.0f), px(12.0f), 0.55f, 7.5f, visage::Font::kLeft,
                     0.0f, th.accent);
        }
    }

    void drawRuler(visage::Canvas& canvas, const Pattern& pattern) {
        const auto& th = ctx_.theme;
        const int bars = std::max(1, total_ / 16);
        for (int b = 0; b < bars; ++b) {
            const float x = px(stepX(static_cast<float>(b * 16)));
            text(canvas, ctx_, std::to_string(b + 1), x + px(3.0f), 0.0f, px(30.0f), px(kRulerH), 10.0f, 0.6f,
                 Weight::medium);
            for (int beat = 1; beat < 4; ++beat) {
                const float bx = px(stepX(static_cast<float>(b * 16 + beat * 4)));
                vline(canvas, bx, px(kRulerH - 5.0f), px(4.0f), std::max(1.0f, px(0.8f)), th.inkA(0.18f));
            }
        }
        // The groove's cells on their sixteenths: accents point up, rests are gaps, fills are dots, rolls ticks.
        const bool affects = true;
        for (const auto& [step, cell] : pattern.cells) {
            if (step < 0 || step >= total_ || !affects)
                continue;
            const float x0 = px(stepX(static_cast<float>(step))), w = px(plotW() / static_cast<float>(total_));
            const float cy = px(kRulerH * 0.5f + 1.0f);
            canvas.setColor(th.accentA(0.85f));
            switch (cell) {
            case Stutter::accent:
                canvas.triangleUp(x0 + w * 0.5f - px(3.5f), cy - px(3.0f), px(7.0f));
                break;
            case Stutter::gate:
                canvas.setColor(th.inkA(0.5f));
                canvas.rectangle(x0 + px(1.0f), cy, std::max(px(2.0f), w - px(2.0f)), px(1.5f));
                break;
            case Stutter::fill:
                for (int d = 0; d < 3; ++d)
                    canvas.circle(x0 + w * (0.2f + 0.3f * static_cast<float>(d)) - px(1.0f), cy - px(1.0f), px(2.0f));
                break;
            case Stutter::r32:
            case Stutter::r64: {
                const int n = cell == Stutter::r32 ? 2 : 4;
                for (int d = 0; d < n; ++d)
                    canvas.rectangle(x0 + w * (static_cast<float>(d) + 0.3f) / static_cast<float>(n), cy - px(4.0f),
                                     px(1.2f), px(8.0f));
                break;
            }
            case Stutter::none:
                break;
            }
        }
    }

    void drawHarmony(visage::Canvas& canvas, const Pattern& pattern) {
        const auto& th = ctx_.theme;
        const float y = px(kHarmonyY), h = px(kHarmonyH);
        const auto& t = ctx_.model.telemetry();
        const bool playing = t.playing && t.performance.item == ctx_.item;
        const float ha = keyHue(pattern.key), hb = pattern.bridge ? keyHue(pattern.toKey) : ha;
        std::vector<visage::Point> tension;
        for (std::size_t i = 0; i < pattern.spans.size(); ++i) {
            const auto& sp = pattern.spans[i];
            const float x0 = px(stepX(sp.start)) + px(1.5f), x1 = px(stepX(sp.start + sp.dur)) - px(1.5f);
            const float w = std::max(px(4.0f), x1 - x0);
            const float frac = (sp.start + sp.dur * 0.5f) / static_cast<float>(total_);
            const float hue = colour::hueBetween(ha, hb, pattern.bridge ? frac : 0.0f);
            const bool selected = static_cast<int>(i) == ctx_.chord;
            const bool now = playing && t.stepInItem >= sp.start && t.stepInItem < sp.start + sp.dur;
            canvas.setColor(hba::ui::colour::withAlpha(hba::kit::oklchArgb(hue, 0.62f, 0.07f),
                                                       selected ? 0.3f : (now ? 0.26f : 0.15f)));
            canvas.roundedRectangle(x0, y + px(16.0f), w, h - px(16.0f), px(6.0f));
            if (selected) {
                canvas.setColor(th.accentA(0.95f));
                canvas.roundedRectangleBorder(x0, y + px(16.0f), w, h - px(16.0f), px(6.0f), px(1.5f));
            }
            const float tx = x0 + px(8.0f), tw = w - px(12.0f);
            text(canvas, ctx_, chordName(sp.chord), tx, y + px(19.0f), tw, px(18.0f), 14.0f, 0.97f, Weight::semibold);
            text(canvas, ctx_, numeralText(pattern, sp), tx, y + px(35.0f), tw, px(13.0f), 10.5f, 0.62f);
            std::string job(functionWord(sp.analysis.function));
            if (sp.pivot)
                job = "pivot";
            caps(canvas, ctx_, job, tx, y + px(47.0f), px(10.0f), sp.pivot ? 0.95f : 0.42f, 7.5f, visage::Font::kLeft,
                 0.0f, sp.pivot ? th.accent : hba::kit::kInk);
            if (!pattern.bridge) {
                const auto& chords = ctx_.song().sections[static_cast<std::size_t>(pattern.item.index)].chords;
                if (i < chords.size() && chords[i].locked)
                    caps(canvas, ctx_, "kept", x0 + w - px(30.0f), y + px(47.0f), px(10.0f), 0.6f, 7.5f,
                         visage::Font::kLeft, 0.0f, th.accent);
            }
            tension.push_back(
                {(x0 + x1) * 0.5f, px(tensionTop()) + (1.0f - std::clamp(sp.tension, 0.0f, 1.0f)) * px(tensionH())});
        }
        // The tension line: how much each chord wants to move, joined across the loop.
        canvas.setColor(th.inkA(0.32f));
        for (std::size_t i = 0; i + 1 < tension.size(); ++i)
            canvas.segment(tension[i].x, tension[i].y, tension[i + 1].x, tension[i + 1].y, std::max(1.0f, px(1.0f)),
                           true);
        for (std::size_t i = 0; i < tension.size(); ++i) {
            const bool selected = static_cast<int>(i) == ctx_.chord;
            const float d = px(selected ? 7.0f : 5.0f);
            canvas.setColor(selected ? th.accent : th.inkA(0.7f));
            canvas.circle(tension[i].x - d * 0.5f, tension[i].y - d * 0.5f, d);
        }
        caps(canvas, ctx_, "Tension", px(kPlotRight) - px(60.0f), y + px(1.0f), px(10.0f), 0.3f, 7.5f,
             visage::Font::kRight, px(60.0f));
    }

    void drawLane(visage::Canvas& canvas, const Pattern& pattern, const std::vector<ScoreNote>& notes,
                  std::size_t lane) {
        const auto& th = ctx_.theme;
        const Role role = kLaneRoles[lane];
        const Song& s = ctx_.song();
        const float x0 = px(kPlotX), y0 = px(kLaneY[lane]), w = px(plotW()), h = px(kLaneH[lane]);
        canvas.setColor(th.inkA(0.028f));
        canvas.roundedRectangle(x0, y0, w, h, px(5.0f));
        // Bars and beats, and where each chord begins.
        const float line = std::max(1.0f, px(0.8f));
        for (int st = 4; st < total_; st += 4)
            vline(canvas, px(stepX(static_cast<float>(st))), y0, h, line, th.inkA(st % 16 == 0 ? 0.075f : 0.03f));
        for (std::size_t i = 1; i < pattern.spans.size(); ++i)
            vline(canvas, px(stepX(pattern.spans[i].start)), y0 + px(2.0f), h - px(4.0f), line,
                  colour::keyBright(pattern.bridge ? pattern.toKey : pattern.key, 0.12f));
        const Rows rows = laneRows(lane);
        const bool open = isPartFocus(ctx_.focus) && focusRole(ctx_.focus) == role;
        const float dim = partAudible(s, role) ? 1.0f : 0.3f;
        const float noteH = std::max(px(3.0f), px(rows.rowH) - px(1.0f));
        // The notes sounding under the playhead light up.
        const auto& t = ctx_.model.telemetry();
        const float now = t.playing && t.performance.item == ctx_.item ? t.stepInItem : -1.0f;
        // Voice-leading: each voice of a chord joined to the same voice of the next. A held common tone is lit.
        if (role == Role::chords)
            drawVoiceLeading(canvas, pattern, notes, lane, rows, dim);
        for (const auto& n : notes) {
            if (n.role != role)
                continue;
            // Where it was written, faintly, when the way it plays moves it (swing, strum, length, octave).
            if (n.moved()) {
                const float gx = px(stepX(n.writtenOn)),
                            gw = std::max(px(2.0f), px(stepX(n.writtenOff)) - gx - px(1.0f));
                canvas.setColor(th.inkA(0.13f * dim));
                canvas.roundedRectangleBorder(gx, px(rowY(lane, rows, n.writtenPitch)) - noteH * 0.5f, gw, noteH,
                                              px(1.5f), std::max(1.0f, px(0.7f)));
            }
            const float nx = px(stepX(n.on)), nw = std::max(px(2.0f), px(stepX(n.off)) - nx - px(1.0f));
            const float ny = px(rowY(lane, rows, n.pitch)) - noteH * 0.5f;
            if (n.velocity <= 0) { // not played: its part's velocity is 0%
                canvas.setColor(th.inkA(0.16f * dim));
                canvas.roundedRectangleBorder(nx, ny, nw, noteH, px(1.5f), std::max(1.0f, px(0.7f)));
                continue;
            }
            const float v = static_cast<float>(n.velocity) / 127.0f;
            const float a = (0.3f + 0.7f * v) * dim;
            const bool sounding = now >= n.on && now < n.off;
            if (sounding) {
                canvas.setColor(th.accentA(0.22f * dim));
                canvas.roundedRectangle(nx - px(2.0f), ny - px(2.0f), nw + px(4.0f), noteH + px(4.0f), px(3.0f));
            }
            canvas.setColor(open || sounding ? th.accentA(sounding ? dim : a) : th.inkA(a * 0.92f));
            canvas.roundedRectangle(nx, ny, nw, noteH, px(1.5f));
            if (n.pinned) {
                canvas.setColor(th.accentA(0.95f));
                canvas.roundedRectangleBorder(nx - px(1.5f), ny - px(1.5f), nw + px(3.0f), noteH + px(3.0f), px(2.5f),
                                              std::max(1.0f, px(1.0f)));
            }
        }
    }

    void drawVoiceLeading(visage::Canvas& canvas, const Pattern& pattern, const std::vector<ScoreNote>& notes,
                          std::size_t lane, const Rows& rows, float dim) {
        const auto& th = ctx_.theme;
        // Each chord's voices as played: the chords part's notes at the chord's first onset, lowest first.
        std::vector<std::vector<const ScoreNote*>> voices(pattern.spans.size());
        std::vector<float> first(pattern.spans.size(), 1.0e9f);
        for (const auto& n : notes)
            if (n.role == Role::chords && n.span >= 0 && n.span < static_cast<int>(first.size()) && n.velocity > 0)
                first[static_cast<std::size_t>(n.span)] =
                    std::min(first[static_cast<std::size_t>(n.span)], n.writtenOn);
        for (const auto& n : notes)
            if (n.role == Role::chords && n.span >= 0 && n.span < static_cast<int>(first.size()) && n.velocity > 0 &&
                std::abs(n.writtenOn - first[static_cast<std::size_t>(n.span)]) < 1.0e-3f)
                voices[static_cast<std::size_t>(n.span)].push_back(&n);
        for (auto& v : voices)
            std::sort(v.begin(), v.end(), [](const ScoreNote* a, const ScoreNote* b) { return a->pitch < b->pitch; });
        // The last note of each voice in a chord, to join from.
        for (std::size_t i = 0; i + 1 < voices.size(); ++i) {
            const auto& a = voices[i];
            const auto& b = voices[i + 1];
            if (a.empty() || a.size() != b.size())
                continue;
            for (std::size_t k = 0; k < a.size(); ++k) {
                // The latest note of this voice's pitch in chord i ends where the line starts.
                float from = a[k]->off;
                for (const auto& n : notes)
                    if (n.role == Role::chords && n.span == static_cast<int>(i) && n.pitch == a[k]->pitch &&
                        n.velocity > 0)
                        from = std::max(from, n.off);
                const int step = std::abs(b[k]->pitch - a[k]->pitch);
                const unsigned c = step == 0 ? th.accentA(0.75f * dim) : th.inkA((step <= 2 ? 0.32f : 0.13f) * dim);
                canvas.setColor(c);
                const float ax = px(stepX(from)), ay = px(rowY(lane, rows, a[k]->pitch));
                const float bx = px(stepX(b[k]->on)), by = px(rowY(lane, rows, b[k]->pitch));
                if (bx > ax)
                    canvas.segment(ax, ay, bx, by, step == 0 ? std::max(1.0f, px(1.4f)) : std::max(1.0f, px(0.9f)),
                                   true);
            }
        }
    }

    void drawPlayhead(visage::Canvas& canvas) {
        const auto& t = ctx_.model.telemetry();
        if (!t.playing || t.performance.item != ctx_.item)
            return;
        const auto& th = ctx_.theme;
        const float x = px(stepX(std::clamp(t.stepInItem, 0.0f, static_cast<float>(total_))));
        canvas.setColor(th.accentA(0.16f));
        canvas.rectangle(x - px(3.0f), px(kHarmonyY), px(6.0f), px(kLaneY.back() + kLaneH.back() - kHarmonyY));
        canvas.setColor(th.accentA(0.95f));
        canvas.rectangle(x - px(0.75f), 0.0f, px(1.5f), px(kLaneY.back() + kLaneH.back()));
    }

    // ---- What the picture says under the pointer ------------------------------------------------------------
    std::string describe(float x, float y) {
        if (x < kPlotX || x > kPlotRight || total_ <= 0)
            return {};
        const Pattern& pattern = shownPattern(ctx_, ctx_.item);
        if (y >= kHarmonyY && y <= kHarmonyY + kHarmonyH) {
            if (boundaryAt(x, y) >= 0)
                return "Drag to move the chord change (Shift: sixteenths)";
            const int span = spanAtX(pattern, x);
            if (span < 0)
                return {};
            const auto& sp = pattern.spans[static_cast<std::size_t>(span)];
            char tension[16];
            std::snprintf(tension, sizeof tension, "%.2f", static_cast<double>(sp.tension));
            std::string out = chordName(sp.chord) + "  " + numeralText(pattern, sp) + "  \xc2\xb7  " +
                              std::string(functionWord(sp.analysis.function)) + "  \xc2\xb7  tension " + tension;
            if (const Span* before = previousSpan(ctx_.doc(), pattern, span)) {
                const auto kept = sharedPcs(before->chord, sp.chord).size();
                out += "  \xc2\xb7  keeps " + std::to_string(kept) + " of " + chordName(before->chord);
            }
            if (sp.pivot)
                out += "  \xc2\xb7  pivot: in both keys";
            return out;
        }
        if (y < kHarmonyY) {
            const int step = static_cast<int>((x - kPlotX) / plotW() * static_cast<float>(total_));
            const auto it = pattern.cells.find(step);
            if (it != pattern.cells.end() && it->second != Stutter::none)
                return std::string(grooveLabel(it->second)) + " on " + whereText(static_cast<float>(step));
            return "The groove: click for its cells";
        }
        for (std::size_t lane = 0; lane < kLaneRoles.size(); ++lane) {
            if (y < kLaneY[lane] || y > kLaneY[lane] + kLaneH[lane])
                continue;
            const int index = noteAt(lane, x, y);
            if (ctx_.pencil && kLaneRoles[lane] == Role::melody)
                return "Draw the melody's shape: drag across the lane";
            if (index < 0)
                return partName(kLaneRoles[lane]) + ": click for its page";
            const auto& n = scoreOf(ctx_).notes(ctx_, ctx_.item)[static_cast<std::size_t>(index)];
            if (n.velocity <= 0)
                return noteText(n.pitch) + "  not played (velocity 0%)";
            std::string out = noteText(n.pitch) + "  \xc2\xb7  velocity " + std::to_string(n.velocity) +
                              "  \xc2\xb7  " + noteValue(n.off - n.on) + "  \xc2\xb7  " + whereText(n.on);
            if (n.moved())
                out += "  \xc2\xb7  written " + noteText(n.writtenPitch) + " at " + whereText(n.writtenOn);
            if (n.pinned)
                out += "  \xc2\xb7  pinned";
            return out;
        }
        return {};
    }

    float key() {
        const auto& t = ctx_.model.telemetry();
        auto& score = scoreOf(ctx_);
        float k = static_cast<float>(score.key(ctx_, ctx_.item) % 1000003) +
                  static_cast<float>(ctx_.revision % 997) * 0.31f +
                  static_cast<float>(static_cast<int>(ctx_.focus)) * 0.07f;
        if (t.playing && t.performance.item == ctx_.item)
            k += 0.5f + t.stepInItem;
        k += t.playing ? 0.25f : 0.0f;
        k += ctx_.pencil ? 0.125f : 0.0f;
        return k;
    }

    Context& ctx_;
    int total_ = 64;
    Drag drag_ = Drag::none;
    int dragIndex_ = -1;
    float dragSpanStart_ = 0.0f, dragLast_ = -1.0f;
    bool dragMoved_ = false;
    ItemRef dragItem_{};                        // the item the drag began on
    std::uint64_t dragLoads_ = 0;               // the document's loads when it began
    std::vector<std::pair<float, int>> stroke_; // the contour being drawn (step, pitch)
    std::string said_;
    visage::Point saidAt_{};
    float drawn_ = -1.0f;
};

// ---------------------------------------------------------------------------------------------------------

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx), transport_(add<Transport>(ctx)), follow_(add<hba::kit::TextButton>(ctx, "Follow",
                                                                                         [&ctx] {
                                                                                             ctx.follow = !ctx.follow;
                                                                                             ctx.changed();
                                                                                         })),
          land_(add<hba::kit::TokenRow>(ctx, ParamId::land, 10.5f, 10.0f, 22.0f)),
          sources_(add<hba::kit::SourceStrip>(
              ctx, std::vector<int>{static_cast<int>(ModSource::motion1), static_cast<int>(ModSource::motion2),
                                    static_cast<int>(ModSource::phrase), static_cast<int>(ModSource::bridge),
                                    static_cast<int>(ModSource::random), hba::kit::kNoSource})),
          strip_(add<SongStrip>(ctx)), score_(add<ScoreView>(ctx)),
          midi_(add<hba::kit::DragOut>(
              ctx, "MIDI",
              [this] {
                  hba::kit::DragOut::Status s;
                  s.ready = true;
                  const std::string status = context_.model.exportStatus();
                  s.failed = !status.empty();
                  s.detail = s.failed ? status : scopeText();
                  return s;
              },
              [this] { exportMenu(); }, [this] { context_.model.dragMidi(scope_, context_.item, role_); })) {}

    void resized() override {
        transport_.setBounds(px(20.0f), px(4.0f), px(420.0f), px(26.0f));
        land_.setBounds(px(470.0f), px(6.0f), px(210.0f), px(22.0f));
        follow_.setBounds(px(690.0f), px(5.0f), px(70.0f), px(24.0f));
        const float sw = std::min(px(480.0f), sources_.contentWidth());
        sources_.setBounds(px(1260.0f) - sw, px(4.0f), sw, px(26.0f));
        strip_.setBounds(0.0f, px(kStripY), px(kStripRight + 4.0f), px(kStripH));
        midi_.setBounds(px(1118.0f), px(kStripY + 4.0f), px(142.0f), px(kStripH - 8.0f));
        score_.setBounds(0.0f, px(kScoreY), width(), height() - px(kScoreY));
    }

    void tick() override {
        if (follow_.isVisible())
            follow_.setActive(context_.follow);
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        caps(canvas, context_, "Land", px(436.0f), px(4.0f), px(26.0f), 0.42f, 8.5f);
    }

  private:
    // What a drag hands the host: the section or bridge in focus, the whole song or the last performance, with
    // every part (one track each) or one part. A click on the corner chooses.
    std::string scopeText() const {
        std::string what = scope_ == DragScope::song          ? std::string("Whole song")
                           : scope_ == DragScope::performance ? std::string("Last performance")
                                                              : itemLetters(context_.song(), context_.item);
        return what + (role_ ? "  \xc2\xb7  " + partName(*role_) : std::string());
    }

    void exportMenu() {
        visage::PopupMenu m;
        m.addOption(1, std::string("This ") + (context_.item.isBridge() ? "bridge" : "section"))
            .select(scope_ == DragScope::item);
        m.addOption(2, "The whole song").select(scope_ == DragScope::song);
        m.addOption(3, "The last performance").select(scope_ == DragScope::performance);
        m.addBreak();
        m.addOption(9, "Every part, a track each").select(!role_);
        for (int r = 0; r < kRoleCount; ++r)
            m.addOption(10 + r, partName(static_cast<Role>(r)) + " only")
                .select(role_ && *role_ == static_cast<Role>(r));
        m.onSelection() = [this](int option) {
            if (option == 1)
                scope_ = DragScope::item;
            else if (option == 2)
                scope_ = DragScope::song;
            else if (option == 3)
                scope_ = DragScope::performance;
            else if (option == 9)
                role_.reset();
            else if (option >= 10)
                role_ = static_cast<Role>(option - 10);
        };
        m.show(&midi_, visage::Point(0.0f, midi_.height()));
    }

    Transport& transport_;
    hba::kit::TextButton& follow_;
    hba::kit::TokenRow& land_;
    hba::kit::SourceStrip& sources_;
    SongStrip& strip_;
    ScoreView& score_;
    hba::kit::DragOut& midi_;
    DragScope scope_ = DragScope::item;
    std::optional<Role> role_;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace lg::ui
