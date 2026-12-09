// SPDX-License-Identifier: GPL-3.0-or-later
// Whole-shape edits for drawn curves, as the editor's tools make them and the factory banks are built from:
// flip, reverse, mirror, repeat, shift, randomise, the pencil (a held step per grid cell) and the line.
// Plain value functions on hba::dsp::Curve, so what a test checks is what the editor does. Each returns
// false, leaving the curve as it was, when the result would need more than kMaxCurvePoints.
#pragma once

#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hba::dsp::curve_ops {

namespace detail {
inline std::size_t at(int i) noexcept HBA_NONBLOCKING { return static_cast<std::size_t>(i); }
inline int countOf(const Curve& c) noexcept HBA_NONBLOCKING { return std::clamp(c.count, 0, kMaxCurvePoints); }
// A position in the cycle, wrapped into 0..0.9999 (the range a curve keeps).
inline float wrap(float x) noexcept HBA_NONBLOCKING {
    float w = x - std::floor(x);
    if (w >= 0.99995f)
        w = 0.0f; // a hair below 1 is the start of the next cycle
    return std::clamp(w, 0.0f, 0.9999f);
}
// The index of the point whose segment covers x (the last point at or before x; before the first point,
// the last point's segment wraps round to it).
inline int governing(const Curve& c, float x) noexcept HBA_NONBLOCKING {
    const int n = countOf(c);
    int from = n - 1;
    for (int i = 0; i < n; ++i) {
        if (c.points[at(i)].x > x)
            break;
        from = i;
    }
    return from;
}
inline Curve sorted(const CurvePoint* points, int n) noexcept HBA_NONBLOCKING {
    Curve out;
    for (int i = 0; i < n; ++i)
        addPoint(out, points[i]);
    return out;
}
} // namespace detail

// Up becomes down. Exact: a segment's shape does not depend on which way it goes.
inline Curve invert(const Curve& c) noexcept HBA_NONBLOCKING {
    Curve out = c;
    for (int i = 0; i < detail::countOf(out); ++i)
        out.points[detail::at(i)].y = -out.points[detail::at(i)].y;
    return out;
}

// Played backwards. Lines, holds and smooth segments reverse exactly; a bent line reverses with its bend
// turned round (t^e read backwards is 1 - (1 - t)^e, drawn here as the opposite bend: the same ease the other
// way). Where a hold jumps up to a point that glides on, backwards the glide arrives and then jumps: that
// takes a second point, and the jump comes a hair (1e-4 of the cycle) late. False if that would be too many points.
inline bool reverse(Curve& c) noexcept HBA_NONBLOCKING {
    const int n = detail::countOf(c);
    if (n <= 1)
        return true;
    constexpr float kHair = 1.0e-4f;
    CurvePoint pts[kMaxCurvePoints];
    int k = 0;
    for (int i = 0; i < n; ++i) {
        const auto& here = c.points[detail::at(i)];
        const auto& incoming = c.points[detail::at(i == 0 ? n - 1 : i - 1)]; // the segment arriving here
        const float x = detail::wrap(1.0f - here.x);
        if (incoming.segment != Segment::hold) {
            if (k >= kMaxCurvePoints)
                return false;
            pts[k++] = {x, here.y, incoming.segment == Segment::line ? -incoming.tension : 0.0f, incoming.segment};
            continue;
        }
        // A hold arrives at its old value and jumps to this point's: backwards, it leaves here at the old
        // value, and whatever arrives (this point's own segment, reversed) arrives at this point's value,
        // which it holds for a hair before the jump.
        float leave = x;
        if (here.segment != Segment::hold) {
            if (k >= kMaxCurvePoints)
                return false;
            pts[k++] = {x, here.y, 0.0f, Segment::hold};
            leave = detail::wrap(x + kHair);
        }
        if (k >= kMaxCurvePoints)
            return false;
        pts[k++] = {leave, incoming.y, 0.0f, Segment::hold};
    }
    c = detail::sorted(pts, k);
    return true;
}

// The shape squeezed into the first `1/times` of the cycle and played `times` times.
inline bool repeat(Curve& c, int times) noexcept HBA_NONBLOCKING {
    const int n = detail::countOf(c);
    if (times <= 1 || n == 0)
        return times == 1;
    if (n * times > kMaxCurvePoints)
        return false;
    CurvePoint pts[kMaxCurvePoints];
    int k = 0;
    for (int r = 0; r < times; ++r) {
        for (int i = 0; i < n; ++i) {
            CurvePoint p = c.points[detail::at(i)];
            p.x = (p.x + static_cast<float>(r)) / static_cast<float>(times);
            pts[k++] = p;
        }
    }
    c = detail::sorted(pts, k);
    return true;
}

