// SPDX-License-Identifier: GPL-3.0-or-later
// The curve editor: a modulator's shape on its own musical grid, the tools that draw it, and what it is
// doing now. Everything it draws about time (the grid, the timeline, the playhead) comes from the
// product's LaneTime and the shared lane functions the engine plays, so the picture is the sound.
#include <hba/core/hash.h>
#include <hba/kit/anim.h>
#include <hba/kit/controls.h>
#include <hba/kit/motion.h>
#include <hba/kit/text.h>

#include <hba/dsp/curve.h>
#include <hba/dsp/curve_ops.h>
#include <hba/dsp/lane_math.h>
#include <hba/ui/movement_edit.h>
#include <hba/ui/touch_router.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hba::kit {

namespace {

namespace edit = hba::ui::edit;
namespace ops = hba::dsp::curve_ops;
using hba::dsp::Curve;
using hba::dsp::LaneTime;

// Snap grids, in steps per bar of the shape's own length (per cycle for a shape shorter than a bar).
struct GridChoice {
    const char* bar;   // as a note value, for a shape a bar long or longer
    const char* cycle; // as steps of the cycle, for a shorter one
    int perBar;        // 0: off
};
constexpr std::array<GridChoice, 7> kGrids{{
    {"1/4",
     "\xc3\xb7"
     "4",
     4},
    {"1/8",
     "\xc3\xb7"
     "8",
     8},
    {"1/16",
     "\xc3\xb7"
     "16",
     16},
    {"1/32",
     "\xc3\xb7"
     "32",
     32},
    {"1/8T",
     "\xc3\xb7"
     "12",
     12},
    {"1/16T",
     "\xc3\xb7"
     "24",
     24},
    {"Off", "Off", 0},
}};
constexpr int kDefaultGrid = 2;

enum class Tool { point, draw, line };

// The tool bar's items, left to right.
enum Item { kPoint, kDraw, kLine, kGrid, kInvert, kReverse, kMirror, kTwice, kLeft, kRight, kRandom, kItems };

// FNV-1a over the exact bits of what a frame draws: equal only when nothing drawn has changed.
using Hash = hba::core::Fnv1a;

class CurveEditor final : public Panel {
  public:
    CurveEditor(Context& ctx, int lane, int valueSteps)
        : Panel(ctx), lane_(std::clamp(lane, 0, std::max(0, ctx.model.curveCount() - 1))),
          kValueSteps(std::max(2, valueSteps)) {
        // Points land on the grid both ways: the grid's steps across, steps of the swing up and down.
        gesture_.setValueDivisions(kValueSteps);
        setName(ctx.model.curveName(lane_) + " curve");
    }

    ~CurveEditor() override { finish(); }

