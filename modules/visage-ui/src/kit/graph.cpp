// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/graph.h"

#include <hba/core/param_math.h>
#include <hba/ui/touch_router.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>

namespace hba::kit {

namespace {
constexpr float kFine = 0.1f;
constexpr float kReach = 16.0f; // design px around a handle that take hold of it
constexpr float kTraceMargin = 6.0f; // design px a trace may run past the plot, so a glow at its edge is not cut off
} // namespace

// An axis may run either way (a vowel chart puts high frequencies on the left).
float Axis::unit(float v) const {
    if (log) {
        const float lo = std::max(min, 1.0e-6f), hi = std::max(max, 1.0e-6f);
        return lo == hi ? 0.0f : std::log(std::max(v, 1.0e-6f) / lo) / std::log(hi / lo);
    }
    if (root) {
        const float t = max == min ? 0.0f : (v - min) / (max - min);
        return t < 0.0f ? -std::sqrt(-t) : std::sqrt(t); // keeps its sign, so the inverse holds either side
    }
    return max == min ? 0.0f : (v - min) / (max - min);
}

float Axis::value(float u) const {
    if (log) {
        const float lo = std::max(min, 1.0e-6f), hi = std::max(max, 1.0e-6f);
        return lo * std::pow(hi / lo, u);
    }
    if (root)
        return min + (max - min) * u * std::abs(u);
    return min + (max - min) * u;
}

Graph::Handle handle(Model& model, std::string name, int x, int y) {
    Graph::Handle h;
    h.name = std::move(name);
    h.x = x;
    h.y = y;
    if (x >= 0 && model.reportsPlayed(x))
        h.liveX = [&model, x] { return model.played(x); };
    if (y >= 0 && model.reportsPlayed(y))
        h.liveY = [&model, y] { return model.played(y); };
    return h;
}

std::vector<GridLine> frequencyLines(float lo, float hi) {
    std::vector<GridLine> out;
    for (float decade = 10.0f; decade <= 100000.0f; decade *= 10.0f) {
        for (float step : {1.0f, 2.0f, 5.0f}) {
            const float f = decade * step;
            if (f < lo * 0.999f || f > hi * 1.001f)
                continue;
            std::string label;
            label = f >= 1000.0f ? std::to_string(static_cast<int>(f / 1000.0f)) + "k"
                                 : std::to_string(static_cast<int>(f));
            out.push_back({f, label, step == 1.0f});
        }
    }
    return out;
}

Graph::Graph(Context& context) : ctx_(context) { ctx_.live.push_back(this); }

Graph::~Graph() {
    for (Hold& hold : holds_)
        finish(hold);
    holds_.clear();
    releasePart();
    std::erase(ctx_.live, static_cast<Live*>(this));
    ctx_.eraseModTargets(this);
    if (hover_ >= 0 && ctx_.hoverParam == primary(handles_[static_cast<std::size_t>(hover_)]))
        ctx_.hoverParam = -1;
}

std::size_t Graph::addHandle(Handle handle) {
    const std::size_t index = handles_.size();
    const int param = primary(handle);
    handles_.push_back(std::move(handle));
    glow_.emplace_back();
    if (takesSource(handles_.back()))
        ctx_.modTargets.push_back({this, param, [this, index](float x, float y) { return landsOn(index, x, y); }});
    return index;
}

bool Graph::takesSource(const Handle& h) const { return primary(h) >= 0 && ctx_.model.reach(primary(h)) > 0.0f; }

bool Graph::landsOn(std::size_t index, float x, float y) const {
    const auto from = [&](std::size_t i) {
        const visage::Point u = unitOf(i);
        return std::hypot(x - toX(u.x), y - toY(u.y));
    };
    const float d = from(index);
    if (!isShown(index) || d >= handleReach())
        return false;
    for (std::size_t i = 0; i < handles_.size(); ++i) {
        if (i != index && isShown(i) && takesSource(handles_[i]) && from(i) < d)
            return false;
    }
    return true;
}

void Graph::setInsets(float left, float top, float right, float bottom) {
    insetL_ = left;
    insetT_ = top;
    insetR_ = right;
    insetB_ = bottom;
}

float Graph::unitAlong(const Handle& h, bool horizontal, bool played) const {
    const int id = horizontal ? h.x : h.y;
    if (id < 0)
        return horizontal ? h.fixedX : h.fixedY;
    float v = ctx_.model.get(id);
    const auto& live = horizontal ? h.liveX : h.liveY;
    if (played && live)
        v = live();
    const auto& map = horizontal ? h.xUnit : h.yUnit;
    if (map)
        return map(v);
    const auto& s = ctx_.model.param(id);
    return hba::core::toNormalisedLogSkew(v, s.min, s.max, s.def, s.skew, true);
}

visage::Point Graph::unitOf(std::size_t index, bool played) const {
    const Handle& h = handles_[index];
    if (h.place)
        return h.place(played);
    return {unitAlong(h, true, played), unitAlong(h, false, played)};
}

float Graph::handleReach() const {
    return ctx_.touch ? std::max(px(kReach), hba::ui::TouchRouter::kReach) : px(kReach);
}

float Graph::glow(std::size_t index) const { return index < glow_.size() ? glow_[index].value : 0.0f; }

float Graph::traceUnit(float unit) const {
    const float margin = px(kTraceMargin) / plotH();
    return std::clamp(unit, -margin, 1.0f + margin);
}

bool Graph::inPlot(float x, float y) const {
    return x >= plotX() && x <= plotX() + plotW() && y >= plotY() && y <= plotY() + plotH();
}

visage::Point Graph::unitAt(float x, float y) const {
    return {std::clamp((x - plotX()) / plotW(), 0.0f, 1.0f), std::clamp(1.0f - (y - plotY()) / plotH(), 0.0f, 1.0f)};
}

int Graph::partAt(float x, float y) const { return parts_.at && inPlot(x, y) ? parts_.at(unitAt(x, y)) : -1; }

void Graph::releasePart() {
    if (partHeld_ < 0)
        return;
    partHeld_ = -1;
    partFinger_ = -1;
    if (parts_.release)
        parts_.release();
}

int Graph::nearest(float x, float y, float reach, bool bringable) const {
    int best = -1;
    if (plotOnly && !inPlot(x, y))
        reach = std::min(reach, ctx_.touch ? handleReach() : px(6.0f));
    float bestD = reach * reach;
    for (std::size_t i = 0; i < handles_.size(); ++i) {
        if ((bringable && handles_[i].grabOnly) || !isShown(i) || holds(static_cast<int>(i)))
            continue;
        const visage::Point u = unitOf(i);
        const float dx = x - toX(u.x), dy = y - toY(u.y);
        const float d = dx * dx + dy * dy;
        if (d < bestD) {
            bestD = d;
            best = static_cast<int>(i);
        }
    }
    return best;
}

void Graph::moveTo(Handle& h, float ux, float uy) {
    ux = std::clamp(ux, 0.0f, 1.0f);
    uy = std::clamp(uy, 0.0f, 1.0f);
    if (h.pick) {
        h.pick({ux, uy});
        return;
    }
    auto& m = ctx_.model;
    const auto set = [&m](int id, float unit, const std::function<float(float)>& back) {
        if (id < 0)
            return;
        const auto& s = m.param(id);
        const float v = back ? back(unit) : hba::core::fromNormalisedLogSkew(unit, s.min, s.max, s.def, s.skew, true);
        m.set(id, std::clamp(v, std::min(s.min, s.max), std::max(s.min, s.max)));
    };
    set(h.x, ux, h.xValue);
    set(h.y, uy, h.yValue);
}

void Graph::nudge(int id, float delta) {
    // A relative drag or a wheel step: through the parameter's own normalised range.
    auto& m = ctx_.model;
    const auto& s = m.param(id);
    if (s.kind != Kind::continuous) {
        if (delta != 0.0f)
            m.set(id, std::clamp(m.get(id) + (delta > 0.0f ? 1.0f : -1.0f), s.min, s.max));
        return;
    }
    const float n = hba::core::toNormalisedLogSkew(m.get(id), s.min, s.max, s.def, s.skew, true);
    m.set(id, hba::core::fromNormalisedLogSkew(std::clamp(n + delta, 0.0f, 1.0f), s.min, s.max, s.def, s.skew, true));
}

void Graph::open(Hold& hold) {
    if (hold.open)
        return;
    const Handle& h = handles_[static_cast<std::size_t>(hold.handle)];
    if (h.x >= 0 && h.y >= 0)
        ctx_.model.beginPair(h.x, h.y);
    else
        ctx_.model.begin(primary(h));
    hold.open = true;
}

void Graph::finish(Hold& hold) {
    if (!hold.open)
        return;
    const Handle& h = handles_[static_cast<std::size_t>(hold.handle)];
    if (h.x >= 0 && h.y >= 0)
        ctx_.model.endPair(h.x, h.y);
    else if (primary(h) >= 0)
        ctx_.model.end(primary(h));
    hold.open = false;
}

Graph::Hold* Graph::holdOf(int finger) {
    const auto it = std::find_if(holds_.begin(), holds_.end(), [finger](const Hold& h) { return h.finger == finger; });
    return it == holds_.end() ? nullptr : &*it;
}

bool Graph::holds(int handle) const {
    return std::any_of(holds_.begin(), holds_.end(), [handle](const Hold& h) { return h.handle == handle; });
}

bool Graph::inPlay(const Handle& h) const {
    const auto& m = ctx_.model;
    return (h.x < 0 && h.y < 0) || (h.x >= 0 && m.inPlay(h.x)) || (h.y >= 0 && m.inPlay(h.y));
}

float Graph::key() const {
    auto& m = ctx_.model;
    float k = static_cast<float>(ctx_.hoverSource * 7 + ctx_.dragSource * 13 + ctx_.dropTarget * 17) +
              m.wiredKey() * 0.37f + std::round(ctx_.scale * 100.0f);
    const bool live = m.sounding();
    for (std::size_t i = 0; i < handles_.size(); ++i) {
        const Handle& h = handles_[i];
        const float w = static_cast<float>(i + 1) * 1.618f;
        if (!isShown(i))
            k += w * 0.29f;
        if (!inPlay(h))
            k += w * 0.41f;
        for (int id : {h.x, h.y}) {
            if (id >= 0)
                k += m.get(id) * w;
        }
        if (live) {
            if (h.liveX)
                k += h.liveX() * w * 0.71f;
            if (h.liveY)
                k += h.liveY() * w * 0.53f;
        }
        k += glow_[i].value * w * 3.1f;
    }
    if (watch)
        k += watch() * 0.913f;
    k += static_cast<float>(partHover_) * 0.173f + static_cast<float>(partHeld_) * 0.311f;
    return k + (live ? 0.5f : 0.0f);
}

void Graph::tick() {
    if (!isDrawing()) // hidden, or on a page that is: nothing to measure or draw
        return;
    if (hover_ >= 0 && !isShown(static_cast<std::size_t>(hover_)))
        hover_ = -1; // gone from under the pointer
    for (std::size_t i = 0; i < glow_.size(); ++i) {
        const int idx = static_cast<int>(i);
        glow_[i].target = holds(idx) ? 1.0f : (idx == hover_ ? 0.6f : 0.0f);
        glow_[i].step(ctx_.dt, 0.05f);
    }
    // The animation runs every frame it is visible, whether or not something else has asked for a
    // redraw: it may be measuring what it will draw.
    const bool moving = animate && animate();
    if (moving || key() != drawnKey_)
        redraw();
}

void Graph::draw(visage::Canvas& canvas) {
    drawnKey_ = key();
    if (onPaint)
        onPaint(canvas, *this);
    drawHandles(canvas);
    if (!description_.empty() && hover_ < 0 && holds_.empty()) {
        std::vector<visage::Point> handles;
        for (std::size_t i = 0; i < handles_.size(); ++i) {
            if (!isShown(i))
                continue;
            const visage::Point u = unitOf(i);
            handles.push_back({toX(u.x), toY(u.y)});
        }
        drawDescription(canvas, ctx_, description_, describeX_, describeY_, width(), height(), handles);
    }
}

visage::Bounds descriptionBounds(const Context& ctx, const std::string& said, float x, float y, float width,
                                 float height, const std::vector<visage::Point>& avoid) {
    const float w = textWidth(ctx, said, 10.5f) + ctx.px(14.0f), hgt = ctx.px(19.0f), edge = ctx.px(2.0f);
    const float reach = ctx.px(10.0f); // a handle's ring at its largest, and air
    const auto inside = [&](float bx, float by) {
        bx = std::clamp(bx, edge, std::max(edge, width - w - edge));
        if (height > 0.0f)
            by = std::clamp(by, edge, std::max(edge, height - hgt - edge));
        return visage::Bounds(bx, std::max(by, edge), w, hgt);
    };
    const float above = y - hgt - ctx.px(8.0f), below = y + ctx.px(14.0f);
    const float right = x + ctx.px(12.0f), left = x - ctx.px(12.0f) - w;
    // Above the pointer reads first; where the frame has no room above, below.
    const bool roomAbove = above >= edge;
    const visage::Bounds places[] = {inside(right, roomAbove ? above : below), inside(right, roomAbove ? below : above),
                                     inside(left, roomAbove ? above : below), inside(left, roomAbove ? below : above)};
    const auto clearance = [&](const visage::Bounds& b) {
        float nearest = std::numeric_limits<float>::max();
        for (const auto& p : avoid) {
            const visage::Point c = b.clampPoint(p);
            nearest = std::min(nearest, std::hypot(p.x - c.x, p.y - c.y));
        }
        return nearest;
    };
    const visage::Bounds* best = &places[0];
    float bestClear = -1.0f;
    for (const auto& place : places) {
        const float clear = clearance(place);
        if (clear >= reach)
            return place;
        if (clear > bestClear) {
            bestClear = clear;
            best = &place;
        }
    }
    return *best;
}

void drawDescription(visage::Canvas& canvas, const Context& ctx, const std::string& said, float x, float y, float width,
                     float height, const std::vector<visage::Point>& avoid) {
    // Beside the pointer, kept inside the frame and off the handles, in the handle labels' style.
    const auto& t = ctx.theme;
    const visage::Bounds b = descriptionBounds(ctx, said, x, y, width, height, avoid);
    const float bx = b.x(), by = b.y(), w = b.width(), hgt = b.height();
    canvas.setColor(t.bgA(0.9f));
    canvas.roundedRectangle(bx, by, w, hgt, ctx.px(4.0f));
    canvas.setColor(t.inkA(0.18f));
    canvas.roundedRectangleBorder(bx, by, w, hgt, ctx.px(4.0f), std::max(1.0f, ctx.px(0.8f)));
    text(canvas, ctx, said, bx, by, w, hgt, 10.5f, 0.92f, Weight::regular, visage::Font::kCenter);
}

void Graph::drawHandles(visage::Canvas& canvas) {
    const auto& t = ctx_.theme;
    auto& m = ctx_.model;
    const bool live = m.sounding();
    for (std::size_t i = 0; i < handles_.size(); ++i) {
        if (!isShown(i))
            continue;
        const Handle& h = handles_[i];
        const visage::Point u = unitOf(i), p = unitOf(i, true);
        const float sx = toX(u.x), sy = toY(u.y);
        const float g = glow_[i].value;
        // As dim as a tape out of play, and as whole as one in the hand.
        const float presence = inPlay(h) ? 1.0f : lerp(kOutOfPlay, 1.0f, std::min(1.0f, g / 0.6f));

        // Where modulation plays it, trailing from where it is set.
        if (live && (h.liveX || h.liveY || h.place)) {
            const float lx = toX(p.x), ly = toY(p.y);
            if (std::hypot(lx - sx, ly - sy) > px(1.5f)) {
                canvas.setColor(t.accentA(0.55f));
                canvas.segment(sx, sy, lx, ly, px(1.0f), true);
                canvas.setColor(t.accent);
                canvas.circle(lx - px(2.6f), ly - px(2.6f), px(5.2f));
            }
        }

        // A source under the pointer that moves this handle, or a carried one about to land on it.
        bool lit = false;
        if (ctx_.hoverSource != kNoSource) {
            for (int id : {h.x, h.y})
                lit = lit || (id >= 0 && m.findRoute(ctx_.hoverSource, id) >= 0);
        }
        const int param = primary(h);
        const bool canLand = ctx_.dragSource != kNoSource && param >= 0 && m.reach(param) > 0.0f;
        const auto* target = ctx_.landingTarget();
        const bool landing = canLand && target != nullptr && target->frame == this && target->param == param;

        const float r = px(lerp(4.6f, 6.0f, g));
        if (g > 0.01f || landing) {
            canvas.setColor(landing ? t.accentA(0.25f) : t.inkA(0.13f * g));
            canvas.circle(sx - r * 2.3f, sy - r * 2.3f, r * 4.6f);
        }
        canvas.setColor(hba::ui::colour::lerpArgb(t.bg, t.ink, g));
        canvas.circle(sx - r, sy - r, 2.0f * r);
        canvas.setColor(lit || landing ? t.accent : t.inkA(canLand ? 0.5f : presence));
        canvas.ring(sx - r, sy - r, 2.0f * r, px(lit || landing ? 1.6f : 1.3f));

        // Its name and values while hovered or held.
        if (g > 0.02f && !h.name.empty()) {
            std::string label = h.name;
            for (int id : {h.x, h.y}) {
                if (id >= 0)
                    label += "  " + m.format(id, m.get(id));
            }
            const float w = textWidth(ctx_, label, 10.5f) + px(14.0f), hgt = px(19.0f);
            float bx = std::clamp(sx - w * 0.5f, px(2.0f), std::max(px(2.0f), width() - w - px(2.0f)));
            float by = sy - r - px(10.0f) - hgt;
            if (by < px(2.0f))
                by = sy + r + px(10.0f);
            canvas.setColor(t.bgA(0.86f * g));
            canvas.roundedRectangle(bx, by, w, hgt, px(4.0f));
            canvas.setColor(t.inkA(0.18f * g));
            canvas.roundedRectangleBorder(bx, by, w, hgt, px(4.0f), std::max(1.0f, px(0.8f)));
            text(canvas, ctx_, label, bx, by, w, hgt, 10.5f, 0.95f * g, Weight::medium, visage::Font::kCenter);
        }
    }
}

void Graph::mouseDown(const visage::MouseEvent& e) {
    if (holdOf(0) != nullptr || partFinger_ == 0)
        return; // a second button mid-drag must not open the gesture twice
    press(0, e);
}

void Graph::mouseDrag(const visage::MouseEvent& e) { drag(0, e); }

void Graph::mouseUp(const visage::MouseEvent& e) {
    if (partFinger_ == 0 && (e.button_id == partButton_ || e.isCancelled())) {
        release(0, e.isCancelled());
        partHover_ = partAt(e.position.x, e.position.y);
        setCursorStyle(partHover_ >= 0 ? visage::MouseCursor::Dragging : visage::MouseCursor::Arrow);
        return;
    }
    const Hold* hold = holdOf(0);
    if (hold == nullptr || (e.button_id != hold->button && !e.isCancelled()))
        return; // only the button that started the drag ends it
    release(0, e.isCancelled());
    setCursorStyle(hover_ >= 0 ? visage::MouseCursor::Dragging : visage::MouseCursor::Arrow);
}

bool Graph::fingerDown(int finger, const visage::MouseEvent& e) { return press(finger, e); }

void Graph::fingerDrag(int finger, const visage::MouseEvent& e) { drag(finger, e); }

void Graph::fingerUp(int finger, const visage::MouseEvent& e) { release(finger, e.isCancelled()); }

// Whether the press holds something: a handle or a part.
bool Graph::press(int finger, const visage::MouseEvent& e) {
    description_.clear(); // what was under the pointer before the press no longer describes the picture
    const float x = e.position.x, y = e.position.y;
    const int near = nearest(x, y, handleReach());
    if (const int part = near < 0 && partHeld_ < 0 ? partAt(x, y) : -1; part >= 0) {
        if (e.shouldTriggerPopup())
            return false; // a part has no menu, and a handle's would not be about it
        partHeld_ = part;
        partHover_ = part;
        partFinger_ = finger;
        partButton_ = e.button_id;
        if (parts_.press)
            parts_.press(part, unitAt(x, y));
        setCursorStyle(visage::MouseCursor::Dragging);
        redraw();
        return true;
    }
    if (handles_.empty())
        return false;
    const int index = near >= 0 ? near : nearest(x, y, std::numeric_limits<float>::max(), true);
    if (index < 0)
        return false;
    Handle& h = handles_[static_cast<std::size_t>(index)];
    if (e.shouldTriggerPopup()) {
        showAxesMenu(ctx_, *this, h.x, h.y, e.position);
        return false;
    }
    if (primary(h) < 0)
        return false;
    auto& m = ctx_.model;
    const bool afterJump = jumpedHandle_ == index;
    jumpedHandle_ = -1;
    for (int id : {h.x, h.y}) {
        if (id >= 0)
            ctx_.settle(id); // a tape still gliding on this parameter lets go first
    }

    // A double-click on a handle resets it, and so does one whose first click brought the handle to the
    // pointer, even if it could not land right under it (a value at the end of its range).
    if (e.repeatClickCount() >= 2 && (near >= 0 || afterJump)) {
        // One step for the whole reset. If the first click of this double-click jumped the handle,
        // the reset joins that step instead of adding another.
        if (afterJump) {
            for (int id : {h.x, h.y}) {
                if (id >= 0)
                    m.beginJoined(id);
            }
        } else if (h.x >= 0 && h.y >= 0) {
            m.beginPair(h.x, h.y);
        } else {
            m.begin(primary(h));
        }
        for (int id : {h.x, h.y}) {
            if (id >= 0)
                m.set(id, m.param(id).def);
        }
        if (h.x >= 0 && h.y >= 0)
            m.endPair(h.x, h.y);
        else
            m.end(primary(h));
        redraw();
        return false;
    }

    Hold& hold = holds_.emplace_back();
    hold.finger = finger;
    hold.handle = index;
    hold.button = e.button_id;
    hold.lastX = x;
    hold.lastY = y;
    const visage::Point u = unitOf(static_cast<std::size_t>(index));
    hold.pointerX = toX(u.x);
    hold.pointerY = toY(u.y);
    if ((h.follow || h.pick) && near < 0) {
        // A press away from every handle brings the nearest one to the pointer.
        if (!hold.jump.keep(ctx_, e.position))
            jumpTo(hold, e.position);
    }
    setCursorStyle(visage::MouseCursor::Dragging);
    redraw();
    return true;
}

void Graph::jumpTo(Hold& hold, visage::Point at) {
    hold.pointerX = hold.lastX = at.x;
    hold.pointerY = hold.lastY = at.y;
    open(hold);
    moveTo(handles_[static_cast<std::size_t>(hold.handle)], (at.x - plotX()) / plotW(),
           1.0f - (at.y - plotY()) / plotH());
    jumpedHandle_ = hold.handle;
}

void Graph::drag(int finger, const visage::MouseEvent& e) {
    if (partHeld_ >= 0 && partFinger_ == finger) {
        if (parts_.drag)
            parts_.drag(unitAt(e.position.x, e.position.y));
        redraw();
        return;
    }
    Hold* hold = holdOf(finger);
    if (hold == nullptr)
        return;
    if (hold->jump.waits()) {
        if (!hold->jump.rests(e.position))
            jumpTo(*hold, e.position);
        redraw();
        return;
    }
    Handle& h = handles_[static_cast<std::size_t>(hold->handle)];
    const float fine = e.isShiftDown() ? kFine : 1.0f;
    const float dx = (e.position.x - hold->lastX) * fine, dy = (e.position.y - hold->lastY) * fine;
    if (dx == 0.0f && dy == 0.0f)
        return;
    hold->lastX = e.position.x;
    hold->lastY = e.position.y;
    open(*hold);
    if (h.follow || h.pick) {
        hold->pointerX += dx;
        hold->pointerY += dy;
        moveTo(h, (hold->pointerX - plotX()) / plotW(), 1.0f - (hold->pointerY - plotY()) / plotH());
    } else {
        if (h.x >= 0)
            nudge(h.x, dx / plotW());
        if (h.y >= 0)
            nudge(h.y, -dy / plotH());
    }
    redraw();
}

void Graph::release(int finger, bool cancelled) {
    if (partHeld_ >= 0 && partFinger_ == finger) {
        releasePart();
        redraw();
        return;
    }
    if (Hold* hold = holdOf(finger)) {
        if (hold->jump.lift(cancelled))
            jumpTo(*hold, hold->jump.from());
        finish(*hold);
        std::erase_if(holds_, [finger](const Hold& h) { return h.finger == finger; });
        redraw();
    }
}

void Graph::mouseMove(const visage::MouseEvent& e) {
    const int index = nearest(e.position.x, e.position.y, handleReach());
    // Away from the handles, over the plot, the picture says what is there.
    if (describe) {
        const bool over = index < 0 && holds_.empty() && e.position.x >= plotX() && e.position.x <= plotX() + plotW() &&
                          e.position.y >= plotY() && e.position.y <= plotY() + plotH();
        std::string said =
            over ? describe({(e.position.x - plotX()) / plotW(), 1.0f - (e.position.y - plotY()) / plotH()})
                 : std::string();
        if (said != description_ || (!said.empty() && (e.position.x != describeX_ || e.position.y != describeY_))) {
            description_ = std::move(said);
            describeX_ = e.position.x;
            describeY_ = e.position.y;
            redraw();
        }
    }
    const int part = index < 0 && holds_.empty() && partHeld_ < 0 ? partAt(e.position.x, e.position.y) : partHeld_;
    if (index == hover_ && part == partHover_)
        return;
    hover_ = index;
    partHover_ = part;
    ctx_.hoverParam = index >= 0 ? primary(handles_[static_cast<std::size_t>(index)]) : -1;
    setCursorStyle(index >= 0 || part >= 0 ? visage::MouseCursor::Dragging : visage::MouseCursor::Arrow);
    redraw();
}

void Graph::mouseExit(const visage::MouseEvent&) {
    if (hover_ >= 0 && ctx_.hoverParam == primary(handles_[static_cast<std::size_t>(hover_)]))
        ctx_.hoverParam = -1;
    hover_ = -1;
    if (partHeld_ < 0)
        partHover_ = -1;
    description_.clear();
    setCursorStyle(visage::MouseCursor::Arrow);
    redraw();
}

bool Graph::mouseWheel(const visage::MouseEvent& e) {
    if (held())
        return true; // held: the wheel does nothing, and nothing behind gets it either
    if (e.wheel_delta_y == 0.0f || (plotOnly && !inPlot(e.position.x, e.position.y)))
        return false;
    int index = hover_;
    if (index >= 0 && !isShown(static_cast<std::size_t>(index)))
        index = -1;
    if (index < 0) {
        for (std::size_t i = 0; i < handles_.size(); ++i) {
            if (!isShown(i))
                continue;
            if (index >= 0) {
                index = -1;
                break;
            }
            index = static_cast<int>(i);
        }
    }
    if (index < 0)
        return false;
    const Handle& h = handles_[static_cast<std::size_t>(index)];
    const int id = h.y >= 0 ? h.y : h.x;
    if (id < 0)
        return false;
    ctx_.settle(id);
    ctx_.model.beginNudge(id);
    nudge(id, (e.wheel_delta_y > 0.0f ? 0.01f : -0.01f) * (e.isShiftDown() ? kFine : 1.0f));
    ctx_.model.end(id);
    redraw();
    return true;
}

void Trace::set(const float* values, std::size_t n, float lo, float hi) {
    units_.resize(n);
    const float span = hi - lo;
    for (std::size_t i = 0; i < n; ++i)
        units_[i] = span == 0.0f ? 0.0f : (values[i] - lo) / span;
}

float Trace::at(float unitX) const {
    if (units_.empty())
        return 0.0f;
    const float f = std::clamp(unitX, 0.0f, 1.0f) * static_cast<float>(units_.size() - 1);
    const auto i = static_cast<std::size_t>(f);
    const std::size_t j = std::min(i + 1, units_.size() - 1);
    return lerp(units_[i], units_[j], f - static_cast<float>(i));
}

void Trace::draw(visage::Canvas& canvas, const Graph& graph, Look look, float fill, float presence) {
    if (units_.size() < 2)
        return;
    const auto& t = graph.context().theme;
    const unsigned lightArgb = tint_ != 0 ? tint_ : t.accent;
    const auto lightA = [lightArgb](float alpha) { return hba::ui::colour::withAlpha(lightArgb, alpha); };
    // The graph's box runs past the plot so a glow at the edge is not cut off.
    const float pad = graph.px(kTraceMargin);
    const float bx = graph.plotX(), bw = graph.plotW();
    const float by = graph.plotY() - pad, bh = graph.plotH() + 2.0f * pad;
    const int n = static_cast<int>(units_.size());
    if (data_.numPoints() != n)
        data_.setNumPoints(n);
    for (int i = 0; i < n; ++i)
        data_[i] = std::clamp((graph.toY(units_[static_cast<std::size_t>(i)]) - by) / bh, 0.0f, 1.0f);

    if (look == Look::shade) {
        canvas.setColor(visage::Brush::vertical(visage::Gradient(t.inkA(0.11f * presence), t.inkA(0.02f * presence))));
        canvas.graphFill(data_, bx, by, bw, bh, std::clamp((graph.toY(std::max(fill, 0.0f)) - by) / bh, 0.0f, 1.0f));
        return;
    }
    if (fill >= 0.0f) {
        const float centre = std::clamp((graph.toY(fill) - by) / bh, 0.0f, 1.0f);
        const unsigned near = look == Look::light ? lightA(0.16f * presence) : t.inkA(0.07f * presence);
        const unsigned far = look == Look::light ? lightA(0.015f * presence) : t.inkA(0.0f);
        if (centre > 0.98f)
            canvas.setColor(visage::Brush::vertical(visage::Gradient(near, far)));
        else if (centre < 0.02f)
            canvas.setColor(visage::Brush::vertical(visage::Gradient(far, near)));
        else
            canvas.setColor(look == Look::light ? lightA(0.07f * presence) : t.inkA(0.04f * presence));
        canvas.graphFill(data_, bx, by, bw, bh, centre);
    }
    switch (look) {
    case Look::light:
        canvas.setColor(lightA(0.06f * presence));
        canvas.graphLine(data_, bx, by, bw, bh, graph.px(9.0f));
        canvas.setColor(lightA(0.2f * presence));
        canvas.graphLine(data_, bx, by, bw, bh, graph.px(3.4f));
        canvas.setColor(hba::ui::colour::withAlpha(hba::ui::colour::lerpArgb(lightArgb, t.ink, 0.45f), presence));
        canvas.graphLine(data_, bx, by, bw, bh, graph.px(1.6f));
        break;
    case Look::ink:
        canvas.setColor(t.inkA(0.88f * presence));
        canvas.graphLine(data_, bx, by, bw, bh, graph.px(1.4f));
        break;
    case Look::ghost:
        canvas.setColor(t.inkA(0.24f * presence));
        canvas.graphLine(data_, bx, by, bw, bh, graph.px(1.0f));
        break;
    case Look::shade:
        break;
    }
}

std::vector<bool> keptLabels(const std::vector<LabelSpan>& spans, float gap) {
    std::vector<bool> kept(spans.size(), false);
    if (spans.empty())
        return kept;
    const float lastLeft = spans.back().left;
    float keptRight = -std::numeric_limits<float>::infinity();
    for (std::size_t i = 0; i < spans.size(); ++i) {
        const auto& s = spans[i];
        const bool inner = i > 0 && i + 1 < spans.size();
        if (s.left < keptRight + gap || (inner && s.left + s.width + gap > lastLeft))
            continue;
        kept[i] = true;
        keptRight = s.left + s.width;
    }
    return kept;
}

void drawGrid(visage::Canvas& canvas, const Graph& graph, const Axis& x, const std::vector<GridLine>& xs, const Axis& y,
              const std::vector<GridLine>& ys) {
    const auto& ctx = graph.context();
    const auto& t = ctx.theme;
    const float line = std::max(1.0f, graph.px(0.8f));
    const float px0 = graph.plotX(), py0 = graph.plotY(), pw = graph.plotW(), ph = graph.plotH();
    struct Label {
        const std::string* text;
        float box;
        visage::Font::Justification just;
    };
    std::vector<Label> labels;
    std::vector<LabelSpan> spans;
    labels.reserve(xs.size());
    spans.reserve(xs.size());
    const float half = graph.px(30.0f);
    for (const auto& g : xs) {
        const float u = x.unit(g.at);
        if (u < -0.001f || u > 1.001f)
            continue;
        const float lx = px0 + u * pw;
        vline(canvas, lx, py0, ph, line, t.inkA(g.major ? 0.1f : 0.045f));
        if (g.label.empty())
            continue;
        // A label at either end of the axis lines up inside the frame instead of running off it.
        const float lw = textWidth(ctx, g.label, 9.5f);
        Label l{&g.label, lx - half, visage::Font::kCenter};
        LabelSpan span{lx - lw * 0.5f, lw};
        if (span.left < 0.0f) {
            l.just = visage::Font::kLeft;
            l.box = 0.0f;
            span.left = 0.0f;
        } else if (lx + lw * 0.5f > graph.width()) {
            l.just = visage::Font::kRight;
            l.box = graph.width() - 2.0f * half;
            span.left = graph.width() - lw;
        }
        labels.push_back(l);
        spans.push_back(span);
    }
    const auto kept = keptLabels(spans, graph.px(6.0f));
    for (std::size_t i = 0; i < labels.size(); ++i)
        if (kept[i])
            text(canvas, ctx, *labels[i].text, labels[i].box, py0 + ph + graph.px(3.0f), 2.0f * half, graph.px(13.0f),
                 9.5f, 0.42f, Weight::regular, labels[i].just);
    for (const auto& g : ys) {
        const float u = y.unit(g.at);
        if (u < -0.001f || u > 1.001f)
            continue;
        const float ly = py0 + (1.0f - u) * ph;
        hline(canvas, px0, ly, pw, line, t.inkA(g.major ? 0.12f : 0.045f));
        if (g.label.empty())
            continue;
        // Above its line, unless that would run into the caption: then below it. On a faint backing of the ground,
        // so it reads over a bright picture (a spectrogram's onset) as it does over an empty one.
        const float above = ly - graph.px(14.0f);
        const float labelY = above < py0 ? ly + graph.px(1.0f) : above;
        canvas.setColor(t.bgA(0.62f));
        canvas.roundedRectangle(px0 + graph.px(1.5f), labelY + graph.px(0.5f),
                                textWidth(ctx, g.label, 9.5f) + graph.px(5.0f), graph.px(12.0f), graph.px(2.0f));
        text(canvas, ctx, g.label, px0 + graph.px(4.0f), labelY, graph.px(60.0f), graph.px(13.0f), 9.5f, 0.38f);
    }
}

void drawCaption(visage::Canvas& canvas, const Graph& graph, const std::string& caption) {
    // In a narrow window its parts, set apart by dots, are said as far as the picture has the width.
    static constexpr std::string_view kDot = "  \xc2\xb7  ";
    std::string said = caption;
    const float room = graph.width() - graph.plotX();
    for (std::size_t dot = said.rfind(kDot);
         graph.context().narrow && dot != std::string::npos && capsWidth(graph.context(), said) > room;
         dot = said.rfind(kDot))
        said.resize(dot);
    caps(canvas, graph.context(), said, graph.plotX(), graph.px(1.0f), graph.px(12.0f), 0.5f);
}

} // namespace hba::kit
