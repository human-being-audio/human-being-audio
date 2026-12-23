// SPDX-License-Identifier: GPL-3.0-or-later
// Closed-loop Gauss-Legendre boundary-value ballistic phase integrator.
// Solves integral_0^T f(t) dt = N in Z in real time (zero-allocation, [[clang::nonblocking]])
// so accelerating/decelerating rhythmic trains cross the ~30 Hz temporal-fusion threshold
// into an exact MIDI fundamental and land on musical boundaries with sub-sample accuracy.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace hba::dsp {

enum class BallisticShape : std::uint8_t {
    accel = 0,
    rebound = 1,
    arc = 2,
    gravity = 3,
    stutter = 4,
};

struct BallisticParams {
    BallisticShape shape = BallisticShape::accel;
    double startHz = 11.6;
    double targetHz = 87.30705785825097; // MIDI F2
    double curve = 0.0;                  // [-1, +1]
    double apex = 0.72;                  // [0.15, 0.85]
};

struct BallisticStep {
    double instHz = 0.0;
    double phase = 0.0;
    double progress = 0.0;
    double fusion = 0.0;
    double triggerFrac = 0.0; // [0, 1) fractional sample position of crossing
    int targetHits = 0;
    bool triggered = false;
    bool finished = false;
};

namespace detail {

// 8-point Gauss-Legendre quadrature nodes and weights mapped to [0, 1].
inline constexpr std::array<double, 8> kGlNodes = {
    0.019855071751231884, 0.10166676129318663, 0.23723379504183550, 0.40828267875217509,
    0.59171732124782491,  0.76276620495816450, 0.89833323870681337, 0.98014492824876812,
};
inline constexpr std::array<double, 8> kGlWeights = {
    0.050614268145188130, 0.11119051722668723, 0.15685332293894364, 0.18134189168918099,
    0.18134189168918099,  0.15685332293894364, 0.11119051722668723, 0.050614268145188130,
};

inline double smoothstep01(double x) noexcept HBA_NONBLOCKING {
    const double t = std::clamp(x, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

inline double warpExponent(double curve) noexcept HBA_NONBLOCKING {
    // curve = -1 -> ~0.32 (early rise), 0 -> 1.0 (pure geometric), +1 -> ~3.15 (late whip-snap).
    return std::exp2(1.65 * std::clamp(curve, -1.0, 1.0));
}

inline double clampHz(double hz) noexcept HBA_NONBLOCKING { return std::clamp(hz, 0.5, 4000.0); }

} // namespace detail

// Smooth psychoacoustic temporal-fusion mapping across 18..62 Hz (centered near the 30 Hz lower limit of pitch).
inline double fusionAmountForHz(double instHz) noexcept HBA_NONBLOCKING {
    constexpr double kLowHz = 18.0;
    constexpr double kHighHz = 62.0;
    const double clamped = std::max(instHz, 1.0);
    return detail::smoothstep01(std::log2(clamped / kLowHz) / std::log2(kHighHz / kLowHz));
}

// Arc crest interval [uRiseEnd, uFallStart] centered on apex.
inline void arcCrestBounds(double apex, double& uRiseEnd, double& uFallStart) noexcept HBA_NONBLOCKING {
    const double c = std::clamp(apex, 0.22, 0.78);
    constexpr double kHalfCrest = 0.11;
    uRiseEnd = std::clamp(c - kHalfCrest, 0.12, 0.72);
    uFallStart = std::clamp(c + kHalfCrest, uRiseEnd + 0.08, 0.88);
}

// Pure instantaneous target frequency profile f(u) before boundary-value residual scaling.
inline double ballisticDesiredRate(double u, const BallisticParams& p) noexcept HBA_NONBLOCKING {
    const double f0 = detail::clampHz(p.startHz);
    const double f1 = detail::clampHz(p.targetHz);
    const double un = std::clamp(u, 0.0, 1.0);
    const double ap = std::clamp(p.apex, 0.15, 0.85);

    switch (p.shape) {
    case BallisticShape::accel: {
        if (un >= ap)
            return f1;
        const double s = std::clamp(un / ap, 0.0, 1.0);
        const double alpha = detail::warpExponent(p.curve);
        return f0 * std::pow(f1 / f0, std::pow(s, alpha));
    }
    case BallisticShape::rebound: {
        const double hold = std::clamp(1.0 - ap, 0.15, 0.85);
        if (un <= hold)
            return f1;
        const double s = std::clamp((un - hold) / std::max(1.0 - hold, 1.0e-6), 0.0, 1.0);
        const double alpha = detail::warpExponent(p.curve);
        return f1 * std::pow(f0 / f1, std::pow(s, alpha));
    }
    case BallisticShape::arc: {
        double uRiseEnd = 0.39;
        double uFallStart = 0.61;
        arcCrestBounds(ap, uRiseEnd, uFallStart);
        const double alpha = detail::warpExponent(p.curve);
        if (un < uRiseEnd) {
            const double s = std::clamp(un / uRiseEnd, 0.0, 1.0);
            return f0 * std::pow(f1 / f0, std::pow(s, alpha));
        }
        if (un <= uFallStart)
            return f1;
        const double s = std::clamp((un - uFallStart) / std::max(1.0 - uFallStart, 1.0e-6), 0.0, 1.0);
        return f1 * std::pow(f0 / f1, std::pow(s, alpha));
    }
    case BallisticShape::gravity: {
        // Bounded hyperbolic bouncing-ball profile: exact continuous restitution kinematics.
        // Positive curve: accelerating gravity drop into pitch; negative curve: anti-gravity rebound.
        const bool reverse = (p.curve < -0.02);
        const double gamma = 0.55 + 1.35 * std::abs(std::clamp(p.curve, -1.0, 1.0));
        if (!reverse) {
            if (un >= ap)
                return f1;
            const double s = std::clamp(un / ap, 0.0, 1.0);
            const double denom = 1.0 - (1.0 - f0 / f1) * std::pow(s, gamma);
            return detail::clampHz(f0 / std::max(denom, 1.0e-6));
        }
        const double hold = std::clamp(1.0 - ap, 0.15, 0.85);
        if (un <= hold)
            return f1;
        const double s = std::clamp(1.0 - (un - hold) / std::max(1.0 - hold, 1.0e-6), 0.0, 1.0);
        const double denom = 1.0 - (1.0 - f0 / f1) * std::pow(s, gamma);
        return detail::clampHz(f0 / std::max(denom, 1.0e-6));
    }
    case BallisticShape::stutter: {
        // Direct continuous rate steered by apex (position along f0 -> f1) and curve tilt.
        const double w = std::clamp(ap, 0.0, 1.0);
        const double alpha = detail::warpExponent(-p.curve * 0.65);
        return f0 * std::pow(f1 / f0, std::pow(w, alpha));
    }
    }
    return f1;
}

inline double integrateSegmentGl8(double uA, double uB, double durSec,
                                  const BallisticParams& p) noexcept HBA_NONBLOCKING {
    if (uB <= uA || durSec <= 0.0)
        return 0.0;
    const double f0 = detail::clampHz(p.startHz);
    const double f1 = detail::clampHz(p.targetHz);
    const double ap = std::clamp(p.apex, 0.15, 0.85);
    const double span = uB - uA;
    double sum = 0.0;
    switch (p.shape) {
    case BallisticShape::accel: {
        const double alpha = detail::warpExponent(p.curve);
        const double ratio = f1 / f0;
        const double invAp = 1.0 / ap;
        for (std::size_t i = 0; i < detail::kGlNodes.size(); ++i) {
            const double un = std::clamp(uA + span * detail::kGlNodes[i], 0.0, 1.0);
            const double r = un >= ap ? f1 : f0 * std::pow(ratio, std::pow(std::clamp(un * invAp, 0.0, 1.0), alpha));
            sum += detail::kGlWeights[i] * r;
        }
        return sum * span * durSec;
    }
    case BallisticShape::rebound: {
        const double hold = std::clamp(1.0 - ap, 0.15, 0.85);
        const double alpha = detail::warpExponent(p.curve);
        const double ratio = f0 / f1;
        const double invSpan = 1.0 / std::max(1.0 - hold, 1.0e-6);
        for (std::size_t i = 0; i < detail::kGlNodes.size(); ++i) {
            const double un = std::clamp(uA + span * detail::kGlNodes[i], 0.0, 1.0);
            const double r =
                un <= hold ? f1 : f1 * std::pow(ratio, std::pow(std::clamp((un - hold) * invSpan, 0.0, 1.0), alpha));
            sum += detail::kGlWeights[i] * r;
        }
        return sum * span * durSec;
    }
    case BallisticShape::arc: {
        double uRiseEnd = 0.39;
        double uFallStart = 0.61;
        arcCrestBounds(ap, uRiseEnd, uFallStart);
        const double alpha = detail::warpExponent(p.curve);
        const double riseRatio = f1 / f0;
        const double fallRatio = f0 / f1;
        const double invRise = 1.0 / uRiseEnd;
        const double invFall = 1.0 / std::max(1.0 - uFallStart, 1.0e-6);
        for (std::size_t i = 0; i < detail::kGlNodes.size(); ++i) {
            const double un = std::clamp(uA + span * detail::kGlNodes[i], 0.0, 1.0);
            double r = f1;
            if (un < uRiseEnd)
                r = f0 * std::pow(riseRatio, std::pow(std::clamp(un * invRise, 0.0, 1.0), alpha));
            else if (un > uFallStart)
                r = f1 * std::pow(fallRatio, std::pow(std::clamp((un - uFallStart) * invFall, 0.0, 1.0), alpha));
            sum += detail::kGlWeights[i] * r;
        }
        return sum * span * durSec;
    }
    case BallisticShape::gravity: {
        const bool reverse = (p.curve < -0.02);
        const double gamma = 0.55 + 1.35 * std::abs(std::clamp(p.curve, -1.0, 1.0));
        const double oneMinusRatio = 1.0 - f0 / f1;
        if (!reverse) {
            const double invAp = 1.0 / ap;
            for (std::size_t i = 0; i < detail::kGlNodes.size(); ++i) {
                const double un = std::clamp(uA + span * detail::kGlNodes[i], 0.0, 1.0);
                double r = f1;
                if (un < ap) {
                    const double s = std::clamp(un * invAp, 0.0, 1.0);
                    const double denom = 1.0 - oneMinusRatio * std::pow(s, gamma);
                    r = detail::clampHz(f0 / std::max(denom, 1.0e-6));
                }
                sum += detail::kGlWeights[i] * r;
            }
        } else {
            const double hold = std::clamp(1.0 - ap, 0.15, 0.85);
            const double invSpan = 1.0 / std::max(1.0 - hold, 1.0e-6);
            for (std::size_t i = 0; i < detail::kGlNodes.size(); ++i) {
                const double un = std::clamp(uA + span * detail::kGlNodes[i], 0.0, 1.0);
                double r = f1;
                if (un > hold) {
                    const double s = std::clamp(1.0 - (un - hold) * invSpan, 0.0, 1.0);
                    const double denom = 1.0 - oneMinusRatio * std::pow(s, gamma);
                    r = detail::clampHz(f0 / std::max(denom, 1.0e-6));
                }
                sum += detail::kGlWeights[i] * r;
            }
        }
        return sum * span * durSec;
    }
    case BallisticShape::stutter: {
        const double r = ballisticDesiredRate(uA, p);
        return r * span * durSec;
    }
    }
    return f1 * span * durSec;
}

// 8-point Gauss-Legendre integral of ballisticDesiredRate over [uA, uB], split at the trajectory's knees.
// Near exact for an unbent Accel, Rebound or Arc. A bent one, or any Gravity, can be out by about 1% between 2 and
// 880 Hz (1.7 hits in a second), which BallisticSolver's closed loop makes up.
inline double integrateBallisticRate(double uA, double uB, double durSec,
                                     const BallisticParams& p) noexcept HBA_NONBLOCKING {
    if (uB <= uA || durSec <= 0.0)
        return 0.0;
    const double ap = std::clamp(p.apex, 0.15, 0.85);
    double k1 = -1.0;
    double k2 = -1.0;
    if (p.shape == BallisticShape::accel || (p.shape == BallisticShape::gravity && p.curve >= -0.02)) {
        k1 = ap;
    } else if (p.shape == BallisticShape::rebound || (p.shape == BallisticShape::gravity && p.curve < -0.02)) {
        k1 = std::clamp(1.0 - ap, 0.15, 0.85);
    } else if (p.shape == BallisticShape::arc) {
        arcCrestBounds(ap, k1, k2);
    }
    double total = 0.0;
    double a = uA;
    if (k1 > a && k1 < uB) {
        total += integrateSegmentGl8(a, k1, durSec, p);
        a = k1;
    }
    if (k2 > a && k2 < uB) {
        total += integrateSegmentGl8(a, k2, durSec, p);
        a = k2;
    }
    total += integrateSegmentGl8(a, uB, durSec, p);
    return total;
}

// Closed-loop real-time BVP phase integrator.
class BallisticSolver {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sampleRate_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        alphaSmooth_ = 1.0 - std::exp(-1.0 / (0.012 * sampleRate_));
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        active_ = false;
        frame_ = 0;
        totalFrames_ = 1;
        phase_ = 0.0;
        lastInt_ = -1;
        targetHits_ = 0;
        crestTargetPhase_ = 0.0;
        reverseGravity_ = false;
        curveSmooth_ = 0.0;
        apexSmooth_ = 0.72;
        startHzSmooth_ = 11.6;
        targetHzSmooth_ = 87.307;
        stutterHzSmooth_ = 11.6;
        lastTargetCurve_ = -99.0;
        lastTargetApex_ = -99.0;
        lastTargetHz_ = -99.0;
        lastStartHz_ = -99.0;
        lastShape_ = BallisticShape::accel;
    }

    void launch(std::int64_t durationFrames, const BallisticParams& p) noexcept HBA_NONBLOCKING {
        totalFrames_ = std::max<std::int64_t>(durationFrames, 64);
        frame_ = 0;
        phase_ = 0.0;
        lastInt_ = -1;
        active_ = true;
        curveSmooth_ = std::clamp(p.curve, -1.0, 1.0);
        apexSmooth_ = std::clamp(p.apex, 0.15, 0.85);
        startHzSmooth_ = detail::clampHz(p.startHz);
        targetHzSmooth_ = detail::clampHz(p.targetHz);
        stutterHzSmooth_ = ballisticDesiredRate(0.0, p);
        lastShape_ = p.shape;
        reverseGravity_ = (p.shape == BallisticShape::gravity && curveSmooth_ < -0.02);
        solveTargets(p, true);
        lastTargetCurve_ = curveSmooth_;
        lastTargetApex_ = apexSmooth_;
        lastTargetHz_ = targetHzSmooth_;
        lastStartHz_ = startHzSmooth_;
    }

    void stop() noexcept HBA_NONBLOCKING { active_ = false; }
    bool active() const noexcept HBA_NONBLOCKING { return active_; }
    double phase() const noexcept HBA_NONBLOCKING { return phase_; }
    int targetHits() const noexcept HBA_NONBLOCKING { return targetHits_; }
    std::int64_t frame() const noexcept HBA_NONBLOCKING { return frame_; }
    std::int64_t totalFrames() const noexcept HBA_NONBLOCKING { return totalFrames_; }

    BallisticStep step(const BallisticParams& liveParams) noexcept HBA_NONBLOCKING {
        BallisticStep out{};
        if (!active_)
            return out;

        const double targetCurve = std::clamp(liveParams.curve, -1.0, 1.0);
        const double targetApex = std::clamp(liveParams.apex, 0.15, 0.85);
        const double targetStart = detail::clampHz(liveParams.startHz);
        const double targetPitch = detail::clampHz(liveParams.targetHz);

        curveSmooth_ += (targetCurve - curveSmooth_) * alphaSmooth_;
        apexSmooth_ += (targetApex - apexSmooth_) * alphaSmooth_;
        startHzSmooth_ += (targetStart - startHzSmooth_) * alphaSmooth_;
        targetHzSmooth_ += (targetPitch - targetHzSmooth_) * alphaSmooth_;

        BallisticParams eff = liveParams;
        const bool shapeChanged = (eff.shape != lastShape_);
        if (shapeChanged) {
            lastShape_ = eff.shape;
            reverseGravity_ = (eff.shape == BallisticShape::gravity && curveSmooth_ < -0.02);
        }
        eff.curve = curveSmooth_;
        // Keep gravity launch direction latched for the duration of a phrase so a live bend
        // never flips acceleration into deceleration mid-flight.
        if (eff.shape == BallisticShape::gravity) {
            const double mag = std::abs(curveSmooth_);
            eff.curve = reverseGravity_ ? -std::max(mag, 0.05) : std::max(mag, 0.0);
        }
        eff.apex = apexSmooth_;
        eff.startHz = startHzSmooth_;
        eff.targetHz = targetHzSmooth_;

        const double durSec = static_cast<double>(totalFrames_) / sampleRate_;
        const double u = static_cast<double>(frame_) / static_cast<double>(totalFrames_);
        double instHz = eff.targetHz;

        if (eff.shape == BallisticShape::stutter) {
            const double desired = ballisticDesiredRate(u, eff);
            stutterHzSmooth_ += (desired - stutterHzSmooth_) * alphaSmooth_;
            instHz = stutterHzSmooth_;
            targetHits_ = static_cast<int>(std::max<long long>(1, std::llround(instHz * durSec)));
        } else {
            const bool bendMoved =
                std::abs(targetCurve - lastTargetCurve_) > 0.025 || std::abs(targetApex - lastTargetApex_) > 0.02 ||
                std::abs(targetPitch - lastTargetHz_) > 0.15 || std::abs(targetStart - lastStartHz_) > 0.15;
            if (shapeChanged || bendMoved) {
                solveTargets(eff, false);
                lastTargetCurve_ = targetCurve;
                lastTargetApex_ = targetApex;
                lastTargetHz_ = targetPitch;
                lastStartHz_ = targetStart;
            }

            instHz = computeClosedLoopRate(u, durSec, eff);
        }

        const double dPhase = std::max(instHz, 0.1) / sampleRate_;
        const double prevPhase = phase_;
        const int curInt = static_cast<int>(std::floor(prevPhase + 1.0e-9));
        if (curInt > lastInt_) {
            lastInt_ = curInt;
            out.triggered = true;
            // Exact sub-sample position within this sample where integer phase was crossed.
            const double prevStep = std::max(lastDPhase_, 1.0e-9);
            const double over = prevPhase - static_cast<double>(curInt);
            out.triggerFrac = std::clamp(1.0 - over / prevStep, 0.0, 0.999999);
            if (frame_ == 0)
                out.triggerFrac = 0.0;
        }

        out.instHz = instHz;
        out.phase = prevPhase;
        out.progress = u;
        out.fusion = fusionAmountForHz(instHz);
        out.targetHits = targetHits_;

        phase_ = prevPhase + dPhase;
        lastDPhase_ = dPhase;
        ++frame_;

        if (eff.shape != BallisticShape::stutter && frame_ >= totalFrames_) {
            out.finished = true;
            active_ = false;
        }
        return out;
    }

  private:
    bool usesAccelHold(const BallisticParams& p) const noexcept HBA_NONBLOCKING {
        return p.shape == BallisticShape::accel || (p.shape == BallisticShape::gravity && !reverseGravity_);
    }

    bool usesReboundHold(const BallisticParams& p) const noexcept HBA_NONBLOCKING {
        return p.shape == BallisticShape::rebound || (p.shape == BallisticShape::gravity && reverseGravity_);
    }

    void solveTargets(const BallisticParams& p, bool fresh) noexcept HBA_NONBLOCKING {
        const double durSec = static_cast<double>(totalFrames_) / sampleRate_;
        const double uNow = static_cast<double>(frame_) / static_cast<double>(totalFrames_);
        const double ap = std::clamp(p.apex, 0.15, 0.85);

        if (usesAccelHold(p)) {
            const std::int64_t holdFrame = std::clamp<std::int64_t>(
                static_cast<std::int64_t>(std::llround(ap * static_cast<double>(totalFrames_))), 16, totalFrames_ - 16);
            const double uHold = static_cast<double>(holdFrame) / static_cast<double>(totalFrames_);
            const double iApex = p.targetHz * static_cast<double>(totalFrames_ - holdFrame) / sampleRate_;
            if (fresh || frame_ < holdFrame) {
                const double iRamp = integrateBallisticRate(uNow, uHold, durSec, p);
                const double projected = phase_ + iRamp + iApex;
                const int minN = static_cast<int>(std::floor(phase_ + iApex)) + 1;
                targetHits_ = std::max(minN, static_cast<int>(std::llround(projected)));
            }
        } else if (usesReboundHold(p)) {
            const double hold = std::clamp(1.0 - ap, 0.15, 0.85);
            const std::int64_t decelFrame = std::clamp<std::int64_t>(
                static_cast<std::int64_t>(std::llround(hold * static_cast<double>(totalFrames_))), 16,
                totalFrames_ - 16);
            const double uDecel = static_cast<double>(decelFrame) / static_cast<double>(totalFrames_);
            double remIntegral = 0.0;
            if (frame_ < decelFrame) {
                remIntegral = p.targetHz * static_cast<double>(decelFrame - frame_) / sampleRate_ +
                              integrateBallisticRate(uDecel, 1.0, durSec, p);
            } else {
                remIntegral = integrateBallisticRate(uNow, 1.0, durSec, p);
            }
            const int minN = static_cast<int>(std::floor(phase_)) + 1;
            targetHits_ = std::max(minN, static_cast<int>(std::llround(phase_ + remIntegral)));
        } else if (p.shape == BallisticShape::arc) {
            double uRiseEnd = 0.39;
            double uFallStart = 0.61;
            arcCrestBounds(ap, uRiseEnd, uFallStart);
            const std::int64_t riseEndFrame = std::clamp<std::int64_t>(
                static_cast<std::int64_t>(std::llround(uRiseEnd * static_cast<double>(totalFrames_))), 16,
                totalFrames_ - 32);
            const std::int64_t fallStartFrame = std::clamp<std::int64_t>(
                static_cast<std::int64_t>(std::llround(uFallStart * static_cast<double>(totalFrames_))),
                riseEndFrame + 16, totalFrames_ - 16);
            const double uR = static_cast<double>(riseEndFrame) / static_cast<double>(totalFrames_);
            const double uF = static_cast<double>(fallStartFrame) / static_cast<double>(totalFrames_);
            const double iCrest = p.targetHz * static_cast<double>(fallStartFrame - riseEndFrame) / sampleRate_;

            if (fresh || frame_ < riseEndFrame) {
                const double iRise = integrateBallisticRate(uNow, uR, durSec, p);
                const double iFall = integrateBallisticRate(uF, 1.0, durSec, p);
                crestTargetPhase_ = std::max(phase_ + 0.1, phase_ + iRise);
                const double totalProj = crestTargetPhase_ + iCrest + iFall;
                targetHits_ = std::max(static_cast<int>(std::floor(crestTargetPhase_ + iCrest)) + 1,
                                       static_cast<int>(std::llround(totalProj)));
            } else if (frame_ < fallStartFrame) {
                const double iRemCrest = p.targetHz * static_cast<double>(fallStartFrame - frame_) / sampleRate_;
                const double iFall = integrateBallisticRate(uF, 1.0, durSec, p);
                targetHits_ = std::max(static_cast<int>(std::floor(phase_ + iRemCrest)) + 1,
                                       static_cast<int>(std::llround(phase_ + iRemCrest + iFall)));
            } else {
                const double iFall = integrateBallisticRate(uNow, 1.0, durSec, p);
                targetHits_ =
                    std::max(static_cast<int>(std::floor(phase_)) + 1, static_cast<int>(std::llround(phase_ + iFall)));
            }
        }
    }

    double computeClosedLoopRate(double u, double durSec, const BallisticParams& p) noexcept HBA_NONBLOCKING {
        const double ap = std::clamp(p.apex, 0.15, 0.85);

        if (usesAccelHold(p)) {
            const std::int64_t holdFrame = std::clamp<std::int64_t>(
                static_cast<std::int64_t>(std::llround(ap * static_cast<double>(totalFrames_))), 16, totalFrames_ - 16);
            const double uHold = static_cast<double>(holdFrame) / static_cast<double>(totalFrames_);
            const double iApex = p.targetHz * static_cast<double>(totalFrames_ - holdFrame) / sampleRate_;
            if (frame_ < holdFrame) {
                if (static_cast<double>(targetHits_) - iApex <= phase_)
                    targetHits_ = static_cast<int>(std::floor(phase_ + iApex)) + 1;
                const double needRamp = (static_cast<double>(targetHits_) - iApex) - phase_;
                if (holdFrame - frame_ <= 12)
                    return needRamp * sampleRate_ / static_cast<double>(holdFrame - frame_);
                const double iRamp = integrateBallisticRate(u, uHold, durSec, p);
                const double scale = std::clamp(needRamp / std::max(iRamp, 1.0e-9), 0.15, 6.0);
                return ballisticDesiredRate(u, p) * scale;
            }
            const double remSec = static_cast<double>(totalFrames_ - frame_) / sampleRate_;
            const double remNeed = std::max(0.0, static_cast<double>(targetHits_) - phase_);
            return std::clamp(remNeed / std::max(remSec, 1.0 / sampleRate_), p.targetHz * 0.996, p.targetHz * 1.004);
        }

        if (usesReboundHold(p)) {
            const double hold = std::clamp(1.0 - ap, 0.15, 0.85);
            const std::int64_t decelFrame = std::clamp<std::int64_t>(
                static_cast<std::int64_t>(std::llround(hold * static_cast<double>(totalFrames_))), 16,
                totalFrames_ - 16);
            if (frame_ < decelFrame)
                return p.targetHz;
            if (static_cast<double>(targetHits_) <= phase_)
                targetHits_ = static_cast<int>(std::floor(phase_)) + 1;
            const double needRem = static_cast<double>(targetHits_) - phase_;
            if (totalFrames_ - frame_ <= 12)
                return needRem * sampleRate_ / static_cast<double>(totalFrames_ - frame_);
            const double iRem = integrateBallisticRate(u, 1.0, durSec, p);
            const double scale = std::clamp(needRem / std::max(iRem, 1.0e-9), 0.10, 6.0);
            return ballisticDesiredRate(u, p) * scale;
        }

        // Arc: rise -> exact MIDI crest -> boundary-locked rebound.
        double uRiseEnd = 0.39;
        double uFallStart = 0.61;
        arcCrestBounds(ap, uRiseEnd, uFallStart);
        const std::int64_t riseEndFrame = std::clamp<std::int64_t>(
            static_cast<std::int64_t>(std::llround(uRiseEnd * static_cast<double>(totalFrames_))), 16,
            totalFrames_ - 32);
        const std::int64_t fallStartFrame = std::clamp<std::int64_t>(
            static_cast<std::int64_t>(std::llround(uFallStart * static_cast<double>(totalFrames_))), riseEndFrame + 16,
            totalFrames_ - 16);
        const double uR = static_cast<double>(riseEndFrame) / static_cast<double>(totalFrames_);
        if (frame_ < riseEndFrame) {
            if (crestTargetPhase_ <= phase_)
                crestTargetPhase_ = phase_ + 0.1;
            const double needRise = crestTargetPhase_ - phase_;
            if (riseEndFrame - frame_ <= 12)
                return needRise * sampleRate_ / static_cast<double>(riseEndFrame - frame_);
            const double iRise = integrateBallisticRate(u, uR, durSec, p);
            const double scale = std::clamp(needRise / std::max(iRise, 1.0e-9), 0.15, 6.0);
            return ballisticDesiredRate(u, p) * scale;
        }
        if (frame_ < fallStartFrame)
            return p.targetHz;

        if (static_cast<double>(targetHits_) <= phase_)
            targetHits_ = static_cast<int>(std::floor(phase_)) + 1;
        const double needRem = static_cast<double>(targetHits_) - phase_;
        if (totalFrames_ - frame_ <= 12)
            return needRem * sampleRate_ / static_cast<double>(totalFrames_ - frame_);
        const double iRem = integrateBallisticRate(u, 1.0, durSec, p);
        const double scale = std::clamp(needRem / std::max(iRem, 1.0e-9), 0.10, 6.0);
        return ballisticDesiredRate(u, p) * scale;
    }

    double sampleRate_ = 48000.0;
    double alphaSmooth_ = 1.0 - std::exp(-1.0 / (0.012 * 48000.0));
    bool active_ = false;
    std::int64_t frame_ = 0;
    std::int64_t totalFrames_ = 1;
    double phase_ = 0.0;
    double lastDPhase_ = 1.0 / 48000.0;
    int lastInt_ = -1;
    int targetHits_ = 0;
    double crestTargetPhase_ = 0.0;
    bool reverseGravity_ = false;
    double curveSmooth_ = 0.0;
    double apexSmooth_ = 0.72;
    double startHzSmooth_ = 11.6;
    double targetHzSmooth_ = 87.307;
    double stutterHzSmooth_ = 11.6;
    double lastTargetCurve_ = -99.0;
    double lastTargetApex_ = -99.0;
    double lastTargetHz_ = -99.0;
    double lastStartHz_ = -99.0;
    BallisticShape lastShape_ = BallisticShape::accel;
};

// Compute an exact trajectory preview (rates & hit timestamps) using the same physics as BallisticSolver.
struct BallisticPreview {
    static constexpr int kPoints = 96;
    static constexpr int kMaxHits = 96;
    std::array<float, kPoints> hz{};
    std::array<float, kMaxHits> hitU{};
    int hitCount = 0;
    int totalHits = 0;
    float fusionCrossU = -1.0f;
};

inline BallisticPreview computeBallisticPreview(const BallisticParams& p, double durSec) noexcept HBA_NONBLOCKING {
    BallisticPreview out{};
    const double d = std::max(durSec, 0.05);
    const double rawTotal = integrateBallisticRate(0.0, 1.0, d, p);
    const int nTarget = std::max(1, static_cast<int>(std::llround(rawTotal)));
    out.totalHits = nTarget;
    const double scale =
        (p.shape == BallisticShape::stutter) ? 1.0 : (static_cast<double>(nTarget) / std::max(rawTotal, 1.0e-9));

    for (int i = 0; i < BallisticPreview::kPoints; ++i) {
        const double u = static_cast<double>(i) / static_cast<double>(BallisticPreview::kPoints - 1);
        const double rate = ballisticDesiredRate(u, p);
        out.hz[static_cast<std::size_t>(i)] = static_cast<float>(rate);
        if (out.fusionCrossU < 0.0f && i > 0) {
            const float prev = out.hz[static_cast<std::size_t>(i - 1)];
            const float cur = out.hz[static_cast<std::size_t>(i)];
            if ((prev < 30.0f && cur >= 30.0f) || (prev >= 30.0f && cur < 30.0f)) {
                const float frac = (30.0f - prev) / (cur - prev);
                out.fusionCrossU = (static_cast<float>(i - 1) + std::clamp(frac, 0.0f, 1.0f)) /
                                   static_cast<float>(BallisticPreview::kPoints - 1);
            }
        }
    }

    // Integrate hit positions across 384 steps for crisp visual pillars matching exact boundary hits.
    constexpr int kSteps = 384;
    const double dt = d / static_cast<double>(kSteps);
    double ph = 0.0;
    int lastInt = -1;
    for (int k = 0; k < kSteps; ++k) {
        const double u = static_cast<double>(k) / static_cast<double>(kSteps);
        const int curInt = static_cast<int>(std::floor(ph + 1.0e-9));
        if (curInt > lastInt && out.hitCount < BallisticPreview::kMaxHits) {
            lastInt = curInt;
            out.hitU[static_cast<std::size_t>(out.hitCount++)] = static_cast<float>(u);
        }
        ph += ballisticDesiredRate(u, p) * scale * dt;
    }
    return out;
}

} // namespace hba::dsp
