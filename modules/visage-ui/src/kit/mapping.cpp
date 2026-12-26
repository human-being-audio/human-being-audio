// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/mapping.h"

#include <hba/kit/anim.h>
#include <hba/kit/controls.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/page.h>
#include <hba/kit/text.h>

#include <hba/ui/movement_edit.h>

#include <visage/widgets.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <optional>

namespace hba::kit {

namespace {

namespace edit = hba::ui::edit;
using hba::dsp::MapCurve;
using hba::dsp::Segment;

// A response drawn back to a straight line is no response: store it empty, so it leaves no trace in the
// preset and no undo step.
MapCurve tidy(const MapCurve& map, bool bipolar) {
    const MapCurve straight = hba::dsp::straightMap(bipolar);
    for (int i = 0; i <= 32; ++i) {
        const float x = static_cast<float>(i) / 32.0f;
        if (std::abs(hba::dsp::evaluateMap(map, x) - hba::dsp::evaluateMap(straight, x)) > 1.0e-4f)
            return map;
    }
    return {};
}

bool bipolarSource(const Model& m, int source) {
    return source > kNoSource && source < m.sourceCount() && m.source(source).bipolar;
}

// Where a source's present value sits across its travel (0..1), if it is playing. A macro always has one:
// its knob's position.
bool sourceAcross(const Model& m, int source, float& x) {
    float v = 0.0f;
    if (source > kNoSource && source < m.sourceCount() && m.source(source).macro >= 0) {
        x = std::clamp(m.get(m.macroParam(m.source(source).macro)), 0.0f, 1.0f);
        return true;
    }
    if (!m.sourceLevel(source, v))
        return false;
    x = std::clamp(bipolarSource(m, source) ? 0.5f * (v + 1.0f) : v, 0.0f, 1.0f);
    return true;
}

std::string percentText(float amount) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%+d%%", static_cast<int>(std::lround(amount * 100.0f)));
    return buf;
}

// Design-pixel geometry of the editor (it spans a whole deck page, 1280 wide).
// The list stops short of the left column's width: the plot's scale is labelled to the left of the plot, where the
// playhead and the points at 0 % never reach.
constexpr float kListX = kLeftX, kListW = kLeftW - 12.0f, kSourceY = 100.0f, kRowsY = 136.0f, kRowH = 24.0f;
constexpr float kRowsBottom = 274.0f;
constexpr float kPlotX = kCentreX, kPlotW = 618.0f, kPlotY = 34.0f, kPlotH = 222.0f;
constexpr float kSideX = 1016.0f, kSideW = 204.0f, kDepthY = 40.0f, kShapesY = 92.0f;
constexpr int kShapeCols = 3;
constexpr float kCellW = 64.0f, kCellH = 54.0f, kCellGap = 6.0f;

// Where the editor's parts stand, in design pixels: in the deck as here, in a narrow window where its leaves put them
// (MappingEditor::places). A part of a leaf that is not showing stands nowhere.
struct Places {
    bool list = true, plot = true, side = true;
    float listX = kListX, listW = kListW, sourceY = kSourceY, rowsY = kRowsY;
    float plotX = kPlotX, plotY = kPlotY, plotW = kPlotW, plotH = kPlotH, plotCaptionY = 14.0f;
    float sideX = kSideX, sideW = kSideW, depthCaptionY = 14.0f, depthY = kDepthY;
    float depthTop = kDepthY - 4.0f, depthBottom = kDepthY + 22.0f; // what answers for the depth
    int shapeColumns = kShapeCols;
    float shapesY = kShapesY, cellW = kCellW, cellH = kCellH;
};

class MappingEditor final : public Panel {
  public:
    explicit MappingEditor(Context& ctx)
        : Panel(ctx),
          plotSpot_(add<RowHotspot>(
              ctx, [this] { return "Response of " + selectedName(); }, [this] { openRouteMenu(plotSpot_); })),
          depthSpot_(add<BarHotspot>(
              ctx, [this] { return "Depth of " + selectedName() + ", " + selectedDepth(); },
              [this] { openRouteMenu(depthSpot_); })) {
        gesture_.setValueDivisions(8);
        placeSpots();
    }

    // The parts a narrow window turns: the curve, which stays, then the source with its routes, then the depth and the
    // shapes a response starts from.
    std::vector<Page::DrawnRow> narrowRows() {
        // What a finger holds in a part turned away is let go of while the part still has the place it was held in.
        const auto keep = [this](std::optional<visage::Bounds>& room) {
            return [this, &room](std::optional<visage::Bounds> at) {
                if (!at) {
                    if ((&room == &plotRoom_ && drag_ == Drag::plot) || (&room == &sideRoom_ && drag_ == Drag::depth))
                        finish();
                    if (&room == &listRoom_)
                        finger_.drop();
                    if (&room != &plotRoom_)
                        lifted_ = {};
                }
                room = at;
                placeSpots();
                redraw();
            };
        };
        const auto design = [this](Span span) { return Span{px(span.least), px(span.most)}; };
        return {{"Response",
                 [design](float) {
                     return design({kPlotCaption + 84.0f + kPlotTicks, kPlotCaption + kPlotH + kPlotTicks});
                 },
                 keep(plotRoom_)},
                {"Routes",
                 [this, design](float) {
                     const float source = fingerTall(24.0f), rows = static_cast<float>(std::max(3, listRows()));
                     return design({source + 2.0f * rowPitch(), source + rows * rowPitch()});
                 },
                 keep(listRoom_)},
                {"Shapes",
                 [this, design](float width) {
                     const float least = fingerTall(kNarrowDepth) +
                                         static_cast<float>(shapeRows(shapeColumnsIn(width / context_.scale))) *
                                             (fingerTall(kCellH) + kCellGap);
                     return design({least, 1.4f * least});
                 },
                 keep(sideRoom_)}};
    }
    void resized() override { placeSpots(); }

    void tick() override {
        if (!isDrawing())
            return;
        settle();
        placeSpots();
        if (key() != drawnKey_)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        settle();
        drawnKey_ = key();
        const bool bipolar = bipolarSource(context_.model, context_.mapSource);
        const auto routes = routesOf(context_.mapSource);
        const Places z = places();

        if (z.list)
            drawList(canvas, z, routes, bipolar);
        if (z.plot)
            drawPlot(canvas, z, routes, bipolar);
        if (z.side)
            drawSide(canvas, z, selectedRoute(routes), bipolar);
    }

  private:
    struct Held {
        int slot;
        Route route;
    };

