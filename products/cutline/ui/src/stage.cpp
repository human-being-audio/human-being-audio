// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The stage: the grid, which is what plays.
// - Every lit step is drawn where and how hard it plays: resolveBar with the Density, Dynamics and Velocity the drums
//   play with (the engine's reported values while the transport runs), timed by forEachHit (Swing, nudge, the lane's
//   pocket, ratchets and flams), the functions the engine itself plays from. A block starts at its hit's real time, its
//   height is the velocity sent, its shade is its layer (Core full, Groove less, Detail least); a step Density or a
//   mute silences is an outline; a fill step is in Cutline's light.
// - Over it, the notes the engine actually sent light up where they landed, and fade.
// - Draw on it: click to light a step with the brush's layer, drag along a lane to paint, drag a lit step sideways to
//   erase or up and down for its velocity, Option-drag to nudge, Option-click for a flam, Shift-click for a ratchet,
//   right-click for the step's menu. One press is one undo step.
// - Along its foot, the phrase (which bar is playing, which bars fill), the stations that open each page, and the
//   corner that hands the clip to the host as MIDI or as WAV.
#include "grid_edit.h"
#include "kit_pages.h"
#include "panels.h"
#include "played.h"

#include "cl/hits.h"
#include "cl/pad_programs.h"
#include "cl/render.h"
#include "cl/vary.h"

#include <hba/kit/graph.h>
#include <hba/kit/mod.h>
#include <hba/kit/page.h>
#include <hba/kit/play.h>

#include <visage/ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace cl::ui {

