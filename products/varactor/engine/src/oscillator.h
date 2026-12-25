// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Varactor Complex Oscillator (West Coast Thru-Zero Linear FM, Hard Sync, Ring, Feedback Comb & Dual-Fold)
// plus JP-8000 Feedback Oscillator & Phase-Locked Sub Anchor.
#pragma once

#include "vr/params.h"

#include <hba/dsp/control.h>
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

inline double polyBlep(double t, double dt) noexcept HBA_NONBLOCKING {
    if (dt <= 1.0e-9)
        return 0.0;
    if (t < dt) {
        const double u = t / dt;
        return u + u - u * u - 1.0;
    }
    if (t > 1.0 - dt) {
        const double u = (t - 1.0) / dt;
        return u * u + u + u + 1.0;
    }
    return 0.0;
}

inline double cyclePart(double phase) noexcept HBA_NONBLOCKING { return phase - std::floor(phase); }

// What band-limiting adds to the sample `ago` samples after a step up of 1 (negative: before it).
inline double stepResidue(double ago) noexcept HBA_NONBLOCKING {
    const double m = std::max(0.0, 1.0 - std::abs(ago));
    return (ago < 0.0 ? 0.5 : -0.5) * m * m;
}

// Hard sync `ago` samples since (negative: still to come), which takes the wave from phase `from` to phase `to`.
struct Restart {
    double ago = 2.0;
    double from = 0.0;
    double to = 0.0;
};

// What band-limiting adds to a saw at `phase`, `offset` on from the wave's own. By a restart that is the saw's step
// there, and only those of its own wraps that the restart leaves it.
inline double sawEdge(double phase, double dt, double offset, const Restart* restart) noexcept HBA_NONBLOCKING {
    if (restart == nullptr)
        return -polyBlep(cyclePart(phase), dt);
    const double from = cyclePart(restart->from + offset), to = cyclePart(restart->to + offset);
    return 2.0 * ((to - from) * stepResidue(restart->ago) - stepResidue(restart->ago + from / dt) -
                  stepResidue(restart->ago - (1.0 - to) / dt));
}

// Band-limited carrier/modulator evaluation with symmetry warp (0..1).
inline double evalCoreWave(OscShape shape, double phase, double dt, double sym,
                           const Restart* restart = nullptr) noexcept HBA_NONBLOCKING {
    const double p = cyclePart(phase);
    // A wave without steps of its own has only the restart's.
    const auto smooth = [&](auto&& wave) noexcept HBA_NONBLOCKING {
        const double y = wave(p);
        return restart == nullptr
                   ? y
                   : y + (wave(cyclePart(restart->to)) - wave(cyclePart(restart->from))) * stepResidue(restart->ago);
    };
    const double s = std::clamp(sym, 0.06, 0.94);
    switch (shape) {
    case OscShape::sine: {
        // Phase-skewed sine: s = 0.5 is pure sine; off-center adds smooth warm 2nd harmonic belly.
        const double skew = (s - 0.5) * 1.15;
        return smooth([skew](double at) noexcept HBA_NONBLOCKING {
            return std::sin(kTwoPi * (at + skew * (0.5 / std::numbers::pi_v<double>)*std::sin(kTwoPi * at)));
        });
    }
    case OscShape::triangle: {
        // Variable-symmetry triangle (saw-down <-> symmetric triangle <-> saw-up).
        return smooth([s](double at) noexcept HBA_NONBLOCKING {
            return at < s ? -1.0 + 2.0 * (at / s) : 1.0 - 2.0 * ((at - s) / (1.0 - s));
        });
    }
    case OscShape::saw: {
        const double raw = 2.0 * p - 1.0 + sawEdge(p, dt, 0.0, restart);
        if (std::abs(s - 0.5) < 1.0e-3)
            return raw;
        const double p2 = p + s;
        const double p2w = p2 - std::floor(p2);
        const double saw2 = 2.0 * p2w - 1.0 + sawEdge(p2w, dt, s, restart);
        const double blend = std::abs(s - 0.5) * 1.4;
        return raw * (1.0 - 0.45 * blend) + saw2 * (0.45 * blend);
    }
    case OscShape::pulse: {
        double raw = (p < s) ? 1.0 : -1.0;
        raw -= sawEdge(p, dt, 0.0, restart);
        raw += sawEdge(p - s, dt, -s, restart);
        // Remove DC offset of asymmetric pulse width.
        const double dc = 2.0 * s - 1.0;
        return raw - dc;
    }
    case OscShape::feedback:
    case OscShape::count:
        break;
    }
    return std::sin(kTwoPi * p);
}

