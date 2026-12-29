// SPDX-License-Identifier: GPL-3.0-or-later
// A drawn movement curve: periodic breakpoints over one cycle, joined by shaped
// segments. Shared across studio engines and editors as a plain value type.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>

namespace hba::dsp {

// Enough for two bars of sixteenth gates (an on and an off each) or four bars of sixteenth steps.
inline constexpr int kMaxCurvePoints = 64;

// How the segment leaving a point reaches the next one.
enum class Segment : std::uint8_t {
    line,   // straight, bent by `tension`
    smooth, // half a cosine: flat at both ends
    hold,   // stays at this point's value, then jumps
};

struct CurvePoint {
    float x = 0.0f;       // position in the cycle, 0..1
    float y = 0.0f;       // value, -1..1
    float tension = 0.0f; // -1..1 for `line`: negative rises fast then eases, positive the reverse
    Segment segment = Segment::line;

    friend bool operator==(const CurvePoint&, const CurvePoint&) = default;
};

// Points are kept sorted by x. The curve is periodic: the last point's segment
// runs on to the first point of the next cycle.
struct Curve {
    std::array<CurvePoint, kMaxCurvePoints> points{};
    int count = 0;

    friend bool operator==(const Curve& a, const Curve& b) noexcept HBA_NONBLOCKING {
        if (a.count != b.count)
            return false;
        const int n = std::clamp(a.count, 0, kMaxCurvePoints);
        for (int i = 0; i < n; ++i) {
            if (!(a.points[static_cast<std::size_t>(i)] == b.points[static_cast<std::size_t>(i)]))
                return false;
        }
        return true;
    }
};

namespace detail {
// 0..1 -> 0..1 along a segment.
template <class Real> inline Real segmentShape(Segment segment, float tension, Real t) noexcept HBA_NONBLOCKING {
    switch (segment) {
    case Segment::hold:
        return 0.0f;
    case Segment::smooth:
        return Real{0.5} - Real{0.5} * std::cos(static_cast<Real>(kPi) * t);
    case Segment::line:
        break;
    }
    if (tension == 0.0f)
        return t;
    // An exponent from 1/8 to 8: symmetric about the straight line. 8^x as 2^(3x): exp2 is cheaper than pow.
    const Real exponent = std::exp2(Real{3} * std::clamp(tension, -1.0f, 1.0f));
    return std::pow(t, exponent);
}

// The edits a Curve and a MapCurve share. `lastX` is as far as the last point may go.
template <class Shape> void removePoint(Shape& shape, int index) noexcept HBA_NONBLOCKING {
    const int count = std::min(shape.count, static_cast<int>(shape.points.size()));
    if (index < 0 || index >= count || count <= 1)
        return;
    for (int i = index; i < count - 1; ++i)
        shape.points[static_cast<std::size_t>(i)] = shape.points[static_cast<std::size_t>(i + 1)];
    shape.count = count - 1;
}

template <class Shape>
CurvePoint movePoint(Shape& shape, int index, float x, float y, float lastX) noexcept HBA_NONBLOCKING {
    const int count = std::min(shape.count, static_cast<int>(shape.points.size()));
    if (index < 0 || index >= count)
        return {};
    const auto i = static_cast<std::size_t>(index);
    const float prevX = index > 0 ? shape.points[i - 1].x : 0.0f;
    const float nextX = index < count - 1 ? shape.points[i + 1].x : lastX;
    const float low = index > 0 ? prevX + 1.0e-4f : 0.0f;
    const float high = index < count - 1 ? nextX - 1.0e-4f : lastX;
    const float safeX = std::isfinite(x) ? x : shape.points[i].x;
    const float safeY = std::isfinite(y) ? y : shape.points[i].y;
    shape.points[i].x = low <= high ? std::clamp(safeX, low, high) : 0.5f * (prevX + nextX);
    shape.points[i].y = std::clamp(safeY, -1.0f, 1.0f);
    return shape.points[i];
}

template <class Real> inline Real periodicValue(const Curve& curve, double phase) noexcept HBA_NONBLOCKING {
    const int count = std::min(curve.count, kMaxCurvePoints);
    if (count <= 0 || !std::isfinite(phase))
        return 0.0f;
    if (count == 1)
        return curve.points[0].y;

    const auto x = static_cast<Real>(phase - std::floor(phase));
    const auto last = static_cast<std::size_t>(count - 1);

    // The segment that contains x: from point i to point i+1, wrapping at the ends.
    std::size_t from = last;
    for (std::size_t i = 0; i <= last; ++i) {
        if (curve.points[i].x > x)
            break;
        from = i;
    }
    const bool beforeFirst = x < curve.points[0].x;
    const std::size_t to = from == last ? 0 : from + 1;
    const CurvePoint& a = curve.points[from];
    const CurvePoint& b = curve.points[to];

    Real start = a.x;
    Real end = b.x;
    if (from == last) {
        // Wrapping segment: either we are past the last point or before the first.
        if (beforeFirst)
            start -= 1.0f;
        else
            end += 1.0f;
    }
    const Real span = end - start;
    const Real t = span > 1.0e-6f ? std::clamp((x - start) / span, Real{0}, Real{1}) : Real{0};
    const Real y = a.y;
    return y + (b.y - y) * segmentShape(a.segment, a.tension, t);
}

} // namespace detail

// The curve's value in -1..1 at `phase` (any real number; it wraps).
inline float evaluate(const Curve& curve, double phase) noexcept HBA_NONBLOCKING {
    return detail::periodicValue<float>(curve, phase);
}

// Delay readers scale the curve by the cycle length, which can span hundreds of thousands of samples.
inline double evaluatePrecise(const Curve& curve, double phase) noexcept HBA_NONBLOCKING {
    return detail::periodicValue<double>(curve, phase);
}

// The curve played once, as a one-shot envelope plays it: `phase` 0..1 across, holding the first point's
// value before it and the last point's after it (no wrap back to the start). Between its points it is
// evaluate() exactly.
inline float evaluateOneShot(const Curve& curve, double phase) noexcept HBA_NONBLOCKING {
    const int count = std::min(curve.count, kMaxCurvePoints);
    if (count <= 0 || !std::isfinite(phase))
        return 0.0f;
    const auto& first = curve.points[0];
    const auto& last = curve.points[static_cast<std::size_t>(count - 1)];
    if (phase <= static_cast<double>(first.x))
        return first.y;
    if (phase >= static_cast<double>(last.x))
        return last.y;
    return evaluate(curve, phase);
}

// Editing helpers. All keep points sorted and in range.

// Adds a point and returns its index, or -1 when the curve is full.
inline int addPoint(Curve& curve, CurvePoint point) noexcept HBA_NONBLOCKING {
    if (curve.count < 0 || curve.count >= kMaxCurvePoints)
        return -1;
    point.x = std::isfinite(point.x) ? std::clamp(point.x, 0.0f, 0.9999f) : 0.0f;
    point.y = std::isfinite(point.y) ? std::clamp(point.y, -1.0f, 1.0f) : 0.0f;
    point.tension = std::isfinite(point.tension) ? std::clamp(point.tension, -1.0f, 1.0f) : 0.0f;
    int index = 0;
    while (index < curve.count && curve.points[static_cast<std::size_t>(index)].x <= point.x)
        ++index;
    for (int i = curve.count; i > index; --i)
        curve.points[static_cast<std::size_t>(i)] = curve.points[static_cast<std::size_t>(i - 1)];
    curve.points[static_cast<std::size_t>(index)] = point;
    ++curve.count;
    return index;
}

// Removes a point. The last remaining point cannot be removed.
inline void removePoint(Curve& curve, int index) noexcept HBA_NONBLOCKING { detail::removePoint(curve, index); }

// Moves a point, keeping it between its neighbours (the last before 1, the next cycle's 0). Returns its clamped
// position.
inline CurvePoint movePoint(Curve& curve, int index, float x, float y) noexcept HBA_NONBLOCKING {
    return detail::movePoint(curve, index, x, y, 0.9999f);
}

// Response maps. A modulation route can bend its source through a map: what the source's position
// (0..1 across: a bipolar source's -1..1 spread over it) sends (-1..1 up). Breakpoints are joined by the
// same shaped segments as a Curve, but a map is not periodic: before its first point it holds that
// point's value, after its last point the last one's. An empty map is straight through: the route
// reads its source as it is.

inline constexpr int kMaxMapPoints = 16;

struct MapCurve {
    std::array<CurvePoint, kMaxMapPoints> points{};
    int count = 0;

