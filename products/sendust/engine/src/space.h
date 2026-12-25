// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Sendust's motor, loop pitch, reverse heads, smear and spring: each allocates in prepare() and is
// zero-allocation and nonblocking afterwards.
#pragma once

#include "rm/tape.h"
#include "tone_stage.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/random.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace rm::detail {

// A critically damped second-order motor on log time: a new echo time is reached without overshoot and the
// read head's speed, which is the echoes' pitch, never jumps. settleSec is the time to 90% of a step.
class MotorGlide {
  public:
    // 1 - (1 + wt) e^(-wt) = 0.9 at wt = 3.8897.
    static constexpr double kNinetyPercentWt = 3.889720169867429;

    void setSettle(double settleSec, double dt) noexcept HBA_NONBLOCKING {
        dt_ = dt;
        w_ = kNinetyPercentWt / std::max(settleSec, 1.0e-3);
        // Semi-implicit Euler stays critically damped while w dt is small; keep it there at any rate.
        w_ = std::min(w_, 0.25 / std::max(dt, 1.0e-9));
    }
    void snap(double ms) noexcept HBA_NONBLOCKING {
        y_ = std::log(std::max(ms, 1.0e-3));
        v_ = 0.0;
        ms_ = std::exp(y_);
    }
    void setTarget(double ms) noexcept HBA_NONBLOCKING { x_ = std::log(std::max(ms, 1.0e-3)); }
    double next() noexcept HBA_NONBLOCKING {
        v_ += (w_ * w_ * (x_ - y_) - 2.0 * w_ * v_) * dt_;
        y_ += v_ * dt_;
        ms_ = std::exp(y_);
        return ms_;
    }
    double ms() const noexcept HBA_NONBLOCKING { return ms_; }

  private:
    double dt_ = 1.0 / 48000.0;
    double w_ = 20.0;
    double x_ = 0.0, y_ = 0.0, v_ = 0.0;
    double ms_ = 1.0;
};

// Two overlapping sin^2 grains whose read point moves against the write point: the shared core of the loop's
// pitch shifter and the reverse heads. Each grain's window and offset follow its own phase.
struct GrainPair {
    double phase = 0.0;

    void advance(double step) noexcept HBA_NONBLOCKING {
        phase += step;
        phase -= std::floor(phase);
    }
    // sin^2(pi x) for x in [0, 1): zero where a grain jumps, and summing to 1 with the grain half a turn away.
    static double window(double x) noexcept HBA_NONBLOCKING {
        const double s = std::sin(hba::dsp::kPi * x);
        return s * s;
    }
    double second() const noexcept HBA_NONBLOCKING {
        const double p = phase + 0.5;
        return p - std::floor(p);
    }
};

// A delay-line pitch shifter: two grains of `grainMs` whose delay sweeps at (1 - ratio) samples per sample.
// Its mean delay is fixed, so the loop can read that much earlier and stay on the grid.
class GrainShifter {
  public:
    static constexpr double kGrainMs = 46.0;
    static constexpr double kMinDelaySamples = 3.0;

    void prepare(double sampleRate) {
        sr_ = sampleRate;
        grain_ = kGrainMs * 0.001 * sampleRate;
        ring_.prepare(static_cast<std::size_t>(std::ceil(grain_ * 2.0)) + 64u);
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        ring_.reset();
        grains_.phase = 0.0;
        rising_ = true;
    }
    double meanDelaySamples() const noexcept HBA_NONBLOCKING { return kMinDelaySamples + 0.5 * grain_; }

    double process(double x, double ratio) noexcept HBA_NONBLOCKING {
        ring_.push(x);
        const double slope = 1.0 - ratio; // delay change per sample
        // As the pitch turns through zero the grains run back the way they came, from the delays they are at.
        if ((slope >= 0.0) != rising_) {
            rising_ = slope >= 0.0;
            grains_.phase = grains_.phase > 0.0 ? 1.0 - grains_.phase : 0.0;
        }
        grains_.advance(std::abs(slope) / grain_);
        const auto delayAt = [&](double ph) { return kMinDelaySamples + grain_ * (rising_ ? ph : 1.0 - ph); };
        const double a = grains_.phase;
        const double b = grains_.second();
        return GrainPair::window(a) * ring_.read(delayAt(a)) + GrainPair::window(b) * ring_.read(delayAt(b));
    }

