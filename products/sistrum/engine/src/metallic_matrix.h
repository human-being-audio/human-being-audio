// SPDX-License-Identifier: AGPL-3.0-or-later
// 6-Oscillator Band-Limited PolyBLEP Schmitt-Trigger Metallic Matrix + Exact TPT SVF Bandpass Resonator.
#pragma once

#include "ss/dsp_law.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ss::dsp {

// Exact Cytomic TPT SVF Bandpass Resonator (matches ss::law::svfBandpassResponse to <= 0.01 dB!).
struct TptBandpass {
    double ic1eq = 0.0;
    double ic2eq = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        ic1eq = 0.0;
        ic2eq = 0.0;
    }

    double tick(double x, double cutoffHz, double q, double fs) noexcept HBA_NONBLOCKING {
        const double fc = std::clamp(cutoffHz, 40.0, fs * 0.44);
        const double qSafe = std::clamp(q, 0.35, 12.0);
        const double g = std::tan(law::kPi * fc / fs);
        const double k = 1.0 / qSafe;
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;
        const double v3 = x - ic2eq;
        const double v1 = a1 * ic1eq + a2 * v3;
        const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = 2.0 * v1 - ic1eq;
        ic2eq = 2.0 * v2 - ic2eq;
        return k * v1; // Peak == 0 dB unity gain at center frequency!
    }
};

struct MetallicMatrix {
    std::array<double, law::kMetalOscCount> phase{};
    std::array<double, law::kMetalOscCount> lastOut{};
    std::array<double, law::kMetalOscCount> driftPhase{};
    TptBandpass bpL{};
    TptBandpass bpR{};
    double dcX = 0.0;
    double dcY = 0.0;

    void reset(std::uint32_t seed = 0x5173u) noexcept HBA_NONBLOCKING {
        std::uint32_t s = seed ^ 0x9e3779b9u;
        for (int i = 0; i < law::kMetalOscCount; ++i) {
            s = s * 1664525u + 1013904223u;
            phase[static_cast<std::size_t>(i)] = static_cast<double>(s & 0xffffu) / 65536.0;
            lastOut[static_cast<std::size_t>(i)] = 0.0;
            driftPhase[static_cast<std::size_t>(i)] = static_cast<double>(i) * 1.13;
        }
        bpL.reset();
        bpR.reset();
        dcX = 0.0;
        dcY = 0.0;
    }