namespace detail {
// A point at x on the curve, with the segment that was playing there (exact for holds and straight lines;
// a glide or a bend split in two is close but not the same).
inline bool splitAt(Curve& c, float x) noexcept HBA_NONBLOCKING {
    const int n = countOf(c);
    if (n == 0)
        return false;
    const int gov = governing(c, x);
    if (std::abs(c.points[at(gov)].x - x) < 1.0e-6f)
        return true;
    const auto& g = c.points[at(gov)];
    return addPoint(c, {x, evaluate(c, static_cast<double>(x)), g.tension, g.segment}) >= 0;
}
} // namespace detail

// The shape in the first half, then the same shape backwards: a palindrome.
inline bool mirror(Curve& c) noexcept HBA_NONBLOCKING {
    if (detail::countOf(c) == 0)
        return false;
    Curve start = c;
    if (!detail::splitAt(start, 0.0f)) // each half must begin on a point of its own
        return false;
    const int n = detail::countOf(start);
    Curve back = start;
    if (!reverse(back))
        return false;
    const int m = detail::countOf(back);
    if (n + m > kMaxCurvePoints)
        return false;
    CurvePoint pts[kMaxCurvePoints];
    for (int i = 0; i < n; ++i) {
        pts[i] = start.points[detail::at(i)];
        pts[i].x *= 0.5f;
    }
    for (int i = 0; i < m; ++i) {
        pts[n + i] = back.points[detail::at(i)];
        pts[n + i].x = 0.5f + 0.5f * pts[n + i].x;
    }
    c = detail::sorted(pts, n + m);
    return true;
}

// Moved along the cycle by `by` (a share of it, either way), wrapping round: the same shape, started later.
inline Curve shift(const Curve& c, float by) noexcept HBA_NONBLOCKING {
    const int n = detail::countOf(c);
    CurvePoint pts[kMaxCurvePoints];
    for (int i = 0; i < n; ++i) {
        pts[i] = c.points[detail::at(i)];
        pts[i].x = detail::wrap(pts[i].x + by);
    }
    return detail::sorted(pts, n);
}

// Removes the points in [from, to) and, so the rest of the shape stays where it was, puts a point at `to`
// carrying on the value and segment that were there. Points are counted first: false if it will not fit.
namespace detail {
inline bool clearSpan(Curve& c, float from, float to, int adding) noexcept HBA_NONBLOCKING {
    const int n = countOf(c);
    const bool wraps = to >= 0.99995f;
    // What was playing at `to`, to carry on from there.
    const float toX = wraps ? 0.0f : to;
    const int gov = n > 0 ? governing(c, toX) : -1;
    const bool pointAtTo = n > 0 && std::abs(c.points[at(gov)].x - toX) < 1.0e-5f;
    CurvePoint carry{toX, n > 0 ? evaluate(c, static_cast<double>(toX)) : 0.0f, 0.0f, Segment::line};
    if (gov >= 0) {
        carry.segment = c.points[at(gov)].segment;
        carry.tension = c.points[at(gov)].tension;
    }
    int kept = 0;
    CurvePoint pts[kMaxCurvePoints];
    for (int i = 0; i < n; ++i) {
        const float x = c.points[at(i)].x;
        if (x >= from - 1.0e-6f && x < to - 1.0e-6f)
            continue;
        pts[kept++] = c.points[at(i)];
    }
    // A span reaching the end of the cycle carries on at its start: what played over [0, first point) was
    // the last point's segment, so a point at 0 keeps it (unless the span is the whole cycle).
    const bool needCarry = !pointAtTo && !(wraps && from <= 1.0e-6f);
    if (kept + adding + (needCarry ? 1 : 0) > kMaxCurvePoints)
        return false;
    if (needCarry)
        pts[kept++] = carry;
    c = sorted(pts, kept);
    return true;
}
} // namespace detail

// The pencil: the cell [from, to) holds `value`, the rest of the shape as it was.
inline bool paintStep(Curve& c, float from, float to, float value) noexcept HBA_NONBLOCKING {
    from = std::clamp(from, 0.0f, 0.9999f);
    to = std::clamp(to, from + 1.0e-4f, 1.0f);
    Curve out = c;
    if (!detail::clearSpan(out, from, to, 1))
        return false;
    addPoint(out, {from, std::clamp(value, -1.0f, 1.0f), 0.0f, Segment::hold});
    c = out;
    return true;
}

