// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// DAFx 2025/26 Drawable Piecewise-Linear Exact-Antiderivative Poly-ADAA2 Waveshaper Table.
// Compiles any user-drawn MapCurve (x in [0, 1] -> u in [-1, 1], y in [-1, 1]) into a
// 256-bin table with exact closed-form piecewise-linear f(u), quadratic F1(u), and cubic F2(u)
// satisfying F2''(u) == F1'(u) == f(u) everywhere with F1(0) == F2(0) == 0.
// Strictly zero-allocation and [[clang::nonblocking]].
#pragma once

#include "bn/curve.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace bn {

enum class LutShapePreset : int {
    tube = 0,
    fold = 1,
    step = 2,
    diode = 3,
    sineFold = 4,
    rectify = 5,
    linear = 6,
    count
};

inline constexpr std::array<std::string_view, static_cast<std::size_t>(LutShapePreset::count)> kLutShapePresetNames{
    "Tube", "Fold", "Step", "Diode", "SineFold", "Rectify", "Linear"};

inline MapCurve lutPresetCurve(LutShapePreset preset) noexcept HBA_NONBLOCKING {
    switch (preset) {
    case LutShapePreset::tube:
        return maps::make({
            {0.00f, -0.96f, 0.0f, Segment::smooth},
            {0.20f, -0.78f, 0.0f, Segment::smooth},
            {0.50f, 0.00f, 0.0f, Segment::smooth},
            {0.80f, 0.78f, 0.0f, Segment::smooth},
            {1.00f, 0.96f, 0.0f, Segment::line},
        });
    case LutShapePreset::fold:
        return maps::make({
            {0.00f, 0.45f, 0.0f, Segment::smooth},
            {0.18f, -0.94f, 0.0f, Segment::smooth},
            {0.50f, 0.00f, 0.0f, Segment::smooth},
            {0.82f, 0.94f, 0.0f, Segment::smooth},
            {1.00f, -0.45f, 0.0f, Segment::line},
        });
    case LutShapePreset::step:
        return maps::make({
            {0.00f, -0.92f, 0.0f, Segment::hold},
            {0.17f, -0.60f, 0.0f, Segment::hold},
            {0.34f, -0.25f, 0.0f, Segment::hold},
            {0.50f, 0.00f, 0.0f, Segment::hold},
            {0.66f, 0.25f, 0.0f, Segment::hold},
            {0.83f, 0.60f, 0.0f, Segment::hold},
            {1.00f, 0.92f, 0.0f, Segment::line},
        });
    case LutShapePreset::diode:
        return maps::make({
            {0.00f, -0.98f, 0.0f, Segment::smooth},
            {0.32f, -0.76f, 0.0f, Segment::smooth},
            {0.50f, 0.00f, 0.0f, Segment::smooth},
            {0.64f, 0.48f, 0.0f, Segment::smooth},
            {0.82f, 0.62f, 0.0f, Segment::smooth},
            {1.00f, 0.68f, 0.0f, Segment::line},
        });
    case LutShapePreset::sineFold:
        return maps::make({
            {0.00f, -0.20f, 0.0f, Segment::smooth},
            {0.14f, 0.88f, 0.0f, Segment::smooth},
            {0.32f, -0.92f, 0.0f, Segment::smooth},
            {0.50f, 0.00f, 0.0f, Segment::smooth},
            {0.68f, 0.92f, 0.0f, Segment::smooth},
            {0.86f, -0.88f, 0.0f, Segment::smooth},
            {1.00f, 0.20f, 0.0f, Segment::line},
        });
    case LutShapePreset::rectify:
        return maps::make({
            {0.00f, 0.95f, 0.0f, Segment::smooth},
            {0.25f, 0.52f, 0.0f, Segment::smooth},
            {0.50f, -0.30f, 0.0f, Segment::smooth},
            {0.75f, 0.52f, 0.0f, Segment::smooth},
            {1.00f, 0.95f, 0.0f, Segment::line},
        });
    case LutShapePreset::linear:
    case LutShapePreset::count:
        break;
    }
    return straightMap(true);
}

