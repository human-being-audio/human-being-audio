// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor Complex Oscillator (West Coast Thru-Zero Linear FM, Hard Sync, Ring, Feedback Comb & Dual-Fold)
// plus JP-8000 Feedback Oscillator & Phase-Locked Sub Anchor.
#pragma once

#include "vr/params.h"

#include <hba/dsp/control.h>
#include <hba/dsp/last_value.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace vr::dsp {

inline constexpr double kTwoPi = 2.0 * std::numbers::pi_v<double>;
inline constexpr int kFeedbackBufSize = 8192; // Float ring buffer: supports down to ~24 Hz at 4x@48k & 47 Hz at 4x@96k
inline constexpr int kFeedbackBufMask = kFeedbackBufSize - 1;

inline double cyclePart(double phase) noexcept HBA_NONBLOCKING { return phase - std::floor(phase); }

// What band-limiting adds to the sample `ago` samples after a step up of 1 (negative: before it).
inline double stepResidue(double ago) noexcept HBA_NONBLOCKING {
    const double m = std::max(0.0, 1.0 - std::abs(ago));
    return (ago < 0.0 ? 0.5 : -0.5) * m * m;
}

// How much of a second saw, `sym` of a cycle on, Symmetry blends into the saw.
inline double sawSecond(double sym) noexcept HBA_NONBLOCKING {
    const double off = std::abs(sym - 0.5);
    return off < 1.0e-3 ? 0.0 : 0.63 * off;
}

// The carrier/modulator wave at `phase` with symmetry warp (0..1), its steps as sharp as they are.
inline double coreWave(OscShape shape, double phase, double sym) noexcept HBA_NONBLOCKING {
    const double p = cyclePart(phase);
    const double s = std::clamp(sym, 0.06, 0.94);
    switch (shape) {
    case OscShape::sine: {
        // Phase-skewed sine: s = 0.5 is pure sine; off-center adds smooth warm 2nd harmonic belly.
        const double skew = (s - 0.5) * 1.15;
        return std::sin(kTwoPi * (p + skew * (0.5 / std::numbers::pi_v<double>)*std::sin(kTwoPi * p)));
    }
    case OscShape::triangle:
        // Variable-symmetry triangle (saw-down <-> symmetric triangle <-> saw-up).
        return p < s ? -1.0 + 2.0 * (p / s) : 1.0 - 2.0 * ((p - s) / (1.0 - s));
    case OscShape::saw: {
        const double raw = 2.0 * p - 1.0;
        const double second = sawSecond(s);
        return second == 0.0 ? raw : raw * (1.0 - second) + (2.0 * cyclePart(p + s) - 1.0) * second;
    }
    case OscShape::pulse:
        // Remove DC offset of asymmetric pulse width.
        return ((p < s) ? 1.0 : -1.0) - (2.0 * s - 1.0);
    case OscShape::feedback:
    case OscShape::count:
        break;
    }
    return std::sin(kTwoPi * p);
}

// Calls `step(height, at)` for each step the wave takes as its phase runs evenly from `from` to `to`, `at` of the way
// there. Running backwards through zero, it takes them the other way up.
template <typename Step>
void coreSteps(OscShape shape, double from, double to, double sym, const Step& step) noexcept HBA_NONBLOCKING {
    const auto edge = [&](double place, double height) noexcept HBA_NONBLOCKING {
        const double before = std::floor(from - place), after = std::floor(to - place);
        if (before == after)
            return;
        const double way = after > before ? 1.0 : -1.0;
        const int passes = static_cast<int>(std::min(std::abs(after - before), 8.0));
        const double first = (after > before ? before + 1.0 : before) + place;
        for (int i = 0; i < passes; ++i)
            step(way * height, std::clamp((first + way * i - from) / (to - from), 0.0, 1.0));
    };
    const double s = std::clamp(sym, 0.06, 0.94);
    if (shape == OscShape::saw) {
        const double second = sawSecond(s);
        edge(0.0, -2.0 * (1.0 - second));
        if (second != 0.0)
            edge(1.0 - s, -2.0 * second);
    } else if (shape == OscShape::pulse) {
        edge(0.0, 2.0);
        edge(s, -2.0);
    }
}

