// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cd/engine.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/loop_math.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/stn.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transient_split.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace cd {

namespace {

constexpr double kPi = hba::dsp::kPi;
constexpr double kTwoPi = hba::dsp::kTwoPi;
constexpr int kMaxBlockScratch = 1024;

inline double midiToHz(double midi) noexcept HBA_NONBLOCKING { return 440.0 * std::exp2((midi - 69.0) / 12.0); }

inline double wrapPi(double rad) noexcept HBA_NONBLOCKING {
    while (rad > kPi)
        rad -= kTwoPi;
    while (rad < -kPi)
        rad += kTwoPi;
    return rad;
}

inline double smoothstep01(double edge0, double edge1, double x) noexcept HBA_NONBLOCKING {
    const double span = edge1 - edge0;
    if (std::abs(span) < 1.0e-12)
        return x >= edge1 ? 1.0 : 0.0;
    const double t = std::clamp((x - edge0) / span, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// Smooth unit-vector step on S^1 with antipodal symmetry breaking (never deadlocks at 180 deg,
// never clicks across +-180 deg branch cut, preserves unit magnitude).
inline void stepUnitPhasor(double& curRe, double& curIm, double tgtRe, double tgtIm,
                           double alpha) noexcept HBA_NONBLOCKING {
    const double dot = curRe * tgtRe + curIm * tgtIm;
    double dRe = tgtRe - curRe;
    double dIm = tgtIm - curIm;
    // Break antipodal symmetry cleanly around the circle when nearly 180 deg opposite.
    if (dot < -0.95) {
        const double perpRe = -curIm;
        const double perpIm = curRe;
        dRe += 0.25 * perpRe;
        dIm += 0.25 * perpIm;
    }
    curRe += alpha * dRe;
    curIm += alpha * dIm;
    const double len = std::hypot(curRe, curIm);
    if (len > 1.0e-6) {
        curRe /= len;
        curIm /= len;
    } else {
        curRe = tgtRe;
        curIm = tgtIm;
    }
}

// 4+4 Bilinear Elliptic Hilbert Allpass Branch (20..400 Hz, < 0.11 deg error at 44.1..192 kHz)
// Exact unity magnitude |H(e^jw)| == 1.000000 at every frequency.
struct HilbertAp4 {
    static constexpr std::size_t kSections = 4;
    std::array<double, kSections> a{};
    std::array<double, kSections> s{};

    void prepare(const std::array<double, kSections>& polesHz, double sr) noexcept HBA_NONBLOCKING {
        const double safeSr = std::max(sr, 8000.0);
        for (std::size_t i = 0; i < kSections; ++i) {
            const double fp = std::min(polesHz[i], 0.45 * safeSr);
            const double g = std::tan(kPi * fp / safeSr);
            a[i] = (1.0 - g) / (1.0 + g);
        }
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : s)
            x = 0.0;
    }

    double process(double x) noexcept HBA_NONBLOCKING {
        double v = x;
        for (std::size_t i = 0; i < kSections; ++i) {
            const double ai = a[i];
            const double y = -ai * v + s[i];
            s[i] = v + ai * y;
            v = y;
        }
        return v;
    }
};

// How far a signal turns from one sample to the next, averaged by power. It holds in silence.
struct TurnMeter {
    double alpha = 0.001;
    double lastI = 0.0, lastQ = 0.0, turned = 0.0, power = 0.0;

    void reset() noexcept HBA_NONBLOCKING { lastI = lastQ = turned = power = 0.0; }
    void process(double i, double q) noexcept HBA_NONBLOCKING {
        const double now = i * i + q * q;
        if (now > 1.0e-9) {
            turned += alpha * ((lastI * q - lastQ * i) - turned);
            power += alpha * (now - power);
        }
        lastI = i;
        lastQ = q;
    }
    bool heard() const noexcept HBA_NONBLOCKING { return power > 0.0; }
    double radians() const noexcept HBA_NONBLOCKING { return turned / power; }
};

// The master filter's output as weights on its input, its band and its low, the band's before the filter's own k, so a
// change of mode fades across one running filter.
constexpr hba::dsp::SvfMix filterOutputs(FilterMode mode) noexcept HBA_NONBLOCKING {
    switch (mode) {
    case FilterMode::lowpass:
        break;
    case FilterMode::bandpass:
        return hba::dsp::SvfMix::bandpass(1.0);
    case FilterMode::highpass:
        return hba::dsp::SvfMix::highpass(1.0);
    case FilterMode::notch:
        return hba::dsp::SvfMix::notch(1.0);
    }
    return hba::dsp::SvfMix::lowpass();
}

// One step of a fade that arrives, so what it settles on is exactly its target.
double fadeStep(double value, double target, double coef) noexcept HBA_NONBLOCKING {
    const double next = value + coef * (target - value);
    return std::abs(target - next) < 1.0e-5 ? target : next;
}

hba::dsp::SvfMix fadeStep(const hba::dsp::SvfMix& value, const hba::dsp::SvfMix& target,
                          double coef) noexcept HBA_NONBLOCKING {
    return {fadeStep(value.m0, target.m0, coef), fadeStep(value.m1, target.m1, coef),
            fadeStep(value.m2, target.m2, coef)};
}

// 0-Degree Adaptive Kick-Sub Phase-Lock Servo
// Uses zero-ripple 4+4 Bilinear Elliptic Hilbert quadrature correlation:
//   - Correlates band-limited Main Sub against RAW PDC-aligned Key (delKeyMono), so LR4's own
//     crossover lag is AUTOMATICALLY measured and compensated to true 0.0 deg against the DAW Kick!
//   - Uses keySubMono strictly for scalar sub-band coherence energy & Sub Ducking
//   - Computes normalized per-channel L+R self-phase psi of H_I with ZERO 2*omega ripple & zero
//     anti-phase stereo collapse
//   - Smooths both held phase error and applied rotation on S^1 with antipodal symmetry breaking
//     (zero 180 deg deadlock, zero +-180 deg branch-cut click for partial subLock, zero engagement dip)
//   - Turns ahead by what its own smoothing trails a Key at another pitch, then by the average it still misses
//   - Smooth 4 ms Mono Sub Shield crossfade
class SubPhaseServo {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sr_ = std::max(sampleRate, 8000.0);
        const double dt = 1.0 / sr_;
        blendAlpha_ = hba::dsp::onePoleCoef(0.004, dt);
        psiAlpha_ = hba::dsp::onePoleCoef(0.012, dt);
        slewAlpha_ = hba::dsp::onePoleCoef(0.014, dt);
        dAtk_ = hba::dsp::onePoleCoef(0.0025, dt);
        mApIL_.prepare(law::kHilbertPolesI, sr_);
        mApQL_.prepare(law::kHilbertPolesQ, sr_);
        mApIR_.prepare(law::kHilbertPolesI, sr_);
        mApQR_.prepare(law::kHilbertPolesQ, sr_);
        kRawApI_.prepare(law::kHilbertPolesI, sr_);
        kRawApQ_.prepare(law::kHilbertPolesQ, sr_);
        kSubApI_.prepare(law::kHilbertPolesI, sr_);
        kSubApQ_.prepare(law::kHilbertPolesQ, sr_);
        m2ApIL_.prepare(law::kHilbertPolesI, sr_);
        m2ApQL_.prepare(law::kHilbertPolesI, sr_);
        m2ApIR_.prepare(law::kHilbertPolesI, sr_);
        m2ApQR_.prepare(law::kHilbertPolesI, sr_);
        yApI_.prepare(law::kHilbertPolesI, sr_);
        yApQ_.prepare(law::kHilbertPolesQ, sr_);
        trialApI_.prepare(law::kHilbertPolesI, sr_);
        trialApQ_.prepare(law::kHilbertPolesQ, sr_);
        keyTurn_.alpha = hba::dsp::onePoleCoef(kTurnSeconds, dt);
        bassTurn_.alpha = hba::dsp::onePoleCoef(kTurnSeconds, dt);
        missAlpha_ = hba::dsp::onePoleCoef(3.0, dt);
        fixedTrail_ = 1.0 / slewAlpha_ + kFilterTrailSeconds * sr_;
        reset();
    }

    void reset(bool initSubShield = true, bool initPolarityInvert = false) noexcept HBA_NONBLOCKING {
        mApIL_.reset();
        mApQL_.reset();
        mApIR_.reset();
        mApQR_.reset();
        kRawApI_.reset();
        kRawApQ_.reset();
        kSubApI_.reset();
        kSubApQ_.reset();
        m2ApIL_.reset();
        m2ApQL_.reset();
        m2ApIR_.reset();
        m2ApQR_.reset();
        yApI_.reset();
        yApQ_.reset();
        trialApI_.reset();
        trialApQ_.reset();
        keyTurn_.reset();
        bassTurn_.reset();

        trialRotRe_ = 1.0;
        trialRotIm_ = 0.0;
        leadRad_ = 0.0;
        missRe_ = 0.0;
        missIm_ = 0.0;
        unsteady_ = startupDiscount_ = 1.0;
        earlyRe_ = earlyIm_ = learnedAge_ = 0.0;
        rRe_ = 0.0;
        rIm_ = 0.0;
        eM_ = 0.0;
        eK_ = 0.0;
        pRe_ = 1.0;
        pIm_ = 0.0;
        fbRe_ = 0.0;
        fbIm_ = 0.0;
        holdErrRe_ = 1.0;
        holdErrIm_ = 0.0;
        appRotRe_ = 1.0;
        appRotIm_ = 0.0;
        smRotBlend_ = 0.0;
        smPolarity_ = initPolarityInvert ? -1.0 : 1.0;
        smShield_ = initSubShield ? 1.0 : 0.0;
        subDuckEnv_ = 0.0;

        signalsPresent_ = false;
        coherence_ = 0.0f;
        duckDb_ = 0.0f;
    }

    void processSample(double& subL, double& subR, double keyRawMono, double keySubMono, double subLock01,
                       double manualPhaseDeg, bool invertPolarity, double corrAlpha, double phaseConf01,
                       double subDuck01, double dRel, bool subShieldOn, double subGainLin) noexcept HBA_NONBLOCKING {
        // Smooth 4 ms Mono Sub Shield crossfade (zero mid-audio click or filter reset!).
        smShield_ += blendAlpha_ * ((subShieldOn ? 1.0 : 0.0) - smShield_);
        if (smShield_ > 1.0e-5) {
            const double mono = 0.5 * (subL + subR);
            subL += smShield_ * (mono - subL);
            subR += smShield_ * (mono - subR);
        }

        // Run 4+4 Bilinear Elliptic Hilbert on Main Sub L/R, RAW PDC-aligned Key, and Key Sub.
        const double mIL = mApIL_.process(subL);
        const double mQL = mApQL_.process(subL);
        const double mIR = mApIR_.process(subR);
        const double mQR = mApQR_.process(subR);
        const double mI = 0.5 * (mIL + mIR);
        const double mQ = 0.5 * (mQL + mQR);

        // Raw Key analytic signal carries ZERO LR4 crossover phase lag!
        // Frequency orthogonality against LR4-bandlimited Main Sub isolates sub correlation automatically.
        const double kRawI = kRawApI_.process(keyRawMono);
        const double kRawQ = kRawApQ_.process(keyRawMono);
        // Key Sub analytic signal provides clean band-limited sub power for coherence denominator.
        const double kSubI = kSubApI_.process(keySubMono);
        const double kSubQ = kSubApQ_.process(keySubMono);

        // Normalized per-channel L+R self-phase reference of H_I:
        //   - Zero 2*omega ripple
        //   - Immune to anti-phase stereo sub (L == -R)
        //   - Power-normalized so soft/loud pitch transitions track cleanly
        const double m2IL = m2ApIL_.process(mIL);
        const double m2QL = m2ApQL_.process(mQL);
        const double m2IR = m2ApIR_.process(mIR);
        const double m2QR = m2ApQR_.process(mQR);

        const double pInstRe = 0.5 * ((m2IL * mIL + m2QL * mQL) + (m2IR * mIR + m2QR * mQR));
        const double pInstIm = 0.5 * ((m2IL * mQL - m2QL * mIL) + (m2IR * mQR - m2QR * mIR));
        const double pPow = 0.5 * ((mIL * mIL + mQL * mQL) + (mIR * mIR + mQR * mQR));

        if (pPow > 1.0e-9) {
            const double invP = 1.0 / (pPow + 1.0e-12);
            pRe_ += psiAlpha_ * (pInstRe * invP - pRe_);
            pIm_ += psiAlpha_ * (pInstIm * invP - pIm_);
        }

        // Cross-correlate Main Sub against RAW PDC-aligned Key!
        rRe_ += corrAlpha * ((mI * kRawI + mQ * kRawQ) - rRe_);
        rIm_ += corrAlpha * ((mI * kRawQ - mQ * kRawI) - rIm_);
        eM_ += corrAlpha * ((mI * mI + mQ * mQ) - eM_);
        eK_ += corrAlpha * ((kSubI * kSubI + kSubQ * kSubQ) - eK_);

        const double rMag = std::hypot(rRe_, rIm_);
        const double denom = std::sqrt(std::max(eM_, 0.0) * std::max(eK_, 0.0)) + 1.0e-10;
        const double coh = std::clamp(rMag / denom, 0.0, 1.0);
        const bool signalsPresent = (eM_ > 1.0e-8 && eK_ > 1.0e-8);
        signalsPresent_ = signalsPresent;

        // Smooth coherence gate: update held lock unit phasor with antipodal symmetry breaking;
        // hold stably between kick hits so sub phase never drifts during gaps.
        const double confLo = std::clamp(phaseConf01, 0.0, 0.92);
        const double confHi = std::min(1.0, confLo + 0.18);
        const double gate = signalsPresent ? smoothstep01(confLo, confHi, coh) : 0.0;

        if (gate > 1.0e-4 && rMag > 1.0e-12) {
            const double uRe = rRe_ / rMag;
            const double uIm = rIm_ / rMag;
            const double holdAlpha = std::min(1.0, corrAlpha * (kHoldSpeed * gate));
            stepUnitPhasor(holdErrRe_, holdErrIm_, uRe, uIm, holdAlpha);
        }

        const double heldErrRad = std::atan2(holdErrIm_, holdErrRe_);
        const double lockAmt = std::clamp(subLock01, 0.0, 1.0);
        const double manualRad = manualPhaseDeg * (kPi / 180.0);

        // While the Key's pitch is not the bass's, their phase keeps moving, and the correlation, the hold and the slew
        // trail it by their time constants. A hit is over before all of that builds up, so the servo leads by most of
        // it. The lead holds with the phase between hits, and stops growing where the hold could not follow anyway.
        keyTurn_.process(kSubI, kSubQ);
        bassTurn_.process(mI, mQ);
        if (gate > 1.0e-4 && keyTurn_.heard() && bassTurn_.heard()) {
            const double follows = kHoldSpeed * corrAlpha;
            const double gap = std::clamp(keyTurn_.radians() - bassTurn_.radians(), -follows, follows);
            const double trail = (1.0 + 1.0 / kHoldSpeed) / corrAlpha + fixedTrail_;
            leadRad_ += slewAlpha_ * gate * (kLead * trail * gap - leadRad_);
        }
        const double trialLagRad = heldErrRad + leadRad_;
        stepUnitPhasor(trialRotRe_, trialRotIm_, std::cos(trialLagRad), std::sin(trialLagRad), slewAlpha_);
        // A tiny first reading has a full angle. Discount the part heard while the servo settles, then fade
        // back to the undisturbed estimate over the third quarter of the three-second learning time.
        if (gate > 0.0 && startupDiscount_ > 0.0)
            startupDiscount_ = 1.0 - smoothstep01(0.5, 0.75, learnedAge_);
        const double learnedRad =
            std::atan2(missIm_ - startupDiscount_ * earlyIm_, missRe_ - startupDiscount_ * earlyRe_);

        // Compute target lag phasor and slew the applied rotation phasor smoothly on S^1!
        // Eliminates both +-180 deg branch-cut clicks for 0 < subLock < 1 and engagement nulls!
        const double targetLagRad = lockAmt * wrapPi(trialLagRad + learnedRad) - manualRad;
        const double tgtRe = std::cos(targetLagRad);
        const double tgtIm = std::sin(targetLagRad);
        stepUnitPhasor(appRotRe_, appRotIm_, tgtRe, tgtIm, slewAlpha_);

        const bool wantRot = (lockAmt > 1.0e-4 || std::abs(manualPhaseDeg) > 1.0e-3 || std::abs(appRotIm_) > 1.0e-3 ||
                              appRotRe_ < 0.999);
        smRotBlend_ += blendAlpha_ * ((wantRot ? 1.0 : 0.0) - smRotBlend_);

        const double targetPol = invertPolarity ? -1.0 : 1.0;
        smPolarity_ += blendAlpha_ * (targetPol - smPolarity_);

        // Combine exact H_I self-phase phasor (pUnit) with smoothed applied rotation (appRot)
        // via complex multiply: exp(j*(psi + appLag)) = (pRe + j*pIm) * (appRe + j*appIm) — zero atan2/cos/sin!
        const double pLen = std::hypot(pRe_, pIm_);
        const double pURe = pLen > 1.0e-6 ? (pRe_ / pLen) : 1.0;
        const double pUIm = pLen > 1.0e-6 ? (pIm_ / pLen) : 0.0;
        const double cPhi = pURe * appRotRe_ - pUIm * appRotIm_;
        const double sPhi = pURe * appRotIm_ + pUIm * appRotRe_;

        // What a full lock would still miss without the learned part, on a bass of its own that is never heard, so
        // learning cannot chase itself. It counts what the Coherence gate trusts: a phase that spins through a hit
        // would swing the average while the hit plays.
        const double cTrial = pURe * trialRotRe_ - pUIm * trialRotIm_;
        const double sTrial = pURe * trialRotIm_ + pUIm * trialRotRe_;
        const double trial = cTrial * mI - sTrial * mQ;
        const double trialI = trialApI_.process(trial);
        const double trialQ = trialApQ_.process(trial);
        const double errorRe = trialI * kRawI + trialQ * kRawQ;
        const double errorIm = trialI * kRawQ - trialQ * kRawI;
        if (learnedAge_ < 0.75 && (gate > 0.0 || learnedAge_ > 0.0)) {
            learnedAge_ += missAlpha_;
            unsteady_ -= corrAlpha * gate * unsteady_;
            earlyRe_ += missAlpha_ * gate * (unsteady_ * errorRe - earlyRe_);
            earlyIm_ += missAlpha_ * gate * (unsteady_ * errorIm - earlyIm_);
        }
        missRe_ += missAlpha_ * gate * (errorRe - missRe_);
        missIm_ += missAlpha_ * gate * (errorIm - missIm_);

        if (smRotBlend_ > 1.0e-5) {
            const double rotL = cPhi * mIL - sPhi * mQL;
            const double rotR = cPhi * mIR - sPhi * mQR;
            subL += smRotBlend_ * (rotL - subL);
            subR += smRotBlend_ * (rotR - subR);
        }

        subL *= smPolarity_;
        subR *= smPolarity_;

        // Honest post-servo residual phase error measured directly against RAW PDC-aligned Key!
        const double yMono = 0.5 * (subL + subR);
        const double yI = yApI_.process(yMono);
        const double yQ = yApQ_.process(yMono);
        fbRe_ += corrAlpha * ((yI * kRawI + yQ * kRawQ) - fbRe_);
        fbIm_ += corrAlpha * ((yI * kRawQ - yQ * kRawI) - fbIm_);

        // Time-domain Sub Ducking triggered strictly by band-limited Key Sub envelope.
        const double kSubAbs = std::abs(keySubMono);
        subDuckEnv_ += (kSubAbs > subDuckEnv_ ? dAtk_ : dRel) * (kSubAbs - subDuckEnv_);
        const double dNorm = std::clamp(subDuckEnv_ * 4.2, 0.0, 1.0);
        const double duckDb = 24.0 * std::clamp(subDuck01, 0.0, 1.0) * dNorm;
        const double totalSubGain = duckDb > 1.0e-5 ? subGainLin * hba::dsp::dbToGain(-duckDb) : subGainLin;

        subL *= totalSubGain;
        subR *= totalSubGain;

        coherence_ = static_cast<float>(signalsPresent ? coh : 0.0);
        duckDb_ = static_cast<float>(duckDb);
    }

    float rawErrDeg() const noexcept HBA_NONBLOCKING { return errorDeg(rRe_, rIm_); }
    float lockedErrDeg() const noexcept HBA_NONBLOCKING { return errorDeg(fbRe_, fbIm_); }
    float coherence() const noexcept HBA_NONBLOCKING { return coherence_; }
    float duckDb() const noexcept HBA_NONBLOCKING { return duckDb_; }

  private:
    float errorDeg(double re, double im) const noexcept HBA_NONBLOCKING {
        return signalsPresent_ ? static_cast<float>(wrapPi(std::atan2(im, re)) * (180.0 / kPi)) : 0.0f;
    }

    static constexpr double kHoldSpeed = 1.5; // the hold's rate over the correlation's
    // One speed for both pitches, so a Key that plays the bass's own line shows no difference between them.
    static constexpr double kTurnSeconds = 0.030;
    static constexpr double kLead = 0.8;                  // the share of the trail that builds up in a hit
    static constexpr double kFilterTrailSeconds = 0.0097; // the split's and the Hilbert pair's, measured

    double sr_ = 48000.0;
    double blendAlpha_ = 0.005;
    double psiAlpha_ = 0.0017;
    double slewAlpha_ = 0.0015;
    double dAtk_ = 0.008;
    HilbertAp4 mApIL_{}, mApQL_{}, mApIR_{}, mApQR_{};
    HilbertAp4 kRawApI_{}, kRawApQ_{};
    HilbertAp4 kSubApI_{}, kSubApQ_{};
    HilbertAp4 m2ApIL_{}, m2ApQL_{}, m2ApIR_{}, m2ApQR_{};
    HilbertAp4 yApI_{}, yApQ_{};
    HilbertAp4 trialApI_{}, trialApQ_{};
    TurnMeter keyTurn_{}, bassTurn_{};
    double fixedTrail_ = 0.0;
    double missAlpha_ = 0.0;
    double trialRotRe_ = 1.0, trialRotIm_ = 0.0;
    double leadRad_ = 0.0;
    double missRe_ = 0.0, missIm_ = 0.0;
    double unsteady_ = 1.0, startupDiscount_ = 1.0, earlyRe_ = 0.0, earlyIm_ = 0.0, learnedAge_ = 0.0;

    double rRe_ = 0.0, rIm_ = 0.0;
    double eM_ = 0.0, eK_ = 0.0;
    double pRe_ = 1.0, pIm_ = 0.0;
    double fbRe_ = 0.0, fbIm_ = 0.0;
    double holdErrRe_ = 1.0, holdErrIm_ = 0.0;
    double appRotRe_ = 1.0, appRotIm_ = 0.0;
    double smRotBlend_ = 0.0;
    double smPolarity_ = 1.0;
    double smShield_ = 1.0;
    double subDuckEnv_ = 0.0;

    bool signalsPresent_ = false;
    float coherence_ = 0.0f;
    float duckDb_ = 0.0f;
};

// 24-Band Bark Acoustic Force-Field STFT Processor (4x Hann^2 COLA)
// Exact latency == fftSize samples.
// Unity reconstruction < -115 dB when force == 0 && parting == 0 && STN trims == 0 dB.
struct ForceFieldFrameParams {
    double force = 0.0;
    double parting = 0.0;
    double partWidth = 1.0;
    double sensitivityDb = 0.0;
    double attackMs = 4.0;
    double releaseMs = 110.0;
    double spread = 0.35;
    double focusLowHz = 110.0;
    double focusHighHz = 14000.0;
    double keyTiltDb = 0.0;
    PartMode partMode = PartMode::centerOut;
    double partFreqHz = 240.0;
    double partSlope = 0.50;
    double magnetHarm = 0.0;
    double magnetGlue = 0.0;
    double duckFloorDb = -18.0;
    double attractCeilDb = 6.0;
    double stereoLink = 0.75;
    double stnFocus = 0.58;
    double sineWeight = 1.0;
    double transWeight = 0.25;
    double noiseWeight = 0.85;
    double sineGainLin = 1.0;
    double transGainLin = 1.0;
    double noiseGainLin = 1.0;
};

class ForceFieldStft {
  public:
    static constexpr int kMaxN = kMaxStftSize;
    static constexpr int kMaxBins = kMaxN / 2 + 1;
    static constexpr int kHistFrames = 9;

