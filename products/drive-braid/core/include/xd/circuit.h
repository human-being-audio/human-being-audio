// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "xd/modulation.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/svf_response.h>

namespace xd {

inline constexpr std::array<ParamId, 4> kLinks{ParamId::lowMid, ParamId::lowHigh, ParamId::midHigh, ParamId::trio};
inline constexpr std::array<ParamId, 3> kFeeds{ParamId::lowFeed, ParamId::midFeed, ParamId::highFeed};
inline constexpr std::array<ParamId, 3> kReturns{ParamId::lowOut, ParamId::midOut, ParamId::highOut};
inline constexpr std::array<ParamId, 2> kSplits{ParamId::lowSplit, ParamId::highSplit};

struct CurveShape {
    double edge, bias, fold;
    Shape mode = Shape::classic;
    std::array<float, kPoints.size() + 1> points{};

    static double knee(double x) noexcept HBA_NONBLOCKING {
        // The shoulder rolls to a horizontal tangent at the rail.
        const double a = std::abs(x);
        const double t = std::clamp(a - 0.75, 0.0, 0.5);
        return std::copysign(std::min(a, 0.75) + t * (1.0 - t), x);
    }

    double evaluate(Shape kind, double x) const noexcept HBA_NONBLOCKING {
        using namespace hba::dsp;
        double soft = 0.0, hard = 0.0;
        switch (kind) {
        case Shape::draw: {
            const double at = (std::clamp(x, -1.0, 1.0) + 1.0) * 8.0;
            const auto i = std::min(static_cast<std::size_t>(at), kPoints.size() - 1);
            const double a = points[i];
            return a + (at - static_cast<double>(i)) * (points[i + 1] - a);
        }
        case Shape::fiveCell: {
            const double cell = Buchla259Shaper::eval(x);
            soft = std::tanh(cell);
            hard = HardClipShaper::eval(cell);
            break;
        }
        case Shape::uneven: {
            using Uneven = AsymDualCeilingShaper<450, 1000>;
            constexpr double negative = Uneven::kNeg;
            soft = Uneven::eval(x);
            hard = x < 0 ? negative * knee(x / negative) : knee(x);
            break;
        }
        case Shape::rectify:
            soft = std::abs(std::tanh(x));
            hard = RectifierShaper::eval(x);
            break;
        case Shape::classic:
            soft = std::tanh(x);
            hard = knee(x);
            break;
        }
        const double y = soft + edge * (hard - soft);
        const double square = y * y;
        // After full-wave rectification, opposite bias signs still distinguish the two half-cycles.
        const double asym = kind == Shape::rectify && x < 0 ? -bias : bias;
        return y * (1.0 - 1.9 * fold * square) + 0.65 * asym * square;
    }
    double operator()(double x) const noexcept HBA_NONBLOCKING { return evaluate(mode, x); }
};

using Stems = std::array<double, 7>;
static_assert(choices::solo.size() == Stems{}.size() + 1, "Listen needs Mix followed by one choice for every stem");

// Möbius inversion on the nonempty subsets of three bands. F(0) must be zero.
// Each pair subtracts both solo shapes. The triple subtracts every proper subset once.
template <typename Input>
inline Stems separateWith(const auto& f, Input low, Input mid, Input high) noexcept HBA_NONBLOCKING {
    const double l = f(low), m = f(mid), h = f(high);
    const double lm = f(low + mid) - (l + m);
    const double lh = f(low + high) - (l + h);
    const double mh = f(mid + high) - (m + h);
    return {l, m, h, lm, lh, mh, f(low + mid + high) - (l + m + h + lm + lh + mh)};
}

inline Stems separate(const CurveShape& curve, double low, double mid, double high) noexcept HBA_NONBLOCKING {
    // Dispatch once instead of branching inside each of the seven evaluations per oversample.
    const auto with = [&](Shape model) noexcept HBA_NONBLOCKING {
        return separateWith([&](double x) noexcept HBA_NONBLOCKING { return curve.evaluate(model, x); }, low, mid,
                            high);
    };
    if (curve.mode == Shape::classic)
        return with(Shape::classic);
    if (curve.mode == Shape::draw)
        return with(Shape::draw);
    if (curve.mode == Shape::fiveCell)
        return with(Shape::fiveCell);
    if (curve.mode == Shape::uneven)
        return with(Shape::uneven);
    return with(curve.mode);
}

// Skip repeated powers of ten without quantising a moving gain or slowing its updates.
struct CachedGain {
    double db = 0.0;
    double gain = 1.0;
    double at(double value) noexcept HBA_NONBLOCKING {
        if (value != db) {
            db = value;
            gain = hba::dsp::dbToGain(db);
        }
        return gain;
    }
};

struct Circuit {
    CurveShape shape{};
    double drive = 1.0, compensate = 1.0;
    std::array<double, 3> feeds{}, returns{}, bandWet{}, bypass{};
    std::array<double, 4> links{};