// JP-8000 inspired Feedback Oscillator: tuned fractional cubic-Hermite comb loop with soft saturation & DC block.
struct FeedbackOscLine {
    std::array<float, kFeedbackBufSize> buf{};
    int writePos = 0;
    double dampState = 0.0;
    double dcX = 0.0;
    double dcY = 0.0;
    hba::dsp::LastValue<2> dampRate{};
    hba::dsp::LastValue<> dcRate{};

    void reset() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < kFeedbackBufSize; ++i)
            buf[static_cast<std::size_t>(i)] = 0.0f;
        writePos = 0;
        dampState = 0.0;
        dcX = 0.0;
        dcY = 0.0;
    }

    double readCubic(double delaySamples) const noexcept HBA_NONBLOCKING {
        const double d = std::clamp(delaySamples, 2.0, static_cast<double>(kFeedbackBufSize - 4));
        const double readPos = static_cast<double>(writePos) - d;
        const int i0 = static_cast<int>(std::floor(readPos));
        const double frac = readPos - static_cast<double>(i0);
        const double xm1 = static_cast<double>(buf[static_cast<std::size_t>((i0 - 1) & kFeedbackBufMask)]);
        const double x0 = static_cast<double>(buf[static_cast<std::size_t>(i0 & kFeedbackBufMask)]);
        const double x1 = static_cast<double>(buf[static_cast<std::size_t>((i0 + 1) & kFeedbackBufMask)]);
        const double x2 = static_cast<double>(buf[static_cast<std::size_t>((i0 + 2) & kFeedbackBufMask)]);
        const double c0 = x0;
        const double c1 = 0.5 * (x1 - xm1);
        const double c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2;
        const double c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

    double tick(double driveSaw, double freqHz, double fs, double fbAmt, double sym) noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(fs, 8000.0);
        const double period =
            std::clamp(safeFs / std::max(freqHz, 20.0), 3.0, static_cast<double>(kFeedbackBufSize - 5));
        // Symmetry shifts comb resonance polarity smoothly & harmonic tap ratio.
        const double tapScale = 0.5 + 0.5 * std::clamp(sym, 0.05, 0.95);
        const double delayed = readCubic(period * tapScale);
        // Sample-rate & oversampling invariant 1-pole HF damping inside the feedback loop.
        const double dampHz = 1200.0 + 11500.0 * (1.0 - std::clamp(sym, 0.0, 1.0));
        const double dampCoef = dampRate(
            [](double hz, double rate) noexcept HBA_NONBLOCKING {
                return 1.0 - std::exp(-kTwoPi * std::min(hz, rate * 0.42) / rate);
            },
            dampHz, safeFs);
        dampState += dampCoef * (delayed - dampState);
        // Passive tanh saturation keeps loop strictly bounded even at 100% feedback.
        const double g = std::clamp(0.32 + 0.62 * fbAmt, 0.10, 0.94);
        const double pol = std::clamp((sym - 0.25) * 16.0, -1.0, 1.0);
        const double loopIn = std::tanh(driveSaw * 0.72 + pol * g * dampState * 1.18);
        buf[static_cast<std::size_t>(writePos)] = static_cast<float>(loopIn);
        writePos = (writePos + 1) & kFeedbackBufMask;
        // Sample-rate invariant 18 Hz DC blocker.
        const double dcR =
            dcRate([](double rate) noexcept HBA_NONBLOCKING { return std::exp(-kTwoPi * 18.0 / rate); }, safeFs);
        const double y = loopIn - dcX + dcR * dcY;
        dcX = loopIn;
        dcY = y;
        return y;
    }
};

struct ComplexOscLayer {
    double carrierPhase = 0.0;
    double modPhase = 0.0;
    double prevFb1 = 0.0;
    double prevFb2 = 0.0;
    double prevMod = 0.0;
    double lastEval = 0.0, lastOffset = 0.0; // where the wave was read, and how far feedback had moved that
    double syncDelaySig = 0.0;
    bool syncDelayPrimed = false;
    double ringModLp = 0.0;
    FeedbackOscLine fbLine{};
    hba::dsp::LastExp2 syncRatio{};
    hba::dsp::LastValue<> ringRate{};

    void reset(double initialPhase = 0.0) noexcept HBA_NONBLOCKING {
        carrierPhase = initialPhase - std::floor(initialPhase);
        modPhase = initialPhase - std::floor(initialPhase);
        prevFb1 = 0.0;
        prevFb2 = 0.0;
        prevMod = 0.0;
        lastEval = carrierPhase;
        lastOffset = 0.0;
        syncDelaySig = 0.0;
        syncDelayPrimed = false;
        ringModLp = 0.0;
        fbLine.reset();
    }