    void prepare(int fftSize, double sampleRate) noexcept HBA_NONBLOCKING {
        sr_ = std::max(sampleRate, 8000.0);
        fft_.prepare(fftSize);
        size_ = fft_.size();
        hop_ = size_ / 4;
        numBins_ = fft_.numBins();
        main_.prepare(size_);
        key_.prepare(size_);
        hzPerBin_ = sr_ / static_cast<double>(size_);
        // Parseval normalization: Hann window energy = 0.375 * N -> exact RMS invariant to FFT size!
        parsevalScale_ = std::sqrt(2.0) / (static_cast<double>(size_) * std::sqrt(0.375));
        fftRefScale_ = static_cast<double>(size_) * 0.25;

        const double invN = 1.0 / static_cast<double>(size_);
        for (int i = 0; i < size_; ++i) {
            const float w = static_cast<float>(0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(i) * invN)));
            anaWin_[static_cast<std::size_t>(i)] = w;
            synWin_[static_cast<std::size_t>(i)] = w * (2.0f / 3.0f);
        }

        // Disjoint Bark bin ranges (half-open [f0, f1) -> zero boundary double-counting!).
        int prevEnd = 0;
        for (int b = 0; b < kBarkCount; ++b) {
            const auto bu = static_cast<std::size_t>(b);
            const double f0 = law::kBarkEdgesHz[bu];
            const double f1 = law::kBarkEdgesHz[bu + 1];
            int k0 = std::clamp(static_cast<int>(std::floor(f0 / hzPerBin_ + 0.5)), 1, numBins_ - 2);
            int k1 = std::clamp(static_cast<int>(std::floor(f1 / hzPerBin_ + 0.5)) - 1, k0, numBins_ - 2);
            if (b > 0 && k0 <= prevEnd && prevEnd + 1 <= k1)
                k0 = prevEnd + 1;
            barkStart_[bu] = k0;
            barkEnd_[bu] = k1;
            prevEnd = std::max(prevEnd, k1);
        }