    bool empty() const noexcept HBA_NONBLOCKING { return count <= 0; }
    friend bool operator==(const MapCurve& a, const MapCurve& b) noexcept HBA_NONBLOCKING {
        if (a.count != b.count)
            return false;
        const int n = std::clamp(a.count, 0, kMaxMapPoints);
        for (int i = 0; i < n; ++i) {
            if (!(a.points[static_cast<std::size_t>(i)] == b.points[static_cast<std::size_t>(i)]))
                return false;
        }
        return true;
    }
};

// The map's value in -1..1 at `x` (0..1; held flat outside its points).
inline float evaluateMap(const MapCurve& map, float x) noexcept HBA_NONBLOCKING {
    const int count = std::min(map.count, kMaxMapPoints);
    if (count <= 0 || !std::isfinite(x))
        return 0.0f;
    const auto& first = map.points[0];
    const auto& last = map.points[static_cast<std::size_t>(count - 1)];
    if (count == 1 || x <= first.x)
        return first.y;
    if (x >= last.x)
        return last.y;
    std::size_t from = 0;
    for (std::size_t i = 1; i < static_cast<std::size_t>(count); ++i) {
        if (map.points[i].x > x)
            break;
        from = i;
    }
    const CurvePoint& a = map.points[from];
    const CurvePoint& b = map.points[from + 1];
    const float span = b.x - a.x;
    const float t = span > 1.0e-6f ? std::clamp((x - a.x) / span, 0.0f, 1.0f) : 0.0f;
    return a.y + (b.y - a.y) * detail::segmentShape(a.segment, a.tension, t);
}

// A source value (0..1, or -1..1 when `bipolar`) as `map` sends it on: unchanged when the map is empty.
inline double mapSource(const MapCurve& map, double source, bool bipolar) noexcept HBA_NONBLOCKING {
    if (map.count <= 0)
        return source;
    const double x = bipolar ? 0.5 * (source + 1.0) : source;
    return static_cast<double>(evaluateMap(map, static_cast<float>(std::clamp(x, 0.0, 1.0))));
}

// What an empty map means, as points to start drawing from: a straight line from the bottom of the
// source's range to the top (0 to 1 for a unipolar source, -1 to 1 for a bipolar one).
inline MapCurve straightMap(bool bipolar) noexcept HBA_NONBLOCKING {
    MapCurve map;
    map.points[0] = {0.0f, bipolar ? -1.0f : 0.0f, 0.0f, Segment::line};
    map.points[1] = {1.0f, 1.0f, 0.0f, Segment::line};
    map.count = 2;
    return map;
}

// A map as code that reads it every sample needs it: exactly what the editor draws (mapSource) at a table's
// cost. The map is baked into 256 linear steps, and every step within half a step of a breakpoint (a hold's
// jump, a corner) or bending more than kTolerance away from its chord is evaluated exactly instead, so steps
// fire where they are drawn and corners are where they are drawn. Building allocates nothing, so the audio
// thread may build it whenever the map changes.
class MapTable {
  public:
    static constexpr int kSteps = 256;
    // How far (of the -1..1 swing) an interpolated step may stray from the map before it is evaluated
    // exactly. Checked at a quarter, half and three quarters of each step when the map is built.
    static constexpr double kTolerance = 5.0e-4;