    void drawList(visage::Canvas& canvas, const Places& z, const std::vector<Held>& routes, bool bipolar) {
        const Model& m = context_.model;
        const Theme& t = context_.theme;
        const int source = context_.mapSource;
        caps(canvas, context_, "Source", px(z.listX), px(z.sourceY + 5.0f), px(12.0f), 0.5f);
        const std::string name = source > kNoSource ? std::string(m.source(source).name) : std::string("\xe2\x80\x94");
        const float nameX = px(z.listX + 64.0f);
        const float nw = textWidth(context_, name, 12.5f, Weight::medium);
        text(canvas, context_, name, nameX, px(z.sourceY), nw + px(6.0f), px(22.0f), 12.5f,
             hover_ == kHoverSource ? 1.0f : 0.92f, Weight::medium);
        const float cx = nameX + nw + px(11.0f), cy = px(z.sourceY + 11.0f);
        canvas.setColor(t.inkA(0.6f));
        canvas.segment(cx - px(3.5f), cy - px(2.0f), cx, cy + px(2.0f), px(1.2f), true);
        canvas.segment(cx, cy + px(2.0f), cx + px(3.5f), cy - px(2.0f), px(1.2f), true);

        const int visible = visibleRows();
        for (int k = 0; k < visible; ++k) {
            const int at = k + scroll_;
            const float y = rowY(static_cast<float>(k)) + 0.5f * px(rowPitch() - kRowH);
            if (at >= static_cast<int>(routes.size())) {
                if (at == static_cast<int>(routes.size())) { // the row after the last: add one
                    text(canvas, context_, "+  Add a destination", px(z.listX), y, px(z.listW), px(kRowH), 11.5f,
                         hover_ == kHoverAdd ? 0.95f : 0.5f);
                }
                break;
            }
            const Route& r = routes[static_cast<std::size_t>(at)].route;
            const int slot = routes[static_cast<std::size_t>(at)].slot;
            const bool selected = slot == context_.mapSlot, hovered = hover_ == kHoverRow0 + at;
            if (selected) {
                canvas.setColor(t.inkA(0.06f));
                canvas.roundedRectangle(px(z.listX - 6.0f), y + px(1.0f), px(z.listW + 12.0f), px(kRowH - 2.0f),
                                        px(4.0f));
                canvas.setColor(t.accent);
                canvas.rectangle(px(z.listX - 6.0f), y + px(5.0f), px(2.0f), px(kRowH - 10.0f));
            }
            drawMapGlyph(canvas, context_, r, bipolar, px(z.listX + 2.0f), y + px(5.0f), px(28.0f), px(14.0f),
                         selected ? 1.0f : 0.6f);
            text(canvas, context_, m.destName(r.dest), px(z.listX + 40.0f), y, px(z.listW - 96.0f), px(kRowH), 12.0f,
                 selected || hovered ? 1.0f : 0.72f, selected ? Weight::medium : Weight::regular);
            text(canvas, context_, percentText(r.amount), px(z.listX + z.listW - 56.0f), y, px(56.0f), px(kRowH), 11.5f,
                 0.8f, Weight::regular, visage::Font::kRight);
        }
        if (static_cast<int>(routes.size()) + 1 > visible) { // a hint of more, either way
            const float total = static_cast<float>(routes.size() + 1), shown = static_cast<float>(visible);
            const float trackY = px(z.rowsY), trackH = px(rowPitch() * shown);
            canvas.setColor(t.inkA(0.08f));
            canvas.rectangle(px(z.listX + z.listW + 8.0f), trackY, px(2.0f), trackH);
            canvas.setColor(t.inkA(0.4f));
            canvas.rectangle(px(z.listX + z.listW + 8.0f), trackY + trackH * static_cast<float>(scroll_) / total,
                             px(2.0f), trackH * shown / total);
        }
    }