        for (int k = 0; k < numBins_; ++k) {
            const auto ku = static_cast<std::size_t>(k);
            const double hz = static_cast<double>(k) * hzPerBin_;
            binHz_[ku] = hz;
            if (hz <= law::kBarkCentersHz[0]) {
                binBarkLo_[ku] = 0;
                binBarkHi_[ku] = 0;
                binBarkFrac_[ku] = 0.0f;
            } else if (hz >= law::kBarkCentersHz[kBarkCount - 1]) {
                binBarkLo_[ku] = kBarkCount - 1;
                binBarkHi_[ku] = kBarkCount - 1;
                binBarkFrac_[ku] = 0.0f;
            } else {
                int lo = 0;
                while (lo + 1 < kBarkCount && law::kBarkCentersHz[static_cast<std::size_t>(lo + 1)] < hz)
                    ++lo;
                const int hi = std::min(lo + 1, kBarkCount - 1);
                const double fLo = law::kBarkCentersHz[static_cast<std::size_t>(lo)];
                const double fHi = law::kBarkCentersHz[static_cast<std::size_t>(hi)];
                const double t = (hz - fLo) / std::max(fHi - fLo, 1.0e-6);
                binBarkLo_[ku] = static_cast<std::uint8_t>(lo);
                binBarkHi_[ku] = static_cast<std::uint8_t>(hi);
                binBarkFrac_[ku] = static_cast<float>(std::clamp(t, 0.0, 1.0));
            }
            binBarkNorm_[ku] = (static_cast<double>(binBarkLo_[ku]) + static_cast<double>(binBarkFrac_[ku])) /
                               static_cast<double>(kBarkCount - 1);
        }

        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        const auto clear = [](auto& line, int count) noexcept HBA_NONBLOCKING {
            for (int i = 0; i < count; ++i)
                line[static_cast<std::size_t>(i)] = 0.0f;
        };
        main_.reset();
        key_.reset();
        clear(outL_, size_);
        clear(outR_, size_);
        for (auto& frame : magHist_)
            clear(frame, numBins_);
        for (auto& x : kEnvL_)
            x = 0.0;
        for (auto& x : kEnvR_)
            x = 0.0;
        for (auto& x : barkMain_)
            x = 0.0f;
        for (auto& x : barkKey_)
            x = 0.0f;
        for (auto& x : barkGainDb_)
            x = 0.0f;
        for (auto& x : barkPart_)
            x = 0.0f;
        for (auto& x : barkColl_)
            x = 0.0f;
        histIdx_ = 0;
        keyEnv_ = 0.0f;
        collisionPeak_ = 0.0f;
        centroid_ = 0.0f;
        flux_ = 0.0f;
    }

    int fftSize() const noexcept HBA_NONBLOCKING { return size_; }

    void processSample(float mL, float mR, float kL, float kR, const ForceFieldFrameParams& fp, float& yL,
                       float& yR) noexcept HBA_NONBLOCKING {
        const auto p = static_cast<std::size_t>(main_.position());
        yL = outL_[p];
        yR = outR_[p];
        outL_[p] = 0.0f;
        outR_[p] = 0.0f;

        key_.push(fft_, anaWin_.data(), kL, kR);
        if (main_.push(fft_, anaWin_.data(), mL, mR))
            processHop(fp);
    }

    const std::array<float, kBarkCount>& barkMain() const noexcept HBA_NONBLOCKING { return barkMain_; }
    const std::array<float, kBarkCount>& barkKey() const noexcept HBA_NONBLOCKING { return barkKey_; }
    const std::array<float, kBarkCount>& barkGainDb() const noexcept HBA_NONBLOCKING { return barkGainDb_; }
    const std::array<float, kBarkCount>& barkPart() const noexcept HBA_NONBLOCKING { return barkPart_; }
    const std::array<float, kBarkCount>& barkCollision() const noexcept HBA_NONBLOCKING { return barkColl_; }
    float keyEnv() const noexcept HBA_NONBLOCKING { return keyEnv_; }
    float collisionPeak() const noexcept HBA_NONBLOCKING { return collisionPeak_; }
    float centroid() const noexcept HBA_NONBLOCKING { return centroid_; }
    float flux() const noexcept HBA_NONBLOCKING { return flux_; }

  private:
    void processHop(const ForceFieldFrameParams& fp) noexcept HBA_NONBLOCKING {
        main_.spectrum(fft_, anaWin_.data(), reML_.data(), imML_.data(), reMR_.data(), imMR_.data());
        key_.spectrum(fft_, anaWin_.data(), reKL_.data(), imKL_.data(), reKR_.data(), imKR_.data());

        // Store Main magnitude frame into 9-frame STN ring + compute centroid/flux + single-pass keySumSq.
        auto& curMag = magHist_[static_cast<std::size_t>(histIdx_)];
        const auto& prevMag = magHist_[static_cast<std::size_t>((histIdx_ + kHistFrames - 1) % kHistFrames)];
        for (int k = 0; k < numBins_; ++k) {
            const auto ku = static_cast<std::size_t>(k);
            const float m2L = reML_[ku] * reML_[ku] + imML_[ku] * imML_[ku];
            const float m2R = reMR_[ku] * reMR_[ku] + imMR_[ku] * imMR_[ku];
            curMag[ku] = std::sqrt(0.5f * (m2L + m2R));
        }
        // Each sum is a chain in which every bin waits for the last. Worked out before it, a strip's terms are
        // vectorised, and the four chains run side by side.
        double magSum = 0.0;
        double weightedHz = 0.0;
        double fluxSum = 0.0;
        double keyPowTotal = 0.0;
        for (int first = 1; first < numBins_ - 1; first += kStrip) {
            const auto count = static_cast<std::size_t>(std::min(kStrip, numBins_ - 1 - first));
            const float* mag = curMag.data() + first;
            const float* prev = prevMag.data() + first;
            const double* hz = binHz_.data() + first;
            const float* kLRe = reKL_.data() + first;
            const float* kLIm = imKL_.data() + first;
            const float* kRRe = reKR_.data() + first;
            const float* kRIm = imKR_.data() + first;
            Strip fluxTerm, keyTerm;
            for (std::size_t j = 0; j < count; ++j) {
                const float diff = mag[j] - prev[j];
                fluxTerm[j] = static_cast<double>(diff > 0.0f ? diff : 0.0f);
            }
            for (std::size_t j = 0; j < count; ++j)
                keyTerm[j] = 0.5 * (static_cast<double>(kLRe[j]) * kLRe[j] + static_cast<double>(kLIm[j]) * kLIm[j] +
                                    static_cast<double>(kRRe[j]) * kRRe[j] + static_cast<double>(kRIm[j]) * kRIm[j]);
            for (std::size_t j = 0; j < count; ++j) {
                magSum += static_cast<double>(mag[j]);
                weightedHz += static_cast<double>(mag[j]) * hz[j];
                fluxSum += fluxTerm[j];
                keyPowTotal += keyTerm[j];
            }
        }
        if (magSum > 1.0e-5) {
            const double cHz = weightedHz / magSum;
            const double cNorm =
                std::clamp((std::log2(std::max(cHz, 60.0)) - std::log2(60.0)) / std::log2(14000.0 / 60.0), 0.0, 1.0);
            centroid_ += 0.25f * (static_cast<float>(cNorm) - centroid_);
            const double fNorm = std::clamp(fluxSum / (magSum + 1.0e-5), 0.0, 1.0);
            flux_ += 0.35f * (static_cast<float>(fNorm) - flux_);
        } else {
            centroid_ *= 0.90f;
            flux_ *= 0.80f;
        }

        const bool stnTrimsActive =
            (std::abs(fp.sineGainLin - 1.0) > 1.0e-4 || std::abs(fp.transGainLin - 1.0) > 1.0e-4 ||
             std::abs(fp.noiseGainLin - 1.0) > 1.0e-4);
        const bool stnWeightsUniform =
            (std::abs(fp.sineWeight - 1.0) < 1.0e-4 && std::abs(fp.transWeight - 1.0) < 1.0e-4 &&
             std::abs(fp.noiseWeight - 1.0) < 1.0e-4);
        const bool fieldActive = (std::abs(fp.force) > 1.0e-4 || fp.parting > 1.0e-4);
        const bool needStn = stnTrimsActive || (fieldActive && !stnWeightsUniform);

        if (needStn) {
            hba::dsp::stnMedians(magHist_, curMag, numBins_, timeL_, maskS_, maskT_);
            hba::dsp::stnMasks(maskS_.data(), maskT_.data(), static_cast<std::size_t>(numBins_),
                               static_cast<float>(fp.stnFocus), maskS_.data(), maskT_.data(), maskN_.data());
        }
        histIdx_ = (histIdx_ + 1) % kHistFrames;

        // 24-Band Bark Spectral Analysis (Parseval-calibrated RMS, disjoint bins, FFT-size invariant!).
        const double hopSec = static_cast<double>(hop_) / sr_;
        const double atkAlpha = hba::dsp::onePoleCoef(std::clamp(fp.attackMs, 0.5, 80.0) * 0.001, hopSec);
        const double relAlpha = hba::dsp::onePoleCoef(std::clamp(fp.releaseMs, 15.0, 600.0) * 0.001, hopSec);
        const double sensLin = hba::dsp::dbToGain(std::clamp(fp.sensitivityDb, -36.0, 24.0));

        std::array<double, kBarkCount> rawPressL{};
        std::array<double, kBarkCount> rawPressR{};
        std::array<double, kBarkCount> barkPan{};
        std::array<double, kBarkCount> barkFocus{};
        std::array<double, kBarkCount> preBarkPow{};

        for (int b = 0; b < kBarkCount; ++b) {
            const auto bu = static_cast<std::size_t>(b);
            double mPow = 0.0;
            double kPowL = 0.0;
            double kPowR = 0.0;
            for (int k = barkStart_[bu]; k <= barkEnd_[bu]; ++k) {
                const auto ku = static_cast<std::size_t>(k);
                mPow += 0.5 * (static_cast<double>(reML_[ku]) * reML_[ku] + static_cast<double>(imML_[ku]) * imML_[ku] +
                               static_cast<double>(reMR_[ku]) * reMR_[ku] + static_cast<double>(imMR_[ku]) * imMR_[ku]);
                kPowL += static_cast<double>(reKL_[ku]) * reKL_[ku] + static_cast<double>(imKL_[ku]) * imKL_[ku];
                kPowR += static_cast<double>(reKR_[ku]) * reKR_[ku] + static_cast<double>(imKR_[ku]) * imKR_[ku];
            }
            preBarkPow[bu] = mPow;
            const double mRms = std::sqrt(mPow) * parsevalScale_;
            const double kRmsL = std::sqrt(kPowL) * parsevalScale_;
            const double kRmsR = std::sqrt(kPowR) * parsevalScale_;

            kEnvL_[bu] += (kRmsL > kEnvL_[bu] ? atkAlpha : relAlpha) * (kRmsL - kEnvL_[bu]);
            kEnvR_[bu] += (kRmsR > kEnvR_[bu] ? atkAlpha : relAlpha) * (kRmsR - kEnvR_[bu]);

            const double link = std::clamp(fp.stereoLink, 0.0, 1.0);
            const double kMean = 0.5 * (kEnvL_[bu] + kEnvR_[bu]);
            const double detL = kEnvL_[bu] + link * (kMean - kEnvL_[bu]);
            const double detR = kEnvR_[bu] + link * (kMean - kEnvR_[bu]);

            const double centerHz = law::kBarkCentersHz[bu];
            const double fMask = law::focusBandMask(centerHz, fp.focusLowHz, fp.focusHighHz, sr_);
            const double tGain = law::keyTiltGain(centerHz, fp.keyTiltDb);
            barkFocus[bu] = fMask;

            const double sL = detL * sensLin * tGain;
            const double sR = detR * sensLin * tGain;
            // Studio-calibrated C^inf Hill-2 Bark detector (knee 0.032 ~= -30 dBFS/band):
            // dead-clean sidelobe rejection (s^2) + immediate 55..85% response on -18..-12 dBFS mixes!
            constexpr double kKneeSq = 0.032 * 0.032;
            const double sL2 = sL * sL;
            const double sR2 = sR * sR;
            rawPressL[bu] = fMask * (sL2 / (sL2 + kKneeSq));
            rawPressR[bu] = fMask * (sR2 / (sR2 + kKneeSq));
            barkPan[bu] = (kEnvR_[bu] - kEnvL_[bu]) / (kEnvL_[bu] + kEnvR_[bu] + 1.0e-6);

            const auto toVis = [](double rms) noexcept HBA_NONBLOCKING -> float {
                const double db = 20.0 * std::log10(std::max(rms, 1.0e-4));
                return static_cast<float>(std::clamp((db + 60.0) / 60.0, 0.0, 1.0));
            };
            barkMain_[bu] += 0.35f * (toVis(mRms) - barkMain_[bu]);
            barkKey_[bu] += 0.35f * (toVis(kMean) - barkKey_[bu]);
        }

        // Neighbor spread across adjacent Bark bands.
        const double sp = std::clamp(fp.spread, 0.0, 1.0);
        const double sideW = 0.30 * sp;
        const double midW = 1.0 - 2.0 * sideW;
        std::array<double, kBarkCount> pressL{};
        std::array<double, kBarkCount> pressR{};
        double peakColl = 0.0;

        for (int b = 0; b < kBarkCount; ++b) {
            const auto bu = static_cast<std::size_t>(b);
            const auto bPrev = static_cast<std::size_t>(std::max(0, b - 1));
            const auto bNext = static_cast<std::size_t>(std::min(kBarkCount - 1, b + 1));
            pressL[bu] = std::clamp(midW * rawPressL[bu] + sideW * (rawPressL[bPrev] + rawPressL[bNext]), 0.0, 1.0);
            pressR[bu] = std::clamp(midW * rawPressR[bu] + sideW * (rawPressR[bPrev] + rawPressR[bNext]), 0.0, 1.0);
            const double pMean = 0.5 * (pressL[bu] + pressR[bu]);
            const double coll = std::clamp(pMean * (0.35 + 0.65 * static_cast<double>(barkMain_[bu])), 0.0, 1.0);
            barkColl_[bu] += 0.35f * (static_cast<float>(coll) - barkColl_[bu]);
            peakColl = std::max(peakColl, pMean);
        }

        const double keyRmsTotal = std::sqrt(keyPowTotal) * parsevalScale_;
        const double kEnvTarget = std::clamp(keyRmsTotal * sensLin * 2.2, 0.0, 1.0);
        keyEnv_ += 0.30f * (static_cast<float>(kEnvTarget) - keyEnv_);
        collisionPeak_ += 0.30f * (static_cast<float>(peakColl) - collisionPeak_);

        std::array<double, kBarkCount> barkPartAccum{};
        std::array<int, kBarkCount> barkPartCount{};

        // Per-Bin Acoustic Force-Field Modification (exact bit-identity when force==0 && parting==0 && trims==0).
        if (fieldActive || stnTrimsActive) {
            // Bins between the same two Bark centres read the same pair of bands.
            for (int first = 1; first < numBins_ - 1;) {
                const auto fu = static_cast<std::size_t>(first);
                const std::size_t b0 = binBarkLo_[fu];
                const std::size_t b1 = binBarkHi_[fu];
                int count = 1;
                while (count < kStrip && first + count < numBins_ - 1 &&
                       binBarkLo_[fu + static_cast<std::size_t>(count)] == b0 &&
                       binBarkHi_[fu + static_cast<std::size_t>(count)] == b1)
                    ++count;
                const BarkSpan span{
                    pressL[b0],  pressL[b1] - pressL[b0],   pressR[b0],    pressR[b1] - pressR[b0],
                    barkPan[b0], barkPan[b1] - barkPan[b0], barkFocus[b0], barkFocus[b1] - barkFocus[b0]};
                Strip part;
                applyField(fp, needStn, span, first, static_cast<std::size_t>(count), part);
                for (std::size_t j = 0; j < static_cast<std::size_t>(count); ++j)
                    barkPartAccum[b0] += part[j];
                barkPartCount[b0] += count;
                first += count;
            }
        }

        // Measure HONEST per-Bark gain change (actual post/pre bin RMS ratio!) & actual applied parting!
        for (int b = 0; b < kBarkCount; ++b) {
            const auto bu = static_cast<std::size_t>(b);
            double postPow = 0.0;
            for (int k = barkStart_[bu]; k <= barkEnd_[bu]; ++k) {
                const auto ku = static_cast<std::size_t>(k);
                postPow +=
                    0.5 * (static_cast<double>(reML_[ku]) * reML_[ku] + static_cast<double>(imML_[ku]) * imML_[ku] +
                           static_cast<double>(reMR_[ku]) * reMR_[ku] + static_cast<double>(imMR_[ku]) * imMR_[ku]);
            }
            double actualDb = 0.0;
            if (preBarkPow[bu] > 1.0e-10) {
                const double ratio = std::sqrt(postPow / preBarkPow[bu]);
                actualDb = std::clamp(20.0 * std::log10(std::max(ratio, 1.0e-4)), -36.0, 12.0);
            }
            barkGainDb_[bu] += 0.35f * (static_cast<float>(actualDb) - barkGainDb_[bu]);

            const double actualPart =
                barkPartCount[bu] > 0 ? (barkPartAccum[bu] / static_cast<double>(barkPartCount[bu])) : 0.0;
            barkPart_[bu] += 0.35f * (static_cast<float>(std::clamp(actualPart, 0.0, 1.0)) - barkPart_[bu]);
        }

        fft_.inverseStereo(reML_.data(), imML_.data(), reMR_.data(), imMR_.data(), timeL_.data(), timeR_.data());
        for (int i = 0; i < size_; ++i) {
            const auto idx = static_cast<std::size_t>((main_.position() + i) & (size_ - 1));
            const float sw = synWin_[static_cast<std::size_t>(i)];
            outL_[idx] += timeL_[static_cast<std::size_t>(i)] * sw;
            outR_[idx] += timeR_[static_cast<std::size_t>(i)] * sw;
        }
    }

    // The field is most of a frame's work, and a frame is worked out in the one block where it falls due. It goes strip
    // by strip, each step a pass with no branch or library call to keep it from being vectorised.
    static constexpr int kStrip = 64;
    using Strip = std::array<double, static_cast<std::size_t>(kStrip)>;

    // A pair of Bark bands: the lower one's values, and how far off the upper one's are.
    struct BarkSpan {
        double pressL, pressLRise;
        double pressR, pressRRise;
        double pan, panRise;
        double focus, focusRise;
    };

    // Moves bins [first, first + count), all in `span`, and gives the parting applied to each in `part`.
    void applyField(const ForceFieldFrameParams& fp, bool needStn, const BarkSpan& span, int first, std::size_t count,
                    Strip& part) noexcept HBA_NONBLOCKING {
        const auto at = static_cast<std::size_t>(first);
        const float* frac = binBarkFrac_.data() + at;
        float* outLRe = reML_.data() + at;
        float* outLIm = imML_.data() + at;
        float* outRRe = reMR_.data() + at;
        float* outRIm = imMR_.data() + at;

        Strip pL, pR, pMean;
        for (std::size_t j = 0; j < count; ++j) {
            const double t = static_cast<double>(frac[j]);
            pL[j] = span.pressL + t * span.pressLRise;
            pR[j] = span.pressR + t * span.pressRRise;
            pMean[j] = 0.5 * (pL[j] + pR[j]);
        }

        Strip wStn, gStn;
        if (needStn) {
            const float* sines = maskS_.data() + at;
            const float* transients = maskT_.data() + at;
            const float* noise = maskN_.data() + at;
            for (std::size_t j = 0; j < count; ++j) {
                const double sM = static_cast<double>(sines[j]);
                const double tM = static_cast<double>(transients[j]);
                const double nM = static_cast<double>(noise[j]);
                wStn[j] = std::clamp(sM * fp.sineWeight + tM * fp.transWeight + nM * fp.noiseWeight, 0.0, 1.0);
                gStn[j] = sM * fp.sineGainLin + tM * fp.transGainLin + nM * fp.noiseGainLin;
            }
        } else {
            for (std::size_t j = 0; j < count; ++j)
                wStn[j] = gStn[j] = 1.0;
        }

        // Mid / Side complex decomposition (exact invertible L=M+S, R=M-S).
        Strip mRe, mIm, sRe, sIm;
        for (std::size_t j = 0; j < count; ++j) {
            const double rl = static_cast<double>(outLRe[j]);
            const double il = static_cast<double>(outLIm[j]);
            const double rr = static_cast<double>(outRRe[j]);
            const double ir = static_cast<double>(outRIm[j]);
            mRe[j] = 0.5 * (rl + rr);
            mIm[j] = 0.5 * (il + ir);
            sRe[j] = 0.5 * (rl - rr);
            sIm[j] = 0.5 * (il - ir);
        }

        // A) Stereo-Azimuth Spectral Parting (energy-conserving quadrature Mid->Side rotation).
        if (fp.parting > 1.0e-4) {
            const double* hz = binHz_.data() + at;
            const double* bark = binBarkNorm_.data() + at;
            for (std::size_t j = 0; j < count; ++j) {
                const double pMask = law::partingFreqMask(hz[j], fp.partFreqHz);
                const double slopeW = law::partingSlopeWeight(bark[j], fp.partSlope);
                const double pAmt = std::clamp(fp.parting * pMean[j] * pMask * slopeW * wStn[j], 0.0, 1.0);
                part[j] = pMean[j] > 1.0e-5 ? pAmt : 0.0;
            }
            applyParting(fp, span, frac, count, part, mRe, mIm, sRe, sIm);
        } else {
            for (std::size_t j = 0; j < count; ++j)
                part[j] = 0.0;
        }

        // B) Bipolar Repel (-) vs Sympathetic Attract (+) Magnitude & Harmonic Coupling.
        // Mid Only & Side Only consistently target their respective component under BOTH Repel AND Attract!
        Strip gainL = gStn;
        Strip gainR = gStn;
        const bool attracts = fp.force > 1.0e-4;
        if (attracts || fp.force < -1.0e-4) {
            const double strength = attracts ? fp.force : -fp.force;
            const double limitDb = attracts ? fp.attractCeilDb : fp.duckFloorDb;
            const auto gains = [&](const Strip& pressure, Strip& gain) noexcept HBA_NONBLOCKING {
                for (std::size_t j = 0; j < count; ++j)
                    gain[j] = hba::dsp::loop::dbToGain(limitDb * (strength * pressure[j] * wStn[j]));
            };
            Strip gL, gR;
            gains(pL, gL);
            gains(pR, gR);
            const bool midOnly = fp.partMode == PartMode::midOnly;
            if (midOnly || fp.partMode == PartMode::sideOnly) {
                Strip& re = midOnly ? mRe : sRe;
                Strip& im = midOnly ? mIm : sIm;
                for (std::size_t j = 0; j < count; ++j) {
                    const double g = 0.5 * (gL[j] + gR[j]);
                    re[j] *= g;
                    im[j] *= g;
                }
            } else {
                for (std::size_t j = 0; j < count; ++j) {
                    gainL[j] *= gL[j];
                    gainR[j] *= gR[j];
                }
            }

            // Sympathetic Magnet Glue: draw stereo width toward Key azimuth when attracting.
            if (attracts && fp.magnetGlue > 1.0e-4 && fp.partMode != PartMode::sideOnly) {
                for (std::size_t j = 0; j < count; ++j) {
                    const double glueShrink = std::clamp(1.0 - 0.55 * fp.force * fp.magnetGlue * pMean[j], 0.25, 1.0);
                    sRe[j] *= glueShrink;
                    sIm[j] *= glueShrink;
                }
            }
        }

        Strip rl, il, rr, ir;
        for (std::size_t j = 0; j < count; ++j) {
            rl[j] = (mRe[j] + sRe[j]) * gainL[j];
            il[j] = (mIm[j] + sIm[j]) * gainL[j];
            rr[j] = (mRe[j] - sRe[j]) * gainR[j];
            ir[j] = (mIm[j] - sIm[j]) * gainR[j];
        }

        // Sympathetic Magnet Harmonics: soft-gated & bounded (+<=7 dB) so quiet Main noise floor NEVER hisses!
        if (attracts && fp.magnetHarm > 1.0e-4) {
            Strip blend;
            for (std::size_t j = 0; j < count; ++j) {
                const double fMask = span.focus + static_cast<double>(frac[j]) * span.focusRise;
                blend[j] = 0.30 * fp.force * fp.magnetHarm * pMean[j] * fMask * wStn[j];
            }
            addHarmonics(reKL_.data() + at, imKL_.data() + at, pMean, blend, count, rl, il);
            addHarmonics(reKR_.data() + at, imKR_.data() + at, pMean, blend, count, rr, ir);
        }

        for (std::size_t j = 0; j < count; ++j) {
            outLRe[j] = static_cast<float>(rl[j]);
            outLIm[j] = static_cast<float>(il[j]);
            outRRe[j] = static_cast<float>(rr[j]);
            outRIm[j] = static_cast<float>(ir[j]);
        }
    }

    // Turns each bin's Mid into its Side, or pushes it away from the Key, by `part`. A bin with next to none is left.
    static void applyParting(const ForceFieldFrameParams& fp, const BarkSpan& span, const float* frac,
                             std::size_t count, const Strip& part, Strip& mRe, Strip& mIm, Strip& sRe,
                             Strip& sIm) noexcept HBA_NONBLOCKING {
        const double width = std::clamp(fp.partWidth, 0.0, 2.0);
        // Turns Mid by theta where `turned`, and adds what leaves it to Side in quadrature.
        const auto turn = [&](std::size_t j, bool turned, double theta) noexcept HBA_NONBLOCKING {
            const double cT = hba::dsp::loop::cosQuarter(theta);
            const double sT = hba::dsp::loop::sinQuarter(theta) * width;
            const double re = mRe[j];
            const double im = mIm[j];
            sRe[j] = turned ? sRe[j] + sT * (-im) : sRe[j];
            sIm[j] = turned ? sIm[j] + sT * re : sIm[j];
            mRe[j] = turned ? re * cT : re;
            mIm[j] = turned ? im * cT : im;
        };
        switch (fp.partMode) {
        case PartMode::centerOut:
            for (std::size_t j = 0; j < count; ++j)
                turn(j, part[j] > 1.0e-5, part[j] * (0.47 * kPi));
            break;
        case PartMode::keyPan: {
            // C^1-smooth crossfade between quadrature Center Out (|pan|<=0.05) and opposite-side azimuth push
            // (|pan|>=0.35) — zero discontinuity near center!
            Strip pan, centerBlend;
            for (std::size_t j = 0; j < count; ++j) {
                pan[j] = span.pan + static_cast<double>(frac[j]) * span.panRise;
                centerBlend[j] = smoothstep01(0.35, 0.05, std::abs(pan[j]));
            }
            for (std::size_t j = 0; j < count; ++j)
                turn(j, part[j] > 1.0e-5 && centerBlend[j] > 1.0e-4, part[j] * centerBlend[j] * (0.47 * kPi));
            for (std::size_t j = 0; j < count; ++j) {
                const double panBlend = 1.0 - centerBlend[j];
                const double opp = -std::clamp(pan[j], -1.0, 1.0);
                const double shift = part[j] * panBlend * width * 0.65;
                const bool pushed = panBlend > 1.0e-4;
                const double gL = pushed ? std::clamp(1.0 - shift * opp, 0.18, 1.65) : 1.0;
                const double gR = pushed ? std::clamp(1.0 + shift * opp, 0.18, 1.65) : 1.0;
                const double lRe = (mRe[j] + sRe[j]) * gL;
                const double lIm = (mIm[j] + sIm[j]) * gL;
                const double rRe = (mRe[j] - sRe[j]) * gR;
                const double rIm = (mIm[j] - sIm[j]) * gR;
                const bool parts = part[j] > 1.0e-5;
                mRe[j] = parts ? 0.5 * (lRe + rRe) : mRe[j];
                mIm[j] = parts ? 0.5 * (lIm + rIm) : mIm[j];
                sRe[j] = parts ? 0.5 * (lRe - rRe) : sRe[j];
                sIm[j] = parts ? 0.5 * (lIm - rIm) : sIm[j];
            }
            break;
        }
        case PartMode::midOnly:
            for (std::size_t j = 0; j < count; ++j) {
                const double midCarve = part[j] > 1.0e-5 ? std::clamp(1.0 - 0.80 * part[j], 0.15, 1.0) : 1.0;
                mRe[j] *= midCarve;
                mIm[j] *= midCarve;
            }
            break;
        case PartMode::sideOnly:
            // Open stereo Side cleanly (under Repel, force acts on Side separately in applyField, only when force!=0).
            for (std::size_t j = 0; j < count; ++j) {
                const double sideBoost = part[j] > 1.0e-5 ? 1.0 + 0.65 * part[j] * width : 1.0;
                sRe[j] *= sideBoost;
                sIm[j] *= sideBoost;
            }
            break;
        }
    }

    // One side's Magnet Harmonics: the Key's magnitude drawn into the bins that hold some Main.
    void addHarmonics(const float* keyRe, const float* keyIm, const Strip& pMean, const Strip& blend, std::size_t count,
                      Strip& re, Strip& im) const noexcept HBA_NONBLOCKING {
        const double mFloorRef = 0.02 * fftRefScale_;
        for (std::size_t j = 0; j < count; ++j) {
            const double keyMag =
                hba::dsp::loop::magnitude(static_cast<double>(keyRe[j]), static_cast<double>(keyIm[j]));
            const double mag = hba::dsp::loop::magnitude(re[j], im[j]);
            // What is drawn in, gated by mag / (mag + mFloorRef), over the magnitude it is added to.
            const double grown = std::min(blend[j] * std::sqrt(keyMag * mag), 1.25 * mag) / (mag + mFloorRef);
            const bool drawn = pMean[j] > 1.0e-4 && mag > 1.0e-7;
            re[j] = drawn ? re[j] + grown * re[j] : re[j];
            im[j] = drawn ? im[j] + grown * im[j] : im[j];
        }
    }

    hba::dsp::RealFft<kMaxN> fft_{};
    hba::dsp::FrameAnalysis<kMaxN> main_{};
    hba::dsp::FrameAnalysis<kMaxN> key_{};
    double sr_ = 48000.0;
    double hzPerBin_ = 48000.0 / 2048.0;
    double parsevalScale_ = 1.0;
    double fftRefScale_ = 512.0;
    int size_ = 2048;
    int hop_ = 512;
    int numBins_ = 1025;
    int histIdx_ = 0;

    std::array<float, kMaxN> anaWin_{};
    std::array<float, kMaxN> synWin_{};
    std::array<float, kMaxN> outL_{};
    std::array<float, kMaxN> outR_{};

    std::array<float, kMaxN> timeL_{};
    std::array<float, kMaxN> timeR_{};

    std::array<float, kMaxBins> reML_{};
    std::array<float, kMaxBins> imML_{};
    std::array<float, kMaxBins> reMR_{};
    std::array<float, kMaxBins> imMR_{};
    std::array<float, kMaxBins> reKL_{};
    std::array<float, kMaxBins> imKL_{};
    std::array<float, kMaxBins> reKR_{};
    std::array<float, kMaxBins> imKR_{};

    std::array<std::array<float, kMaxBins>, kHistFrames> magHist_{};
    std::array<float, kMaxBins> maskS_{};
    std::array<float, kMaxBins> maskT_{};
    std::array<float, kMaxBins> maskN_{};

    std::array<double, kMaxBins> binHz_{};
    std::array<std::uint8_t, kMaxBins> binBarkLo_{};
    std::array<std::uint8_t, kMaxBins> binBarkHi_{};
    std::array<float, kMaxBins> binBarkFrac_{};
    std::array<double, kMaxBins> binBarkNorm_{}; // the bin's place among the Bark centres, 0 to 1

    std::array<int, kBarkCount> barkStart_{};
    std::array<int, kBarkCount> barkEnd_{};
    std::array<double, kBarkCount> kEnvL_{};
    std::array<double, kBarkCount> kEnvR_{};

    std::array<float, kBarkCount> barkMain_{};
    std::array<float, kBarkCount> barkKey_{};
    std::array<float, kBarkCount> barkGainDb_{};
    std::array<float, kBarkCount> barkPart_{};
    std::array<float, kBarkCount> barkColl_{};

    float keyEnv_ = 0.0f;
    float collisionPeak_ = 0.0f;
    float centroid_ = 0.0f;
    float flux_ = 0.0f;
};

