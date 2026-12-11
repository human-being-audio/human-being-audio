// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <cmath>

namespace hba::ui::edit {

namespace {
constexpr float kLowestTension = -1.0f;
constexpr float kHighestTension = 1.0f;

float distance(Pos a, Pos b) { return std::hypot(a.x - b.x, a.y - b.y); }

// How each shape treats its ends (EditableShape): what it plays at x and how a drawn point joins it.
template <class Shape> struct Ends;

template <> struct Ends<hba::dsp::Curve> {
    static constexpr bool repeats = true;
    static float valueAt(const hba::dsp::Curve& curve, float x) { return hba::dsp::evaluate(curve, x); }
    static int add(hba::dsp::Curve& curve, const hba::dsp::CurvePoint& point) {
        return hba::dsp::addPoint(curve, point);
    }
};

template <> struct Ends<hba::dsp::MapCurve> {
    static constexpr bool repeats = false;
    static float valueAt(const hba::dsp::MapCurve& map, float x) { return hba::dsp::evaluateMap(map, x); }
    static int add(hba::dsp::MapCurve& map, const hba::dsp::CurvePoint& point) {
        // Two points at one place would make a step nobody drew (a click snapped onto an end): no point.
        const float x = std::isfinite(point.x) ? std::clamp(point.x, 0.0f, 1.0f) : 0.0f;
        for (int i = 0; i < map.count; ++i) {
            if (std::abs(map.points[static_cast<std::size_t>(i)].x - x) < 1.0e-4f)
                return -1;
        }
        return hba::dsp::addMapPoint(map, point);
    }
};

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

template <EditableShape Shape> int pickPoint(const Shape& curve, const Area& area, Pos at, float radius) {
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

template <EditableShape Shape> int segmentAt(const Shape& curve, float cycle) {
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

template <EditableShape Shape> int pickSegment(const Shape& curve, const Area& area, Pos at, float tolerance) {
    if (curve.count < 2)
        return -1;
    const float cycle = cycleAt(area, at.x);
    // A shape that holds its ends has a segment only between two of its points.
    if (!Ends<Shape>::repeats &&
        (cycle < curve.points[0].x || cycle >= curve.points[static_cast<std::size_t>(curve.count - 1)].x))
        return -1;
    const int index = segmentAt(curve, cycle);
    if (curve.points[static_cast<std::size_t>(index)].segment != hba::dsp::Segment::line)
        return -1;
    const float y = toY(area, Ends<Shape>::valueAt(curve, cycle));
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

template <EditableShape Shape>
bool Gesture::press(Shape& curve, const Area& area, Pos at, int clicks, bool free, const Reach& reach) {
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
    if (const int segment = pickSegment(curve, area, at, reach.line); segment >= 0) {
        mode_ = Mode::segment;
        index_ = segment;
        tension_ = curve.points[static_cast<std::size_t>(segment)].tension;
        return false;
    }
    const hba::dsp::CurvePoint fresh{snapCycle(cycleAt(area, at.x), free), snapValue(valueAt(area, at.y), free)};
    const int added = Ends<Shape>::add(curve, fresh);
    if (added < 0)
        return false;
    mode_ = Mode::point;
    index_ = added;
    offset_ = {};
    return true;
}

template <EditableShape Shape> bool Gesture::drag(Shape& curve, const Area& area, Pos at, bool free) {
    if (mode_ == Mode::none || index_ < 0 || index_ >= curve.count)
        return false;
    const auto i = static_cast<std::size_t>(index_);
    const hba::dsp::CurvePoint before = curve.points[i];

    if (mode_ == Mode::point) {
        const float x = snapCycle(cycleAt(area, at.x + offset_.x), free),
                    y = snapValue(valueAt(area, at.y + offset_.y), free);
        hba::dsp::movePoint(curve, index_, x, y);
        return !(curve.points[i] == before);
    }

    if (!moved_ && distance(at, press_) < slop_)
        return false;
    moved_ = true;
    if (!Ends<Shape>::repeats && index_ + 1 >= curve.count)
        return false;
    const hba::dsp::CurvePoint& next = curve.points[index_ + 1 < curve.count ? i + 1 : 0];
    const float dragValue = valueAt(area, at.y) - valueAt(area, press_.y);
    curve.points[i].tension = bend(tension_, before.y, next.y, dragValue);
    return curve.points[i].tension != before.tension;
}

template <EditableShape Shape> bool Gesture::release(Shape& curve, const Area& area, bool free) {
    const bool clickedSegment = mode_ == Mode::segment && !moved_;
    mode_ = Mode::none;
    index_ = -1;
    if (!clickedSegment)
        return false;
    const hba::dsp::CurvePoint point{snapCycle(cycleAt(area, press_.x), free),
                                     snapValue(valueAt(area, press_.y), free)};
    return Ends<Shape>::add(curve, point) >= 0;
}

template int pickPoint(const hba::dsp::Curve&, const Area&, Pos, float);
template int segmentAt(const hba::dsp::Curve&, float);
template int pickSegment(const hba::dsp::Curve&, const Area&, Pos, float);
template bool Gesture::press(hba::dsp::Curve&, const Area&, Pos, int, bool, const Reach&);
template bool Gesture::drag(hba::dsp::Curve&, const Area&, Pos, bool);
template bool Gesture::release(hba::dsp::Curve&, const Area&, bool);
template int pickPoint(const hba::dsp::MapCurve&, const Area&, Pos, float);
template int segmentAt(const hba::dsp::MapCurve&, float);
template int pickSegment(const hba::dsp::MapCurve&, const Area&, Pos, float);
template bool Gesture::press(hba::dsp::MapCurve&, const Area&, Pos, int, bool, const Reach&);
template bool Gesture::drag(hba::dsp::MapCurve&, const Area&, Pos, bool);
template bool Gesture::release(hba::dsp::MapCurve&, const Area&, bool);

} // namespace hba::ui::edit
