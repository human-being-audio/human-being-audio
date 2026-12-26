// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Backplane's 11 zero-allocation, [[clang::nonblocking]] modular FX processors.
// Every module runs stereo at the lane's oversampled rate (1x/2x/4x HIIR matched across all 3 lanes).
#pragma once

#include "bn/dsp_law.h"
#include "bn/lut_adaa.h"
#include "bn/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/allpass.h>
#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>
#include <hba/dsp/freq_shift.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/spice_drive.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/transient_split.h>
#include <hba/dsp/va_filter.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace bn::dsp {

// At this Amt or less a module that mixes itself in by Amt plays the dry sound. It empties itself there, or it would
// bring what it held back with it.
inline constexpr double kIdleAmt = 1.0e-5;

struct SlotContext {
    double osRate = 48000.0;
    double midiHz = 110.0;
    bool midiActive = false;
    double curveDrive = 0.45;
    const LutAdaa2Table* lutTable = nullptr;
    std::uint64_t lutVersion = 0;
};

// Drawable Poly-ADAA2 LUT Shaper (DAFx 2025/26 exact piecewise-linear ADAA2)
struct LutAdaaModule {
    static constexpr int kLatency = 1;
    LutAdaa2Processor procL{};
    LutAdaa2Processor procR{};
    hba::dsp::DcBlocker dcL{};
    hba::dsp::DcBlocker dcR{};
    double dry1L = 0.0;
    double dry1R = 0.0;
    std::uint64_t seenVersion = 0;
    double lastIn = 0.0;

    void prepare(double osRate) noexcept HBA_NONBLOCKING {
        dcL.prepare(16.0, osRate);
        dcR.prepare(16.0, osRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        procL.reset();
        procR.reset();
        dcL.reset();
        dcR.reset();
        dry1L = dry1R = 0.0;
        lastIn = 0.0;
    }

    void process(double& l, double& r, double amt, double tone, double ch,
                 const SlotContext& ctx) noexcept HBA_NONBLOCKING {
        if (ctx.lutTable == nullptr)
            return;
        if (seenVersion != ctx.lutVersion) {
            procL.syncTable(*ctx.lutTable);
            procR.syncTable(*ctx.lutTable);
            seenVersion = ctx.lutVersion;
        }
        const double mix = std::clamp(ch, 0.0, 1.0);
        const double drive = law::lutDriveGain(amt, ctx.curveDrive);
        const double bias = law::lutBiasOffset(tone);
        const double dcStatic = ctx.lutTable->eval(bias);
        const double makeup = 1.0 / (1.0 + 0.25 * std::max(0.0, drive - 1.0));

        // Always keep 1-sample ADAA2 dry alignment and shaper/DC state primed so automating mix across 0 never clicks.
        const double inL = dry1L;
        const double inR = dry1R;
        dry1L = l;
        dry1R = r;

        const double uL = l * drive + bias;
        const double uR = r * drive + bias;
        const double wL = dcL.process((procL.process(*ctx.lutTable, uL) - dcStatic) * makeup);
        const double wR = dcR.process((procR.process(*ctx.lutTable, uR) - dcStatic) * makeup);

        lastIn = std::clamp(0.5 * (uL + uR), -1.0, 1.0);

        l = inL + mix * (wL - inL);
        r = inR + mix * (wR - inR);
    }
};

// Audio-Rate Loopback Self-Phase-Modulation (DAFx 2026)
struct LoopbackFmModule {
    static constexpr int kBufSize = 16384;
    static constexpr int kMask = kBufSize - 1;
    std::array<double, kBufSize> ringL{};
    std::array<double, kBufSize> ringR{};
    int writePos = 0;
    double fbL = 0.0;
    double fbR = 0.0;
    double lpL = 0.0;
    double lpR = 0.0;
    bool looping = false;
    hba::dsp::DcBlocker dcL{};
    hba::dsp::DcBlocker dcR{};

    void prepare(double osRate) noexcept HBA_NONBLOCKING {
        dcL.prepare(22.0, osRate);
        dcR.prepare(22.0, osRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : ringL)
            x = 0.0;
        for (auto& x : ringR)
            x = 0.0;
        writePos = 0;
        clearLoop();
    }

    void clearLoop() noexcept HBA_NONBLOCKING {
        fbL = fbR = lpL = lpR = 0.0;
        dcL.reset();
        dcR.reset();
        looping = false;
    }

    static double readCubic(const std::array<double, kBufSize>& ring, int wPos, double delay) noexcept HBA_NONBLOCKING {
        const double d = std::clamp(delay, 2.0, static_cast<double>(kBufSize - 4));
        const double readPos = static_cast<double>(wPos) - d;
        const double fl = std::floor(readPos);
        const int i1 = static_cast<int>(fl) & kMask;
        const int i0 = (i1 - 1) & kMask;
        const int i2 = (i1 + 1) & kMask;
        const int i3 = (i1 + 2) & kMask;
        const double f = readPos - fl;
        const double y0 = ring[static_cast<std::size_t>(i0)];
        const double y1 = ring[static_cast<std::size_t>(i1)];
        const double y2 = ring[static_cast<std::size_t>(i2)];
        const double y3 = ring[static_cast<std::size_t>(i3)];
        // Catmull-Rom cubic interpolation for clean audio-rate phase modulation.
        const double c0 = y1;
        const double c1 = 0.5 * (y2 - y0);
        const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
        const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + c0;
    }