struct PairedAuditionSynth {
    double sr = 48000.0;
    double phMain1 = 0.0;
    double phMain2 = 0.0;
    double phMain3 = 0.0;
    double phSub = 0.0;
    double phKey1 = 0.0;
    double phKey2 = 0.0;
    std::array<double, 4> padPh{};
    std::uint32_t rng = 0x2468ace1u;
    hba::dsp::SvfState lpL{}, lpR{};
    hba::dsp::SvfState form1{}, form2{}, form3{};
    hba::dsp::SvfState keyHpL{}, keyHpR{};

    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sr = std::max(sampleRate, 8000.0);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        phMain1 = phMain2 = phMain3 = phSub = phKey1 = phKey2 = 0.0;
        for (auto& x : padPh)
            x = 0.0;
        rng = 0x2468ace1u;
        lpL.reset();
        lpR.reset();
        form1.reset();
        form2.reset();
        form3.reset();
        keyHpL.reset();
        keyHpR.reset();
    }

    double nextNoise() noexcept HBA_NONBLOCKING {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<double>(static_cast<std::int32_t>(rng)) * (1.0 / 2147483648.0);
    }

    void processSample(AuditionScene scene, double barBeat, double bpm, float& mainL, float& mainR, float& keyL,
                       float& keyR) noexcept HBA_NONBLOCKING {
        mainL = mainR = keyL = keyR = 0.0f;
        if (scene == AuditionScene::off)
            return;

        const double dt = 1.0 / sr;
        const double beatIn2Bars = std::fmod(std::max(0.0, barBeat), 8.0);
        const double beatInBar = std::fmod(beatIn2Bars, 4.0);
        const double secPerBeat = 60.0 / std::clamp(bpm, kMinBpm, kMaxBpm);

        switch (scene) {
        case AuditionScene::kickSub: {
            constexpr std::array<double, 4> kNotes{33.0, 33.0, 31.0, 36.0};
            const int noteIdx = std::clamp(static_cast<int>(beatIn2Bars * 0.5), 0, 3);
            const double f0 = midiToHz(kNotes[static_cast<std::size_t>(noteIdx)]);
            phSub += f0 * dt;
            phMain1 += f0 * 0.996 * dt;
            phMain2 += f0 * 1.004 * dt;
            phSub -= std::floor(phSub);
            phMain1 -= std::floor(phMain1);
            phMain2 -= std::floor(phMain2);

            const double subWave = std::sin(kTwoPi * phSub + (135.0 * kPi / 180.0));
            const double sawL = 2.0 * phMain1 - 1.0;
            const double sawR = 2.0 * phMain2 - 1.0;
            const double cut = 280.0 + 950.0 * (0.5 + 0.5 * std::sin(kTwoPi * beatIn2Bars * 0.25));
            const auto cLp = hba::dsp::SvfCoefs::make(cut, 1.8, sr);
            const double growlL = lpL.lowpass(cLp, std::tanh(1.5 * (0.65 * sawL + 0.35 * sawR)));
            const double growlR = lpR.lowpass(cLp, std::tanh(1.5 * (0.35 * sawL + 0.65 * sawR)));
            mainL = static_cast<float>(0.44 * subWave + 0.26 * growlL);
            mainR = static_cast<float>(0.44 * subWave + 0.26 * growlR);

            const double stepF = beatInBar * 4.0;
            const int step = std::clamp(static_cast<int>(std::floor(stepF)), 0, 15);
            const double age = (stepF - static_cast<double>(step)) * (secPerBeat * 0.25);
            if (step == 0 || step == 6 || step == 10) {
                const double env = std::exp(-age / 0.095);
                const double fKick = 55.0 + 165.0 * std::exp(-age / 0.013);
                phKey1 += fKick * dt;
                phKey1 -= std::floor(phKey1);
                const double kClick = std::exp(-age / 0.004) * nextNoise() * 0.20;
                const double kSig = std::tanh(1.4 * env * std::sin(kTwoPi * phKey1)) * 0.56 + kClick;
                keyL = static_cast<float>(kSig);
                keyR = static_cast<float>(kSig);
            }
            break;
        }
        case AuditionScene::vocalPad: {
            constexpr std::array<double, 4> kChord{57.0, 60.0, 64.0, 67.0};
            double padL = 0.0;
            double padR = 0.0;
            for (std::size_t i = 0; i < 4; ++i) {
                const double f = midiToHz(kChord[i]);
                padPh[i] += f * (1.0 + 0.002 * (static_cast<double>(i) - 1.5)) * dt;
                padPh[i] -= std::floor(padPh[i]);
                const double saw = 2.0 * padPh[i] - 1.0;
                const double tri = 1.0 - 4.0 * std::abs(padPh[i] - 0.5);
                const double voice = 0.55 * saw + 0.45 * tri;
                const double panL = (i % 2 == 0) ? 0.60 : 0.45;
                const double panR = (i % 2 == 0) ? 0.45 : 0.60;
                padL += voice * panL;
                padR += voice * panR;
            }
            const auto cPad = hba::dsp::SvfCoefs::make(3800.0, 0.85, sr);
            mainL = static_cast<float>(0.24 * lpL.lowpass(cPad, padL));
            mainR = static_cast<float>(0.24 * lpR.lowpass(cPad, padR));

            constexpr std::array<double, 8> kMel{69.0, 72.0, 71.0, 67.0, 69.0, 74.0, 72.0, 69.0};
            const double slotF = beatIn2Bars;
            const int slot = std::clamp(static_cast<int>(std::floor(slotF)), 0, 7);
            const double age = (slotF - static_cast<double>(slot)) * secPerBeat;
            const double vEnv = (1.0 - std::exp(-age / 0.018)) * std::exp(-age / 0.34);
            const double fVox =
                midiToHz(kMel[static_cast<std::size_t>(slot)]) * (1.0 + 0.008 * std::sin(kTwoPi * 5.4 * age));
            phKey1 += fVox * dt;
            phKey1 -= std::floor(phKey1);
            const double glottal = (2.0 * phKey1 - 1.0) + 0.14 * nextNoise();
            const double f1 =
                form1.bandpass(hba::dsp::SvfCoefs::make(720.0 + 180.0 * std::sin(beatIn2Bars), 4.5, sr), glottal);
            const double f2 =
                form2.bandpass(hba::dsp::SvfCoefs::make(1480.0 + 320.0 * std::cos(beatIn2Bars), 5.5, sr), glottal);
            const double f3 = form3.bandpass(hba::dsp::SvfCoefs::make(2850.0, 6.0, sr), glottal);
            const double vox = vEnv * (0.55 * f1 + 0.50 * f2 + 0.30 * f3);
            keyL = static_cast<float>(vox);
            keyR = static_cast<float>(vox);
            break;
        }
        case AuditionScene::snareSynth: {
            constexpr std::array<double, 4> kArp{50.0, 57.0, 62.0, 65.0};
            const double stepF = beatInBar * 4.0;
            const int step = std::clamp(static_cast<int>(std::floor(stepF)), 0, 15);
            const double age = (stepF - static_cast<double>(step)) * (secPerBeat * 0.25);
            const double fArp = midiToHz(kArp[static_cast<std::size_t>(step % 4)]);
            phMain1 += fArp * dt;
            phMain2 += fArp * 1.005 * dt;
            phMain3 += (fArp * 0.5) * dt;
            phMain1 -= std::floor(phMain1);
            phMain2 -= std::floor(phMain2);
            phMain3 -= std::floor(phMain3);

            const double stabEnv = 0.45 + 0.55 * std::exp(-age / 0.11);
            const double sL =
                stabEnv * (0.50 * (2.0 * phMain1 - 1.0) + 0.35 * (2.0 * phMain2 - 1.0) + 0.35 * (2.0 * phMain3 - 1.0));
            const double sR =
                stabEnv * (0.35 * (2.0 * phMain1 - 1.0) + 0.50 * (2.0 * phMain2 - 1.0) + 0.35 * (2.0 * phMain3 - 1.0));
            const auto cSyn = hba::dsp::SvfCoefs::make(4800.0, 1.1, sr);
            mainL = static_cast<float>(0.36 * lpL.lowpass(cSyn, sL));
            mainR = static_cast<float>(0.36 * lpR.lowpass(cSyn, sR));

            const bool mainSn = (step == 4 || step == 12);
            const bool ghostSn = (step == 7 || step == 15);
            if (mainSn || ghostSn) {
                const double gain = mainSn ? 0.62 : 0.25;
                const double bEnv = std::exp(-age / (mainSn ? 0.068 : 0.030));
                const double wEnv = std::exp(-age / (mainSn ? 0.115 : 0.045));
                phKey1 += (195.0 + 115.0 * std::exp(-age / 0.009)) * dt;
                phKey1 -= std::floor(phKey1);
                const double body = bEnv * std::sin(kTwoPi * phKey1);
                const auto cW = hba::dsp::SvfCoefs::make(2400.0, 0.85, sr);
                const double wireL = wEnv * keyHpL.highpass(cW, nextNoise());
                const double wireR = wEnv * keyHpR.highpass(cW, nextNoise());
                keyL = static_cast<float>(gain * (0.65 * body + 0.72 * wireL));
                keyR = static_cast<float>(gain * (0.65 * body + 0.72 * wireR));
            }
            break;
        }
        case AuditionScene::breakReese: {
            constexpr std::array<double, 4> kNotes{29.0, 32.0, 31.0, 27.0};
            const int nIdx = std::clamp(static_cast<int>(beatIn2Bars * 0.5), 0, 3);
            const double f0 = midiToHz(kNotes[static_cast<std::size_t>(nIdx)]);
            phMain1 += f0 * 0.993 * dt;
            phMain2 += f0 * 1.007 * dt;
            phSub += f0 * dt;
            phMain1 -= std::floor(phMain1);
            phMain2 -= std::floor(phMain2);
            phSub -= std::floor(phSub);
            const double sub = std::sin(kTwoPi * phSub + (115.0 * kPi / 180.0));
            const double lfo = 0.5 + 0.5 * std::sin(kTwoPi * beatIn2Bars * 0.25);
            const auto cReese = hba::dsp::SvfCoefs::make(320.0 + 2100.0 * lfo * lfo, 2.0, sr);
            const double rL = std::tanh(1.6 * (0.55 * (2.0 * phMain1 - 1.0) + 0.45 * (2.0 * phMain2 - 1.0)));
            const double rR = std::tanh(1.6 * (0.45 * (2.0 * phMain1 - 1.0) + 0.55 * (2.0 * phMain2 - 1.0)));
            mainL = static_cast<float>(0.38 * sub + 0.34 * lpL.lowpass(cReese, rL));
            mainR = static_cast<float>(0.38 * sub + 0.34 * lpR.lowpass(cReese, rR));

            const double stepF = beatInBar * 4.0;
            const int step = std::clamp(static_cast<int>(std::floor(stepF)), 0, 15);
            const double age = (stepF - static_cast<double>(step)) * (secPerBeat * 0.25);
            double kL = 0.0, kR = 0.0;
            if (step == 0 || step == 10) {
                const double env = std::exp(-age / 0.090);
                phKey1 += (52.0 + 180.0 * std::exp(-age / 0.014)) * dt;
                phKey1 -= std::floor(phKey1);
                const double ks = 0.58 * std::tanh(1.6 * env * std::sin(kTwoPi * phKey1));
                kL += ks;
                kR += ks;
            }
            if (step == 4 || step == 12 || step == 7 || step == 9) {
                const bool big = (step == 4 || step == 12);
                const double g = big ? 0.50 : 0.20;
                const double bEnv = std::exp(-age / (big ? 0.060 : 0.028));
                const double wEnv = std::exp(-age / (big ? 0.100 : 0.042));
                phKey2 += (188.0 + 95.0 * std::exp(-age / 0.010)) * dt;
                phKey2 -= std::floor(phKey2);
                const double b = bEnv * std::sin(kTwoPi * phKey2);
                const auto cW = hba::dsp::SvfCoefs::make(2800.0, 0.9, sr);
                const double nL = wEnv * keyHpL.highpass(cW, nextNoise());
                const double nR = wEnv * keyHpR.highpass(cW, nextNoise());
                kL += g * (0.60 * b + 0.70 * nL);
                kR += g * (0.60 * b + 0.70 * nR);
            }
            const double hatEnv = std::exp(-age / ((step == 2 || step == 14) ? 0.055 : 0.020));
            const double hat = ((step % 2 == 0) ? 0.16 : 0.08) * hatEnv * nextNoise();
            keyL = static_cast<float>(kL + hat);
            keyR = static_cast<float>(kR + hat);
            break;
        }
        case AuditionScene::off:
            break;
        }
    }
};

} // namespace

