// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tl/params.h"

#include <hba/dsp/control.h>

#include <algorithm>
#include <cmath>

namespace tl {

struct Scan {
    int first;
    int second;
    double mix;
};

inline Scan padScan(int start, double value) noexcept HBA_NONBLOCKING {
    const double position = std::isfinite(value) ? std::clamp(value, 0.0, static_cast<double>(kSlotCount)) : 0.0;
    const int steps = static_cast<int>(position);
    const int first = (std::clamp(start, 0, kSlotCount - 1) + steps) % kSlotCount;
    return {first, (first + 1) % kSlotCount, position - steps};
}

// Interpolate positions on one tape. Crossfading two audio signals would double the attacks
// and would never produce the intermediate velocities that drive Freeze Grain and Platter.
struct Splice {
    double amount = 0.0;
    double center = 0.875;
    double width = 0.25;
    double edge = 0.2;
    double offset = 0.0;
    double spread = 0.0;
    double gate = 0.0;
    const SlotData* next = nullptr;
    double blend = 0.0;

    double weight(double phase, int band = 1) const noexcept HBA_NONBLOCKING {
        if (width >= 1.0)
            return 1.0;
        const double local = phase - center - static_cast<double>(band - 1) * spread * 0.25;
        const double delta = hba::dsp::frac(local + 0.5) - 0.5;
        const double radius = 0.5 * width;
        if (edge <= 0.0)
            return delta >= -radius && delta < radius ? 1.0 : 0.0;
        const double inside = radius - std::abs(delta);
        if (inside <= 0.0)
            return 0.0;
        // As the last gap closes, shrink its shoulders too. Full width has no periodic notch.
        const double feather = 0.5 * edge * std::min(width, 1.0 - width);
        if (inside >= feather)
            return 1.0;
        const double t = inside / feather;
        return t * t * (3.0 - 2.0 * t);
    }

    double delay(const SlotData& base, const SlotData& donor, double phase, double cycleQuarters, double masterDepth,
                 double bandDepth, BandScale scale, double scrubOffset, int band = 1) const noexcept HBA_NONBLOCKING {
        const double mix = amount > 0.0 ? amount * weight(phase, band) : 0.0;
        const double a =
            evalBandDelayBeats(base.timeCurve, phase, cycleQuarters, masterDepth, bandDepth, scale, scrubOffset);
        if (mix <= 0.0)
            return a;
        const double at = hba::dsp::frac(phase + offset);
        const auto read = [&](const SlotData& pad) noexcept HBA_NONBLOCKING {
            return evalBandDelayBeats(pad.timeCurve, at, cycleQuarters, masterDepth, bandDepth, scale, scrubOffset);
        };
        double b = read(donor);
        if (blend > 0.0 && next)
            b += blend * (read(*next) - b);
        return mix >= 1.0 ? b : a + mix * (b - a);
    }

    double gain(const SlotData& base, const SlotData& donor, double phase, double gateDepth,
                int band = 1) const noexcept HBA_NONBLOCKING {
        const double a = evalGateGain(base.gateCurve, phase, gateDepth);
        const double mix = gate > 0.0 ? gate * weight(phase, band) : 0.0;
        if (mix <= 0.0 || gateDepth <= 0.0)
            return a;
        const double at = hba::dsp::frac(phase + offset);
        double b = evalGateGain(donor.gateCurve, at, gateDepth);
        if (blend > 0.0 && next)
            b += blend * (evalGateGain(next->gateCurve, at, gateDepth) - b);
        return mix >= 1.0 ? b : a + mix * (b - a);
    }

    struct Head {
        double delay;
        double velocity;
    };

    Head head(const SlotData& base, const SlotData& donor, double phase, double cycleQuarters, double masterDepth,
              double bandDepth, BandScale scale, double scrubOffset, int band = 1) const noexcept HBA_NONBLOCKING {
        phase = hba::dsp::frac(phase);
        const double now = delay(base, donor, phase, cycleQuarters, masterDepth, bandDepth, scale, scrubOffset, band);
        if (amount <= 0.0)
            return {now,
                    evalBandVelocity(base.timeCurve, phase, cycleQuarters, masterDepth, bandDepth, scale, scrubOffset)};
        // A jump is not a speed. Keep the difference on the same side of both loop seams
        // and a hard cut, or the outgoing head would coast backwards before the cut.
        const double donorPhase = hba::dsp::frac(phase + offset);
        const auto crosses = [&](double delta) noexcept HBA_NONBLOCKING {
            if (phase + delta < 0.0 || phase + delta >= 1.0 || donorPhase + delta < 0.0 || donorPhase + delta >= 1.0)
                return true;
            if (scale == BandScale::doubleRate &&
                ((phase < 0.5) != (phase + delta < 0.5) || (donorPhase < 0.5) != (donorPhase + delta < 0.5)))
                return true;
            return edge <= 0.0 && weight(phase, band) != weight(phase + delta, band);
        };
        double step = 1.0e-3;
        if (crosses(step)) {
            step = -step;
            for (int i = 0; i < 8 && crosses(step); ++i)
                step *= -0.25;
            if (crosses(step))
                return {now, 1.0};
        }
        const double later =
            delay(base, donor, phase + step, cycleQuarters, masterDepth, bandDepth, scale, scrubOffset, band);
        return {now, std::clamp(1.0 - (later - now) / (step * cycleQuarters), -4.0, 4.0)};
    }

    double velocity(const SlotData& base, const SlotData& donor, double phase, double cycleQuarters, double masterDepth,
                    double bandDepth, BandScale scale, double scrubOffset,
                    int band = 1) const noexcept HBA_NONBLOCKING {
        return head(base, donor, phase, cycleQuarters, masterDepth, bandDepth, scale, scrubOffset, band).velocity;
    }
};

template <class Read> Splice spliceFrom(const Read& read) {
    using P = ParamId;
    return {read(P::spliceAmount), read(P::spliceCenter), read(P::spliceWidth), read(P::spliceEdge),
            read(P::spliceOffset), read(P::spliceSpread), read(P::spliceGate)};
}

inline Splice spliceFrom(const Params& params) noexcept HBA_NONBLOCKING {
    return spliceFrom([&](ParamId id) noexcept HBA_NONBLOCKING { return params[id]; });
}

} // namespace tl