    void process(double& l, double& r, double amt, double tone, double ch,
                 const SlotContext& ctx) noexcept HBA_NONBLOCKING {
        const double index = std::clamp(amt, 0.0, 1.0);
        if (index <= kIdleAmt) {
            // The ring goes on recording what the loop would at this Amt, so Amt coming up reads the sound just played.
            if (looping)
                clearLoop();
            ringL[static_cast<std::size_t>(writePos)] = hba::dsp::softS1Limit(l, 1.8);
            ringR[static_cast<std::size_t>(writePos)] = hba::dsp::softS1Limit(r, 1.8);
            writePos = (writePos + 1) & kMask;
            return;
        }
        looping = true;
        const double sr = std::max(ctx.osRate, 8000.0);
        const double baseHz = ctx.midiActive ? std::clamp(ctx.midiHz * std::exp2((tone - 0.5) * 4.0), 40.0, 0.22 * sr)
                                             : 55.0 * std::exp2(tone * 5.2);
        // Reserve full headroom for stereoOffset (<= 0.16*baseDelay) + modDepth (<= 0.42*baseDelay).
        constexpr double kMaxBaseDelay = static_cast<double>(kBufSize - 64) / 1.62;
        const double baseDelay = std::clamp(sr / std::max(baseHz, 25.0), 8.0, kMaxBaseDelay);

        // Loopback damping keeps FM sidebands musical and prevents ultrasonic chaos runaway.
        const double dampHz = 450.0 * std::exp2((1.0 - std::clamp(ch, 0.0, 1.0)) * 5.0);
        const double alpha = 1.0 - std::exp(-hba::dsp::kTwoPi * std::min(dampHz, 0.35 * sr) / sr);
        lpL += alpha * (fbL - lpL);
        lpR += alpha * (fbR - lpR);

        const double modDepth = index * index * std::min(baseDelay * 0.42, 0.0028 * sr);
        const double stereoOffset = (0.04 + 0.12 * std::clamp(ch, 0.0, 1.0)) * baseDelay;

        ringL[static_cast<std::size_t>(writePos)] = hba::dsp::softS1Limit(l + 0.32 * index * lpL, 1.8);
        ringR[static_cast<std::size_t>(writePos)] = hba::dsp::softS1Limit(r + 0.32 * index * lpR, 1.8);

        const double dL = baseDelay + modDepth * std::tanh(1.6 * lpL + 0.65 * l);
        const double dR = baseDelay + stereoOffset + modDepth * std::tanh(1.6 * lpR + 0.65 * r);

        const double yL = dcL.process(readCubic(ringL, writePos, dL));
        const double yR = dcR.process(readCubic(ringR, writePos, dR));
        writePos = (writePos + 1) & kMask;

        fbL = hba::dsp::softS1Limit(yL, 1.5);
        fbR = hba::dsp::softS1Limit(yR, 1.5);

        const double wetMix = std::min(1.0, index * 1.25);
        l = l + wetMix * (fbL - l);
        r = r + wetMix * (fbR - r);
    }
};

// Schumann Analog PLL Chaos Harmonizer (DAFx 2024)
struct SchumannPllModule {
    double vcoPhase = 0.0;
    double outPhase = 0.0; // Dedicated continuous output phase (zero wrap clicks for fractional ratios!)
    double vcoHz = 110.0;
    double loopState = 0.0;
    double env = 0.0;
    double refLp = 0.0;
    bool locking = false;
    hba::dsp::SvfState postL{};
    hba::dsp::SvfState postR{};
    hba::dsp::DcBlocker dcL{};
    hba::dsp::DcBlocker dcR{};
    double cachedSr = 0.0;
    double envAtkCoef = 0.0;
    double envRelCoef = 0.0;
    double refLpCoef = 0.0;
    double lastCh = -1.0;
    double cachedLoopAlpha = 0.0;
    double cachedVcoAlpha = 0.0;
    hba::dsp::SvfCoefs cachedPostCoefs{};

    void updateRateCoefs(double sr) noexcept HBA_NONBLOCKING {
        cachedSr = std::max(sr, 8000.0);
        const double dt = 1.0 / cachedSr;
        envAtkCoef = hba::dsp::onePoleCoef(0.002, dt);
        envRelCoef = hba::dsp::onePoleCoef(0.045, dt);
        refLpCoef = hba::dsp::onePoleCoef(0.00025, dt);
        lastCh = -1.0;
    }

    void prepare(double osRate) noexcept HBA_NONBLOCKING {
        dcL.prepare(24.0, osRate);
        dcR.prepare(24.0, osRate);
        updateRateCoefs(osRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        env = 0.0;
        clearLoop();
    }

    void clearLoop() noexcept HBA_NONBLOCKING {
        vcoPhase = 0.0;
        outPhase = 0.0;
        vcoHz = 110.0;
        loopState = 0.0;
        refLp = 0.0;
        postL.reset();
        postR.reset();
        dcL.reset();
        dcR.reset();
        locking = false;
    }

    void process(double& l, double& r, double amt, double tone, double ch,
                 const SlotContext& ctx) noexcept HBA_NONBLOCKING {
        const double sr = std::max(ctx.osRate, 8000.0);
        if (sr != cachedSr)
            updateRateCoefs(sr);
        const double dt = 1.0 / sr;
        const double mono = 0.5 * (l + r);

        // Fast input envelope gates VCO strictly to zero during silence (always tracked so mix=0 never freezes env).
        const double mag = std::abs(mono);
        const double envCoef = mag > env ? envAtkCoef : envRelCoef;
        env += envCoef * (mag - env);

        const double mix = std::clamp(amt, 0.0, 1.0);
        if (mix <= kIdleAmt) {
            if (locking)
                clearLoop();
            return;
        }
        locking = true;

        // Input conditioning soft comparator + rate-invariant 1-pole high-pass edge detector.
        const double ref = std::tanh(mono * 10.0);
        refLp += refLpCoef * (ref - refLp);
        const double refDiff = ref - refLp;

        // Harmonic divider / multiplier ratio from Tone: 0.5 (sub), 1.0 (unison), 1.5 (fifth), 2.0 (oct), 3.0 (12th).
        constexpr std::array<double, 5> kRatios{0.5, 1.0, 1.5, 2.0, 3.0};
        const double pos = std::clamp(tone, 0.0, 1.0) * 4.0;
        const int idx = std::min(static_cast<int>(pos), 3);
        const double frac = pos - static_cast<double>(idx);
        const double ratio =
            kRatios[static_cast<std::size_t>(idx)] * (1.0 - frac) + kRatios[static_cast<std::size_t>(idx + 1)] * frac;

        if (std::abs(ch - lastCh) > 1.0e-6) {
            const double loopCutHz = 14.0 + 180.0 * ch * ch;
            cachedLoopAlpha = 1.0 - std::exp(-hba::dsp::kTwoPi * std::min(loopCutHz, 0.2 * sr) / sr);
            cachedVcoAlpha = 1.0 - std::exp(-hba::dsp::kTwoPi * (25.0 + 160.0 * ch) * dt);
            const double lpCut = std::clamp(650.0 + 5200.0 * (0.3 + 0.7 * ch), 120.0, 0.38 * sr);
            cachedPostCoefs = hba::dsp::SvfCoefs::make(lpCut, 0.9 + 1.8 * ch, sr);
            lastCh = ch;
        }

        // Phase comparator + leaky loop filter.
        const double vcoCos = std::cos(vcoPhase);
        const double phaseErr = ref * vcoCos + 0.35 * ch * refDiff * std::sin(vcoPhase);
        loopState += cachedLoopAlpha * (phaseErr - loopState);

        // Center frequency tracks MIDI if active, else 130 Hz anchor pulled strongly by loop filter.
        const double anchorHz = ctx.midiActive ? std::clamp(ctx.midiHz, 35.0, 2000.0) : 130.0;
        const double pullHz = anchorHz * (1.0 + (1.6 + 3.2 * ch) * loopState);
        vcoHz += cachedVcoAlpha * (pullHz - vcoHz);
        vcoHz = std::clamp(vcoHz, 28.0, 0.24 * sr);

        vcoPhase += hba::dsp::kTwoPi * vcoHz * dt;
        if (vcoPhase >= hba::dsp::kTwoPi)
            vcoPhase -= hba::dsp::kTwoPi * std::floor(vcoPhase / hba::dsp::kTwoPi);

        // Integrate outPhase directly at vcoHz * ratio so fractional ratios never click at 2*pi wraps!
        const double outHz = std::clamp(vcoHz * ratio, 18.0, 0.40 * sr);
        outPhase += hba::dsp::kTwoPi * outHz * dt;
        if (outPhase >= hba::dsp::kTwoPi)
            outPhase -= hba::dsp::kTwoPi * std::floor(outPhase / hba::dsp::kTwoPi);

        const double synthL = std::tanh(2.4 * std::sin(outPhase) + 0.65 * std::sin(2.0 * outPhase));
        const double synthR = std::tanh(2.4 * std::sin(outPhase + 0.35 * ch) + 0.65 * std::sin(2.0 * outPhase + 0.5));

        const double gate = std::clamp(env * 2.2, 0.0, 1.15);
        const double wetL = dcL.process(postL.lowpass(cachedPostCoefs, synthL * gate));
        const double wetR = dcR.process(postR.lowpass(cachedPostCoefs, synthR * gate));

        l = l + mix * (wetL - l);
        r = r + mix * (wetR - r);
    }
};

// Energy-Stable SAV Nonlinear Modal Resonator & Collision Rattle (DAFx 2024/25)
struct RattleSavModule {
    static constexpr int kModes = 4;
    struct ModeState {
        double q = 0.0;
        double v = 0.0;
        double r = 1.0; // Scalar Auxiliary Variable (guaranteed non-negative energy)
    };
    std::array<ModeState, kModes> modesL{};
    std::array<ModeState, kModes> modesR{};
    bool running = false;
    hba::dsp::DcBlocker dcL{};
    hba::dsp::DcBlocker dcR{};

