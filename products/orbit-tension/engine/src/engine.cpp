// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "co/engine.h"

#include <hba/dsp/comb.h>
#include <hba/dsp/control.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonlinear_mod.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/scattering.h>
#include <hba/dsp/tilt.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <limits>

namespace co {

namespace {

constexpr double kMinSampleRate = 8000.0;
constexpr double kMaxSampleRate = 384000.0;
constexpr auto kHaloPulses = hba::dsp::makeDvnTable<24>(0x7a4d2c91u);

inline double clampFinite(double x, double lo, double hi) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(x))
        return lo;
    return std::clamp(x, lo, hi);
}

inline double equalPowerDry(double mix01) noexcept HBA_NONBLOCKING {
    const double m = std::clamp(mix01, 0.0, 1.0);
    return std::cos(0.5 * hba::dsp::kPi * m);
}

inline double equalPowerWet(double mix01) noexcept HBA_NONBLOCKING {
    const double m = std::clamp(mix01, 0.0, 1.0);
    return std::sin(0.5 * hba::dsp::kPi * m);
}

struct StereoPair {
    double l = 0.0;
    double r = 0.0;
};

struct NodeControl {
    NodeEngine engine = NodeEngine::phaserDdl;
    double rate = 0.35;
    double depth = 0.5;
    double spread = 0.5;
    double feedback = 0.0;
    double level = 0.8;
};

constexpr double kSwitchSeconds = 0.012;

// The smoothstep of a linear ramp: a fade with no corner to hear.
inline double eased(double ramp01) noexcept HBA_NONBLOCKING { return ramp01 * ramp01 * (3.0 - 2.0 * ramp01); }

// A choice that changes without a click: what the old one plays fades out, the new one takes over at silence and
// fades in.
template <typename T> class FadedChoice {
  public:
    void reset() noexcept HBA_NONBLOCKING { primed_ = false; }
    T active() const noexcept HBA_NONBLOCKING { return active_; }
    double gain() const noexcept HBA_NONBLOCKING { return eased(ramp_); }

    // True on the sample `wanted` takes over, which is at once where nothing is heard.
    bool step(T wanted, double dt, bool heard) noexcept HBA_NONBLOCKING {
        if (!primed_) {
            active_ = wanted;
            ramp_ = 1.0;
            primed_ = true;
            return false;
        }
        if (active_ == wanted) {
            ramp_ = std::min(1.0, ramp_ + dt / kSwitchSeconds);
            return false;
        }
        ramp_ = heard ? std::max(0.0, ramp_ - dt / kSwitchSeconds) : 0.0;
        if (ramp_ > 0.0)
            return false;
        active_ = wanted;
        return true;
    }

  private:
    T active_{};
    double ramp_ = 1.0;
    bool primed_ = false;
};

// Unity-magnitude Schroeder/Griesinger allpass diffuser for silky early reflections.
struct AllpassDelay {
    void prepare(std::size_t maxSamples) { line_.prepare(maxSamples); }
    void clear() noexcept HBA_NONBLOCKING { line_.clear(); }
    double process(double x, double delaySamp, double g) noexcept HBA_NONBLOCKING {
        const double d = line_.read(std::clamp(delaySamp, 1.0, line_.maxDelaySamples()));
        const double v = x - g * d;
        line_.write(v);
        return d + g * v;
    }

  private:
    hba::dsp::CubicDelayLine line_;
};