inline MapCurve defaultLutCurve() noexcept HBA_NONBLOCKING { return lutPresetCurve(LutShapePreset::tube); }

// Exact piecewise-linear waveshaper table on [-1, 1] with exact analytical quadratic F1 and cubic F2.
struct LutAdaa2Table {
    static constexpr int kBins = 256;
    static constexpr double kStep = 2.0 / static_cast<double>(kBins);
    static constexpr double kInvStep = 0.5 * static_cast<double>(kBins);

    std::array<double, kBins + 1> f{};
    std::array<double, kBins> slope{};
    std::array<double, kBins + 1> f1{};
    std::array<double, kBins + 1> f2{};

    LutAdaa2Table() noexcept HBA_NONBLOCKING { build(defaultLutCurve()); }

    void build(const MapCurve& curve) noexcept HBA_NONBLOCKING {
        const bool isEmpty = curve.empty();
        for (int i = 0; i <= kBins; ++i) {
            const float x = static_cast<float>(i) / static_cast<float>(kBins);
            const double y =
                isEmpty ? (2.0 * static_cast<double>(x) - 1.0) : static_cast<double>(evaluateMap(curve, x));
            f[static_cast<std::size_t>(i)] = std::isfinite(y) ? std::clamp(y, -1.0, 1.0) : 0.0;
        }
        for (int i = 0; i < kBins; ++i) {
            slope[static_cast<std::size_t>(i)] =
                (f[static_cast<std::size_t>(i + 1)] - f[static_cast<std::size_t>(i)]) * kInvStep;
        }

        // Exact integral F1 from -1 upward, then re-centered so F1(0) == 0.
        f1[0] = 0.0;
        for (int i = 0; i < kBins; ++i) {
            const double fi = f[static_cast<std::size_t>(i)];
            const double mi = slope[static_cast<std::size_t>(i)];
            f1[static_cast<std::size_t>(i + 1)] =
                f1[static_cast<std::size_t>(i)] + fi * kStep + 0.5 * mi * kStep * kStep;
        }
        const double f1Mid = f1[static_cast<std::size_t>(kBins / 2)];
        for (double& v : f1)
            v -= f1Mid;

        // Exact integral F2 of centered F1, then re-centered so F2(0) == 0.
        f2[0] = 0.0;
        const double h2 = kStep * kStep;
        const double h3 = h2 * kStep;
        for (int i = 0; i < kBins; ++i) {
            const double f1i = f1[static_cast<std::size_t>(i)];
            const double fi = f[static_cast<std::size_t>(i)];
            const double mi = slope[static_cast<std::size_t>(i)];
            f2[static_cast<std::size_t>(i + 1)] =
                f2[static_cast<std::size_t>(i)] + f1i * kStep + 0.5 * fi * h2 + (1.0 / 6.0) * mi * h3;
        }
        const double f2Mid = f2[static_cast<std::size_t>(kBins / 2)];
        for (double& v : f2)
            v -= f2Mid;
    }

    double eval(double u) const noexcept HBA_NONBLOCKING {
        if (!std::isfinite(u))
            return 0.0;
        if (u <= -1.0)
            return f[0];
        if (u >= 1.0)
            return f[kBins];
        const double pos = (u + 1.0) * kInvStep;
        const int idx = std::min(static_cast<int>(pos), kBins - 1);
        const double t = (u - (-1.0 + static_cast<double>(idx) * kStep));
        return f[static_cast<std::size_t>(idx)] + slope[static_cast<std::size_t>(idx)] * t;
    }

    double ad1(double u) const noexcept HBA_NONBLOCKING {
        if (!std::isfinite(u))
            return 0.0;
        if (u <= -1.0) {
            const double d = u + 1.0;
            return f1[0] + f[0] * d;
        }
        if (u >= 1.0) {
            const double d = u - 1.0;
            return f1[kBins] + f[kBins] * d;
        }
        const double pos = (u + 1.0) * kInvStep;
        const int idx = std::min(static_cast<int>(pos), kBins - 1);
        const double t = (u - (-1.0 + static_cast<double>(idx) * kStep));
        const auto i = static_cast<std::size_t>(idx);
        return f1[i] + f[i] * t + 0.5 * slope[i] * t * t;
    }