    struct TickResult {
        double mainSig = 0.0;
        double crossFoldBias = 0.0;
    };

    TickResult tick(double carrierHz, double modHz, double fs, OscShape shape, XModMode xmod, double oscSym,
                    double fmIndex, double fbAmount, double modLevel) noexcept HBA_NONBLOCKING {
        const double safeFs = std::max(fs, 8000.0);
        const double invFs = 1.0 / safeFs;
        const double dtC = std::clamp(carrierHz * invFs, 1.0e-6, 0.42);
        const double dtM = std::clamp(modHz * invFs, 1.0e-6, 0.42);
        // Smooth 2-sample averaged sinusoidal feedback prevents Nyquist limit-cycle chatter on discontinuous Saw/Pulse.
        const double fbSmooth = 0.5 * (prevFb1 + prevFb2);

        // Advance modulator oscillator (with optional cross-feedback from carrier in Feedback mode).
        const double modFbDepth = xmod == XModMode::feedback ? 0.35 * fmIndex + 0.25 * fbAmount : 0.0;
        const double modPhaseEval = modPhase + fbSmooth * modFbDepth;
        const double modSig = std::sin(kTwoPi * (modPhaseEval - std::floor(modPhaseEval)));
        modPhase += dtM;
        bool modWrapped = false;
        if (modPhase >= 1.0) {
            modPhase -= std::floor(modPhase);
            modWrapped = true;
        }

        // Advance carrier according to XModMode.
        double dtCEff = dtC;
        double crossBias = 0.0;

        bool syncReset = false;
        double fbDepth = 0.25 * fbAmount;
        double modDepth = 0.0;
        double tzDepth = 0.0;
        if (xmod == XModMode::tzFm) {
            // True Thru-Zero Linear FM: instantaneous frequency reverses cleanly through zero;
            // gentle anti-alias taper only when carrier+modulator approach Nyquist on top octaves.
            const double hiGuard = 1.0 / (1.0 + std::pow(std::max(0.0, (carrierHz + modHz) / (safeFs * 0.28)), 2.0));
            tzDepth = fmIndex * fmIndex * 6.2 * hiGuard;
            dtCEff = dtC * (1.0 + tzDepth * modSig);
            fbDepth = 0.28 * fbAmount;
        } else if (xmod == XModMode::sync) {
            // Hard Sync: carrier frequency swept up to +3 octaves and reset on modulator wrap.
            dtCEff = std::clamp(dtC * syncRatio(fmIndex * 3.0), 1.0e-6, 0.44);
            syncReset = modWrapped && fmIndex > 0.005;
            fbDepth = 0.22 * fbAmount;
        } else if (xmod == XModMode::feedback) {
            modDepth = 0.48 * fmIndex;
            fbDepth = 0.42 * fbAmount;
        } else if (xmod == XModMode::dualFold) {
            fbDepth = 0.22 * fbAmount;
            crossBias = modSig * fmIndex * 0.85;
        }
        const double phaseOffset = modSig * modDepth + fbSmooth * fbDepth;

        // Hard sync restarts the carrier `restartAt` of the way into this sample, where the wave is read at one phase
        // and then at another. The offset runs on through it.
        double restartAt = 1.0, restartFrom = 0.0, restartTo = 0.0;
        if (syncReset) {
            const double since = std::clamp(modPhase / std::max(dtM, 1.0e-7), 0.0, 1.0);
            restartAt = 1.0 - since;
            restartTo = lastOffset + restartAt * (phaseOffset - lastOffset);
            restartFrom = carrierPhase + restartAt * dtCEff + restartTo;
            carrierPhase = since * dtCEff;
        } else {
            carrierPhase += dtCEff;
        }
        const double cycles = std::floor(carrierPhase);
        carrierPhase -= cycles;

        const double evalP = carrierPhase + phaseOffset;
        const double evalPWrapped = evalP - std::floor(evalP);
        double fbNow = std::sin(kTwoPi * evalPWrapped);
        const OscShape played = shape == OscShape::feedback ? OscShape::saw : shape;
        const double playedSym = shape == OscShape::feedback ? 0.5 : oscSym;
        double carrierSig = coreWave(played, evalP, playedSym);
        const bool addsSine = fbAmount > 0.01 && xmod != XModMode::feedback && shape != OscShape::feedback;
        const double wet = addsSine ? 1.0 - 0.30 * fbAmount : 1.0;
        const auto sineAt = [&](double at) noexcept HBA_NONBLOCKING {
            return std::sin(kTwoPi * (at + 0.18 * fbAmount * fbSmooth));
        };
        if (addsSine)
            carrierSig = carrierSig * wet + sineAt(evalPWrapped) * (0.30 * fbAmount);

        // What a step `at` of the way from the last sample to this one adds to each, for both to be band-limited.
        double before = 0.0;
        const auto step = [&](double height, double at) noexcept HBA_NONBLOCKING {
            before += wet * height * stepResidue(-at);
            carrierSig += wet * height * stepResidue(1.0 - at);
        };
        if (syncReset) {
            coreSteps(played, lastEval, restartFrom, playedSym,
                      [&](double height, double at) noexcept HBA_NONBLOCKING { step(height, at * restartAt); });
            step(coreWave(played, restartTo, playedSym) - coreWave(played, restartFrom, playedSym), restartAt);
            coreSteps(played, restartTo, evalP + cycles, playedSym,
                      [&](double height, double at) noexcept HBA_NONBLOCKING {
                          step(height, restartAt + at * (1.0 - restartAt));
                      });
            if (addsSine)
                step((sineAt(restartTo) - sineAt(restartFrom)) * (0.30 * fbAmount) / wet, restartAt);
            // Feedback hears the restart too, and moves the samples after it by when it came, not by the sample.
            const double jump = std::sin(kTwoPi * restartTo) - std::sin(kTwoPi * restartFrom);
            prevFb1 += jump * stepResidue(-restartAt);
            fbNow += jump * stepResidue(1.0 - restartAt);
        } else {
            coreSteps(played, lastEval, evalP + cycles, playedSym, step);
        }
        lastEval = evalP;
        lastOffset = phaseOffset;

        // The last sample had its share of an ordinary step as it played, from where the next one would be read. Hard
        // sync is known only once it has happened, so with it the carrier plays a sample late.
        if (xmod == XModMode::sync) {
            if (!syncDelayPrimed) {
                syncDelaySig = carrierSig;
                syncDelayPrimed = true;
            } else {
                const double late = syncDelaySig + before;
                syncDelaySig = carrierSig;
                carrierSig = late;
            }
        } else {
            syncDelayPrimed = false;
            if (played == OscShape::saw || played == OscShape::pulse) {
                const double fbNext = 0.5 * (fbNow + prevFb1);
                double next = carrierPhase + dtCEff + fbNext * fbDepth;
                if (xmod == XModMode::tzFm)
                    next += dtC * tzDepth * (std::sin(kTwoPi * modPhase) - modSig);
                else if (xmod == XModMode::feedback)
                    next += modDepth * std::sin(kTwoPi * (modPhase + fbNext * modFbDepth));
                coreSteps(played, evalP, next, playedSym, [&](double height, double at) noexcept HBA_NONBLOCKING {
                    carrierSig += wet * height * stepResidue(-at);
                });
            }
        }
        if (shape == OscShape::feedback)
            carrierSig = fbLine.tick(carrierSig, carrierHz, safeFs, fbAmount, oscSym);

        // Apply Ring or Dual-Fold modulation.
        double mainSig = carrierSig;
        if (xmod == XModMode::ring) {
            // Smooth balanced analog diode ring modulator with gentle 7 kHz modulator anti-alias warmth.
            const double ringLpG = ringRate(
                [](double rate) noexcept HBA_NONBLOCKING {
                    return 1.0 - std::exp(-kTwoPi * std::min(7200.0, rate * 0.35) / rate);
                },
                safeFs);
            ringModLp += ringLpG * (modSig - ringModLp);
            const double diodeMod = ringModLp / (1.0 + 0.14 * std::abs(ringModLp));
            const double ringWet = carrierSig * diodeMod * 1.12;
            mainSig = carrierSig * (1.0 - fmIndex) + ringWet * fmIndex;
        } else if (xmod == XModMode::dualFold) {
            mainSig = carrierSig * (1.0 + 0.65 * fmIndex * modSig);
        }

        // Blend modulator directly into complex oscillator bus.
        mainSig = mainSig + modLevel * 0.65 * modSig;

        prevFb2 = prevFb1;
        prevFb1 = fbNow;
        prevMod = modSig;
        return {mainSig, crossBias};
    }
};

} // namespace vr::dsp