// One stereo node supporting all 8 hardware-derived FX engines with zero-allocation real-time switching.
class NodeProcessor {
  public:
    void prepare(double sampleRate, int nodeIndex) {
        sr_ = std::clamp(std::isfinite(sampleRate) ? sampleRate : 48000.0, kMinSampleRate, kMaxSampleRate);
        dt_ = 1.0 / sr_;
        nodeIndex_ = std::clamp(nodeIndex, 0, kNodeCount - 1);

        const auto ddlMax = static_cast<std::size_t>(std::ceil(1.2 * sr_));
        const auto chorusMax = static_cast<std::size_t>(std::ceil(0.12 * sr_));
        const auto cabMax = static_cast<std::size_t>(std::ceil(0.08 * sr_));
        const auto vortexMax = static_cast<std::size_t>(std::ceil(1.6 * sr_));
        const auto pitchMax = static_cast<std::size_t>(std::ceil(0.25 * sr_));
        const auto haloMax = static_cast<std::size_t>(std::ceil(0.75 * sr_));

        ddlL_.prepare(ddlMax);
        ddlR_.prepare(ddlMax);
        satL_.prepare(sr_);
        satR_.prepare(sr_);

        doppler_.prepare(sr_);
        dopFbL_.prepare(chorusMax);
        dopFbR_.prepare(chorusMax);

        vdpL_.prepare(sr_);
        vdpR_.prepare(sr_);

        cabL_.prepare(cabMax);
        cabR_.prepare(cabMax);

        chorusL_.prepare(chorusMax);
        chorusR_.prepare(chorusMax);

        vortexL_.prepare(vortexMax);
        vortexR_.prepare(vortexMax);

        pitchL_.prepare(pitchMax);
        pitchR_.prepare(pitchMax);

        haloInL_.prepare(haloMax);
        haloInR_.prepare(haloMax);
        const auto diffMax = static_cast<std::size_t>(std::ceil(0.03 * sr_));
        haloDiff1L_.prepare(diffMax);
        haloDiff1R_.prepare(diffMax);
        haloDiff2L_.prepare(diffMax);
        haloDiff2R_.prepare(diffMax);
        const std::array<double, 4> fdnMs{31.7, 43.1, 57.3, 73.9};
        for (std::size_t i = 0; i < 4u; ++i) {
            const double scale = 1.0 + 0.09 * static_cast<double>(nodeIndex_);
            haloFdn_[i].prepare(static_cast<std::size_t>(std::ceil(0.32 * sr_ * scale)));
            haloBaseMs_[i] = fdnMs[i] * scale;
        }
        lineSamples_ = static_cast<int>(vortexL_.maxDelaySamples());

        vdpGateAtk_ = hba::dsp::onePoleCoef(0.002, dt_);
        vdpGateRel_ = hba::dsp::onePoleCoef(0.160, dt_);
        meterCoef_ = hba::dsp::onePoleCoef(0.045, dt_);
        ctrlCoef_ = hba::dsp::onePoleCoef(0.006, dt_);
        vortexSlewCoef_ = hba::dsp::onePoleCoef(0.045, dt_);
        delaySlewCoef_ = hba::dsp::onePoleCoef(0.025, dt_);
        dopplerStepCoef_ = hba::dsp::onePoleCoef(0.014, dt_);
        hp140Coef_ = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 140.0), dt_);
        hp180Coef_ = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 180.0), dt_);
        lp5k5Coef_ = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 5500.0), dt_);
        lp8k5Coef_ = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 8500.0), dt_);
        reset();
    }

    void resetEngineState(NodeEngine eng) noexcept HBA_NONBLOCKING {
        switch (eng) {
        case NodeEngine::phaserDdl:
            phaserL_.reset();
            phaserR_.reset();
            ddlL_.clear();
            ddlR_.clear();
            satL_.reset();
            satR_.reset();
            ddlHpL_ = ddlHpR_ = 0.0;
            ddlLpL_ = ddlLpR_ = 0.0;
            ddlMsSmoothL_.reset();
            ddlMsSmoothR_.reset();
            phaserCoefTick_ = 0;
            break;
        case NodeEngine::doppler:
            doppler_.reset();
            dopFbL_.clear();
            dopFbR_.clear();
            dopLpL_ = dopLpR_ = 0.0;
            dopplerStepTheta_ = 0.0;
            dopplerThetaSmooth_ = 0.0;
            dopplerLastStep_ = -1;
            dopplerPrimed_ = false;
            break;
        case NodeEngine::vanDerPol:
            vdpL_.reset();
            vdpR_.reset();
            vdpLpL_ = vdpLpR_ = 0.0;
            vdpGate_ = 0.0;
            vdpDrive_ = 0.0;
            break;
        case NodeEngine::cavity:
            cavityL_.reset();
            cavityR_.reset();
            cabL_.clear();
            cabR_.clear();
            cabLpL_ = cabLpR_ = 0.0;
            cavCoefTick_ = 0;
            break;
        case NodeEngine::octaChorus:
            chorusL_.clear();
            chorusR_.clear();
            chorusFbL_ = chorusFbR_ = 0.0;
            chorusHpL_ = chorusHpR_ = 0.0;
            chorusLpL_ = chorusLpR_ = 0.0;
            break;
        case NodeEngine::vortex:
            vortexL_.clear();
            vortexR_.clear();
            vortexHpL_ = vortexHpR_ = 0.0;
            vortexDampL_ = vortexDampR_ = 0.0;
            vortexBaseSmooth_.reset();
            vortexRevPhase_ = 0.0;
            vortexCachedMorph_ = -1.0;
            break;
        case NodeEngine::microPitch:
            pitchL_.clear();
            pitchR_.clear();
            pitchPhaseL_ = 0.0;
            pitchPhaseR_ = 0.5;
            pitchHpL_ = pitchHpR_ = 0.0;
            pitchDampL_ = pitchDampR_ = 0.0;
            break;
        case NodeEngine::nonLinHalo:
            haloInL_.clear();
            haloInR_.clear();
            haloDiff1L_.clear();
            haloDiff1R_.clear();
            haloDiff2L_.clear();
            haloDiff2R_.clear();
            for (auto& d : haloFdn_)
                d.clear();
            for (auto& x : haloHp_)
                x = 0.0;
            for (auto& x : haloDamp_)
                x = 0.0;
            haloWinMsSmooth_.reset();
            haloCachedActiveTaps_ = -1;
            haloCachedContour_ = -2.0;
            haloCachedSpread_ = -1.0;
            break;
        case NodeEngine::count:
            break;
        }
    }

    void reset() noexcept HBA_NONBLOCKING {
        resetEngineState(NodeEngine::phaserDdl);
        resetEngineState(NodeEngine::doppler);
        resetEngineState(NodeEngine::vanDerPol);
        resetEngineState(NodeEngine::cavity);
        resetEngineState(NodeEngine::octaChorus);
        resetEngineState(NodeEngine::vortex);
        resetEngineState(NodeEngine::microPitch);
        resetEngineState(NodeEngine::nonLinHalo);

        // Deterministic staggered initial LFO phases per node keep stacked engines wide.
        lfoPhase_ = 0.25 * static_cast<double>(nodeIndex_);
        fmPhase_ = 0.17 * static_cast<double>(nodeIndex_);
        rmsSq_ = 0.0;
        stateX_ = 0.0;
        stateY_ = 0.0;
        engine_.reset();
        feed_ = 1.0;
        mutedFor_ = 0;
        quietFor_ = lineSamples_;
        rateSmooth_.reset();
        depthSmooth_.reset();
        spreadSmooth_.reset();
        fbSmooth_.reset();
        lvlSmooth_.reset();
        lastLvl_ = 0.0;
    }

    // `inputGate` closes what the node is fed, but not what passes it by, while the rack around it changes.
    StereoPair process(StereoPair in, const NodeControl& rawCtrl, double morph01, double swirl01, double freeze01,
                       double drive01, bool tempoSync, double bpm, double envLevel, double inputPeak,
                       double inputGate) noexcept HBA_NONBLOCKING {
        NodeControl ctrl = rawCtrl;
        ctrl.rate = rateSmooth_.step(rawCtrl.rate, ctrlCoef_);
        ctrl.depth = depthSmooth_.step(rawCtrl.depth, ctrlCoef_);
        ctrl.spread = spreadSmooth_.step(rawCtrl.spread, ctrlCoef_);
        ctrl.feedback = fbSmooth_.step(rawCtrl.feedback, ctrlCoef_);
        ctrl.level = lvlSmooth_.step(std::clamp(rawCtrl.level, 0.0, 1.0), ctrlCoef_);

        const double lvl = ctrl.level;
        const bool muted = lvl <= 1.0e-4;
        if (engine_.step(rawCtrl.engine, dt_, !muted)) {
            resetEngineState(engine_.active());
            feed_ = 0.0;
            quietFor_ = lineSamples_;
        }

        if (muted) {
            rmsSq_ *= (1.0 - meterCoef_);
            if (rmsSq_ < 1.0e-12)
                rmsSq_ = 0.0;
            lastLvl_ = 0.0;
            if (quietFor_ >= lineSamples_) {
                feed_ = 0.0;
                return in;
            }
            mutedFor_ = std::min(mutedFor_ + 1, lineSamples_);
        } else {
            mutedFor_ = 0;
            quietFor_ = 0;
            lastLvl_ = lvl * engine_.gain();
        }

        // A node at Level 0 goes on unheard: as before for its longest line, so a Level that only dips there leaves no
        // hole in its echoes, then with its input closed until what it holds has died away. Then it rests.
        const bool fed = engine_.active() == rawCtrl.engine && mutedFor_ < lineSamples_;
        const double feedStep = dt_ / kSwitchSeconds;
        feed_ = fed ? std::min(1.0, feed_ + feedStep) : std::max(0.0, feed_ - feedStep);
        const double gate = eased(feed_) * inputGate;
        const StereoPair wet = runEngine({in.l * gate, in.r * gate}, ctrl, morph01, swirl01, freeze01, drive01,
                                         tempoSync, bpm, envLevel, inputPeak * gate);
        if (muted) {
            const double fedPeak = std::max(std::abs(in.l * gate), std::abs(in.r * gate));
            const double peak = std::max(fedPeak, std::max(std::abs(wet.l), std::abs(wet.r)));
            quietFor_ = peak <= kRestLevel ? std::min(quietFor_ + 1, lineSamples_) : 0;
            return in;
        }

        const double mix = lastLvl_;
        const double wl = mix * wet.l;
        const double wr = mix * wet.r;
        const StereoPair out{in.l + mix * (wet.l - in.l), in.r + mix * (wet.r - in.r)};
        const double instSq = 0.5 * (wl * wl + wr * wr);
        rmsSq_ += meterCoef_ * (instSq - rmsSq_);
        return out;
    }

    double smoothedLevel() const noexcept HBA_NONBLOCKING { return lastLvl_; }

    float levelRms() const noexcept HBA_NONBLOCKING {
        return static_cast<float>(std::min(1.0, std::sqrt(std::max(0.0, rmsSq_))));
    }
    float phase01() const noexcept HBA_NONBLOCKING { return static_cast<float>(hba::dsp::frac(lfoPhase_)); }
    float stateX() const noexcept HBA_NONBLOCKING {
        const double x = engine_.active() == NodeEngine::vanDerPol ? std::tanh(0.5 * vdpL_.stateX()) : stateX_;
        return static_cast<float>(std::clamp(x, -1.0, 1.0));
    }
    float stateY() const noexcept HBA_NONBLOCKING {
        const double y = engine_.active() == NodeEngine::vanDerPol ? std::tanh(0.5 * vdpL_.stateY()) : stateY_;
        return static_cast<float>(std::clamp(y, -1.0, 1.0));
    }

  private:
    // -120 dBFS: a node that has taken in and played less than this for its longest line holds only silence.
    static constexpr double kRestLevel = 1.0e-6;

    StereoPair runEngine(StereoPair in, const NodeControl& ctrl, double morph01, double swirl01, double freeze01,
                         double drive01, bool tempoSync, double bpm, double envLevel,
                         double inputPeak) noexcept HBA_NONBLOCKING {
        StereoPair wet = in;
        switch (engine_.active()) {
        case NodeEngine::phaserDdl:
            wet = processPhaserDdl(in, ctrl, morph01, swirl01, freeze01, drive01, tempoSync, bpm);
            break;
        case NodeEngine::doppler:
            wet = processDoppler(in, ctrl, morph01, swirl01, drive01, tempoSync, bpm);
            break;
        case NodeEngine::vanDerPol:
            wet = processVanDerPol(in, ctrl, morph01, swirl01, envLevel, inputPeak);
            break;
        case NodeEngine::cavity:
            wet = processCavity(in, ctrl, morph01, swirl01, envLevel);
            break;
        case NodeEngine::octaChorus:
            wet = processOctaChorus(in, ctrl, morph01, swirl01, drive01, tempoSync, bpm);
            break;
        case NodeEngine::vortex:
            wet = processVortex(in, ctrl, morph01, swirl01, freeze01, drive01, tempoSync, bpm);
            break;
        case NodeEngine::microPitch:
            wet = processMicroPitch(in, ctrl, morph01, swirl01, freeze01, drive01);
            break;
        case NodeEngine::nonLinHalo:
            wet = processNonLinHalo(in, ctrl, morph01, swirl01, freeze01, drive01, tempoSync, bpm);
            break;
        case NodeEngine::count:
            break;
        }
        return wet;
    }

    StereoPair processPhaserDdl(StereoPair in, const NodeControl& c, double morph01, double swirl01, double freeze01,
                                double drive01, bool tempoSync, double bpm) noexcept HBA_NONBLOCKING {
        const auto law = PhaserDdlLaw::make(c.rate, c.depth, c.spread, c.feedback, morph01, swirl01, tempoSync, bpm);
        lfoPhase_ = hba::dsp::frac(lfoPhase_ + law.lfoHz * dt_);
        const double lfoL = std::sin(hba::dsp::kTwoPi * lfoPhase_);
        const double lfoR = std::sin(hba::dsp::kTwoPi * lfoPhase_ + law.stereoPhaseRad);

        // Stereo 3:2 ratio delay taps read first so they can re-enter the phaser (DP/4 Blazing Phaser / Laser Flange).
        const double smoothLeftMs = ddlMsSmoothL_.step(law.delayLeftMs, delaySlewCoef_);
        const double smoothRightMs = ddlMsSmoothR_.step(law.delayRightMs, delaySlewCoef_);
        const double dSampL = std::clamp(smoothLeftMs * 0.001 * sr_, 4.0, ddlL_.maxDelaySamples());
        const double dSampR = std::clamp(smoothRightMs * 0.001 * sr_, 4.0, ddlR_.maxDelaySamples());
        const double tapRawL = ddlL_.read(dSampL);
        const double tapRawR = ddlR_.read(dSampR);
        // Band-condition the 3:2 delay loop (180 Hz HPF + 5.5 kHz LPF) so repeats sit warm behind the phaser.
        ddlHpL_ += hp180Coef_ * (tapRawL - ddlHpL_);
        ddlHpR_ += hp180Coef_ * (tapRawR - ddlHpR_);
        ddlLpL_ += lp5k5Coef_ * ((tapRawL - ddlHpL_) - ddlLpL_);
        ddlLpR_ += lp5k5Coef_ * ((tapRawR - ddlHpR_) - ddlLpR_);
        const double tapL = ddlLpL_;
        const double tapR = ddlLpR_;

        if ((phaserCoefTick_++ & 15) == 0) {
            phaserCoefsL_ = law.phaserCoefs(lfoL, sr_);
            phaserCoefsR_ = law.phaserCoefs(lfoR, sr_);
            phaserPeak_ =
                (law.feedback > 0.0) ? std::max(1.0, phaserCoefsL_.normGain / std::max(0.08, 1.0 - law.feedback)) : 1.0;
        }
        // Normalize re-injection against positive-feedback phaser peak gain so loop stays strictly passive (< 0.86).
        const double safeReinject = (law.reinject * 0.42) / phaserPeak_;
        const double phInL = in.l + safeReinject * (0.75 * tapR + 0.25 * tapL);
        const double phInR = in.r + safeReinject * (0.75 * tapL + 0.25 * tapR);

        const double phL = phaserL_.process(phInL, phaserCoefsL_);
        const double phR = phaserR_.process(phInR, phaserCoefsR_);

        const double fbBase = std::clamp(std::abs(c.feedback) * 0.58, 0.0, 0.58);
        const double fb = fbBase + freeze01 * (0.96 - fbBase);
        const double ceil = 3.2 - 1.9 * drive01;
        const double asym = 0.20 * drive01;

        const double writeL = satL_.process((1.0 - freeze01) * phL + fb * (0.78 * tapL + 0.22 * tapR), ceil, asym);
        const double writeR = satR_.process((1.0 - freeze01) * phR + fb * (0.78 * tapR + 0.22 * tapL), ceil, asym);
        ddlL_.write(writeL);
        ddlR_.write(writeR);

        stateX_ = lfoL;
        stateY_ = lfoR;
        return {phL + law.delayWet * tapL, phR + law.delayWet * tapR};
    }

    StereoPair processDoppler(StereoPair in, const NodeControl& c, double morph01, double swirl01, double drive01,
                              bool tempoSync, double bpm) noexcept HBA_NONBLOCKING {
        const auto law = DopplerLaw::make(c.rate, c.depth, c.spread, c.feedback, morph01, swirl01, tempoSync, bpm);
        fmPhase_ = hba::dsp::frac(fmPhase_ + law.fmHz * dt_);
        const double fmMod = std::sin(hba::dsp::kTwoPi * fmPhase_);
        const double effHz = std::max(0.02, law.orbitHz * (1.0 + 0.45 * law.fmDepth * fmMod));
        lfoPhase_ = hba::dsp::frac(lfoPhase_ + effHz * dt_);

        double targetTheta = hba::dsp::kTwoPi * lfoPhase_ + 0.35 * law.fmDepth * fmMod;
        if (law.stepHold) {
            // Sony DPS-M7/V77 Sample-and-Hold 3D teleport: latch deterministic golden-angle coordinates 4x per cycle.
            const int stepIdx = static_cast<int>(std::floor(lfoPhase_ * 4.0)) & 3;
            if (stepIdx != dopplerLastStep_) {
                dopplerLastStep_ = stepIdx;
                dopplerStepTheta_ = hba::dsp::frac(dopplerStepTheta_ + 0.38196601125);
            }
            targetTheta = hba::dsp::kTwoPi * dopplerStepTheta_;
        } else {
            dopplerLastStep_ = -1;
        }

        // Shortest-arc angular slew prevents discontinuities when stepping or toggling S/H while preserving pitch-whip.
        if (!dopplerPrimed_) {
            dopplerThetaSmooth_ = hba::dsp::frac(targetTheta / hba::dsp::kTwoPi) * hba::dsp::kTwoPi;
            dopplerPrimed_ = true;
        } else {
            double delta = std::fmod(targetTheta - dopplerThetaSmooth_ + hba::dsp::kPi, hba::dsp::kTwoPi);
            if (delta < 0.0)
                delta += hba::dsp::kTwoPi;
            delta -= hba::dsp::kPi;
            const double slew = law.stepHold ? dopplerStepCoef_ : std::min(1.0, dopplerStepCoef_ * 6.0);
            dopplerThetaSmooth_ =
                hba::dsp::frac((dopplerThetaSmooth_ + slew * delta) / hba::dsp::kTwoPi) * hba::dsp::kTwoPi;
        }
        const double theta = dopplerThetaSmooth_;

        // Counter-rotating dual Horn+Rotor feedback tap when positive feedback is engaged.
        const double rotorMod = (c.feedback > 0.10) ? (1.0 + 0.18 * std::sin(-theta)) : 1.0;
        const double fbSamp = std::clamp((0.016 + 0.028 * c.spread) * rotorMod * sr_, 4.0, dopFbL_.maxDelaySamples());
        dopLpL_ += lp5k5Coef_ * (dopFbL_.read(fbSamp) - dopLpL_);
        dopLpR_ += lp5k5Coef_ * (dopFbR_.read(fbSamp * 1.13) - dopLpR_);
        const double ceil = 3.2 - 1.9 * drive01;
        const double asym = 0.20 * drive01;
        const double feedL = in.l + law.fbGain * hba::dsp::EspBusSaturator::transfer(dopLpR_, ceil, asym);
        const double feedR = in.r + law.fbGain * hba::dsp::EspBusSaturator::transfer(dopLpL_, ceil, asym);

        const auto frame =
            doppler_.process(feedL, feedR, theta, law.minDistM, law.maxDistM, law.stereoWidth, law.airDamp);
        dopFbL_.write(frame.left);
        dopFbR_.write(frame.right);

        stateX_ = frame.posX;
        stateY_ = frame.posY;
        return {1.04 * frame.left, 1.04 * frame.right};
    }

    StereoPair processVanDerPol(StereoPair in, const NodeControl& c, double morph01, double swirl01, double envLevel,
                                double inputPeak) noexcept HBA_NONBLOCKING {
        const auto law = VanDerPolLaw::make(c.rate, c.depth, c.spread, c.feedback, morph01, swirl01);
        lfoPhase_ = hba::dsp::frac(lfoPhase_ + (0.15 + 1.8 * swirl01) * dt_);

        // Neither the feedback returning to this node nor the sidechain may sustain the oscillator.
        constexpr double kGateFloor = 1.0e-4;
        const double targetGate = std::clamp((inputPeak - kGateFloor) * 35.0, 0.0, 1.0);
        const double gateCoef = targetGate > vdpGate_ ? vdpGateAtk_ : vdpGateRel_;
        vdpGate_ += gateCoef * (targetGate - vdpGate_);

        // Envelope-tracked formant bark sweeps the nonlinear resonator frequency up on transients.
        const double envMult = std::exp2(law.envPitchOct * std::clamp(envLevel, 0.0, 1.0));
        const double fL = std::clamp(law.freqHzL * envMult, 28.0, 0.34 * sr_);
        const double fR = std::clamp(law.freqHzR * envMult, 28.0, 0.34 * sr_);

        // Even a passive resonator can sustain a strong return. Keep full drive for quiet notes,
        // then release it when the external signal falls below the gate floor.
        if (inputPeak > kGateFloor)
            vdpDrive_ += vdpGateAtk_ * (1.0 - vdpDrive_);
        else
            vdpDrive_ -= vdpGateRel_ * vdpDrive_;
        const double drive = law.inputDrive * vdpDrive_;
        hba::dsp::VanDerPolOscFilter::Params pL{fL, law.mu * vdpGate_, law.gamma, law.beta, drive};
        hba::dsp::VanDerPolOscFilter::Params pR{fR, law.mu * vdpGate_, law.gamma, law.beta, drive};

        const double injL = in.l + law.crossCouple * vdpR_.stateX() * 0.30 * vdpGate_;
        const double injR = in.r - law.crossCouple * vdpL_.stateX() * 0.30 * vdpGate_;
        const double yL = vdpL_.processRaw(injL, pL);
        const double yR = vdpR_.processRaw(injR, pR);
        vdpLpL_ += lp8k5Coef_ * (yL - vdpLpL_);
        vdpLpR_ += lp8k5Coef_ * (yR - vdpLpR_);

        return {0.28 * in.l + 0.88 * vdpLpL_, 0.28 * in.r + 0.88 * vdpLpR_};
    }

    StereoPair processCavity(StereoPair in, const NodeControl& c, double morph01, double swirl01,
                             double envLevel) noexcept HBA_NONBLOCKING {
        auto law = CavityLaw::make(c.rate, c.depth, c.spread, c.feedback, morph01, swirl01);
        if ((cavCoefTick_++ & 15) == 0) {
            const double envBend = std::exp2(law.envBend * std::clamp(envLevel, 0.0, 1.0) * 0.45);
            law.scaleL = std::clamp(law.scaleL * envBend, 0.25, 3.0);
            law.scaleR = std::clamp(law.scaleR * envBend, 0.25, 3.0);
            cavCoefsL_ = law.coefsL(sr_);
            cavCoefsR_ = law.coefsR(sr_);
            cavMaxGain_ = std::max(1.0, std::max(cavCoefsL_.midPeakGain * cavCoefsL_.trimGain,
                                                 cavCoefsR_.midPeakGain * cavCoefsR_.trimGain));
        }

        // 3-wall mutually prime metallic/dub enclosure reflections (1.0 : 1.37 : 1.79) with stereo cross-bounce.
        const double baseSamp = law.reflectMs * 0.001 * sr_;
        const double maxS = cabL_.maxDelaySamples();
        const double tapRawL = 0.50 * cabL_.read(std::clamp(baseSamp, 2.0, maxS)) +
                               0.30 * cabR_.read(std::clamp(baseSamp * 1.37, 2.0, maxS)) -
                               0.20 * cabL_.read(std::clamp(baseSamp * 1.79, 2.0, maxS));
        const double tapRawR = 0.50 * cabR_.read(std::clamp(baseSamp * 1.07, 2.0, maxS)) +
                               0.30 * cabL_.read(std::clamp(baseSamp * 1.43, 2.0, maxS)) -
                               0.20 * cabR_.read(std::clamp(baseSamp * 1.83, 2.0, maxS));
        cabLpL_ += lp5k5Coef_ * (tapRawL - cabLpL_);
        cabLpR_ += lp5k5Coef_ * (tapRawR - cabLpR_);
        const double tapL = cabLpL_;
        const double tapR = cabLpR_;

        // Normalize reflection feedback against peak cavity gain so internal comb loop stays strictly < 1.
        const double safeReflFb = (law.reflectFb * 0.44) / cavMaxGain_;
        const double inL = in.l + safeReflFb * tapL;
        const double inR = in.r + safeReflFb * tapR;
        const double yL = cavityL_.process(inL, cavCoefsL_);
        const double yR = cavityR_.process(inR, cavCoefsR_);

        cabL_.write(hba::dsp::EspBusSaturator::transfer(yL, 2.8, 0.0));
        cabR_.write(hba::dsp::EspBusSaturator::transfer(yR, 2.8, 0.0));

        const double boxWet = 0.28 * std::abs(law.reflectFb);
        const double outNorm = 1.0 / (1.0 + 0.35 * std::abs(law.reflectFb));
        return {(yL + boxWet * tapL) * outNorm, (yR + boxWet * tapR) * outNorm};
    }

    StereoPair processOctaChorus(StereoPair in, const NodeControl& c, double morph01, double swirl01, double drive01,
                                 bool tempoSync, double bpm) noexcept HBA_NONBLOCKING {
        const double rateHz =
            tempoSync ? (0.5 * syncedRateHz(c.rate, bpm, swirl01)) : (0.08 * std::exp2(c.rate * 3.8 + swirl01 * 0.9));
        const double fmHz = rateHz * (1.618 + 0.55 * morph01);
        lfoPhase_ = hba::dsp::frac(lfoPhase_ + rateHz * dt_);
        fmPhase_ = hba::dsp::frac(fmPhase_ + fmHz * dt_);

        const double fm = std::sin(hba::dsp::kTwoPi * fmPhase_) * (0.06 + 0.14 * morph01);
        const double fb = std::clamp(c.feedback * 0.48, -0.48, 0.48);
        chorusHpL_ += hp180Coef_ * (chorusFbR_ - chorusHpL_);
        chorusHpR_ += hp180Coef_ * (chorusFbL_ - chorusHpR_);
        chorusLpL_ += lp5k5Coef_ * ((chorusFbR_ - chorusHpL_) - chorusLpL_);
        chorusLpR_ += lp5k5Coef_ * ((chorusFbL_ - chorusHpR_) - chorusLpR_);
        const double ceil = 3.2 - 1.9 * drive01;
        const double asym = 0.20 * drive01;
        chorusL_.write(hba::dsp::EspBusSaturator::transfer(in.l + fb * chorusLpL_, ceil, asym));
        chorusR_.write(hba::dsp::EspBusSaturator::transfer(in.r + fb * chorusLpR_, ceil, asym));

        // 8 staggered quadrature voices spanning jet-flange (low Spread) through SPX90 Symphonic (high Spread).
        // Velocity-capped modulation keeps instantaneous pitch shift within +/-30 cents (lush, never seasick).
        constexpr std::array<double, 8> kVoiceMs{7.4, 11.8, 16.7, 22.9, 9.1, 14.2, 19.6, 26.3};
        const double spreadScale = 0.20 + 1.05 * c.spread;
        const double rawDepthMs = (0.35 + 2.15 * c.depth) * (0.75 + 0.35 * morph01) * (0.35 + 0.65 * c.spread);
        const double maxDepthMs = 1000.0 * 0.017 / std::max(hba::dsp::kTwoPi * rateHz, 0.8);
        const double depthMs = std::min(rawDepthMs, maxDepthMs);

        // Derive all 8 staggered 45-degree voices from two trig pairs via exact angle-addition rotation.
        constexpr double kSin45 = 0.7071067811865475244;
        const double baseTheta = hba::dsp::kTwoPi * lfoPhase_;
        const double s0 = std::sin(baseTheta);
        const double c0 = std::cos(baseTheta);
        const double s45 = kSin45 * (s0 + c0);
        const double c45 = kSin45 * (c0 - s0);
        const double fmRad = hba::dsp::kTwoPi * 0.025 * fm;
        const double sFm = std::sin(fmRad);
        const double cFm = std::cos(fmRad);
        const std::array<double, 8> voiceSin{
            s0 * cFm - c0 * sFm,  s45 * cFm + c45 * sFm,  c0 * cFm + s0 * sFm,  c45 * cFm - s45 * sFm,
            -s0 * cFm + c0 * sFm, -s45 * cFm - c45 * sFm, -c0 * cFm - s0 * sFm, -c45 * cFm + s45 * sFm,
        };

        double sumL = 0.0;
        double sumR = 0.0;
        for (int v = 0; v < 8; ++v) {
            const double mod = voiceSin[static_cast<std::size_t>(v)];
            const double delayMs = std::max(1.2, kVoiceMs[static_cast<std::size_t>(v)] * spreadScale + depthMs * mod);
            const double dSamp = std::clamp(delayMs * 0.001 * sr_, 1.2, chorusL_.maxDelaySamples());
            if (v < 4) {
                sumL += chorusL_.read(dSamp);
            } else {
                sumR += chorusR_.read(dSamp);
            }
        }
        const double outL = 0.28 * in.l + 0.44 * sumL;
        const double outR = 0.28 * in.r + 0.44 * sumR;
        chorusFbL_ = 0.25 * sumL;
        chorusFbR_ = 0.25 * sumR;

        return {outL, outR};
    }

    StereoPair processVortex(StereoPair in, const NodeControl& c, double morph01, double swirl01, double freeze01,
                             double drive01, bool tempoSync, double bpm) noexcept HBA_NONBLOCKING {
        // Lexicon Vortex Echo-to-Resonator morph: pitch-stable echoes across Morph 0..55%, gliding smoothly into
        // pitched resonators above Morph 55%..100%.
        const double targetBaseMs = vortexBaseMs(c.rate, morph01, tempoSync, bpm);
        const double baseMs = vortexBaseSmooth_.step(targetBaseMs, vortexSlewCoef_);
        const double lfoHz = 0.10 * std::exp2(swirl01 * 2.4 + c.depth * 1.1);
        lfoPhase_ = hba::dsp::frac(lfoPhase_ + lfoHz * dt_);

        const auto ratios = vortexTapRatios(c.spread, morph01);
        const double rawModMs =
            (0.12 + 1.15 * c.depth) * (0.45 + 0.55 * swirl01) * std::clamp(baseMs / 90.0, 0.12, 1.0);
        const double maxModMs = 1000.0 * 0.009 / std::max(hba::dsp::kTwoPi * lfoHz, 0.6);
        const double modMs = std::min(rawModMs, maxModMs);

        // Negative Feedback crossfades alternating OUTPUT taps into clean Hann-windowed -1x reverse slices
        // (forward taps circulate cleanly in feedback so reverse tails stay crystalline instead of granular noise).
        const double revMix = std::clamp((-c.feedback - 0.15) / 0.45, 0.0, 1.0);
        const double grainSamp = std::clamp(baseMs * 0.0005 * sr_, 0.010 * sr_, 0.24 * sr_);
        vortexRevPhase_ = hba::dsp::frac(vortexRevPhase_ + 1.0 / grainSamp);

        const auto readRevTap = [&](const hba::dsp::CubicDelayLine& line, double dBase,
                                    double phaseOff) noexcept HBA_NONBLOCKING {
            const double ph1 = hba::dsp::frac(vortexRevPhase_ + phaseOff);
            const double ph2 = hba::dsp::frac(ph1 + 0.5);
            const double w1 = 0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * ph1);
            const double w2 = 1.0 - w1;
            const double maxD = line.maxDelaySamples();
            const double s1 = line.read(std::clamp(dBase + 2.0 * ph1 * grainSamp, 2.0, maxD));
            const double s2 = line.read(std::clamp(dBase + 2.0 * ph2 * grainSamp, 2.0, maxD));
            return w1 * s1 + w2 * s2;
        };

        // 60-degree rotation across the 6 staggered taps from a single sin/cos pair.
        constexpr double kCos60 = 0.5;
        constexpr double kSin60 = 0.8660254037844386468;
        const double vTheta = hba::dsp::kTwoPi * lfoPhase_;
        double tapSin = std::sin(vTheta);
        double tapCos = std::cos(vTheta);

        std::array<double, 4> scat{};
        double tapSumL = 0.0;
        double tapSumR = 0.0;
        for (std::size_t i = 0; i < 6u; ++i) {
            const double dMs = std::max(1.5, baseMs * ratios[i] + modMs * tapSin);
            const double nextSin = tapSin * kCos60 + tapCos * kSin60;
            const double nextCos = tapCos * kCos60 - tapSin * kSin60;
            tapSin = nextSin;
            tapCos = nextCos;
            const double dSamp = std::clamp(dMs * 0.001 * sr_, 2.0, vortexL_.maxDelaySamples());
            const double dSampR =
                std::clamp(dSamp * (0.94 + 0.12 * static_cast<double>(i % 2u)), 2.0, vortexR_.maxDelaySamples());
            const double fwdL = vortexL_.read(dSamp);
            const double fwdR = vortexR_.read(dSampR);
            double outTapL = fwdL;
            double outTapR = fwdR;
            if (revMix > 1.0e-3 && (i & 1u) != 0u) {
                const double phaseOff = static_cast<double>(i) * 0.1666667;
                const double rL = readRevTap(vortexL_, dSamp, phaseOff);
                const double rR = readRevTap(vortexR_, dSampR, phaseOff + 0.25);
                outTapL += revMix * (rL - fwdL);
                outTapR += revMix * (rR - fwdR);
            }
            const double weight = 0.24;
            if ((i & 1u) == 0u) {
                tapSumL += weight * outTapL;
                tapSumR += weight * outTapR;
            } else {
                tapSumL += weight * outTapR;
                tapSumR += weight * outTapL;
            }
            if (i < 4u)
                scat[i] = 0.5 * (fwdL + ((i & 1u) ? -fwdR : fwdR));
        }

        if (vortexCachedMorph_ < 0.0 || std::abs(morph01 - vortexCachedMorph_) > 1.0e-4) {
            vortexScat_ = hba::dsp::KroneckerScattering4::make(0.35 + 0.65 * morph01);
            vortexDampCoef_ = hba::dsp::onePoleCoef(0.000022 + 0.000048 * (1.0 - morph01), dt_);
            vortexCachedMorph_ = morph01;
        }
        vortexScat_.apply(scat);
        const double fbRaw = std::clamp(std::abs(c.feedback) * 0.74, 0.0, 0.74);
        const double fb = freeze01 > 0.01 ? (fbRaw * (1.0 - freeze01) + 0.95 * freeze01) : fbRaw;

        const double rawFbL = 0.5 * (scat[0] + scat[2]);
        const double rawFbR = 0.5 * (scat[1] + scat[3]);
        vortexHpL_ += hp140Coef_ * (rawFbL - vortexHpL_);
        vortexHpR_ += hp140Coef_ * (rawFbR - vortexHpR_);
        vortexDampL_ += vortexDampCoef_ * ((rawFbL - vortexHpL_) - vortexDampL_);
        vortexDampR_ += vortexDampCoef_ * ((rawFbR - vortexHpR_) - vortexDampR_);

        const double ceil = 3.2 - 1.9 * drive01;
        const double asym = 0.20 * drive01;
        vortexL_.write(hba::dsp::EspBusSaturator::transfer((1.0 - freeze01) * in.l + fb * vortexDampL_, ceil, asym));
        vortexR_.write(hba::dsp::EspBusSaturator::transfer((1.0 - freeze01) * in.r + fb * vortexDampR_, ceil, asym));

        return {1.12 * tapSumL, 1.12 * tapSumR};
    }

    StereoPair processMicroPitch(StereoPair in, const NodeControl& c, double morph01, double swirl01, double freeze01,
                                 double drive01) noexcept HBA_NONBLOCKING {
        const auto semisLR = microPitchStereoSemitones(c.rate, c.depth, c.feedback, morph01);
        const double ratioL = std::exp2(semisLR[0] / 12.0);
        const double ratioR = std::exp2(semisLR[1] / 12.0);

        const double windowSec = 0.036 + 0.064 * c.spread;
        const double windowSamp = std::clamp(windowSec * sr_, 128.0, pitchL_.maxDelaySamples() * 0.45);

        const double stepL = (1.0 - ratioL) / windowSamp;
        const double stepR = (1.0 - ratioR) / windowSamp;
        pitchPhaseL_ = hba::dsp::frac(pitchPhaseL_ + stepL);
        pitchPhaseR_ = hba::dsp::frac(pitchPhaseR_ + stepR);
        lfoPhase_ = hba::dsp::frac(lfoPhase_ + (0.2 + 2.0 * swirl01) * dt_);

        const auto readShifted = [windowSamp](const hba::dsp::CubicDelayLine& line,
                                              double ph) noexcept HBA_NONBLOCKING {
            const double ph2 = hba::dsp::frac(ph + 0.5);
            const double w1 = 0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * ph);
            const double w2 = 1.0 - w1;
            const double s1 = line.read(2.0 + ph * windowSamp);
            const double s2 = line.read(2.0 + ph2 * windowSamp);
            return w1 * s1 + w2 * s2;
        };

        const double shL = readShifted(pitchL_, pitchPhaseL_);
        const double shR = readShifted(pitchR_, pitchPhaseR_);

        // 180 Hz HPF + 8.5 kHz silk LPF keep +12/+7 shimmer crystalline without bass mud or aliasing fizz.
        pitchHpL_ += hp180Coef_ * (shL - pitchHpL_);
        pitchHpR_ += hp180Coef_ * (shR - pitchHpR_);
        pitchDampL_ += lp8k5Coef_ * ((shL - pitchHpL_) - pitchDampL_);
        pitchDampR_ += lp8k5Coef_ * ((shR - pitchHpR_) - pitchDampR_);

        const double fbBase = std::clamp(std::abs(c.feedback) * 0.72, 0.0, 0.72);
        const double fb = fbBase + freeze01 * (0.94 - fbBase);
        const double ceil = 3.2 - 1.9 * drive01;
        const double asym = 0.20 * drive01;
        pitchL_.write(hba::dsp::EspBusSaturator::transfer((1.0 - freeze01) * in.l + fb * pitchDampR_, ceil, asym));
        pitchR_.write(hba::dsp::EspBusSaturator::transfer((1.0 - freeze01) * in.r + fb * pitchDampL_, ceil, asym));

        const double wetAmt = 0.45 + 0.55 * c.depth;
        return {(1.0 - 0.85 * wetAmt) * in.l + (0.96 * wetAmt) * shL,
                (1.0 - 0.85 * wetAmt) * in.r + (0.96 * wetAmt) * shR};
    }

    StereoPair processNonLinHalo(StereoPair in, const NodeControl& c, double morph01, double swirl01, double freeze01,
                                 double drive01, bool tempoSync, double bpm) noexcept HBA_NONBLOCKING {
        haloInL_.write(in.l);
        haloInR_.write(in.r);

        const double targetWinMs =
            tempoSync ? std::clamp(syncedDelayMs(c.rate, bpm), 55.0, 520.0) : (55.0 + 440.0 * c.rate);
        const double winMs = haloWinMsSmooth_.step(targetWinMs, delaySlewCoef_);
        const double contour = std::clamp(c.feedback * 0.85 + (morph01 - 0.35) * 0.75, -1.0, 1.0);
        const int activeTaps = std::clamp(8 + static_cast<int>(std::lround(16.0 * c.spread)), 8, 24);

        if (activeTaps != haloCachedActiveTaps_ || std::abs(contour - haloCachedContour_) > 1.0e-4) {
            double sumEnvSq = 0.0;
            for (int i = 0; i < activeTaps; ++i) {
                const auto ui = static_cast<std::size_t>(i);
                const auto& p = kHaloPulses[ui];
                const double env = haloContourEnvelope(p.normTime, contour);
                const double tap = static_cast<double>(p.sign) * env;
                const double pan = static_cast<double>(p.pan);
                haloTapGainL_[ui] = tap * (0.707 - 0.293 * pan);
                haloTapGainR_[ui] = tap * (0.707 + 0.293 * pan);
                sumEnvSq += env * env;
            }
            const double norm = 1.05 / std::sqrt(std::max(sumEnvSq, 0.12));
            for (int i = 0; i < activeTaps; ++i) {
                const auto ui = static_cast<std::size_t>(i);
                haloTapGainL_[ui] *= norm;
                haloTapGainR_[ui] *= norm;
            }
            haloCachedActiveTaps_ = activeTaps;
            haloCachedContour_ = contour;
        }

        double earlyL = 0.0;
        double earlyR = 0.0;
        const double winSamp = winMs * 0.001 * sr_;
        const double haloMaxD = haloInL_.maxDelaySamples();
        for (int i = 0; i < activeTaps; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const double dSamp = std::clamp(kHaloPulses[ui].normTime * winSamp, 2.0, haloMaxD);
            earlyL += haloTapGainL_[ui] * haloInL_.read(dSamp);
            earlyR += haloTapGainR_[ui] * haloInR_.read(dSamp);
        }

        // Two cascaded stereo Schroeder allpass diffusers melt sparse impulses into lush velvet density.
        const double diffG = 0.35 + 0.28 * c.spread;
        const double diffL = haloDiff2L_.process(haloDiff1L_.process(earlyL, 0.0047 * sr_, diffG), 0.0113 * sr_, diffG);
        const double diffR = haloDiff2R_.process(haloDiff1R_.process(earlyR, 0.0053 * sr_, diffG), 0.0131 * sr_, diffG);

        // 4-line Kronecker halo diffuser with slow velvety spin and 140 Hz HPF + silky HF damping.
        lfoPhase_ = hba::dsp::frac(lfoPhase_ + (0.20 + 0.55 * swirl01) * dt_);
        const double hTheta = hba::dsp::kTwoPi * lfoPhase_;
        const double hSin = std::sin(hTheta);
        const double hCos = std::cos(hTheta);
        const std::array<double, 4> quadMod{hSin, hCos, -hSin, -hCos};
        const double modScale = 0.42 * (0.35 + 0.65 * swirl01);
        std::array<double, 4> fdnOut{};
        const double sizeScale = 0.55 + 1.55 * c.rate;
        for (std::size_t i = 0; i < 4u; ++i) {
            const double dSamp = std::clamp((haloBaseMs_[i] * sizeScale + modScale * quadMod[i]) * 0.001 * sr_, 4.0,
                                            haloFdn_[i].maxDelaySamples());
            fdnOut[i] = haloFdn_[i].read(dSamp);
        }
        if (haloCachedSpread_ < 0.0 || std::abs(c.spread - haloCachedSpread_) > 1.0e-4) {
            haloScat_ = hba::dsp::KroneckerScattering4::make(0.55 + 0.45 * c.spread);
            haloDampCoef_ = hba::dsp::onePoleCoef(0.000018 + 0.000040 * (1.0 - c.spread), dt_);
            haloCachedSpread_ = c.spread;
        }
        auto scattered = fdnOut;
        haloScat_.apply(scattered);

        const double decayFb = std::clamp(0.22 + 0.69 * c.depth, 0.18, 0.91);
        const double fb = decayFb + freeze01 * (0.985 - decayFb);
        const double ceil = 3.2 - 1.9 * drive01;
        const double asym = 0.20 * drive01;

        for (std::size_t i = 0; i < 4u; ++i) {
            haloHp_[i] += hp140Coef_ * (scattered[i] - haloHp_[i]);
            haloDamp_[i] += haloDampCoef_ * ((scattered[i] - haloHp_[i]) - haloDamp_[i]);
            const double inject = (i & 1u) == 0u ? diffL : diffR;
            haloFdn_[i].write(
                hba::dsp::EspBusSaturator::transfer((1.0 - freeze01) * inject * 0.56 + fb * haloDamp_[i], ceil, asym));
        }

        const double lateL = 0.55 * (fdnOut[0] + fdnOut[2]);
        const double lateR = 0.55 * (fdnOut[1] + fdnOut[3]);
        // At strong reverse suction (contour > 0.3), keep the dramatic rising reverse envelope front-and-center.
        const double lateScale = 1.0 - 0.24 * std::clamp((contour - 0.25) / 0.75, 0.0, 1.0) * (1.0 - 0.65 * c.depth);
        return {0.58 * diffL + 0.78 * lateScale * lateL, 0.58 * diffR + 0.78 * lateScale * lateR};
    }

    double sr_ = 48000.0;
    double dt_ = 1.0 / 48000.0;
    int nodeIndex_ = 0;

    hba::dsp::PhaserBank12 phaserL_;
    hba::dsp::PhaserBank12 phaserR_;
    hba::dsp::CubicDelayLine ddlL_;
    hba::dsp::CubicDelayLine ddlR_;
    hba::dsp::EspBusSaturator satL_;
    hba::dsp::EspBusSaturator satR_;
    hba::dsp::PhaserBank12::Coefs phaserCoefsL_{};
    hba::dsp::PhaserBank12::Coefs phaserCoefsR_{};
    double phaserPeak_ = 1.0;
    int phaserCoefTick_ = 0;
    double ddlHpL_ = 0.0;
    double ddlHpR_ = 0.0;
    double ddlLpL_ = 0.0;
    double ddlLpR_ = 0.0;
    hba::dsp::Smoother ddlMsSmoothL_;
    hba::dsp::Smoother ddlMsSmoothR_;
    double delaySlewCoef_ = 0.001;

    hba::dsp::DopplerOrbit3D doppler_;
    hba::dsp::CubicDelayLine dopFbL_;
    hba::dsp::CubicDelayLine dopFbR_;
    double dopLpL_ = 0.0;
    double dopLpR_ = 0.0;
    double dopplerStepTheta_ = 0.0;
    double dopplerThetaSmooth_ = 0.0;
    double dopplerStepCoef_ = 0.002;
    int dopplerLastStep_ = -1;
    bool dopplerPrimed_ = false;

    hba::dsp::VanDerPolOscFilter vdpL_;
    hba::dsp::VanDerPolOscFilter vdpR_;
    double vdpLpL_ = 0.0;
    double vdpLpR_ = 0.0;
    double vdpGate_ = 0.0;
    double vdpDrive_ = 0.0;
    double vdpGateAtk_ = 0.01;
    double vdpGateRel_ = 0.0002;

    hba::dsp::TunableCavity3Band cavityL_;
    hba::dsp::TunableCavity3Band cavityR_;
    hba::dsp::TunableCavity3Band::Coefs cavCoefsL_{};
    hba::dsp::TunableCavity3Band::Coefs cavCoefsR_{};
    double cavMaxGain_ = 1.0;
    int cavCoefTick_ = 0;
    hba::dsp::CubicDelayLine cabL_;
    hba::dsp::CubicDelayLine cabR_;
    double cabLpL_ = 0.0;
    double cabLpR_ = 0.0;

    hba::dsp::CubicDelayLine chorusL_;
    hba::dsp::CubicDelayLine chorusR_;
    double chorusFbL_ = 0.0;
    double chorusFbR_ = 0.0;
    double chorusHpL_ = 0.0;
    double chorusHpR_ = 0.0;
    double chorusLpL_ = 0.0;
    double chorusLpR_ = 0.0;

    hba::dsp::CubicDelayLine vortexL_;
    hba::dsp::CubicDelayLine vortexR_;
    double vortexHpL_ = 0.0;
    double vortexHpR_ = 0.0;
    double vortexDampL_ = 0.0;
    double vortexDampR_ = 0.0;
    hba::dsp::Smoother vortexBaseSmooth_;
    double vortexSlewCoef_ = 0.0005;
    double vortexRevPhase_ = 0.0;
    hba::dsp::KroneckerScattering4 vortexScat_{};
    double vortexDampCoef_ = 0.5;
    double vortexCachedMorph_ = -1.0;

    hba::dsp::CubicDelayLine pitchL_;
    hba::dsp::CubicDelayLine pitchR_;
    double pitchPhaseL_ = 0.0;
    double pitchPhaseR_ = 0.5;
    double pitchHpL_ = 0.0;
    double pitchHpR_ = 0.0;
    double pitchDampL_ = 0.0;
    double pitchDampR_ = 0.0;

    hba::dsp::CubicDelayLine haloInL_;
    hba::dsp::CubicDelayLine haloInR_;
    AllpassDelay haloDiff1L_;
    AllpassDelay haloDiff1R_;
    AllpassDelay haloDiff2L_;
    AllpassDelay haloDiff2R_;
    std::array<hba::dsp::CubicDelayLine, 4> haloFdn_;
    std::array<double, 4> haloBaseMs_{31.7, 43.1, 57.3, 73.9};
    std::array<double, 4> haloHp_{};
    std::array<double, 4> haloDamp_{};
    std::array<double, 24> haloTapGainL_{};
    std::array<double, 24> haloTapGainR_{};
    int haloCachedActiveTaps_ = -1;
    double haloCachedContour_ = -2.0;
    hba::dsp::KroneckerScattering4 haloScat_{};
    double haloDampCoef_ = 0.5;
    double haloCachedSpread_ = -1.0;
    hba::dsp::Smoother haloWinMsSmooth_;

    double hp140Coef_ = 0.018;
    double hp180Coef_ = 0.023;
    double lp5k5Coef_ = 0.51;
    double lp8k5Coef_ = 0.67;

    double lfoPhase_ = 0.0;
    double fmPhase_ = 0.0;
    double rmsSq_ = 0.0;
    double meterCoef_ = 0.001;
    double ctrlCoef_ = 0.004;
    double stateX_ = 0.0;
    double stateY_ = 0.0;
    FadedChoice<NodeEngine> engine_;
    double feed_ = 1.0;
    int lineSamples_ = 1;
    int mutedFor_ = 0;
    int quietFor_ = 1;
    double lastLvl_ = 0.0;
    hba::dsp::Smoother rateSmooth_;
    hba::dsp::Smoother depthSmooth_;
    hba::dsp::Smoother spreadSmooth_;
    hba::dsp::Smoother fbSmooth_;
    hba::dsp::Smoother lvlSmooth_;
};

} // namespace