    void prepare(double osRate) noexcept HBA_NONBLOCKING {
        dcL.prepare(24.0, osRate);
        dcR.prepare(24.0, osRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& m : modesL)
            m = {0.0, 0.0, 1.0};
        for (auto& m : modesR)
            m = {0.0, 0.0, 1.0};
        dcL.reset();
        dcR.reset();
        running = false;
    }

    static double stepMode(ModeState& m, double drive, double omega, double damp, double stiffRatio, double rattleAmt,
                           double dt) noexcept HBA_NONBLOCKING {
        // Dimensionless pitch-invariant SAV stiffening potential U_nl(q) = 0.25 * stiff * q^4
        // where stiff = stiffRatio * omega^2 so hardening & gap collisions stay identical across all pitches!
        const double w2 = omega * omega;
        const double q2 = m.q * m.q;
        const double pot = 0.25 * stiffRatio * q2 * q2 + 1.0;
        const double denom = std::sqrt(2.0 * pot);
        const double gNorm = (stiffRatio * m.q * q2) / denom;
        const double gForce = gNorm * w2;

        // Soft collision barrier (rattle micro-impact when displacement crosses physical gap).
        constexpr double kGap = 0.16;
        double collision = 0.0;
        if (std::abs(m.q) > kGap) {
            const double pen = std::abs(m.q) - kGap;
            collision = (m.q > 0.0 ? -1.0 : 1.0) * rattleAmt * w2 * 0.42 * pen * (1.0 + 2.5 * pen);
        }

        // Semi-implicit SAV energy-stable update (omega*dt <= 0.88 guaranteed by frequency clamp <= 0.14*sr).
        const double force = drive - w2 * m.q - m.r * gForce - damp * m.v + collision;
        const double dampStep = 1.0 / (1.0 + damp * dt);
        const double vNew = std::clamp((m.v + dt * (force + damp * m.v)) * dampStep, -2.2 * omega, 2.2 * omega);
        const double qNew = std::clamp(m.q + dt * vNew, -1.6, 1.6);
        const double rNew = std::clamp(m.r + 0.5 * dt * gNorm * (m.v + vNew), 0.1, 12.0);
        m.v = vNew;
        m.q = qNew;
        m.r = rNew;
        return m.q;
    }

    void process(double& l, double& r, double amt, double tone, double ch,
                 const SlotContext& ctx) noexcept HBA_NONBLOCKING {
        const double mix = std::clamp(amt, 0.0, 1.0);
        if (mix <= kIdleAmt) {
            if (running)
                reset();
            return;
        }
        running = true;
        const double sr = std::max(ctx.osRate, 8000.0);
        const double dt = 1.0 / sr;
        const double f0 = ctx.midiActive ? std::clamp(ctx.midiHz * std::exp2((tone - 0.5) * 2.0), 45.0, 1400.0)
                                         : 65.0 * std::exp2(tone * 4.2);

        // Metal plate / bar inharmonic modal ratios; stereo right subtly detuned for spatial body.
        constexpr std::array<double, kModes> kRatiosL{1.0, 2.756, 5.404, 8.933};
        constexpr std::array<double, kModes> kRatiosR{1.006, 2.731, 5.458, 8.870};
        const double stiffRatio = 0.8 + 7.5 * ch * ch;
        const double damp = 28.0 + 145.0 * (1.0 - 0.72 * ch);
        const double rattle = 0.35 + 1.45 * ch;

        double sumL = 0.0;
        double sumR = 0.0;
        for (int i = 0; i < kModes; ++i) {
            // Keep w*dt <= 0.88 (f <= 0.14*sr) so pitch and SAV energy remain rock-solid across 1x/2x/4x!
            const double fL = std::min(f0 * kRatiosL[static_cast<std::size_t>(i)], 0.14 * sr);
            const double fR = std::min(f0 * kRatiosR[static_cast<std::size_t>(i)], 0.14 * sr);
            const double wL = hba::dsp::kTwoPi * fL;
            const double wR = hba::dsp::kTwoPi * fR;
            const double gain = 1.0 / (1.0 + 0.45 * static_cast<double>(i));
            // Pitch-invariant modal excitation: peak displacement q ~ 0.35*gain on resonant hits (triggers gap=0.16!).
            const double excL = 0.42 * wL * damp * gain;
            const double excR = 0.42 * wR * damp * gain;
            sumL += gain * stepMode(modesL[static_cast<std::size_t>(i)], l * excL, wL, damp, stiffRatio, rattle, dt);
            sumR += gain * stepMode(modesR[static_cast<std::size_t>(i)], r * excR, wR, damp, stiffRatio, rattle, dt);
        }

        const double outL = dcL.process(hba::dsp::softS1Limit(sumL * 1.15, 1.5));
        const double outR = dcR.process(hba::dsp::softS1Limit(sumR * 1.15, 1.5));
        l = l + mix * (outL - l);
        r = r + mix * (outR - r);
    }
};

// 14-Pole Z-Plane Morphing Filterbank (7 cascaded peaking biquads, log-polar morph)
struct ZPlaneModule {
    static constexpr int kStages = 7;
    std::array<hba::dsp::BiquadState, kStages> stL{};
    std::array<hba::dsp::BiquadState, kStages> stR{};
    std::array<hba::dsp::BiquadCoefs, kStages> coefs{};
    double lastMorph = -1.0;
    double lastShift = -1.0;
    double lastRes = -1.0;
    double lastSr = 0.0;

