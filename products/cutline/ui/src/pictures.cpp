// SPDX-License-Identifier: AGPL-3.0-or-later
// The pictures on Cutline's pages that are not plots: the phrase as it will play, one lane in exact time, the PLAY
// pad, and the kit's notes on a keyboard. Each draws from the functions the engine plays from (resolveBar,
// forEachHit, fillScheduled, the pad programs' zones, the kit maps) and is a control.
#include "pictures.h"

#include "grid_edit.h"
#include "played.h"

#include "cl/hits.h"
#include "cl/pad_programs.h"

#include <hba/kit/graph.h>

#include <visage/ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <string>

namespace cl::ui {

namespace {

int fillEveryBars(const Context& ctx) {
    return kFillEveryBars[static_cast<std::size_t>(
        std::clamp(static_cast<int>(ctx.model.get(ParamId::fillEvery) + 0.5f), 0, 4))];
}

// A frame of this file: it ticks with the editor and redraws when its key changes (or while it animates).
class Picture : public visage::Frame, public Live {
  public:
    explicit Picture(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~Picture() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isDrawing())
            return;
        const float k = key();
        if (k != drawnKey_ || animating()) {
            drawnKey_ = k;
            redraw();
        }
    }

  protected:
    virtual float key() const = 0;
    virtual bool animating() const { return false; }
    float px(float d) const { return ctx_.px(d); }