// JP-8000 inspired Feedback Oscillator: tuned fractional cubic-Hermite comb loop with soft saturation & DC block.
struct FeedbackOscLine {
    std::array<float, kFeedbackBufSize> buf{};
    int writePos = 0;
    double dampState = 0.0;
    double dcX = 0.0;
    double dcY = 0.0;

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
        const double dampCoef = 1.0 - std::exp(-kTwoPi * std::min(dampHz, safeFs * 0.42) / safeFs);
        dampState += dampCoef * (delayed - dampState);
        // Passive tanh saturation keeps loop strictly bounded even at 100% feedback.
        const double g = std::clamp(0.32 + 0.62 * fbAmt, 0.10, 0.94);
        const double pol = std::clamp((sym - 0.25) * 16.0, -1.0, 1.0);
        const double loopIn = std::tanh(driveSaw * 0.72 + pol * g * dampState * 1.18);
        buf[static_cast<std::size_t>(writePos)] = static_cast<float>(loopIn);
        writePos = (writePos + 1) & kFeedbackBufMask;
        // Sample-rate invariant 18 Hz DC blocker.
        const double dcR = std::exp(-kTwoPi * 18.0 / safeFs);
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
    double syncDelaySig = 0.0;
    bool syncDelayPrimed = false;
    double ringModLp = 0.0;
    FeedbackOscLine fbLine{};