    void prepare(double osRate) noexcept HBA_NONBLOCKING {
        lastSr = osRate;
        lastMorph = -1.0;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& s : stL)
            s.reset();
        for (auto& s : stR)
            s.reset();
    }

    void process(double& l, double& r, double amt, double tone, double ch,
                 const SlotContext& ctx) noexcept HBA_NONBLOCKING {
        const double sr = std::max(ctx.osRate, 8000.0);
        if (std::abs(amt - lastMorph) > 1.0e-4 || std::abs(tone - lastShift) > 1.0e-4 ||
            std::abs(ch - lastRes) > 1.0e-4 || std::abs(sr - lastSr) > 1.0) {
            const auto stages = law::zPlaneMorph(amt, tone, ch, sr);
            for (int i = 0; i < kStages; ++i) {
                const auto& st = stages[static_cast<std::size_t>(i)];
                coefs[static_cast<std::size_t>(i)] = hba::dsp::BiquadCoefs::peak(st.hz, st.q, st.gainDb, sr);
            }
            lastMorph = amt;
            lastShift = tone;
            lastRes = ch;
            lastSr = sr;
        }

        double xL = l;
        double xR = r;
        for (int i = 0; i < kStages; ++i) {
            const auto& c = coefs[static_cast<std::size_t>(i)];
            xL = stL[static_cast<std::size_t>(i)].process(c, xL);
            xR = stR[static_cast<std::size_t>(i)].process(c, xR);
        }
        // Subtle output safety saturation keeps high-Q resonance musical without hard clipping.
        l = hba::dsp::softS1Limit(xL * law::kZPlaneOutputTrim, 1.8);
        r = hba::dsp::softS1Limit(xR * law::kZPlaneOutputTrim, 1.8);
    }
};

// Post-P1 Ladder & Staggered 5-Pole Talking Bandpass
struct PostP1Module {
    hba::dsp::TptPostPole1Ladder ladderL{};
    hba::dsp::TptPostPole1Ladder ladderR{};
    std::array<hba::dsp::SvfState, 5> stagL{};
    std::array<hba::dsp::SvfState, 5> stagR{};
    double activeEnv = 0.0;
    double cachedSr = 0.0;
    double envRelCoef = 0.0;
    double lastTone = -1.0;
    double cachedCutoff = 1000.0;
    double cachedG = 0.0;
    double lastStagTone = -1.0;
    double lastStagAmt = -1.0;
    std::array<hba::dsp::SvfCoefs, 5> cachedStagCoefs{};

    void updateRateCoefs(double sr) noexcept HBA_NONBLOCKING {
        cachedSr = std::max(sr, 8000.0);
        envRelCoef = hba::dsp::onePoleCoef(0.080, 1.0 / cachedSr);
        lastTone = -1.0;
        lastStagTone = -1.0;
        lastStagAmt = -1.0;
    }