  private:
    double sr_ = 48000.0;
    double grain_ = 2208.0;
    HermiteDelayRing ring_{};
    GrainPair grains_{};
    bool rising_ = true;
};

// The reverse heads: a grain pair per head reads the tape backwards over that head's own echo time, so its
// mean delay is the head's time and each reversed chunk is one echo long.
struct ReverseHead {
    GrainPair grains{};

    // Returns the two grains' delays (samples) and windows for a head time of `windowSamples`.
    struct Taps {
        double delayA, delayB, gainA, gainB;
    };
    Taps advance(double windowSamples) noexcept HBA_NONBLOCKING {
        const double w = std::max(windowSamples, 64.0);
        grains.advance(1.0 / w);
        const double a = grains.phase;
        const double b = grains.second();
        return {2.0 * w * a, 2.0 * w * b, GrainPair::window(a), GrainPair::window(b)};
    }
};

// Smear: Schroeder allpasses in series (rm/tape.h's kSmearStage* and smearCoef). Smear stretches each stage from
// three samples toward its full length and raises its coefficient, so the stage stays an allpass at every setting:
// a repeat blurs further each pass without any frequency coming back louder. Crossfading the allpass against the
// direct sound instead would comb, +3 dB at the peaks, and in the loop those peaks would grow without end. A
// stage's delay between whole samples is a first-order Thiran allpass, so reading between samples loses nothing
// either; an interpolated read would, again on every pass round the stage. The length follows Smear slowly, so
// sweeping it bends the smeared repeats' pitch a little, like a hand on the reel.
class Diffuser {
  public:
    static constexpr std::size_t kStages = 6;
    static constexpr double kMinStageSamples = 3.0;

    void prepare(double sampleRate, const std::array<double, kStages>& delaysMs) {
        for (std::size_t s = 0; s < kStages; ++s) {
            full_[s] = std::max(kMinStageSamples, delaysMs[s] * 0.001 * sampleRate);
            lines_[s].prepare(static_cast<std::size_t>(std::ceil(full_[s])) + 8u);
        }
        lengthCoef_ = hba::dsp::onePoleCoef(0.12, 1.0 / sampleRate);
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        for (auto& line : lines_)
            line.reset();
        for (auto& x : thiran_)
            x = 0.0;
        length_ = 0.0;
    }
    // Jumps the stages' length to `amount`, as if it had been there all along.
    void settle(double amount) noexcept HBA_NONBLOCKING { length_ = std::clamp(amount, 0.0, 1.0); }
    // At Smear 0 each stage is a pure delay of three samples: the loop reads this much earlier to stay on time.
    static constexpr double baseDelaySamples() noexcept { return kMinStageSamples * static_cast<double>(kStages); }

    double process(double x, double amount) noexcept HBA_NONBLOCKING {
        length_ += lengthCoef_ * (std::clamp(amount, 0.0, 1.0) - length_);
        const double k = rm::smearCoef(length_);
        double y = x;
        for (std::size_t s = 0; s < kStages; ++s) {
            // m = whole + frac with frac in [0.5, 1.5), where the Thiran coefficient stays small and well damped.
            const double m = kMinStageSamples + length_ * (full_[s] - kMinStageSamples);
            const double whole = std::floor(m - 0.5);
            const double frac = m - whole;
            const double c = (1.0 - frac) / (1.0 + frac);
            const double delayed = c * lines_[s].read(whole) + lines_[s].read(whole + 1.0) - c * thiran_[s];
            thiran_[s] = delayed;
            const double v = y + k * delayed;
            lines_[s].push(v);
            y = delayed - k * v;
        }
        return y;
    }

  private:
    std::array<HermiteDelayRing, kStages> lines_{};
    std::array<double, kStages> full_{};
    std::array<double, kStages> thiran_{};
    double length_ = 0.0, lengthCoef_ = 0.001;
};

// White noise of one peak spreads its power up to half the sample rate, so what a filter keeps of it falls as the rate
// rises: this holds it where it is at 48 kHz.
inline double noiseRateGain(double sampleRate) noexcept HBA_NONBLOCKING { return std::sqrt(sampleRate / 48000.0); }

