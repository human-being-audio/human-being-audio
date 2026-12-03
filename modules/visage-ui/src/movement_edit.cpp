// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <cmath>

namespace hba::ui::edit {

namespace {
constexpr float kLowestTension = -1.0f;
constexpr float kHighestTension = 1.0f;

float distance(Pos a, Pos b) { return std::hypot(a.x - b.x, a.y - b.y); }

// A non-repeating curve's value at x: held flat before its first point and after its last.
float evaluateHeld(const hba::dsp::Curve& curve, float x) {
    const int count = std::min(curve.count, hba::dsp::kMaxCurvePoints);
    if (count <= 0)
        return 0.0f;
    const auto& first = curve.points[0];
    const auto& last = curve.points[static_cast<std::size_t>(count - 1)];
    if (count == 1 || x <= first.x)
        return first.y;
    if (x >= last.x)
        return last.y;
    std::size_t from = 0;
    for (std::size_t i = 1; i < static_cast<std::size_t>(count); ++i) {
        if (curve.points[i].x > x)
            break;
        from = i;
    }
    const auto& a = curve.points[from];
    const auto& b = curve.points[from + 1];
    const float span = b.x - a.x;
    const float t = span > 1.0e-6f ? std::clamp((x - a.x) / span, 0.0f, 1.0f) : 0.0f;
    return a.y + (b.y - a.y) * hba::dsp::detail::segmentShape(a.segment, a.tension, t);
}

// Adds a point to a non-repeating curve: x may reach 1.
int addHeld(hba::dsp::Curve& curve, hba::dsp::CurvePoint point) {
    if (curve.count < 0 || curve.count >= hba::dsp::kMaxCurvePoints)
        return -1;
    point.x = std::isfinite(point.x) ? std::clamp(point.x, 0.0f, 1.0f) : 0.0f;
    point.y = std::isfinite(point.y) ? std::clamp(point.y, -1.0f, 1.0f) : 0.0f;
    // Two points at one place would make a step nobody drew (a click snapped onto an end): no point.
    for (int i = 0; i < curve.count; ++i) {
        if (std::abs(curve.points[static_cast<std::size_t>(i)].x - point.x) < 1.0e-4f)
            return -1;
    }
    int index = 0;
    while (index < curve.count && curve.points[static_cast<std::size_t>(index)].x <= point.x)
        ++index;
    for (int i = curve.count; i > index; --i)
        curve.points[static_cast<std::size_t>(i)] = curve.points[static_cast<std::size_t>(i - 1)];
    curve.points[static_cast<std::size_t>(index)] = point;
    ++curve.count;
    return index;
}

// Moves a point of a non-repeating curve between its neighbours; the last may reach 1.
void moveHeld(hba::dsp::Curve& curve, int index, float x, float y) {
    const auto i = static_cast<std::size_t>(index);
    const float low = index > 0 ? curve.points[i - 1].x + 1.0e-4f : 0.0f;
    const float high = index < curve.count - 1 ? curve.points[i + 1].x - 1.0e-4f : 1.0f;
    curve.points[i].x = low <= high ? std::clamp(std::isfinite(x) ? x : curve.points[i].x, low, high) : low;
    curve.points[i].y = std::clamp(std::isfinite(y) ? y : curve.points[i].y, -1.0f, 1.0f);
}
float middleOf(float tension) { return std::pow(0.5f, std::pow(8.0f, tension)); }
} // namespace

float toX(const Area& area, float cycle) { return area.x + area.width * cycle; }
float toY(const Area& area, float value) { return area.y + area.height * (1.0f - value) * 0.5f; }
float cycleAt(const Area& area, float x) {
    if (area.width <= 0.0f)
        return 0.0f;
    return std::clamp((x - area.x) / area.width, 0.0f, 1.0f);
}
float valueAt(const Area& area, float y) {
    if (area.height <= 0.0f)
        return 0.0f;
    return std::clamp(1.0f - 2.0f * (y - area.y) / area.height, -1.0f, 1.0f);
}
Pos pointPos(const Area& area, const hba::dsp::CurvePoint& point) { return {toX(area, point.x), toY(area, point.y)}; }

float Gesture::snapValue(float value, bool free) const {
    if (free || valueDivisions_ <= 0)
        return value;
    const float step = 2.0f / static_cast<float>(valueDivisions_);
    return std::clamp(std::round(value / step) * step, -1.0f, 1.0f);
}

float Gesture::snapCycle(float cycle, bool free) const {
    if (free || snapDivisions_ <= 0)
        return cycle;
    const auto d = static_cast<float>(snapDivisions_);
    return std::round(cycle * d) / d;
}

float snap(float cycle, bool free) {
    if (free)
        return cycle;
    return std::round(cycle * kSnapDivisions) / kSnapDivisions;
}

int pickPoint(const hba::dsp::Curve& curve, const Area& area, Pos at, float radius) {
    int best = -1;
    float nearest = radius;
    for (int i = 0; i < curve.count; ++i) {
        const float d = distance(pointPos(area, curve.points[static_cast<std::size_t>(i)]), at);
        if (d <= nearest) {
            nearest = d;
            best = i;
        }
    }
    return best;
}

int segmentAt(const hba::dsp::Curve& curve, float cycle) {
    if (curve.count <= 0)
        return -1;
    int from = curve.count - 1;
    for (int i = 0; i < curve.count; ++i) {
        if (curve.points[static_cast<std::size_t>(i)].x > cycle)
            break;
        from = i;
    }
    return from;
}

int pickSegment(const hba::dsp::Curve& curve, const Area& area, Pos at, float tolerance) {
    if (curve.count < 2)
        return -1;
    const float cycle = cycleAt(area, at.x);
    const int index = segmentAt(curve, cycle);
    if (curve.points[static_cast<std::size_t>(index)].segment != hba::dsp::Segment::line)
        return -1;
    const float y = toY(area, hba::dsp::evaluate(curve, cycle));
    return std::abs(y - at.y) <= tolerance ? index : -1;
}

float bend(float tensionAtPress, float fromY, float toY, float dragValue) {
    const float rise = toY - fromY;
    if (std::abs(rise) < 1.0e-3f)
        return tensionAtPress;
    const float middle =
        std::clamp(middleOf(tensionAtPress) + dragValue / rise, middleOf(kHighestTension), middleOf(kLowestTension));
    const float exponent = std::log(middle) / std::log(0.5f);
    return std::clamp(std::log(exponent) / std::log(8.0f), kLowestTension, kHighestTension);
}

bool Gesture::press(hba::dsp::Curve& curve, const Area& area, Pos at, int clicks, bool free, const Reach& reach) {
    mode_ = Mode::none;
    index_ = -1;
    moved_ = false;
    press_ = at;
    slop_ = reach.slop;

    const int point = pickPoint(curve, area, at, reach.handle);
    if (clicks >= 2) {
        if (point < 0 || curve.count <= 1)
            return false;
        hba::dsp::removePoint(curve, point);
        return true;
    }
    if (point >= 0) {
        const Pos centre = pointPos(area, curve.points[static_cast<std::size_t>(point)]);
        mode_ = Mode::point;
        index_ = point;
        offset_ = {centre.x - at.x, centre.y - at.y};
        return false;
    }
    int segment = pickSegment(curve, area, at, reach.line);
    if (!periodic_) {
        // Only between two points: before the first and after the last there is no segment to bend.
        const float cycle = cycleAt(area, at.x);
        const bool inside = curve.count >= 2 && cycle >= curve.points[0].x &&
                            cycle < curve.points[static_cast<std::size_t>(curve.count - 1)].x;
        segment = -1;
        if (inside) {
            const int from = segmentAt(curve, cycle);
            if (from >= 0 && from < curve.count - 1 &&
                curve.points[static_cast<std::size_t>(from)].segment == hba::dsp::Segment::line &&
                std::abs(toY(area, evaluateHeld(curve, cycle)) - at.y) <= reach.line)
                segment = from;
        }
    }
    if (segment >= 0) {
        mode_ = Mode::segment;
        index_ = segment;
        tension_ = curve.points[static_cast<std::size_t>(segment)].tension;
        return false;
    }
    const hba::dsp::CurvePoint fresh{snapCycle(cycleAt(area, at.x), free), snapValue(valueAt(area, at.y), free)};
    const int added = periodic_ ? hba::dsp::addPoint(curve, fresh) : addHeld(curve, fresh);
    if (added < 0)
        return false;
    mode_ = Mode::point;
    index_ = added;
    offset_ = {};
    return true;
}

bool Gesture::drag(hba::dsp::Curve& curve, const Area& area, Pos at, bool free) {
    if (mode_ == Mode::none || index_ < 0 || index_ >= curve.count)
        return false;
    const auto i = static_cast<std::size_t>(index_);
    const hba::dsp::CurvePoint before = curve.points[i];

    if (mode_ == Mode::point) {
        const float x = snapCycle(cycleAt(area, at.x + offset_.x), free),
                    y = snapValue(valueAt(area, at.y + offset_.y), free);
        if (periodic_)
            hba::dsp::movePoint(curve, index_, x, y);
        else
            moveHeld(curve, index_, x, y);
        return !(curve.points[i] == before);
    }

    if (!moved_ && distance(at, press_) < slop_)
        return false;
    moved_ = true;
    if (!periodic_ && index_ + 1 >= curve.count)
        return false; // nothing after the last point of a curve that does not repeat
    const hba::dsp::CurvePoint& next = curve.points[index_ + 1 < curve.count ? i + 1 : 0];
    const float dragValue = valueAt(area, at.y) - valueAt(area, press_.y);
    curve.points[i].tension = bend(tension_, before.y, next.y, dragValue);
    return curve.points[i].tension != before.tension;
}

bool Gesture::release(hba::dsp::Curve& curve, const Area& area, bool free) {
    const bool clickedSegment = mode_ == Mode::segment && !moved_;
    mode_ = Mode::none;
    index_ = -1;
    if (!clickedSegment)
        return false;
    const hba::dsp::CurvePoint point{snapCycle(cycleAt(area, press_.x), free),
                                     snapValue(valueAt(area, press_.y), free)};
    return (periodic_ ? hba::dsp::addPoint(curve, point) : addHeld(curve, point)) >= 0;
}

} // namespace hba::ui::edit
