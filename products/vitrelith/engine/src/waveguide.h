// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Phase-delay-compensated Dispersive Nonlinear Waveguide (String, Bowed, Open Bore, Brass Lip, Single Reed, Metal
// Tube).
#pragma once

#include "vt/formant_law.h"
#include <hba/dsp/last_value.h>
#include <hba/dsp/nonblocking.h>
#include "vt/resonator_law.h"
#include "vt/telemetry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace vt {

// Lightweight 1st-order allpass section used for Thiran fractional delay and cascaded waveguide stiffness dispersion.
struct Allpass1 {
    double xPrev = 0.0;
    double yPrev = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        xPrev = 0.0;
        yPrev = 0.0;
    }

    double process(double x, double c) noexcept HBA_NONBLOCKING {
        const double y = c * (x - yPrev) + xPrev;
        xPrev = x;
        yPrev = y;
        return y;
    }
};

// Zero-phase passive soft clipper inside the oversampled waveguide loop: |f(x)| <= |x|, zero group delay -> zero pitch
// drift!
struct PassiveLoopClipper {
    void reset() noexcept HBA_NONBLOCKING {}

    double process(double x, double drive) const noexcept HBA_NONBLOCKING {
        if (drive <= 1.0e-5)
            return x;
        // Strictly passive (|f(x)| <= |x| everywhere, zero group delay) with gentle ceiling so raising Drive stays
        // loud!
        const double g = 1.0 + 1.65 * drive;
        const double sat = std::tanh(g * x) / g;
        return x * (1.0 - 0.85 * drive) + sat * (0.85 * drive);
    }
};

// Dispersive nonlinear waveguide backed by an external ring buffer owned by Engine::Impl::prepare().
struct DispersiveWaveguide {
    static constexpr int kMaxDispStages = 6;

    float* ring = nullptr;
    int ringMask = 0;
    int ringSize = 0;
    int writeIdx = 0;
    int validSamples = 0;

    // Strike-position feedforward comb ring (external pool slice)
    float* combRing = nullptr;
    int combMask = 0;
    int combWrite = 0;
    int combValid = 0;

    Allpass1 thiran;
    std::array<Allpass1, kMaxDispStages> disp{};
    PassiveLoopClipper loopClip;

    double lpState = 0.0;
    double dcXPrev = 0.0;
    double dcYPrev = 0.0;

    // 2-pole resonant brass lip / reed auxiliary filter state
    double lipZ1 = 0.0;
    double lipZ2 = 0.0;
    double bellLp = 0.0;
    double lastOut = 0.0;
    double energyEnv = 0.0;
    hba::dsp::LastValue<> lipPole{}, bellPole{};
    WaveguideModel lastModel = WaveguideModel::pluckString;

    void attachPool(float* mainBuf, int mainSizePow2, float* combBuf, int combSizePow2) noexcept HBA_NONBLOCKING {
        ring = mainBuf;
        ringSize = mainSizePow2;
        ringMask = mainSizePow2 - 1;
        combRing = combBuf;
        combMask = combSizePow2 - 1;
        clearAll();
    }

    void clearAll() noexcept HBA_NONBLOCKING {
        if (ring != nullptr) {
            for (int i = 0; i < ringSize; ++i)
                ring[i] = 0.0f;
        }
        if (combRing != nullptr) {
            for (int i = 0; i <= combMask; ++i)
                combRing[i] = 0.0f;
        }
        resetStates();
    }

    void resetStates() noexcept HBA_NONBLOCKING {
        writeIdx = 0;
        validSamples = 0;
        combWrite = 0;
        combValid = 0;
        thiran.reset();
        for (int i = 0; i < kMaxDispStages; ++i)
            disp[static_cast<std::size_t>(i)].reset();
        loopClip.reset();
        lpState = 0.0;
        dcXPrev = 0.0;
        dcYPrev = 0.0;
        lipZ1 = 0.0;
        lipZ2 = 0.0;
        bellLp = 0.0;
        lastOut = 0.0;
        energyEnv = 0.0;
    }