namespace {

// The geometry, in design pixels of the 411-high stage.
constexpr float kX = 60.0f, kRight = 1220.0f;
constexpr float kHeaderY = 12.0f, kHeaderH = 28.0f;
constexpr float kGridY = 52.0f, kGridH = 296.0f;
constexpr float kStationY = 356.0f, kStationH = 48.0f, kStationW = 872.0f;
// Inside the grid frame (its own design pixels).
constexpr float kCellsX = 140.0f;  // where the steps begin; the lane names sit to their left
constexpr float kRulerH = 14.0f;   // bar and beat numbers
constexpr float kRowsY = 18.0f;    // the first lane's top
constexpr float kRowH = 32.0f;     // one lane
constexpr float kPhraseY = 282.0f; // the phrase strip
constexpr float kPhraseH = 14.0f;
constexpr float kGlowSeconds = 0.42f; // how long a sent note's light takes to fade

std::string choiceOf(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

// A lit slicer step, as a click or a menu choice makes it.
Step slicerHit() {
    Step s;
    s.velocity = 96;
    return s;
}

std::string velocityText(int v) { return "vel " + std::to_string(v); }

// The grid: lane names, the ruler, the steps, the playhead and the light of what was sent, the phrase strip.

class Grid final : public visage::Frame, public Live {
  public:
    explicit Grid(Context& ctx) : ctx_(ctx) {
        ctx_.live.push_back(this);
        setName("Grid");
    }
    ~Grid() override {
        closeGesture();
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        if (!isDrawing())
            return;
        const auto& v = ctx_.model.visuals();
        // The light of what was sent: notes the engine reported since the last frame.
        for (int i = 0; i < v.sentCount; ++i) {
            const SentNote& n = v.sent[static_cast<std::size_t>(i)];
            if (n.seq <= lastSeq_)
                continue;
            lastSeq_ = n.seq;
            glows_.push_back({n, static_cast<float>(ctx_.now)});
        }
        while (!glows_.empty() && static_cast<float>(ctx_.now) - glows_.front().at > kGlowSeconds)
            glows_.pop_front();
        if (glows_.size() > 256)
            glows_.erase(glows_.begin(), glows_.begin() + static_cast<std::ptrdiff_t>(glows_.size() - 256));
        const float k = key();
        if (k != drawnKey_ || !glows_.empty() || v.playing || glowsWere_) {
            drawnKey_ = k;
            redraw();
        }
        glowsWere_ = !glows_.empty();
    }

    void draw(visage::Canvas& canvas) override;
    void mouseMove(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent& e) override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseDrag(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent& e) override;

  private:
    enum class DragMode { none, paintOn, erase, litPress, velocity, nudge, slicerLength };
    static constexpr int kSlicerRow = 99;

    struct Glow {
        SentNote note;
        float at = 0.0f;
    };

    float px(float d) const { return ctx_.px(d); }
    bool drum() const { return ctx_.mode() == EngineMode::drum; }
    bool fillView() const { return drum() && ctx_.fillView; }
    int columns() const {
        if (!drum())
            return kMaxSlicerSteps;
        return fillView() ? kStepsPerBar : patternSteps(ctx_.pattern());
    }
    float cellsX() const { return px(kCellsX); }
    float cellsW() const { return width() - cellsX(); }
    float stepW() const { return cellsW() / static_cast<float>(columns()); }
    float rowY(int lane) const { return px(kRowsY + kRowH * static_cast<float>(lane)); }
    float rowH() const { return px(kRowH); }
    // The slicer's gate strip, and the phrase it makes under it.
    float gateY() const { return px(kRowsY); }
    float gateH() const { return px(2.0f * kRowH); }
    float rollY() const { return px(kRowsY + 2.0f * kRowH + 12.0f); }
    float rollH() const { return px(kPhraseY - 8.0f) - rollY(); }

    // Which lane (row) and step a point is on; false outside the steps.
    bool cellAt(float x, float y, int& lane, int& step) const {
        if (!drum()) {
            if (y < gateY() || y > gateY() + gateH() || x < cellsX() || x >= width())
                return false;
            lane = kSlicerRow;
            step = std::clamp(static_cast<int>((x - cellsX()) / stepW()), 0, columns() - 1);
            return true;
        }
        const grid::Geometry g{cellsX(), rowY(0), stepW(), rowH(), columns(), kDrumLaneCount};
        return grid::cellAt(g, x, y, lane, step);
    }
    int laneAtY(float y) const {
        const int lane = static_cast<int>(std::floor((y - rowY(0)) / rowH()));
        return lane >= 0 && lane < kDrumLaneCount ? lane : -1;
    }
    // The mute and solo marks beside a lane's name.
    float muteX() const { return px(kCellsX - 40.0f); }
    float soloX() const { return px(kCellsX - 22.0f); }
    bool inMute(float x) const { return x >= muteX() && x < muteX() + px(16.0f); }
    bool inSolo(float x) const { return x >= soloX() && x < soloX() + px(16.0f); }

    float slicerEndX() const {
        return cellsX() + stepW() * static_cast<float>(std::clamp(
                                        static_cast<int>(ctx_.model.groove().bank.slicerLength), 1, kMaxSlicerSteps));
    }

    float key() const;
    void drawRuler(visage::Canvas& canvas);
    void drawLaneNames(visage::Canvas& canvas);
    void drawDrumSteps(visage::Canvas& canvas);
    void drawBlock(visage::Canvas& canvas, const grid::Cell& cell, const grid::CellTicks& ticks, float x, float w,
                   float y, float h, float alpha, unsigned colour);
    void drawPlayhead(visage::Canvas& canvas);
    void drawGlows(visage::Canvas& canvas);
    void drawPhrase(visage::Canvas& canvas);
    void drawSlicer(visage::Canvas& canvas);
    std::string describe(int lane, int step) const;

    void edit(const std::function<bool(GrooveBank&)>& change) {
        GrooveBank bank = ctx_.model.groove().bank;
        if (change(bank))
            ctx_.model.setGrooveBank(bank);
    }
    void openGesture() {
        closeGesture(); // a press whose release never arrived
        ctx_.model.beginGrooveEdit();
        gestureOpen_ = true;
    }
    void closeGesture() {
        if (!gestureOpen_)
            return;
        gestureOpen_ = false;
        ctx_.model.endGrooveEdit();
    }
    Step* editableStep(GrooveBank& bank, int lane, int step) const {
        if (lane == kSlicerRow)
            return (step >= 0 && step < static_cast<int>(bank.slicerLength))
                       ? &bank.slicerSteps[static_cast<std::size_t>(step)]
                       : nullptr;
        return grid::stepAt(bank.scenes[static_cast<std::size_t>(ctx_.scene())], fillView(), lane, step);
    }
    bool paintAt(GrooveBank& bank, int lane, int step) const {
        if (lane != kSlicerRow)
            return grid::paintStep(bank.scenes[static_cast<std::size_t>(ctx_.scene())], fillView(), lane, step,
                                   ctx_.brush);
        Step* s = editableStep(bank, lane, step);
        if (s == nullptr || s->on())
            return false;
        *s = slicerHit();
        return true;
    }
    bool eraseAt(GrooveBank& bank, int lane, int step) const {
        Step* s = editableStep(bank, lane, step);
        if (s == nullptr || !s->on())
            return false;
        *s = {};
        return true;
    }
    int dragColumn(float x) const {
        return std::clamp(static_cast<int>(std::floor((x - cellsX()) / stepW())), 0, columns() - 1);
    }
    void showStepMenu(int lane, int step);
    void showLaneMenu(int lane);

    Context& ctx_;
    std::deque<Glow> glows_;
    std::uint32_t lastSeq_ = 0;
    bool glowsWere_ = false;
    float drawnKey_ = -1.0f;

    int hoverLane_ = -1, hoverStep_ = -1;
    bool hoverLength_ = false;
    float hoverX_ = 0.0f, hoverY_ = 0.0f;
    DragMode dragMode_ = DragMode::none;
    int dragLane_ = -1, dragStep_ = -1;
    grid::DragGesture gesture_;
    bool gestureOpen_ = false;
    int dragBaseVel_ = 96, dragBaseNudge_ = 0;
    visage::MouseButton button_ = visage::kMouseButtonNone;
};

// Everything the grid draws, folded into one number: it redraws when this changes (or while the transport runs or a
// sent note's light is fading).
float Grid::key() const {
    const auto& v = ctx_.model.visuals();
    const Playing p = playingValues(ctx_);
    const GrooveBank& bank = ctx_.model.groove().bank;
    float k = p.density * 3.1f + p.dynamics * 5.3f + p.velocity * 7.7f + p.swing * 11.3f +
              static_cast<float>(p.rate) * 13.0f + p.shiftMs * 0.17f;
    // The bank's content: a cheap fold over its bytes that matter.
    std::uint32_t h = 2166136261u;
    const auto mix = [&h](std::uint32_t x) { h = (h ^ x) * 16777619u; };
    for (const auto& pattern : bank.scenes) {
        mix(pattern.bars);
        for (const auto& lane : pattern.lanes) {
            mix(lane.length);
            mix(lane.midiNote);
            mix(static_cast<std::uint32_t>(lane.offsetMs + 64));
            mix(lane.muted ? 1u : 0u);
            mix(lane.solo ? 2u : 0u);
            for (const auto& s : lane.steps)
                mix(static_cast<std::uint32_t>(s.velocity) | (static_cast<std::uint32_t>(s.layer) << 8u) |
                    (static_cast<std::uint32_t>(s.ratchet) << 10u) | (static_cast<std::uint32_t>(s.nudge + 64) << 13u) |
                    (s.flam ? 1u << 21u : 0u));
        }
        mix(pattern.fill.beats);
        for (const auto& row : pattern.fill.steps)
            for (const auto& s : row)
                mix(static_cast<std::uint32_t>(s.velocity) | (static_cast<std::uint32_t>(s.ratchet) << 8u) |
                    (static_cast<std::uint32_t>(s.nudge + 64) << 11u) | (s.flam ? 1u << 19u : 0u));
    }
    mix(bank.slicerLength);
    for (const auto& s : bank.slicerSteps)
        mix(static_cast<std::uint32_t>(s.velocity) | (static_cast<std::uint32_t>(s.ratchet) << 8u) |
            (static_cast<std::uint32_t>(s.nudge + 64) << 11u) | (s.flam ? 1u << 19u : 0u));
    k += static_cast<float>(h % 100003u) * 0.017f;
    k += static_cast<float>(ctx_.scene()) * 101.0f + (ctx_.fillView ? 211.0f : 0.0f) +
         static_cast<float>(ctx_.brush) * 307.0f + static_cast<float>(ctx_.mode()) * 401.0f +
         static_cast<float>(ctx_.noteMap()) * 503.0f + static_cast<float>(ctx_.lane) * 601.0f;
    k +=
        static_cast<float>(hoverLane_) * 0.37f + static_cast<float>(hoverStep_) * 0.011f + (hoverLength_ ? 0.5f : 0.0f);
    k += static_cast<float>(v.slicerPlanRevision % 997u) * 0.0031f + static_cast<float>(v.heldNotes.count) * 0.71f;
    k += static_cast<float>(ctx_.model.get(ParamId::fillEvery)) * 17.0f + ctx_.model.get(ParamId::fillNow) * 19.0f +
         (v.position.fillLive ? 23.0f : 0.0f) + (v.padEngaged ? 29.0f : 0.0f);
    k += static_cast<float>(v.bpm) * 0.0013f;
    return k;
}

void Grid::draw(visage::Canvas& canvas) {
    drawRuler(canvas);
    if (drum()) {
        drawLaneNames(canvas);
        drawDrumSteps(canvas);
        drawPlayhead(canvas);
        drawGlows(canvas);
        drawPhrase(canvas);
    } else {
        drawSlicer(canvas);
    }
    // The picture explains itself: what is under the pointer.
    if (hoverLane_ >= 0 && hoverStep_ >= 0 && dragMode_ == DragMode::none) {
        const std::string said = describe(hoverLane_, hoverStep_);
        if (!said.empty())
            hba::kit::drawDescription(canvas, ctx_, said, hoverX_, hoverY_, width());
    }
}

void Grid::drawRuler(visage::Canvas& canvas) {
    const int cols = columns();
    const float sw = stepW();
    if (!drum()) {
        caps(canvas, ctx_, "Gate", 0.0f, 0.0f, px(kRulerH), 0.42f, 9.0f);
        for (int c = 0; c < cols; c += 4) {
            const std::string label = std::to_string(c / 4 + 1);
            hba::kit::tabular(canvas, ctx_, label, cellsX() + sw * static_cast<float>(c) + px(3.0f), 0.0f, px(kRulerH),
                              9.0f, c % 16 == 0 ? 0.6f : 0.32f);
        }
        return;
    }
    const int barOffset = fillView() ? patternBars(ctx_.pattern()) - 1 : 0;
    caps(canvas, ctx_, fillView() ? "Fill" : "Bar", 0.0f, 0.0f, px(kRulerH), 0.42f, 9.0f);
    for (int c = 0; c < cols; c += 4) {
        const int bar = c / kStepsPerBar + barOffset + 1;
        const int beat = (c % kStepsPerBar) / 4 + 1;
        const std::string label = beat == 1 ? std::to_string(bar) : std::to_string(bar) + "." + std::to_string(beat);
        hba::kit::tabular(canvas, ctx_, label, cellsX() + sw * static_cast<float>(c) + px(3.0f), 0.0f, px(kRulerH),
                          beat == 1 ? 10.0f : 9.0f, beat == 1 ? 0.75f : 0.32f,
                          beat == 1 ? Weight::medium : Weight::regular);
    }
}

void Grid::drawLaneNames(visage::Canvas& canvas) {
    const auto& t = ctx_.theme;
    const Pattern& pattern = ctx_.pattern();
    bool anySolo = false;
    for (const auto& lane : pattern.lanes)
        anySolo = anySolo || lane.solo;
    for (int lane = 0; lane < kDrumLaneCount; ++lane) {
        const auto li = static_cast<std::size_t>(lane);
        const DrumLane& l = pattern.lanes[li];
        const float y = rowY(lane);
        const bool selected =
            (ctx_.focus == Focus::lanes || (ctx_.focus == Focus::kit && !ctx_.kitBus)) && ctx_.lane == lane;
        const bool audible = !l.muted && (!anySolo || l.solo);
        if (selected) {
            canvas.setColor(t.accent);
            canvas.rectangle(0.0f, y + px(8.0f), px(2.0f), rowH() - px(16.0f));
        }
        text(canvas, ctx_, laneName(ctx_, lane), px(10.0f), y + px(3.0f), px(kCellsX - 52.0f), px(16.0f), 12.0f,
             audible ? (selected ? 1.0f : 0.86f) : 0.36f, selected ? Weight::medium : Weight::regular);
        // The note it plays, its own loop and its pocket, when it has them.
        std::string detail = midiNoteLabel(effectiveLaneMidiNote(ctx_.noteMap(), lane, l.midiNote));
        if (laneLoopSteps(pattern, lane) < patternSteps(pattern))
            detail += "  · " + std::to_string(laneLoopSteps(pattern, lane));
        if (l.offsetMs != 0)
            detail += "  " + grid::pocketLabel(l.offsetMs);
        text(canvas, ctx_, detail, px(10.0f), y + px(18.0f), px(kCellsX - 52.0f), px(12.0f), 9.5f,
             audible ? 0.42f : 0.24f);
        const auto mark = [&](float x, const char* letter, bool on) {
            canvas.setColor(on ? t.inkA(0.92f) : t.inkA(0.08f));
            canvas.roundedRectangle(x, y + px(9.0f), px(16.0f), px(14.0f), px(3.0f));
            hba::kit::text(canvas, ctx_, letter, x, y + px(9.0f), px(16.0f), px(14.0f), 9.0f, on ? 1.0f : 0.45f,
                           Weight::medium, visage::Font::kCenter, on ? t.bg : hba::kit::kInk);
        };
        mark(muteX(), "M", l.muted);
        mark(soloX(), "S", l.solo);
    }
}

// A lit step: one block per hit, each from its hit's time to the next's (the last to the cell's end), as tall as the
// velocity sent. A flam's grace hit is a sliver before the main one. A hit pushed out of its cell starts at the
// cell's edge with a notch on that side.
void Grid::drawBlock(visage::Canvas& canvas, const grid::Cell& cell, const grid::CellTicks& ticks, float x, float w,
                     float y, float h, float alpha, unsigned colour) {
    const float vel = std::clamp(static_cast<float>(cell.velocity) / 127.0f, 0.0f, 1.0f);
    const float bh = std::max(px(5.0f), h * (0.18f + 0.82f * vel));
    const float by = y + h - bh;
    const float r = std::min(px(3.0f), w * 0.2f);
    int mains = 0;
    for (int i = 0; i < ticks.count; ++i)
        mains += ticks.ticks[static_cast<std::size_t>(i)].grace ? 0 : 1;
    // A hit a little outside its cell (a pocket of a millisecond or two) moves into the gap by exactly that much; one
    // pushed further is drawn at the cell's edge with a notch on that side.
    const float slack = std::max(1.0f, (stepW() - w) * 0.5f);
    const auto place = [&](const grid::Tick& tick, bool& notched) {
        const float exact = x + static_cast<float>(tick.beats / 0.25) * w;
        const std::int8_t outside = tick.outside;
        notched = outside != 0 && (exact < x - slack || exact > x + w + slack);
        return std::clamp(exact, x - slack, x + w + slack);
    };
    for (int i = 0; i < ticks.count; ++i) {
        const auto& tick = ticks.ticks[static_cast<std::size_t>(i)];
        bool notched = false;
        const float at = place(tick, notched);
        if (tick.grace) {
            canvas.setColor(hba::ui::colour::withAlpha(colour, alpha * 0.55f));
            canvas.rectangle(at, by + bh * 0.35f, std::max(px(1.5f), w * 0.06f), bh * 0.65f);
            continue;
        }
        // The next main hit, or the cell's end.
        float end = x + w;
        for (int j = i + 1; j < ticks.count; ++j) {
            if (!ticks.ticks[static_cast<std::size_t>(j)].grace) {
                bool unused = false;
                end = place(ticks.ticks[static_cast<std::size_t>(j)], unused) - px(1.5f);
                break;
            }
        }
        const float bw = std::max(px(2.0f), end - at);
        canvas.setColor(hba::ui::colour::withAlpha(colour, alpha * (mains > 1 ? 0.92f : 1.0f)));
        canvas.roundedRectangle(at, by, bw, bh, r);
        // Its onset, bright: where the hit lands.
        canvas.setColor(hba::ui::colour::withAlpha(0xffffffffu, std::min(1.0f, alpha * 1.1f)));
        canvas.rectangle(at, by, std::max(1.0f, px(1.5f)), bh);
        if (notched) { // pushed out of its cell: a notch on the side it went
            const float nx = tick.outside < 0 ? x - px(3.0f) : x + w - px(1.0f);
            canvas.setColor(hba::ui::colour::withAlpha(colour, alpha));
            canvas.rectangle(nx, by + bh * 0.5f - px(3.0f), px(4.0f), px(6.0f));
        }
    }
}

void Grid::drawDrumSteps(visage::Canvas& canvas) {
    const auto& t = ctx_.theme;
    const auto& v = ctx_.model.visuals();
    const GrooveState& groove = ctx_.model.groove();
    const int scene = ctx_.scene();
    const Pattern& pattern = groove.bank.scenes[static_cast<std::size_t>(scene)];
    const Playing p = playingValues(ctx_);
    const int cols = columns();
    const float sw = stepW();
    const float gap = std::min(px(3.0f), sw * 0.12f);
    const bool fill = fillView();
    const bool thisScenePlays = v.activeScene == scene;
    const int liveFillBar = v.playing && thisScenePlays && v.position.fillLive ? v.position.barInPattern : -1;

    // The bars as they play, and when each hit lands.
    grid::View view;
    if (fill) {
        view.bars = 1;
        view.bar[0] = grid::resolveFillView(groove, scene, p.density, p.dynamics, p.velocity);
    } else {
        view = grid::resolveView(groove, scene, p.density, p.dynamics, liveFillBar, p.velocity);
        if (liveFillBar >= 0 && v.position.fillPad) // the Fill pad's ratchets and crescendo, as the engine plays them
            pads::shapeFill(view.bar[static_cast<std::size_t>(liveFillBar)], fillWindowStart(pattern.fill),
                            v.position.padX, v.position.padY);
    }
    const HitTiming timing = grid::tickTimingAtRate(p.swing, v.bpm, p.rate);
    std::array<grid::BarTicks, kMaxPatternBars> ticks{};
    for (int bar = 0; bar < view.bars; ++bar)
        grid::barTicks(pattern, view.bar[static_cast<std::size_t>(bar)], timing, ticks[static_cast<std::size_t>(bar)],
                       grid::shiftBeatsOf(p.shiftMs, timing));

    // The fill window, in Cutline's light: in the fill view, and on a bar whose fill is playing.
    const int fillFrom = fillWindowStart(pattern.fill);
    const auto washFill = [&](int bar) {
        const float x0 = cellsX() + sw * static_cast<float>(bar * kStepsPerBar + fillFrom);
        const float x1 = cellsX() + sw * static_cast<float>((bar + 1) * kStepsPerBar);
        canvas.setColor(t.accentA(0.07f));
        canvas.rectangle(x0, rowY(0) - px(2.0f), x1 - x0, rowH() * kDrumLaneCount + px(4.0f));
        canvas.setColor(t.accentA(0.5f));
        canvas.rectangle(x0, rowY(0) - px(2.0f), x1 - x0, px(1.5f));
    };
    if (fill)
        washFill(0);
    else if (liveFillBar >= 0)
        washFill(liveFillBar);

    for (int c = 0; c <= cols; c += 4) {
        const bool barLine = c % kStepsPerBar == 0;
        vline(canvas, cellsX() + sw * static_cast<float>(c) - px(0.5f), rowY(0), rowH() * kDrumLaneCount,
              std::max(1.0f, px(1.0f)), t.inkA(barLine ? 0.2f : 0.07f));
    }

    for (int lane = 0; lane < kDrumLaneCount; ++lane) {
        const float y = rowY(lane) + px(3.0f);
        const float h = rowH() - px(6.0f);
        const int loop = laneLoopSteps(pattern, lane);
        for (int c = 0; c < cols; ++c) {
            const float x = cellsX() + sw * static_cast<float>(c) + gap * 0.5f;
            const float w = sw - gap;
            const int bar = c / kStepsPerBar;
            const int inBar = c % kStepsPerBar;
            const bool beforeFill = fill && inBar < fillFrom;
            const bool repeat = !fill && c >= loop; // a looped lane's repeat of its first steps
            const bool hovered = hoverLane_ == lane && hoverStep_ == c;
            canvas.setColor(t.inkA(beforeFill ? 0.012f : (hovered ? 0.1f : ((inBar / 4) % 2 == 0 ? 0.045f : 0.03f))));
            canvas.roundedRectangle(x, y, w, h, std::min(px(3.0f), w * 0.2f));

            const auto& rs = view.bar[static_cast<std::size_t>(bar)]
                                 .lanes[static_cast<std::size_t>(lane)][static_cast<std::size_t>(inBar)];
            const grid::Cell cell = fill ? grid::fillCellOf(rs) : grid::cellOf(rs);
            if (cell.look == grid::CellLook::empty)
                continue;
            const float dim = beforeFill ? 0.35f : (repeat ? 0.6f : 1.0f);
            if (cell.look == grid::CellLook::outline) {
                // Written but silent: Density has not reached it, or its lane is muted.
                const Step* stored = grid::stepAt(pattern, fill, lane, c);
                const float vel = stored != nullptr ? static_cast<float>(stored->velocity) / 127.0f : 0.5f;
                const float bh = std::max(px(5.0f), h * (0.18f + 0.82f * vel));
                canvas.setColor(t.inkA(0.3f * dim));
                canvas.roundedRectangle(x + px(0.5f), y + h - bh, w - px(1.0f), bh, std::min(px(3.0f), w * 0.2f));
                canvas.setColor(t.bgA(1.0f));
                canvas.roundedRectangle(x + px(1.5f), y + h - bh + px(1.0f), w - px(3.0f), bh - px(2.0f),
                                        std::min(px(2.0f), w * 0.15f));
                continue;
            }
            unsigned colour = t.ink;
            float alpha = 1.0f;
            switch (cell.look) {
            case grid::CellLook::core:
                alpha = 0.94f;
                break;
            case grid::CellLook::groove:
                alpha = 0.66f;
                break;
            case grid::CellLook::detail:
                alpha = 0.42f;
                break;
            case grid::CellLook::fill:
                colour = t.accent;
                alpha = 1.0f;
                break;
            default:
                break;
            }
            const auto& cellTicks =
                ticks[static_cast<std::size_t>(bar)][static_cast<std::size_t>(lane)][static_cast<std::size_t>(inBar)];
            drawBlock(canvas, cell, cellTicks, x, w, y, h, alpha * dim, colour);
        }
        if (!fill && loop < patternSteps(pattern)) {
            const float lx = cellsX() + sw * static_cast<float>(loop) - px(1.0f);
            canvas.setColor(t.accent);
            canvas.rectangle(lx, rowY(lane) + px(2.0f), px(2.0f), rowH() - px(4.0f));
        }
    }
}

// Where the transport is: a hairline at the exact position, and the step it is in, washed.
void Grid::drawPlayhead(visage::Canvas& canvas) {
    const auto& v = ctx_.model.visuals();
    if (!v.playing || fillView())
        return;
    const auto& t = ctx_.theme;
    const bool here = v.activeScene == ctx_.scene();
    const float sw = stepW();
    // The engine's position is the pattern's clock (the host's less Shift); the hits are drawn where they sound, Shift
    // included, so the playhead is too.
    const Playing p = playingValues(ctx_);
    const double span = static_cast<double>(patternBars(ctx_.pattern())) * 4.0;
    const double shift = grid::shiftBeatsOf(p.shiftMs, grid::tickTimingAtRate(p.swing, v.bpm, p.rate));
    const double at =
        static_cast<double>(v.position.barInPattern) * 4.0 + static_cast<double>(v.position.beatInBar) + shift;
    const auto beat = static_cast<float>(at - std::floor(at / span) * span);
    const float x = cellsX() + beat * 4.0f * sw;
    const int step = std::min(static_cast<int>(beat * 4.0f), static_cast<int>(span * 4.0) - 1);
    canvas.setColor(t.inkA(here ? 0.06f : 0.03f));
    canvas.rectangle(cellsX() + sw * static_cast<float>(step), rowY(0), sw, rowH() * kDrumLaneCount);
    canvas.setColor(here ? t.inkA(0.85f) : t.inkA(0.3f));
    canvas.rectangle(x - px(0.75f), rowY(0) - px(4.0f), px(1.5f), rowH() * kDrumLaneCount + px(8.0f));
}

// The notes the engine sent, lit where they landed (their real, swung, nudged time), fading.
void Grid::drawGlows(visage::Canvas& canvas) {
    const auto& v = ctx_.model.visuals();
    if (glows_.empty() || fillView() || v.activeScene != ctx_.scene())
        return;
    const auto& t = ctx_.theme;
    const int bars = patternBars(ctx_.pattern());
    const float sw = stepW();
    const Playing p = playingValues(ctx_);
    const HitTiming timing = grid::tickTimingAtRate(p.swing, v.bpm, p.rate);
    for (const Glow& g : glows_) {
        const int lane = g.note.lane;
        if (lane < 0 || lane >= kDrumLaneCount)
            continue;
        const float age = (static_cast<float>(ctx_.now) - g.at) / kGlowSeconds;
        const float light = std::clamp(1.0f - age, 0.0f, 1.0f);
        const double scaled = g.note.ppq * static_cast<double>(g.note.rate);
        const auto absBar =
            static_cast<std::int64_t>(std::llround((scaled - static_cast<double>(g.note.beatInBar)) / 4.0));
        const int bar = static_cast<int>(((absBar % bars) + bars) % bars);
        // Its time on the pattern's clock, and Shift, wrapped into the pattern span as drawPlayhead does.
        const double span = static_cast<double>(bars) * 4.0;
        const double shift = grid::shiftBeatsOf(p.shiftMs, timing);
        const double at = static_cast<double>(bar) * 4.0 + static_cast<double>(g.note.beatInBar) + shift;
        const auto beat = static_cast<float>(at - std::floor(at / span) * span);
        const float x = cellsX() + beat * 4.0f * sw;
        const float vel = static_cast<float>(g.note.velocity) / 127.0f;
        const float h = (rowH() - px(6.0f)) * (0.18f + 0.82f * vel);
        const float y = rowY(lane) + rowH() - px(3.0f) - h;
        const float w = std::max(px(3.0f), std::min(sw * 0.5f, px(10.0f)));
        canvas.setColor(t.accentA(0.55f * light));
        canvas.roundedRectangle(x - px(2.0f), y - px(2.0f), w + px(4.0f), h + px(4.0f), px(3.0f));
        canvas.setColor(hba::ui::colour::withAlpha(0xffffffffu, light));
        canvas.rectangle(x, y, px(2.0f), h);
    }
}

// The phrase: the run of host bars that holds the playing bar (8, or 16 when Fill is every 16), each with the pattern
// bar that plays there; the bars that fill in Cutline's light; the playing bar lit with its progress.
void Grid::drawPhrase(visage::Canvas& canvas) {
    const auto& t = ctx_.theme;
    const auto& v = ctx_.model.visuals();
    grid::PhraseInput in;
    in.playing = v.playing;
    in.absBar = v.position.absBar;
    in.patternBars = patternBars(
        v.playing
            ? ctx_.model.groove().bank.scenes[static_cast<std::size_t>(std::clamp(v.activeScene, 0, kSceneCount - 1))]
            : ctx_.pattern());
    in.fillEvery = kFillEveryBars[static_cast<std::size_t>(
        std::clamp(static_cast<int>(ctx_.model.get(ParamId::fillEvery) + 0.5f), 0, 4))];
    const Params played = ctx_.model.playedParams();
    const bool fillPad = v.padEngaged && played.choice(ParamId::padProgram) == static_cast<int>(PadProgram::fill);
    in.fillNow = played.on(ParamId::fillNow) || fillPad;
    in.pendingScene = v.pendingScene;
    in.pendingOnBar =
        static_cast<int>(ctx_.model.get(ParamId::sceneQuantize) + 0.5f) == static_cast<int>(Quantize::oneBar);
    const grid::Phrase phrase = grid::phraseOf(in);
    const float y = px(kPhraseY);
    const float h = px(kPhraseH);
    caps(canvas, ctx_, "Phrase", px(10.0f), y, h, 0.42f, 9.0f);
    const float cell = cellsW() / static_cast<float>(phrase.length);
    for (int i = 0; i < phrase.length; ++i) {
        const auto& b = phrase.bars[static_cast<std::size_t>(i)];
        const bool fills = b.fill || (b.playing && v.position.fillLive);
        const float x = cellsX() + cell * static_cast<float>(i) + px(1.0f);
        const float w = cell - px(2.0f);
        canvas.setColor(fills ? t.accentA(b.playing ? 0.75f : 0.32f) : t.inkA(b.playing ? 0.22f : 0.06f));
        canvas.roundedRectangle(x, y + px(2.0f), w, h - px(4.0f), px(2.0f));
        if (b.playing) {
            const float progress = std::clamp(v.position.beatInBar / 4.0f, 0.0f, 1.0f);
            canvas.setColor(t.inkA(0.9f));
            canvas.rectangle(x, y + h - px(2.0f), w * progress, px(1.5f));
        }
        std::string label = std::to_string(b.absBar + 1);
        if (in.patternBars > 1)
            label += " · " + std::to_string(b.patternBar + 1);
        if (b.pendingScene >= 0)
            label += " → " + std::string(choices::scene[static_cast<std::size_t>(b.pendingScene)]);
        hba::kit::tabular(canvas, ctx_, label, x + px(4.0f), y, h, 8.5f, b.playing ? 0.95f : 0.4f);
    }
}

// MIDI Slicer: the gate strip (literal steps, up to 32), and under it the phrase the held notes make through it, one
// row per pitch, as the engine compiled it.
void Grid::drawSlicer(visage::Canvas& canvas) {
    const auto& t = ctx_.theme;
    const auto& v = ctx_.model.visuals();
    const GrooveBank& bank = ctx_.model.groove().bank;
    const int length = std::clamp(static_cast<int>(bank.slicerLength), 1, kMaxSlicerSteps);
    const float sw = stepW();
    const Playing p = playingValues(ctx_);
    const HitTiming timing = grid::tickTimingAtRate(p.swing, v.bpm, p.rate);
    caps(canvas, ctx_, "Gate", px(10.0f), gateY(), px(16.0f), 0.42f, 9.0f);
    text(canvas, ctx_, std::to_string(length) + " steps", px(10.0f), gateY() + px(16.0f), px(kCellsX - 20.0f),
         px(14.0f), 10.5f, 0.5f);
    const int playStep =
        v.playing ? (v.position.barInPattern * kStepsPerBar + v.position.stepInBar) % std::max(1, length) : -1;
    for (int st = 0; st < kMaxSlicerSteps; ++st) {
        const float gap = std::min(px(3.0f), sw * 0.12f);
        const float x = cellsX() + sw * static_cast<float>(st) + gap * 0.5f;
        const float w = sw - gap;
        const float y = gateY() + px(3.0f);
        const float h = gateH() - px(6.0f);
        const bool inside = st < length;
        const bool hovered = hoverLane_ == kSlicerRow && hoverStep_ == st;
        canvas.setColor(t.inkA(!inside ? 0.012f : (hovered ? 0.1f : (st == playStep ? 0.09f : 0.04f))));
        canvas.roundedRectangle(x, y, w, h, std::min(px(3.0f), w * 0.2f));
        if (!inside)
            continue;
        const Step& step = bank.slicerSteps[static_cast<std::size_t>(st)];
        if (!step.on())
            continue;
        grid::Cell cell;
        cell.look = grid::CellLook::core;
        cell.velocity = applyDynamics(step.velocity, p.dynamics, p.velocity);
        drawBlock(canvas, cell, grid::slicerTicks(step, st, timing), x, w, y, h, 0.92f, t.ink);
    }
    // The gate's length: drag its end.
    const float hx = slicerEndX();
    canvas.setColor(hoverLength_ || dragMode_ == DragMode::slicerLength ? t.accent : t.accentA(0.7f));
    canvas.rectangle(hx - px(1.0f), gateY() - px(2.0f), px(2.0f), gateH() + px(4.0f));

    // The phrase, as compiled.
    const float ry = rollY();
    const float rh = rollH();
    hline(canvas, cellsX(), ry - px(6.0f), cellsW(), std::max(1.0f, px(1.0f)), t.inkA(0.08f));
    const auto slicerStyle =
        static_cast<SlicerStyle>(std::clamp(static_cast<int>(ctx_.model.get(ParamId::slicerStyle) + 0.5f), 0, 4));
    if (slicerStyle == SlicerStyle::clipSlice) {
        const std::string line = v.capturedClipCount > 0
                                     ? std::to_string(v.capturedClipCount) + " notes captured from the last two bars"
                                     : "Play a clip into Cutline: it slices the last two bars it heard";
        text(canvas, ctx_, line, cellsX(), ry + rh * 0.5f - px(10.0f), cellsW(), px(20.0f), 12.0f, 0.5f,
             Weight::regular, visage::Font::kCenter);
        return;
    }
    if (v.heldNotes.count <= 0) {
        text(canvas, ctx_, "Hold a chord: it plays through the gate", cellsX(), ry + rh * 0.5f - px(10.0f), cellsW(),
             px(20.0f), 12.0f, 0.5f, Weight::regular, visage::Font::kCenter);
        return;
    }
    int lo = 127, hi = 0;
    for (int i = 0; i < v.heldNotes.count; ++i) {
        lo = std::min(lo, static_cast<int>(v.heldNotes.notes[static_cast<std::size_t>(i)]));
        hi = std::max(hi, static_cast<int>(v.heldNotes.notes[static_cast<std::size_t>(i)]));
    }
    const int span = std::max(12, hi - lo + 4);
    const double phraseBeats = std::max(1.0e-6, v.slicerPlan.phraseBeats);
    for (int i = 0; i < v.heldNotes.count; ++i) {
        const int note = v.heldNotes.notes[static_cast<std::size_t>(i)];
        const float frac = static_cast<float>(note - (lo - 2)) / static_cast<float>(span);
        const float y = ry + (1.0f - std::clamp(frac, 0.0f, 1.0f)) * (rh - px(10.0f));
        text(canvas, ctx_, midiNoteLabel(note), px(10.0f), y - px(4.0f), px(kCellsX - 20.0f), px(14.0f), 10.0f, 0.55f);
    }
    for (int i = 0; i < v.slicerPlan.noteCount; ++i) {
        const SlicerNote& n = v.slicerPlan.notes[static_cast<std::size_t>(i)];
        const float x0 = cellsX() + static_cast<float>(n.beat / phraseBeats) * cellsW();
        const float nw = std::max(px(3.0f), static_cast<float>(n.durBeats / phraseBeats) * cellsW());
        const float frac = static_cast<float>(static_cast<int>(n.note) - (lo - 2)) / static_cast<float>(span);
        const float y = ry + (1.0f - std::clamp(frac, 0.0f, 1.0f)) * (rh - px(10.0f));
        const float vel = static_cast<float>(n.velocity) / 127.0f;
        canvas.setColor(t.inkA(0.35f + 0.6f * vel));
        canvas.roundedRectangle(x0, y, nw, px(7.0f), px(2.0f));
    }
    if (v.playing) {
        const double beat =
            std::fmod(static_cast<double>(v.position.barInPattern) * 4.0 + static_cast<double>(v.position.beatInBar),
                      phraseBeats);
        const float x = cellsX() + static_cast<float>(beat / phraseBeats) * cellsW();
        canvas.setColor(t.inkA(0.8f));
        canvas.rectangle(x - px(0.75f), ry - px(4.0f), px(1.5f), rh + px(4.0f));
    }
}

// What the step under the pointer does: "Snare · 2.1 · Core · vel 118 · 12 ms late".
std::string Grid::describe(int lane, int step) const {
    if (lane == kSlicerRow) {
        const GrooveBank& bank = ctx_.model.groove().bank;
        if (step >= static_cast<int>(bank.slicerLength))
            return "Past the gate's end: drag its end to lengthen it";
        const Step& s = bank.slicerSteps[static_cast<std::size_t>(step)];
        if (!s.on())
            return "Gate step " + std::to_string(step + 1) + " · click to open it";
        std::string out = "Gate step " + std::to_string(step + 1) + " · " + velocityText(s.velocity);
        if (s.ratchet > 1)
            out += " · ×" + std::to_string(s.ratchet);
        if (s.flam)
            out += " · strummed";
        return out;
    }
    const Pattern& pattern = ctx_.pattern();
    const bool fill = fillView();
    const int bar = fill ? patternBars(pattern) - 1 : step / kStepsPerBar;
    const int inBar = step % kStepsPerBar;
    char where[24];
    std::snprintf(where, sizeof where, "%d.%d.%d", bar + 1, inBar / 4 + 1, inBar % 4 + 1);
    std::string out = laneName(ctx_, lane) + " · " + where;
    const Step* s = grid::stepAt(pattern, fill, lane, step);
    if (s == nullptr)
        return fill ? out + " · before the fill: the pattern plays here" : out;
    if (!s->on())
        return out + (fill ? " · click to draw a fill hit" : " · click to draw");
    const Playing p = playingValues(ctx_);
    const auto& v = ctx_.model.visuals();
    if (!fill)
        out += std::string(" · ") + (s->layer == Layer::core     ? "Core"
                                     : s->layer == Layer::groove ? "Groove"
                                                                 : "Detail");
    // As it plays: resolve its bar and time it, exactly as the grid draws it.
    const GrooveState& groove = ctx_.model.groove();
    ResolvedBar resolved;
    if (fill) {
        resolved = grid::resolveFillView(groove, ctx_.scene(), p.density, p.dynamics, p.velocity);
    } else {
        resolveBar(pattern, groove.maps[static_cast<std::size_t>(ctx_.scene())], bar,
                   {p.density, p.dynamics, false, p.velocity}, resolved);
    }
    const ResolvedStep& r = resolved.lanes[static_cast<std::size_t>(lane)][static_cast<std::size_t>(inBar)];
    if (r.velocity == 0)
        return out + " · silent at this Density";
    out += " · " + velocityText(r.velocity);
    if (r.ratchet > 1)
        out += " · ×" + std::to_string(r.ratchet);
    if (r.flam)
        out += " · flam";
    grid::BarTicks ticks{};
    const HitTiming timing = grid::tickTimingAtRate(p.swing, v.bpm, p.rate);
    grid::barTicks(pattern, resolved, timing, ticks, grid::shiftBeatsOf(p.shiftMs, timing));
    const auto& cell = ticks[static_cast<std::size_t>(lane)][static_cast<std::size_t>(inBar)];
    for (int i = 0; i < cell.count; ++i) {
        const auto& tick = cell.ticks[static_cast<std::size_t>(i)];
        if (tick.grace)
            continue;
        // The tick's place in its cell, back in milliseconds from the straight grid at this tempo and rate.
        const double beats = tick.beats;
        const double ms = beats * 60000.0 / (std::max(20.0, v.bpm) * std::max(0.25, p.rate));
        char late[32];
        if (std::abs(ms) < 0.5)
            std::snprintf(late, sizeof late, " · on the grid");
        else
            std::snprintf(late, sizeof late, " · %.0f ms %s", std::abs(ms), ms > 0.0 ? "late" : "early");
        out += late;
        break;
    }
    return out;
}

void Grid::mouseMove(const visage::MouseEvent& e) {
    int lane = -1, step = -1;
    hoverX_ = e.position.x;
    hoverY_ = e.position.y;
    hoverLength_ = !drum() && std::abs(e.position.x - slicerEndX()) <= px(6.0f) && e.position.y >= gateY() &&
                   e.position.y <= gateY() + gateH();
    if (!hoverLength_ && cellAt(e.position.x, e.position.y, lane, step)) {
        hoverLane_ = lane;
        hoverStep_ = step;
    } else {
        hoverLane_ = hoverStep_ = -1;
    }
    setCursorStyle(hoverLength_ ? visage::MouseCursor::HorizontalResize : visage::MouseCursor::Arrow);
    redraw();
}

void Grid::mouseExit(const visage::MouseEvent&) {
    hoverLane_ = hoverStep_ = -1;
    hoverLength_ = false;
    redraw();
}

void Grid::mouseDown(const visage::MouseEvent& e) {
    // A second button during a drag is ignored; the drag ends on the release of the one that began it.
    if (dragMode_ != DragMode::none)
        return;
    const float mx = e.position.x, my = e.position.y;
    closeGesture();
    dragLane_ = dragStep_ = -1;
    gesture_.begin(mx, my);
    button_ = e.button_id;
    const int scene = ctx_.scene();
    const auto si = static_cast<std::size_t>(scene);

    if (!drum()) {
        if (std::abs(mx - slicerEndX()) <= px(6.0f) && my >= gateY() && my <= gateY() + gateH()) {
            openGesture();
            dragMode_ = DragMode::slicerLength;
            return;
        }
        int lane = -1, step = -1;
        if (!cellAt(mx, my, lane, step) || step >= static_cast<int>(ctx_.model.groove().bank.slicerLength))
            return;
        const Step pressed = ctx_.model.groove().bank.slicerSteps[static_cast<std::size_t>(step)];
        if (e.shouldTriggerPopup()) {
            showStepMenu(kSlicerRow, step);
            return;
        }
        if (e.isAltDown()) {
            if (!pressed.on())
                return;
            openGesture();
            dragMode_ = DragMode::nudge;
            dragLane_ = kSlicerRow;
            dragStep_ = step;
            dragBaseNudge_ = pressed.nudge;
            return;
        }
        if (e.isShiftDown()) {
            edit([&](GrooveBank& b) {
                Step& s = b.slicerSteps[static_cast<std::size_t>(step)];
                if (!s.on())
                    s = slicerHit();
                return grid::cycleRatchet(s);
            });
            return;
        }
        openGesture();
        dragLane_ = kSlicerRow;
        dragStep_ = step;
        if (pressed.on()) {
            dragMode_ = DragMode::litPress;
            dragBaseVel_ = pressed.velocity;
        } else {
            dragMode_ = DragMode::paintOn;
            edit([&](GrooveBank& b) { return paintAt(b, kSlicerRow, step); });
        }
        return;
    }

    const int rowLane = laneAtY(my);
    if (rowLane < 0)
        return;
    const auto li = static_cast<std::size_t>(rowLane);
    // The lane names: mute, solo, the lane's menu, or the lane's page.
    if (mx < cellsX()) {
        if (e.shouldTriggerPopup()) {
            showLaneMenu(rowLane);
            return;
        }
        if (inMute(mx) || inSolo(mx)) {
            const bool mute = inMute(mx);
            edit([&](GrooveBank& b) {
                DrumLane& l = b.scenes[si].lanes[li];
                (mute ? l.muted : l.solo) = !(mute ? l.muted : l.solo);
                return true;
            });
            return;
        }
        // A lane's name opens its drum, or keeps the Lanes page on it if that is showing.
        ctx_.selectLane(rowLane);
        ctx_.kitBus = false;
        ctx_.setFocus(ctx_.focus == Focus::lanes ? Focus::lanes : Focus::kit);
        return;
    }

    int lane = -1, step = -1;
    if (!cellAt(mx, my, lane, step))
        return;
    const Pattern& pattern = ctx_.model.groove().bank.scenes[si];
    const bool fill = fillView();
    const Step* target = grid::stepAt(pattern, fill, lane, step);
    if (target == nullptr)
        return;
    if (e.shouldTriggerPopup()) {
        showStepMenu(lane, step);
        return;
    }
    if (e.isAltDown()) { // Option: drag a lit step to nudge it, click it to toggle its flam
        if (!target->on())
            return;
        openGesture();
        dragMode_ = DragMode::nudge;
        dragLane_ = lane;
        dragStep_ = step;
        dragBaseNudge_ = target->nudge;
        return;
    }
    if (e.isShiftDown()) {
        const Layer brush = ctx_.brush;
        edit([&](GrooveBank& b) {
            Pattern& p = b.scenes[si];
            Step* s = grid::stepAt(p, fill, lane, step);
            if (s == nullptr)
                return false;
            if (!s->on())
                grid::paintStep(p, fill, lane, step, brush);
            return grid::cycleRatchet(*s);
        });
        return;
    }
    openGesture();
    dragLane_ = lane;
    dragStep_ = step;
    if (target->on()) {
        dragMode_ = DragMode::litPress; // erase or velocity, decided by the first axis it moves along
        dragBaseVel_ = target->velocity;
    } else {
        dragMode_ = DragMode::paintOn;
        edit([&](GrooveBank& b) { return paintAt(b, lane, step); });
    }
}

void Grid::mouseDrag(const visage::MouseEvent& e) {
    if (dragMode_ == DragMode::none)
        return;
    const float mx = e.position.x, my = e.position.y;
    hoverX_ = mx;
    hoverY_ = my;

    if (dragMode_ == DragMode::slicerLength) {
        const auto next = static_cast<std::uint8_t>(
            std::clamp(static_cast<int>(std::lround((mx - cellsX()) / stepW())), 1, kMaxSlicerSteps));
        edit([&](GrooveBank& b) {
            if (b.slicerLength == next)
                return false;
            b.slicerLength = next;
            return true;
        });
        return;
    }
    if (dragMode_ == DragMode::nudge) {
        if (!gesture_.move(mx, my, px(4.0f)))
            return; // still a click: its release toggles the flam
        const int nudge = grid::nudgeFromDrag(dragBaseNudge_, mx - gesture_.startX(), px(grid::kNudgeDragPx));
        edit([&](GrooveBank& b) {
            Step* s = editableStep(b, dragLane_, dragStep_);
            return s != nullptr && grid::setStepNudge(*s, nudge);
        });
        return;
    }
    if (dragMode_ == DragMode::litPress) {
        if (!gesture_.move(mx, my, px(4.0f)))
            return;
        if (gesture_.axis() == grid::Axis::horizontal) {
            // Erase: the pressed step goes off now, and every lit step the pointer passes on this lane after it.
            dragMode_ = DragMode::erase;
            edit([&](GrooveBank& b) { return eraseAt(b, dragLane_, dragStep_); });
        } else {
            dragMode_ = DragMode::velocity;
        }
    }
    if (dragMode_ == DragMode::velocity) {
        const float dy = (gesture_.startY() - my) / ctx_.scale;
        const int velocity = dragBaseVel_ + static_cast<int>(std::lround(dy * 1.4f));
        edit([&](GrooveBank& b) {
            Step* s = editableStep(b, dragLane_, dragStep_);
            return s != nullptr && grid::setStepVelocity(*s, velocity);
        });
        return;
    }
    if (dragMode_ == DragMode::paintOn || dragMode_ == DragMode::erase) {
        // Paint and erase stay on the pressed lane and touch every step between the last position and this one, so a
        // fast drag misses none.
        const int step = dragColumn(mx);
        if (step == dragStep_ || dragStep_ < 0)
            return;
        const int from = dragStep_;
        dragStep_ = step;
        const bool paint = dragMode_ == DragMode::paintOn;
        const int dir = step > from ? 1 : -1;
        edit([&](GrooveBank& b) {
            bool changed = false;
            for (int st = from + dir;; st += dir) {
                changed = (paint ? paintAt(b, dragLane_, st) : eraseAt(b, dragLane_, st)) || changed;
                if (st == step)
                    break;
            }
            return changed;
        });
    }
}

void Grid::mouseUp(const visage::MouseEvent& e) {
    if (e.button_id != button_ && button_ != visage::kMouseButtonNone)
        return; // the release of a second button: the drag goes on
    // A press released in place: on a lit step it switches the step off; with Option it toggles the flam. A drag never
    // does either, even one that returns to where it started. A cancelled release (the window lost focus) changes
    // nothing.
    const bool click = !gesture_.move(e.position.x, e.position.y, px(4.0f));
    if (click && !e.isCancelled() && (dragMode_ == DragMode::litPress || dragMode_ == DragMode::nudge)) {
        const bool flam = dragMode_ == DragMode::nudge;
        const int lane = dragLane_;
        const int step = dragStep_;
        edit([&](GrooveBank& b) {
            Step* s = editableStep(b, lane, step);
            if (s == nullptr || !s->on())
                return false; // already off, perhaps cleared by the host: never light it
            if (flam)
                return grid::toggleFlam(*s);
            *s = {};
            return true;
        });
    }
    dragMode_ = DragMode::none;
    dragLane_ = dragStep_ = -1;
    button_ = visage::kMouseButtonNone;
    closeGesture();
    redraw();
}

void Grid::showStepMenu(int lane, int step) {
    const bool slicer = lane == kSlicerRow;
    const bool fill = fillView();
    const GrooveBank& bank = ctx_.model.groove().bank;
    const Step* stored =
        slicer ? &bank.slicerSteps[static_cast<std::size_t>(step)] : grid::stepAt(ctx_.pattern(), fill, lane, step);
    const Step now = stored != nullptr ? *stored : Step{};
    visage::PopupMenu menu;
    if (!slicer && !fill) { // a fill step has no layer: if it is drawn, it sounds
        const auto layer = [&](Layer l, const char* name) {
            menu.addOption(20 + static_cast<int>(l), name).select(now.on() && now.layer == l);
        };
        layer(Layer::core, "Core");
        layer(Layer::groove, "Groove");
        layer(Layer::detail, "Detail");
        menu.addBreak();
    }
    const std::array<const char*, 4> hits{"One hit", "Ratchet ×2", "Ratchet ×3", "Ratchet ×4"};
    for (int i = 0; i < static_cast<int>(hits.size()); ++i)
        menu.addOption(i + 1, hits[static_cast<std::size_t>(i)]).select(now.on() && now.ratchet == i + 1);
    menu.addBreak();
    menu.addOption(10, slicer ? "Strum the chord" : "Flam").select(now.on() && now.flam);
    if (!slicer) {
        menu.addOption(11, "Nudge early");
        menu.addOption(12, "Nudge late");
        menu.addOption(14, "On the grid").select(now.on() && now.nudge == 0);
    }
    menu.addBreak();
    menu.addOption(13, "Clear step");
    const Layer brush = ctx_.brush;
    const int scene = ctx_.scene();
    menu.onSelection() += [this, lane, step, fill, brush, scene, slicer](int choice) {
        edit([&](GrooveBank& bank) {
            Step* s = nullptr;
            if (slicer) {
                if (step >= static_cast<int>(bank.slicerLength))
                    return false;
                s = &bank.slicerSteps[static_cast<std::size_t>(step)];
            } else {
                s = grid::stepAt(bank.scenes[static_cast<std::size_t>(scene)], fill, lane, step);
            }
            if (s == nullptr)
                return false;
            if (choice == 13) {
                if (!s->on())
                    return false;
                *s = {};
                return true;
            }
            if (!s->on()) { // every other choice needs a lit step: light it as a new step, with the brush
                if (slicer)
                    *s = slicerHit();
                else
                    grid::paintStep(bank.scenes[static_cast<std::size_t>(scene)], fill, lane, step, brush);
            }
            if (choice >= 1 && choice <= 4)
                s->ratchet = static_cast<std::uint8_t>(choice);
            else if (choice == 10)
                s->flam = !s->flam;
            else if (choice == 11)
                s->nudge = static_cast<std::int8_t>(std::clamp(static_cast<int>(s->nudge) - 6, -24, 24));
            else if (choice == 12)
                s->nudge = static_cast<std::int8_t>(std::clamp(static_cast<int>(s->nudge) + 6, -24, 24));
            else if (choice == 14)
                s->nudge = 0;
            else if (choice >= 20 && choice <= 22)
                s->layer = static_cast<Layer>(choice - 20);
            return true;
        });
    };
    ctx_.showMenu(menu, *this);
}

void Grid::showLaneMenu(int lane) {
    const int scene = ctx_.scene();
    const DrumLane& current = ctx_.pattern().lanes[static_cast<std::size_t>(lane)];
    visage::PopupMenu menu;
    menu.addOption(1, "Follow the pattern").select(current.length == 0);
    for (const int n : {3, 5, 6, 7, 12})
        menu.addOption(100 + n, std::to_string(n) + "-step loop").select(current.length == n);
    menu.addBreak();
    for (std::size_t i = 0; i < grid::kPocketChoicesMs.size(); ++i) {
        const int ms = grid::kPocketChoicesMs[i];
        const std::string label = ms == 0 ? "On the grid" : grid::pocketLabel(ms) + (ms < 0 ? " early" : " late");
        menu.addOption(30 + static_cast<int>(i), label).select(current.offsetMs == ms);
    }
    menu.addBreak();
    menu.addOption(20, "Reset lane");
    menu.onSelection() += [this, lane, scene](int choice) {
        edit([&](GrooveBank& bank) {
            Pattern& p = bank.scenes[static_cast<std::size_t>(scene)];
            DrumLane& l = p.lanes[static_cast<std::size_t>(lane)];
            if (choice == 1) {
                if (l.length == 0)
                    return false;
                l.length = 0;
                return true;
            }
            if (choice > 100)
                return grid::setLaneLength(p, lane, choice - 100);
            if (choice == 20) {
                if (l == DrumLane{})
                    return false;
                l = DrumLane{};
                return true;
            }
            if (choice >= 30 && choice < 30 + static_cast<int>(grid::kPocketChoicesMs.size()))
                return grid::setLanePocket(p, lane, grid::kPocketChoicesMs[static_cast<std::size_t>(choice - 30)]);
            return false;
        });
    };
    ctx_.showMenu(menu, *this);
}

// The stage: the scene letters and the grid's tools along the top, the grid, the stations and the drag-out corner.

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{{"Groove", Focus::groove},
                                                        {"Fill", Focus::fill},
                                                        {"Lanes", Focus::lanes},
                                                        {"Kit", Focus::kit},
                                                        {"Play", Focus::play},
                                                        {"Slicer", Focus::slicer},
                                                        {"Output", Focus::output}}};

// What each station is doing, in a few words.
std::string stationValue(const Context& ctx, Focus f) {
    const Params played = ctx.model.playedParams();
    char out[64];
    switch (f) {
    case Focus::groove:
        std::snprintf(out, sizeof out, "%d%%  ·  Swing %d%%",
                      static_cast<int>(std::lround(played[ParamId::density] * 100.0f)),
                      static_cast<int>(std::lround(played[ParamId::swing] * 100.0f)));
        return out;
    case Focus::fill: {
        const int every = static_cast<int>(ctx.model.get(ParamId::fillEvery) + 0.5f);
        if (ctx.model.get(ParamId::fillNow) >= 0.5f)
            return "Every bar, now";
        return every == 0 ? std::string("Off") : "Every " + choiceOf(ctx, ParamId::fillEvery);
    }
    case Focus::lanes:
        return laneName(ctx, ctx.lane) + "  ·  " +
               midiNoteLabel(effectiveLaneMidiNote(ctx.noteMap(), ctx.lane,
                                                   ctx.pattern().lanes[static_cast<std::size_t>(ctx.lane)].midiNote));
    case Focus::kit:
        return kitStationValue(ctx);
    case Focus::play:
        return choiceOf(ctx, ParamId::padProgram);
    case Focus::slicer:
        return ctx.mode() == EngineMode::slicer ? choiceOf(ctx, ParamId::slicerStyle) : std::string("Off");
    case Focus::output:
        return choiceOf(ctx, ParamId::noteMap);
    default:
        return {};
    }
}

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx)
        : Panel(ctx), grid_(add<Grid>(ctx)),
          sources_(add<hba::kit::SourceStrip>(ctx, std::vector<int>{static_cast<int>(ModSource::motion1),
                                                                    static_cast<int>(ModSource::motion2),
                                                                    hba::kit::kNoSource})),
          bars_(add<hba::kit::ChoiceRow>(
              ctx,
              [&ctx] {
                  return ctx.fillView ? std::vector<std::string>{"1", "2", "4 beats"}
                                      : std::vector<std::string>{"1", "2", "4 bars"};
              },
              [&ctx] {
                  const Pattern& p = ctx.pattern();
                  const int n = ctx.fillView ? (kStepsPerBar - fillWindowStart(p.fill)) / 4 : patternBars(p);
                  return n >= 4 ? 2 : n - 1;
              },
              [this](int i) { setLength(i == 2 ? 4 : i + 1); }, 12.0f, 12.0f)),
          view_(add<hba::kit::ChoiceRow>(
              ctx, [] { return std::vector<std::string>{"Pattern", "Fill"}; }, [&ctx] { return ctx.fillView ? 1 : 0; },
              [&ctx](int i) { ctx.fillView = i == 1; }, 12.0f, 12.0f)),
          brush_(add<hba::kit::ChoiceRow>(
              ctx, [] { return std::vector<std::string>{"Core", "Groove", "Detail"}; },
              [&ctx] { return static_cast<int>(ctx.brush); },
              [&ctx](int i) { ctx.brush = static_cast<Layer>(std::clamp(i, 0, 2)); }, 12.0f, 12.0f)),
          vary_(add<hba::kit::TextButton>(
              ctx, "Vary", [this] { varyPattern(); }, 11.5f)),
          clone_(add<hba::kit::TextButton>(
              ctx, "Copy to next", [this] { cloneScene(); }, 11.5f)),
          clear_(add<hba::kit::TextButton>(
              ctx, "Clear", [this] { clearScene(); }, 11.5f)),
          library_(add<hba::kit::TextButton>(
              ctx, "Patterns", [this] { showLibrary(); }, 11.5f)),
          midi_(add<hba::kit::DragOut>(
              ctx, "MIDI", [&ctx] { return status(ctx, ExportKind::midi); },
              [&ctx] { ctx.model.renderExport(ExportKind::midi); },
              [&ctx] { ctx.model.dragExport(ExportKind::midi); })),
          wav_(add<hba::kit::DragOut>(
              ctx, "WAV", [&ctx] { return status(ctx, ExportKind::wav); },
              [&ctx] { ctx.model.renderExport(ExportKind::wav); }, [&ctx] { ctx.model.dragExport(ExportKind::wav); })) {
        setName("Stage");
    }

    void resized() override {
        layoutHeader();
        grid_.setBounds(px(kX), px(kGridY), px(kRight - kX), px(kGridH));
        sources_.setBounds(px(1056.0f), px(kHeaderY), px(184.0f), px(kHeaderH - 2.0f));
        midi_.setBounds(px(948.0f), px(kStationY + 8.0f), px(128.0f), px(32.0f));
        wav_.setBounds(px(1092.0f), px(kStationY + 8.0f), px(128.0f), px(32.0f));
    }

    void tick() override {
        bool moving = false;
        for (std::size_t i = 0; i < stations_.size(); ++i) {
            stations_[i].target = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            moving = stations_[i].step(context_.dt, 0.05f) || moving;
        }
        const auto& v = context_.model.visuals();
        const bool drum = context_.mode() == EngineMode::drum;
        const bool fill = drum && context_.fillView;
        if (drum != lastDrum_ || fill != lastFill_) {
            lastDrum_ = drum;
            lastFill_ = fill;
            layoutHeader();
        }
        float key = static_cast<float>(context_.focus) * 7.0f + static_cast<float>(v.activeScene) * 3.0f +
                    static_cast<float>(v.pendingScene) * 5.0f + static_cast<float>(context_.scene()) * 11.0f +
                    (v.playing ? 0.5f : 0.0f) + static_cast<float>(context_.lane) * 13.0f +
                    (context_.kitBus ? 0.25f : 0.0f) +
                    context_.model.get(voiceParam(context_.lane, kit::Field::engine)) * 17.0f +
                    context_.model.get(ParamId::busFilter) * 19.0f;
        const Params played = context_.model.playedParams();
        for (ParamId id : {ParamId::density, ParamId::swing, ParamId::fillEvery, ParamId::fillNow, ParamId::padProgram,
                           ParamId::slicerStyle, ParamId::engineMode, ParamId::noteMap})
            key += played[id] * (static_cast<float>(id) + 1.0f);
        const GrooveBank& bank = context_.model.groove().bank;
        int emptyMask = 0;
        for (int s = 0; s < kSceneCount; ++s)
            if (bank.scenes[static_cast<std::size_t>(s)] == Pattern{})
                emptyMask |= 1 << s;
        key += static_cast<float>(emptyMask) * 31.0f;
        const Pattern& pat = bank.scenes[static_cast<std::size_t>(context_.scene())];
        for (int l = 0; l < kDrumLaneCount; ++l)
            key +=
                static_cast<float>(pat.lanes[static_cast<std::size_t>(l)].midiNote) * static_cast<float>(l + 1) * 0.13f;
        // A pending switch pulses.
        if (v.pendingScene >= 0)
            key += std::floor(static_cast<float>(context_.now) * 4.0f) * 0.001f;
        if (moving || key != key_)
            redraw();
        key_ = key;
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = context_.theme;
        canvas.setColor(visage::Brush::radial(visage::Gradient(t.accentA(0.045f), t.accentA(0.0f)),
                                              {px(640.0f), px(220.0f)}, px(760.0f), px(300.0f)));
        canvas.rectangle(0.0f, 0.0f, width(), height());
        drawScenes(canvas);
        caps(canvas, context_, "Motion", px(1056.0f) - px(54.0f), px(kHeaderY + 8.0f), px(12.0f), 0.42f);
        drawStations(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int at = stationAt(e.position.x, e.position.y);
        const int scene = sceneAt(e.position.x, e.position.y);
        if (at != hover_ || scene != hoverScene_) {
            hover_ = at;
            hoverScene_ = scene;
            setCursorStyle(at >= 0 || scene >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hover_ = hoverScene_ = -1;
        setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int at = stationAt(e.position.x, e.position.y);
        if (at >= 0) {
            context_.setFocus(kStations[static_cast<std::size_t>(at)].focus);
            return;
        }
        const int scene = sceneAt(e.position.x, e.position.y);
        if (scene >= 0 && !e.shouldTriggerPopup()) {
            context_.settle(ParamId::scene);
            context_.model.begin(ParamId::scene);
            context_.model.set(ParamId::scene, static_cast<float>(scene));
            context_.model.end(ParamId::scene);
        }
    }

  private:
    static hba::kit::DragOut::Status status(Context& ctx, ExportKind kind) {
        hba::kit::DragOut::Status s;
        const auto state = ctx.model.exportState(kind);
        s.ready = state == ExportState::ready;
        s.failed = state == ExportState::failed; // never `working`: the render is done before the click returns
        // The clip's bars as the file has them: the pattern, or the fill's cycle with it (clipBars).
        const int bars = clipBars(ctx.model.setParams(), ctx.model.groove().bank);
        s.detail = std::to_string(bars) + (bars == 1 ? " bar" : " bars");
        return s;
    }

    void layoutHeader() {
        const bool drum = context_.mode() == EngineMode::drum;
        const bool fill = drum && context_.fillView;
        float x = 226.0f;
        const auto put = [&](visage::Frame& f, float w, bool visible, float lift = 0.0f) {
            f.setVisible(visible);
            if (!visible)
                return;
            f.setBounds(px(x), px(kHeaderY + 2.0f - lift), px(w), px(kHeaderH - 4.0f));
            x += w + 18.0f;
        };
        put(bars_, 104.0f, drum);
        put(view_, 104.0f, drum);
        put(brush_, 166.0f, drum && !fill);
        put(vary_, 38.0f, drum && !fill, 3.0f);
        put(clone_, 84.0f, true, 3.0f);
        put(clear_, 40.0f, true, 3.0f);
        library_.setLabel(fill ? "Fills" : "Patterns");
        put(library_, 62.0f, drum, 3.0f);
    }

    void setLength(int n) {
        const bool fill = context_.fillView;
        const auto scene = static_cast<std::size_t>(context_.scene());
        GrooveBank bank = context_.model.groove().bank;
        Pattern& p = bank.scenes[scene];
        bool changed = false;
        if (fill) {
            changed = grid::setFillBeats(p, n);
        } else if (patternBars(p) != n) {
            setPatternBars(p, n);
            changed = true;
        }
        if (changed)
            context_.model.setGrooveBank(bank);
    }

    void varyPattern() {
        const auto scene = static_cast<std::size_t>(context_.scene());
        GrooveBank bank = context_.model.groove().bank;
        Pattern varied;
        if (!vary(bank.scenes[scene], varied))
            return;
        bank.scenes[scene] = varied;
        context_.model.setGrooveBank(bank);
    }

    // The edited scene copied into the next (D wraps to A), and the next scene picked: one undo step for the copy.
    void cloneScene() {
        const int scene = context_.scene();
        const int next = (scene + 1) % kSceneCount;
        // One undo step: the scene's begin takes it, and the bank's change joins it.
        context_.settle(ParamId::scene);
        context_.model.begin(ParamId::scene);
        GrooveBank bank = context_.model.groove().bank;
        if (bank.scenes[static_cast<std::size_t>(next)] != bank.scenes[static_cast<std::size_t>(scene)]) {
            bank.scenes[static_cast<std::size_t>(next)] = bank.scenes[static_cast<std::size_t>(scene)];
            context_.model.setGrooveBank(bank);
        }
        context_.model.set(ParamId::scene, static_cast<float>(next));
        context_.model.end(ParamId::scene);
    }

    void clearScene() {
        GrooveBank bank = context_.model.groove().bank;
        const auto scene = static_cast<std::size_t>(context_.scene());
        bool changed = false;
        if (context_.mode() == EngineMode::slicer) {
            for (auto& s : bank.slicerSteps) {
                changed = changed || s.on();
                s = {};
            }
        } else if (context_.fillView) {
            for (auto& row : bank.scenes[scene].fill.steps)
                for (auto& s : row) {
                    changed = changed || s.on();
                    s = {};
                }
        } else {
            Pattern& p = bank.scenes[scene];
            Pattern empty{};
            empty.bars = p.bars;
            empty.fill = p.fill;
            changed = !(p == empty);
            p = empty;
        }
        if (changed)
            context_.model.setGrooveBank(bank);
    }

    // The factory library, one submenu per category. A choice replaces the edited scene's pattern (or, in the fill
    // view, its fill), as one undo step.
    void showLibrary() {
        const bool fill = context_.fillView;
        visage::PopupMenu menu;
        const auto addGrouped = [&menu](const auto& items) {
            visage::PopupMenu group;
            std::string category;
            for (std::size_t i = 0; i < items.size(); ++i) {
                if (i == 0 || items[i].category != category) {
                    if (i > 0)
                        menu.addSubMenu(std::move(group));
                    category = items[i].category;
                    group = visage::PopupMenu(category);
                }
                group.addOption(static_cast<int>(i) + 1, items[i].name);
            }
            if (!items.empty())
                menu.addSubMenu(std::move(group));
        };
        if (fill)
            addGrouped(context_.model.fillLibrary());
        else
            addGrouped(context_.model.patternLibrary());
        if (menu.size() == 0)
            return;
        menu.onSelection() += [this, fill](int choice) {
            const auto index = static_cast<std::size_t>(choice - 1);
            const auto scene = static_cast<std::size_t>(context_.scene());
            GrooveBank bank = context_.model.groove().bank;
            if (fill) {
                const auto& fills = context_.model.fillLibrary();
                if (index >= fills.size())
                    return;
                bank.scenes[scene].fill = fills[index].fill;
            } else {
                const auto& patterns = context_.model.patternLibrary();
                if (index >= patterns.size())
                    return;
                bank.scenes[scene] = patterns[index].pattern;
            }
            context_.model.setGrooveBank(bank);
        };
        context_.showMenu(menu, library_);
    }

    int sceneAt(float x, float y) const {
        if (y < px(kHeaderY) || y > px(kHeaderY + kHeaderH))
            return -1;
        for (int s = 0; s < kSceneCount; ++s) {
            const float sx = px(kX + 38.0f * static_cast<float>(s));
            if (x >= sx && x < sx + px(34.0f))
                return s;
        }
        return -1;
    }

    // A to D. The one the grid edits (Scene) is underlined in Cutline's light; the one playing carries a dot; a switch
    // waiting for its boundary pulses on the scene it is heading to.
    void drawScenes(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const auto& v = context_.model.visuals();
        const int edited = context_.scene();
        for (int s = 0; s < kSceneCount; ++s) {
            const float x = px(kX + 38.0f * static_cast<float>(s));
            const float y = px(kHeaderY);
            const bool on = s == edited;
            const bool playing = v.playing && s == v.activeScene;
            const bool pending = v.pendingScene == s;
            const bool empty = context_.model.groove().bank.scenes[static_cast<std::size_t>(s)] == Pattern{};
            float alpha = on ? 1.0f : (hoverScene_ == s ? 0.8f : (empty ? 0.28f : 0.52f));
            if (pending)
                alpha = 0.5f + 0.5f * std::abs(std::sin(static_cast<float>(context_.now) * 6.0f));
            canvas.setColor(on ? t.inkA(0.09f) : t.inkA(hoverScene_ == s ? 0.05f : 0.0f));
            canvas.roundedRectangle(x, y, px(34.0f), px(kHeaderH), px(4.0f));
            text(canvas, context_, std::string(choices::scene[static_cast<std::size_t>(s)]), x, y + px(3.0f), px(34.0f),
                 px(18.0f), 15.0f, alpha, Weight::semibold, visage::Font::kCenter);
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(x + px(8.0f), y + px(kHeaderH) - px(2.0f), px(18.0f), px(2.0f));
            }
            if (playing) {
                canvas.setColor(t.ink);
                canvas.circle(x + px(28.0f), y + px(4.0f), px(4.0f));
            }
        }
    }

    float stationX(int i) const {
        return px(kX + kStationW * (static_cast<float>(i) + 0.5f) / static_cast<float>(kStationCount));
    }

    int stationAt(float x, float y) const {
        if (y < px(kStationY) || y > px(kStationY + kStationH))
            return -1;
        const float half = px(kStationW / static_cast<float>(kStationCount) * 0.5f);
        for (int i = 0; i < kStationCount; ++i)
            if (std::abs(x - stationX(i)) < half)
                return i;
        return -1;
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float w = px(kStationW / static_cast<float>(kStationCount));
        hline(canvas, px(kX), px(kStationY), px(kRight - kX), std::max(1.0f, px(1.0f)), t.inkA(0.1f));
        for (int i = 0; i < kStationCount; ++i) {
            const auto& s = kStations[static_cast<std::size_t>(i)];
            const bool on = context_.focus == s.focus;
            const float x = stationX(i) - w * 0.5f, hov = stations_[static_cast<std::size_t>(i)].value;
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(x + px(8.0f), px(kStationY) - px(1.0f), w - px(16.0f), px(2.0f));
            }
            text(canvas, context_, s.name, x, px(kStationY + 8.0f), w, px(18.0f), 12.5f,
                 on ? 1.0f : 0.55f + 0.35f * hov, on ? Weight::medium : Weight::regular, visage::Font::kCenter);
            text(canvas, context_, stationValue(context_, s.focus), x, px(kStationY + 27.0f), w, px(16.0f), 10.5f,
                 0.42f + 0.2f * hov, Weight::regular, visage::Font::kCenter);
        }
    }

    Grid& grid_;
    hba::kit::SourceStrip& sources_;
    hba::kit::ChoiceRow& bars_;
    hba::kit::ChoiceRow& view_;
    hba::kit::ChoiceRow& brush_;
    hba::kit::TextButton& vary_;
    hba::kit::TextButton& clone_;
    hba::kit::TextButton& clear_;
    hba::kit::TextButton& library_;
    hba::kit::DragOut& midi_;
    hba::kit::DragOut& wav_;
    std::array<Smooth, kStationCount> stations_{};
    int hover_ = -1, hoverScene_ = -1;
    float key_ = -1.0f;
    bool lastDrum_ = true, lastFill_ = false;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace cl::ui
