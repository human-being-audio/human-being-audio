// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/Fracture.h"

#include <hba/dsp/biquad.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace livecut::engine {

struct PrintParameters {
    float samplerMix = 0, samplerClock = 24000, grainMix = 0;
    LIVECUT_EXACT_EQUALITY(PrintParameters)
};

// The finished cuts, including their joins, feed both effects. The source recording is never changed.
class PrintEffects {
  public:
    void prepare(double sampleRate) {
        rate = sampleRate;
        slew = static_cast<float>(1.0 / (.003 * rate));
        grain.prepare(rate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        grain.reset();
        age = 0;
        grainLevel = samplerLevel = 0;
        clock = 0;
    }

    void setParameters(const PrintParameters& value) noexcept HBA_NONBLOCKING { target = value; }

    bool process(float& left, float& right, const FractureParameters& texture, std::uint32_t seed, std::int64_t bar,
                 double beat, double step, double beatsPerBar) noexcept HBA_NONBLOCKING {
        if (target.grainMix <= 0 && target.samplerMix <= 0 && grainLevel <= 0 && samplerLevel <= 0)
            return true;
        grainLevel += std::clamp(target.grainMix - grainLevel, -slew, slew);
        samplerLevel += std::clamp(target.samplerMix - samplerLevel, -slew, slew);
        if (grainLevel <= 0)
            age = 0;
        else if (!scatter(left, right, texture, seed, bar, beat, step, beatsPerBar))
            return false;
        if (samplerLevel <= 0)
            clock = 0;
        else
            convert(left, right);
        return true;
    }

  private:
    // Keep the grain figure on the musical grid even when the incoming edits are triplets or a single long roll.
    bool scatter(float& left, float& right, const FractureParameters& texture, std::uint32_t seed, std::int64_t bar,
                 double beat, double step, double beatsPerBar) noexcept HBA_NONBLOCKING {
        const auto near = std::max(0., beat + .5 * step);
        const auto quarter = std::floor(near);
        if (age == 0 || bar != grainBar || quarter != grainBeat) {
            grainBar = bar;
            grainBeat = quarter;
            const CutIdentity id{seed, bar, quarter, 0, 0, 1};
            const auto speed = 2.0 * std::clamp(texture.activity, 0.f, 1.f);
            const auto base = static_cast<int>(speed);
            divisions = 1 << (base + (fractureDraw(id, 0x464143544956ULL) < speed - base ? 1 : 0));
            age = 0;
        }
        const int part = static_cast<int>((near - quarter) * divisions);
        if (age == 0 || part != grainPart) {
            age = 0;
            grainPart = part;
            auto p = texture;
            p.procedure = FractureProcedure::grainCut;
            grain.setParameters(p);
            FractureCutContext context;
            context.identity = {seed,
                                bar,
                                quarter,
                                static_cast<double>(part) / divisions,
                                static_cast<std::size_t>(part),
                                static_cast<std::size_t>(divisions)};
            grain.startCut(context);
        }
        float l = 0, r = 0;
        if (!grain.playGrains({left, right}, age++, l, r))
            return false;
        // Return to the unaltered edit before discarding this set of voices.
        const double end = std::min(beatsPerBar, quarter + static_cast<double>(part + 1) / divisions);
        const float amount = grainLevel * static_cast<float>(std::clamp(((end - beat) / step - 1) * slew, 0., 1.));
        left += amount * (l - left);
        right += amount * (r - right);
        return true;
    }

    static double rounded(float sample) noexcept HBA_NONBLOCKING {
        return std::round(std::clamp(static_cast<double>(sample), -1., 1.) * 2048.) / 2048.;
    }

    void convert(float& left, float& right) noexcept HBA_NONBLOCKING {
        const auto wanted = static_cast<double>(target.samplerClock);
        if (std::abs(clock - wanted) > 0) {
            if (clock <= 0) {
                phase = rate;
                smoothL.reset();
                smoothR.reset();
                clock = wanted;
            } else {
                const double increment = 40000.0 / (.01 * rate);
                clock += std::clamp(wanted - clock, -increment, increment);
            }
            lowpass = hba::dsp::BiquadCoefs::lowpass(std::min(.30 * clock, .45 * rate), .62, rate);
        }
        // One clock for the pair. Above the host rate all ticks see the same input sample.
        if (phase >= rate) {
            phase -= rate;
            heldL = rounded(left);
            heldR = rounded(right);
        }
        phase += std::min(rate, clock);
        left += samplerLevel * (static_cast<float>(smoothL.process(lowpass, heldL)) - left);
        right += samplerLevel * (static_cast<float>(smoothR.process(lowpass, heldR)) - right);
    }

    PrintParameters target;
    double rate = 48000;
    float slew = 0, grainLevel = 0, samplerLevel = 0;
    FractureReader grain;
    std::int64_t grainBar = 0;
    double grainBeat = 0;
    int divisions = 1, grainPart = 0, age = 0;
    double clock = 0, phase = 0, heldL = 0, heldR = 0;
    hba::dsp::BiquadCoefs lowpass;
    hba::dsp::BiquadState smoothL, smoothR;
};

} // namespace livecut::engine