    void tick() override {
        if (!isDrawing()) // on a hidden page (isVisible is only this frame's own flag)
            return;
        auto& m = context_.model;
        // Repaint only when something drawn has changed: the playhead, the shape (drawn or built in), the
        // time, what it sends, the tools, a passing note. Hashed bit for bit, so no change is lost to rounding.
        Hash h;
        const Curve curve = activeCurve();
        h.add(m.curvePhase(lane_)).add(m.curvePlayed(lane_)).add(gesture_.movingPoint()).add(static_cast<int>(tool_));
        h.add(grid_).add(hover_).add(lining_).add(lineTo_.x).add(lineTo_.y).add(curve.count);
        for (int i = 0; i < std::clamp(curve.count, 0, hba::dsp::kMaxCurvePoints); ++i) {
            const auto& pt = curve.points[static_cast<std::size_t>(i)];
            h.add(pt.x).add(pt.y).add(pt.tension).add(static_cast<int>(pt.segment));
        }
        if (!m.curvePlayed(lane_)) { // the built-in wave it draws instead
            h.add(m.stockName(lane_));
            for (int k = 0; k < 8; ++k) {
                float v = 0.0f;
                h.add(m.stockValue(lane_, (static_cast<double>(k) + 0.37) / 8.0, v)).add(v);
            }
        }
        if (const auto t = m.curveTime(lane_)) {
            h.add(t->quarters).add(t->gridQuarters).add(t->hz).add(t->swing).add(t->phaseDeg).add(t->sustain);
            h.add(static_cast<int>(t->mode)).add(t->loop).add(t->feel).add(t->speed);
        }
        double clock = 0.0;
        h.add(m.curveClock(lane_, clock)).add(clock);
        float send = 0.0f;
        h.add(m.curveSend(lane_, send)).add(send).add(m.curveDepth(lane_));
        if (!note_.empty() && context_.now > noteUntil_)
            note_.clear();
        h.add(note_);
        if (h.value() != drawnKey_) {
            drawnKey_ = h.value();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        drawToolbar(canvas);
        drawPlot(canvas);
        drawMeter(canvas);
        drawTimeline(canvas);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = hitItem(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            setCursorStyle(h >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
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
        // A second button while one is held changes nothing: the first press's gesture runs to its release.
        if (gesture_.active() || painting_ || lining_)
            return;
        const float mx = e.position.x, my = e.position.y;
        if (const int item = hitItem(mx, my); item >= 0) {
            // A held finger comes back as a right-click: it opens the grid's list, the one item that has a menu.
            if (e.shouldTriggerPopup() ? context_.touch && item == kGrid : !finger_.keep(context_, e))
                pressItem(item);
            return;
        }
        pressButton_ = e.button_id;
        const auto plot = plotArea();
        if (my < plot.y - px(4.0f) || my > plot.y + plot.height + px(4.0f) || mx > plot.x + plot.width + px(4.0f))
            return;
        const auto inner = innerArea(plot);
        gesture_.setSnapDivisions(divisions());
        editCurve_ = baseCurve();
        written_ = played();
        const bool free = e.isShiftDown();
        if (e.shouldTriggerPopup()) {
            const int point =
                context_.model.curvePlayed(lane_) ? edit::pickPoint(editCurve_, inner, {mx, my}, px(9.0f)) : -1;
            if (point >= 0)
                showPointMenu(point, e.position);
            return;
        }
        if (tool_ == Tool::draw) {
            painting_ = true;
            lastCell_ = -1;
            paint(mx, my, free);
            return;
        }
        if (tool_ == Tool::line) {
            lining_ = true;
            lineFrom_ = {gesture_.snapCycle(edit::cycleAt(inner, mx), free),
                         gesture_.snapValue(edit::valueAt(inner, my), free)};
            lineTo_ = lineFrom_;
            redraw();
            return;
        }
        const edit::Reach reach{px(9.0f), px(6.0f), px(3.0f)};
        if (gesture_.press(editCurve_, inner, {mx, my}, e.repeat_click_count, free, reach)) {
            write();
            if (!gesture_.active())
                finish();
        }
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        finger_.drag(e);
        if (replaced())
            return;
        const auto inner = innerArea(plotArea());
        const bool free = e.isShiftDown();
        if (painting_) {
            paint(e.position.x, e.position.y, free);
            return;
        }
        if (lining_) {
            lineTo_ = {gesture_.snapCycle(edit::cycleAt(inner, e.position.x), free),
                       gesture_.snapValue(edit::valueAt(inner, e.position.y), free)};
            redraw();
            return;
        }
        if (!gesture_.active())
            return;
        if (gesture_.drag(editCurve_, inner, {e.position.x, e.position.y}, free)) {
            write();
            redraw();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (const auto pressed = finger_.lift(e)) {
            if (const int item = hitItem(pressed->position.x, pressed->position.y); item >= 0)
                pressItem(item);
            return;
        }
        if (e.button_id != pressButton_ && !e.isCancelled())
            return;            // only the button that started it ends it
        if (e.isCancelled()) { // the window lost the pointer: keep what was drawn, add nothing more
            letGo();
            return;
        }
        if (replaced())
            return;
        if (painting_) {
            painting_ = false;
            finish();
            redraw();
            return;
        }
        if (lining_) {
            lining_ = false;
            Curve c = baseCurve();
            if (ops::drawLine(c, lineFrom_.x, lineFrom_.y, lineTo_.x, lineTo_.y))
                commit(c);
            else if (std::abs(lineTo_.x - lineFrom_.x) > 1.0e-4f)
                say("TOO MANY POINTS");
            redraw();
            return;
        }
        if (!gesture_.active())
            return;
        if (gesture_.release(editCurve_, innerArea(plotArea()), e.isShiftDown())) {
            write();
        }
        finish();
        redraw();
    }

  private:
    bool custom() const { return context_.model.curvePlayed(lane_); }
    // What the modulator plays: its curve, and whether that is what it is set to.
    std::pair<Curve, bool> played() const { return {context_.model.curve(lane_), custom()}; }
    // The curve being drawn: the gesture's while it runs, else the modulator's.
    Curve activeCurve() const {
        if (gesture_.active() || painting_)
            return editCurve_;
        return context_.model.curve(lane_);
    }
    // What an edit starts from: the drawn curve, or the built-in wave as points.
    Curve baseCurve() const { return custom() ? context_.model.curve(lane_) : context_.model.stockCurve(lane_); }
    // The value the modulator plays at `phase`: its curve, or its built-in wave (nothing for a random one).
    std::optional<float> shapeAt(const Curve& curve, bool drawn, double phase) const {
        if (drawn)
            return hba::dsp::evaluate(curve, phase);
        float v = 0.0f;
        if (context_.model.stockValue(lane_, phase, v))
            return v;
        return std::nullopt;
    }

    // The edit already begun, or a new one: the curve, and the modulator set to play it, as one undo step.
    void begin() {
        if (editing_)
            return;
        context_.model.beginCurveEdit();
        context_.model.playCurve(lane_);
        editing_ = true;
    }
    void finish() {
        if (!editing_)
            return;
        editing_ = false;
        context_.model.endCurveEdit();
    }
    void write() {
        begin();
        context_.model.setCurve(lane_, editCurve_);
        written_ = played();
    }
    // Ends a drag with the curve as it is: a point a click would add is dropped.
    void letGo() {
        painting_ = lining_ = false;
        if (gesture_.active()) {
            Curve scratch = editCurve_;
            gesture_.release(scratch, innerArea(plotArea()), true);
        }
        finish();
        redraw();
    }
    // Lets go of a curve that is no longer the one this drag wrote: a preset, an undo or the host's program change has
    // replaced it, and the rest of the drag would write the old one over it.
    bool replaced() {
        if ((!painting_ && !gesture_.active()) || played() == written_)
            return false;
        letGo();
        return true;
    }
    void commit(const Curve& c) {
        if (custom() && c == context_.model.curve(lane_))
            return;
        begin();
        context_.model.setCurve(lane_, c);
        finish();
    }
    void say(std::string s) {
        note_ = std::move(s);
        noteUntil_ = context_.now + 2.5;
        redraw();
    }

    std::optional<LaneTime> time() const { return context_.model.curveTime(lane_); }
    // The straight length the shape is drawn on, in quarter notes (a product without time: one bar).
    double gridQuarters() const {
        const auto t = time();
        return t && t->tempo() && t->gridQuarters > 0.0 ? t->gridQuarters : 4.0;
    }
    // A bar or more of whole beats (a follower at a third of its leader's rate is neither): drawn and snapped
    // in bars and beats.
    bool barGrid() const {
        const auto t = time();
        const double gq = gridQuarters();
        return t && t->tempo() && gq >= 4.0 && std::abs(gq - std::round(gq)) < 1.0e-9;
    }
    // Snap steps across the cycle: the grid's steps per bar times the bars, or per cycle when the shape is
    // shorter than a bar or the bars do not hold a whole number of steps.
    int divisions() const {
        const int perBar = kGrids[static_cast<std::size_t>(grid_)].perBar;
        if (perBar <= 0)
            return 0;
        if (!barGrid())
            return perBar;
        const double steps = static_cast<double>(perBar) * gridQuarters() / 4.0;
        if (std::abs(steps - std::round(steps)) > 1.0e-9)
            return perBar;
        return std::clamp(static_cast<int>(std::lround(steps)), 1, 4096);
    }

    static constexpr float kBarH = 18.0f, kPlotTop = 26.0f, kTimelineH = 48.0f, kMeterW = 16.0f, kPlotLeast = 84.0f;
    edit::Area plotArea() const {
        const float top = twoRows() ? px(2.0f * rowH() + kPlotTop - kBarH) : px(kPlotTop);
        const float bottom = height() - (timed() ? px(kTimelineH + 12.0f) : px(4.0f));
        return {0.0f, top, std::max(40.0f, width() - px(kMeterW)), std::max(36.0f, bottom - top)};
    }
    // The timeline under the plot, which a narrow window's leaf shows only where the plot keeps the height to draw in.
    bool timed() const {
        const float tools = twoRows() ? 2.0f * rowH() + kPlotTop - kBarH : kPlotTop;
        return !context_.narrow || height() >= px(tools + kPlotLeast + 12.0f + kTimelineH);
    }
    edit::Area innerArea(const edit::Area& a) const {
        const float pad = px(6.0f);
        return {a.x + pad, a.y + pad, std::max(10.0f, a.width - 2.0f * pad), std::max(10.0f, a.height - 2.0f * pad)};
    }
    edit::Area timelineArea() const {
        const auto plot = plotArea();
        return {plot.x, height() - px(kTimelineH), plot.width, px(kTimelineH - 2.0f)};
    }

    struct ItemBox {
        float x = 0.0f, w = 0.0f;
        float y = 0.0f; // the top of its row
        std::string label;
    };
    // A narrow window too narrow for the row at its natural spacing gives the tools the first row and the
    // whole-shape edits a second, each a finger's row tall with fingers: a row closed up is too close for a finger.
    bool twoRows() const { return twoRowsAt(width()); }
    bool twoRowsAt(float across) const {
        if (!context_.narrow)
            return false;
        const float natural = px(10.0f);
        const auto row = items(natural, false, across);
        const auto& grid = row[static_cast<std::size_t>(kGrid)];
        return grid.x + grid.w + natural * 2.0f > row[static_cast<std::size_t>(kInvert)].x;
    }
    float rowH() const { // design pixels
        return context_.touch ? std::max(kBarH, hba::ui::TouchRouter::kTarget / context_.scale) : kBarH;
    }
    // Its tools, a plot with room to place a point and, where there is more, its timeline.
  public:
    Span narrowHeight(float designWidth) const override {
        const float tools = twoRowsAt(px(designWidth)) ? 2.0f * rowH() : rowH();
        const float over = tools + kPlotTop - kBarH;
        return {over + kPlotLeast + 4.0f, over + std::max(kPlotLeast, 0.55f * designWidth) + 12.0f + kTimelineH};
    }

  private:
    // Where a row's words stand: centred in it.
    float textTop(const ItemBox& b) const { return b.y + (twoRows() ? px(rowH() - kBarH) * 0.5f : 0.0f); }
    std::string itemLabel(int item, bool tight = false) const {
        switch (item) {
        case kPoint:
            return "POINT";
        case kDraw:
            return "DRAW";
        case kLine:
            return "LINE";
        case kGrid: {
            const auto& g = kGrids[static_cast<std::size_t>(grid_)];
            const std::string value = barGrid() || g.perBar == 0 ? g.bar : g.cycle;
            return tight ? value : "GRID  " + value;
        }
        case kInvert:
            return "INVERT";
        case kReverse:
            return "REVERSE";
        case kMirror:
            return "MIRROR";
        case kTwice:
            return "\xc3\x97"
                   "2";
        case kLeft:
            return "\xe2\x80\xb9";
        case kRight:
            return "\xe2\x80\xba";
        case kRandom:
            return "RANDOM";
        default:
            return {};
        }
    }
    // The tools flush left and the whole-shape edits flush right. Text keeps a floor the layout does not (kMinTextPx),
    // so at the smallest sizes the two would meet: the gaps close first, then the grid shows its value alone.
    std::array<ItemBox, kItems> items() const {
        const float natural = px(10.0f), least = std::max(3.0f, px(4.0f));
        if (twoRows()) {
            auto out = items(natural, false);
            for (int i = kInvert; i <= kRandom; ++i)
                out[static_cast<std::size_t>(i)].y = px(rowH());
            return out;
        }
        for (const bool tight : {false, true})
            for (const float gap : {natural, least}) {
                auto out = items(gap, tight);
                const auto& grid = out[static_cast<std::size_t>(kGrid)];
                if (grid.x + grid.w + least * 2.0f <= out[static_cast<std::size_t>(kInvert)].x)
                    return out;
            }
        return items(least, true); // as tight as it goes
    }
    std::array<ItemBox, kItems> items(float gap, bool tight) const { return items(gap, tight, width()); }
    std::array<ItemBox, kItems> items(float gap, bool tight, float across) const {
        std::array<ItemBox, kItems> out{};
        float x = 0.0f;
        for (int i = kPoint; i <= kGrid; ++i) {
            out[static_cast<std::size_t>(i)].label = itemLabel(i, tight);
            const float w = capsWidth(context_, out[static_cast<std::size_t>(i)].label, kCapsSize);
            out[static_cast<std::size_t>(i)].x = x;
            out[static_cast<std::size_t>(i)].w = w;
            x += w + (i == kLine ? gap * 1.6f : gap);
        }
        // The whole-shape edits, flush right.
        float right = across;
        for (int i = kRandom; i >= kInvert; --i) {
            auto& box = out[static_cast<std::size_t>(i)];
            box.label = itemLabel(i);
            const bool glyph = i == kLeft || i == kRight;
            box.w = glyph ? px(10.0f) : capsWidth(context_, box.label, kCapsSize);
            right -= box.w;
            box.x = right;
            right -= i == kLeft ? px(6.0f) : gap * (i == kRandom ? 1.6f : 1.0f);
        }
        return out;
    }
    int hitItem(float mx, float my) const {
        const float band = px(twoRows() ? rowH() : kBarH);
        if (my < 0.0f || my > (twoRows() ? 2.0f * band : band))
            return -1;
        const auto list = items();
        for (int i = 0; i < kItems; ++i) {
            const auto& b = list[static_cast<std::size_t>(i)];
            if (my >= b.y && my <= b.y + band && mx >= b.x - px(5.0f) && mx < b.x + b.w + px(5.0f))
                return i;
        }
        return -1;
    }

    void drawToolbar(visage::Canvas& canvas) {
        const Theme& t = context_.theme;
        const auto list = items();
        for (int i = 0; i < kItems; ++i) {
            const auto& b = list[static_cast<std::size_t>(i)];
            const bool selected = (i == kPoint && tool_ == Tool::point) || (i == kDraw && tool_ == Tool::draw) ||
                                  (i == kLine && tool_ == Tool::line);
            const bool hot = hover_ == i;
            const float alpha = selected ? 1.0f : (hot ? 0.85f : (i <= kGrid ? 0.42f : 0.5f));
            const float y = textTop(b);
            if (i == kLeft || i == kRight)
                text(canvas, context_, b.label, b.x, y, b.w, px(kBarH - 4.0f), 13.0f, alpha, Weight::regular,
                     visage::Font::kCenter);
            else
                caps(canvas, context_, b.label, b.x, y, px(kBarH - 4.0f), alpha, kCapsSize);
            if (selected) {
                canvas.setColor(t.accent);
                canvas.rectangle(b.x, y + px(kBarH - 3.0f), b.w, std::max(1.0f, px(1.2f)));
            }
        }
    }

    void pressItem(int item) {
        switch (item) {
        case kPoint:
            tool_ = Tool::point;
            break;
        case kDraw:
            tool_ = Tool::draw;
            break;
        case kLine:
            tool_ = Tool::line;
            break;
        case kGrid:
            showGridMenu();
            break;
        default:
            runEdit(item);
            break;
        }
        redraw();
    }

    void showGridMenu() {
        visage::PopupMenu menu;
        for (int g = 0; g < static_cast<int>(kGrids.size()); ++g) {
            const auto& choice = kGrids[static_cast<std::size_t>(g)];
            menu.addOption(g, barGrid() || choice.perBar == 0 ? choice.bar : choice.cycle).select(g == grid_);
        }
        menu.onSelection() = [this](int g) {
            if (g >= 0 && g < static_cast<int>(kGrids.size()))
                grid_ = g;
            redraw();
        };
        const auto b = items()[kGrid];
        context_.showMenu(menu, *this, {b.x, textTop(b) + px(kBarH)});
    }

    void runEdit(int item) {
        Curve c = baseCurve();
        bool ok = true;
        const int d = divisions() > 0 ? divisions() : edit::kSnapDivisions;
        switch (item) {
        case kInvert:
            c = ops::invert(c);
            break;
        case kReverse:
            ok = ops::reverse(c);
            break;
        case kMirror:
            ok = ops::mirror(c);
            break;
        case kTwice:
            ok = ops::repeat(c, 2);
            break;
        case kLeft:
        case kRight:
            c = ops::shift(c, (item == kRight ? 1.0f : -1.0f) / static_cast<float>(d));
            break;
        case kRandom: {
            // On the grid's steps, at most 32 of them (two grid steps each when finer); holds, glides and
            // mixed in turn.
            const int cells = d <= 32 ? d : d / ((d + 31) / 32);
            const auto seed = hba::dsp::laneHash(static_cast<std::uint32_t>(++randomCount_) * 7919U +
                                                 static_cast<std::uint32_t>(lane_));
            c = ops::randomise(seed, std::max(2, cells), randomCount_ % 3);
            break;
        }
        default:
            return;
        }
        if (!ok) {
            say("TOO MANY POINTS");
            return;
        }
        commit(c);
    }

    void showPointMenu(int point, visage::Point at) {
        const auto seg = editCurve_.points[static_cast<std::size_t>(point)].segment;
        visage::PopupMenu menu;
        menu.addOption(1, "Hold").select(seg == hba::dsp::Segment::hold);
        menu.addOption(2, "Line").select(seg == hba::dsp::Segment::line);
        menu.addOption(3, "Smooth").select(seg == hba::dsp::Segment::smooth);
        menu.addOption(4, "Delete point").enable(editCurve_.count > 1);
        const Curve before = editCurve_;
        menu.onSelection() = [this, point, before](int option) {
            // The curve may have changed while the menu was open (a preset, an undo): act only on the same one.
            if (!(context_.model.curve(lane_) == before) || point >= before.count)
                return;
            Curve c = before;
            auto& p = c.points[static_cast<std::size_t>(point)];
            if (option >= 1 && option <= 3) {
                const auto want = option == 1   ? hba::dsp::Segment::hold
                                  : option == 2 ? hba::dsp::Segment::line
                                                : hba::dsp::Segment::smooth;
                if (p.segment == want)
                    return;
                p.segment = want;
                if (want != hba::dsp::Segment::line)
                    p.tension = 0.0f;
            } else if (option == 4) {
                hba::dsp::removePoint(c, point);
            } else {
                return;
            }
            commit(c);
            redraw();
        };
        context_.showMenu(menu, *this, at);
    }

    // The pencil: every grid cell the pointer crosses holds the height it crossed at.
    void paint(float mx, float my, bool free) {
        const auto inner = innerArea(plotArea());
        const int d = divisions() > 0 ? divisions() : 64;
        const int cell =
            std::clamp(static_cast<int>(std::floor(edit::cycleAt(inner, mx) * static_cast<float>(d))), 0, d - 1);
        const float value = gesture_.snapValue(edit::valueAt(inner, my), free);
        const int from = lastCell_ < 0 ? cell : lastCell_;
        const float fromValue = lastCell_ < 0 ? value : lastValue_;
        const Curve before = editCurve_;
        const int dir = cell >= from ? 1 : -1;
        for (int c = from;; c += dir) {
            // Cells skipped by a fast stroke take the heights between.
            const float share = cell == from ? 1.0f : static_cast<float>(c - from) / static_cast<float>(cell - from);
            const float v = gesture_.snapValue(fromValue + (value - fromValue) * share, free);
            if (!ops::paintStep(editCurve_, static_cast<float>(c) / static_cast<float>(d),
                                static_cast<float>(c + 1) / static_cast<float>(d), v)) {
                say("TOO MANY POINTS");
                break;
            }
            if (c == cell)
                break;
        }
        const bool changed = !(editCurve_ == before);
        lastCell_ = cell;
        lastValue_ = value;
        if (changed) {
            write();
            redraw();
        }
    }

    void drawPlot(visage::Canvas& canvas) {
        const Theme& t = context_.theme;
        const auto area = plotArea();
        const auto inner = innerArea(area);
        const float line = std::max(1.0f, px(0.7f));
        const bool drawn = custom();

        // The grid: the snap steps faint, beats stronger, bars strongest, all in the shape's own time.
        const double gq = gridQuarters();
        const int d = divisions();
        const auto across = [&](double share) { return inner.x + inner.width * static_cast<float>(share); };
        if (d > 0 && inner.width / static_cast<float>(d) >= px(3.5f)) {
            for (int k = 0; k <= d; ++k)
                vline(canvas, across(static_cast<double>(k) / static_cast<double>(d)), area.y, area.height, line,
                      t.inkA(0.045f));
        }
        if (barGrid()) {
            const int beats = static_cast<int>(std::lround(gq));
            const bool showBeats = inner.width / static_cast<float>(std::max(1, beats)) >= px(7.0f);
            for (int b = 0; b <= beats; ++b) {
                const bool bar = b % 4 == 0;
                if (!bar && !showBeats)
                    continue;
                vline(canvas, across(static_cast<double>(b) / gq), area.y, area.height, line,
                      t.inkA(bar ? 0.2f : 0.1f));
            }
            // Bar numbers at the bar lines (beat numbers in a shape under two bars), fewer when they would crowd.
            const bool beatLabels = beats < 8;
            const int step = beatLabels ? 1 : 4; // quarters between labels
            int every = 1;
            while (inner.width * static_cast<float>(step * every) / static_cast<float>(gq) < px(22.0f))
                every *= 2;
            for (int q = 0, n = 0; q < beats; q += step, ++n) {
                if (n % every != 0)
                    continue;
                text(canvas, context_, std::to_string(q / step + 1), across(static_cast<double>(q) / gq) + px(4.0f),
                     area.y + px(1.0f), px(24.0f), px(12.0f), 8.5f, beatLabels ? 0.4f : 0.45f);
            }
        } else {
            // Shorter than a bar, or free: quarters of the cycle.
            for (int k = 0; k <= 4; ++k)
                vline(canvas, across(static_cast<double>(k) / 4.0), area.y, area.height, line,
                      t.inkA(k % 4 == 0 ? 0.2f : 0.1f));
        }
        // The levels a point snaps to; the centre line a little stronger.
        for (int k = 0; k <= kValueSteps; ++k) {
            const float v = -1.0f + 2.0f * static_cast<float>(k) / static_cast<float>(kValueSteps);
            hline(canvas, area.x, edit::toY(inner, v), area.width, line, t.inkA(k * 2 == kValueSteps ? 0.14f : 0.045f));
        }
        hline(canvas, area.x, area.y + area.height, area.width, line, t.inkA(0.25f));

        const Curve curve = drawn || gesture_.active() || painting_ ? activeCurve() : context_.model.curve(lane_);
        const bool showDrawn = drawn || gesture_.active() || painting_;
        visage::Path path;
        bool any = false;
        const int samples = std::max(160, static_cast<int>(inner.width / px(1.5f)));
        for (int i = 0; i <= samples; ++i) {
            const double ph = std::min(static_cast<double>(i) / static_cast<double>(samples), 0.99999);
            const auto v = shapeAt(curve, showDrawn, ph);
            if (!v)
                break;
            const float x = edit::toX(inner, static_cast<float>(ph));
            const float y = edit::toY(inner, std::clamp(*v, -1.0f, 1.0f));
            if (i == 0)
                path.moveTo(x, y);
            else
                path.lineTo(x, y);
            any = true;
        }
        if (any) {
            visage::Path fill = path;
            fill.lineTo(inner.x + inner.width, area.y + area.height);
            fill.lineTo(inner.x, area.y + area.height);
            fill.close();
            canvas.setColor(
                visage::Brush::linear(t.inkA(0.085f), t.inkA(0.01f), {0.0f, area.y}, {0.0f, area.y + area.height}));
            canvas.fill(fill, 0.0f, 0.0f, width(), height());
            canvas.setColor(t.inkA(0.95f));
            canvas.stroke(path, 0.0f, 0.0f, width(), height(), px(1.5f));
        } else {
            caps(canvas, context_, "RANDOM EVERY CYCLE", inner.x, inner.y + inner.height * 0.5f - px(6.0f), px(12.0f),
                 0.35f, 8.5f, visage::Font::kCenter, inner.width);
        }

        // Its points: the drawn curve's, or (faint) the built-in wave's, ready to be taken hold of.
        const Curve handles = showDrawn ? curve : context_.model.stockCurve(lane_);
        if (showDrawn || any) {
            const int n = std::clamp(handles.count, 0, hba::dsp::kMaxCurvePoints);
            for (int i = 0; i < n; ++i) {
                const auto& pt = handles.points[static_cast<std::size_t>(i)];
                const float hx = edit::toX(inner, pt.x), hy = edit::toY(inner, pt.y);
                const bool moving = gesture_.movingPoint() == i;
                const float r = px(moving ? 5.0f : (showDrawn ? 3.4f : 2.6f));
                canvas.setColor(moving ? t.ink : t.bg);
                canvas.circle(hx - r, hy - r, 2.0f * r);
                canvas.setColor(t.inkA(showDrawn ? 1.0f : 0.35f));
                canvas.ring(hx - r, hy - r, 2.0f * r, px(1.3f));
            }
        }

        // An envelope stops at its sustain while the note is held (and with Loop goes round to it).
        if (const auto lt = time(); lt && lt->mode == hba::dsp::LaneMode::oneShot && lt->sustain < 1.0) {
            const float xs = edit::toX(inner, static_cast<float>(std::clamp(lt->sustain, 0.0, 1.0)));
            for (float y = area.y; y < area.y + area.height; y += px(6.0f))
                vline(canvas, xs, y, std::min(px(3.0f), area.y + area.height - y), line, t.inkA(0.5f));
            caps(canvas, context_, lt->loop ? "LOOP" : "SUSTAIN", xs + px(4.0f), area.y + area.height - px(13.0f),
                 px(11.0f), 0.45f, 7.5f);
        }

        if (lining_) {
            const float x0 = edit::toX(inner, lineFrom_.x), y0 = edit::toY(inner, lineFrom_.y);
            const float x1 = edit::toX(inner, lineTo_.x), y1 = edit::toY(inner, lineTo_.y);
            visage::Path l;
            l.moveTo(x0, y0);
            l.lineTo(x1, y1);
            canvas.setColor(t.accent);
            canvas.stroke(l, 0.0f, 0.0f, width(), height(), px(1.4f));
            for (const auto& [x, y] : {std::pair{x0, y0}, std::pair{x1, y1}}) {
                canvas.circle(x - px(3.0f), y - px(3.0f), px(6.0f));
            }
        }

        // Where it is now, and the value it is at.
        const float phase = context_.model.curvePhase(lane_);
        if (phase < 0.0f)
            return;
        const float ph = std::clamp(phase, 0.0f, 1.0f);
        const float xp = edit::toX(inner, ph);
        vline(canvas, xp, area.y - px(3.0f), area.height + px(3.0f), px(1.4f), t.accent);
        canvas.setColor(t.accent);
        canvas.triangle(xp - px(4.0f), area.y - px(5.0f), xp + px(4.0f), area.y - px(5.0f), xp, area.y);
        if (const auto v = shapeAt(curve, showDrawn, static_cast<double>(ph))) {
            const float yp = edit::toY(inner, std::clamp(*v, -1.0f, 1.0f));
            const float dot = px(7.0f);
            canvas.setColor(t.bg);
            canvas.circle(xp - dot * 0.75f, yp - dot * 0.75f, dot * 1.5f);
            canvas.setColor(t.accent);
            canvas.circle(xp - dot * 0.5f, yp - dot * 0.5f, dot);
        }
    }

    // What leaves the modulator: its depth as a bracket on the shape's own scale, and where it is now.
    void drawMeter(visage::Canvas& canvas) {
        const Theme& t = context_.theme;
        const auto area = plotArea();
        const auto inner = innerArea(area);
        const float x = area.x + area.width + px(kMeterW * 0.5f);
        const float line = std::max(1.0f, px(0.8f));
        vline(canvas, x, inner.y, inner.height, line, t.inkA(0.12f));
        const float depth = std::clamp(std::abs(context_.model.curveDepth(lane_)), 0.0f, 1.0f);
        const float top = edit::toY(inner, depth), bottom = edit::toY(inner, -depth);
        canvas.setColor(t.inkA(0.5f));
        canvas.rectangle(x - line, top, 2.0f * line, std::max(line, bottom - top));
        hline(canvas, x - px(3.0f), top, px(6.0f), line, t.inkA(0.5f));
        hline(canvas, x - px(3.0f), bottom, px(6.0f), line, t.inkA(0.5f));
        const float over = context_.narrow ? std::min(area.y - px(1.0f), inner.y - px(12.0f)) : area.y - px(1.0f);
        caps(canvas, context_, "OUT", area.x + area.width, over, px(10.0f), 0.35f, 7.0f, visage::Font::kCenter,
             px(kMeterW));
        float send = 0.0f;
        if (context_.model.curveSend(lane_, send)) {
            const float y = edit::toY(inner, std::clamp(send, -1.0f, 1.0f));
            const float dot = px(6.0f);
            canvas.setColor(t.accent);
            canvas.circle(x - dot * 0.5f, y - dot * 0.5f, dot);
        }
    }

    void drawTimeline(visage::Canvas& canvas) {
        const Theme& t = context_.theme;
        if (!timed())
            return;
        const auto box = timelineArea();
        const float line = std::max(1.0f, px(0.7f));
        hline(canvas, box.x, box.y, box.width, line, t.inkA(0.08f));
        const float labelH = px(11.0f);
        const edit::Area trace{box.x + px(6.0f), box.y + labelH + px(2.0f), box.width - px(12.0f),
                               box.height - labelH - px(4.0f)};
        const auto t0 = time();
        const Curve curve = activeCurve();
        const bool drawn = custom() || gesture_.active() || painting_;
        auto& m = context_.model;

        // A function of the timeline's own clock giving the phase played there, and the span it covers.
        double span = 2.0, start = 0.0, now = -1.0, cycles = 2.0;
        std::string caption;
        std::function<double(double)> phaseAt;
        std::function<std::string(int)> tickLabel;
        double tickEvery = 1.0, labelEvery = 1.0;
        double clock = 0.0;
        const bool sounding = m.curveClock(lane_, clock);
        if (!t0) { // no time from the product: two cycles of the shape
            phaseAt = [](double c) { return c - std::floor(c); };
            const float ph = m.curvePhase(lane_);
            now = ph >= 0.0f ? static_cast<double>(ph) : -1.0;
            caption = "TWO CYCLES";
            tickLabel = [](int k) { return std::to_string(k + 1); };
        } else if (t0->tempo() && t0->mode != hba::dsp::LaneMode::oneShot) {
            const LaneTime lt = *t0;
            const double cycle = std::max(lt.quarters, 1.0e-3);
            span =
                cycle > 32.0 ? std::ceil(cycle / 4.0) * 4.0 : std::clamp(std::ceil(2.0 * cycle / 4.0) * 4.0, 4.0, 32.0);
            cycles = span / cycle;
            if (sounding) {
                start = std::floor(clock / span) * span;
                now = clock;
            }
            phaseAt = [lt](double q) { return hba::dsp::laneTimePhaseAt(lt, q); };
            tickEvery = 1.0;
            labelEvery = 4.0;
            const bool retrig = lt.mode == hba::dsp::LaneMode::retrig;
            caption = retrig ? "FROM THE NOTE" : "AS PLAYED";
            tickLabel = [](int bar) { return std::to_string(bar + 1); };
            // Swing: where each pair's second sixteenth falls.
            if (lt.swing > 0.5) {
                for (double q = start + 0.25; q < start + span; q += 0.5) {
                    const double at = hba::dsp::laneSwingUnwarp(q, lt.swing);
                    const float x = trace.x + trace.width * static_cast<float>((at - start) / span);
                    vline(canvas, x, trace.y + trace.height - px(4.0f), px(4.0f), line, t.accentA(0.6f));
                }
            }
        } else if (t0->tempo()) { // Envelope: once from the note, held at its sustain
            const LaneTime lt = *t0;
            span = std::max(lt.quarters, 1.0e-3);
            cycles = 1.0;
            // Where the note has reached in the cycle (an envelope that loops goes round inside it).
            if (const float ph = m.curvePhase(lane_); ph >= 0.0f) {
                const double offset = std::clamp(lt.phaseDeg / 360.0, 0.0, 0.999999);
                now = std::clamp((static_cast<double>(ph) - offset) * lt.quarters, 0.0, span);
            }
            phaseAt = [lt](double q) {
                hba::dsp::LaneClock c;
                c.notePpq = q;
                return hba::dsp::laneTimePhase(lt, c);
            };
            tickEvery = span >= 4.0 ? 1.0 : 0.25;
            labelEvery = span >= 4.0 ? 4.0 : 1.0;
            caption = lt.sustain < 1.0 ? "ONCE FROM THE NOTE  \xc2\xb7  HELD AT SUSTAIN" : "ONCE FROM THE NOTE";
            tickLabel = [](int k) { return std::to_string(k + 1); };
        } else { // Free: seconds, from now
            const LaneTime lt = *t0;
            const double hz = std::max(lt.hz, 1.0e-3);
            span = std::clamp(2.0 / hz, 0.5, 16.0);
            cycles = span * hz;
            const float ph = m.curvePhase(lane_);
            const double from = ph >= 0.0f ? static_cast<double>(ph) : lt.phaseDeg / 360.0;
            phaseAt = [from, hz](double s) {
                const double p = from + s * hz;
                return p - std::floor(p);
            };
            now = ph >= 0.0f ? 0.0 : -1.0;
            tickEvery = span > 4.0 ? 1.0 : 0.25;
            labelEvery = 1.0;
            char buf[48];
            std::snprintf(buf, sizeof buf,
                          std::abs(span - std::round(span)) < 0.05 ? "THE NEXT %.0f S" : "THE NEXT %.1f S", span);
            caption = buf;
            tickLabel = [](int k) { return std::to_string(k) + " s"; };
        }

        // A passing note (an edit that could not be made) takes the caption's place for a moment.
        const float captionLeft =
            box.x + box.width - capsWidth(context_, note_.empty() ? caption : note_, 7.5f) - px(2.0f);
        if (!note_.empty())
            caps(canvas, context_, note_, box.x, box.y + px(1.0f), labelH, 0.8f, 7.5f, visage::Font::kRight, box.width,
                 t.accent);
        else
            caps(canvas, context_, caption, box.x, box.y + px(1.0f), labelH, 0.35f, 7.5f, visage::Font::kRight,
                 box.width);
        if (t0) {
            const int ticks = static_cast<int>(std::floor(span / tickEvery + 1.0e-9));
            const bool dense = trace.width / static_cast<float>(std::max(1, ticks)) < px(5.0f);
            for (int k = 0; k <= ticks; ++k) {
                const double at = static_cast<double>(k) * tickEvery;
                const double pos = start + at;
                const bool major = std::abs(std::fmod(pos, labelEvery)) < 1.0e-9;
                if (dense && !major)
                    continue;
                const float x = trace.x + trace.width * static_cast<float>(at / span);
                vline(canvas, x, trace.y, trace.height, line, t.inkA(major ? 0.16f : 0.06f));
                if (major && k < ticks) {
                    // Numbers stop short of the caption at the right.
                    const int index = static_cast<int>(std::lround(pos / labelEvery));
                    const std::string label = tickLabel(index);
                    if (x + px(3.0f) + textWidth(context_, label, 8.0f) < captionLeft - px(6.0f))
                        text(canvas, context_, label, x + px(3.0f), box.y + px(1.0f), px(40.0f), labelH, 8.0f, 0.4f,
                             Weight::regular, visage::Font::kLeft);
                }
            }
        } else {
            for (int k = 0; k <= 2; ++k)
                vline(canvas, trace.x + trace.width * static_cast<float>(k) / 2.0f, trace.y, trace.height, line,
                      t.inkA(0.16f));
        }

        // The trace: the shape read at each moment.
        visage::Path path;
        bool any = false;
        // Enough points for every pixel and for every cycle in view (two dozen each), up to a limit.
        const int samples = std::clamp(
            std::max(static_cast<int>(trace.width / px(1.25f)), static_cast<int>(std::ceil(24.0 * cycles))), 120, 4096);
        for (int i = 0; i <= samples; ++i) {
            const double at = span * static_cast<double>(i) / static_cast<double>(samples);
            const double ph = phaseAt(t0 ? start + at : at);
            const auto v = shapeAt(curve, drawn, ph);
            if (!v)
                break;
            const float x = trace.x + trace.width * static_cast<float>(at / span);
            const float y = trace.y + trace.height * 0.5f * (1.0f - std::clamp(*v, -1.0f, 1.0f));
            if (i == 0)
                path.moveTo(x, y);
            else
                path.lineTo(x, y);
            any = true;
        }
        if (any) {
            canvas.setColor(t.inkA(0.75f));
            canvas.stroke(path, 0.0f, 0.0f, width(), height(), px(1.1f));
        }
        if (now >= 0.0) {
            const double rel = t0 ? now - start : now;
            if (rel >= 0.0 && rel <= span) {
                const float x = trace.x + trace.width * static_cast<float>(rel / span);
                vline(canvas, x, trace.y - px(2.0f), trace.height + px(2.0f), px(1.2f), t.accent);
            }
        }
    }

    static constexpr float kCapsSize = 8.0f;
    int lane_;
    int kValueSteps;
    edit::Gesture gesture_{};
    Curve editCurve_{};
    std::pair<Curve, bool> written_{}; // played() as this drag last left it
    Tool tool_ = Tool::point;
    int grid_ = kDefaultGrid;
    int hover_ = -1;
    bool editing_ = false, painting_ = false, lining_ = false;
    int lastCell_ = -1;
    float lastValue_ = 0.0f;
    edit::Pos lineFrom_{}, lineTo_{};
    int randomCount_ = 0;
    int pressButton_ = -1;
    DraggedPress finger_; // on the tool bar
    std::string note_;
    double noteUntil_ = 0.0;
    std::uint64_t drawnKey_ = 0;
};

} // namespace

std::unique_ptr<Panel> makeCurveEditor(Context& context, int curve, int valueSteps) {
    return std::make_unique<CurveEditor>(context, curve, valueSteps);
}

} // namespace hba::kit