    explicit Circuit(const Params& p) noexcept HBA_NONBLOCKING { update(p); }

    void update(const Params& p, Shape from = Shape::classic, double fade = 0.0) noexcept HBA_NONBLOCKING {
        previous = from;
        oldWeight = fade;
        shape.edge = p[ParamId::edge];
        shape.bias = p[ParamId::bias];
        shape.fold = p[ParamId::fold];
        shape.mode = static_cast<Shape>(p.choice(ParamId::shape));
        drive = driveLevel.at(p[ParamId::drive]);
        compensate = trimLevel.at(-static_cast<double>(p[ParamId::drive]) * p[ParamId::trim]);
        if (shape.mode == Shape::draw || previous == Shape::draw) {
            for (std::size_t i = 0; i < kPoints.size(); ++i)
                shape.points[i < 8 ? i : i + 1] = p[kPoints[i]];
        }
        for (std::size_t i = 0; i < 3; ++i) {
            bandWet[i] = p[kBandWet[i]];
            bypass[i] = (1.0 - bandWet[i]) / compensate;
            feeds[i] = drive * feedLevels[i].at(p[kFeeds[i]]);
            returns[i] = returnLevels[i].at(p[kReturns[i]]);
        }
        for (std::size_t i = 0; i < 4; ++i)
            links[i] = p[kLinks[i]];
    }
    Stems process(double l, double m, double h, double input = 1.0) const noexcept HBA_NONBLOCKING {
        return processWith(l, m, h, input, separate);
    }
    Stems processWith(double l, double m, double h, double input, const auto& shaper) const noexcept HBA_NONBLOCKING {
        const double low = feeds[0] * (input * l), mid = feeds[1] * (input * m), high = feeds[2] * (input * h);
        auto stems = shaper(shape, low, mid, high);
        if (oldWeight > 0.0) {
            auto from = shape;
            from.mode = previous;
            const auto old = shaper(from, low, mid, high);
            for (std::size_t i = 0; i < stems.size(); ++i)
                stems[i] += oldWeight * (old[i] - stems[i]);
        }
        // Replace individual returns only after extracting the links. Their dry fractions use the
        // exact split samples at unity through the subsequent compensation, even with Input turned up.
        const std::array<double, 3> clean{l, m, h};
        for (std::size_t i = 0; i < clean.size(); ++i)
            stems[i] = bandWet[i] * stems[i] + bypass[i] * clean[i];
        return stems;
    }
    double bands(const Stems& stems) const noexcept HBA_NONBLOCKING {
        return returns[0] * stems[0] + returns[1] * stems[1] + returns[2] * stems[2];
    }
    double interactions(const Stems& stems) const noexcept HBA_NONBLOCKING {
        return links[0] * stems[3] + links[1] * stems[4] + links[2] * stems[5] + links[3] * stems[6];
    }

  private:
    Shape previous = Shape::classic;
    double oldWeight = 0.0;
    CachedGain driveLevel{}, trimLevel{};
    std::array<CachedGain, 3> feedLevels{}, returnLevels{};
};

// LR4's other split is an all-pass on Low. Its magnitude is one.
inline std::array<double, 3> splitResponse(double hz, double low, double high, double sampleRate) noexcept {
    using namespace hba::dsp::response;
    const double above = std::abs(lr4Hp(hz, low, sampleRate));
    return {std::abs(lr4Lp(hz, low, sampleRate)), above * std::abs(lr4Lp(hz, high, sampleRate)),
            above * std::abs(lr4Hp(hz, high, sampleRate))};
}
} // namespace xd