// A spring tank after Valimaki, Parker and Abel (2010): a delay for the wave's transit and a cascade of stretched
// allpasses whose group delay falls with frequency (the descending "drip" of a struck spring), in a loop whose
// gain sets the decay, between steep low-passes at the spring's cutoff. Inside the loop only a gentle damping
// darkens each pass, so Spring Decay holds in the mids and the highs die sooner, as a real spring's do. The two
// springs differ in length and trade a little energy through an orthogonal rotation, which leaves the decay be.
class SpringTank {
  public:
    static constexpr std::size_t kAllpasses = 36;
    static constexpr double kCutoffHz = 4300.0;
    static constexpr double kDampHz = 9000.0;
    static constexpr double kAllpassCoef = -0.6;
    static constexpr std::array<double, 2> kTransitMs{31.0, 37.0};
    static constexpr double kDcPole = 0.9995;

    void prepare(double sampleRate) {
        sr_ = sampleRate;
        k_ = static_cast<std::size_t>(std::max(1.0, std::round(sampleRate / (2.0 * kCutoffHz))));
        for (std::size_t c = 0; c < 2; ++c) {
            ch_[c].transitSamples = kTransitMs[c] * 0.001 * sampleRate;
            ch_[c].transit.prepare(static_cast<std::size_t>(std::ceil(ch_[c].transitSamples)) + 16u);
            for (auto& ap : ch_[c].allpass)
                ap.assign(k_ * 2u, 0.0);
        }
        lpCoef_ = std::exp(-hba::dsp::kTwoPi * kCutoffHz / sampleRate);
        dampCoef_ = std::exp(-hba::dsp::kTwoPi * kDampHz / sampleRate);
        hpCoef_ = std::exp(-hba::dsp::kTwoPi * 140.0 / sampleRate);
        burstCoef_ = std::exp(-1.0 / (0.014 * sampleRate));
        noiseGain_ = noiseRateGain(sampleRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& c : ch_) {
            c.transit.reset();
            for (auto& ap : c.allpass)
                for (auto& x : ap)
                    x = 0.0;
            c.apPos = 0;
            c.lp1 = c.lp2 = c.lp3 = c.damp = 0.0;
            c.hpIn = c.hpOut = 0.0;
            c.dc = c.dcIn = 0.0;
            c.state = 0.0;
        }
        burst_ = 0.0;
        rng_ = hba::dsp::XorShift32{kSeed}; // a bounce after a reset knocks the same crash every time
    }

    // The loop's time at kDecayHz: the transit plus the cascade's group delay there. Lower notes circulate
    // slower (that is the dispersion), so they ring a little longer than Spring Decay and higher ones shorter.
    static constexpr double kDecayHz = 700.0;
    double loopSeconds(std::size_t channel) const noexcept HBA_NONBLOCKING {
        // A stretched first-order allpass delays by K (1 - a^2) / (1 + 2 a cos(w K) + a^2) samples.
        const double a = kAllpassCoef;
        const double wk = hba::dsp::kTwoPi * kDecayHz / sr_ * static_cast<double>(k_);
        const double stage = static_cast<double>(k_) * (1.0 - a * a) / (1.0 + 2.0 * a * std::cos(wk) + a * a);
        return kTransitMs[std::min<std::size_t>(channel, 1)] * 0.001 + static_cast<double>(kAllpasses) * stage / sr_;
    }

    void setDecay(double t60Seconds) noexcept HBA_NONBLOCKING {
        const double t60 = std::max(t60Seconds, 0.05);
        // The damping and DC blocker inside the loop lose a little at kDecayHz each pass: the gain makes it up.
        const double w = hba::dsp::kTwoPi * kDecayHz / sr_;
        const double damp = (1.0 - dampCoef_) / std::hypot(1.0 - dampCoef_ * std::cos(w), dampCoef_ * std::sin(w));
        const double dc =
            std::hypot(1.0 - std::cos(w), std::sin(w)) / std::hypot(1.0 - kDcPole * std::cos(w), kDcPole * std::sin(w));
        for (std::size_t c = 0; c < 2; ++c)
            gain_[c] = std::min(0.9995, std::pow(10.0, -3.0 * loopSeconds(c) / t60) / (damp * dc));
        // Keep the tank's steady level the same at every decay: its power gain is 1 / (1 - g^2).
        const double g = 0.5 * (gain_[0] + gain_[1]);
        norm_ = std::sqrt(std::max(1.0 - g * g, 1.0e-4));
    }