// The line tool: a straight line from (x0, y0) to (x1, y1), replacing what was between them.
inline bool drawLine(Curve& c, float x0, float y0, float x1, float y1) noexcept HBA_NONBLOCKING {
    if (x1 < x0) {
        std::swap(x0, x1);
        std::swap(y0, y1);
    }
    x0 = std::clamp(x0, 0.0f, 0.9999f);
    x1 = std::clamp(x1, x0, 1.0f);
    if (x1 - x0 < 1.0e-4f)
        return false;
    Curve out = c;
    // The end point replaces whatever was at x1 (its value becomes the line's end); after it, the shape
    // carries on from that point with the segment it had. A line to the end of the cycle ends on its last
    // point (a hair before 1), and the cycle's start keeps its own value.
    const bool endInside = x1 < 0.99995f;
    if (!detail::clearSpan(out, x0, endInside ? x1 + 1.0e-4f : 1.0f, 2))
        return false;
    CurvePoint end{endInside ? x1 : 0.9999f, std::clamp(y1, -1.0f, 1.0f), 0.0f, Segment::line};
    if (endInside) {
        // clearSpan left a carry point a hair after x1: the end point takes its place, keeping its segment.
        const int gov = detail::governing(out, x1 + 1.0e-4f);
        if (gov >= 0 && std::abs(out.points[detail::at(gov)].x - (x1 + 1.0e-4f)) < 1.0e-5f) {
            end.segment = out.points[detail::at(gov)].segment;
            end.tension = out.points[detail::at(gov)].tension;
            if (out.count == 1)
                out.count = 0; // removePoint keeps a sole point, while we are about to add x0 and end
            else
                removePoint(out, gov);
        }
    }
    addPoint(out, {x0, std::clamp(y0, -1.0f, 1.0f), 0.0f, Segment::line});
    addPoint(out, end);
    c = out;
    return true;
}

// A value in -1..1 from a seed and an index, the same on every machine.
constexpr float hashed(std::uint32_t seed, int index) noexcept HBA_NONBLOCKING {
    const std::uint32_t h = laneHash(seed * 0x9e3779b9U + static_cast<std::uint32_t>(index) * 0x85ebca6bU + 1U);
    return static_cast<float>(static_cast<double>(h) / 2147483647.5 - 1.0);
}

// A fresh shape on `steps` cells (at most kMaxCurvePoints), different for every seed: `style` 0 holds each
// step, 1 glides between them, 2 mixes holds, bent lines and glides.
inline Curve randomise(std::uint32_t seed, int steps, int style) noexcept HBA_NONBLOCKING {
    steps = std::clamp(steps, 2, kMaxCurvePoints);
    Curve out;
    for (int k = 0; k < steps; ++k) {
        CurvePoint p;
        p.x = static_cast<float>(k) / static_cast<float>(steps);
        // Quantised to eighths of the swing, as the editor's grid snaps.
        p.y = std::round(hashed(seed, k) * 4.0f) / 4.0f;
        if (style == 0) {
            p.segment = Segment::hold;
        } else if (style == 1) {
            p.segment = Segment::smooth;
        } else {
            const float pick = hashed(seed ^ 0xA5A5A5A5U, k);
            p.segment = pick < -0.33f ? Segment::hold : (pick < 0.33f ? Segment::line : Segment::smooth);
            if (p.segment == Segment::line)
                p.tension = std::round(hashed(seed ^ 0x5A5A5A5AU, k) * 4.0f) / 4.0f;
        }
        addPoint(out, p);
    }
    return out;
}

// A Euclidean rhythm: `hits` spread as evenly as they go over `steps`, turned by `rotate` steps, each hit a
// gate open for `gate` of its step (1 = to the next step). The classic E(3, 8) is x..x..x.
constexpr bool euclidHit(int hits, int steps, int k) noexcept HBA_NONBLOCKING {
    if (steps <= 0 || hits <= 0)
        return false;
    const int kk = ((k % steps) + steps) % steps;
    return (kk * hits) % steps < hits;
}

inline Curve euclid(int hits, int steps, int rotate = 0, float gate = 0.5f) noexcept HBA_NONBLOCKING {
    steps = std::clamp(steps, 1, kMaxCurvePoints);
    hits = std::clamp(hits, 0, steps);
    Curve out;
    const float cell = 1.0f / static_cast<float>(steps);
    for (int k = 0; k < steps; ++k) {
        if (!euclidHit(hits, steps, k - rotate))
            continue;
        const float x = static_cast<float>(k) * cell;
        addPoint(out, {x, 1.0f, 0.0f, Segment::hold});
        // A full-length gate runs into the next hit without closing.
        const bool nextHit = euclidHit(hits, steps, k + 1 - rotate);
        if (gate < 1.0f || !nextHit)
            addPoint(out, {x + cell * std::clamp(gate, 0.05f, 1.0f), -1.0f, 0.0f, Segment::hold});
    }
    if (out.count == 0)
        addPoint(out, {0.0f, -1.0f, 0.0f, Segment::hold});
    return out;
}

} // namespace hba::dsp::curve_ops
