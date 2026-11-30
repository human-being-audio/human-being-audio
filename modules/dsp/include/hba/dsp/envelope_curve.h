// SPDX-License-Identifier: GPL-3.0-or-later
// Non-periodic piecewise envelope spline (normalised time and value, shaped segments) for kick and
// percussion pitch/amplitude sweeps, plus a prepared form for per-sample evaluation.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace hba::dsp {

inline constexpr int kMaxEnvNodes = 16;

enum class EnvSegment : std::uint8_t {
    line = 0,   // power-tension line between nodes
    exp = 1,    // exponential ease (musical pitch drop / decay)
    smooth = 2, // half-cosine S-curve (zero slope at both ends)
    hold = 3,   // step hold until next knot
};

struct EnvNode {
    float t = 0.0f;       // normalized time, 0..1
    float y = 0.0f;       // normalized value, 0..1
    float tension = 0.0f; // -1..+1 curvature (- bends down/fast drop, + bends up/slow drop)
    EnvSegment seg = EnvSegment::line;

    friend bool operator==(const EnvNode&, const EnvNode&) = default;
};

struct EnvelopeCurve {
    std::array<EnvNode, kMaxEnvNodes> nodes{};
    int count = 0;

    friend bool operator==(const EnvelopeCurve& a, const EnvelopeCurve& b) noexcept HBA_NONBLOCKING {
        if (a.count != b.count)
            return false;
        const int n = std::clamp(a.count, 0, kMaxEnvNodes);
        for (int i = 0; i < n; ++i) {
            if (!(a.nodes[static_cast<std::size_t>(i)] == b.nodes[static_cast<std::size_t>(i)]))
                return false;
        }
        return true;
    }
};

namespace detail {

// Node-constant part of a segment's shape: the line exponent 2^(3 tension), or the exp rate k and
// its denominator expm1(k). `straight` marks the near-zero-tension shortcut to u.
struct EnvShapeConst {
    double rate = 1.0;
    double denom = 1.0;
    bool straight = true;
};

inline EnvShapeConst envShapeConst(EnvSegment seg, double tension) noexcept HBA_NONBLOCKING {
    switch (seg) {
    case EnvSegment::hold:
    case EnvSegment::smooth:
        return {};
    case EnvSegment::exp: {
        // Exponential shaping: rate k = 6 * tension, tension in [-1, 1] (negative moves fast early)
        const double k = std::clamp(tension, -1.0, 1.0) * 6.0;
        if (std::abs(k) < 1.0e-4)
            return {};
        return {k, std::expm1(k), false};
    }
    case EnvSegment::line:
    default:
        if (std::abs(tension) < 1.0e-4)
            return {};
        // Negative tension -> drops/rises fast early; positive tension -> eases early
        return {std::pow(2.0, std::clamp(tension, -1.0, 1.0) * 3.0), 1.0, false};
    }
}

inline double envSegmentShape(EnvSegment seg, const EnvShapeConst& shape, double u) noexcept HBA_NONBLOCKING {
    const double uc = std::clamp(u, 0.0, 1.0);
    switch (seg) {
    case EnvSegment::hold:
        return 0.0;
    case EnvSegment::smooth:
        return 0.5 - 0.5 * std::cos(kPi * uc);
    case EnvSegment::exp:
        return shape.straight ? uc : std::expm1(shape.rate * uc) / shape.denom;
    case EnvSegment::line:
    default:
        return shape.straight ? uc : std::pow(uc, shape.rate);
    }
}

inline double evalSegmentY(const EnvNode& a, const EnvNode& b, const EnvShapeConst& shape,
                           double t) noexcept HBA_NONBLOCKING {
    const double dt = static_cast<double>(b.t) - static_cast<double>(a.t);
    if (dt <= 1.0e-9)
        return static_cast<double>(b.y);
    const double u = std::clamp((t - static_cast<double>(a.t)) / dt, 0.0, 1.0);
    const double s = envSegmentShape(a.seg, shape, u);
    return static_cast<double>(a.y) + (static_cast<double>(b.y) - static_cast<double>(a.y)) * s;
}

// Shared walk for evaluateEnvelope and PreparedEnvelope: shapeOf(i) yields node i's EnvShapeConst.
template <typename ShapeOf>
inline double evaluateEnvelopeWith(const EnvelopeCurve& c, double t, ShapeOf&& shapeOf) noexcept HBA_NONBLOCKING {
    if (c.count <= 0 || !std::isfinite(t))
        return 0.0;
    const double tc = std::clamp(t, 0.0, 1.0);
    if (c.count == 1 || tc <= static_cast<double>(c.nodes[0].t))
        return std::clamp(static_cast<double>(c.nodes[0].y), 0.0, 1.0);
    const int last = std::min(c.count, kMaxEnvNodes) - 1;
    if (tc >= static_cast<double>(c.nodes[static_cast<std::size_t>(last)].t))
        return std::clamp(static_cast<double>(c.nodes[static_cast<std::size_t>(last)].y), 0.0, 1.0);

    for (int i = 0; i < last; ++i) {
        const auto& a = c.nodes[static_cast<std::size_t>(i)];
        const auto& b = c.nodes[static_cast<std::size_t>(i + 1)];
        if (tc <= static_cast<double>(b.t))
            return std::clamp(evalSegmentY(a, b, shapeOf(i), tc), 0.0, 1.0);
    }
    return std::clamp(static_cast<double>(c.nodes[static_cast<std::size_t>(last)].y), 0.0, 1.0);
}

} // namespace detail