constexpr int kControlInterval = 32;

// What the last control tick worked out. The samples up to the next one play it, in this process() call or a later one.
struct ControlTick {
    ModValues sources{};
    ModSums sums{};
    ForceFieldFrameParams field{}; // force, parting, width and sensitivity as targets, which glide from here
    double mix = 1.0;
    double subLock = 0.0;
    double subFreq = 105.0;
    double subPhaseDeg = 0.0;
    double subDuck = 0.0;
    double subGain = 1.0;
    double servoCorrAlpha = 0.0;
    double servoDuckRel = 0.0;
    double phaseConf = 0.0;
    double transPunch = 0.0;
    double bodyGlue = 0.0;
    double drive = 0.0;
    double driveTone = 0.5;
    double autoGain = 0.0;
    double filterHz = 18000.0;
    double filterRes = 0.0;
    double tiltDb = 0.0;
    double width = 1.0;
    double outGain = 1.0;
};

struct Engine::Impl {
    explicit Impl(EngineUse use) : onPeerBus(use == EngineUse::track) {}

    const bool onPeerBus;
    ControlTick tick{};
    int controlCountdown = 0;

    double sr = 48000.0;
    int stftSize = 2048;
    int osFactor = 2;

    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves modCurves = defaultModCurves();
    hba::core::ModPlayback<Motion> modPlayback{};

    ForceFieldStft stft{};
    SubPhaseServo subServo{};

    // Exact stftSize delay rings aligning dryMain & delKey to STFT output!
    std::array<double, ForceFieldStft::kMaxN> dryDelayL{};
    std::array<double, ForceFieldStft::kMaxN> dryDelayR{};
    std::array<double, ForceFieldStft::kMaxN> keyDelayL{};
    std::array<double, ForceFieldStft::kMaxN> keyDelayR{};
    int delayPos = 0;

    // Exact Bilinear LR4 Sub crossover (Main, Key) + matched Allpass on Dry!
    hba::dsp::Lr4Split mainLr4L{}, mainLr4R{};
    hba::dsp::Lr4Split keyLr4{};
    hba::dsp::Lr4Allpass drySubApL{}, drySubApR{};

    // Post-Field Unity-Sum TransientSplit + C^1-smooth RMS Body Glue
    hba::dsp::TransientSplit transSplit{};
    double glueRmsSq = 0.0;

    // HIIR 1x/2x/4x Matched Oversampling for ADAA2 Drive (Wet, Dry, and Monitor Key matched identically!)
    hba::dsp::Oversampler wetOs2L{}, wetOs2R{}, wetOs4L{}, wetOs4R{};
    hba::dsp::Oversampler dryOs2L{}, dryOs2R{}, dryOs4L{}, dryOs4R{};
    hba::dsp::Oversampler keyOs2L{}, keyOs2R{}, keyOs4L{}, keyOs4R{};
    hba::dsp::Adaa2<hba::dsp::TanhShaper> satL{}, satR{};
    // Exact 1-sample oversampled-rate delay matching Adaa2's 1.0-sample group delay (zero HF comb filtering!).
    double wetSatPrevL = 0.0, wetSatPrevR = 0.0;
    double drySatPrevL = 0.0, drySatPrevR = 0.0;
    double keySatPrevL = 0.0, keySatPrevR = 0.0;
    law::TiltState drivePreL{}, drivePreR{}, drivePostL{}, drivePostR{};

    // Smooth noise-floored Auto Makeup RMS trackers (zero hard gate step!)
    double autoDrySq = 0.0;
    double autoWetSq = 0.0;
    double smAutoMakeup = 1.0;

    // Master Post-Chain (exact cd::law, always active -> zero 19.5 kHz bypass click!)
    hba::dsp::SvfMix filterMix{};
    hba::dsp::SvfState postSvfL{}, postSvfR{};
    law::TiltState tiltL{}, tiltR{};
    hba::dsp::Limiter limiter{};

    double smForce = -0.45;
    double smParting = 0.55;
    double smPartWidth = 1.25;
    double smSensDb = 0.0;
    double smSubLock = 0.65;
    double smSubFreq = 105.0;
    double smSubPhaseDeg = 0.0;
    double smSubDuck = 0.20;
    double smSubGain = 1.0;
    double smTransPunch = 0.0;
    double smBodyGlue = 0.15;
    double smDrive = 0.15;
    double smDriveTone = 0.50;
    double smAutoGain = 0.40;
    double smDelta = 0.0;
    double smMonitorKey = 0.0;
    bool keyOsActive = false;
    double smMix = 1.0;
    double smFilterHz = 18000.0;
    double smFilterRes = 0.08;
    double smTiltDb = 0.0;
    double smWidth = 1.0;
    double smOutGain = 1.0;

    double smoothAlpha = 0.0026;
    double glueAtk = 0.0017;
    double glueRel = 0.00025;
    double autoAlpha = 0.000095;

    // Cached per-sample filter / shaper coefficients to avoid trig/pow once smoothers settle.
    double cachedSubFreq = -1.0;
    hba::dsp::SvfCoefs cachedSubCoefs{};
    double cachedFilterHz = -1.0, cachedFilterRes = -1.0;
    hba::dsp::SvfCoefs cachedFilterCoefs{};
    double cachedTiltDb = 1.0e9;
    law::TiltCoefs cachedTiltCoefs{};
    double cachedTransPunch = 1.0e9;
    double cachedTransGain = 1.0;
    double cachedDrive = -1.0, cachedDriveTone = -1.0;
    law::TiltCoefs cachedDrivePre{}, cachedDrivePost{};
    double cachedDriveGain = 1.0, cachedDriveInvTanh = 1.0;

    std::array<double, kModCount> prevModSend{};
    double freeSec = 0.0;
    double internalBeat = 0.0;
    double noteAgeSec = 0.0;
    double noteAgeBeats = 0.0;
    double releasePpq = -1.0;
    std::uint32_t noteSeed = 0;
    bool prevGate = false;

    // Per-bus Field Bus peer streaming state (zero cross-bus cursor leak!)
    std::array<float, kMaxBlockScratch> peerKeyL{};
    std::array<float, kMaxBlockScratch> peerKeyR{};
    std::array<std::uint64_t, kPeerBusCount> peerReadCursor{};
    int readingPeer = -1;              // the bus the Key is read from, below 0 for none
    int peerReadFrames = 0;            // since it last looked for a gap; in them:
    std::uint64_t peerLeastBehind = 0; // the nearest the reader came to the sender
    std::uint64_t peerMostWritten = 0; // the most the sender wrote between two reads
    std::uint64_t peerWritten = 0;
    std::array<std::uint64_t, kPeerBusCount> peerReadHb{};
    std::array<int, kPeerBusCount> peerStaleSamples{};
    std::array<std::uint64_t, kPeerBusCount> peerSeenHb{};
    std::array<int, kPeerBusCount> peerIdleSamples{};
    int keyIdleSamples = 72000;
    std::uint64_t peerSenderId = nextPeerSenderId();
    int activeSendBus = -1;

    static std::uint64_t nextPeerSenderId() noexcept {
        static std::atomic<std::uint64_t> counter{1};
        return counter.fetch_add(1, std::memory_order_relaxed);
    }

    void releaseSendBus() noexcept HBA_NONBLOCKING {
        if (activeSendBus >= 0) {
            FieldBusRegistry::instance().bus(activeSendBus).releaseOwner(peerSenderId);
            activeSendBus = -1;
        }
    }

    ~Impl() noexcept { releaseSendBus(); }

    PairedAuditionSynth audition{};
    EngineTelemetry telemetry{};

    void prepare(double sampleRate) {
        sr = std::isfinite(sampleRate) ? std::clamp(sampleRate, 8000.0, 384000.0) : 48000.0;
        const double dt = 1.0 / sr;
        smoothAlpha = hba::dsp::onePoleCoef(0.008, dt);
        glueAtk = hba::dsp::onePoleCoef(0.012, dt);
        glueRel = hba::dsp::onePoleCoef(0.085, dt);
        autoAlpha = hba::dsp::onePoleCoef(0.220, dt);
        stftSize = stftSizeFor(params, sr);
        osFactor = oversampleFactorFor(params);

        stft.prepare(stftSize, sr);
        subServo.prepare(sr);
        transSplit.prepare(sr);
        wetOs2L.prepare(2);
        wetOs2R.prepare(2);
        wetOs4L.prepare(4);
        wetOs4R.prepare(4);
        dryOs2L.prepare(2);
        dryOs2R.prepare(2);
        dryOs4L.prepare(4);
        dryOs4R.prepare(4);
        keyOs2L.prepare(2);
        keyOs2R.prepare(2);
        keyOs4L.prepare(4);
        keyOs4R.prepare(4);
        limiter.prepare(sr);
        audition.prepare(sr);
        reset();
    }

    // How long a sender may play nothing and still hold its bus.
    int peerQuietSamples() const noexcept HBA_NONBLOCKING {
        return std::max(4096, static_cast<int>(std::llround(0.5 * sr)));
    }

    // A sender whose host plays it ahead is caught up with inside half a ring. A reader still behind by then, and by
    // more than the sender writes in one go, which is as far as taking turns can part two tracks, was left there while
    // its host did not play it.
    void skipPeerGap(const FieldBusSlot& bus, std::uint64_t& cursor, int frames) noexcept HBA_NONBLOCKING {
        if (cursor == 0) {
            peerReadFrames = 0;
            return;
        }
        const std::uint64_t written = std::max(bus.written(), cursor);
        if (peerReadFrames == 0) {
            peerLeastBehind = written;
            peerMostWritten = 0;
        }
        peerLeastBehind = std::min(peerLeastBehind, written - cursor);
        peerMostWritten = std::max(peerMostWritten, written - std::min(written, peerWritten));
        peerWritten = written;
        peerReadFrames += frames;
        if (peerReadFrames < static_cast<int>(FieldBusSlot::kRingSize / 2))
            return;
        if (peerLeastBehind > peerMostWritten)
            cursor += peerLeastBehind;
        peerReadFrames = 0;
    }

    // What the field holds of its input: the analysis, delays, splits, oversamplers, saturation, filters and limiter.
    void clearAudio() noexcept HBA_NONBLOCKING {
        stft.reset();
        subServo.reset(params.on(ParamId::subShield), params.choice(ParamId::subPolarity) == 1);
        for (auto* line : {&dryDelayL, &dryDelayR, &keyDelayL, &keyDelayR})
            for (int i = 0; i < stftSize; ++i)
                (*line)[static_cast<std::size_t>(i)] = 0.0;
        delayPos = 0;
        readingPeer = -1;
        for (int p = 0; p < kPeerBusCount; ++p) {
            const auto pu = static_cast<std::size_t>(p);
            peerSeenHb[pu] = FieldBusRegistry::instance().bus(p).heartbeat();
            peerIdleSamples[pu] = -peerQuietSamples();
        }
        mainLr4L.reset();
        mainLr4R.reset();
        keyLr4.reset();
        drySubApL.reset();
        drySubApR.reset();
        transSplit.reset();
        glueRmsSq = 0.0;
        wetOs2L.reset();
        wetOs2R.reset();
        wetOs4L.reset();
        wetOs4R.reset();
        dryOs2L.reset();
        dryOs2R.reset();
        dryOs4L.reset();
        dryOs4R.reset();
        keyOs2L.reset();
        keyOs2R.reset();
        keyOs4L.reset();
        keyOs4R.reset();
        satL.reset();
        satR.reset();
        wetSatPrevL = wetSatPrevR = 0.0;
        drySatPrevL = drySatPrevR = 0.0;
        keySatPrevL = keySatPrevR = 0.0;
        drivePreL.reset();
        drivePreR.reset();
        drivePostL.reset();
        drivePostR.reset();
        autoDrySq = 0.0;
        autoWetSq = 0.0;
        smAutoMakeup = 1.0;
        postSvfL.reset();
        postSvfR.reset();
        filterMix = filterOutputs(static_cast<FilterMode>(params.choice(ParamId::filterMode)));
        tiltL.reset();
        tiltR.reset();
        limiter.reset();
        audition.reset();
        controlCountdown = 0;
        keyIdleSamples = std::max(4096, static_cast<int>(std::llround(1.5 * sr)));
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        smForce = static_cast<double>(params[ParamId::force]);
        smParting = static_cast<double>(params[ParamId::parting]);
        smPartWidth = static_cast<double>(params[ParamId::partWidth]);
        smSensDb = static_cast<double>(params[ParamId::sensitivity]);
        smSubLock = static_cast<double>(params[ParamId::subLock]);
        smSubFreq = law::clampSubFreqHz(static_cast<double>(params[ParamId::subFreq]), sr);
        smSubPhaseDeg = static_cast<double>(params[ParamId::subPhaseDeg]);
        smSubDuck = static_cast<double>(params[ParamId::subDuck]);
        smSubGain = hba::dsp::dbToGain(static_cast<double>(params[ParamId::subGain]));
        smTransPunch = static_cast<double>(params[ParamId::transPunch]);
        smBodyGlue = static_cast<double>(params[ParamId::bodyGlue]);
        smDrive = static_cast<double>(params[ParamId::drive]);
        smDriveTone = static_cast<double>(params[ParamId::driveTone]);
        smAutoGain = static_cast<double>(params[ParamId::autoGain]);
        smDelta = params.on(ParamId::deltaListen) ? 1.0 : 0.0;
        smMonitorKey = params.on(ParamId::monitorTrigger) ? 1.0 : 0.0;
        keyOsActive = params.on(ParamId::monitorTrigger);
        smMix = static_cast<double>(params[ParamId::mix]);
        smFilterHz = law::clampFilterHz(static_cast<double>(params[ParamId::filterHz]), sr);
        smFilterRes = static_cast<double>(params[ParamId::filterRes]);
        smTiltDb = static_cast<double>(params[ParamId::toneTilt]);
        smWidth = static_cast<double>(params[ParamId::width]);
        smOutGain = hba::dsp::dbToGain(static_cast<double>(params[ParamId::outputGain]));
        cachedSubFreq = -1.0;
        cachedFilterHz = -1.0;
        cachedFilterRes = -1.0;
        cachedTiltDb = 1.0e9;
        cachedTransPunch = 1.0e9;
        cachedDrive = -1.0;
        cachedDriveTone = -1.0;
        for (auto& x : prevModSend)
            x = 0.0;
        freeSec = 0.0;
        modPlayback = {};
        internalBeat = 0.0;
        noteAgeSec = 0.0;
        noteAgeBeats = 0.0;
        releasePpq = -1.0;
        noteSeed = 0;
        prevGate = false;
        releaseSendBus();
        telemetry = {};
    }

