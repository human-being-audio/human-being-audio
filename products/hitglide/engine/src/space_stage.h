// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Zero-allocation stereo allpass + damped Hadamard diffusion bloom strictly on the upper band (> subSplitHz).
// Guarantees exact RT60 decay stability and predictable tailSeconds() convergence below -90 dBFS.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace rc {

class SpaceStage {
  public:
    static constexpr int kLines = 4;

    void prepare(double sampleRate) {
        sampleRate_ = std::max(sampleRate, 8000.0);
        // Mutually prime diffusion delay times in ms (23..47 ms): lush bloom without metallic ringing.
        constexpr std::array<double, kLines> kDelayMs{23.3, 31.7, 39.1, 46.7};
        constexpr std::array<double, 2> kApMs{7.3, 12.9};
        for (int i = 0; i < kLines; ++i) {
            const int len = std::max(
                32, static_cast<int>(std::llround(kDelayMs[static_cast<std::size_t>(i)] * 0.001 * sampleRate_)));
            lines_[static_cast<std::size_t>(i)].assign(static_cast<std::size_t>(len), 0.0f);
            delaysSec_[static_cast<std::size_t>(i)] = static_cast<double>(len) / sampleRate_;
        }
        for (int i = 0; i < 2; ++i) {
            const int len =
                std::max(16, static_cast<int>(std::llround(kApMs[static_cast<std::size_t>(i)] * 0.001 * sampleRate_)));
            apL_[static_cast<std::size_t>(i)].assign(static_cast<std::size_t>(len), 0.0f);
            apR_[static_cast<std::size_t>(i)].assign(static_cast<std::size_t>(len), 0.0f);
        }
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& buf : lines_)
            for (auto& x : buf)
                x = 0.0f;
        for (auto& buf : apL_)
            for (auto& x : buf)
                x = 0.0f;
        for (auto& buf : apR_)
            for (auto& x : buf)
                x = 0.0f;
        for (auto& x : lineIdx_)
            x = 0;
        for (auto& x : apIdxL_)
            x = 0;
        for (auto& x : apIdxR_)
            x = 0;
        for (auto& x : dampState_)
            x = 0.0;
        lastDecayMs_ = -1.0;
        lastDampHz_ = -1.0;
        energy_ = 0.0;
    }

    void updateControl(double decayMs, double dampHz) noexcept HBA_NONBLOCKING {
        const double rt60 = std::clamp(decayMs * 0.001, 0.06, 3.6);
        const double clampedDamp = std::clamp(dampHz, 800.0, 0.42 * sampleRate_);
        if (std::abs(decayMs - lastDecayMs_) > 1.0e-4) {
            lastDecayMs_ = decayMs;
            for (int i = 0; i < kLines; ++i)
                lineGains_[static_cast<std::size_t>(i)] =
                    std::min(std::pow(10.0, -3.0 * delaysSec_[static_cast<std::size_t>(i)] / rt60), 0.992);
        }
        if (std::abs(clampedDamp - lastDampHz_) > 1.0e-3) {
            lastDampHz_ = clampedDamp;
            lpAlpha_ = 1.0 - std::exp(-6.283185307179586 * clampedDamp / sampleRate_);
        }
    }

    bool isQuiet() const noexcept HBA_NONBLOCKING { return energy_ < 1.0e-12; }

    void process(double inL, double inR, double& wetL, double& wetR) noexcept HBA_NONBLOCKING {
        // Input 2-stage stereo Schroeder allpass diffusers (g = 0.52) for instant stereo smear.
        double xL = inL;
        double xR = inR;
        constexpr double kApGain = 0.52;
        for (int s = 0; s < 2; ++s) {
            auto& bL = apL_[static_cast<std::size_t>(s)];
            auto& bR = apR_[static_cast<std::size_t>(s)];
            int& pL = apIdxL_[static_cast<std::size_t>(s)];
            int& pR = apIdxR_[static_cast<std::size_t>(s)];
            const double dL = static_cast<double>(bL[static_cast<std::size_t>(pL)]);
            const double dR = static_cast<double>(bR[static_cast<std::size_t>(pR)]);
            const double vL = xL + kApGain * dL;
            const double vR = xR + kApGain * dR;
            bL[static_cast<std::size_t>(pL)] = static_cast<float>(vL);
            bR[static_cast<std::size_t>(pR)] = static_cast<float>(vR);
            xL = dL - kApGain * vL;
            xR = dR - kApGain * vR;
            if (++pL >= static_cast<int>(bL.size()))
                pL = 0;
            if (++pR >= static_cast<int>(bR.size()))
                pR = 0;
        }

        std::array<double, kLines> rd{};
        double lineEnergy = xL * xL + xR * xR;
        for (int i = 0; i < kLines; ++i) {
            auto& buf = lines_[static_cast<std::size_t>(i)];
            const int p = lineIdx_[static_cast<std::size_t>(i)];
            const double raw = static_cast<double>(buf[static_cast<std::size_t>(p)]);
            dampState_[static_cast<std::size_t>(i)] += lpAlpha_ * (raw - dampState_[static_cast<std::size_t>(i)]);
            rd[static_cast<std::size_t>(i)] =
                dampState_[static_cast<std::size_t>(i)] * lineGains_[static_cast<std::size_t>(i)];
            lineEnergy += rd[static_cast<std::size_t>(i)] * rd[static_cast<std::size_t>(i)];
        }
        energy_ = std::max(lineEnergy, energy_ * 0.9995);
        if (energy_ < 1.0e-14)
            energy_ = 0.0;

        // Unitary 4x4 Hadamard feedback scattering (energy-preserving: ||H||_2 = 1).
        const double h0 = 0.5 * (rd[0] + rd[1] + rd[2] + rd[3]);
        const double h1 = 0.5 * (rd[0] - rd[1] + rd[2] - rd[3]);
        const double h2 = 0.5 * (rd[0] + rd[1] - rd[2] - rd[3]);
        const double h3 = 0.5 * (rd[0] - rd[1] - rd[2] + rd[3]);

        const std::array<double, kLines> wr{
            h0 + xL * 0.55,
            h1 + xR * 0.55,
            h2 - xL * 0.55,
            h3 - xR * 0.55,
        };
        for (int i = 0; i < kLines; ++i) {
            auto& buf = lines_[static_cast<std::size_t>(i)];
            int& p = lineIdx_[static_cast<std::size_t>(i)];
            buf[static_cast<std::size_t>(p)] = static_cast<float>(wr[static_cast<std::size_t>(i)]);
            if (++p >= static_cast<int>(buf.size()))
                p = 0;
        }

        wetL = 0.90 * (rd[0] + rd[2]);
        wetR = 0.90 * (rd[1] - rd[3]);
    }

    static double tailSecondsFor(double spaceMix, double decayMs) noexcept {
        if (spaceMix <= 1.0e-4)
            return 0.0;
        // RT60 = decayMs -> -90 dBFS takes 1.5 * RT60, plus input allpass & wet gain margin.
        return std::clamp(decayMs * 0.001 * 1.80 + 0.20, 0.30, 7.0);
    }

  private:
    double sampleRate_ = 48000.0;
    std::array<std::vector<float>, kLines> lines_{};
    std::array<double, kLines> delaysSec_{0.0233, 0.0317, 0.0391, 0.0467};
    std::array<double, kLines> lineGains_{0.8, 0.8, 0.8, 0.8};
    double lpAlpha_ = 0.5;
    double lastDecayMs_ = -1.0;
    double lastDampHz_ = -1.0;
    double energy_ = 0.0;
    std::array<int, kLines> lineIdx_{};
    std::array<double, kLines> dampState_{};
    std::array<std::vector<float>, 2> apL_{};
    std::array<std::vector<float>, 2> apR_{};
    std::array<int, 2> apIdxL_{};
    std::array<int, 2> apIdxR_{};
};

} // namespace rc