    void build(const MapCurve& map, bool bipolar) noexcept HBA_NONBLOCKING {
        map_ = map;
        bipolar_ = bipolar;
        straight_ = map.count <= 0;
        if (straight_)
            return;
        for (int i = 0; i <= kSteps; ++i)
            table_[static_cast<std::size_t>(i)] = static_cast<float>(at(static_cast<double>(i) / kSteps));
        for (auto& v : exact_)
            v = 0;
        // Every step within half a step of a breakpoint (its own and the nearer neighbour: a breakpoint on an
        // edge marks both).
        const int count = std::min(map.count, kMaxMapPoints);
        for (int p = 0; p < count; ++p) {
            const double cell = static_cast<double>(map.points[static_cast<std::size_t>(p)].x) * kSteps;
            const int lo = std::clamp(static_cast<int>(std::floor(cell - 0.5)), 0, kSteps - 1);
            const int hi = std::clamp(static_cast<int>(std::floor(cell + 0.5)), 0, kSteps - 1);
            for (int i = lo; i <= hi; ++i)
                exact_[static_cast<std::size_t>(i)] = 1;
        }
        // Every step whose straight line strays from the curve.
        for (int i = 0; i < kSteps; ++i) {
            if (exact_[static_cast<std::size_t>(i)] != 0)
                continue;
            const double a = static_cast<double>(table_[static_cast<std::size_t>(i)]);
            const double b = static_cast<double>(table_[static_cast<std::size_t>(i + 1)]);
            for (double f : {0.25, 0.5, 0.75}) {
                if (std::abs(a + (b - a) * f - at((static_cast<double>(i) + f) / kSteps)) > kTolerance) {
                    exact_[static_cast<std::size_t>(i)] = 1;
                    break;
                }
            }
        }
    }