    int latency() const noexcept HBA_NONBLOCKING {
        int osLat = 1; // 1x uses exact 1-sample ADAA2 alignment delay
        if (osFactor == 2)
            osLat = dryOs2L.latencySamples();
        else if (osFactor == 4)
            osLat = dryOs4L.latencySamples();
        return stftSize + osLat + limiter.latency();
    }

    // Exact 1-sample delay-aligned ADAA2 saturation (matches Adaa2's 1.0-sample group delay at osRate -> zero HF
    // comb!).
    static double runDriveSample(double x, double& prevX, double driveAmt, const law::TiltCoefs& cPre,
                                 const law::TiltCoefs& cPost, double gain, double invTanhGain,
                                 hba::dsp::Adaa2<hba::dsp::TanhShaper>& shaper, law::TiltState& preTilt,
                                 law::TiltState& postTilt) noexcept HBA_NONBLOCKING {
        const double xDel = prevX;
        prevX = x;
        if (driveAmt <= 1.0e-5) {
            shaper.prime(x, xDel);
            preTilt.reset();
            postTilt.reset();
            return xDel;
        }
        const double pre = preTilt.process(cPre, x);
        const double shaped = shaper.process(pre * gain) * invTanhGain;
        const double out = postTilt.process(cPost, shaped);
        return xDel + driveAmt * (out - xDel);
    }

    void followNotes(const MidiState& midi) noexcept HBA_NONBLOCKING {
        if (midi.noteOn) {
            noteAgeSec = 0.0;
            noteAgeBeats = 0.0;
            releasePpq = midi.gate ? -1.0 : 0.0; // a note can start here already let go
            ++noteSeed;
            controlCountdown = 0; // an envelope starts with its note
        }
        if (prevGate && !midi.gate)
            releasePpq = noteAgeBeats;
        prevGate = midi.gate;
    }

    void evalMods(const MidiState& midi, double ppqNow, ModValues& srcOut, ModSums& sumsOut) noexcept HBA_NONBLOCKING {
        srcOut[ModSource::off] = 0.0;
        srcOut[ModSource::keyEnv] = static_cast<double>(stft.keyEnv());
        srcOut[ModSource::collision] = static_cast<double>(stft.collisionPeak());
        srcOut[ModSource::phaseErr] = std::clamp(static_cast<double>(subServo.rawErrDeg()) / 180.0, -1.0, 1.0);
        srcOut[ModSource::centroid] = static_cast<double>(stft.centroid());
        srcOut[ModSource::flux] = static_cast<double>(stft.flux());
        srcOut[ModSource::wheel] = std::clamp(static_cast<double>(midi.wheel), 0.0, 1.0);
        srcOut[ModSource::pressure] = std::clamp(static_cast<double>(midi.pressure), 0.0, 1.0);
        srcOut[ModSource::note] = std::clamp((static_cast<double>(midi.lastNote) - 60.0) / 36.0, -1.0, 1.0);
        for (int m = 0; m < kMacroCount; ++m)
            srcOut[macroSource(m)] = static_cast<double>(params[macroParam(m)]);

        // Pass 1: evaluate routes using previous modulator sends + external/macro sources.
        for (int i = 0; i < kModCount; ++i)
            srcOut[modulatorSource(i)] = prevModSend[static_cast<std::size_t>(i)];

        ModSums preSums{};
        sumModRoutes(routes, srcOut, preSums);

        ModConfigs cfgs = modConfigs(params);
        for (int i = 0; i < kModCount; ++i) {
            auto& cfg = cfgs[static_cast<std::size_t>(i)];
            cfg.speed = preSums.read(modParam(i, ModField::speed), cfg.speed);
            cfg.swing = preSums.read(modParam(i, ModField::swing), cfg.swing);
            cfg.phaseDeg = hba::dsp::frac(preSums.read(modParam(i, ModField::phase), cfg.phaseDeg) / 360.0) * 360.0;
            cfg.depth = preSums.read(modParam(i, ModField::depth), cfg.depth);
            cfg.hz = preSums.read(modParam(i, ModField::hz), cfg.hz);
        }
        const double motionPlayed =
            std::clamp(preSums.read(ParamId::motion, static_cast<double>(params[ParamId::motion])), 0.0, 1.0);

        hba::dsp::LaneClock clock{};
        clock.hostPpq = ppqNow;
        clock.notePpq = noteAgeBeats;
        clock.freeSec = freeSec;
        clock.noteSec = noteAgeSec;
        clock.releasePpq = releasePpq;
        clock.seed = noteSeed;

        for (int i = 0; i < kModCount; ++i) {
            const auto iu = static_cast<std::size_t>(i);
            const double val = modPlayback[iu].send(cfgs, modCurves, i, clock, motionPlayed);
            const double ph = hba::dsp::resolveLanePhase(cfgs, i, clock);
            const auto lt = hba::dsp::resolveLaneTime(cfgs, i);
            srcOut[modulatorSource(i)] = val;
            prevModSend[iu] = val;
            telemetry.modOutputs[iu] = static_cast<float>(val);
            telemetry.modPhases[iu] = static_cast<float>(ph);
            telemetry.modTimes[iu] = lt;
            telemetry.modClocks[iu] = lt.mode == ModMode::freeRun      ? freeSec
                                      : lt.mode == ModMode::freeRetrig ? noteAgeSec
                                      : lt.mode == ModMode::sync       ? ppqNow
                                                                       : noteAgeBeats;
        }

        // Pass 2: sum all routes with fresh modulator outputs.
        sumModRoutes(routes, srcOut, sumsOut);
    }

    // Works out the matrix, two passes deep so that Mod 1..6 and Motion are modulated too, and every target it moves.
    void updateControl(const MidiState& midi, double ppqNow) noexcept HBA_NONBLOCKING {
        evalMods(midi, ppqNow, tick.sources, tick.sums);
        const auto read = [&](ParamId id, double lowest, double highest) noexcept HBA_NONBLOCKING {
            return std::clamp(tick.sums.read(id, static_cast<double>(params[id])), lowest, highest);
        };
        const auto gain = [&](ParamId id, double lowest) noexcept HBA_NONBLOCKING {
            return hba::dsp::dbToGain(read(id, lowest, 12.0));
        };
        const auto played = [&](ParamId id) noexcept HBA_NONBLOCKING {
            return tick.sums.read(id, static_cast<double>(params[id]));
        };
        const double dt = 1.0 / sr;

        auto& field = tick.field;
        field.force = std::clamp(played(ParamId::force) + 0.45 * read(ParamId::perfX, -1.0, 1.0), -1.0, 1.0);
        field.parting = std::clamp(played(ParamId::parting) + 0.45 * read(ParamId::perfY, -1.0, 1.0), 0.0, 1.0);
        field.partWidth = read(ParamId::partWidth, 0.0, 2.0);
        field.sensitivityDb = read(ParamId::sensitivity, -36.0, 24.0);
        field.attackMs = read(ParamId::attackMs, 0.5, 80.0);
        field.releaseMs = read(ParamId::releaseMs, 15.0, 600.0);
        field.spread = read(ParamId::spread, 0.0, 1.0);
        field.focusLowHz = law::clampFocusLowHz(played(ParamId::focusLowHz), sr);
        field.focusHighHz = law::clampFocusHighHz(field.focusLowHz, played(ParamId::focusHighHz), sr);
        field.keyTiltDb = read(ParamId::keyTilt, -6.0, 6.0);
        field.partMode = static_cast<PartMode>(params.choice(ParamId::partMode));
        field.partFreqHz = read(ParamId::partFreqHz, 120.0, 4000.0);
        field.partSlope = read(ParamId::partSlope, 0.0, 1.0);
        field.magnetHarm = read(ParamId::magnetHarm, 0.0, 1.0);
        field.magnetGlue = read(ParamId::magnetGlue, 0.0, 1.0);
        field.duckFloorDb = read(ParamId::duckFloorDb, -36.0, 0.0);
        field.attractCeilDb = read(ParamId::attractCeilDb, 0.0, 12.0);
        field.stereoLink = read(ParamId::stereoLink, 0.0, 1.0);
        field.stnFocus = read(ParamId::stnFocus, 0.0, 1.0);
        field.sineWeight = read(ParamId::sineWeight, 0.0, 1.0);
        field.transWeight = read(ParamId::transWeight, 0.0, 1.0);
        field.noiseWeight = read(ParamId::noiseWeight, 0.0, 1.0);
        field.sineGainLin = gain(ParamId::sineGain, -12.0);
        field.transGainLin = gain(ParamId::transGain, -12.0);
        field.noiseGainLin = gain(ParamId::noiseGain, -12.0);

        tick.mix = read(ParamId::mix, 0.0, 1.0);
        tick.subLock = read(ParamId::subLock, 0.0, 1.0);
        tick.subFreq = law::clampSubFreqHz(played(ParamId::subFreq), sr);
        tick.subPhaseDeg = read(ParamId::subPhaseDeg, -180.0, 180.0);
        tick.subDuck = read(ParamId::subDuck, 0.0, 1.0);
        tick.subGain = gain(ParamId::subGain, -12.0);
        tick.servoCorrAlpha = hba::dsp::onePoleCoef(read(ParamId::phaseSpeed, 10.0, 250.0) * 0.001, dt);
        tick.servoDuckRel = hba::dsp::onePoleCoef(read(ParamId::subDuckRelMs, 15.0, 400.0) * 0.001, dt);
        tick.phaseConf = read(ParamId::phaseConf, 0.0, 1.0);
        tick.transPunch = read(ParamId::transPunch, -1.0, 1.0);
        tick.bodyGlue = read(ParamId::bodyGlue, 0.0, 1.0);
        tick.drive = read(ParamId::drive, 0.0, 1.0);
        tick.driveTone = read(ParamId::driveTone, 0.0, 1.0);
        tick.autoGain = read(ParamId::autoGain, 0.0, 1.0);
        tick.filterHz = law::clampFilterHz(played(ParamId::filterHz), sr);
        tick.filterRes = read(ParamId::filterRes, 0.0, 0.90);
        tick.tiltDb = read(ParamId::toneTilt, -12.0, 12.0);
        tick.width = read(ParamId::width, 0.0, 2.0);
        tick.outGain = gain(ParamId::outputGain, -24.0);
    }
};

Engine::Engine(EngineUse use) : impl_(std::make_unique<Impl>(use)) {}
Engine::~Engine() = default;
Engine::Engine(Engine&&) noexcept = default;
Engine& Engine::operator=(Engine&&) noexcept = default;

void Engine::prepare(double sampleRate, int) { impl_->prepare(sampleRate); }

void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearAudio(); }

void Engine::setParams(const Params& params) noexcept HBA_NONBLOCKING {
    // Freeze stftSize and osFactor during process() so host latency & bypass dryDelay_ never desync on the audio
    // thread; quality / FFT / oversampling changes take effect atomically in prepare().
    impl_->params = params;
}

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }

void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->modCurves = curves; }

int Engine::latencySamples() const noexcept HBA_NONBLOCKING { return impl_->latency(); }

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    if (params.choice(ParamId::auditionScene) != static_cast<int>(AuditionScene::off) ||
        (params.on(ParamId::monitorTrigger) &&
         params.choice(ParamId::triggerSource) >= static_cast<int>(TriggerSource::peer1)))
        return std::numeric_limits<double>::infinity();

    const auto reach = [&](ParamId id, bool highest) {
        const double base = static_cast<double>(params[id]);
        const auto dest = modDestFor(id);
        if (!dest)
            return base;
        double lo = 0.0, hi = 0.0;
        for (const auto& route : routes) {
            if (!route.active() || route.dest != *dest)
                continue;
            double yLo = modSourceInfo(route.source).bipolar ? -1.0 : 0.0;
            double yHi = 1.0;
            const int n = std::clamp(route.map.count, 0, kMaxMapPoints);
            for (int i = 0; i < n; ++i) {
                const double y = static_cast<double>(route.map.points[static_cast<std::size_t>(i)].y);
                yLo = i == 0 ? y : std::min(yLo, y);
                yHi = i == 0 ? y : std::max(yHi, y);
            }
            const double amount = static_cast<double>(route.amount);
            lo += std::min(yLo * amount, yHi * amount);
            hi += std::max(yLo * amount, yHi * amount);
        }
        return applyMod(*dest, base, highest ? hi : lo);
    };
    const auto liftDb = [](double gain) { return 20.0 * std::log10(std::max(gain, 1.0)); };

    // What the chain can lift a full-scale input by ahead of its rings, every stage at its top: the field's trims
    // and attraction, its parting (+7.2 dB at full width) and harmonics (+7 dB), the sub gain, the transient punch,
    // the drive's small-signal gain (its tone tilts net under 1 dB), the auto makeup, the tilt, the width and the
    // output.
    const double trimDb = std::max(
        {reach(ParamId::sineGain, true), reach(ParamId::transGain, true), reach(ParamId::noiseGain, true), 0.0});
    const double fieldDb = trimDb + std::max(0.0, reach(ParamId::attractCeilDb, true)) + 14.2;
    const double drive = std::clamp(reach(ParamId::drive, true), 0.0, 1.0);
    const double driveGain = 1.0 + 4.5 * drive * drive;
    const double driveDb = liftDb(1.0 + drive * (driveGain / std::tanh(driveGain) - 1.0)) + 1.0;
    const double tiltDb =
        0.5 * std::max(std::abs(reach(ParamId::toneTilt, true)), std::abs(reach(ParamId::toneTilt, false)));
    const double totalLiftDb = fieldDb + std::max(0.0, reach(ParamId::subGain, true)) +
                               9.0 * std::max(0.0, reach(ParamId::transPunch, true)) + driveDb +
                               liftDb(1.0 + 1.2 * std::max(0.0, reach(ParamId::autoGain, true))) + tiltDb +
                               liftDb(reach(ParamId::width, true)) + std::max(0.0, reach(ParamId::outputGain, true));
    // Time constants from there down to -90 dBFS.
    const double nepers = (90.0 + totalLiftDb) / 20.0 * std::log(10.0);

    const double sr = impl_->sr;
    // A sample sits in the analysis window for one frame past the latency, which already holds the other.
    const double frameSeconds = static_cast<double>(impl_->latency() + impl_->stftSize) / sr;
    // The LR4 sub split doubles its pole pair (time constant sqrt(2)/w), so its ring carries a t*e^(-t/tau)
    // envelope.
    const double subTau = std::sqrt(2.0) / (kTwoPi * law::clampSubFreqHz(reach(ParamId::subFreq, false), sr));
    const double subRing = subTau * (nepers + std::log(nepers) + 2.0);
    // Locking or trimming turns the sub through the Hilbert branches, whose lowest all-pass pole rings longest. A
    // step into an all-pass leaves twice itself on that pole, and each faster section of the cascade lifts it by
    // (p + lowest) / (p - lowest).
    const bool servoTurns = reach(ParamId::subLock, true) > 1.0e-4 ||
                            std::abs(reach(ParamId::subPhaseDeg, true)) > 1.0e-3 ||
                            std::abs(reach(ParamId::subPhaseDeg, false)) > 1.0e-3;
    const double lowestPoleHz = *std::min_element(law::kHilbertPolesI.begin(), law::kHilbertPolesI.end());
    double servoPeak = 2.0;
    for (const double pole : law::kHilbertPolesI)
        if (pole > lowestPoleHz)
            servoPeak *= (pole + lowestPoleHz) / (pole - lowestPoleHz);
    const double servoRing = servoTurns ? (nepers + std::log(servoPeak)) / (kTwoPi * lowestPoleHz) : 0.0;
    // The post SVF rings at its corner with an envelope of time constant 2Q/w0, from a peak up to Q times its input.
    const double q = law::filterQFromRes(reach(ParamId::filterRes, true));
    const double w0 = kTwoPi * law::clampFilterHz(reach(ParamId::filterHz, false), sr);
    const double filterRing = 2.0 * q / w0 * (nepers + std::log(std::max(q, 1.0)));
    // The tilts and the oversampler's half-bands settle within this.
    constexpr double kGuardSeconds = 0.05;
    return frameSeconds + subRing + servoRing + filterRing + kGuardSeconds;
}

double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sr; }

const EngineTelemetry& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

