// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "sb/formulas.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace sb {

// Fixed-capacity power-of-two fractional delay ring buffer (>10 ms at 192 kHz).
struct DelayBuf {
    static constexpr int kSize = 2048;
    static constexpr int kMask = kSize - 1;
    std::array<double, kSize> buf{};
    int wp = 0;

    void reset() noexcept HBA_NONBLOCKING {
        buf.fill(0.0);
        wp = 0;
    }
    void push(double x) noexcept HBA_NONBLOCKING {
        buf[static_cast<std::size_t>(wp)] = x;
        wp = (wp + 1) & kMask;
    }
    double readFrac(double delaySamples) const noexcept HBA_NONBLOCKING {
        const double d = std::clamp(delaySamples, 0.0, static_cast<double>(kSize - 4));
        const int dInt = static_cast<int>(d);
        const double frac = d - static_cast<double>(dInt);
        const int i0 = (wp - 1 - dInt) & kMask;
        const int i1 = (i0 - 1) & kMask;
        return buf[static_cast<std::size_t>(i0)] * (1.0 - frac) + buf[static_cast<std::size_t>(i1)] * frac;
    }
    double readInt(int delaySamples) const noexcept HBA_NONBLOCKING {
        const int d = std::clamp(delaySamples, 0, kSize - 2);
        return buf[static_cast<std::size_t>((wp - 1 - d) & kMask)];
    }
};

// A biquad with its state, for the Scoop (380 Hz bell + 6.2 kHz shelf; sb/formulas.h).
struct Biquad {
    hba::dsp::BiquadCoefs coefs{};
    hba::dsp::BiquadState state{};

    void reset() noexcept HBA_NONBLOCKING { state.reset(); }
    double process(double x) noexcept HBA_NONBLOCKING { return state.process(coefs, x); }
};

// Tight zero-alloc 4-line Hadamard stereo early-reflection room (8-32 ms; line lengths in sb/formulas.h).
struct MicroRoom {
    static constexpr int kLineSize = kRoomLineSize;
    static constexpr int kLineMask = kLineSize - 1;
    std::array<std::array<double, kLineSize>, 4> lines{};
    std::array<int, 4> wp{};
    std::array<int, 4> lens{kRoomLines48k};
    std::array<double, 4> lpState{};
    double hpZ1L = 0.0, hpX1L = 0.0;
    double hpZ1R = 0.0, hpX1R = 0.0;
    double hpCoef = 0.97;
    double lpCoef = 0.35;

    void prepare(double sr) noexcept HBA_NONBLOCKING {
        for (int k = 0; k < 4; ++k)
            lens[static_cast<std::size_t>(k)] = roomLineSamples(k, sr);
        hpCoef = std::exp(-hba::dsp::kTwoPi * kRoomHighpassHz / sr);
        lpCoef = std::clamp(1.0 - std::exp(-hba::dsp::kTwoPi * kRoomDampHz / sr), 0.05, 0.95);
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        for (auto& ln : lines)
            ln.fill(0.0);
        wp.fill(0);
        lpState.fill(0.0);
        hpZ1L = hpX1L = hpZ1R = hpX1R = 0.0;
    }
    void process(double inL, double inR, double amt, double fb, double& outL, double& outR) noexcept HBA_NONBLOCKING {
        // High-pass input at 220 Hz so sub-bass stays pure, dry, and phase-locked!
        const double hiL = hpCoef * (hpZ1L + inL - hpX1L);
        hpX1L = inL;
        hpZ1L = hiL;
        const double hiR = hpCoef * (hpZ1R + inR - hpX1R);
        hpX1R = inR;
        hpZ1R = hiR;

        std::array<double, 4> d{};
        for (int k = 0; k < 4; ++k) {
            const auto ki = static_cast<std::size_t>(k);
            const int rp = (wp[ki] - lens[ki]) & kLineMask;
            const double raw = lines[ki][static_cast<std::size_t>(rp)];
            lpState[ki] += lpCoef * (raw - lpState[ki]);
            d[ki] = lpState[ki];
        }

        // Orthogonal 4x4 Hadamard diffusion matrix (energy-preserving)
        const double h0 = 0.5 * (d[0] + d[1] + d[2] + d[3]);
        const double h1 = 0.5 * (d[0] - d[1] + d[2] - d[3]);
        const double h2 = 0.5 * (d[0] + d[1] - d[2] - d[3]);
        const double h3 = 0.5 * (d[0] - d[1] - d[2] + d[3]);

        const double injL = hiL * kRoomInject;
        const double injR = hiR * kRoomInject;
        const std::array<double, 4> next{injL + fb * h0, injR + fb * h1, injL + fb * h2, injR + fb * h3};
        for (int k = 0; k < 4; ++k) {
            const auto ki = static_cast<std::size_t>(k);
            lines[ki][static_cast<std::size_t>(wp[ki])] = next[ki];
            wp[ki] = (wp[ki] + 1) & kLineMask;
        }

        const double wetL = (kRoomMixLeft[0] * d[0] + kRoomMixLeft[2] * d[2] + kRoomMixLeft[1] * d[1]) * amt * kRoomOut;
        const double wetR =
            (kRoomMixRight[1] * d[1] + kRoomMixRight[3] * d[3] + kRoomMixRight[0] * d[0]) * amt * kRoomOut;
        outL = inL + wetL;
        outR = inR + wetR;
    }
};

} // namespace sb