    void drawPlot(visage::Canvas& canvas, const Places& z, const std::vector<Held>& routes, bool bipolar) {
        const Model& m = context_.model;
        const Theme& t = context_.theme;
        const float line = std::max(1.0f, px(0.8f));
        const edit::Area area = plotArea(), inner = innerArea();
        const Route* selected = selectedRoute(routes);
        caps(canvas, context_, selected ? "Response  \xc2\xb7  " + m.destName(selected->dest) : std::string("Response"),
             area.x, px(z.plotCaptionY), px(12.0f), 0.5f);
        for (int k = 0; k <= 16; ++k) {
            const bool quarter = k % 4 == 0;
            vline(canvas, edit::toX(inner, static_cast<float>(k) / 16.0f), area.y, area.height, line,
                  t.inkA(quarter ? 0.12f : 0.045f));
            if (quarter)
                text(canvas, context_, std::to_string(k * 100 / 16) + "%",
                     edit::toX(inner, static_cast<float>(k) / 16.0f) - px(20.0f), area.y + area.height + px(3.0f),
                     px(40.0f), px(13.0f), 9.5f, 0.4f, Weight::regular, visage::Font::kCenter);
        }
        for (int k = 0; k <= 8; ++k) {
            const float v = -1.0f + 0.25f * static_cast<float>(k);
            hline(canvas, area.x, edit::toY(inner, v), area.width, line, t.inkA(k == 4 ? 0.16f : 0.045f));
        }
        for (const auto& [v, label] : {std::pair{1.0f, "+100"}, std::pair{0.0f, "0"}, std::pair{-1.0f, "-100"}})
            text(canvas, context_, label, area.x - px(44.0f), edit::toY(inner, v) - px(6.5f), px(40.0f), px(13.0f),
                 9.5f, 0.38f, Weight::regular, visage::Font::kRight);

        float across = 0.0f;
        const bool live = sourceAcross(m, context_.mapSource, across);
        // Where every curve ends, for the labels; the other destinations drawn faint, with a dot where each plays now.
        std::vector<float> ends;
        for (const Held& h : routes) {
            const bool isSelected = selected != nullptr && h.slot == context_.mapSlot;
            const MapCurve map = isSelected            ? activeMap(*selected, bipolar)
                                 : h.route.map.empty() ? hba::dsp::straightMap(bipolar)
                                                       : h.route.map;
            ends.push_back(edit::toY(inner, hba::dsp::evaluateMap(map, 1.0f)));
            if (isSelected)
                continue;
            const visage::Path path = trace(map, inner);
            canvas.setColor(t.inkA(0.26f));
            canvas.stroke(path, 0.0f, 0.0f, width(), height(), px(1.0f));
            if (live) {
                const float y = edit::toY(inner, hba::dsp::evaluateMap(map, across));
                canvas.setColor(t.inkA(0.6f));
                canvas.circle(edit::toX(inner, across) - px(2.0f), y - px(2.0f), px(4.0f));
            }
        }
        if (selected) {
            const MapCurve map = activeMap(*selected, bipolar);
            const visage::Path path = trace(map, inner);
            visage::Path fill = path;
            fill.lineTo(inner.x + inner.width, edit::toY(inner, 0.0f));
            fill.lineTo(inner.x, edit::toY(inner, 0.0f));
            fill.close();
            canvas.setColor(t.accentA(0.07f));
            canvas.fill(fill, 0.0f, 0.0f, width(), height());
            canvas.setColor(t.accentA(0.18f));
            canvas.stroke(path, 0.0f, 0.0f, width(), height(), px(4.0f));
            canvas.setColor(hba::ui::colour::lerpArgb(t.accent, t.ink, 0.4f));
            canvas.stroke(path, 0.0f, 0.0f, width(), height(), px(1.6f));
            if (!selected->map.empty() || gesture_.active()) {
                for (int i = 0; i < map.count; ++i) {
                    const auto& pt = map.points[static_cast<std::size_t>(i)];
                    const float hx = edit::toX(inner, pt.x), hy = edit::toY(inner, pt.y);
                    const bool moving = gesture_.movingPoint() == i;
                    const float r = px(moving ? 5.0f : 3.6f);
                    canvas.setColor(moving ? t.ink : t.bg);
                    canvas.circle(hx - r, hy - r, 2.0f * r);
                    canvas.setColor(t.ink);
                    canvas.ring(hx - r, hy - r, 2.0f * r, px(1.3f));
                }
            }
            if (live) {
                const float xp = edit::toX(inner, across), yp = edit::toY(inner, hba::dsp::evaluateMap(map, across));
                vline(canvas, xp, area.y, area.height, px(1.2f), t.accentA(0.8f));
                canvas.setColor(t.accent);
                canvas.circle(xp - px(3.5f), yp - px(3.5f), px(7.0f));
            }
        }
        // Every curve named where it ends, over the curves and the playhead; the selected one first and brighter.
        for (const EndLabel& label : endLabels(ends, px(14.0f))) {
            std::vector<std::string> names;
            bool lit = false;
            for (const std::size_t i : label.curves) {
                const bool isSelected = routes[i].slot == context_.mapSlot;
                names.insert(isSelected ? names.begin() : names.end(), m.destName(routes[i].route.dest));
                lit = lit || isSelected;
            }
            // Ending short of the plot's right edge, where the playhead stands at full travel.
            text(canvas, context_, sharedName(context_, names, px(126.0f), 9.5f), inner.x + inner.width - px(134.0f),
                 std::min(label.y - px(15.0f), area.y + area.height - px(14.0f)), px(126.0f), px(13.0f), 9.5f,
                 lit ? 0.8f : 0.4f, Weight::regular, visage::Font::kRight);
        }
        if (!selected) {
            text(canvas, context_, routes.empty() ? "Nothing routed from this source yet" : "", inner.x,
                 inner.y + inner.height * 0.5f - px(8.0f), inner.width, px(16.0f), 12.0f, 0.4f, Weight::regular,
                 visage::Font::kCenter);
        }
    }

    void drawSide(visage::Canvas& canvas, const Places& z, const Route* selected, bool bipolar) {
        const Theme& t = context_.theme;
        const float line = std::max(1.0f, px(0.8f));
        caps(canvas, context_, "Depth", px(z.sideX), px(z.depthCaptionY), px(12.0f), 0.5f);
        if (selected) {
            const float ax = px(z.sideX), aw = px(z.sideW - 56.0f), mid = ax + aw * 0.5f, ay = px(z.depthY + 8.0f);
            hline(canvas, ax, ay, aw, line, t.inkA(0.2f));
            vline(canvas, mid, ay - px(5.0f), px(10.0f), line, t.inkA(0.5f));
            const float amt = std::clamp(selected->amount, -1.0f, 1.0f);
            canvas.setColor(t.inkA(0.95f));
            canvas.rectangle(std::min(mid, mid + amt * aw * 0.5f), ay - px(1.0f), std::abs(amt) * aw * 0.5f, px(2.0f));
            canvas.setColor(t.accent);
            canvas.rectangle(mid + amt * aw * 0.5f - px(0.7f), ay - px(6.0f), px(1.4f), px(12.0f));
            text(canvas, context_, percentText(selected->amount), px(z.sideX + z.sideW - 52.0f), ay - px(9.0f),
                 px(52.0f), px(18.0f), 12.0f, 0.95f, Weight::regular, visage::Font::kRight);
        }
        if (!context_.narrow) // there the leaf's tab says so
            caps(canvas, context_, "Shapes", px(z.sideX), px(z.shapesY - 18.0f), px(12.0f), 0.5f);
        const auto& shapes = mapShapes();
        for (std::size_t i = 0; i < shapes.size(); ++i) {
            const auto cell = shapeCell(static_cast<int>(i));
            const bool hot = hover_ == kHoverShape0 + static_cast<int>(i);
            canvas.setColor(t.inkA(hot ? 0.09f : 0.04f));
            canvas.roundedRectangle(cell.x, cell.y, cell.width, cell.height, px(4.0f));
            Route sample;
            sample.map = bipolar ? shapes[i].bipolar : shapes[i].unipolar;
            drawMapGlyph(canvas, context_, sample, bipolar, cell.x + px(10.0f), cell.y + px(7.0f),
                         cell.width - px(20.0f), cell.height - px(24.0f), hot ? 1.0f : 0.75f);
            text(canvas, context_, shapes[i].name, cell.x, cell.y + cell.height - px(15.0f), cell.width, px(13.0f),
                 9.5f, hot ? 0.95f : 0.55f, Weight::regular, visage::Font::kCenter);
        }
    }