void Engine::process(const float* inL, const float* inR, float* outL, float* outR, int numSamples,
                     const TransportState& transport, const MidiState& midi, const float* scL,
                     const float* scR) noexcept HBA_NONBLOCKING {
    const hba::dsp::ScopedFlushDenormals denormFlush;
    if (numSamples <= 0 || outL == nullptr)
        return;

    const double sr = impl_->sr;
    const double dt = 1.0 / sr;
    const double bpm = std::isfinite(transport.bpm) ? std::clamp(transport.bpm, kMinBpm, kMaxBpm) : 128.0;
    const auto scene = static_cast<AuditionScene>(impl_->params.choice(ParamId::auditionScene));
    const auto trigSrc = static_cast<TriggerSource>(impl_->params.choice(ParamId::triggerSource));
    const hba::dsp::SvfMix filterTarget =
        filterOutputs(static_cast<FilterMode>(impl_->params.choice(ParamId::filterMode)));
    const int sendBusChoice = impl_->params.choice(ParamId::peerSendBus);
    const int peerRoleChoice = impl_->params.choice(ParamId::peerRole);
    const bool subShieldOn = impl_->params.on(ParamId::subShield);
    const bool subInvert = impl_->params.choice(ParamId::subPolarity) == 1;
    const bool deltaOn = impl_->params.on(ParamId::deltaListen);
    const bool limitOn = impl_->params.on(ParamId::limit);
    const bool monitorKey = impl_->params.on(ParamId::monitorTrigger);

    const double ceilingLin =
        hba::dsp::dbToGain(std::clamp(static_cast<double>(impl_->params[ParamId::ceiling]), -6.0, 0.0));
    impl_->followNotes(midi);

    const double smoothAlpha = impl_->smoothAlpha;
    const double glueAtk = impl_->glueAtk;
    const double glueRel = impl_->glueRel;
    const double autoAlpha = impl_->autoAlpha;
    const double osRate = sr * static_cast<double>(impl_->osFactor);
    const int delayMask = impl_->stftSize - 1;
    const int maxPeerStale = impl_->peerQuietSamples();

    const auto& tick = impl_->tick;
    ForceFieldFrameParams fp = tick.field;

    // The host's position counts only while it plays; otherwise internalBeat runs on.
    const bool useHostPpq = transport.hasPpq && transport.playing && std::isfinite(transport.ppq);
    const double beatsPerSample = (bpm / 60.0) * dt;

    float inPeakL = 0.0f, inPeakR = 0.0f;
    float keyPeakL = 0.0f, keyPeakR = 0.0f;
    float outPeakL = 0.0f, outPeakR = 0.0f;
    double outRmsAcc = 0.0;
    double minCompGain = 1.0;
    double minLimGain = 1.0;

    int offset = 0;
    while (offset < numSamples) {
        const int chunk = std::min(numSamples - offset, kMaxBlockScratch);

        // Read per-bus Field Bus peer audio if TriggerSource == Peer 1..4 and Audition is Off.
        bool peerHasAudio = false;
        const bool onPeerBus = impl_->onPeerBus && scene == AuditionScene::off;
        const int busIdx = onPeerBus ? static_cast<int>(trigSrc) - static_cast<int>(TriggerSource::peer1) : -1;
        // A bus taken up again after a gap is read from what it holds now, not from where it was left, and only while
        // its sender plays, which is watched on every bus.
        if (busIdx >= 0 && busIdx != impl_->readingPeer) {
            const auto bu = static_cast<std::size_t>(busIdx);
            impl_->peerReadCursor[bu] = 0;
            impl_->peerReadHb[bu] = impl_->peerSeenHb[bu];
            impl_->peerStaleSamples[bu] = impl_->peerIdleSamples[bu];
            impl_->peerReadFrames = 0;
        }
        impl_->readingPeer = busIdx;
        if (busIdx >= 0) {
            const auto bu = static_cast<std::size_t>(busIdx);
            const auto& bus = FieldBusRegistry::instance().bus(busIdx);
            peerHasAudio =
                bus.readAudio(impl_->peerKeyL.data(), impl_->peerKeyR.data(), chunk, impl_->peerReadCursor[bu],
                              impl_->peerReadHb[bu], impl_->peerStaleSamples[bu], maxPeerStale);
            impl_->skipPeerGap(bus, impl_->peerReadCursor[bu], chunk);
        }

        // Publish raw Main audio to Field Bus if peerSendBus != Off.
        const int wantSendBus = (sendBusChoice > 0 && onPeerBus && inL != nullptr) ? (sendBusChoice - 1) : -1;
        if (impl_->activeSendBus >= 0 && impl_->activeSendBus != wantSendBus)
            impl_->releaseSendBus();
        if (wantSendBus >= 0) {
            const float* srcR = (inR != nullptr) ? inR : inL;
            double busSq = 0.0;
            for (int i = 0; i < chunk; ++i) {
                const float l = std::isfinite(inL[offset + i]) ? inL[offset + i] : 0.0f;
                const float r = std::isfinite(srcR[offset + i]) ? srcR[offset + i] : 0.0f;
                busSq += 0.5 * (static_cast<double>(l) * l + static_cast<double>(r) * r);
            }
            const float busRms = static_cast<float>(std::sqrt(busSq / static_cast<double>(chunk)));
            impl_->activeSendBus = wantSendBus;
            FieldBusRegistry::instance()
                .bus(wantSendBus)
                .publishAudio(inL + offset, srcR + offset, chunk, peerRoleChoice, busRms, impl_->peerSenderId);
        }

        for (int i = 0; i < chunk; ++i) {
            const int idx = offset + i;
            const double beatNow =
                useHostPpq ? transport.ppq + static_cast<double>(idx) * beatsPerSample : impl_->internalBeat;

            if (impl_->controlCountdown <= 0) {
                impl_->updateControl(midi, beatNow);
                fp = tick.field;
                impl_->controlCountdown = kControlInterval;
            }
            --impl_->controlCountdown;
            impl_->freeSec += dt;
            impl_->internalBeat += beatsPerSample;
            impl_->noteAgeSec += dt;
            impl_->noteAgeBeats += beatsPerSample;

            impl_->smForce += smoothAlpha * (tick.field.force - impl_->smForce);
            impl_->smParting += smoothAlpha * (tick.field.parting - impl_->smParting);
            impl_->smPartWidth += smoothAlpha * (tick.field.partWidth - impl_->smPartWidth);
            impl_->smSensDb += smoothAlpha * (tick.field.sensitivityDb - impl_->smSensDb);
            impl_->smSubLock += smoothAlpha * (tick.subLock - impl_->smSubLock);
            impl_->smSubFreq += smoothAlpha * (tick.subFreq - impl_->smSubFreq);
            impl_->smSubPhaseDeg += smoothAlpha * (tick.subPhaseDeg - impl_->smSubPhaseDeg);
            impl_->smSubDuck += smoothAlpha * (tick.subDuck - impl_->smSubDuck);
            impl_->smSubGain += smoothAlpha * (tick.subGain - impl_->smSubGain);
            impl_->smTransPunch += smoothAlpha * (tick.transPunch - impl_->smTransPunch);
            impl_->smBodyGlue += smoothAlpha * (tick.bodyGlue - impl_->smBodyGlue);
            impl_->smDrive += smoothAlpha * (tick.drive - impl_->smDrive);
            impl_->smDriveTone += smoothAlpha * (tick.driveTone - impl_->smDriveTone);
            impl_->smAutoGain += smoothAlpha * (tick.autoGain - impl_->smAutoGain);
            impl_->smDelta += smoothAlpha * ((deltaOn ? 1.0 : 0.0) - impl_->smDelta);
            impl_->smMonitorKey += smoothAlpha * ((monitorKey ? 1.0 : 0.0) - impl_->smMonitorKey);
            impl_->smMix += smoothAlpha * (tick.mix - impl_->smMix);
            impl_->smFilterHz += smoothAlpha * (tick.filterHz - impl_->smFilterHz);
            impl_->smFilterRes += smoothAlpha * (tick.filterRes - impl_->smFilterRes);
            impl_->smTiltDb += smoothAlpha * (tick.tiltDb - impl_->smTiltDb);
            impl_->smWidth += smoothAlpha * (tick.width - impl_->smWidth);
            impl_->smOutGain += smoothAlpha * (tick.outGain - impl_->smOutGain);

            // Fetch Main & Key stereo inputs (sanitize non-finite right channel to 0.0f, never L!).
            float mL = 0.0f, mR = 0.0f, kL = 0.0f, kR = 0.0f;
            if (scene != AuditionScene::off) {
                impl_->audition.processSample(scene, beatNow, bpm, mL, mR, kL, kR);
                if (inL != nullptr) {
                    const float hL = std::isfinite(inL[idx]) ? inL[idx] : 0.0f;
                    const float hR = (inR != nullptr) ? (std::isfinite(inR[idx]) ? inR[idx] : 0.0f) : hL;
                    mL += hL;
                    mR += hR;
                }
            } else {
                if (inL != nullptr) {
                    mL = std::isfinite(inL[idx]) ? inL[idx] : 0.0f;
                    mR = (inR != nullptr) ? (std::isfinite(inR[idx]) ? inR[idx] : 0.0f) : mL;
                }
                if (trigSrc == TriggerSource::self) {
                    kL = mL;
                    kR = mR;
                } else if (trigSrc == TriggerSource::sidechain) {
                    if (scL != nullptr) {
                        kL = std::isfinite(scL[idx]) ? scL[idx] : 0.0f;
                        kR = (scR != nullptr) ? (std::isfinite(scR[idx]) ? scR[idx] : 0.0f) : kL;
                    }
                } else if (peerHasAudio) {
                    const auto iu = static_cast<std::size_t>(i);
                    kL = std::isfinite(impl_->peerKeyL[iu]) ? impl_->peerKeyL[iu] : 0.0f;
                    kR = std::isfinite(impl_->peerKeyR[iu]) ? impl_->peerKeyR[iu] : 0.0f;
                }
            }

            inPeakL = std::max(inPeakL, std::abs(mL));
            inPeakR = std::max(inPeakR, std::abs(mR));
            keyPeakL = std::max(keyPeakL, std::abs(kL));
            keyPeakR = std::max(keyPeakR, std::abs(kR));

            // Exact stftSize-sample delay lines aligning Dry Main & Key to STFT output.
            const auto dp = static_cast<std::size_t>(impl_->delayPos);
            const double dryRawL = impl_->dryDelayL[dp];
            const double dryRawR = impl_->dryDelayR[dp];
            const double delKeyL = impl_->keyDelayL[dp];
            const double delKeyR = impl_->keyDelayR[dp];
            impl_->dryDelayL[dp] = static_cast<double>(mL);
            impl_->dryDelayR[dp] = static_cast<double>(mR);
            impl_->keyDelayL[dp] = static_cast<double>(kL);
            impl_->keyDelayR[dp] = static_cast<double>(kR);
            impl_->delayPos = (impl_->delayPos + 1) & delayMask;

            // Stage 1: 24-Band Bark Acoustic Force-Field + Stereo-Azimuth Spectral Parting STFT.
            fp.force = impl_->smForce;
            fp.parting = impl_->smParting;
            fp.partWidth = impl_->smPartWidth;
            fp.sensitivityDb = impl_->smSensDb;

            float fieldLf = 0.0f, fieldRf = 0.0f;
            impl_->stft.processSample(mL, mR, kL, kR, fp, fieldLf, fieldRf);

            // Stage 2: Exact Bilinear LR4 Sub Crossover at subFreq (with matched Lr4Allpass on Dry!).
            if (std::abs(impl_->smSubFreq - impl_->cachedSubFreq) > 1.0e-5) {
                impl_->cachedSubFreq = impl_->smSubFreq;
                impl_->cachedSubCoefs = hba::dsp::butterworth(impl_->smSubFreq, sr);
            }
            const auto& cSub = impl_->cachedSubCoefs;
            double mainSubL = 0.0, mainHighL = 0.0;
            double mainSubR = 0.0, mainHighR = 0.0;
            double keySubMono = 0.0, keyHighMono = 0.0;
            const double keyRawMono = 0.5 * (delKeyL + delKeyR);
            impl_->mainLr4L.process(cSub, static_cast<double>(fieldLf), mainSubL, mainHighL);
            impl_->mainLr4R.process(cSub, static_cast<double>(fieldRf), mainSubR, mainHighR);
            impl_->keyLr4.process(cSub, keyRawMono, keySubMono, keyHighMono);

            const double dryApL = impl_->drySubApL.process(cSub, dryRawL);
            const double dryApR = impl_->drySubApR.process(cSub, dryRawR);

            // Stage 3: 0-Degree Adaptive Kick-Sub Phase-Lock Servo locking directly against RAW PDC-aligned Key!
            impl_->subServo.processSample(mainSubL, mainSubR, keyRawMono, keySubMono, impl_->smSubLock,
                                          impl_->smSubPhaseDeg, subInvert, tick.servoCorrAlpha, tick.phaseConf,
                                          impl_->smSubDuck, tick.servoDuckRel, subShieldOn, impl_->smSubGain);

            double wetL = mainSubL + mainHighL;
            double wetR = mainSubR + mainHighR;

            // Stage 4: Unity-Sum Transient Punch & C^1-Smooth RMS Body Glue (zero threshold step!).
            if (std::abs(impl_->smTransPunch) > 1.0e-4 || impl_->smBodyGlue > 1.0e-4) {
                double tL = 0.0, tR = 0.0, bL = 0.0, bR = 0.0;
                impl_->transSplit.process(wetL, wetR, 1.0, 0.55, tL, tR, bL, bR);
                if (std::abs(impl_->smTransPunch - impl_->cachedTransPunch) > 1.0e-6) {
                    impl_->cachedTransPunch = impl_->smTransPunch;
                    impl_->cachedTransGain = hba::dsp::dbToGain(impl_->smTransPunch * 9.0);
                }
                tL *= impl_->cachedTransGain;
                tR *= impl_->cachedTransGain;

                if (impl_->smBodyGlue > 1.0e-4) {
                    const double bPow = 0.5 * (bL * bL + bR * bR);
                    impl_->glueRmsSq += (bPow > impl_->glueRmsSq ? glueAtk : glueRel) * (bPow - impl_->glueRmsSq);
                    const double bRms = std::sqrt(std::max(impl_->glueRmsSq, 0.0));
                    const double thresh = 0.22 - 0.12 * impl_->smBodyGlue;
                    const double over = bRms / std::max(thresh, 1.0e-4);
                    if (over > 1.00001) {
                        const double comp = std::pow(over, -0.45 * impl_->smBodyGlue);
                        // Continuous makeup: 1.0 at comp==1.0, smoothly restoring ~half the GR as comp drops!
                        const double g = std::pow(comp, 0.55);
                        bL *= g;
                        bR *= g;
                        minCompGain = std::min(minCompGain, comp);
                    }
                }
                wetL = tL + bL;
                wetR = tR + bR;
            } else {
                double tL = 0.0, tR = 0.0, bL = 0.0, bR = 0.0;
                impl_->transSplit.process(wetL, wetR, 0.0, 0.55, tL, tR, bL, bR);
            }

            // Stage 5: Matched HIIR 1x/2x/4x Oversampled ADAA2 Saturation with exact 1-sample osRate delay parity
            // across Wet, Dry, AND Monitor Key!
            if (impl_->smDrive > 1.0e-5 && (std::abs(impl_->smDrive - impl_->cachedDrive) > 1.0e-6 ||
                                            std::abs(impl_->smDriveTone - impl_->cachedDriveTone) > 1.0e-6)) {
                impl_->cachedDrive = impl_->smDrive;
                impl_->cachedDriveTone = impl_->smDriveTone;
                const double tiltDb = (impl_->smDriveTone - 0.5) * 10.0;
                impl_->cachedDrivePre = law::TiltCoefs::make(tiltDb, osRate);
                impl_->cachedDrivePost = law::TiltCoefs::make(-0.65 * tiltDb, osRate);
                impl_->cachedDriveGain = 1.0 + 4.5 * impl_->smDrive * impl_->smDrive;
                impl_->cachedDriveInvTanh = 1.0 / std::tanh(impl_->cachedDriveGain);
            }
            const bool runKeyOs = monitorKey || impl_->smMonitorKey > 1.0e-5;
            if (!runKeyOs && impl_->keyOsActive) {
                impl_->keyOs2L.reset();
                impl_->keyOs2R.reset();
                impl_->keyOs4L.reset();
                impl_->keyOs4R.reset();
                impl_->keySatPrevL = impl_->keySatPrevR = 0.0;
                impl_->smMonitorKey = 0.0;
                impl_->keyOsActive = false;
            } else if (runKeyOs) {
                impl_->keyOsActive = true;
            }
            double dryAlignedL = dryApL;
            double dryAlignedR = dryApR;
            double keyAlignedL = 0.0;
            double keyAlignedR = 0.0;
            if (impl_->osFactor == 1) {
                wetL = Impl::runDriveSample(wetL, impl_->wetSatPrevL, impl_->smDrive, impl_->cachedDrivePre,
                                            impl_->cachedDrivePost, impl_->cachedDriveGain, impl_->cachedDriveInvTanh,
                                            impl_->satL, impl_->drivePreL, impl_->drivePostL);
                wetR = Impl::runDriveSample(wetR, impl_->wetSatPrevR, impl_->smDrive, impl_->cachedDrivePre,
                                            impl_->cachedDrivePost, impl_->cachedDriveGain, impl_->cachedDriveInvTanh,
                                            impl_->satR, impl_->drivePreR, impl_->drivePostR);
                dryAlignedL = impl_->drySatPrevL;
                impl_->drySatPrevL = dryApL;
                dryAlignedR = impl_->drySatPrevR;
                impl_->drySatPrevR = dryApR;
                if (runKeyOs) {
                    keyAlignedL = impl_->keySatPrevL;
                    impl_->keySatPrevL = delKeyL;
                    keyAlignedR = impl_->keySatPrevR;
                    impl_->keySatPrevR = delKeyR;
                }
            } else if (impl_->osFactor == 2) {
                std::array<float, 2> wBufL{}, wBufR{}, dBufL{}, dBufR{};
                impl_->wetOs2L.up(static_cast<float>(wetL), wBufL.data());
                impl_->wetOs2R.up(static_cast<float>(wetR), wBufR.data());
                impl_->dryOs2L.up(static_cast<float>(dryApL), dBufL.data());
                impl_->dryOs2R.up(static_cast<float>(dryApR), dBufR.data());
                for (int k = 0; k < 2; ++k) {
                    const auto ku = static_cast<std::size_t>(k);
                    wBufL[ku] = static_cast<float>(Impl::runDriveSample(
                        static_cast<double>(wBufL[ku]), impl_->wetSatPrevL, impl_->smDrive, impl_->cachedDrivePre,
                        impl_->cachedDrivePost, impl_->cachedDriveGain, impl_->cachedDriveInvTanh, impl_->satL,
                        impl_->drivePreL, impl_->drivePostL));
                    wBufR[ku] = static_cast<float>(Impl::runDriveSample(
                        static_cast<double>(wBufR[ku]), impl_->wetSatPrevR, impl_->smDrive, impl_->cachedDrivePre,
                        impl_->cachedDrivePost, impl_->cachedDriveGain, impl_->cachedDriveInvTanh, impl_->satR,
                        impl_->drivePreR, impl_->drivePostR));
                    const double dL = static_cast<double>(dBufL[ku]);
                    dBufL[ku] = static_cast<float>(impl_->drySatPrevL);
                    impl_->drySatPrevL = dL;
                    const double dR = static_cast<double>(dBufR[ku]);
                    dBufR[ku] = static_cast<float>(impl_->drySatPrevR);
                    impl_->drySatPrevR = dR;
                }
                wetL = static_cast<double>(impl_->wetOs2L.down(wBufL.data()));
                wetR = static_cast<double>(impl_->wetOs2R.down(wBufR.data()));
                dryAlignedL = static_cast<double>(impl_->dryOs2L.down(dBufL.data()));
                dryAlignedR = static_cast<double>(impl_->dryOs2R.down(dBufR.data()));
                if (runKeyOs) {
                    std::array<float, 2> kBufL{}, kBufR{};
                    impl_->keyOs2L.up(static_cast<float>(delKeyL), kBufL.data());
                    impl_->keyOs2R.up(static_cast<float>(delKeyR), kBufR.data());
                    for (int k = 0; k < 2; ++k) {
                        const auto ku = static_cast<std::size_t>(k);
                        const double kL_os = static_cast<double>(kBufL[ku]);
                        kBufL[ku] = static_cast<float>(impl_->keySatPrevL);
                        impl_->keySatPrevL = kL_os;
                        const double kR_os = static_cast<double>(kBufR[ku]);
                        kBufR[ku] = static_cast<float>(impl_->keySatPrevR);
                        impl_->keySatPrevR = kR_os;
                    }
                    keyAlignedL = static_cast<double>(impl_->keyOs2L.down(kBufL.data()));
                    keyAlignedR = static_cast<double>(impl_->keyOs2R.down(kBufR.data()));
                }
            } else {
                std::array<float, 4> wBufL{}, wBufR{}, dBufL{}, dBufR{};
                impl_->wetOs4L.up(static_cast<float>(wetL), wBufL.data());
                impl_->wetOs4R.up(static_cast<float>(wetR), wBufR.data());
                impl_->dryOs4L.up(static_cast<float>(dryApL), dBufL.data());
                impl_->dryOs4R.up(static_cast<float>(dryApR), dBufR.data());
                for (int k = 0; k < 4; ++k) {
                    const auto ku = static_cast<std::size_t>(k);
                    wBufL[ku] = static_cast<float>(Impl::runDriveSample(
                        static_cast<double>(wBufL[ku]), impl_->wetSatPrevL, impl_->smDrive, impl_->cachedDrivePre,
                        impl_->cachedDrivePost, impl_->cachedDriveGain, impl_->cachedDriveInvTanh, impl_->satL,
                        impl_->drivePreL, impl_->drivePostL));
                    wBufR[ku] = static_cast<float>(Impl::runDriveSample(
                        static_cast<double>(wBufR[ku]), impl_->wetSatPrevR, impl_->smDrive, impl_->cachedDrivePre,
                        impl_->cachedDrivePost, impl_->cachedDriveGain, impl_->cachedDriveInvTanh, impl_->satR,
                        impl_->drivePreR, impl_->drivePostR));
                    const double dL = static_cast<double>(dBufL[ku]);
                    dBufL[ku] = static_cast<float>(impl_->drySatPrevL);
                    impl_->drySatPrevL = dL;
                    const double dR = static_cast<double>(dBufR[ku]);
                    dBufR[ku] = static_cast<float>(impl_->drySatPrevR);
                    impl_->drySatPrevR = dR;
                }
                wetL = static_cast<double>(impl_->wetOs4L.down(wBufL.data()));
                wetR = static_cast<double>(impl_->wetOs4R.down(wBufR.data()));
                dryAlignedL = static_cast<double>(impl_->dryOs4L.down(dBufL.data()));
                dryAlignedR = static_cast<double>(impl_->dryOs4R.down(dBufR.data()));
                if (runKeyOs) {
                    std::array<float, 4> kBufL{}, kBufR{};
                    impl_->keyOs4L.up(static_cast<float>(delKeyL), kBufL.data());
                    impl_->keyOs4R.up(static_cast<float>(delKeyR), kBufR.data());
                    for (int k = 0; k < 4; ++k) {
                        const auto ku = static_cast<std::size_t>(k);
                        const double kL_os = static_cast<double>(kBufL[ku]);
                        kBufL[ku] = static_cast<float>(impl_->keySatPrevL);
                        impl_->keySatPrevL = kL_os;
                        const double kR_os = static_cast<double>(kBufR[ku]);
                        kBufR[ku] = static_cast<float>(impl_->keySatPrevR);
                        impl_->keySatPrevR = kR_os;
                    }
                    keyAlignedL = static_cast<double>(impl_->keyOs4L.down(kBufL.data()));
                    keyAlignedR = static_cast<double>(impl_->keyOs4R.down(kBufR.data()));
                }
            }

            // Stage 6: C^inf Noise-Floored Auto Makeup Gain (zero hard gate step, excluded from pure Delta!).
            const double dPow = 0.5 * (dryAlignedL * dryAlignedL + dryAlignedR * dryAlignedR);
            const double wPow = 0.5 * (wetL * wetL + wetR * wetR);
            impl_->autoDrySq += autoAlpha * (dPow - impl_->autoDrySq);
            impl_->autoWetSq += autoAlpha * (wPow - impl_->autoWetSq);
            constexpr double kAutoFloor = 1.0e-6;
            const double ratio = std::sqrt((impl_->autoDrySq + kAutoFloor) / (impl_->autoWetSq + kAutoFloor));
            const double targetMakeup = 1.0 + impl_->smAutoGain * (std::clamp(ratio, 0.50, 2.20) - 1.0);
            impl_->smAutoMakeup += autoAlpha * (targetMakeup - impl_->smAutoMakeup);

            const double wetMadeL = wetL * impl_->smAutoMakeup;
            const double wetMadeR = wetR * impl_->smAutoMakeup;

            // Stage 7: Exact Phase-Aligned Dry/Wet Mix & Honest Post-Mix Delta Listen (smMix * (wet - dry))!
            const double mixedL = dryAlignedL + impl_->smMix * (wetMadeL - dryAlignedL);
            const double mixedR = dryAlignedR + impl_->smMix * (wetMadeR - dryAlignedR);
            const double pureDeltaL = impl_->smMix * (wetL - dryAlignedL);
            const double pureDeltaR = impl_->smMix * (wetR - dryAlignedR);

            double sigL = mixedL + impl_->smDelta * (pureDeltaL - mixedL);
            double sigR = mixedR + impl_->smDelta * (pureDeltaR - mixedR);

            // Stage 8: Master Post-Chain (exact Bilinear SVF always active -> zero 19.5 kHz bypass click!).
            if (std::abs(impl_->smFilterHz - impl_->cachedFilterHz) > 1.0e-4 ||
                std::abs(impl_->smFilterRes - impl_->cachedFilterRes) > 1.0e-6) {
                impl_->cachedFilterHz = impl_->smFilterHz;
                impl_->cachedFilterRes = impl_->smFilterRes;
                const double q = law::filterQFromRes(impl_->smFilterRes);
                impl_->cachedFilterCoefs = hba::dsp::SvfCoefs::make(impl_->smFilterHz, q, sr);
            }
            const auto& cF = impl_->cachedFilterCoefs;
            impl_->filterMix = fadeStep(impl_->filterMix, filterTarget, smoothAlpha);
            const hba::dsp::SvfMix filterMix{impl_->filterMix.m0, impl_->filterMix.m1 * cF.k, impl_->filterMix.m2};
            sigL = impl_->postSvfL.mixed(cF, sigL, filterMix);
            sigR = impl_->postSvfR.mixed(cF, sigR, filterMix);

            if (std::abs(impl_->smTiltDb) > 1.0e-4) {
                if (std::abs(impl_->smTiltDb - impl_->cachedTiltDb) > 1.0e-5) {
                    impl_->cachedTiltDb = impl_->smTiltDb;
                    impl_->cachedTiltCoefs = law::TiltCoefs::make(impl_->smTiltDb, sr);
                }
                sigL = impl_->tiltL.process(impl_->cachedTiltCoefs, sigL);
                sigR = impl_->tiltR.process(impl_->cachedTiltCoefs, sigR);
            } else {
                impl_->tiltL.reset();
                impl_->tiltR.reset();
            }

            if (std::abs(impl_->smWidth - 1.0) > 1.0e-4) {
                const double m = 0.5 * (sigL + sigR);
                const double s = 0.5 * (sigL - sigR) * impl_->smWidth;
                sigL = m + s;
                sigR = m - s;
            }

            sigL *= impl_->smOutGain;
            sigR *= impl_->smOutGain;

            // Sample- & HIIR-aligned Key Monitor mix (sums exact PDC-aligned Kick + phase-locked Sub!).
            if (runKeyOs) {
                sigL += 0.65 * impl_->smMonitorKey * keyAlignedL;
                sigR += 0.65 * impl_->smMonitorKey * keyAlignedR;
            }

            // Stage 9: 4x True-Peak Lookahead Limiter.
            impl_->limiter.process(sigL, sigR, ceilingLin, limitOn ? 1.0 : 0.0);
            if (limitOn)
                minLimGain = std::min(minLimGain, impl_->limiter.gain());

            const float fL = std::isfinite(sigL) ? static_cast<float>(sigL) : 0.0f;
            const float fR = std::isfinite(sigR) ? static_cast<float>(sigR) : 0.0f;
            if (outR != nullptr) {
                outL[idx] = fL;
                outR[idx] = fR;
            } else {
                outL[idx] = 0.5f * (fL + fR);
            }

            outPeakL = std::max(outPeakL, std::abs(fL));
            outPeakR = std::max(outPeakR, std::abs(fR));
            outRmsAcc += 0.5 * (static_cast<double>(fL) * fL + static_cast<double>(fR) * fR);
        }

        offset += chunk;
    }

    auto& tel = impl_->telemetry;
    for (int s = 0; s < kModSourceCount; ++s)
        tel.sourceValues[static_cast<std::size_t>(s)] =
            static_cast<float>(tick.sources.values[static_cast<std::size_t>(s)]);
    for (std::size_t d = 0; d < kModDestCount; ++d) {
        const ParamId pid = kModDests[d].param;
        double val = tick.sums.read(pid, static_cast<double>(impl_->params[pid]));
        if (pid == ParamId::force)
            val = tick.field.force;
        else if (pid == ParamId::parting)
            val = tick.field.parting;
        else if (pid == ParamId::focusLowHz)
            val = tick.field.focusLowHz;
        else if (pid == ParamId::focusHighHz)
            val = tick.field.focusHighHz;
        else if (pid == ParamId::subFreq)
            val = tick.subFreq;
        else if (pid == ParamId::filterHz)
            val = tick.filterHz;
        tel.playedDests[d] = static_cast<float>(val);
    }
    tel.outPeakL = outPeakL;
    tel.outPeakR = outPeakR;
    tel.rms = static_cast<float>(std::sqrt(outRmsAcc / static_cast<double>(numSamples)));

    double maxGrDb = 0.0;
    if (minCompGain < 0.9999)
        maxGrDb = std::max(maxGrDb, -20.0 * std::log10(std::max(minCompGain, 1.0e-4)));
    if (minLimGain < 0.9999)
        maxGrDb = std::max(maxGrDb, -20.0 * std::log10(std::max(minLimGain, 1.0e-5)));

    double fieldGrDb = 0.0;
    for (int b = 0; b < kBarkCount; ++b) {
        const float gd = impl_->stft.barkGainDb()[static_cast<std::size_t>(b)];
        if (gd < 0.0f)
            fieldGrDb = std::max(fieldGrDb, static_cast<double>(-gd));
    }
    const double totalGr = std::max(maxGrDb, std::max(fieldGrDb, static_cast<double>(impl_->subServo.duckDb())));
    tel.gainReductionDb = static_cast<float>(std::max(0.0, totalGr));
    const int maxKeyIdle = std::max(4096, static_cast<int>(std::llround(1.5 * sr)));
    if (keyPeakL > 1.0e-4f || keyPeakR > 1.0e-4f)
        impl_->keyIdleSamples = 0;
    else
        impl_->keyIdleSamples = std::min(impl_->keyIdleSamples + numSamples, maxKeyIdle);

    tel.sounding = (outPeakL > 1.0e-4f || outPeakR > 1.0e-4f || inPeakL > 1.0e-4f || inPeakR > 1.0e-4f);
    tel.keyActive = (impl_->keyIdleSamples < maxKeyIdle);
    tel.sampleRate = sr;
    tel.osFactor = impl_->osFactor;
    tel.latencySamples = impl_->latency();

    tel.barkMain = impl_->stft.barkMain();
    tel.barkKey = impl_->stft.barkKey();
    tel.barkGainDb = impl_->stft.barkGainDb();
    tel.barkPart = impl_->stft.barkPart();
    tel.barkCollision = impl_->stft.barkCollision();

    tel.rawPhaseErrDeg = impl_->subServo.rawErrDeg();
    tel.lockedPhaseErrDeg = impl_->subServo.lockedErrDeg();
    tel.subCoherence = impl_->subServo.coherence();
    tel.collisionPeak = impl_->stft.collisionPeak();

    // Sample-based live multi-track Peer Field Bus badges (immune to large host buffer flicker).
    for (int p = 0; impl_->onPeerBus && p < kPeerBusCount; ++p) {
        const auto pu = static_cast<std::size_t>(p);
        const auto snap = FieldBusRegistry::instance().bus(p).snapshot(
            impl_->peerSeenHb[pu], impl_->peerIdleSamples[pu], numSamples, maxPeerStale);
        tel.peerActive[pu] = snap.active;
        tel.peerRole[pu] = snap.role;
        tel.peerRms[pu] = snap.rms;
    }
}

