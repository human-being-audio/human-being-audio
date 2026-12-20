// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "hx/spectrum.h"

#include <hba/dsp/analytic_bank.h>
#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace hx {

// Four harmonic spectra, three rotatable bands, and a stationary fundamental + octave.
// The higher the highest harmonic the longer the cycle, so a high partial still has at
// least 64 table entries per period. All voices and instances share one read-only set.
struct OscillatorBank {
    hba::dsp::AnalyticBank<4, 512, 1, 1, 2> core;
    hba::dsp::AnalyticBank<4, 1024, 3, 3, 4, 5, 6, 7> low;
    hba::dsp::AnalyticBank<4, 2048, 8, 8, 10, 13, 16, 20> mid;
    hba::dsp::AnalyticBank<4, 8192, 21, 21, 27, 34, 43, 54, 68, 86, 108, kHarmonics> high;

    OscillatorBank() {
        auto amplitude = [](int frame, int h) { return partialGain(frame / 3., h); };
        core.prepare(amplitude);
        low.prepare(amplitude);
        mid.prepare(amplitude);
        high.prepare(amplitude);
    }

    static const OscillatorBank& shared() {
        static const OscillatorBank bank;
        return bank;
    }
};

struct Tone : PartialFrame {
    double ratioB = 1;
    double width = 0;
    double shear = 0;
    double drift = 0;
    std::array<double, 3> rates{};

    void follow(const Tone& target, double alpha) noexcept HBA_NONBLOCKING {
        auto smooth = [alpha](double& y, double x) noexcept HBA_NONBLOCKING { y += alpha * (x - y); };
        smooth(shapeA, target.shapeA);
        smooth(shapeB, target.shapeB);
        smooth(levelA, target.levelA);
        smooth(levelB, target.levelB);
        smooth(ratioB, target.ratioB);
        smooth(width, target.width);
        smooth(split, target.split);
        smooth(shear, target.shear);
        smooth(drift, target.drift);
        for (std::size_t b = 0; b < 3; ++b)
            smooth(gains[b], target.gains[b]);
        rates = target.rates;
    }
};

struct Rotation {
    double sine = 0;
    double cosine = 1;
    double rate = -1;
    double correction = 0;
    double decrement = 0;
    int remaining = 0;

    // A changed integer rate can put the moving partner half a turn away. Walk
    // the shortest arc to its new phase in 4 ms, finishing before the downbeat.
    void set(double bar, double nextRate, double shear, double sampleRate, double barSamples) noexcept HBA_NONBLOCKING {
        const double next = beatPhase(bar, nextRate, shear);
        if (rate >= 0 && rate != nextRate) {
            const double previous = beatPhase(bar, rate, shear);
            correction = std::remainder(previous + correction - next, 1.);
            remaining = std::max(1, static_cast<int>(std::min(0.004 * sampleRate, (1 - bar) * barSamples)));
            decrement = correction / remaining;
        }
        rate = nextRate;
        if (remaining > 0) {
            --remaining;
            correction = remaining == 0 ? 0.0 : correction - decrement;
        }
        const double angle = hba::dsp::kTwoPi * (next + correction);
        sine = std::sin(angle);
        cosine = std::cos(angle);
    }
};

struct Stereo {
    double l = 0;
    double r = 0;
};

struct OscillatorBands {
    decltype(OscillatorBank::core)::Band core;
    decltype(OscillatorBank::low)::Band low;
    decltype(OscillatorBank::mid)::Band mid;
    decltype(OscillatorBank::high)::Band high;
};

struct Oscillator {
    double phase = 0;
    double detunePhase = 0;
    double lastLimit = 0;
    double lastBudget = 0;

    double weight(const OscillatorBank& bank, int h) const noexcept HBA_NONBLOCKING {
        switch (harmonicBand(h)) {
        case 0:
            return bank.low.weight(h, lastBudget);
        case 1:
            return bank.mid.weight(h, lastBudget);
        case 2:
            return bank.high.weight(h, lastBudget);
        default:
            return bank.core.weight(h, lastLimit);
        }
    }

    OscillatorBands prepareBands(const OscillatorBank& bank, double limit, double drift) noexcept HBA_NONBLOCKING {
        lastLimit = limit;
        lastBudget = limit / (1.0 + drift);
        return {bank.core.select(limit), bank.low.select(lastBudget), bank.mid.select(lastBudget),
                bank.high.select(lastBudget)};
    }

    Stereo tick(const OscillatorBank& bank, double inc, const OscillatorBands& bands, hba::dsp::AnalyticFrame<4> shape,
                double level, const Tone& tone, const std::array<Rotation, 3>& clocks) noexcept HBA_NONBLOCKING {
        phase = hba::dsp::frac(phase + inc);
        detunePhase = hba::dsp::frac(detunePhase + inc * tone.drift);
        if (level < 1.e-8 || !bands.core.active())
            return {};
        const double locked = bank.core.read(phase, shape, bands.core).sine;
        double mid = locked;
        double side = 0;
        const double freePhase = hba::dsp::frac(phase + detunePhase);
        // The moving side crossfades between a conventionally detuned duplicate and
        // a quadrature rotation. Each rotating group shares one offset in Hz.
        auto add = [&](const auto& table, auto selection, std::size_t band) noexcept HBA_NONBLOCKING {
            const auto anchor = table.read(phase, shape, selection);
            const auto& clock = clocks[band];
            double moving = clock.cosine * anchor.sine + clock.sine * anchor.cosine;
            if (tone.split < 1.0 - 1.e-8) {
                const double free = table.read(freePhase, shape, selection).sine;
                moving = free + tone.split * (moving - free);
            }
            const double weight = 0.5 * tone.gains[band];
            mid += weight * (anchor.sine + moving);
            side += weight * (anchor.sine - moving) * (band == 1 ? -1.0 : 1.0);
        };
        if (shape.index() == 0 && shape.blend() == 0)
            return {mid * level, mid * level};
        if (bands.low.active())
            add(bank.low, bands.low, 0);
        if (bands.mid.active())
            add(bank.mid, bands.mid, 1);
        if (bands.high.active())
            add(bank.high, bands.high, 2);
        side *= tone.width;
        return {(mid + side) * level, (mid - side) * level};
    }
};

} // namespace hx