  public:
    void mouseMove(const visage::MouseEvent& e) override {
        const int h = hoverAt(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            setCursorStyle(h == kHoverNone    ? visage::MouseCursor::Arrow
                           : h == kHoverPlot  ? visage::MouseCursor::Crosshair
                           : h == kHoverDepth ? visage::MouseCursor::HorizontalResize
                                              : visage::MouseCursor::Pointing);
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        hover_ = kHoverNone;
        setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const Places z = places();
        if (!z.list || e.position.x > px(z.listX + z.listW + 20.0f) || e.position.y < px(z.rowsY) ||
            WheelSteps::notches(e) == 0.0f)
            return false;
        scrollBy(-wheel_.step(e));
        return true;
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (drag_ != Drag::none)
            return; // a second button mid-gesture changes nothing
        settle();
        Model& m = context_.model;
        const int h = hoverAt(e.position.x, e.position.y);
        if (isWord(h) && !e.shouldTriggerPopup() && lifted_.keep(context_, e))
            return;
        if (h == kHoverSource) {
            chooseSource();
            return;
        }
        if (isList(h)) {
            if (e.shouldTriggerPopup() || !finger_.keep(context_, e))
                pressList(h, e);
            return;
        }
        const int slot = context_.mapSlot;
        if (slot < 0)
            return;
        const Route route = m.route(slot);
        const bool bipolar = bipolarSource(m, route.source);
        pressedRoute_ = route;
        pressedAt_ = e.position;
        if (e.shouldTriggerPopup()) {
            if (h == kHoverPlot)
                pointMenu(slot, e.position);
            else if (h >= kHoverShape0 && context_.touch) // a shape has no menu: a finger held on it picks it
                applyShape(h - kHoverShape0);
            return;
        }
        if (h >= kHoverShape0) {
            applyShape(h - kHoverShape0);
            return;
        }
        if (h == kHoverDepth) {
            m.beginMatrixEdit();
            if (e.repeatClickCount() >= 2) { // double-click: back to nothing, as on the matrix
                Route next = route;
                next.amount = 0.0f;
                m.setRoute(slot, next);
                m.endMatrixEdit();
                return;
            }
            drag_ = Drag::depth;
            button_ = e.button_id;
            written_ = route;
            lastX_ = e.position.x;
            return;
        }
        if (h == kHoverPlot) {
            edit_ = route.map.empty() ? hba::dsp::straightMap(bipolar) : route.map;
            before_ = edit_;
            // The second click of a double-click on empty space would remove the point its first click
            // just added: keep it.
            const bool second = e.repeatClickCount() >= 2;
            if (second && addedPoint_ >= 0 &&
                edit::pickPoint(edit_, innerArea(), {e.position.x, e.position.y}, px(9.0f)) == addedPoint_) {
                addedPoint_ = -1;
                return;
            }
            addedPoint_ = -1;
            const edit::Reach reach{px(9.0f), px(6.0f), px(3.0f)};
            // A press changes the curve (a point added, or removed by a double-click), takes hold of a point
            // or a line, or does nothing.
            const bool changed = gesture_.press(edit_, innerArea(), {e.position.x, e.position.y}, e.repeatClickCount(),
                                                e.isShiftDown(), reach);
            if (!changed && !gesture_.active())
                return;
            if (!fits(edit_)) { // a response keeps two points at least
                edit_ = before_;
                gesture_.release(edit_, innerArea(), true);
                return;
            }
            m.beginMatrixEdit();
            drag_ = Drag::plot;
            button_ = e.button_id;
            written_ = route;
            if (changed) {
                if (!second && edit_.count > before_.count)
                    addedPoint_ = gesture_.movingPoint();
                apply(slot);
            }
            redraw();
        }
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (const auto moved = finger_.drag(e)) {
            dragged_ -= *moved / px(rowPitch());
            const float rows = std::trunc(dragged_);
            dragged_ -= rows;
            scrollBy(static_cast<int>(rows));
            return;
        }
        Model& m = context_.model;
        if (drag_ == Drag::none)
            return;
        const int slot = context_.mapSlot;
        if (!stillWritten()) { // replaced underneath (a preset, a host's program change): let go
            finish();
            return;
        }
        const Route now = m.route(slot);
        if (drag_ == Drag::depth) {
            const float delta =
                (e.position.x - lastX_) / (px(places().sideW - 56.0f) * 0.5f) * (e.isShiftDown() ? 0.1f : 1.0f);
            lastX_ = e.position.x;
            Route next = now;
            next.amount = std::clamp(now.amount + delta, -1.0f, 1.0f);
            m.setRoute(slot, next);
            written_ = m.route(slot);
        } else if (gesture_.drag(edit_, innerArea(), {e.position.x, e.position.y}, e.isShiftDown())) {
            apply(slot);
        }
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        dragged_ = 0.0f;
        if (const auto pressed = finger_.lift(e))
            pressList(hoverAt(pressed->position.x, pressed->position.y), *pressed);
        if (const auto pressed = lifted_.lift(*this, e)) {
            const int h = hoverAt(pressed->position.x, pressed->position.y);
            const bool stayed = h == hoverAt(e.position.x, e.position.y);
            if (stayed && h == kHoverSource)
                chooseSource();
            else if (stayed && h >= kHoverShape0)
                applyShape(h - kHoverShape0);
        }
        if (drag_ == Drag::none || (e.button_id != button_ && !e.isCancelled()))
            return; // only the button that started it ends it
        // A finger held still opens the menu, and leaves what its press did undone.
        if (context_.touch && e.isCancelled() && stillWritten() &&
            std::hypot(e.position.x - pressedAt_.x, e.position.y - pressedAt_.y) <= hba::ui::TouchRouter::kSlop) {
            context_.model.setRoute(context_.mapSlot, pressedRoute_);
            addedPoint_ = -1;
        }
        // A line clicked (not dragged) gains a point on release; a cancelled release commits nothing.
        if (drag_ == Drag::plot && !e.isCancelled() && gesture_.release(edit_, innerArea(), e.isShiftDown())) {
            if (stillWritten() && fits(edit_))
                apply(context_.mapSlot);
        }
        finish();
        redraw();
    }

    ~MappingEditor() override { finish(); }

  private:
    enum class Drag { none, plot, depth };
    static constexpr int kHoverNone = -1, kHoverSource = 0, kHoverPlot = 1, kHoverDepth = 2, kHoverAdd = 3,
                         kHoverRow0 = 100, kHoverShape0 = 1000;

    // A finger's square in design pixels, no less than `designHeight`.
    float fingerTall(float designHeight) const {
        return context_.touch ? std::max(designHeight, hba::ui::TouchRouter::kSquare / context_.scale) : designHeight;
    }
    static constexpr float kPlotCaption = 20.0f, kPlotTicks = 16.0f, kNarrowDepth = 46.0f;
    int shapeColumnsIn(float width) const { // as many as read their names whole
        return std::max(kShapeCols, static_cast<int>((width + kCellGap) / (kCellW + kCellGap)));
    }
    static int shapeRows(int columns) { return (static_cast<int>(mapShapes().size()) + columns - 1) / columns; }

    Places places() const {
        Places z;
        if (!context_.narrow)
            return z;
        const float s = context_.scale;
        z.list = listRoom_.has_value();
        z.plot = plotRoom_.has_value();
        z.side = sideRoom_.has_value();
        if (z.list) {
            constexpr float kHang = 6.0f; // a chosen row's ground stands this far out at each side
            z.listX = listRoom_->x() / s + kHang;
            z.listW = listRoom_->width() / s - 2.0f * kHang;
            z.sourceY = listRoom_->y() / s + 0.5f * (fingerTall(24.0f) - 22.0f);
            z.rowsY = listRoom_->y() / s + fingerTall(24.0f);
        }
        if (z.plot) {
            constexpr float kScale = 40.0f, kLastTick = 14.0f; // its scale on the left, half of "100%" on the right
            z.plotCaptionY = plotRoom_->y() / s + 2.0f;
            z.plotX = plotRoom_->x() / s + kScale;
            z.plotY = plotRoom_->y() / s + kPlotCaption;
            z.plotW = plotRoom_->width() / s - kScale - kLastTick;
            z.plotH = std::max(40.0f, plotRoom_->height() / s - kPlotCaption - kPlotTicks);
        }
        if (z.side) {
            z.sideX = sideRoom_->x() / s;
            z.sideW = sideRoom_->width() / s;
            z.depthTop = sideRoom_->y() / s;
            z.depthBottom = z.depthTop + fingerTall(kNarrowDepth);
            z.depthCaptionY = z.depthTop + 4.0f;
            z.depthY = z.depthBottom - 24.0f;
            z.shapesY = z.depthBottom + kCellGap;
            z.shapeColumns = shapeColumnsIn(z.sideW);
            const auto columns = static_cast<float>(z.shapeColumns);
            z.cellW = (z.sideW - (columns - 1.0f) * kCellGap) / columns;
            const float bottom = sideRoom_->bottom() / s, rows = static_cast<float>(shapeRows(z.shapeColumns));
            z.cellH = (bottom - z.shapesY) / rows - kCellGap;
        }
        return z;
    }
    // The source's routes and the row that adds one.
    int listRows() const { return static_cast<int>(routesOf(context_.mapSource).size()) + 1; }

    // In a narrow window the plot and the depth, which a finger drags, are controls of their own, for the router to aim
    // at and touchTargets to count.
    void placeSpots() {
        const Places z = places();
        const bool selected = context_.narrow && hasSelection();
        const auto show = [](Hotspot& spot, bool shown) {
            if (spot.isVisible() != shown)
                spot.setVisible(shown);
            if (shown)
                spot.sync();
        };
        show(plotSpot_, selected && z.plot);
        show(depthSpot_, selected && z.side);
        const auto a = plotArea();
        plotSpot_.setBounds(a.x, a.y, a.width, a.height);
        depthSpot_.setBounds(px(z.sideX), px(z.depthTop), px(z.sideW), px(z.depthBottom - z.depthTop));
    }
    // The selected route is still one: a preset loaded while another page showed may have emptied its slot.
    bool hasSelection() const {
        const Model& m = context_.model;
        return context_.mapSlot >= 0 && context_.mapSlot < m.routeSlots() && m.route(context_.mapSlot).dest >= 0;
    }
    std::string selectedName() const {
        return hasSelection() ? context_.model.destName(context_.model.route(context_.mapSlot).dest)
                              : std::string("nothing");
    }
    std::string selectedDepth() const {
        return percentText(hasSelection() ? context_.model.route(context_.mapSlot).amount : 0.0f);
    }
    void openRouteMenu(const Hotspot& from) {
        if (hasSelection())
            routeMenu(context_.mapSlot, {from.x(), from.y()});
    }

    // The list's rows in design pixels, a finger apart down to the page's foot where fingers press them.
    float rowPitch() const {
        return context_.touch ? std::max(kRowH, hba::ui::TouchRouter::kTarget / context_.scale) : kRowH;
    }
    float rowY(float row) const { return px(places().rowsY + rowPitch() * row); }

    // The source's name answers from a finger's square above the rows.
    float sourceTop() const {
        if (context_.narrow)
            return px(places().rowsY - fingerTall(24.0f));
        return std::min(px(kSourceY),
                        context_.touch ? px(kSourceY + 24.0f) - hba::ui::TouchRouter::kTarget : px(kSourceY));
    }
    float sourceBottom() const { return px(context_.narrow ? places().rowsY : kSourceY + 24.0f); }

    // What a press picks at once and a finger as it lifts: the source's name and the shapes.
    static bool isWord(int hover) { return hover == kHoverSource || hover >= kHoverShape0; }
    void applyShape(int which) {
        Model& m = context_.model;
        const int slot = context_.mapSlot;
        const Route route = m.route(slot);
        const auto& shape = mapShapes()[static_cast<std::size_t>(which)];
        Route next = route;
        next.map = bipolarSource(m, route.source) ? shape.bipolar : shape.unipolar;
        if (!(next == route)) {
            m.beginMatrixEdit();
            m.setRoute(slot, next);
            m.endMatrixEdit();
        }
        redraw();
    }

    static bool isList(int hover) { return hover == kHoverAdd || (hover >= kHoverRow0 && hover < kHoverShape0); }
    void pressList(int hover, const visage::MouseEvent& e) {
        if (hover == kHoverAdd)
            return addDestination();
        const auto routes = routesOf(context_.mapSource);
        const int at = hover - kHoverRow0;
        if (at < 0 || at >= static_cast<int>(routes.size()))
            return;
        context_.mapSlot = routes[static_cast<std::size_t>(at)].slot;
        if (e.shouldTriggerPopup())
            routeMenu(context_.mapSlot, e.position);
        redraw();
    }
    void scrollBy(int rows) {
        const int total = static_cast<int>(routesOf(context_.mapSource).size()) + 1;
        scroll_ = std::clamp(scroll_ + rows, 0, std::max(0, total - visibleRows()));
        redraw();
    }

    std::vector<Held> routesOf(int source) const {
        std::vector<Held> out;
        const Model& m = context_.model;
        for (int i = 0; i < m.routeSlots(); ++i) {
            const Route r = m.route(i);
            if (source != kNoSource && r.source == source && r.dest >= 0)
                out.push_back({i, r});
        }
        return out;
    }

    // Changes whenever anything drawn changes: the source's routes and maps, the selection, the hover,
    // the gesture, and where the source is playing.
    float key() const {
        const Model& m = context_.model;
        float k = static_cast<float>(context_.mapSource * 31 + context_.mapSlot * 7 + hover_ * 3 + scroll_ * 5) +
                  static_cast<float>(gesture_.movingPoint()) * 0.37f + std::round(context_.scale * 100.0f);
        if (drag_ == Drag::plot) {
            for (int i = 0; i < edit_.count; ++i) {
                const auto& pt = edit_.points[static_cast<std::size_t>(i)];
                k += (pt.x * 2.3f + pt.y * 5.1f + pt.tension * 0.7f) * static_cast<float>(i + 3);
            }
        }
        for (int i = 0; i < m.routeSlots(); ++i) {
            const Route r = m.route(i);
            if (r.source != context_.mapSource)
                continue;
            k += (r.amount * 3.7f + static_cast<float>(r.dest) * 0.13f + static_cast<float>(r.map.count) * 1.9f) *
                 static_cast<float>(i + 1);
            for (int p = 0; p < r.map.count; ++p) {
                const auto& pt = r.map.points[static_cast<std::size_t>(p)];
                k += (pt.x * 2.3f + pt.y * 5.1f + pt.tension * 0.7f) * static_cast<float>(p + 1);
            }
        }
        float across = 0.0f;
        if (sourceAcross(m, context_.mapSource, across))
            k += across * 1013.0f + 0.5f;
        return k;
    }

    const Route* selectedRoute(const std::vector<Held>& routes) const {
        for (const Held& h : routes) {
            if (h.slot == context_.mapSlot)
                return &h.route;
        }
        return nullptr;
    }

    // Keeps the source and the selected route meaningful: a source that has routes (a macro first), and
    // one of its routes.
    void settle() {
        const Model& m = context_.model;
        if (context_.mapSource <= kNoSource || context_.mapSource >= m.sourceCount()) {
            int pick = kNoSource;
            for (int k = 0; k < m.macroCount() && pick == kNoSource; ++k) {
                if (!routesOf(m.macroSource(k)).empty())
                    pick = m.macroSource(k);
            }
            for (int i = 0; i < m.routeSlots() && pick == kNoSource; ++i)
                pick = m.route(i).source;
            if (pick == kNoSource && m.macroCount() > 0)
                pick = m.macroSource(0);
            context_.mapSource = pick == kNoSource ? std::min(1, m.sourceCount() - 1) : pick;
        }
        const auto routes = routesOf(context_.mapSource);
        if (!selectedRoute(routes))
            context_.mapSlot = routes.empty() ? -1 : routes.front().slot;
        if (context_.mapSource != shownSource_)
            scroll_ = 0;
        const int rows = visibleRows();
        // Keep the selection in view, also when the window's size changed how many rows show.
        if (context_.mapSource != shownSource_ || context_.mapSlot != shownSlot_ || rows != shownRows_) {
            for (int i = 0; i < static_cast<int>(routes.size()); ++i) {
                if (routes[static_cast<std::size_t>(i)].slot == context_.mapSlot) {
                    if (i < scroll_)
                        scroll_ = i;
                    else if (i >= scroll_ + visibleRows())
                        scroll_ = i - visibleRows() + 1;
                }
            }
            shownSource_ = context_.mapSource;
            shownSlot_ = context_.mapSlot;
            shownRows_ = rows;
        }
        const int total = static_cast<int>(routes.size()) + 1;
        scroll_ = std::clamp(scroll_, 0, std::max(0, total - visibleRows()));
    }

    MapCurve activeMap(const Route& route, bool bipolar) const {
        if (drag_ == Drag::plot)
            return edit_;
        return route.map.empty() ? hba::dsp::straightMap(bipolar) : route.map;
    }

    static bool fits(const MapCurve& map) { return map.count >= 2; }

    // Whether the route being edited is as this last wrote it. While the host holds its depth it may move that
    // meanwhile: the edit goes on from there, and undoing the press leaves the depth there.
    bool stillWritten() {
        const Route now = context_.model.route(context_.mapSlot);
        if (context_.model.hostHoldsDepth(context_.mapSlot) && now.amount != written_.amount)
            written_.amount = pressedRoute_.amount = now.amount;
        return now == written_;
    }

    void apply(int slot) {
        Route next = context_.model.route(slot);
        next.map = tidy(edit_, bipolarSource(context_.model, next.source));
        context_.model.setRoute(slot, next);
        written_ = context_.model.route(slot);
    }

    void finish() {
        if (gesture_.active()) {
            MapCurve scratch = edit_; // let go without adding the point a clicked line would add
            gesture_.release(scratch, innerArea(), true);
        }
        if (drag_ == Drag::none)
            return;
        drag_ = Drag::none;
        context_.model.endMatrixEdit(); // a press that changed nothing leaves no undo step
    }

    visage::Path trace(const MapCurve& map, const edit::Area& inner) const {
        visage::Path path;
        constexpr int kSamples = 180;
        for (int i = 0; i <= kSamples; ++i) {
            const float x = static_cast<float>(i) / static_cast<float>(kSamples);
            const float px_ = edit::toX(inner, x), py_ = edit::toY(inner, hba::dsp::evaluateMap(map, x));
            if (i == 0)
                path.moveTo(px_, py_);
            else
                path.lineTo(px_, py_);
        }
        return path;
    }

    edit::Area plotArea() const {
        const Places z = places();
        return {px(z.plotX), px(z.plotY), px(z.plotW), px(z.plotH)};
    }
    edit::Area innerArea() const {
        const auto a = plotArea();
        const float pad = px(7.0f);
        return {a.x + pad, a.y + pad, a.width - 2.0f * pad, a.height - 2.0f * pad};
    }

    int visibleRows() const {
        if (context_.narrow)
            return listRoom_
                       ? std::max(1,
                                  static_cast<int>((listRoom_->bottom() - px(places().rowsY)) / px(rowPitch()) + 0.01f))
                       : 1;
        const float bottom = context_.touch ? std::max(kRowsBottom, height() / context_.scale) : kRowsBottom;
        return std::max(1, static_cast<int>((bottom - kRowsY) / rowPitch()));
    }

    edit::Area shapeCell(int i) const {
        const Places z = places();
        const int col = i % z.shapeColumns, rowIndex = i / z.shapeColumns;
        return {px(z.sideX + static_cast<float>(col) * (z.cellW + kCellGap)),
                px(z.shapesY + static_cast<float>(rowIndex) * (z.cellH + kCellGap)), px(z.cellW), px(z.cellH)};
    }

    int hoverAt(float x, float y) const {
        const Places z = places();
        if (z.list && x >= px(z.listX) && x <= px(z.listX + z.listW) && y >= sourceTop() && y < sourceBottom())
            return kHoverSource;
        if (z.list && x >= px(z.listX - 6.0f) && x <= px(z.listX + z.listW + 6.0f) && y >= px(z.rowsY) &&
            y < rowY(static_cast<float>(visibleRows()))) {
            const int at = static_cast<int>((y - px(z.rowsY)) / px(rowPitch())) + scroll_;
            const int count = static_cast<int>(routesOf(context_.mapSource).size());
            if (at < count)
                return kHoverRow0 + at;
            return at == count ? kHoverAdd : kHoverNone;
        }
        const auto a = plotArea();
        if (z.plot && x >= a.x && x <= a.x + a.width && y >= a.y && y <= a.y + a.height)
            return context_.mapSlot >= 0 ? kHoverPlot : kHoverNone;
        if (!z.side)
            return kHoverNone;
        if (x >= px(z.sideX) && x <= px(z.sideX + z.sideW) && y >= px(z.depthTop) && y < px(z.depthBottom))
            return context_.mapSlot >= 0 ? kHoverDepth : kHoverNone;
        for (int i = 0; i < static_cast<int>(mapShapes().size()); ++i) {
            const auto c = shapeCell(i);
            if (x >= c.x && x <= c.x + c.width && y >= c.y && y <= c.y + c.height)
                return context_.mapSlot >= 0 ? kHoverShape0 + i : kHoverNone;
        }
        return kHoverNone;
    }

    void chooseSource() {
        const Model& m = context_.model;
        visage::PopupMenu menu;
        // Sources already moving something first, then the rest.
        bool any = false;
        for (int s = 1; s < m.sourceCount(); ++s) {
            if (!routesOf(s).empty()) {
                menu.addOption(s, std::string(m.source(s).name)).select(s == context_.mapSource);
                any = true;
            }
        }
        if (any)
            menu.addBreak();
        for (int s = 1; s < m.sourceCount(); ++s) {
            if (routesOf(s).empty())
                menu.addOption(s, std::string(m.source(s).name)).select(s == context_.mapSource);
        }
        menu.onSelection() = [this](int s) {
            if (s <= kNoSource || s >= context_.model.sourceCount())
                return;
            context_.mapSource = s;
            context_.mapSlot = -1;
            scroll_ = 0;
            redraw();
        };
        context_.showMenu(menu, *this, {px(places().listX + 60.0f), sourceBottom()});
    }

    void addDestination() {
        Model& m = context_.model;
        const int source = context_.mapSource;
        if (source <= kNoSource)
            return;
        const int row = std::min(static_cast<int>(routesOf(source).size()) - scroll_, visibleRows() - 1);
        const visage::Point under{px(places().listX), rowY(static_cast<float>(row + 1))};
        visage::PopupMenu menu;
        bool room = false;
        for (int i = 0; i < m.routeSlots() && !room; ++i)
            room = m.route(i).source == kNoSource;
        if (!room) {
            menu.addOption(-1, "Every matrix slot is in use").enable(false);
            context_.showMenu(menu, *this, context_.narrow ? under : visage::Point{px(kListX), px(kRowsY)});
            return;
        }
        const auto dests = m.destinations();
        for (const std::string& group : m.destGroupOrder()) {
            visage::PopupMenu sub(group);
            for (int p : dests) {
                if (m.destGroup(p) == group)
                    sub.addOption(p, m.destName(p)).enable(m.findRoute(source, p) < 0);
            }
            menu.addSubMenu(std::move(sub));
        }
        menu.onSelection() = [this, source](int dest) {
            Model& model = context_.model;
            if (dest < 0 || source != context_.mapSource)
                return;
            const int slot = model.ensureRoute(source, dest);
            if (slot >= 0)
                context_.mapSlot = slot;
            redraw();
        };
        context_.showMenu(menu, *this, under);
    }

    // A point's segment (how it reaches the next point), or the point gone; on empty plot, the route's menu.
    void pointMenu(int slot, visage::Point at) {
        const Route held = context_.model.route(slot);
        const bool bipolar = bipolarSource(context_.model, held.source);
        const MapCurve curve = held.map.empty() ? hba::dsp::straightMap(bipolar) : held.map;
        const int point = edit::pickPoint(curve, innerArea(), {at.x, at.y}, px(9.0f));
        if (point < 0) {
            routeMenu(slot, at);
            return;
        }
        const auto segment = curve.points[static_cast<std::size_t>(point)].segment;
        const bool last = point == curve.count - 1; // nothing follows the last point
        visage::PopupMenu menu;
        menu.addOption(1, "Line").select(segment == Segment::line).enable(!last);
        menu.addOption(2, "Smooth").select(segment == Segment::smooth).enable(!last);
        menu.addOption(3, "Hold").select(segment == Segment::hold).enable(!last);
        menu.addBreak();
        menu.addOption(4, "Delete point").enable(curve.count > 2);
        menu.onSelection() = [this, slot, held, point, bipolar](int option) {
            Model& model = context_.model;
            Route r = model.route(slot);
            if (r.source != held.source || r.dest != held.dest || !(r.map == held.map))
                return; // changed while the menu was open
            MapCurve map = r.map.empty() ? hba::dsp::straightMap(bipolar) : r.map;
            if (point >= map.count)
                return;
            if (option >= 1 && option <= 3 && point < map.count - 1) {
                map.points[static_cast<std::size_t>(point)].segment = option == 1   ? Segment::line
                                                                      : option == 2 ? Segment::smooth
                                                                                    : Segment::hold;
            } else if (option == 4 && map.count > 2) {
                for (int i = point; i < map.count - 1; ++i)
                    map.points[static_cast<std::size_t>(i)] = map.points[static_cast<std::size_t>(i + 1)];
                --map.count;
            } else {
                return;
            }
            r.map = tidy(map, bipolar);
            if (r == model.route(slot))
                return;
            model.beginMatrixEdit();
            model.setRoute(slot, r);
            model.endMatrixEdit();
            redraw();
        };
        context_.showMenu(menu, *this, at);
    }

    // At `at` in a narrow window, whose editor covers all of its page; in the deck under the editor.
    void routeMenu(int slot, visage::Point at) {
        Model& m = context_.model;
        const Route held = m.route(slot);
        visage::PopupMenu menu;
        menu.addOption(1, "Straight response").enable(!held.map.empty());
        menu.addOption(4, "Copy response");
        menu.addOption(5, "Paste response").enable(context_.mapClipboard.has_value());
        menu.addBreak();
        menu.addOption(2, "Invert depth");
        menu.addOption(3, "Remove route");
        menu.onSelection() = [this, slot, held](int option) {
            Model& model = context_.model;
            Route r = model.route(slot);
            if (r.source != held.source || r.dest != held.dest)
                return; // replaced while the menu was open
            if (option == 4) {
                context_.mapClipboard = r.map;
                return;
            }
            if (option == 1)
                r.map = {};
            else if (option == 5 && context_.mapClipboard)
                r.map = *context_.mapClipboard;
            else if (option == 2)
                r.amount = -r.amount;
            else if (option == 3)
                r = Route{};
            else
                return;
            if (r == model.route(slot))
                return;
            model.beginMatrixEdit();
            model.setRoute(slot, r);
            model.endMatrixEdit();
            redraw();
        };
        if (context_.narrow)
            context_.showMenu(menu, *this, at);
        else
            context_.showMenu(menu, *this);
    }

    Hotspot &plotSpot_, &depthSpot_;
    // Where a narrow window's leaf has each part, in the page; nothing where it has not.
    std::optional<visage::Bounds> plotRoom_, listRoom_, sideRoom_;
    edit::Gesture gesture_{};
    MapCurve edit_{}, before_{};
    Route written_{};
    Route pressedRoute_{}; // the route and the point as a press found them
    visage::Point pressedAt_{};
    int addedPoint_ = -1; // the point the last single click added (a double-click keeps it)
    int shownSource_ = kNoSource, shownSlot_ = -1, shownRows_ = 0;
    Drag drag_ = Drag::none;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    int hover_ = kHoverNone, scroll_ = 0;
    DraggedPress finger_;  // on the list
    LiftedPress lifted_;   // on the source's name or a shape
    float dragged_ = 0.0f; // the part of a row a finger has dragged the list
    WheelSteps wheel_{*this};
    float lastX_ = 0.0f, drawnKey_ = -1.0f;
};

std::string mappingTitle(const Context& context) {
    const Model& m = context.model;
    const int s = context.mapSource;
    if (s <= kNoSource || s >= m.sourceCount())
        return "Responses";
    const auto info = m.source(s);
    std::string title(info.name);
    if (info.macro >= 0) {
        const std::string named = m.macroName(info.macro);
        if (!named.empty() && named != title)
            title += "  \xc2\xb7  " + named;
    }
    return title;
}

} // namespace

std::unique_ptr<Panel> makeResponsesPage(Context& context) {
    auto page =
        std::make_unique<Page>(context, "MOTION  \xc2\xb7  RESPONSES", [&context] { return mappingTitle(context); });
    auto& editor = page->own<MappingEditor>(context);
    // It covers the page, however tall. In a narrow window its parts turn with the page's leaves.
    page->drawn(editor, editor.narrowRows(), "Response");
    page->onLayout = [&view = *page, &editor] { editor.setBounds(0.0f, 0.0f, view.width(), view.height()); };
    return page;
}

std::vector<EndLabel> endLabels(const std::vector<float>& ends, float gap) {
    std::vector<std::size_t> order(ends.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&ends](std::size_t a, std::size_t b) { return ends[a] < ends[b]; });
    std::vector<EndLabel> labels;
    for (const std::size_t i : order) {
        if (labels.empty() || ends[i] - labels.back().y >= gap)
            labels.push_back({ends[i], {}});
        labels.back().curves.push_back(i);
    }
    return labels;
}