    void prepare(double osRate) noexcept HBA_NONBLOCKING {
        updateRateCoefs(osRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        ladderL.reset(0x13572468u);
        ladderR.reset(0x24681357u);
        for (auto& s : stagL)
            s.reset();
        for (auto& s : stagR)
            s.reset();
        activeEnv = 0.0;
    }

    void process(double& l, double& r, double amt, double tone, double ch,
                 const SlotContext& ctx) noexcept HBA_NONBLOCKING {
        const double sr = std::max(ctx.osRate, 8000.0);
        if (sr != cachedSr)
            updateRateCoefs(sr);
        const double inPeak = std::max(std::abs(l), std::abs(r));
        const double envCoef = inPeak > activeEnv ? 1.0 : envRelCoef;
        activeEnv += envCoef * (inPeak - activeEnv);
        // Prevent TptPostPole1Ladder's -84 dBFS thermal noise floor from leaking on digital silence.
        if (activeEnv < 1.0e-7) {
            l = 0.0;
            r = 0.0;
            return;
        }
        const double gate = std::clamp((activeEnv - 1.0e-7) / 1.0e-5, 0.0, 1.0);

        if (std::abs(tone - lastTone) > 1.0e-6) {
            cachedCutoff = std::clamp(55.0 * std::exp2(std::clamp(tone, 0.0, 1.0) * 8.1), 45.0, 0.42 * sr);
            cachedG = hba::dsp::SvfCoefs::prewarp(cachedCutoff, sr);
            lastTone = tone;
        }
        const double cutoff = cachedCutoff;
        const double g = cachedG;
        const double drive = 1.0 + 2.8 * std::clamp(amt, 0.0, 1.0);
        const double res = std::clamp(0.12 + 0.76 * amt, 0.0, 0.88);

        // Ch < 0.5: Post-Pole-1 24 dB/oct ladder. Ch >= 0.5: smooth crossfade to 5-stage staggered talking bandpass.
        const double ladL = ladderL.process(l, g, res, 4, true, drive);
        const double ladR = ladderR.process(r, g, res, 4, true, drive);

        const double morphBp = std::clamp((ch - 0.35) / 0.35, 0.0, 1.0);
        if (morphBp <= 1.0e-5) {
            const double comp = 1.0 / (1.0 + 0.40 * amt);
            l = hba::dsp::softS1Limit(ladL * comp, 1.6) * gate;
            r = hba::dsp::softS1Limit(ladR * comp, 1.6) * gate;
            return;
        }

        // Five staggered parallel resonant bandpass formants (lush talking vowel bank with zero passband collapse).
        constexpr std::array<double, 5> kSpread{0.58, 0.80, 1.0, 1.32, 1.72};
        constexpr std::array<double, 5> kWeight{0.42, 0.36, 0.44, 0.32, 0.26};
        if (std::abs(tone - lastStagTone) > 1.0e-6 || std::abs(amt - lastStagAmt) > 1.0e-6) {
            const double q = 1.6 + 4.8 * amt;
            for (int i = 0; i < 5; ++i) {
                const double f = std::clamp(cutoff * kSpread[static_cast<std::size_t>(i)], 45.0, 0.42 * sr);
                cachedStagCoefs[static_cast<std::size_t>(i)] = hba::dsp::SvfCoefs::make(f, q, sr);
            }
            lastStagTone = tone;
            lastStagAmt = amt;
        }
        const double inL = l * (0.95 + 1.35 * amt);
        const double inR = r * (0.95 + 1.35 * amt);
        double bL = 0.0;
        double bR = 0.0;
        for (int i = 0; i < 5; ++i) {
            const auto& c = cachedStagCoefs[static_cast<std::size_t>(i)];
            const double w = kWeight[static_cast<std::size_t>(i)];
            bL += w * stagL[static_cast<std::size_t>(i)].bandpass(c, inL);
            bR += w * stagR[static_cast<std::size_t>(i)].bandpass(c, inR);
        }
        const double comp = 1.0 / (1.0 + 0.40 * amt);
        const double talkL = hba::dsp::softS1Limit(bL * 1.15, 1.6);
        const double talkR = hba::dsp::softS1Limit(bR * 1.15, 1.6);
        l = ((ladL * comp) * (1.0 - morphBp) + talkL * morphBp) * gate;
        r = ((ladR * comp) * (1.0 - morphBp) + talkR * morphBp) * gate;
    }
};

// Spice ADAA2 Overdrive + Buchla 259 West-Coast Wavefolder
struct SpiceAdaaModule {
    static constexpr int kLatency = 3;
    static constexpr double kBlendSeconds = 0.010;

    // One pedal in stereo, two samples late whichever it is: Metal clips twice, the others wait a sample for it.
    struct Pedal {
        hba::dsp::SpiceModel model = hba::dsp::SpiceModel::mint;
        hba::dsp::SpiceOverdrive left{};
        hba::dsp::SpiceOverdrive right{};
        double heldL = 0.0;
        double heldR = 0.0;

        void reset() noexcept HBA_NONBLOCKING {
            left.reset();
            right.reset();
            heldL = heldR = 0.0;
        }

        void process(double& l, double& r, double drive) noexcept HBA_NONBLOCKING {
            l = left.process(l, drive, model);
            r = right.process(r, drive, model);
            if (model != hba::dsp::SpiceModel::chili) {
                std::swap(l, heldL);
                std::swap(r, heldR);
            }
        }
    };

    std::array<Pedal, 2> pedals{};
    std::size_t active = 0;
    double blend = 1.0; // the active pedal's share, the other's the rest
    double blendInc = 0.002;
    bool started = false;
    hba::dsp::Adaa2<hba::dsp::Buchla259Shaper> foldL{};
    hba::dsp::Adaa2<hba::dsp::Buchla259Shaper> foldR{};
    std::array<double, 4> dryHistL{};
    std::array<double, 4> dryHistR{};
    double prevYL = 0.0;
    double prevYR = 0.0;
    int histPos = 0;

    void prepare(double osRate) noexcept HBA_NONBLOCKING {
        for (auto& pedal : pedals) {
            pedal.left.prepare(osRate);
            pedal.right.prepare(osRate);
        }
        blendInc = 1.0 / std::max(1.0, kBlendSeconds * osRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& pedal : pedals)
            pedal.reset();
        blend = 1.0;
        started = false;
        foldL.reset();
        foldR.reset();
        for (auto& x : dryHistL)
            x = 0.0;
        for (auto& x : dryHistR)
            x = 0.0;
        prevYL = prevYR = 0.0;
        histPos = 0;
    }

    void process(double& l, double& r, double amt, double tone, double ch,
                 const SlotContext&) noexcept HBA_NONBLOCKING {
        dryHistL[static_cast<std::size_t>(histPos)] = l;
        dryHistR[static_cast<std::size_t>(histPos)] = r;
        const int curPos = histPos;
        histPos = (histPos + 1) & 3;

        const double drive = std::clamp(amt, 0.0, 1.0);
        const auto model = static_cast<hba::dsp::SpiceModel>(
            std::clamp(static_cast<int>(std::floor(std::clamp(tone, 0.0, 0.9999) * 6.0)), 0, 5));
        if (!started) {
            pedals[active].model = model;
            started = true;
        } else if (blend >= 1.0 && model != pedals[active].model) {
            // A change waits for a blend in progress to finish, so at most two pedals ever run.
            active = 1 - active;
            pedals[active].model = model;
            pedals[active].reset();
            blend = 0.0;
        }
        // Always advance Spice + ADAA2 folder and align dry to them so sweeping drive/fold across 0 never jumps.
        double yL = l;
        double yR = r;
        pedals[active].process(yL, yR, drive);
        if (blend < 1.0) {
            double oldL = l;
            double oldR = r;
            pedals[1 - active].process(oldL, oldR, drive);
            blend = std::min(1.0, blend + blendInc);
            yL = oldL + blend * (yL - oldL);
            yR = oldR + blend * (yR - oldR);
        }

        // Align yPrev (1-sample) with foldL/R's 1-sample ADAA2 latency so foldAmt crossfading never comb-notches!
        const double yAlignL = prevYL;
        const double yAlignR = prevYR;
        prevYL = yL;
        prevYR = yR;

        const double foldAmt = std::clamp(ch, 0.0, 1.0);
        const double foldDrive = 1.0 + 5.5 * foldAmt * (0.35 + 0.65 * drive);
        const double fL = foldL.process(yL * foldDrive);
        const double fR = foldR.process(yR * foldDrive);
        const double shapedL = yAlignL + foldAmt * (fL - yAlignL);
        const double shapedR = yAlignR + foldAmt * (fR - yAlignR);

        const std::size_t dIdx = static_cast<std::size_t>((curPos - kLatency) & 3);
        const double dryL = dryHistL[dIdx];
        const double dryR = dryHistR[dIdx];

        const double wet = std::min(1.0, drive * 2.2);
        l = dryL + wet * (shapedL - dryL);
        r = dryR + wet * (shapedR - dryR);
    }
};

// Transient Shaper + 16-Stage Exact Allpass Dispersion Chirp (|H| == 1.000)
struct TransientChirpModule {
    static constexpr int kMaxPairs = 8; // 8 AllpassPairs = 16 cascaded 1st-order allpass stages
    hba::dsp::TransientSplit split{};
    std::array<hba::dsp::AllpassPair, kMaxPairs> apL{};
    std::array<hba::dsp::AllpassPair, kMaxPairs> apR{};
    double cachedSr = 0.0;
    double lastTone = -1.0;
    double cachedCTargetL = -0.992;
    double cachedCTargetR = -0.992;