    void kick(double level) noexcept HBA_NONBLOCKING { burst_ = std::max(burst_, level); }

    void process(double inL, double inR, double& outL, double& outR) noexcept HBA_NONBLOCKING {
        const double noiseL = burst_ > 1.0e-5 ? rng_.nextBipolar() * burst_ * noiseGain_ : 0.0;
        const double noiseR = burst_ > 1.0e-5 ? rng_.nextBipolar() * burst_ * noiseGain_ : 0.0;
        burst_ *= burstCoef_;
        // Rotate the two springs' returns into each other's inputs (orthogonal: decay unchanged).
        constexpr double c = 0.94, s = 0.3411744421; // c^2 + s^2 = 1
        const double fbL = c * ch_[0].state + s * ch_[1].state;
        const double fbR = c * ch_[1].state - s * ch_[0].state;
        outL = output(ch_[0], run(ch_[0], condition(ch_[0], inL + noiseL) + gain_[0] * fbL)) * norm_;
        outR = output(ch_[1], run(ch_[1], condition(ch_[1], inR + noiseR) + gain_[1] * fbR)) * norm_;
    }

  private:
    struct Channel {
        HermiteDelayRing transit{};
        double transitSamples = 1488.0;
        std::array<std::vector<double>, kAllpasses> allpass{};
        std::size_t apPos = 0;
        double lp1 = 0.0, lp2 = 0.0, lp3 = 0.0, damp = 0.0;
        double hpIn = 0.0, hpOut = 0.0;
        double dc = 0.0, dcIn = 0.0;
        double state = 0.0;
    };

    // What reaches the spring: no lows below 140 Hz, nothing much above its cutoff (12 dB per octave).
    double condition(Channel& c, double x) noexcept HBA_NONBLOCKING {
        c.hpOut = hpCoef_ * (c.hpOut + x - c.hpIn);
        c.hpIn = x;
        c.lp1 += (1.0 - lpCoef_) * (c.hpOut - c.lp1);
        c.lp2 += (1.0 - lpCoef_) * (c.lp1 - c.lp2);
        return c.lp2;
    }
    double output(Channel& c, double x) noexcept HBA_NONBLOCKING {
        c.lp3 += (1.0 - lpCoef_) * (x - c.lp3);
        return c.lp3;
    }

    double run(Channel& c, double x) noexcept HBA_NONBLOCKING {
        c.transit.push(x);
        double y = c.transit.read(c.transitSamples);
        // Stretched allpass (a + z^-K) / (1 + a z^-K), y[n] = a x[n] + x[n-K] - a y[n-K]: each stage keeps its
        // last K inputs in [0, K) and outputs in [K, 2K), all stages at the same position.
        const std::size_t pos = c.apPos;
        for (auto& ap : c.allpass) {
            const double xK = ap[pos];
            const double yK = ap[k_ + pos];
            const double out = kAllpassCoef * y + xK - kAllpassCoef * yK;
            ap[pos] = y;
            ap[k_ + pos] = out;
            y = out;
        }
        c.apPos = pos + 1u == k_ ? 0u : pos + 1u;
        c.damp += (1.0 - dampCoef_) * (y - c.damp);
        // A DC blocker keeps the loop from drifting.
        c.dc = c.damp - c.dcIn + kDcPole * c.dc;
        c.dcIn = c.damp;
        c.state = c.dc;
        return c.state;
    }

    double sr_ = 48000.0;
    std::size_t k_ = 6;
    std::array<Channel, 2> ch_{};
    std::array<double, 2> gain_{0.85, 0.85};
    double norm_ = 0.5;
    double lpCoef_ = 0.5, dampCoef_ = 0.3, hpCoef_ = 0.98, burstCoef_ = 0.998, noiseGain_ = 1.0;
    double burst_ = 0.0;
    static constexpr std::uint32_t kSeed = 0x5350524eu;
    hba::dsp::XorShift32 rng_{kSeed};
};

} // namespace rm::detail