std::string sharedName(const Context& context, const std::vector<std::string>& names, float width, float designSize) {
    for (std::size_t shown = names.size(); shown > 0; --shown) {
        std::string label;
        for (std::size_t i = 0; i < shown; ++i)
            label += (i > 0 ? ", " : "") + names[i];
        if (shown < names.size())
            label += " +" + std::to_string(names.size() - shown);
        if (shown == 1 || textWidth(context, label, designSize) <= width)
            return label;
    }
    return {};
}

void drawMapGlyph(visage::Canvas& canvas, const Context& context, const Route& route, bool bipolar, float x, float y,
                  float w, float h, float alpha) {
    const Theme& t = context.theme;
    const MapCurve map = route.map.empty() ? hba::dsp::straightMap(bipolar) : route.map;
    // The full swing, as the plot draws it, so a glyph keeps its scale when its response is first drawn.
    const float lo = -1.0f;
    visage::Path path;
    constexpr int kSamples = 40;
    for (int i = 0; i <= kSamples; ++i) {
        const float u = static_cast<float>(i) / static_cast<float>(kSamples);
        const float v = std::clamp(hba::dsp::evaluateMap(map, u), lo, 1.0f);
        const float px_ = x + w * u, py_ = y + h * (1.0f - (v - lo) / (1.0f - lo));
        if (i == 0)
            path.moveTo(px_, py_);
        else
            path.lineTo(px_, py_);
    }
    canvas.setColor(route.map.empty() ? t.inkA(0.3f * alpha) : t.inkA(alpha));
    canvas.stroke(path, 0.0f, 0.0f, x + w + 2.0f, y + h + 2.0f, std::max(1.0f, context.px(1.2f)));
}