    void prepare(double osRate) noexcept HBA_NONBLOCKING {
        split.prepare(osRate);
        cachedSr = std::max(osRate, 8000.0);
        lastTone = -1.0;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        split.reset();
        for (auto& a : apL)
            a.reset();
        for (auto& a : apR)
            a.reset();
    }

    void process(double& l, double& r, double amt, double tone, double ch,
                 const SlotContext& ctx) noexcept HBA_NONBLOCKING {
        const double sr = std::max(ctx.osRate, 8000.0);
        double transL = 0.0, transR = 0.0, bodyL = 0.0, bodyR = 0.0;
        split.process(l, r, 1.0, 0.55, transL, transR, bodyL, bodyR);

        // Punch boosts/tightens transient attack cleanly while preserving exact phase.
        const double punch = std::clamp(amt, 0.0, 1.0);
        const double transGain = 1.0 + 1.85 * punch;
        const double bodyGain = 1.0 - 0.25 * punch;
        double xL = hba::dsp::softS1Limit(transL * transGain + bodyL * bodyGain, 1.8);
        double xR = hba::dsp::softS1Limit(transR * transGain + bodyR * bodyGain, 1.8);

        // Cascaded exact-unity allpass dispersion chirp: interpolate pole coefficient c (NEVER dry/wet mix!)
        // so |H(e^jw)| == 1.000000 identically across all frequencies even at fractional Dispersion values!
        const double activePairs = std::clamp(ch, 0.0, 1.0) * static_cast<double>(kMaxPairs);
        if (activePairs <= 1.0e-5) {
            l = xL;
            r = xR;
            return;
        }

        if (std::abs(tone - lastTone) > 1.0e-6 || sr != cachedSr) {
            const double chirpFreq = std::clamp(110.0 * std::exp2(std::clamp(tone, 0.0, 1.0) * 5.4), 80.0, 0.42 * sr);
            cachedCTargetL = hba::dsp::allpassCoef(chirpFreq, sr);
            cachedCTargetR = hba::dsp::allpassCoef(std::clamp(chirpFreq * 1.015, 80.0, 0.44 * sr), sr);
            lastTone = tone;
            cachedSr = sr;
        }
        const double cTargetL = cachedCTargetL;
        const double cTargetR = cachedCTargetR;
        constexpr double cIdentity = -0.992; // Near-zero phase shift across audio band, exact |H| == 1.000

        double yL = xL;
        double yR = xR;
        for (int i = 0; i < kMaxPairs; ++i) {
            const double w = std::clamp(activePairs - static_cast<double>(i), 0.0, 1.0);
            if (w <= 1.0e-5)
                break;
            apL[static_cast<std::size_t>(i)].c = cIdentity + w * (cTargetL - cIdentity);
            apR[static_cast<std::size_t>(i)].c = cIdentity + w * (cTargetR - cIdentity);
            yL = apL[static_cast<std::size_t>(i)].process(yL);
            yR = apR[static_cast<std::size_t>(i)].process(yR);
        }
        l = yL;
        r = yR;
    }
};

// Bode Single-Sideband Frequency Shifter (Laurent de Soras Elliptic Hilbert)
struct BodeShiftModule {
    hba::dsp::StereoFreqShifter shifter{};
    bool running = false;

    void prepare(double osRate) noexcept HBA_NONBLOCKING { shifter.prepare(osRate); }
    void reset() noexcept HBA_NONBLOCKING {
        shifter.reset();
        running = false;
    }

    void process(double& l, double& r, double amt, double tone, double ch,
                 const SlotContext&) noexcept HBA_NONBLOCKING {
        const double a = std::clamp(amt, 0.0, 1.0);
        if (a <= kIdleAmt) {
            if (running)
                reset();
            return;
        }
        running = true;
        // Cubic signed shift mapping: fine micro-detuning near center (0.5), up to +/-520 Hz at extremes.
        const double norm = (std::clamp(tone, 0.0, 1.0) - 0.5) * 2.0;
        const double shiftHz = (24.0 * norm + 500.0 * norm * norm * norm) * (0.25 + 0.75 * a);
        const double spreadHz = std::clamp(ch, 0.0, 1.0) * 32.0 * a;
        const double fb = std::clamp(ch * 0.65 * a, 0.0, 0.68);
        const double wet = std::min(1.0, a * 2.5);
        shifter.process(l, r, shiftHz, spreadHz, fb, wet);
    }
};

// MIDI Key-Tracked Sample-Rate & Bit Crusher (Rate+Follow, rate-invariant smoother)
struct RateFollowModule {
    struct Channel {
        double phase = 0.0;
        double held = 0.0;
        double prevHeld = 0.0;
        double smooth = 0.0;

        void reset() noexcept HBA_NONBLOCKING { phase = held = prevHeld = smooth = 0.0; }

        double process(double x, double clockHz, double sr, double mix, double quantLevels,
                       double alpha) noexcept HBA_NONBLOCKING {
            const double clk = std::clamp(clockHz, 80.0, sr);
            phase += clk / sr;
            if (phase >= 1.0) {
                phase -= std::floor(phase);
                prevHeld = held;
                double q = x;
                if (quantLevels > 0.0)
                    q = std::round(x * quantLevels) / quantLevels;
                held = q;
            }
            // Rate-invariant stair-edge reconstruction smoother (consistent tone across 1x/2x/4x & 44.1..192 kHz).
            const double wet = 0.86 * held + 0.14 * prevHeld;
            smooth += alpha * (wet - smooth);
            return x + mix * (smooth - x);
        }
    };