    void reset(double initialPhase = 0.0) noexcept HBA_NONBLOCKING {
        carrierPhase = initialPhase - std::floor(initialPhase);
        modPhase = initialPhase - std::floor(initialPhase);
        prevFb1 = 0.0;
        prevFb2 = 0.0;
        prevMod = 0.0;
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
        double modPhaseEval = modPhase;
        if (xmod == XModMode::feedback) {
            modPhaseEval += fbSmooth * (0.35 * fmIndex + 0.25 * fbAmount);
        }
        const double modSig = std::sin(kTwoPi * (modPhaseEval - std::floor(modPhaseEval)));
        modPhase += dtM;
        bool modWrapped = false;
        if (modPhase >= 1.0) {
            modPhase -= std::floor(modPhase);
            modWrapped = true;
        }

        // Advance carrier according to XModMode.
        double dtCEff = dtC;
        double phaseOffset = 0.0;
        double crossBias = 0.0;

        bool syncReset = false;
        double syncFracAfter = 0.0;
        double syncPrePhase = 0.0;
        if (xmod == XModMode::tzFm) {
            // True Thru-Zero Linear FM: instantaneous frequency reverses cleanly through zero;
            // gentle anti-alias taper only when carrier+modulator approach Nyquist on top octaves.
            const double hiGuard = 1.0 / (1.0 + std::pow(std::max(0.0, (carrierHz + modHz) / (safeFs * 0.28)), 2.0));
            const double tzDepth = fmIndex * fmIndex * 6.2 * hiGuard;
            dtCEff = dtC * (1.0 + tzDepth * modSig);
            phaseOffset = fbSmooth * (0.28 * fbAmount);
        } else if (xmod == XModMode::sync) {
            // Hard Sync: carrier frequency swept up to +3 octaves and reset on modulator wrap with exact PolyBLEP.
            const double syncRatio = std::exp2(fmIndex * 3.0);
            dtCEff = std::clamp(dtC * syncRatio, 1.0e-6, 0.44);
            if (modWrapped && fmIndex > 0.005) {
                syncFracAfter = std::clamp(modPhase / std::max(dtM, 1.0e-7), 0.0, 1.0);
                syncPrePhase = carrierPhase + (1.0 - syncFracAfter) * dtCEff;
                syncPrePhase -= std::floor(syncPrePhase);
                const double overshoot = syncFracAfter * dtCEff;
                carrierPhase = overshoot - std::floor(overshoot);
                syncReset = true;
            }
            phaseOffset = fbSmooth * (0.22 * fbAmount);
        } else if (xmod == XModMode::feedback) {
            phaseOffset = modSig * (0.48 * fmIndex) + fbSmooth * (0.42 * fbAmount);
        } else if (xmod == XModMode::dualFold) {
            phaseOffset = fbSmooth * (0.22 * fbAmount);
            crossBias = modSig * fmIndex * 0.85;
        } else {
            // Ring mode
            phaseOffset = fbSmooth * (0.25 * fbAmount);
        }

        if (!syncReset)
            carrierPhase += dtCEff;
        carrierPhase -= std::floor(carrierPhase);

        const double evalP = carrierPhase + phaseOffset;
        const double evalPWrapped = evalP - std::floor(evalP);
        const double fbNow = std::sin(kTwoPi * evalPWrapped);
        double carrierSig = 0.0;
        const double clampedDt = std::min(std::abs(dtCEff), 0.42);
        if (shape == OscShape::feedback) {
            const double sawDrive = evalCoreWave(OscShape::saw, evalP, clampedDt, 0.5);
            carrierSig = fbLine.tick(sawDrive, carrierHz, safeFs, fbAmount, oscSym);
        } else {
            carrierSig = evalCoreWave(shape, evalP, clampedDt, oscSym);
            if (fbAmount > 0.01 && xmod != XModMode::feedback) {
                const double fbWave = std::sin(kTwoPi * (evalPWrapped + 0.18 * fbAmount * fbSmooth));
                carrierSig = carrierSig * (1.0 - 0.30 * fbAmount) + fbWave * (0.30 * fbAmount);
            }
        }

        // Hard sync is known only once it has happened, so the carrier plays a sample late and both sides are
        // corrected.
        if (xmod == XModMode::sync && shape != OscShape::feedback) {
            if (!syncDelayPrimed) {
                syncDelaySig = carrierSig;
                syncDelayPrimed = true;
            } else {
                double emitted = syncDelaySig;
                double nextCurr = carrierSig;
                if (syncReset) {
                    // Both samples beside the restart, as they are with it rather than with the cycle it cut short.
                    const double wet = fbAmount > 0.01 ? 1.0 - 0.30 * fbAmount : 1.0;
                    const double from = syncPrePhase + phaseOffset;
                    const double lastPhase = from - (1.0 - syncFracAfter) * dtCEff;
                    const Restart next{syncFracAfter - 1.0, from, phaseOffset}, now{syncFracAfter, from, phaseOffset};
                    emitted += wet * (evalCoreWave(shape, lastPhase, clampedDt, oscSym, &next) -
                                      evalCoreWave(shape, lastPhase, clampedDt, oscSym));
                    nextCurr += wet * (evalCoreWave(shape, evalP, clampedDt, oscSym, &now) -
                                       evalCoreWave(shape, evalP, clampedDt, oscSym));
                }
                syncDelaySig = nextCurr;
                carrierSig = emitted;
            }
        } else {
            syncDelayPrimed = false;
        }

        // Apply Ring or Dual-Fold modulation.
        double mainSig = carrierSig;
        if (xmod == XModMode::ring) {
            // Smooth balanced analog diode ring modulator with gentle 7 kHz modulator anti-alias warmth.
            const double ringLpG = 1.0 - std::exp(-kTwoPi * std::min(7200.0, safeFs * 0.35) / safeFs);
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
