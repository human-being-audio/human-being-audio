// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace hba::dsp {

// Equally spaced breakpoints on [-1, 1] with constant extensions. Average over
// a centred triangular window in input space. A locally linear sweep through
// the shaper then has no added delay, even in parallel with a dry path.
template <std::size_t Segments> class TriangularShaper {
    static_assert(Segments > 0);
    static constexpr double scale = static_cast<double>(Segments) * .5;
    struct Knot {
        double value, slope, area, integral;
    };
    std::array<Knot, Segments + 1> knots{};

    // Twice-integrated broken line in grid coordinates (one segment = one unit).
    double primitive(double t) const noexcept HBA_NONBLOCKING {
        if (t < 0.)
            return .5 * knots.front().value * t * t;
        const auto i = static_cast<std::size_t>(std::min(t, static_cast<double>(Segments)));
        const auto& k = knots[i];
        const double u = t - static_cast<double>(i);
        return k.integral + u * (k.area + u * (.5 * k.value + u * (k.slope / 6.)));
    }

  public:
    void update(const std::array<float, Segments + 1>& points) noexcept HBA_NONBLOCKING {
        double area = 0., integral = 0.;
        for (std::size_t i = 0; i <= Segments; ++i) {
            const double y = points[i];
            const double slope = i < Segments ? points[i + 1] - y : 0.;
            knots[i] = {y, slope, area, integral};
            integral += area + .5 * y + slope / 6.;
            area += y + .5 * slope;
        }
    }

    double average(double x, double radius) const noexcept HBA_NONBLOCKING {
        const double t = (x + 1.) * scale;
        const double w = radius * scale;
        if (t + w <= 0.)
            return knots.front().value;
        if (t - w >= static_cast<double>(Segments))
            return knots.back().value;
        // Narrow windows touch at most one corner. Integrate its change of slope
        // directly to avoid cancellation in a second difference near zero speed.
        if (w <= .5) {
            const auto i = static_cast<std::size_t>(t + .5);
            const double dx = t - static_cast<double>(i);
            const double left = i == 0 ? 0. : knots[i - 1].slope;
            const double right = knots[i].slope;
            const double y = knots[i].value + (dx < 0. ? left : right) * dx;
            const double r = w - std::abs(dx);
            if (r <= 0.)
                return y;
            return y + (right - left) * r * (r / w) * (r / w) / 6.;
        }
        return (primitive(t + w) - 2. * primitive(t) + primitive(t - w)) / (w * w);
    }
};

} // namespace hba::dsp