    Context& ctx_;
    float drawnKey_ = -1.0f;
    float hoverX_ = -1.0f, hoverY_ = -1.0f;
};

// Everything resolveBar reads, folded into one number (for the pictures that resolve bars).
float grooveKey(const Context& ctx) {
    const Playing p = playingValues(ctx);
    const Pattern& pattern = ctx.pattern();
    float k = p.density * 3.1f + p.dynamics * 5.3f + p.velocity * 7.7f + p.swing * 11.3f +
              static_cast<float>(p.rate) * 13.0f + static_cast<float>(ctx.scene()) * 17.0f + p.shiftMs * 0.17f;
    std::uint32_t h = 2166136261u;
    const auto mix = [&h](std::uint32_t x) { h = (h ^ x) * 16777619u; };
    mix(pattern.bars);
    mix(pattern.fill.beats);
    for (const auto& lane : pattern.lanes) {
        mix(lane.length);
        mix(static_cast<std::uint32_t>(lane.offsetMs + 64));
        mix(lane.midiNote);
        mix((lane.muted ? 1u : 0u) | (lane.solo ? 2u : 0u));
        for (const auto& s : lane.steps)
            mix(static_cast<std::uint32_t>(s.velocity) | (static_cast<std::uint32_t>(s.layer) << 8u) |
                (static_cast<std::uint32_t>(s.ratchet) << 10u) | (static_cast<std::uint32_t>(s.nudge + 64) << 13u) |
                (s.flam ? 1u << 21u : 0u));
    }
    for (const auto& row : pattern.fill.steps)
        for (const auto& s : row)
            mix(static_cast<std::uint32_t>(s.velocity) | (static_cast<std::uint32_t>(s.ratchet) << 8u));
    k += static_cast<float>(h % 100003u) * 0.019f;
    k += static_cast<float>(ctx.noteMap()) * 23.0f + static_cast<float>(ctx.model.visuals().bpm) * 0.0013f;
    return k;
}

// ---------------------------------------------------------------------------------------------------------------
// The phrase: eight bars (sixteen when Fill is every 16), each drawn as what plays in it: the pattern bar that falls
// there, with its fill on the bars the schedule fills. Click a bar to fill every that many bars.

class PhrasePicture final : public Picture {
  public:
    using Picture::Picture;

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const int every = fillEveryBars(ctx_);
        const bool now = ctx_.model.get(ParamId::fillNow) >= 0.5f;
        const int length = every == 16 ? 16 : 8;
        const std::int64_t start = v.playing ? (v.position.absBar / length) * length : 0;
        const Pattern& pattern = ctx_.pattern();
        const GrooveState& groove = ctx_.model.groove();
        const auto& map = groove.maps[static_cast<std::size_t>(ctx_.scene())];
        const Playing p = playingValues(ctx_);
        const int bars = patternBars(pattern);
        const int columns = length == 16 ? 8 : 8;
        const int rows = length / columns;
        const float gap = px(10.0f);
        const float cw = (width() - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
        const float labelH = px(16.0f);
        const float ch = (height() - labelH * static_cast<float>(rows) - gap * static_cast<float>(rows - 1)) /
                         static_cast<float>(rows);
        const int fillFrom = fillWindowStart(pattern.fill);
        for (int i = 0; i < length; ++i) {
            const std::int64_t absBar = start + i;
            const int col = i % columns, row = i / columns;
            const float x = (cw + gap) * static_cast<float>(col);
            const float y = (ch + labelH + gap) * static_cast<float>(row);
            const bool fills = fillScheduled(absBar, every) || now;
            const bool playing = v.playing && absBar == v.position.absBar;
            const bool hovered = hover_ == i;
            canvas.setColor(t.inkA(playing ? 0.08f : (hovered ? 0.06f : 0.03f)));
            canvas.roundedRectangle(x, y, cw, ch, px(4.0f));
            if (fills) {
                const float fx = x + cw * static_cast<float>(fillFrom) / static_cast<float>(kStepsPerBar);
                canvas.setColor(t.accentA(0.12f));
                canvas.roundedRectangle(fx, y, x + cw - fx, ch, px(4.0f));
            }
            ResolvedBar resolved;
            resolveBar(pattern, map, static_cast<int>(absBar % bars), {p.density, p.dynamics, fills, p.velocity},
                       resolved);
            const float sx = cw / static_cast<float>(kStepsPerBar);
            const float sy = (ch - px(8.0f)) / static_cast<float>(kDrumLaneCount);
            for (int lane = 0; lane < kDrumLaneCount; ++lane) {
                for (int step = 0; step < kStepsPerBar; ++step) {
                    const ResolvedStep& r =
                        resolved.lanes[static_cast<std::size_t>(lane)][static_cast<std::size_t>(step)];
                    if (r.velocity == 0)
                        continue;
                    const float vel = static_cast<float>(r.velocity) / 127.0f;
                    const float d = std::max(px(1.5f), std::min(sx, sy) * (0.35f + 0.45f * vel));
                    const float cx = x + sx * (static_cast<float>(step) + 0.5f);
                    const float cy = y + px(4.0f) + sy * (static_cast<float>(lane) + 0.5f);
                    canvas.setColor(r.fromFill ? t.accent : t.inkA(0.35f + 0.6f * vel));
                    canvas.circle(cx - d * 0.5f, cy - d * 0.5f, d);
                }
            }
            if (playing) {
                const float at = x + cw * std::clamp(v.position.beatInBar / 4.0f, 0.0f, 1.0f);
                canvas.setColor(t.inkA(0.85f));
                canvas.rectangle(at - px(0.75f), y, px(1.5f), ch);
            }
            std::string label = std::to_string(absBar + 1);
            if (bars > 1)
                label += "  ·  " + std::to_string(static_cast<int>(absBar % bars) + 1);
            hba::kit::tabular(canvas, ctx_, label, x + px(2.0f), y + ch + px(2.0f), labelH - px(4.0f), 10.0f,
                              playing ? 0.95f : 0.45f);
            if (fills)
                caps(canvas, ctx_, "Fill", x, y + ch + px(2.0f), labelH - px(4.0f), 0.9f, 8.5f, visage::Font::kRight,
                     cw, t.accent);
        }
        if (hover_ >= 0) {
            const std::int64_t absBar = start + hover_;
            std::string said = "Bar " + std::to_string(absBar + 1) + " · pattern bar " +
                               std::to_string(static_cast<int>(absBar % bars) + 1);
            if (fillScheduled(absBar, every) || now)
                said += " · fills its last " + std::to_string(pattern.fill.beats) +
                        (pattern.fill.beats == 1 ? " beat" : " beats");
            const int n = static_cast<int>(absBar % length) + 1;
            if (n == 2 || n == 4 || n == 8 || n == 16)
                said += every == n ? " · click: fills off" : " · click: fill every " + std::to_string(n);
            hba::kit::drawDescription(canvas, ctx_, said, hoverX_, hoverY_, width());
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverX_ = e.position.x;
        hoverY_ = e.position.y;
        const int at = barAt(e.position.x, e.position.y);
        if (at != hover_) {
            hover_ = at;
            redraw();
        } else if (hover_ >= 0) {
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        const int at = barAt(e.position.x, e.position.y);
        if (at < 0)
            return;
        const int every = fillEveryBars(ctx_);
        const int length = every == 16 ? 16 : 8;
        const auto& v = ctx_.model.visuals();
        const std::int64_t start = v.playing ? (v.position.absBar / length) * length : 0;
        const int n = static_cast<int>((start + at) % length) + 1;
        int choice = -1;
        for (int c = 0; c < 5; ++c)
            if (kFillEveryBars[static_cast<std::size_t>(c)] == n)
                choice = c;
        if (choice < 0)
            return;
        if (every == n)
            choice = 0;
        ctx_.settle(ParamId::fillEvery);
        ctx_.model.begin(ParamId::fillEvery);
        ctx_.model.set(ParamId::fillEvery, static_cast<float>(choice));
        ctx_.model.end(ParamId::fillEvery);
    }

  private:
    float key() const override {
        const auto& v = ctx_.model.visuals();
        return grooveKey(ctx_) + ctx_.model.get(ParamId::fillEvery) * 29.0f + ctx_.model.get(ParamId::fillNow) * 31.0f +
               static_cast<float>(hover_) * 37.0f + (v.playing ? static_cast<float>(v.position.absBar) * 41.0f : 0.0f);
    }
    bool animating() const override { return ctx_.model.visuals().playing; }

    int barAt(float x, float y) const {
        const int every = fillEveryBars(ctx_);
        const int length = every == 16 ? 16 : 8;
        const int columns = 8;
        const int rows = length / columns;
        const float gap = px(10.0f);
        const float cw = (width() - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
        const float rowH = (height() + gap) / static_cast<float>(rows);
        const int col = static_cast<int>(x / (cw + gap));
        const int row = static_cast<int>(y / rowH);
        if (col < 0 || col >= columns || row < 0 || row >= rows || x - static_cast<float>(col) * (cw + gap) > cw)
            return -1;
        return row * columns + col;
    }

    int hover_ = -1;
};

// ---------------------------------------------------------------------------------------------------------------
// One lane in exact time: every hit it plays across the pattern, where it lands (Swing, nudge, the lane's pocket,
// ratchets, flams) and how hard. Drag the top band sideways for the lane's pocket; drag the loop's end for its length.

class LaneTimeline final : public Picture {
  public:
    using Picture::Picture;

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const Pattern& pattern = ctx_.pattern();
        const int lane = ctx_.lane;
        const auto li = static_cast<std::size_t>(lane);
        const int bars = patternBars(pattern);
        const double beats = static_cast<double>(bars) * 4.0;
        const Playing p = playingValues(ctx_);
        const GrooveState& groove = ctx_.model.groove();
        const auto& map = groove.maps[static_cast<std::size_t>(ctx_.scene())];
        const HitTiming timing = grid::tickTimingAtRate(p.swing, v.bpm, p.rate);
        const float top = px(28.0f), bottom = height() - px(18.0f);
        const auto xOf = [&](double beat) { return static_cast<float>(beat / beats) * width(); };
        const auto yOf = [&](int vel) {
            return bottom - (bottom - top) * std::clamp(static_cast<float>(vel) / 127.0f, 0.0f, 1.0f);
        };
        // The grid: sixteenths faint, beats, bars.
        for (int s = 0; s <= bars * kStepsPerBar; ++s) {
            const bool bar = s % kStepsPerBar == 0, beat = s % 4 == 0;
            vline(canvas, xOf(static_cast<double>(s) * 0.25), top, bottom - top, std::max(1.0f, px(1.0f)),
                  t.inkA(bar ? 0.22f : (beat ? 0.1f : 0.04f)));
            if (beat && s < bars * kStepsPerBar)
                hba::kit::tabular(canvas, ctx_,
                                  bar ? std::to_string(s / kStepsPerBar + 1)
                                      : std::to_string(s / kStepsPerBar + 1) + "." + std::to_string((s % 16) / 4 + 1),
                                  xOf(static_cast<double>(s) * 0.25) + px(3.0f), bottom + px(2.0f), px(14.0f), 9.0f,
                                  bar ? 0.6f : 0.3f);
        }
        // The loop, when the lane has its own.
        const int loop = laneLoopSteps(pattern, lane);
        if (loop < patternSteps(pattern)) {
            canvas.setColor(t.inkA(0.03f));
            const float lx = xOf(static_cast<double>(loop) * 0.25);
            canvas.rectangle(lx, top, width() - lx, bottom - top);
        }
        const float handleX = xOf(static_cast<double>(loop) * 0.25);
        canvas.setColor(dragging_ == Drag::loop || hoverLoop_ ? t.accent : t.accentA(0.75f));
        canvas.rectangle(handleX - px(1.0f), top - px(6.0f), px(2.0f), bottom - top + px(6.0f));
        caps(canvas, ctx_, loop < patternSteps(pattern) ? std::to_string(loop) + " steps" : "Loop", handleX - px(90.0f),
             top - px(22.0f), px(12.0f), 0.6f, 9.0f, visage::Font::kRight, px(86.0f));

        // The hits as played.
        for (int bar = 0; bar < bars; ++bar) {
            ResolvedBar resolved;
            resolveBar(pattern, map, bar, {p.density, p.dynamics, false, p.velocity}, resolved);
            forEachHit(pattern, resolved, static_cast<double>(bar) * 4.0 + grid::shiftBeatsOf(p.shiftMs, timing),
                       timing, [&](const Hit& h) {
                           if (h.lane != lane)
                               return;
                           const float x = xOf(std::clamp(h.beat, 0.0, beats));
                           const float y = yOf(h.velocity);
                           canvas.setColor(h.grace ? t.inkA(0.45f) : t.ink);
                           canvas.rectangle(x - px(1.0f), y, px(2.0f), bottom - y);
                           canvas.circle(x - px(3.0f), y - px(3.0f), px(6.0f));
                       });
            // Written but silent (Density, mute, solo): a dim stem on the straight grid.
            for (int step = 0; step < kStepsPerBar; ++step) {
                const ResolvedStep& r = resolved.lanes[li][static_cast<std::size_t>(step)];
                if (!r.written || r.velocity != 0)
                    continue;
                const Step& s =
                    pattern.lanes[li]
                        .steps[static_cast<std::size_t>(storedStep(pattern, lane, bar * kStepsPerBar + step))];
                const float x = xOf(static_cast<double>(bar) * 4.0 + static_cast<double>(step) * 0.25);
                const float y = yOf(s.velocity);
                canvas.setColor(t.inkA(0.22f));
                canvas.rectangle(x - px(0.5f), y, px(1.0f), bottom - y);
                canvas.ring(x - px(3.0f), y - px(3.0f), px(6.0f), px(1.0f));
            }
        }
        // The pocket: the whole lane early or late, in milliseconds.
        const int pocket = pattern.lanes[li].offsetMs;
        const float zero = width() * 0.5f;
        const float msPx = px(6.0f);
        canvas.setColor(t.inkA(0.06f));
        canvas.roundedRectangle(zero - msPx * 20.0f, px(2.0f), msPx * 40.0f, px(14.0f), px(3.0f));
        canvas.setColor(t.inkA(0.3f));
        canvas.rectangle(zero - px(0.5f), px(2.0f), px(1.0f), px(14.0f));
        canvas.setColor(dragging_ == Drag::pocket || hoverPocket_ ? t.accent : t.accentA(0.8f));
        const float at = zero + msPx * static_cast<float>(pocket);
        canvas.rectangle(std::min(zero, at), px(6.0f), std::max(px(2.0f), std::abs(at - zero)), px(6.0f));
        canvas.circle(at - px(5.0f), px(4.0f), px(10.0f));
        caps(canvas, ctx_, "Pocket", zero - msPx * 20.0f - px(70.0f), px(3.0f), px(12.0f), 0.42f, 8.5f);
        hba::kit::tabular(canvas, ctx_, pocket == 0 ? "on the grid" : grid::pocketLabel(pocket),
                          zero + msPx * 20.0f + px(8.0f), px(2.0f), px(14.0f), 10.0f, 0.75f);
        if (hoverX_ >= 0.0f && dragging_ == Drag::none) {
            const std::string said = hoverPocket_ ? "Drag: the whole lane earlier or later, 1 ms at a time"
                                     : hoverLoop_ ? "Drag: the lane loops its first steps, against the pattern"
                                                  : "";
            if (!said.empty())
                hba::kit::drawDescription(canvas, ctx_, said, hoverX_, hoverY_, width());
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverX_ = e.position.x;
        hoverY_ = e.position.y;
        hoverPocket_ = e.position.y < px(20.0f);
        hoverLoop_ = !hoverPocket_ && std::abs(e.position.x - loopX()) < px(7.0f);
        setCursorStyle(hoverPocket_ || hoverLoop_ ? visage::MouseCursor::HorizontalResize : visage::MouseCursor::Arrow);
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hoverX_ = -1.0f;
        hoverPocket_ = hoverLoop_ = false;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (dragging_ != Drag::none || e.shouldTriggerPopup())
            return;
        if (e.position.y < px(20.0f))
            dragging_ = Drag::pocket;
        else if (std::abs(e.position.x - loopX()) < px(7.0f))
            dragging_ = Drag::loop;
        else
            return;
        button_ = e.button_id;
        startX_ = e.position.x;
        startPocket_ = ctx_.pattern().lanes[static_cast<std::size_t>(ctx_.lane)].offsetMs;
        ctx_.model.beginGrooveEdit();
        mouseDrag(e);
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragging_ == Drag::none)
            return;
        GrooveBank bank = ctx_.model.groove().bank;
        Pattern& pattern = bank.scenes[static_cast<std::size_t>(ctx_.scene())];
        bool changed = false;
        if (dragging_ == Drag::pocket) {
            const int ms = std::clamp(startPocket_ + static_cast<int>(std::lround((e.position.x - startX_) / px(6.0f))),
                                      -kMaxOffsetMs, kMaxOffsetMs);
            changed = grid::setLanePocket(pattern, ctx_.lane, ms);
        } else {
            const int steps =
                static_cast<int>(std::lround(e.position.x / width() * static_cast<float>(patternSteps(pattern))));
            changed = grid::setLaneLength(pattern, ctx_.lane, std::clamp(steps, 1, patternSteps(pattern)));
        }
        if (changed)
            ctx_.model.setGrooveBank(bank);
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (dragging_ == Drag::none || (e.button_id != button_ && button_ != visage::kMouseButtonNone))
            return;
        dragging_ = Drag::none;
        ctx_.model.endGrooveEdit();
        redraw();
    }
    ~LaneTimeline() override {
        if (dragging_ != Drag::none)
            ctx_.model.endGrooveEdit();
    }

  private:
    enum class Drag { none, pocket, loop };
    float key() const override {
        return grooveKey(ctx_) + static_cast<float>(ctx_.lane) * 43.0f + (hoverPocket_ ? 0.5f : 0.0f) +
               (hoverLoop_ ? 0.25f : 0.0f) + hoverX_ * 0.0007f;
    }
    float loopX() const {
        const Pattern& p = ctx_.pattern();
        return width() * static_cast<float>(laneLoopSteps(p, ctx_.lane)) / static_cast<float>(patternSteps(p));
    }

    Drag dragging_ = Drag::none;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    float startX_ = 0.0f;
    int startPocket_ = 0;
    bool hoverPocket_ = false, hoverLoop_ = false;
};

// ---------------------------------------------------------------------------------------------------------------
// The PLAY pad. Under it, the bar as it was sent: one row per lane, each note-on a mark at its real time and velocity,
// fading over a bar, over faint outlines of the pattern. Over it, the program's zones and the puck. Press to engage
// (on the next sixteenth), drag to move, release to let go (Hold keeps it); double-click toggles Hold.

class PlayPad final : public Picture {
  public:
    using Picture::Picture;
    ~PlayPad() override { release(); }

    void tick() override {
        const auto& v = ctx_.model.visuals();
        for (int i = 0; i < v.sentCount; ++i) {
            const SentNote& n = v.sent[static_cast<std::size_t>(i)];
            if (n.seq <= lastSeq_)
                continue;
            lastSeq_ = n.seq;
            sent_.push_back({n, static_cast<float>(ctx_.now)});
        }
        while (!sent_.empty() && static_cast<float>(ctx_.now) - sent_.front().at > 2.5f)
            sent_.pop_front();
        Picture::tick();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const auto& v = ctx_.model.visuals();
        const int program = static_cast<int>(ctx_.model.get(ParamId::padProgram) + 0.5f);
        const float x0 = 0.0f, y0 = 0.0f, w = width(), h = height();
        canvas.setColor(t.inkA(0.03f));
        canvas.roundedRectangle(x0, y0, w, h, px(6.0f));
        // The lanes between a band for the zones' names at the foot and the status at the head.
        const float rowsTop = px(24.0f), rowsH = h - px(48.0f);
        const float rowH = rowsH / static_cast<float>(kDrumLaneCount);
        // The pattern's bar, faint: what would play.
        const Playing p = playingValues(ctx_);
        const Pattern& pattern = ctx_.pattern();
        ResolvedBar resolved;
        resolveBar(pattern, ctx_.model.groove().maps[static_cast<std::size_t>(ctx_.scene())],
                   v.playing ? v.position.barInPattern % patternBars(pattern) : 0,
                   {p.density, p.dynamics, false, p.velocity}, resolved);
        for (int lane = 0; lane < kDrumLaneCount; ++lane) {
            const float y = rowsTop + rowsH - rowH * static_cast<float>(lane + 1);
            for (int step = 0; step < kStepsPerBar; ++step) {
                const auto& r = resolved.lanes[static_cast<std::size_t>(lane)][static_cast<std::size_t>(step)];
                if (r.velocity == 0)
                    continue;
                const float x = w * static_cast<float>(step) / 16.0f;
                canvas.setColor(t.inkA(0.07f));
                canvas.roundedRectangle(x + px(1.0f), y + px(3.0f), w / 16.0f - px(2.0f), rowH - px(6.0f), px(2.0f));
            }
        }
        // What was sent, fading over a bar.
        for (const auto& s : sent_) {
            if (s.note.lane < 0)
                continue;
            const double barSeconds =
                4.0 / std::max(0.25, static_cast<double>(s.note.rate)) * 60.0 / std::max(20.0, v.bpm);
            const float age = (static_cast<float>(ctx_.now) - s.at) / static_cast<float>(barSeconds);
            if (age > 1.0f)
                continue;
            const float light = 1.0f - age;
            const float x = w * std::clamp(s.note.beatInBar / 4.0f, 0.0f, 1.0f);
            const float y = rowsTop + rowsH - rowH * static_cast<float>(s.note.lane + 1);
            const float vel = static_cast<float>(s.note.velocity) / 127.0f;
            canvas.setColor(t.inkA(light * (0.3f + 0.7f * vel)));
            canvas.roundedRectangle(x, y + px(3.0f), std::max(px(3.0f), w / 64.0f), rowH - px(6.0f), px(1.5f));
        }
        drawZones(canvas, program);
        // The puck.
        const float px0 = w * std::clamp(ctx_.model.get(ParamId::padX), 0.0f, 1.0f);
        const float py0 = h * (1.0f - std::clamp(ctx_.model.get(ParamId::padY), 0.0f, 1.0f));
        const bool engaged = v.padEngaged;
        const bool hold = ctx_.model.get(ParamId::padHold) >= 0.5f;
        if (engaged) {
            canvas.setColor(t.accentA(0.18f));
            canvas.circle(px0 - px(26.0f), py0 - px(26.0f), px(52.0f));
        }
        canvas.setColor(engaged ? t.accent : t.inkA(0.85f));
        canvas.ring(px0 - px(10.0f), py0 - px(10.0f), px(20.0f), px(2.0f));
        canvas.circle(px0 - px(3.0f), py0 - px(3.0f), px(6.0f));
        if (hoverX_ >= 0.0f && !pressing_)
            hba::kit::drawDescription(
                canvas, ctx_, zoneText(program, hoverX_ / std::max(1.0f, w), 1.0f - hoverY_ / std::max(1.0f, h)),
                hoverX_, hoverY_, w);
        caps(canvas, ctx_, engaged ? (hold ? "Held" : "Playing") : (v.pendingPadProgram >= 0 ? "Next 1/16" : "Press"),
             px(10.0f), px(8.0f), px(12.0f), engaged ? 0.9f : 0.42f, 9.0f, visage::Font::kLeft, 0.0f,
             engaged ? t.accent : hba::kit::kInk);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverX_ = e.position.x;
        hoverY_ = e.position.y;
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hoverX_ = -1.0f;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (pressing_ || e.shouldTriggerPopup())
            return;
        if (e.repeatClickCount() >= 2) {
            const bool next = ctx_.model.get(ParamId::padHold) < 0.5f;
            ctx_.model.begin(ParamId::padHold);
            ctx_.model.set(ParamId::padHold, next ? 1.0f : 0.0f);
            ctx_.model.end(ParamId::padHold);
            return;
        }
        pressing_ = true;
        button_ = e.button_id;
        ctx_.settle(ParamId::padX);
        ctx_.settle(ParamId::padY);
        ctx_.model.begin(ParamId::padX);
        ctx_.model.beginJoined(ParamId::padY);
        moveTo(e.position.x, e.position.y);
        ctx_.model.beginJoined(ParamId::padTouch);
        ctx_.model.set(ParamId::padTouch, 1.0f);
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (pressing_)
            moveTo(e.position.x, e.position.y);
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (!pressing_ || (e.button_id != button_ && button_ != visage::kMouseButtonNone))
            return;
        if (!e.isCancelled())
            moveTo(e.position.x, e.position.y);
        release();
    }

  private:
    struct Sent {
        SentNote note;
        float at = 0.0f;
    };

    float key() const override {
        const auto& v = ctx_.model.visuals();
        return ctx_.model.get(ParamId::padX) * 3.0f + ctx_.model.get(ParamId::padY) * 5.0f +
               ctx_.model.get(ParamId::padProgram) * 7.0f + ctx_.model.get(ParamId::padHold) * 11.0f +
               (v.padEngaged ? 13.0f : 0.0f) + static_cast<float>(v.pendingPadProgram) * 17.0f + grooveKey(ctx_);
    }
    bool animating() const override { return !sent_.empty() || ctx_.model.visuals().playing; }

    void moveTo(float x, float y) {
        ctx_.model.set(ParamId::padX, std::clamp(x / std::max(1.0f, width()), 0.0f, 1.0f));
        ctx_.model.set(ParamId::padY, std::clamp(1.0f - y / std::max(1.0f, height()), 0.0f, 1.0f));
    }
    void release() {
        if (!pressing_)
            return;
        pressing_ = false;
        button_ = visage::kMouseButtonNone;
        ctx_.model.set(ParamId::padTouch, 0.0f);
        ctx_.model.end(ParamId::padTouch);
        ctx_.model.end(ParamId::padY);
        ctx_.model.end(ParamId::padX);
    }

    // What a press at (x, y), each 0..1, plays: the program's zone there, from cl/pad_programs.h.
    static std::string zoneText(int program, float x, float y) {
        char out[96];
        const auto beatText = [](double beats) {
            return beats >= 1.0 ? std::string("1 beat")
                                : "1/" + std::to_string(static_cast<int>(std::lround(1.0 / beats)));
        };
        switch (static_cast<PadProgram>(std::clamp(program, 0, kPerfPadCount - 1))) {
        case PadProgram::repeat:
            std::snprintf(out, sizeof out, "Repeat the last %s \u00b7 notes %d%% of their length",
                          beatText(pads::repeatWindowBeats(x)).c_str(),
                          static_cast<int>(std::lround(pads::repeatGate(y) * 100.0)));
            return out;
        case PadProgram::roll: {
            const double step = pads::rollStepBeats(x);
            const char* lane = pads::rollLane(y) == 0 ? "kick" : (pads::rollLane(y) == 1 ? "snare" : "closed hat");
            const std::string rate =
                step == 1.0 / 6.0 ? "1/16T" : "1/" + std::to_string(static_cast<int>(std::lround(4.0 / step)));
            std::snprintf(out, sizeof out, "Roll the %s in %s, louder through the bar", lane, rate.c_str());
            return out;
        }
        case PadProgram::density:
            std::snprintf(out, sizeof out, "Density %d%% \u00b7 Dynamics %d%%, while held",
                          static_cast<int>(std::lround(x * 100.0f)), static_cast<int>(std::lround(y * 100.0f)));
            return out;
        case PadProgram::rate: {
            const double m = pads::rateMultiplier(x);
            const char* lanes = y < 0.3f ? "kick and snare only" : (y > 0.7f ? "no kick" : "every lane");
            std::snprintf(out, sizeof out, "%s speed \u00b7 %s", m < 1.0 ? "Half" : (m > 1.0 ? "Double" : "Same"),
                          lanes);
            return out;
        }
        case PadProgram::drop:
            switch (pads::dropZone(x)) {
            case pads::DropZone::silence:
                return "Drop everything";
            case pads::DropZone::kickOnly:
                return "Drop all but the kick";
            case pads::DropZone::kickAndSnare:
                return "Keep the kick and snare";
            case pads::DropZone::noKick:
                return "Drop the kick";
            }
            return {};
        case PadProgram::fill:
            return "Every bar plays its fill while held";
        }
        return {};
    }

    // The program's zones, from cl/pad_programs.h: X splits and Y splits, named.
    void drawZones(visage::Canvas& canvas, int program) {
        const auto& t = ctx_.theme;
        const float w = width(), h = height();
        const auto vsplit = [&](float at) { vline(canvas, w * at, 0.0f, h, std::max(1.0f, px(1.0f)), t.inkA(0.14f)); };
        const auto hsplit = [&](float at) {
            hline(canvas, 0.0f, h * (1.0f - at), w, std::max(1.0f, px(1.0f)), t.inkA(0.14f));
        };
        const auto xLabel = [&](float from, float to, const char* label) {
            caps(canvas, ctx_, label, w * from, h - px(17.0f), px(12.0f), 0.5f, 8.5f, visage::Font::kCenter,
                 w * (to - from));
        };
        const auto yLabel = [&](float from, float to, const char* label) {
            caps(canvas, ctx_, label, w - px(70.0f), h * (1.0f - (from + to) * 0.5f) - px(6.0f), px(12.0f), 0.5f, 8.5f,
                 visage::Font::kRight, px(64.0f));
        };
        switch (static_cast<PadProgram>(std::clamp(program, 0, kPerfPadCount - 1))) {
        case PadProgram::repeat:
            for (float at : {0.25f, 0.5f, 0.75f})
                vsplit(at);
            xLabel(0.0f, 0.25f, "1 beat");
            xLabel(0.25f, 0.5f, "1/2");
            xLabel(0.5f, 0.75f, "1/4");
            xLabel(0.75f, 1.0f, "1/8");
            yLabel(0.9f, 1.0f, "Long");
            yLabel(0.0f, 0.1f, "Short");
            break;
        case PadProgram::roll:
            for (float at : {0.25f, 0.5f, 0.75f})
                vsplit(at);
            hsplit(1.0f / 3.0f);
            hsplit(2.0f / 3.0f);
            xLabel(0.0f, 0.25f, "1/8");
            xLabel(0.25f, 0.5f, "1/16");
            xLabel(0.5f, 0.75f, "1/16T");
            xLabel(0.75f, 1.0f, "1/32");
            yLabel(0.0f, 1.0f / 3.0f, "Kick");
            yLabel(1.0f / 3.0f, 2.0f / 3.0f, "Snare");
            yLabel(2.0f / 3.0f, 1.0f, "Hat");
            break;
        case PadProgram::density:
            xLabel(0.0f, 1.0f, "Density");
            yLabel(0.45f, 0.55f, "Dynamics");
            break;
        case PadProgram::rate:
            vsplit(1.0f / 3.0f);
            vsplit(2.0f / 3.0f);
            hsplit(0.3f);
            hsplit(0.7f);
            xLabel(0.0f, 1.0f / 3.0f, "0.5×");
            xLabel(1.0f / 3.0f, 2.0f / 3.0f, "1×");
            xLabel(2.0f / 3.0f, 1.0f, "2×");
            yLabel(0.0f, 0.3f, "Kick + snare");
            yLabel(0.7f, 1.0f, "No kick");
            break;
        case PadProgram::drop:
            for (float at : {0.25f, 0.5f, 0.75f})
                vsplit(at);
            xLabel(0.0f, 0.25f, "Silence");
            xLabel(0.25f, 0.5f, "Kick");
            xLabel(0.5f, 0.75f, "Kick + snare");
            xLabel(0.75f, 1.0f, "No kick");
            break;
        case PadProgram::fill:
            xLabel(0.0f, 1.0f, "Every bar plays its fill");
            break;
        }
    }

    std::deque<Sent> sent_;
    std::uint32_t lastSeq_ = 0;
    bool pressing_ = false;
    visage::MouseButton button_ = visage::kMouseButtonNone;
};

// ---------------------------------------------------------------------------------------------------------------
// The kit's notes on a keyboard: each lane's pin on the note it sends (the kit map's, or its own). Drag a pin to give
// the lane its own note in this scene; double-click it to go back to the kit map's.

bool blackKey(int note) {
    const int n = ((note % 12) + 12) % 12;
    return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
}

// One row per lane over a keyboard that spans the kit's notes: each lane's dot on the note it sends, a hairline down
// to its key. Drag a dot along its row to give the lane its own note in this scene; double-click it for the kit map's.
class KitKeys final : public Picture {
  public:
    using Picture::Picture;
    ~KitKeys() override {
        if (dragLane_ >= 0)
            ctx_.model.endGrooveEdit();
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const Pattern& pattern = ctx_.pattern();
        const NoteMap map = ctx_.noteMap();
        rangeFromKit();
        const float keysY = keysTop(), keysH = height() - keysY - px(16.0f);
        for (int note = low_; note <= high_; ++note) {
            const float x = noteX(note);
            const bool black = blackKey(note);
            canvas.setColor(black ? t.inkA(0.05f) : t.inkA(0.12f));
            canvas.roundedRectangle(x + px(0.5f), keysY + (black ? 0.0f : keysH * 0.45f), keyW() - px(1.0f),
                                    black ? keysH * 0.45f - px(1.0f) : keysH * 0.55f, px(2.0f));
            if (note % 12 == 0)
                hba::kit::tabular(canvas, ctx_, midiNoteLabel(note), x, height() - px(14.0f), px(14.0f), 9.0f, 0.5f);
        }
        for (int lane = 0; lane < kDrumLaneCount; ++lane) {
            const int own = pattern.lanes[static_cast<std::size_t>(lane)].midiNote;
            const int note = effectiveLaneMidiNote(map, lane, own);
            const bool overridden = own >= 1 && own <= 127;
            const bool hot = hover_ == lane || dragLane_ == lane;
            const float y = rowY(lane);
            text(canvas, ctx_, laneName(ctx_, lane), 0.0f, y - px(7.0f), px(kNameW - 6.0f), px(14.0f), 10.5f,
                 hot ? 1.0f : 0.7f);
            hline(canvas, cellsX(), y, width() - cellsX(), std::max(1.0f, px(1.0f)), t.inkA(0.06f));
            const float x = noteX(note) + keyW() * 0.5f;
            const unsigned colour = overridden ? t.accent : t.ink;
            canvas.setColor(hba::ui::colour::withAlpha(colour, 0.22f));
            canvas.rectangle(x - px(0.5f), y, px(1.0f), keysY - y);
            const float d = px(hot ? 10.0f : 8.0f);
            canvas.setColor(hba::ui::colour::withAlpha(colour, hot ? 1.0f : 0.85f));
            canvas.circle(x - d * 0.5f, y - d * 0.5f, d);
            hba::kit::tabular(canvas, ctx_, midiNoteLabel(note), x + px(8.0f), y - px(7.0f), px(14.0f), 9.5f,
                              hot ? 0.9f : 0.45f);
        }
        if (hover_ >= 0 && dragLane_ < 0) {
            const int own = pattern.lanes[static_cast<std::size_t>(hover_)].midiNote;
            const int note = effectiveLaneMidiNote(map, hover_, own);
            std::string said =
                laneName(ctx_, hover_) + " \u00b7 " + midiNoteLabel(note) + " (" + std::to_string(note) + ")";
            said += own >= 1 ? " \u00b7 its own note: double-click for the kit's" : " \u00b7 the kit map's note";
            hba::kit::drawDescription(canvas, ctx_, said, hoverX_, hoverY_, width());
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hoverX_ = e.position.x;
        hoverY_ = e.position.y;
        const int at = laneAt(e.position.y);
        if (at != hover_) {
            hover_ = at;
            setCursorStyle(at >= 0 ? visage::MouseCursor::HorizontalResize : visage::MouseCursor::Arrow);
        }
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (dragLane_ >= 0 || e.shouldTriggerPopup())
            return;
        rangeFromKit(); // the keyboard as it is now, whether or not it has been drawn since the kit changed
        const int lane = laneAt(e.position.y);
        if (lane < 0)
            return;
        if (e.repeatClickCount() >= 2) {
            GrooveBank bank = ctx_.model.groove().bank;
            auto& note =
                bank.scenes[static_cast<std::size_t>(ctx_.scene())].lanes[static_cast<std::size_t>(lane)].midiNote;
            if (note != 0) {
                note = 0;
                ctx_.model.setGrooveBank(bank);
            }
            return;
        }
        dragLane_ = lane;
        button_ = e.button_id;
        dragLow_ = low_; // the keyboard holds still while a dot is dragged
        dragHigh_ = high_;
        ctx_.model.beginGrooveEdit();
        mouseDrag(e);
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragLane_ < 0)
            return;
        const int note =
            std::clamp(low_ + static_cast<int>(std::floor((e.position.x - cellsX()) / keyW())), low_, high_);
        GrooveBank bank = ctx_.model.groove().bank;
        auto& own =
            bank.scenes[static_cast<std::size_t>(ctx_.scene())].lanes[static_cast<std::size_t>(dragLane_)].midiNote;
        const int kit = effectiveLaneMidiNote(ctx_.noteMap(), dragLane_, 0);
        const auto next = static_cast<std::uint8_t>(note == kit ? 0 : note);
        if (own != next) {
            own = next;
            ctx_.model.setGrooveBank(bank);
        }
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (dragLane_ < 0 || (e.button_id != button_ && button_ != visage::kMouseButtonNone))
            return;
        dragLane_ = -1;
        ctx_.model.endGrooveEdit();
        redraw();
    }

  private:
    static constexpr float kNameW = 86.0f;
    float cellsX() const { return px(kNameW); }
    float keysTop() const { return height() - px(66.0f); }
    float rowY(int lane) const {
        const float top = px(10.0f), bottom = keysTop() - px(12.0f);
        return top + (bottom - top) * (static_cast<float>(lane) + 0.5f) / static_cast<float>(kDrumLaneCount);
    }
    int laneAt(float y) const {
        for (int lane = 0; lane < kDrumLaneCount; ++lane)
            if (std::abs(y - rowY(lane)) < px(9.0f))
                return lane;
        return -1;
    }
    // The keyboard spans the kit's notes, whole octaves, at least two (held while a dot is dragged).
    void rangeFromKit() {
        if (dragLane_ >= 0) {
            low_ = dragLow_;
            high_ = dragHigh_;
            return;
        }
        int lo = 127, hi = 0;
        for (int lane = 0; lane < kDrumLaneCount; ++lane) {
            const int n = effectiveLaneMidiNote(ctx_.noteMap(), lane,
                                                ctx_.pattern().lanes[static_cast<std::size_t>(lane)].midiNote);
            lo = std::min(lo, n);
            hi = std::max(hi, n);
        }
        low_ = std::max(0, (lo - 2) / 12 * 12);
        high_ = std::min(127, std::max(low_ + 23, ((hi + 2) / 12 + 1) * 12 - 1));
    }
    float keyW() const { return (width() - cellsX()) / static_cast<float>(high_ - low_ + 1); }
    float noteX(int note) const { return cellsX() + keyW() * static_cast<float>(std::clamp(note, low_, high_) - low_); }
    float key() const override {
        return grooveKey(ctx_) + static_cast<float>(hover_) * 3.0f + static_cast<float>(dragLane_) * 5.0f +
               hoverX_ * 0.0007f + hoverY_ * 0.0011f;
    }

    int hover_ = -1, dragLane_ = -1;
    int low_ = 36, high_ = 59, dragLow_ = 36, dragHigh_ = 59;
    visage::MouseButton button_ = visage::kMouseButtonNone;
};

} // namespace

std::unique_ptr<visage::Frame> makePhrasePicture(Context& ctx) { return std::make_unique<PhrasePicture>(ctx); }
std::unique_ptr<visage::Frame> makeLaneTimeline(Context& ctx) { return std::make_unique<LaneTimeline>(ctx); }
std::unique_ptr<visage::Frame> makePlayPad(Context& ctx) { return std::make_unique<PlayPad>(ctx); }
std::unique_ptr<visage::Frame> makeKitKeys(Context& ctx) { return std::make_unique<KitKeys>(ctx); }

} // namespace cl::ui