struct Engine::Impl {
    double sr = 48000.0;
    double dt = 1.0 / 48000.0;
    hba::dsp::FilterRate filterRate = hba::dsp::FilterRate::make(48000.0);

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    ModSourceValues heldSources{};
    std::array<double, kModCount> prevModOut{};
    hba::dsp::NoteStack noteStack;
    int activeNote = -1;
    bool noteHeld = false;
    double targetKeyValue = 0.0;
    hba::dsp::Smoother keySmooth;
    bool subSplitActive = false;
    bool crossFbActive = false;
    std::atomic<double> lastBpm{120.0};

    std::array<NodeProcessor, kNodeCount> nodes;
    FadedChoice<Topology> topology;
    std::array<StereoPair, kNodeCount> prevNode{};
    std::array<hba::dsp::EspBusSaturator, kNodeCount * 2> fbSat;
    hba::dsp::EspBusSaturator wetDriveL;
    hba::dsp::EspBusSaturator wetDriveR;
    int osFactor = 2;
    hba::dsp::Oversampler driveOsL{}, driveOsR{};
    hba::dsp::Oversampler dryOsL{}, dryOsR{};
    hba::dsp::Oversampler subOsL{}, subOsR{};
    hba::dsp::Oversampler hiOsL{}, hiOsR{};
    std::array<double, kNodeCount * 2> fbHp{};
    std::array<double, kNodeCount * 2> fbLp{};
    hba::dsp::PassiveEnergyTank energyTank;