const std::vector<MapShape>& mapShapes() {
    static const std::vector<MapShape> shapes = [] {
        using hba::dsp::maps::make;
        // A shape is drawn for a unipolar source (0..1 up); a bipolar source's spans -1..1.
        const auto shape = [](std::string name, MapCurve unipolar) {
            MapCurve bipolar = unipolar;
            for (int i = 0; i < bipolar.count; ++i) {
                auto& y = bipolar.points[static_cast<std::size_t>(i)].y;
                y = 2.0f * y - 1.0f;
            }
            return MapShape{std::move(name), unipolar, bipolar};
        };
        std::vector<MapShape> out;
        out.push_back({"Straight", {}, {}});
        out.push_back(shape("Ease in", make({{0.0f, 0.0f, 0.6f}, {1.0f, 1.0f}})));
        out.push_back(shape("Ease out", make({{0.0f, 0.0f, -0.6f}, {1.0f, 1.0f}})));
        out.push_back(shape("S-curve", make({{0.0f, 0.0f, 0.0f, Segment::smooth}, {1.0f, 1.0f}})));
        out.push_back(shape("Late", make({{0.0f, 0.0f}, {0.5f, 0.0f}, {1.0f, 1.0f}})));
        out.push_back(shape("Early", make({{0.0f, 0.0f}, {0.5f, 1.0f}, {1.0f, 1.0f}})));
        out.push_back(shape("Peak", make({{0.0f, 0.0f}, {0.5f, 1.0f}, {1.0f, 0.0f}})));
        out.push_back(shape("Steps", make({{0.0f, 0.0f, 0.0f, Segment::hold},
                                           {0.25f, 1.0f / 3.0f, 0.0f, Segment::hold},
                                           {0.5f, 2.0f / 3.0f, 0.0f, Segment::hold},
                                           {0.75f, 1.0f, 0.0f, Segment::hold},
                                           {1.0f, 1.0f}})));
        out.push_back(shape("Invert", make({{0.0f, 1.0f}, {1.0f, 0.0f}})));
        return out;
    }();
    return shapes;
}

} // namespace hba::kit