    // O(1) validity-counter clear on noteOn / OS switch: zero audio-thread loops and zero stale audio reads
    // regardless of octave shift, pitch bend, glide, or sample rate!
    void clearFast() noexcept HBA_NONBLOCKING {
        validSamples = 0;
        combValid = 0;
        thiran.reset();
        for (int i = 0; i < kMaxDispStages; ++i)
            disp[static_cast<std::size_t>(i)].reset();
        loopClip.reset();
        lpState = 0.0;
        dcXPrev = 0.0;
        dcYPrev = 0.0;
        lipZ1 = 0.0;
        lipZ2 = 0.0;
        bellLp = 0.0;
        lastOut = 0.0;
        energyEnv = 0.0;
    }

    // Read delayed sample from ring buffer (integer tap, >= 1); returns 0.0 beyond validSamples.
    inline double readTap(int delaySamples) const noexcept HBA_NONBLOCKING {
        if (ring == nullptr || ringSize <= 0)
            return 0.0;
        const int d = std::clamp(delaySamples, 1, ringSize - 2);
        if (d > validSamples)
            return 0.0;
        return static_cast<double>(ring[(writeIdx - d) & ringMask]);
    }

    // Apply physical strike-position feedforward comb (1 - 0.82 * z^{-pos * P}) to excitation signal.
    inline double applyPositionComb(double exc, double pos01, int periodSamples) noexcept HBA_NONBLOCKING {
        if (combRing == nullptr || combMask <= 0)
            return exc;
        combRing[combWrite & combMask] = static_cast<float>(exc);
        const double tapF = std::clamp(pos01, 0.05, 0.95) * static_cast<double>(std::max(4, periodSamples));
        const int maxTap = combMask - 2;
        const double clampedTap = std::clamp(tapF, 1.0, static_cast<double>(maxTap));
        const int d0 = static_cast<int>(clampedTap);
        const double frac = clampedTap - static_cast<double>(d0);
        const double s0 = (d0 <= combValid) ? static_cast<double>(combRing[(combWrite - d0) & combMask]) : 0.0;
        const double s1 = (d0 + 1 <= combValid) ? static_cast<double>(combRing[(combWrite - d0 - 1) & combMask]) : 0.0;
        combWrite = (combWrite + 1) & combMask;
        if (combValid < combMask)
            ++combValid;
        const double delayed = s0 + (s1 - s0) * frac;
        // Soft normalization keeps comb energy balanced across bridge (0.05) and middle (0.50) positions.
        return (exc - 0.82 * delayed) * 0.78;
    }