RenderResult renderAudition(const Params& params, const ModRoutes& routes, const ModCurves& curves, AuditionScene scene,
                            double sampleRate, double bpm, int bars, int qualityOverride, bool monitorTrigger,
                            const std::function<bool()>& shouldCancel) {
    RenderResult out{};
    const double sr = std::clamp(sampleRate, 8000.0, 384000.0);
    const double safeBpm = std::clamp(bpm, kMinBpm, kMaxBpm);
    const int safeBars = std::clamp(bars, 1, 16);

    Params p = params;
    p[ParamId::auditionScene] = static_cast<float>(scene == AuditionScene::off ? AuditionScene::kickSub : scene);
    p[ParamId::monitorTrigger] = monitorTrigger ? 1.0f : 0.0f;
    if (qualityOverride >= 0 && qualityOverride <= 2)
        p[ParamId::quality] = static_cast<float>(qualityOverride);

    Engine engine(EngineUse::offline);
    engine.setParams(p);
    engine.setRoutes(routes);
    engine.setModCurves(curves);
    engine.prepare(sr, 512);

    const int latency = engine.latencySamples();
    const int totalSamples =
        static_cast<int>(std::llround(static_cast<double>(safeBars) * 4.0 * (60.0 / safeBpm) * sr));
    const int renderTotal = totalSamples + latency;

    std::vector<float> zeroIn(512, 0.0f);
    std::vector<float> blkL(512, 0.0f);
    std::vector<float> blkR(512, 0.0f);

    out.left.resize(static_cast<std::size_t>(totalSamples), 0.0f);
    out.right.resize(static_cast<std::size_t>(totalSamples), 0.0f);

    int done = 0;
    const double beatsPerSample = (safeBpm / 60.0) / sr;
    while (done < renderTotal) {
        if (shouldCancel && shouldCancel()) {
            out.left.clear();
            out.right.clear();
            return out;
        }
        const int n = std::min(512, renderTotal - done);
        TransportState tr{};
        tr.bpm = safeBpm;
        tr.ppq = static_cast<double>(done) * beatsPerSample;
        tr.playing = true;
        tr.hasPpq = true;

        MidiState midi{};
        midi.gate = true;
        midi.noteOn = (done == 0);

        engine.process(zeroIn.data(), zeroIn.data(), blkL.data(), blkR.data(), n, tr, midi);
        for (int i = 0; i < n; ++i) {
            const int outIdx = done + i - latency;
            if (outIdx >= 0 && outIdx < totalSamples) {
                out.left[static_cast<std::size_t>(outIdx)] = blkL[static_cast<std::size_t>(i)];
                out.right[static_cast<std::size_t>(outIdx)] = blkR[static_cast<std::size_t>(i)];
            }
        }
        done += n;
    }

    return out;
}

} // namespace cd