    // What the route sends for a source value (0..1, or -1..1 for a bipolar source): the source itself
    // while the map is empty.
    double operator()(double source) const noexcept HBA_NONBLOCKING {
        if (straight_)
            return source;
        if (!std::isfinite(source))
            return 0.0;
        const double x = std::clamp(bipolar_ ? 0.5 * (source + 1.0) : source, 0.0, 1.0) * kSteps;
        const int i = std::min(static_cast<int>(x), kSteps - 1);
        if (exact_[static_cast<std::size_t>(i)] != 0)
            return mapSource(map_, source, bipolar_);
        const double f = x - static_cast<double>(i);
        const double a = static_cast<double>(table_[static_cast<std::size_t>(i)]);
        return a + (static_cast<double>(table_[static_cast<std::size_t>(i + 1)]) - a) * f;
    }

  private:
    double at(double x01) const noexcept HBA_NONBLOCKING {
        return static_cast<double>(evaluateMap(map_, static_cast<float>(x01)));
    }

    MapCurve map_{};
    std::array<float, kSteps + 1> table_{};
    std::array<std::uint8_t, kSteps> exact_{};
    bool straight_ = true, bipolar_ = false;
};

// Edits to a map, as the interface makes them (sorted, in range, first point at most at 0 and last at
// least at 1 is not required: the ends hold).
inline int addMapPoint(MapCurve& map, CurvePoint point) noexcept HBA_NONBLOCKING {
    if (map.count < 0 || map.count >= kMaxMapPoints)
        return -1;
    point.x = std::isfinite(point.x) ? std::clamp(point.x, 0.0f, 1.0f) : 0.0f;
    point.y = std::isfinite(point.y) ? std::clamp(point.y, -1.0f, 1.0f) : 0.0f;
    point.tension = std::isfinite(point.tension) ? std::clamp(point.tension, -1.0f, 1.0f) : 0.0f;
    int index = 0;
    while (index < map.count && map.points[static_cast<std::size_t>(index)].x <= point.x)
        ++index;
    for (int i = map.count; i > index; --i)
        map.points[static_cast<std::size_t>(i)] = map.points[static_cast<std::size_t>(i - 1)];
    map.points[static_cast<std::size_t>(index)] = point;
    ++map.count;
    return index;
}

// Removes a point. The last remaining point cannot be removed.
inline void removePoint(MapCurve& map, int index) noexcept HBA_NONBLOCKING { detail::removePoint(map, index); }

// Moves a point, keeping it between its neighbours (the last as far as 1). Returns its clamped position.
inline CurvePoint movePoint(MapCurve& map, int index, float x, float y) noexcept HBA_NONBLOCKING {
    return detail::movePoint(map, index, x, y, 1.0f);
}

namespace maps {
inline MapCurve make(std::initializer_list<CurvePoint> points) noexcept HBA_NONBLOCKING {
    MapCurve map;
    for (const auto& point : points)
        addMapPoint(map, point);
    return map;
}
} // namespace maps

// Starting points for drawing: each matches one of the built-in lane shapes.
namespace curves {
inline Curve make(std::initializer_list<CurvePoint> points) noexcept HBA_NONBLOCKING {
    Curve curve;
    for (const auto& point : points)
        addPoint(curve, point);
    return curve;
}
inline Curve sine() noexcept HBA_NONBLOCKING {
    // Half-cosines between the two peaks are exactly a sine.
    return make({{0.25f, 1.0f, 0.0f, Segment::smooth}, {0.75f, -1.0f, 0.0f, Segment::smooth}});
}
inline Curve triangle() noexcept HBA_NONBLOCKING { return make({{0.0f, 0.0f}, {0.25f, 1.0f}, {0.75f, -1.0f}}); }
inline Curve rampUp() noexcept HBA_NONBLOCKING { return make({{0.0f, -1.0f}, {0.9999f, 1.0f}}); }
inline Curve rampDown() noexcept HBA_NONBLOCKING { return make({{0.0f, 1.0f}, {0.9999f, -1.0f}}); }
inline Curve square() noexcept HBA_NONBLOCKING {
    return make({{0.0f, 1.0f, 0.0f, Segment::hold}, {0.5f, -1.0f, 0.0f, Segment::hold}});
}
} // namespace curves

} // namespace hba::dsp