    double processSample(double excSignal, double continuousDrive, double bodyScatter, const WaveguideTuning& t,
                         WaveguideModel model, double nonlin01, double pos01,
                         double sampleRate) noexcept HBA_NONBLOCKING {
        if (ring == nullptr || ringSize <= 0)
            return 0.0;

        if (model != lastModel) {
            // Flush reactive auxiliary states when switching models mid-note to stay click-free.
            lipZ1 = 0.0;
            lipZ2 = 0.0;
            bellLp = 0.0;
            loopClip.reset();
            lastModel = model;
        }

        const int fullPeriod = t.invertLoop ? (t.intDelay * 2) : t.intDelay;
        const double shapedExc = applyPositionComb(excSignal, pos01, fullPeriod);

        // 1. Read integer delay + exact phase-compensated 1st-order Thiran allpass fractional delay.
        const double rawTap = readTap(t.intDelay);
        double sig = thiran.process(rawTap, t.thiranCoef);

        // 2. Cascaded stiffness dispersion allpass chain (always active across disp01 = 0 -> zero bypass click!).
        for (int i = 0; i < t.dispStages; ++i)
            sig = disp[static_cast<std::size_t>(i)].process(sig, t.dispCoef);

        // 3. Frequency-dependent 1-pole loop damping LPF (phase-compensated at f0!).
        lpState = (1.0 - t.lpPole) * sig + t.lpPole * lpState;
        sig = lpState;

        // 4. 4 Hz DC blocker (phase-compensated at f0 so even C1 stays < 0.2 cents!).
        const double dcOut = sig - dcXPrev + t.dcPole * dcYPrev;
        dcXPrev = sig;
        dcYPrev = dcOut;
        sig = dcOut;

        // 5. Apply pitch-compensated T60 loop gain and reflection polarity.
        double refl = sig * t.loopGain;
        if (t.invertLoop)
            refl = -refl;

        // 6. Model-specific strictly passive nonlinear reflection / excitation coupling!
        const double nl = std::clamp(nonlin01, 0.0, 1.0);
        double writeVal = 0.0;
        double outVal = 0.0;

        switch (model) {
        case WaveguideModel::pluckString: {
            // Asymmetric fret-buzz / string stiffness soft saturation inside the loop.
            const double loopSig = loopClip.process(refl, nl * 0.85);
            writeVal = shapedExc + loopSig + bodyScatter;
            outVal = writeVal;
            break;
        }
        case WaveguideModel::bowedString: {
            // Helmholtz stick-slip bow interaction gated by bow pressure (lifted bow lets string ring freely).
            const double pGate = std::min(1.0, std::abs(continuousDrive) * 2.5);
            const double bowVel = std::clamp(continuousDrive * (0.45 + 0.95 * nl), -1.8, 1.8);
            const double dv = bowVel - refl;
            const double friction = 0.26 + 0.74 / ((1.0 + 2.8 * std::abs(dv)) * (1.0 + 2.8 * std::abs(dv)));
            const double bowForce = std::clamp(dv * friction * (0.28 + 0.36 * nl), -1.2, 1.2) * pGate;
            const double loopSig = loopClip.process(refl + bowForce, 0.14 + 0.48 * nl);
            writeVal = shapedExc * 0.72 + loopSig + bodyScatter;
            outVal = writeVal;
            break;
        }
        case WaveguideModel::openBore: {
            // Flute / air-jet bore: soft sigmoid air-jet coupling gated by continuous breath pressure so pitch stays
            // exact!
            const double pDrive = std::clamp(continuousDrive, -1.5, 1.5);
            const double pGate = std::min(1.0, std::abs(pDrive) * 2.5);
            const double jetIn = pDrive * 0.65 - refl * 0.55;
            const double jet = std::tanh((1.3 + 2.8 * nl) * jetIn) * (0.28 + 0.24 * nl) * pGate;
            const double loopSig = loopClip.process(refl, 0.15 + 0.55 * nl);
            writeVal = shapedExc * 0.78 + loopSig + jet * 0.45 + bodyScatter;
            outVal = writeVal;
            break;
        }
        case WaveguideModel::brassLip: {
            // Brass lip valve: nonlinear lip pressure gated by blow pressure + bright open-bell high-shelf radiation!
            const double pressure = std::clamp(continuousDrive * (0.55 + 0.65 * nl), -1.5, 1.5);
            const double pGate = std::min(1.0, std::abs(continuousDrive) * 2.5);
            const double deltaP = pressure - refl;
            const double fsSafe = std::max(8000.0, sampleRate);
            const double lipAlpha = lipPole(
                [](double fs) noexcept HBA_NONBLOCKING {
                    return std::clamp(1.0 - std::exp(-kTwoPi * 1200.0 / fs), 1.0e-4, 0.92);
                },
                fsSafe);
            lipZ1 += lipAlpha * (deltaP - lipZ1);
            lipZ2 += lipAlpha * (lipZ1 - lipZ2);
            const double lipValve = std::tanh((1.4 + 3.2 * nl) * (lipZ1 - 0.35 * lipZ2)) * (0.34 + 0.26 * nl) * pGate;
            const double loopSig = loopClip.process(refl, 0.20 + 0.65 * nl);
            writeVal = shapedExc * 0.78 + loopSig + lipValve * 0.45 + bodyScatter;
            // Open brass bell radiates bright upper harmonics (post-loop radiation, zero loop phase shift!).
            const double bellAlpha = bellPole(
                [](double fs) noexcept HBA_NONBLOCKING {
                    return std::clamp(1.0 - std::exp(-kTwoPi * 900.0 / fs), 1.0e-4, 0.90);
                },
                fsSafe);
            bellLp += bellAlpha * (writeVal - bellLp);
            outVal = writeVal * 0.72 + (writeVal - bellLp) * (0.45 + 0.35 * nl);
            break;
        }
        case WaveguideModel::singleReed: {
            // Single-reed woodwind: inverting odd-harmonic bore + clamped nonlinear reed closure gated by pressure!
            const double pressure = std::clamp(continuousDrive * (0.50 + 0.60 * nl), -1.4, 1.4);
            const double pGate = std::min(1.0, std::abs(continuousDrive) * 2.5);
            const double dp = pressure - refl;
            const double reedRefl = std::clamp(0.75 - (0.45 + 0.55 * nl) * dp, -1.0, 1.0);
            const double reedSig = std::tanh(dp * reedRefl * (1.2 + 2.0 * nl)) * (0.32 + 0.24 * nl) * pGate;
            const double loopSig = loopClip.process(refl, 0.20 + 0.55 * nl);
            writeVal = shapedExc * 0.76 + loopSig + reedSig * 0.48 + bodyScatter;
            outVal = writeVal;
            break;
        }
        case WaveguideModel::metalTube: {
            // Metallic tube: controlled wavefold reflection inside a high-stiffness 6-stage dispersive loop.
            const double folded = std::sin(std::clamp(refl * (1.0 + 1.8 * nl), -2.4, 2.4)) / (1.0 + 1.8 * nl);
            const double loopSig = refl * (1.0 - 0.55 * nl) + folded * (0.55 * nl);
            writeVal = shapedExc * 0.90 + loopClip.process(loopSig, 0.15 + 0.55 * nl) + bodyScatter;
            outVal = writeVal;
            break;
        }
        case WaveguideModel::count:
        default:
            writeVal = shapedExc + refl + bodyScatter;
            outVal = writeVal;
            break;
        }

        // Strict passive safety guard (never NaN/Inf, never explodes even under arbitrary modulation).
        if (!std::isfinite(writeVal))
            writeVal = 0.0;
        writeVal = std::clamp(writeVal, -4.0, 4.0);
        if (!std::isfinite(outVal))
            outVal = 0.0;
        outVal = std::clamp(outVal, -4.0, 4.0);

        ring[writeIdx] = static_cast<float>(writeVal);
        writeIdx = (writeIdx + 1) & ringMask;
        if (validSamples < ringSize - 1)
            ++validSamples;

        lastOut = outVal;
        const double absO = std::abs(outVal);
        energyEnv += (absO > energyEnv ? 0.08 : 0.0006) * (absO - energyEnv);
        return outVal;
    }

    // Snapshot 64 points along one active waveguide period for the live 3D Vitrelith string visualizer.
    void sampleStandingWave(std::array<float, kTelemetryStringPts>& dst,
                            int periodSamples) const noexcept HBA_NONBLOCKING {
        if (ring == nullptr || ringSize <= 0 || validSamples <= 0) {
            for (int i = 0; i < kTelemetryStringPts; ++i)
                dst[static_cast<std::size_t>(i)] = 0.0f;
            return;
        }
        const int span = std::clamp(periodSamples, 8, ringSize - 2);
        for (int i = 0; i < kTelemetryStringPts; ++i) {
            const double frac = static_cast<double>(i) / static_cast<double>(kTelemetryStringPts - 1);
            const int d = 1 + static_cast<int>(frac * static_cast<double>(span - 1));
            const double win = std::sin(kPi * frac);
            const double s = (d <= validSamples) ? static_cast<double>(ring[(writeIdx - d) & ringMask]) : 0.0;
            dst[static_cast<std::size_t>(i)] = static_cast<float>(std::clamp(s * win, -1.5, 1.5));
        }
    }
};

} // namespace vt