    hba::dsp::Lr4Split subSplitL;
    hba::dsp::Lr4Split subSplitR;
    hba::dsp::Filter postFilterL;
    hba::dsp::Filter postFilterR;
    hba::dsp::FilterCoefs postFilterCoefs;
    hba::dsp::TiltState tiltL;
    hba::dsp::TiltState tiltR;
    hba::dsp::Limiter limiter;

    hba::dsp::Smoother morphSmooth;
    hba::dsp::Smoother swirlSmooth;
    hba::dsp::Smoother freezeSmooth;
    hba::dsp::Smoother fbBtoASmooth;
    hba::dsp::Smoother fbDtoCSmooth;
    hba::dsp::Smoother fbSpiralSmooth;
    hba::dsp::Smoother mixSmooth;
    hba::dsp::Smoother widthSmooth;
    hba::dsp::Smoother outGainSmooth;
    hba::dsp::Smoother inGainSmooth;
    hba::dsp::Smoother limitSmooth;
    hba::dsp::Smoother subHzSmooth;
    hba::dsp::Smoother cutoffSmooth;
    hba::dsp::Smoother resSmooth;
    hba::dsp::Smoother shapeSmooth;
    hba::dsp::Smoother tiltSmooth;
    hba::dsp::Smoother driveSmooth;
    hba::dsp::Smoother duckSmooth;
    hba::dsp::Smoother ceilingSmooth;
    hba::dsp::Smoother subLockSmooth;

