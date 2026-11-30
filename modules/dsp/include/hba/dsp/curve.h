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

inline constexpr int kMaxCurvePoints = 32;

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
inline float segmentShape(Segment segment, float tension, float t) noexcept HBA_NONBLOCKING {
    switch (segment) {
    case Segment::hold:
        return 0.0f;
    case Segment::smooth:
        return 0.5f - 0.5f * std::cos(static_cast<float>(kPi) * t);
    case Segment::line:
        break;
    }
    if (tension == 0.0f)
        return t;
    // An exponent from 1/8 to 8: symmetric about the straight line. 8^x as 2^(3x): exp2 is cheaper than pow.
    const float exponent = std::exp2(3.0f * std::clamp(tension, -1.0f, 1.0f));
    return std::pow(t, exponent);
}
} // namespace detail

// The curve's value in -1..1 at `phase` (any real number; it wraps).
inline float evaluate(const Curve& curve, double phase) noexcept HBA_NONBLOCKING {
    const int count = std::min(curve.count, kMaxCurvePoints);
    if (count <= 0 || !std::isfinite(phase))
        return 0.0f;
    if (count == 1)
        return curve.points[0].y;

    const auto x = static_cast<float>(phase - std::floor(phase));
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

    float start = a.x;
    float end = b.x;
    if (from == last) {
        // Wrapping segment: either we are past the last point or before the first.
        if (beforeFirst)
            start -= 1.0f;
        else
            end += 1.0f;
    }
    const float span = end - start;
    const float t = span > 1.0e-6f ? std::clamp((x - start) / span, 0.0f, 1.0f) : 0.0f;
    return a.y + (b.y - a.y) * detail::segmentShape(a.segment, a.tension, t);
}

// Editing helpers used by interfaces and presets. All keep points sorted and in range.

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
inline void removePoint(Curve& curve, int index) noexcept HBA_NONBLOCKING {
    const int count = std::min(curve.count, kMaxCurvePoints);
    if (index < 0 || index >= count || count <= 1)
        return;
    for (int i = index; i < count - 1; ++i)
        curve.points[static_cast<std::size_t>(i)] = curve.points[static_cast<std::size_t>(i + 1)];
    curve.count = count - 1;
}

// Moves a point, keeping it between its neighbours. Returns its clamped position.
inline CurvePoint movePoint(Curve& curve, int index, float x, float y) noexcept HBA_NONBLOCKING {
    const int count = std::min(curve.count, kMaxCurvePoints);
    if (index < 0 || index >= count)
        return {};
    const auto i = static_cast<std::size_t>(index);
    const float prevX = index > 0 ? curve.points[i - 1].x : 0.0f;
    const float nextX = index < count - 1 ? curve.points[i + 1].x : 0.9999f;
    const float low = index > 0 ? prevX + 1.0e-4f : 0.0f;
    const float high = index < count - 1 ? nextX - 1.0e-4f : 0.9999f;
    const float safeX = std::isfinite(x) ? x : curve.points[i].x;
    const float safeY = std::isfinite(y) ? y : curve.points[i].y;
    curve.points[i].x = low <= high ? std::clamp(safeX, low, high) : 0.5f * (prevX + nextX);
    curve.points[i].y = std::clamp(safeY, -1.0f, 1.0f);
    return curve.points[i];
}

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
