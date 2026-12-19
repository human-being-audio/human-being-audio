// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// 16-Mode Coupled 2D Modal Body resonator bank using exact complex-phasor oscillators.
#pragma once

#include <hba/dsp/nonblocking.h>
#include "vt/resonator_law.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace vt {

struct ModalBody {
    std::array<double, kModalCount> re{};
    std::array<double, kModalCount> im{};
    std::array<double, kModalCount> modeEnv{};
    double energyEnv = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        for (int k = 0; k < kModalCount; ++k) {
            const auto ku = static_cast<std::size_t>(k);
            re[ku] = 0.0;
            im[ku] = 0.0;
            modeEnv[ku] = 0.0;
        }
        energyEnv = 0.0;
    }

    // Exact mono sum matching vt::modalBankResponse() in resonator_law.h to <= 0.01 dB!
    double processMono(double input, const ModalBankCoefs& bank) noexcept HBA_NONBLOCKING {
        double sum = 0.0;
        for (int k = 0; k < kModalCount; ++k) {
            const auto ku = static_cast<std::size_t>(k);
            const auto& m = bank[ku];
            const double r = m.radius;
            const double pr = r * m.cosW;
            const double pi = r * m.sinW;
            const double oldRe = re[ku];
            const double oldIm = im[ku];
            const double newRe = pr * oldRe - pi * oldIm + m.gain * input;
            const double newIm = pi * oldRe + pr * oldIm;
            re[ku] = newRe;
            im[ku] = newIm;
            sum += newRe;
        }
        return sum;
    }

    // Stereo 16-mode processing with per-mode stereo width pan and live energy tracking for UI bars & coupling!
    void processStereo(double input, const ModalBankCoefs& bank, double width01, double& outL, double& outR,
                       double& monoScatter) noexcept HBA_NONBLOCKING {
        const double w = std::clamp(width01, 0.0, 1.5);
        double accL = 0.0;
        double accR = 0.0;
        double accM = 0.0;
        for (int k = 0; k < kModalCount; ++k) {
            const auto ku = static_cast<std::size_t>(k);
            const auto& m = bank[ku];
            const double r = m.radius;
            const double pr = r * m.cosW;
            const double pi = r * m.sinW;
            const double oldRe = re[ku];
            const double oldIm = im[ku];
            double newRe = pr * oldRe - pi * oldIm + m.gain * input;
            double newIm = pi * oldRe + pr * oldIm;
            if (!std::isfinite(newRe) || !std::isfinite(newIm)) {
                newRe = 0.0;
                newIm = 0.0;
            }
            re[ku] = newRe;
            im[ku] = newIm;

            const double p = std::clamp(m.pan * w * 0.55, -0.75, 0.75);
            accL += newRe * (1.0 - p);
            accR += newRe * (1.0 + p);
            accM += newRe;

            const double mag = std::abs(newRe) + std::abs(newIm);
            modeEnv[ku] += (mag > modeEnv[ku] ? 0.06 : 0.0008) * (mag - modeEnv[ku]);
        }
        // Gentle asymptotic saturation above unity prevents resonant overdrive while keeping normal levels linear.
        outL = 2.4 * std::tanh(accL * (1.0 / 2.4));
        outR = 2.4 * std::tanh(accR * (1.0 / 2.4));
        monoScatter = 2.4 * std::tanh(accM * (1.0 / 2.4));
        const double absM = std::abs(monoScatter);
        energyEnv += (absM > energyEnv ? 0.06 : 0.0008) * (absM - energyEnv);
    }
};

} // namespace vt