    double envLevel = 0.0;
    double duckGain = 1.0;
    double freePhaseQuarters = 0.0;
    double freeSec = 0.0;
    hba::core::ModPlayback<Motion> modPlayback{};
    double notePpq = 0.0;
    double noteSec = 0.0;
    double releasePpq = -1.0;
    std::uint32_t noteSeed = 0u;
    double fbEnergyBtoA = 0.0;
    double fbEnergyDtoC = 0.0;
    double fbEnergySpiral = 0.0;

    TelemetrySnapshot telemetry{};

    void prepare(double sampleRate, int oversamplingFactor = 2) {
        sr = std::clamp(std::isfinite(sampleRate) ? sampleRate : 48000.0, kMinSampleRate, kMaxSampleRate);
        dt = 1.0 / sr;
        osFactor =
            (oversamplingFactor == 1 || oversamplingFactor == 2 || oversamplingFactor == 4) ? oversamplingFactor : 2;
        filterRate = hba::dsp::FilterRate::make(sr);
        for (int i = 0; i < kNodeCount; ++i)
            nodes[static_cast<std::size_t>(i)].prepare(sr, i);
        for (auto& s : fbSat)
            s.prepare(sr);
        wetDriveL.prepare(sr * static_cast<double>(osFactor));
        wetDriveR.prepare(sr * static_cast<double>(osFactor));
        const int osPrep = osFactor > 1 ? osFactor : 2;
        driveOsL.prepare(osPrep);
        driveOsR.prepare(osPrep);
        dryOsL.prepare(osPrep);
        dryOsR.prepare(osPrep);
        subOsL.prepare(osPrep);
        subOsR.prepare(osPrep);
        hiOsL.prepare(osPrep);
        hiOsR.prepare(osPrep);
        energyTank.prepare(sr);
        postFilterL.prepare(sr);
        postFilterR.prepare(sr);
        limiter.prepare(sr);
        reset();
    }

    // What the nodes hold of their input: their lines, feedback, tank, filters, limiter and followers.
    void clearAudio() noexcept HBA_NONBLOCKING {
        for (auto& n : nodes)
            n.reset();
        topology.reset();
        for (auto& p : prevNode)
            p = {};
        for (auto& s : fbSat)
            s.reset();
        wetDriveL.reset();
        wetDriveR.reset();
        driveOsL.reset();
        driveOsR.reset();
        dryOsL.reset();
        dryOsR.reset();
        subOsL.reset();
        subOsR.reset();
        hiOsL.reset();
        hiOsR.reset();
        for (auto& x : fbHp)
            x = 0.0;
        for (auto& x : fbLp)
            x = 0.0;
        for (auto& x : prevModOut)
            x = 0.0;
        energyTank.reset();
        subSplitL.reset();
        subSplitR.reset();
        postFilterL.reset();
        postFilterR.reset();
        tiltL.reset();
        tiltR.reset();
        limiter.reset();
        envLevel = 0.0;
        duckGain = 1.0;
        fbEnergyBtoA = fbEnergyDtoC = fbEnergySpiral = 0.0;
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        keySmooth.reset();
        noteStack.clear();
        for (auto& x : heldSources)
            x = 0.0;
        activeNote = -1;
        noteHeld = false;
        targetKeyValue = 0.0;
        subSplitActive = false;
        crossFbActive = false;
        morphSmooth.reset();
        swirlSmooth.reset();
        freezeSmooth.reset();
        fbBtoASmooth.reset();
        fbDtoCSmooth.reset();
        fbSpiralSmooth.reset();
        mixSmooth.reset();
        widthSmooth.reset();
        outGainSmooth.reset();
        inGainSmooth.reset();
        limitSmooth.reset();
        subHzSmooth.reset();
        cutoffSmooth.reset();
        resSmooth.reset();
        shapeSmooth.reset();
        tiltSmooth.reset();
        driveSmooth.reset();
        duckSmooth.reset();
        ceilingSmooth.reset();
        subLockSmooth.reset();
        freePhaseQuarters = 0.0;
        freeSec = 0.0;
        modPlayback = {};
        notePpq = 0.0;
        noteSec = 0.0;
        releasePpq = -1.0;
        noteSeed = 0u;
        telemetry = {};
        telemetry.sampleRate = static_cast<float>(sr);
        telemetry.duckGain = 1.0f;
        telemetry.tankGain = 1.0f;
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) { impl_->prepare(48000.0); }
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int /*maxBlockSize*/, int oversamplingFactor) {
    impl_->prepare(sampleRate, oversamplingFactor);
}
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearAudio(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }

void Engine::noteOn(int midiNote) noexcept HBA_NONBLOCKING {
    const int clamped = std::clamp(midiNote, 0, 127);
    impl_->noteStack.push(clamped);
    impl_->activeNote = clamped;
    impl_->noteHeld = true;
    impl_->targetKeyValue = keySourceValue(static_cast<double>(clamped));
    impl_->notePpq = 0.0;
    impl_->noteSec = 0.0;
    impl_->releasePpq = -1.0;
    ++impl_->noteSeed;
}
void Engine::noteOff(int midiNote) noexcept HBA_NONBLOCKING {
    if (!impl_->noteStack.remove(midiNote))
        return;
    if (!impl_->noteStack.empty()) {
        impl_->activeNote = impl_->noteStack.top();
        impl_->targetKeyValue = keySourceValue(static_cast<double>(impl_->activeNote));
        return;
    }
    if (impl_->noteHeld) {
        impl_->noteHeld = false;
        if (impl_->releasePpq < 0.0)
            impl_->releasePpq = impl_->notePpq;
    }
}
void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING {
    impl_->heldSources[static_cast<std::size_t>(ModSource::bend)] = bendSourceValue(static_cast<double>(semitones));
}
void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    impl_->heldSources[static_cast<std::size_t>(ModSource::wheel)] = std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::setTimbre(float norm01) noexcept HBA_NONBLOCKING {
    impl_->heldSources[static_cast<std::size_t>(ModSource::slide)] =
        std::clamp(static_cast<double>(norm01) * 2.0 - 1.0, -1.0, 1.0);
}
void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->heldSources[static_cast<std::size_t>(ModSource::pressure)] =
        std::clamp(static_cast<double>(norm01), 0.0, 1.0);
}
void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    impl_->noteStack.clear();
    if (impl_->noteHeld && impl_->releasePpq < 0.0)
        impl_->releasePpq = impl_->notePpq;
    impl_->noteHeld = false;
    impl_->activeNote = -1;
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING {
    return impl_->limiter.latency() + (impl_->osFactor > 1 ? impl_->driveOsL.latencySamples() : 0);
}
int Engine::oversamplingFactor() const noexcept HBA_NONBLOCKING { return impl_->osFactor; }
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sr; }
const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