    Channel crushL{};
    Channel crushR{};
    bool running = false;
    double cachedSr = 0.0;
    double lpAlpha = 1.0;
    double lastTone = -1.0;
    double lastMidiHz = -1.0;
    bool lastMidiActive = false;
    double cachedClockHz = 320.0;
    double lastBits = -1.0;
    double cachedLevels = 0.0;

    void updateRateCoefs(double sr) noexcept HBA_NONBLOCKING {
        cachedSr = std::max(sr, 8000.0);
        const double lpHz = std::min(12500.0, 0.42 * cachedSr);
        lpAlpha = 1.0 - std::exp(-hba::dsp::kTwoPi * lpHz / cachedSr);
        lastTone = -1.0;
        lastBits = -1.0;
    }

    void prepare(double osRate) noexcept HBA_NONBLOCKING {
        updateRateCoefs(osRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        crushL.reset();
        crushR.reset();
        running = false;
    }

    void process(double& l, double& r, double amt, double tone, double ch,
                 const SlotContext& ctx) noexcept HBA_NONBLOCKING {
        const double mix = std::clamp(amt, 0.0, 1.0);
        if (mix <= kIdleAmt) {
            if (running)
                reset();
            return;
        }
        running = true;
        const double sr = std::max(ctx.osRate, 8000.0);
        if (sr != cachedSr)
            updateRateCoefs(sr);
        if (std::abs(tone - lastTone) > 1.0e-6 || ctx.midiActive != lastMidiActive ||
            (ctx.midiActive && std::abs(ctx.midiHz - lastMidiHz) > 1.0e-6)) {
            cachedClockHz = ctx.midiActive ? std::clamp(ctx.midiHz * (2.0 + 30.0 * tone * tone), 120.0, sr)
                                           : std::clamp(320.0 * std::exp2(std::clamp(tone, 0.0, 1.0) * 6.4), 120.0, sr);
            lastTone = tone;
            lastMidiActive = ctx.midiActive;
            lastMidiHz = ctx.midiHz;
        }
        const double bits = ch > 0.04 ? (14.0 - 10.5 * std::clamp(ch, 0.0, 1.0)) : 0.0;
        if (std::abs(bits - lastBits) > 1.0e-6) {
            cachedLevels = bits > 1.0 ? std::exp2(std::clamp(bits, 2.0, 16.0)) : 0.0;
            lastBits = bits;
        }
        l = crushL.process(l, cachedClockHz, sr, mix, cachedLevels, lpAlpha);
        r = crushR.process(r, cachedClockHz * 1.008, sr, mix, cachedLevels, lpAlpha);
    }
};

// 12-Pole Quadrature Stereo Allpass Phaser
struct Phaser12Module {
    static constexpr int kPoles = 12;
    std::array<double, kPoles> sL{};
    std::array<double, kPoles> sR{};
    double fbL = 0.0;
    double fbR = 0.0;
    bool running = false;
    hba::dsp::DcBlocker dcL{};
    hba::dsp::DcBlocker dcR{};
    double cachedSr = 0.0;
    double lastTone = -1.0;
    double cachedCL = 0.0;
    double cachedCR = 0.0;

    void prepare(double osRate) noexcept HBA_NONBLOCKING {
        dcL.prepare(20.0, osRate);
        dcR.prepare(20.0, osRate);
        cachedSr = std::max(osRate, 8000.0);
        lastTone = -1.0;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : sL)
            x = 0.0;
        for (auto& x : sR)
            x = 0.0;
        fbL = fbR = 0.0;
        dcL.reset();
        dcR.reset();
        running = false;
    }

    void process(double& l, double& r, double amt, double tone, double ch,
                 const SlotContext& ctx) noexcept HBA_NONBLOCKING {
        const double depth = std::clamp(amt, 0.0, 1.0);
        if (depth <= kIdleAmt) {
            if (running)
                reset();
            return;
        }
        running = true;
        const double sr = std::max(ctx.osRate, 8000.0);
        if (std::abs(tone - lastTone) > 1.0e-6 || sr != cachedSr) {
            const double centerHz = std::clamp(120.0 * std::exp2(std::clamp(tone, 0.0, 1.0) * 5.8), 40.0, 0.42 * sr);
            cachedCL = hba::dsp::allpassCoef(centerHz, sr);
            cachedCR = hba::dsp::allpassCoef(std::clamp(centerHz * 1.18, 40.0, 0.42 * sr), sr);
            lastTone = tone;
            cachedSr = sr;
        }
        const double fb = (std::clamp(ch, 0.0, 1.0) - 0.5) * 1.56; // -0.78 .. +0.78
        const double cL = cachedCL;
        const double cR = cachedCR;

        double xL = hba::dsp::softS1Limit(l + fb * fbL, 2.0);
        double xR = hba::dsp::softS1Limit(r + fb * fbR, 2.0);

        for (int i = 0; i < kPoles; ++i) {
            const double yL = -cL * xL + sL[static_cast<std::size_t>(i)];
            sL[static_cast<std::size_t>(i)] = xL + cL * yL;
            xL = yL;

            const double yR = -cR * xR + sR[static_cast<std::size_t>(i)];
            sR[static_cast<std::size_t>(i)] = xR + cR * yR;
            xR = yR;
        }
        fbL = dcL.process(hba::dsp::softS1Limit(xL, 1.6));
        fbR = dcR.process(hba::dsp::softS1Limit(xR, 1.6));

        // 50/50 sum with allpass output creates 6 deep phaser notches; depth scales wet sum cleanly.
        const double wetL = 0.5 * (l + xL);
        const double wetR = 0.5 * (r + xR);
        l = l + depth * (wetL - l);
        r = r + depth * (wetR - r);
    }
};

// Hot-swappable slot: a module change crossfades over 8 ms, click-free. Each module hears the input as late as brings
// its own output to law::kSlotLatency, so lanes, slots and the dry sound stay in step whatever plays.
class ModuleSlot {
  public:
    void prepare(double osRate) noexcept HBA_NONBLOCKING {
        osRate_ = std::max(osRate, 8000.0);
        fadeInc_ = 1.0 / std::max(1.0, 0.008 * osRate_);
        lut_.prepare(osRate_);
        lfm_.prepare(osRate_);
        pll_.prepare(osRate_);
        sav_.prepare(osRate_);
        zplane_.prepare(osRate_);
        postP1_.prepare(osRate_);
        spice_.prepare(osRate_);
        chirp_.prepare(osRate_);
        bode_.prepare(osRate_);
        rate_.prepare(osRate_);
        phaser_.prepare(osRate_);
        activeKind_ = ModuleKind::bypass;
        outgoingKind_ = ModuleKind::bypass;
        fade_ = 1.0;
    }