    double ad2(double u) const noexcept HBA_NONBLOCKING {
        if (!std::isfinite(u))
            return 0.0;
        if (u <= -1.0) {
            const double d = u + 1.0;
            return f2[0] + f1[0] * d + 0.5 * f[0] * d * d;
        }
        if (u >= 1.0) {
            const double d = u - 1.0;
            return f2[kBins] + f1[kBins] * d + 0.5 * f[kBins] * d * d;
        }
        const double pos = (u + 1.0) * kInvStep;
        const int idx = std::min(static_cast<int>(pos), kBins - 1);
        const double t = (u - (-1.0 + static_cast<double>(idx) * kStep));
        const auto i = static_cast<std::size_t>(idx);
        return f2[i] + f1[i] * t + 0.5 * f[i] * t * t + (1.0 / 6.0) * slope[i] * t * t * t;
    }
};

// Stateful 2nd-order ADAA processor for a runtime LutAdaa2Table with exact Bilbao turning-point fallback.
class LutAdaa2Processor {
  public:
    static constexpr double kEps1 = 1.0e-5;
    static constexpr double kEps2 = 1.0e-4;
    static constexpr double kEpsTurn = 1.0e-4;

    void reset() noexcept HBA_NONBLOCKING {
        x1_ = 0.0;
        x2_ = 0.0;
        f2_1_ = 0.0;
        d1_1_ = 0.0;
        primed_ = false;
    }

    void prime(const LutAdaa2Table& table, double u1, double u2) noexcept HBA_NONBLOCKING {
        x1_ = u1;
        x2_ = u2;
        f2_1_ = table.ad2(u1);
        const double diff = u1 - u2;
        d1_1_ = std::abs(diff) > kEps1 ? (f2_1_ - table.ad2(u2)) / diff : table.ad1(0.5 * (u1 + u2));
        primed_ = true;
    }

    // Recomputes cached antiderivative values at existing (x1_, x2_) after a live curve edit without clicking.
    void syncTable(const LutAdaa2Table& table) noexcept HBA_NONBLOCKING {
        if (primed_)
            prime(table, x1_, x2_);
    }

    double process(const LutAdaa2Table& table, double x0) noexcept HBA_NONBLOCKING {
        if (!std::isfinite(x0))
            x0 = 0.0;
        x0 = std::clamp(x0, -16.0, 16.0);
        if (!primed_) {
            prime(table, x0, x0);
            return table.eval(x0);
        }

        const double f2_0 = table.ad2(x0);
        const double diff01 = x0 - x1_;
        const double d1_0 = std::abs(diff01) > kEps1 ? (f2_0 - f2_1_) / diff01 : table.ad1(0.5 * (x0 + x1_));

        const double diff02 = x0 - x2_;
        double y = 0.0;
        if (std::abs(diff02) > kEps2) {
            y = 2.0 * (d1_0 - d1_1_) / diff02;
        } else {
            const double xBar = 0.5 * (x0 + x2_);
            const double delta = xBar - x1_;
            if (std::abs(delta) > kEpsTurn) {
                const double f2Bar = table.ad2(xBar);
                const double d1Bar = (f2Bar - f2_1_) / delta;
                y = 2.0 * (table.ad1(xBar) - d1Bar) / delta;
            } else {
                y = table.eval((x0 + x1_ + x2_) * (1.0 / 3.0));
            }
        }

        x2_ = x1_;
        x1_ = x0;
        f2_1_ = f2_0;
        d1_1_ = d1_0;
        return std::isfinite(y) ? std::clamp(y, -2.0, 2.0) : 0.0;
    }

  private:
    double x1_ = 0.0;
    double x2_ = 0.0;
    double f2_1_ = 0.0;
    double d1_1_ = 0.0;
    bool primed_ = false;
};

} // namespace bn