double Engine::tailSeconds(const Params& baseParams, const ModRoutes& routes) const noexcept {
    if (baseParams.on(ParamId::freeze))
        return std::numeric_limits<double>::infinity();

    // Every route at either end of its travel: a Motion lane, a macro or a key may raise a node's feedback, depth or
    // level, or move the post filter, after the host has asked. The resting state lies between the two.
    const auto [low, high] = Matrix::ends(baseParams, routes);
    const std::array<const Params*, 2> ends{&low, &high};
    const auto value = [&](std::size_t end, ParamId id) noexcept { return static_cast<double>((*ends[end])[id]); };

    const bool syncOn = baseParams.on(ParamId::tempoSync);
    const double obsBpm = impl_->lastBpm.load(std::memory_order_relaxed);
    const double refBpm = (obsBpm > 20.0) ? std::clamp(obsBpm, 60.0, 200.0) : 120.0;
    const auto nodeTail = [&](NodeEngine eng, double rate, double depth, double spread, double fb, double morph,
                              double swirl) noexcept {
        double t = 0.15;
        switch (eng) {
        case NodeEngine::phaserDdl: {
            const auto law = PhaserDdlLaw::make(rate, depth, spread, fb, morph, swirl, syncOn, refBpm);
            const double loopGain = std::clamp(fb * 0.58 + law.reinject * 0.42, 0.05, 0.86);
            const double cycles = -10.36 / std::log(std::max(loopGain, 0.05));
            t = std::max(0.25, (law.delayLeftMs * 0.001) * cycles + 0.22);
            break;
        }
        case NodeEngine::doppler:
            t = 0.35 + 0.8 * fb;
            break;
        case NodeEngine::vanDerPol:
            t = 0.65;
            break;
        case NodeEngine::cavity:
            t = 0.30 + 0.65 * fb;
            break;
        case NodeEngine::octaChorus:
            t = 0.28 + 0.65 * fb;
            break;
        case NodeEngine::vortex: {
            const double baseSec = vortexBaseMs(rate, morph, syncOn, refBpm) * 0.001;
            const double loopGain = std::clamp(fb * 0.74, 0.08, 0.74);
            const double cycles = -10.36 / std::log(std::max(loopGain, 0.08));
            t = std::max(0.50, baseSec * cycles + 0.35);
            break;
        }
        case NodeEngine::microPitch: {
            const double winSec = 0.036 + 0.064 * spread;
            const double loopGain = std::clamp(fb * 0.72, 0.08, 0.72);
            const double cycles = -10.36 / std::log(std::max(loopGain, 0.08));
            t = std::max(0.40, winSec * cycles + 0.30);
            break;
        }
        case NodeEngine::nonLinHalo: {
            const double winSec =
                (syncOn ? std::clamp(syncedDelayMs(rate, refBpm), 55.0, 520.0) : (55.0 + 440.0 * rate)) * 0.001;
            const double loopGain = std::clamp(0.22 + 0.69 * depth, 0.18, 0.91);
            const double avgDelaySec = 0.055 * (0.55 + 1.55 * rate);
            const double cycles = -10.36 / std::log(loopGain);
            t = winSec + avgDelaySec * cycles + 0.40;
            break;
        }
        case NodeEngine::count:
            break;
        }
        return t;
    };

    // Each node's longest ring over every corner of its controls' travel.
    double maxNodeTail = 0.12;
    for (int n = 0; n < kNodeCount; ++n) {
        if (std::max(value(0, nodeParam(n, NodeField::level)), value(1, nodeParam(n, NodeField::level))) <= 1.0e-3)
            continue;
        const auto eng = static_cast<NodeEngine>(baseParams.choice(nodeParam(n, NodeField::engine)));
        for (unsigned corner = 0; corner < 64u; ++corner) {
            const auto at = [&](unsigned bit, ParamId id) noexcept { return value((corner >> bit) & 1u, id); };
            const double t =
                nodeTail(eng, at(0, nodeParam(n, NodeField::rate)), at(1, nodeParam(n, NodeField::depth)),
                         at(2, nodeParam(n, NodeField::spread)), std::abs(at(3, nodeParam(n, NodeField::feedback))),
                         std::clamp(at(4, ParamId::morph), 0.0, 1.0), std::clamp(at(5, ParamId::swirl), 0.0, 1.0));
            maxNodeTail = std::max(maxNodeTail, t);
        }
    }

    // Include resonant Post Filter decay (especially tuned Comb+/Comb- and high-Q resonant shapes): it rings longest
    // at the lowest cutoff and the most resonance.
    double postTail = 0.0;
    const auto fltModel = static_cast<hba::dsp::FilterModel>(baseParams.choice(ParamId::filterModel));
    const double fltCutoff = std::max(20.0, std::min(value(0, ParamId::filterCutoff), value(1, ParamId::filterCutoff)));
    const double fltRes = std::clamp(std::max(value(0, ParamId::filterRes), value(1, ParamId::filterRes)), 0.0, 1.0);
    if (fltModel == hba::dsp::FilterModel::combPos || fltModel == hba::dsp::FilterModel::combNeg) {
        const double combFb =
            std::clamp(hba::dsp::CombTuning::kFeedbackFloor + fltRes * hba::dsp::CombTuning::kFeedbackSpan, 0.18, 0.96);
        const double delaySec = (fltModel == hba::dsp::FilterModel::combNeg ? 0.5 : 1.0) / fltCutoff;
        postTail = delaySec * (-10.36 / std::log(combFb)) + 0.15;
    } else if (fltModel != hba::dsp::FilterModel::thru && fltRes > 0.75) {
        postTail = (0.35 + 1.8 * (fltRes - 0.75) / 0.25) * std::clamp(250.0 / fltCutoff, 0.4, 3.0);
    }

    double crossFb = 0.0;
    for (std::size_t end = 0; end < ends.size(); ++end)
        for (const auto id : {ParamId::fbBtoA, ParamId::fbDtoC, ParamId::fbSpiral})
            crossFb = std::max(crossFb, std::abs(value(end, id)));
    const double crossMult = 1.0 + 3.4 * crossFb * crossFb;
    return std::clamp(std::max(maxNodeTail * crossMult, postTail), 0.20, 16.0);
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;

    const hba::dsp::ScopedFlushDenormals noDenormals;
    auto& d = *impl_;

    const double bpm =
        std::clamp(std::isfinite(transport.bpm) && transport.bpm > 10.0 ? transport.bpm : 120.0, 20.0, 400.0);
    d.lastBpm.store(bpm, std::memory_order_relaxed);
    const double quartersPerSample = (bpm / 60.0) * d.dt;
    if (transport.playing && std::isfinite(transport.ppq)) {
        d.freePhaseQuarters = transport.ppq;
    }

    const double smoothCoef = hba::dsp::onePoleCoef(0.006, d.dt);
    const double fastCoef = hba::dsp::onePoleCoef(0.008, d.dt);
    const double ctrlSmoothCoef = hba::dsp::onePoleCoef(0.006, static_cast<double>(kControlInterval) * d.dt);
    const double keyGlideCoef = hba::dsp::onePoleCoef(
        std::max(0.0005, static_cast<double>(params[ParamId::glide]) * 0.001) / kFollowerTimeConstants,
        static_cast<double>(kControlInterval) * d.dt);
    const double fbHpCoef = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 140.0), d.dt);
    const double fbLpCoef = hba::dsp::onePoleCoef(1.0 / (hba::dsp::kTwoPi * 9000.0), d.dt); // 140 Hz - 9 kHz bus window
    const double energyMeterCoef = hba::dsp::onePoleCoef(0.045, d.dt);

    const bool useSidechain = (params.choice(ParamId::envSource) == static_cast<int>(EnvSource::sidechain)) &&
                              (scLeft != nullptr || scRight != nullptr);
    const double targetSubLock = params.on(ParamId::subLock) ? 1.0 : 0.0;
    const auto wantedTopology = static_cast<Topology>(params.choice(ParamId::topology));
    const auto filterModel = static_cast<hba::dsp::FilterModel>(params.choice(ParamId::filterModel));

    const double targetFreeze = params.on(ParamId::freeze) ? 1.0 : 0.0;
    const double targetLimit = params.on(ParamId::limit) ? 1.0 : 0.0;
    const bool tempoSync = params.on(ParamId::tempoSync);

    double blockInPeakL = 0.0;
    double blockInPeakR = 0.0;
    double blockOutPeakL = 0.0;
    double blockOutPeakR = 0.0;
    double worstLimiterGain = 1.0;

    Params playedParams = params;
    ModSourceValues sources{};
    Matrix::Sends sends{};
    ModConfigs modCfgs{};
    double lastEffMorph = static_cast<double>(params[ParamId::morph]);
    double lastEffSwirl = static_cast<double>(params[ParamId::swirl]);
    double lastTankGain = 1.0;

    std::array<NodeControl, kNodeCount> nodeCtrl{};
    double envSensGain = hba::dsp::dbToGain(static_cast<double>(params[ParamId::envSens]));
    double envAtkCoef = hba::dsp::onePoleCoef(
        std::max(0.001, static_cast<double>(params[ParamId::envAttack]) * 0.001) / kFollowerTimeConstants, d.dt);
    double envRelCoef = hba::dsp::onePoleCoef(
        std::max(0.005, static_cast<double>(params[ParamId::envRelease]) * 0.001) / kFollowerTimeConstants, d.dt);
    double targetDrive01 = static_cast<double>(params[ParamId::drive]);
    double targetDuckAmt = static_cast<double>(params[ParamId::duck]);
    double targetInGain = hba::dsp::dbToGain(static_cast<double>(params[ParamId::inputGain]));
    double targetOutGain = hba::dsp::dbToGain(static_cast<double>(params[ParamId::outputGain]));
    double targetCeilingLin = hba::dsp::dbToGain(static_cast<double>(params[ParamId::ceiling]));
    double envToMorph = static_cast<double>(params[ParamId::envToMorph]);

    hba::dsp::SvfCoefs subCoefs = hba::dsp::butterworth(static_cast<double>(params[ParamId::subShieldHz]), d.sr);
    hba::dsp::TiltCoefs tiltCoefs = hba::dsp::TiltCoefs::make(static_cast<double>(params[ParamId::tilt]), d.sr);

    hba::dsp::LaneClock lastClock{};
    int lastControlSample = 0;
    auto updateControl = [&](int sampleOffset) noexcept HBA_NONBLOCKING {
        const int elapsed = std::max(0, sampleOffset - lastControlSample);
        lastControlSample = sampleOffset;
        if (elapsed > 0) {
            const double stepSec = static_cast<double>(elapsed) * d.dt;
            const double stepQ = static_cast<double>(elapsed) * quartersPerSample;
            d.freeSec += stepSec;
            d.noteSec += stepSec;
            d.notePpq += stepQ;
        }
        const double ppqNow = d.freePhaseQuarters + static_cast<double>(sampleOffset) * quartersPerSample;
        hba::dsp::LaneClock clock{};
        clock.hostPpq = ppqNow;
        clock.notePpq = d.notePpq;
        clock.freeSec = d.freeSec;
        clock.noteSec = d.noteSec;
        clock.releasePpq = d.releasePpq;
        clock.seed = d.noteSeed;
        lastClock = clock;

        // Smooth MIDI Key source with ParamId::glide.
        d.heldSources[static_cast<std::size_t>(ModSource::key)] = d.keySmooth.step(d.targetKeyValue, keyGlideCoef);

        sources = restingSources(params, d.heldSources);
        for (int m = 0; m < kModCount; ++m)
            sources[static_cast<std::size_t>(modulatorSource(m))] = d.prevModOut[static_cast<std::size_t>(m)];
        sources[static_cast<std::size_t>(ModSource::env)] = std::clamp(d.envLevel, 0.0, 1.0);

        double motionVal = 0.0;
        modCfgs = runModulators(params, d.routes, d.curves, clock, sources, motionVal, d.modPlayback);
        for (int m = 0; m < kModCount; ++m)
            d.prevModOut[static_cast<std::size_t>(m)] = sources[static_cast<std::size_t>(modulatorSource(m))];

        // First pass evaluates Morph/Swirl targets + Env->Morph, then feeds live Morph/Swirl back into sources.
        const auto sumsPre = modSums(d.routes, sources);
        envToMorph = Matrix::moved(params, sumsPre, ParamId::envToMorph);
        const double morphBase = Matrix::moved(params, sumsPre, ParamId::morph);
        const double swirlBase = Matrix::moved(params, sumsPre, ParamId::swirl);
        lastEffMorph = std::clamp(morphBase + envToMorph * d.envLevel, 0.0, 1.0);
        lastEffSwirl = std::clamp(swirlBase, 0.0, 1.0);

        sources[static_cast<std::size_t>(ModSource::morph)] = lastEffMorph;
        sources[static_cast<std::size_t>(ModSource::swirl)] = lastEffSwirl;

        const auto sums = modSums(d.routes, sources, sends);
        playedParams = Matrix::apply(params, sums);
        playedParams[ParamId::morph] = static_cast<float>(lastEffMorph);
        playedParams[ParamId::swirl] = static_cast<float>(lastEffSwirl);
        playedParams[ParamId::motion] = static_cast<float>(motionVal);
        for (int m = 0; m < kModCount; ++m) {
            const ParamId spId = modParam(m, ModField::speed);
            playedParams[spId] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(playedParams[spId])));
        }

        for (int n = 0; n < kNodeCount; ++n) {
            auto& nc = nodeCtrl[static_cast<std::size_t>(n)];
            nc.engine = static_cast<NodeEngine>(params.choice(nodeParam(n, NodeField::engine)));
            nc.rate = static_cast<double>(playedParams[nodeParam(n, NodeField::rate)]);
            nc.depth = static_cast<double>(playedParams[nodeParam(n, NodeField::depth)]);
            nc.spread = static_cast<double>(playedParams[nodeParam(n, NodeField::spread)]);
            nc.feedback = static_cast<double>(playedParams[nodeParam(n, NodeField::feedback)]);
            nc.level = static_cast<double>(playedParams[nodeParam(n, NodeField::level)]);
        }

        envSensGain = hba::dsp::dbToGain(static_cast<double>(playedParams[ParamId::envSens]));
        envAtkCoef = hba::dsp::onePoleCoef(
            std::max(0.001, static_cast<double>(playedParams[ParamId::envAttack]) * 0.001) / kFollowerTimeConstants,
            d.dt);
        envRelCoef = hba::dsp::onePoleCoef(
            std::max(0.005, static_cast<double>(playedParams[ParamId::envRelease]) * 0.001) / kFollowerTimeConstants,
            d.dt);

        const double subSplitHz =
            d.subHzSmooth.step(static_cast<double>(playedParams[ParamId::subShieldHz]), ctrlSmoothCoef);
        const double postCutoffHz =
            d.cutoffSmooth.step(static_cast<double>(playedParams[ParamId::filterCutoff]), ctrlSmoothCoef);
        const double postRes = d.resSmooth.step(static_cast<double>(playedParams[ParamId::filterRes]), ctrlSmoothCoef);
        const double postShape =
            d.shapeSmooth.step(static_cast<double>(playedParams[ParamId::filterShape]), ctrlSmoothCoef);
        const double tiltDb = d.tiltSmooth.step(static_cast<double>(playedParams[ParamId::tilt]), ctrlSmoothCoef);
        targetDrive01 = static_cast<double>(playedParams[ParamId::drive]);
        targetDuckAmt = static_cast<double>(playedParams[ParamId::duck]);
        targetInGain = hba::dsp::dbToGain(static_cast<double>(playedParams[ParamId::inputGain]));
        targetOutGain = hba::dsp::dbToGain(static_cast<double>(playedParams[ParamId::outputGain]));
        targetCeilingLin = hba::dsp::dbToGain(static_cast<double>(playedParams[ParamId::ceiling]));

        subCoefs = hba::dsp::butterworth(subSplitHz, d.sr);
        d.postFilterCoefs.set({filterModel, postCutoffHz, postRes, postShape}, d.filterRate);
        tiltCoefs = hba::dsp::TiltCoefs::make(tiltDb, d.sr);
    };

    for (int i = 0; i < numSamples; ++i) {
        if ((i % kControlInterval) == 0)
            updateControl(i);

        const double inGain = d.inGainSmooth.step(targetInGain, fastCoef);
        const double rawL = clampFinite(static_cast<double>(left[i]), -16.0, 16.0) * inGain;
        const double rawR = clampFinite(static_cast<double>(right[i]), -16.0, 16.0) * inGain;
        blockInPeakL = std::max(blockInPeakL, std::abs(rawL));
        blockInPeakR = std::max(blockInPeakR, std::abs(rawR));

        const double drive01 = d.driveSmooth.step(targetDrive01, fastCoef);
        const double duckAmt = d.duckSmooth.step(targetDuckAmt, fastCoef);
        const double ceilingLin = d.ceilingSmooth.step(targetCeilingLin, fastCoef);
        const double subLockMix = d.subLockSmooth.step(targetSubLock, fastCoef);

        // Stereo envelope follower (main input or external sidechain).
        const double detL =
            useSidechain ? (scLeft != nullptr ? clampFinite(static_cast<double>(scLeft[i]), -16.0, 16.0) : 0.0) : rawL;
        const double detR =
            useSidechain ? (scRight != nullptr ? clampFinite(static_cast<double>(scRight[i]), -16.0, 16.0) : detL)
                         : rawR;
        const double detPeak = std::min(4.0, std::max(std::abs(detL), std::abs(detR)) * envSensGain);
        const double envCoef = detPeak > d.envLevel ? envAtkCoef : envRelCoef;
        d.envLevel += envCoef * (detPeak - d.envLevel);
        d.duckGain = 1.0 / (1.0 + 4.5 * duckAmt * d.envLevel);

        const double effMorph = d.morphSmooth.step(lastEffMorph, smoothCoef);
        const double effSwirl = d.swirlSmooth.step(lastEffSwirl, smoothCoef);
        const double freezeNow = d.freezeSmooth.step(targetFreeze, fastCoef);
        const double fbBtoA =
            d.fbBtoASmooth.step(static_cast<double>(playedParams[ParamId::fbBtoA]) * 0.82, smoothCoef);
        const double fbDtoC =
            d.fbDtoCSmooth.step(static_cast<double>(playedParams[ParamId::fbDtoC]) * 0.82, smoothCoef);
        const double fbSpiral =
            d.fbSpiralSmooth.step(static_cast<double>(playedParams[ParamId::fbSpiral]) * 0.82, smoothCoef);
        const double mixNow = d.mixSmooth.step(static_cast<double>(playedParams[ParamId::mix]), fastCoef);
        const double widthNow = d.widthSmooth.step(static_cast<double>(playedParams[ParamId::width]), fastCoef);
        const double outGain = d.outGainSmooth.step(targetOutGain, fastCoef);
        const double limitAmt = d.limitSmooth.step(targetLimit, fastCoef);

        // LR4 Mono Sub Shield: splits below subShieldHz into phase-coherent mono that bypasses stereo smearing.
        double subL = 0.0, subR = 0.0;
        double hiL = rawL, hiR = rawR;
        if (subLockMix > 1.0e-4) {
            d.subSplitL.process(subCoefs, rawL, subL, hiL);
            d.subSplitR.process(subCoefs, rawR, subR, hiR);
            d.subSplitActive = true;
        } else if (d.subSplitActive) {
            d.subSplitL.reset();
            d.subSplitR.reset();
            d.subOsL.reset();
            d.subOsR.reset();
            d.hiOsL.reset();
            d.hiOsR.reset();
            d.subSplitActive = false;
        }
        const double feedL = rawL + subLockMix * (hiL - rawL);
        const double feedR = rawR + subLockMix * (hiR - rawR);

        // Saturating, passively regulated cross-feedback state buses (DP/4 ESP architecture).
        std::array<double, 8> fbState{};
        const bool anyCrossFb = std::abs(fbBtoA) > 1.0e-6 || std::abs(fbDtoC) > 1.0e-6 || std::abs(fbSpiral) > 1.0e-6;
        if (anyCrossFb) {
            const double busCeil = 3.2 - 1.9 * drive01;
            const double busAsym = 0.20 * drive01;
            for (int n = 0; n < kNodeCount; ++n) {
                const auto un = static_cast<std::size_t>(n);
                const std::size_t iL = un * 2u;
                const std::size_t iR = iL + 1u;
                d.fbHp[iL] += fbHpCoef * (d.prevNode[un].l - d.fbHp[iL]);
                d.fbHp[iR] += fbHpCoef * (d.prevNode[un].r - d.fbHp[iR]);
                d.fbLp[iL] += fbLpCoef * ((d.prevNode[un].l - d.fbHp[iL]) - d.fbLp[iL]);
                d.fbLp[iR] += fbLpCoef * ((d.prevNode[un].r - d.fbHp[iR]) - d.fbLp[iR]);
                fbState[iL] = d.fbSat[iL].process(d.fbLp[iL], busCeil, busAsym);
                fbState[iR] = d.fbSat[iR].process(d.fbLp[iR], busCeil, busAsym);
            }
            lastTankGain = d.energyTank.regulate(fbState, 0.95);
            for (double& s : fbState)
                s *= lastTankGain;
            d.crossFbActive = true;
        } else {
            if (d.crossFbActive) {
                for (auto& s : d.fbSat)
                    s.reset();
                for (auto& x : d.fbHp)
                    x = 0.0;
                for (auto& x : d.fbLp)
                    x = 0.0;
                d.energyTank.reset();
                d.crossFbActive = false;
            }
            lastTankGain = 1.0;
        }

        const StereoPair fbA{fbState[0], fbState[1]};
        const StereoPair fbB{fbState[2], fbState[3]};
        const StereoPair fbC{fbState[4], fbState[5]};
        const StereoPair fbD{fbState[6], fbState[7]};

        const StereoPair xIn{feedL, feedR};
        const double inputPeak = std::max(std::abs(feedL), std::abs(feedR));
        d.topology.step(wantedTopology, d.dt, true);
        const double topologyGain = d.topology.gain();
        const auto processNode = [&](std::size_t index, StereoPair input) noexcept HBA_NONBLOCKING {
            return d.nodes[index].process(input, nodeCtrl[index], effMorph, effSwirl, freezeNow, drive01, tempoSync,
                                          bpm, d.envLevel, inputPeak, topologyGain);
        };
        StereoPair outA{}, outB{}, outC{}, outD{}, wet{};

        switch (d.topology.active()) {
        case Topology::serial: {
            const StereoPair inA{xIn.l + fbBtoA * fbB.l + fbSpiral * fbD.l, xIn.r + fbBtoA * fbB.r + fbSpiral * fbD.r};
            outA = processNode(0, inA);
            outB = processNode(1, outA);
            const StereoPair inC{outB.l + fbDtoC * fbD.l, outB.r + fbDtoC * fbD.r};
            outC = processNode(2, inC);
            outD = processNode(3, outC);
            wet = outD;
            break;
        }
        case Topology::dual: {
            const StereoPair inA{xIn.l + fbBtoA * fbB.l + 0.55 * fbSpiral * fbD.l,
                                 xIn.r + fbBtoA * fbB.r + 0.55 * fbSpiral * fbD.r};
            outA = processNode(0, inA);
            outB = processNode(1, outA);

            const StereoPair inC{xIn.l + fbDtoC * fbD.l + 0.55 * fbSpiral * fbB.l,
                                 xIn.r + fbDtoC * fbD.r + 0.55 * fbSpiral * fbB.r};
            outC = processNode(2, inC);
            outD = processNode(3, outC);
            // Strip raw dry pass-through from inactive/partial parallel branches so muted nodes never comb-filter.
            const double dry1 = (1.0 - d.nodes[0].smoothedLevel()) * (1.0 - d.nodes[1].smoothedLevel());
            const double dry2 = (1.0 - d.nodes[2].smoothedLevel()) * (1.0 - d.nodes[3].smoothedLevel());
            const double w1 = 1.0 - dry1;
            const double w2 = 1.0 - dry2;
            const double maxW = std::max(w1, w2);
            const double norm = 1.0 / std::sqrt(std::max(1.0, w1 * w1 + w2 * w2));
            const StereoPair wet1{outB.l - dry1 * inA.l, outB.r - dry1 * inA.r};
            const StereoPair wet2{outD.l - dry2 * inC.l, outD.r - dry2 * inC.r};
            wet = {(1.0 - maxW) * xIn.l + norm * (wet1.l + wet2.l), (1.0 - maxW) * xIn.r + norm * (wet1.r + wet2.r)};
            break;
        }
        case Topology::quad: {
            const StereoPair inA{xIn.l + fbBtoA * fbB.l + fbSpiral * fbD.l, xIn.r + fbBtoA * fbB.r + fbSpiral * fbD.r};
            const StereoPair inB{xIn.l + fbBtoA * fbA.l, xIn.r + fbBtoA * fbA.r};
            const StereoPair inC{xIn.l + fbDtoC * fbD.l, xIn.r + fbDtoC * fbD.r};
            const StereoPair inD{xIn.l + fbDtoC * fbC.l + fbSpiral * fbA.l, xIn.r + fbDtoC * fbC.r + fbSpiral * fbA.r};
            outA = processNode(0, inA);
            outB = processNode(1, inB);
            outC = processNode(2, inC);
            outD = processNode(3, inD);
            const double lA = d.nodes[0].smoothedLevel();
            const double lB = d.nodes[1].smoothedLevel();
            const double lC = d.nodes[2].smoothedLevel();
            const double lD = d.nodes[3].smoothedLevel();
            const double maxW = std::max(std::max(lA, lB), std::max(lC, lD));
            const double norm = 1.0 / std::sqrt(std::max(1.0, lA * lA + lB * lB + lC * lC + lD * lD));
            const double sumL = (outA.l - (1.0 - lA) * inA.l) + (outB.l - (1.0 - lB) * inB.l) +
                                (outC.l - (1.0 - lC) * inC.l) + (outD.l - (1.0 - lD) * inD.l);
            const double sumR = (outA.r - (1.0 - lA) * inA.r) + (outB.r - (1.0 - lB) * inB.r) +
                                (outC.r - (1.0 - lC) * inC.r) + (outD.r - (1.0 - lD) * inD.r);
            wet = {(1.0 - maxW) * xIn.l + norm * sumL, (1.0 - maxW) * xIn.r + norm * sumR};
            break;
        }
        case Topology::cross: {
            const StereoPair inA{xIn.l + fbBtoA * fbB.l + fbSpiral * fbC.l, xIn.r + fbBtoA * fbB.r + fbSpiral * fbC.r};
            const StereoPair inC{xIn.l + fbDtoC * fbD.l - fbSpiral * fbA.l, xIn.r + fbDtoC * fbD.r - fbSpiral * fbA.r};
            outA = processNode(0, inA);
            outC = processNode(2, inC);

            const StereoPair inB{0.70710678 * (outA.l + 0.45 * outC.l) + 0.35 * fbSpiral * fbD.l,
                                 0.70710678 * (outA.r + 0.45 * outC.r) + 0.35 * fbSpiral * fbD.r};
            const StereoPair inD{0.70710678 * (outC.l - 0.45 * outA.l) + 0.35 * fbSpiral * fbB.l,
                                 0.70710678 * (outC.r - 0.45 * outA.r) + 0.35 * fbSpiral * fbB.r};
            outB = processNode(1, inB);
            outD = processNode(3, inD);
            wet = {0.70710678 * (outB.l + outD.l), 0.70710678 * (outB.r + outD.r)};
            break;
        }
        case Topology::count:
            break;
        }

        // A change of topology passes through the input, which every topology plays when its nodes are at Level 0.
        if (topologyGain < 1.0)
            wet = {xIn.l + topologyGain * (wet.l - xIn.l), xIn.r + topologyGain * (wet.r - xIn.r)};

        d.prevNode[0] = outA;
        d.prevNode[1] = outB;
        d.prevNode[2] = outC;
        d.prevNode[3] = outD;

        const double eBtoA = std::abs(fbBtoA) * std::max(std::abs(fbB.l), std::abs(fbB.r));
        const double eDtoC = std::abs(fbDtoC) * std::max(std::abs(fbD.l), std::abs(fbD.r));
        const double eSp = std::abs(fbSpiral) * std::max(std::abs(fbD.l), std::abs(fbD.r));
        d.fbEnergyBtoA += energyMeterCoef * (eBtoA - d.fbEnergyBtoA);
        d.fbEnergyDtoC += energyMeterCoef * (eDtoC - d.fbEnergyDtoC);
        d.fbEnergySpiral += energyMeterCoef * (eSp - d.fbEnergySpiral);

        // ESP wet bus asymmetric saturation (1x/2x/4x HIIR oversampled; unity pass-through at drive == 0 so latency
        // stays constant). Matched HIIR passes on dry/split keep Mix=50% and Sub Shield notch-free.
        const auto runDriveOs = [&](hba::dsp::Oversampler& os, hba::dsp::EspBusSaturator& sat, double x, bool active,
                                    const EspWetDriveLaw& law) noexcept HBA_NONBLOCKING -> double {
            if (d.osFactor <= 1)
                return active ? sat.process(x * law.pre, 1.0, law.asym) * law.comp : x;
            float up[4]{};
            float dn[4]{};
            os.up(static_cast<float>(x), up);
            for (int k = 0; k < d.osFactor; ++k) {
                dn[k] = active ? static_cast<float>(sat.process(static_cast<double>(up[k]) * law.pre, 1.0, law.asym) *
                                                    law.comp)
                               : up[k];
            }
            return static_cast<double>(os.down(dn));
        };
        const auto passOs = [&](hba::dsp::Oversampler& os, double x) noexcept HBA_NONBLOCKING -> double {
            if (d.osFactor <= 1)
                return x;
            float up[4]{};
            os.up(static_cast<float>(x), up);
            return static_cast<double>(os.down(up));
        };
        const bool driveOn = drive01 > 1.0e-4;
        const auto satLaw = driveOn ? EspWetDriveLaw::make(drive01) : EspWetDriveLaw{};
        if (!driveOn) {
            d.wetDriveL.reset();
            d.wetDriveR.reset();
        }
        wet.l = runDriveOs(d.driveOsL, d.wetDriveL, wet.l, driveOn, satLaw);
        wet.r = runDriveOs(d.driveOsR, d.wetDriveR, wet.r, driveOn, satLaw);
        const double dryAlignedL = passOs(d.dryOsL, rawL);
        const double dryAlignedR = passOs(d.dryOsR, rawR);
        double subAlignedL = subL, subAlignedR = subR, hiAlignedL = hiL, hiAlignedR = hiR;
        if (subLockMix > 1.0e-4) {
            subAlignedL = passOs(d.subOsL, subL);
            subAlignedR = passOs(d.subOsR, subR);
            hiAlignedL = passOs(d.hiOsL, hiL);
            hiAlignedR = passOs(d.hiOsR, hiR);
        }
        const double monoSub = 0.5 * (subAlignedL + subAlignedR);

        // Post Filter (23 studio models + Thru) & 1 kHz bilinear Tilt EQ on wet path.
        double wL = d.postFilterL.process(d.postFilterCoefs, wet.l, -1.0);
        double wR = d.postFilterR.process(d.postFilterCoefs, wet.r, +1.0);
        wL = d.tiltL.process(tiltCoefs, wL);
        wR = d.tiltR.process(tiltCoefs, wR);

        // Stereo Mid/Side width control on the wet high band.
        const double mid = 0.5 * (wL + wR);
        const double side = 0.5 * (wL - wR) * widthNow;
        wL = (mid + side) * d.duckGain;
        wR = (mid - side) * d.duckGain;

        // Phase-aligned wet/dry blend: when Sub Shield is active, blend in the LR4 split domain so
        // low and high bands share the exact -180 deg crossover phase (zero cancellation at subShieldHz).
        const double dryG = equalPowerDry(mixNow);
        const double wetG = equalPowerWet(mixNow);
        const double fullOutL = dryG * dryAlignedL + wetG * wL;
        const double fullOutR = dryG * dryAlignedR + wetG * wR;
        const double lowOutL = (1.0 - mixNow) * subAlignedL + mixNow * monoSub;
        const double lowOutR = (1.0 - mixNow) * subAlignedR + mixNow * monoSub;
        const double splitOutL = lowOutL + (dryG * hiAlignedL + wetG * wL);
        const double splitOutR = lowOutR + (dryG * hiAlignedR + wetG * wR);
        double outL = (fullOutL + subLockMix * (splitOutL - fullOutL)) * outGain;
        double outR = (fullOutR + subLockMix * (splitOutR - fullOutR)) * outGain;

        d.limiter.process(outL, outR, ceilingLin, limitAmt);
        worstLimiterGain = std::min(worstLimiterGain, d.limiter.gain());

        outL = clampFinite(outL, -8.0, 8.0);
        outR = clampFinite(outR, -8.0, 8.0);
        blockOutPeakL = std::max(blockOutPeakL, std::abs(outL));
        blockOutPeakR = std::max(blockOutPeakR, std::abs(outR));

        left[i] = static_cast<float>(outL);
        right[i] = static_cast<float>(outR);
    }

    const int rem = numSamples - lastControlSample;
    if (rem > 0) {
        d.freeSec += static_cast<double>(rem) * d.dt;
        d.noteSec += static_cast<double>(rem) * d.dt;
        d.notePpq += static_cast<double>(rem) * quartersPerSample;
    }
    if (!transport.playing || !std::isfinite(transport.ppq))
        d.freePhaseQuarters += static_cast<double>(numSamples) * quartersPerSample;
    else
        d.freePhaseQuarters = transport.ppq + static_cast<double>(numSamples) * quartersPerSample;

    // Publish lock-free telemetry snapshot once per audio block.
    auto& tel = d.telemetry;
    tel.sampleRate = static_cast<float>(d.sr);
    tel.bpm = static_cast<float>(bpm);
    tel.active = (blockInPeakL > 1.0e-5 || blockInPeakR > 1.0e-5 || blockOutPeakL > 1.0e-5 || blockOutPeakR > 1.0e-5);
    tel.note = d.activeNote;
    tel.noteHeld = d.noteHeld;

    tel.envLevel = static_cast<float>(std::clamp(d.envLevel, 0.0, 1.0));
    tel.duckGain = static_cast<float>(std::clamp(d.duckGain, 0.0, 1.0));
    tel.effectiveMorph = static_cast<float>(std::clamp(lastEffMorph, 0.0, 1.0));
    tel.effectiveSwirl = static_cast<float>(std::clamp(lastEffSwirl, 0.0, 1.0));
    tel.tankGain = static_cast<float>(std::clamp(lastTankGain, 0.0, 1.0));

    for (int n = 0; n < kNodeCount; ++n) {
        const auto un = static_cast<std::size_t>(n);
        tel.nodeLevel[un] = d.nodes[un].levelRms();
        tel.nodePhase[un] = d.nodes[un].phase01();
        tel.nodeStateX[un] = d.nodes[un].stateX();
        tel.nodeStateY[un] = d.nodes[un].stateY();
    }
    tel.fbEnergyBtoA = static_cast<float>(std::clamp(d.fbEnergyBtoA, 0.0, 1.0));
    tel.fbEnergyDtoC = static_cast<float>(std::clamp(d.fbEnergyDtoC, 0.0, 1.0));
    tel.fbEnergySpiral = static_cast<float>(std::clamp(d.fbEnergySpiral, 0.0, 1.0));

    tel.outPeakL = static_cast<float>(blockOutPeakL);
    tel.outPeakR = static_cast<float>(blockOutPeakR);
    tel.gainReductionDb =
        worstLimiterGain < 0.9999 ? static_cast<float>(-hba::dsp::gainToDb(std::max(worstLimiterGain, 1.0e-4))) : 0.0f;

    for (std::size_t idx = 0; idx < tel.played.size(); ++idx) {
        const auto id = static_cast<ParamId>(idx);
        const auto dest = modDestFor(id);
        const double value = static_cast<double>(playedParams[id]);
        tel.played[idx] = static_cast<float>(dest ? hba::core::displayValue(modDestInfo(*dest), value) : value);
    }
    for (std::size_t s = 0; s < static_cast<std::size_t>(kModSourceCount); ++s)
        tel.source[s] = static_cast<float>(sources[s]);
    for (std::size_t r = 0; r < static_cast<std::size_t>(kModSlotCount); ++r)
        tel.route[r] = static_cast<float>(sends[r]);
    for (int m = 0; m < kModCount; ++m) {
        const auto um = static_cast<std::size_t>(m);
        const auto time = hba::dsp::resolveLaneTime(modCfgs, m);
        tel.modTime[um] = time;
        tel.modPhase[um] = static_cast<float>(hba::dsp::resolveLanePhase(modCfgs, m, lastClock));
        tel.modValue[um] = static_cast<float>(sources[static_cast<std::size_t>(modulatorSource(m))]);
        tel.modClock[um] = time.mode == ModMode::freeRun      ? lastClock.freeSec
                           : time.mode == ModMode::freeRetrig ? lastClock.noteSec
                           : time.mode == ModMode::sync       ? lastClock.hostPpq
                                                              : lastClock.notePpq;
    }
}

} // namespace co