    void reset() noexcept HBA_NONBLOCKING {
        lut_.reset();
        lfm_.reset();
        pll_.reset();
        sav_.reset();
        zplane_.reset();
        postP1_.reset();
        spice_.reset();
        chirp_.reset();
        bode_.reset();
        rate_.reset();
        phaser_.reset();
        heardL_ = {};
        heardR_ = {};
        heardPos_ = 0;
        fade_ = 1.0;
    }

    void resetTo(ModuleKind kind) noexcept HBA_NONBLOCKING {
        reset();
        activeKind_ = kind;
        outgoingKind_ = kind;
    }

    void process(ModuleKind kind, double& l, double& r, double amt, double tone, double ch,
                 const SlotContext& ctx) noexcept HBA_NONBLOCKING {
        heardPos_ = (heardPos_ + 1) % heardL_.size();
        heardL_[heardPos_] = l;
        heardR_[heardPos_] = r;
        // A change waits for a fade in progress to finish, so at most two modules ever run.
        if (kind != activeKind_ && fade_ >= 1.0) {
            resetKind(kind);
            outgoingKind_ = activeKind_;
            activeKind_ = kind;
            fade_ = 0.0;
        }
        if (fade_ >= 1.0) {
            runKind(activeKind_, l, r, amt, tone, ch, ctx);
            return;
        }

        // The outgoing module keeps running and crossfades into the new one; Bypass on either side is the dry signal.
        double oldL = 0.0;
        double oldR = 0.0;
        runKind(outgoingKind_, oldL, oldR, amt, tone, ch, ctx);
        runKind(activeKind_, l, r, amt, tone, ch, ctx);
        fade_ = std::min(1.0, fade_ + fadeInc_);
        l = oldL + fade_ * (l - oldL);
        r = oldR + fade_ * (r - oldR);
    }

    bool activeIsLut() const noexcept HBA_NONBLOCKING { return activeKind_ == ModuleKind::lutAdaa; }
    double lastLutIn() const noexcept HBA_NONBLOCKING { return lut_.lastIn; }

  private:
    static constexpr int latencyOf(ModuleKind kind) noexcept HBA_NONBLOCKING {
        return kind == ModuleKind::lutAdaa     ? LutAdaaModule::kLatency
               : kind == ModuleKind::spiceAdaa ? SpiceAdaaModule::kLatency
                                               : 0;
    }

    // Plays what the slot hears through one module, into l and r.
    void runKind(ModuleKind kind, double& l, double& r, double amt, double tone, double ch,
                 const SlotContext& ctx) noexcept HBA_NONBLOCKING {
        const auto wait = static_cast<std::size_t>(law::kSlotLatency - latencyOf(kind));
        const std::size_t at = heardPos_ >= wait ? heardPos_ - wait : heardPos_ + heardL_.size() - wait;
        l = heardL_[at];
        r = heardR_[at];
        switch (kind) {
        case ModuleKind::lutAdaa:
            lut_.process(l, r, amt, tone, ch, ctx);
            break;
        case ModuleKind::loopbackFm:
            lfm_.process(l, r, amt, tone, ch, ctx);
            break;
        case ModuleKind::schumannPll:
            pll_.process(l, r, amt, tone, ch, ctx);
            break;
        case ModuleKind::rattleSav:
            sav_.process(l, r, amt, tone, ch, ctx);
            break;
        case ModuleKind::zPlane:
            zplane_.process(l, r, amt, tone, ch, ctx);
            break;
        case ModuleKind::postP1:
            postP1_.process(l, r, amt, tone, ch, ctx);
            break;
        case ModuleKind::spiceAdaa:
            spice_.process(l, r, amt, tone, ch, ctx);
            break;
        case ModuleKind::transientChirp:
            chirp_.process(l, r, amt, tone, ch, ctx);
            break;
        case ModuleKind::bodeShift:
            bode_.process(l, r, amt, tone, ch, ctx);
            break;
        case ModuleKind::rateFollow:
            rate_.process(l, r, amt, tone, ch, ctx);
            break;
        case ModuleKind::phaser12:
            phaser_.process(l, r, amt, tone, ch, ctx);
            break;
        case ModuleKind::bypass:
        case ModuleKind::count:
            break;
        }
    }

    void resetKind(ModuleKind kind) noexcept HBA_NONBLOCKING {
        switch (kind) {
        case ModuleKind::lutAdaa:
            lut_.reset();
            break;
        case ModuleKind::loopbackFm:
            lfm_.reset();
            break;
        case ModuleKind::schumannPll:
            pll_.reset();
            break;
        case ModuleKind::rattleSav:
            sav_.reset();
            break;
        case ModuleKind::zPlane:
            zplane_.reset();
            break;
        case ModuleKind::postP1:
            postP1_.reset();
            break;
        case ModuleKind::spiceAdaa:
            spice_.reset();
            break;
        case ModuleKind::transientChirp:
            chirp_.reset();
            break;
        case ModuleKind::bodeShift:
            bode_.reset();
            break;
        case ModuleKind::rateFollow:
            rate_.reset();
            break;
        case ModuleKind::phaser12:
            phaser_.reset();
            break;
        case ModuleKind::bypass:
        case ModuleKind::count:
            break;
        }
    }

    double osRate_ = 48000.0;
    double fadeInc_ = 0.002;
    double fade_ = 1.0;
    std::array<double, law::kSlotLatency + 1> heardL_{};
    std::array<double, law::kSlotLatency + 1> heardR_{};
    std::size_t heardPos_ = 0;
    ModuleKind activeKind_ = ModuleKind::bypass;
    ModuleKind outgoingKind_ = ModuleKind::bypass;

    LutAdaaModule lut_{};
    LoopbackFmModule lfm_{};
    SchumannPllModule pll_{};
    RattleSavModule sav_{};
    ZPlaneModule zplane_{};
    PostP1Module postP1_{};
    SpiceAdaaModule spice_{};
    TransientChirpModule chirp_{};
    BodeShiftModule bode_{};
    RateFollowModule rate_{};
    Phaser12Module phaser_{};
};

} // namespace bn::dsp