// The curve's value in 0..1 at normalised time t (clamped to 0..1). An empty curve or non-finite t reads 0.
inline double evaluateEnvelope(const EnvelopeCurve& c, double t) noexcept HBA_NONBLOCKING {
    return detail::evaluateEnvelopeWith(c, t, [&c](int i) noexcept HBA_NONBLOCKING {
        const auto& node = c.nodes[static_cast<std::size_t>(i)];
        return detail::envShapeConst(node.seg, static_cast<double>(node.tension));
    });
}

// An EnvelopeCurve with each segment's shape constants (pow(2, 3 tension) / expm1(k)) computed once,
// for curves evaluated every sample (Datum's pitch and amplitude sweeps). evaluate() is bit-identical
// to evaluateEnvelope(curve(), t) at one transcendental fewer per call. prepare() again after any edit.
class PreparedEnvelope {
  public:
    PreparedEnvelope() = default;
    explicit PreparedEnvelope(const EnvelopeCurve& c) noexcept HBA_NONBLOCKING { prepare(c); }

    void prepare(const EnvelopeCurve& c) noexcept HBA_NONBLOCKING {
        curve_ = c;
        for (std::size_t i = 0; i < shapes_.size(); ++i)
            shapes_[i] = detail::envShapeConst(c.nodes[i].seg, static_cast<double>(c.nodes[i].tension));
    }

    double evaluate(double t) const noexcept HBA_NONBLOCKING {
        return detail::evaluateEnvelopeWith(curve_, t,
                                            [this](int i) noexcept HBA_NONBLOCKING -> const detail::EnvShapeConst& {
                                                return shapes_[static_cast<std::size_t>(i)];
                                            });
    }

    const EnvelopeCurve& curve() const noexcept { return curve_; }

  private:
    EnvelopeCurve curve_{};
    std::array<detail::EnvShapeConst, kMaxEnvNodes> shapes_{};
};

// Makes a curve safe to evaluate: clamps count and every field, sorts nodes by t, and pins the first node
// to t = 0 and the last to t = 1. A curve with fewer than two nodes becomes the 1 -> 0 line.
inline void sanitizeEnvelope(EnvelopeCurve& c) noexcept HBA_NONBLOCKING {
    c.count = std::clamp(c.count, 0, kMaxEnvNodes);
    if (c.count < 2) {
        c.count = 2;
        c.nodes[0] = {0.0f, 1.0f, 0.0f, EnvSegment::line};
        c.nodes[1] = {1.0f, 0.0f, 0.0f, EnvSegment::line};
        return;
    }
    for (int i = 0; i < c.count; ++i) {
        auto& n = c.nodes[static_cast<std::size_t>(i)];
        n.t = std::isfinite(n.t) ? std::clamp(n.t, 0.0f, 1.0f) : 0.0f;
        n.y = std::isfinite(n.y) ? std::clamp(n.y, 0.0f, 1.0f) : 0.0f;
        n.tension = std::isfinite(n.tension) ? std::clamp(n.tension, -1.0f, 1.0f) : 0.0f;
    }
    // Insertion sort (allocation-free, real-time safe)
    for (int i = 1; i < c.count; ++i) {
        const EnvNode key = c.nodes[static_cast<std::size_t>(i)];
        int j = i - 1;
        while (j >= 0 && c.nodes[static_cast<std::size_t>(j)].t > key.t) {
            c.nodes[static_cast<std::size_t>(j + 1)] = c.nodes[static_cast<std::size_t>(j)];
            --j;
        }
        c.nodes[static_cast<std::size_t>(j + 1)] = key;
    }
    c.nodes[0].t = 0.0f;
    c.nodes[static_cast<std::size_t>(c.count - 1)].t = 1.0f;
}