    static double polyBlep(double t, double dt) noexcept HBA_NONBLOCKING {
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

    struct Stereo {
        double l = 0.0;
        double r = 0.0;
    };

    Stereo tick(double fs, MetalBank bank, MetalLogic logic, double baseHz, double spread, double detune,
                double bpFreqHz, double bpQ, double panSpread) noexcept HBA_NONBLOCKING {
        const double invFs = 1.0 / std::max(fs, 8000.0);
        // Subtle CMOS Schmitt-trigger duty asymmetry per oscillator (makes analog hats sing instead of buzz!)
        constexpr std::array<double, law::kMetalOscCount> kDuty{0.485, 0.514, 0.492, 0.518, 0.478, 0.509};
        constexpr std::array<double, law::kMetalOscCount> kDriftHz{0.71, 1.13, 1.67, 2.09, 2.71, 3.37};

        std::array<double, law::kMetalOscCount> sq{};
        for (int i = 0; i < law::kMetalOscCount; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            driftPhase[ui] += kDriftHz[ui] * invFs;
            if (driftPhase[ui] >= 1.0)
                driftPhase[ui] -= 1.0;
            const double drift = 1.0 + std::sin(law::kTwoPi * driftPhase[ui]) * 0.0085 * detune;
            double hz = law::metalOscFreqHz(bank, i, baseHz, spread, detune) * drift;
            if (logic == MetalLogic::crossFm && i > 0) {
                hz *= (1.0 + 0.36 * lastOut[ui - 1u]);
            }
            const double dt = std::clamp(hz * invFs, 1.0e-6, 0.43);
            double ph = phase[ui];
            const double pw = kDuty[ui];
            double y = (ph < pw) ? 1.0 : -1.0;
            y += polyBlep(ph, dt);
            double ph2 = ph - pw;
            if (ph2 < 0.0)
                ph2 += 1.0;
            y -= polyBlep(ph2, dt);
            sq[ui] = y;
            lastOut[ui] = y;
            ph += dt;
            if (ph >= 1.0)
                ph -= std::floor(ph);
            phase[ui] = ph;
        }

        double sigL = 0.0;
        double sigR = 0.0;
        switch (logic) {
        case MetalLogic::sum: {
            // Classic analog 6-oscillator resistor ladder + subtle diode intermod produces dense silky metallic sizzle!
            const double lin = (sq[0] + sq[1] + sq[2] + sq[3] + sq[4] + sq[5]) * (1.0 / 3.4);
            const double imod = (sq[0] * sq[2] * sq[4] + sq[1] * sq[3] * sq[5]) * 0.28;
            const double s = lin + imod;
            const double side = ((sq[0] - sq[1]) + (sq[2] - sq[3]) + (sq[4] - sq[5])) * (0.22 * panSpread);
            sigL = std::tanh((s + side) * 1.25);
            sigR = std::tanh((s - side) * 1.25);
            break;
        }
        case MetalLogic::xor6: {
            // Triple-pair & 3-way analog XOR intermodulation packs dense non-periodic metallic shimmer across 4..16
            // kHz!
            const double x0 = -sq[0] * sq[1];
            const double x1 = -sq[2] * sq[3];
            const double x2 = -sq[4] * sq[5];
            const double tri = -sq[0] * sq[2] * sq[4] + sq[1] * sq[3] * sq[5];
            const double sum = (x0 + x1 + x2) * 0.44 + tri * 0.34;
            const double side = (x0 - x2) * (0.28 * panSpread);
            sigL = sum + side;
            sigR = sum - side;
            break;
        }
        case MetalLogic::ringPairs: {
            const double r0 = sq[0] * sq[3];
            const double r1 = sq[1] * sq[4];
            const double r2 = sq[2] * sq[5];
            const double sum = (r0 + r1 + r2) * 0.54 + (sq[0] + sq[5]) * 0.12;
            const double side = (r0 - r1) * (0.28 * panSpread);
            sigL = sum + side;
            sigR = sum - side;
            break;
        }
        case MetalLogic::cmosMux: {
            // Nonlinear CMOS inverter threshold gate: punchy asymmetrical metallic crunch
            const double a = std::tanh(2.1 * (sq[0] * sq[1] + 0.7 * sq[2]));
            const double b = std::tanh(2.1 * (sq[3] * sq[4] + 0.7 * sq[5]));
            const double sum = (a + b) * 0.58;
            const double side = (a - b) * (0.28 * panSpread);
            sigL = sum + side;
            sigR = sum - side;
            break;
        }
        case MetalLogic::crossFm:
        default: {
            const double sum =
                (sq[0] * 0.45 + sq[1] * 0.55 + sq[2] * 0.65 + sq[3] * 0.70 + sq[4] * 0.65 + sq[5] * 0.60) * 0.42;
            const double side = ((sq[1] + sq[3]) - (sq[2] + sq[4])) * (0.18 * panSpread);
            sigL = sum + side;
            sigR = sum - side;
            break;
        }
        }

        // Remove any DC bias from asymmetric CMOS logic before resonant bandpass
        const double monoDc = 0.5 * (sigL + sigR);
        const double dcOut = monoDc - dcX + 0.995 * dcY;
        dcX = monoDc;
        dcY = dcOut;
        const double dcDelta = dcOut - monoDc;
        sigL += dcDelta;
        sigR += dcDelta;

        // Twin slightly-offset stereo analog bandpass resonators (authentic micro-width on wide hits!)
        const double bpSpread = 1.0 + 0.045 * panSpread;
        const double outL = bpL.tick(sigL, bpFreqHz * bpSpread, bpQ, fs);
        const double outR = bpR.tick(sigR, bpFreqHz / bpSpread, bpQ, fs);
        return {outL * 1.45, outR * 1.45};
    }
};

} // namespace ss::dsp