// Adds an interior node (t clamped to 0.005..0.995) and returns its index, or -1 when the curve is full.
inline int insertEnvelopeNode(EnvelopeCurve& c, float t, float y, float tension = -0.35f,
                              EnvSegment seg = EnvSegment::exp) noexcept HBA_NONBLOCKING {
    if (c.count < 2)
        sanitizeEnvelope(c);
    if (c.count >= kMaxEnvNodes)
        return -1;
    const float tc = std::isfinite(t) ? std::clamp(t, 0.005f, 0.995f) : 0.5f;
    const float yc = std::isfinite(y) ? std::clamp(y, 0.0f, 1.0f) : 0.5f;
    const float tens = std::isfinite(tension) ? std::clamp(tension, -1.0f, 1.0f) : 0.0f;
    c.nodes[static_cast<std::size_t>(c.count)] = {tc, yc, tens, seg};
    ++c.count;
    sanitizeEnvelope(c);
    // The insertion sort is stable, so the new node is the last of any nodes sharing its t:
    // prefer later ties so callers get the node they just inserted.
    int best = 0;
    float bestDist = 2.0f;
    for (int i = 0; i < c.count; ++i) {
        const float d = std::abs(c.nodes[static_cast<std::size_t>(i)].t - tc);
        if (d <= bestDist) {
            bestDist = d;
            best = i;
        }
    }
    return best;
}

// Moves a node. The end nodes keep t = 0 and t = 1; interior nodes stay 0.004 clear of their neighbours.
inline void moveEnvelopeNode(EnvelopeCurve& c, int index, float t, float y) noexcept HBA_NONBLOCKING {
    const int count = std::min(c.count, kMaxEnvNodes);
    if (index < 0 || index >= count)
        return;
    auto& n = c.nodes[static_cast<std::size_t>(index)];
    n.y = std::isfinite(y) ? std::clamp(y, 0.0f, 1.0f) : n.y;
    if (index == 0) {
        n.t = 0.0f;
    } else if (index == count - 1) {
        n.t = 1.0f;
    } else {
        const float prevT = c.nodes[static_cast<std::size_t>(index - 1)].t;
        const float nextT = c.nodes[static_cast<std::size_t>(index + 1)].t;
        const float lo = prevT + 0.004f;
        const float hi = nextT - 0.004f;
        const float safeT = std::isfinite(t) ? t : n.t;
        n.t = lo <= hi ? std::clamp(safeT, lo, hi) : 0.5f * (prevT + nextT);
    }
}

// Removes an interior node. The two end nodes cannot be removed; returns false when nothing changed.
inline bool removeEnvelopeNode(EnvelopeCurve& c, int index) noexcept HBA_NONBLOCKING {
    const int count = std::min(c.count, kMaxEnvNodes);
    if (count <= 2 || index <= 0 || index >= count - 1)
        return false;
    for (int i = index; i < count - 1; ++i)
        c.nodes[static_cast<std::size_t>(i)] = c.nodes[static_cast<std::size_t>(i + 1)];
    c.count = count - 1;
    return true;
}

// Canonical neurofunk kick pitch trajectory: snappy transient chirp -> chest knock -> locked sub.
// y is a normalised sweep position, not Hz: the product maps it. Datum plays the base pitch at
// y = endY (the last node) and (y - endY) * sweepOctaves octaves above it elsewhere, so the comments
// give each node's height above the floor as a fraction of the sweep.
inline EnvelopeCurve defaultKickPitchCurve() noexcept HBA_NONBLOCKING {
    EnvelopeCurve c;
    c.count = 4;
    c.nodes[0] = {0.000f, 0.78f, -0.68f, EnvSegment::exp}; // impact chirp, 0.59 x sweep above base
    c.nodes[1] = {0.065f, 0.34f, -0.42f, EnvSegment::exp}; // chest knock, 0.15 x sweep
    c.nodes[2] = {0.260f, 0.20f, -0.25f, EnvSegment::exp}; // fundamental settle, 0.01 x sweep
    c.nodes[3] = {1.000f, 0.19f, 0.00f, EnvSegment::line}; // locked sub at the base pitch
    return c;
}

// Canonical punchy amplitude envelope: instant onset, authoritative punch hold, tight neuro decay.
inline EnvelopeCurve defaultKickAmpCurve() noexcept HBA_NONBLOCKING {
    EnvelopeCurve c;
    c.count = 4;
    c.nodes[0] = {0.000f, 1.00f, 0.00f, EnvSegment::line};
    c.nodes[1] = {0.240f, 0.94f, -0.15f, EnvSegment::smooth};
    c.nodes[2] = {0.620f, 0.62f, -0.25f, EnvSegment::smooth};
    c.nodes[3] = {1.000f, 0.00f, 0.00f, EnvSegment::line};
    return c;
}

} // namespace hba::dsp
