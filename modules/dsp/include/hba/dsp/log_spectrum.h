// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace hba::dsp {

// Lightweight log-spaced DFT from 24 Hz to 18 kHz, updated twice per window.
template <int Bins, int Length = 256> struct LogSpectrum {
    static_assert(Bins > 1 && Length >= 2 && (Length & (Length - 1)) == 0,
                  "Use at least two bins and a power-of-two window");
    std::array<float, Length> ring{};
    std::array<float, Bins> smoothed{};
    std::array<double, Bins> cosStep{};
    std::array<double, Bins> sinStep{};
    std::array<float, Length> hann{};
    int writePos = 0;
    int sinceUpdate = 0;
    float curHopPeak = 0.0f;
    float prevHopPeak = 0.0f;
    bool settled = true;

    void prepare(double sr) noexcept HBA_NONBLOCKING {
        const double fs = std::max(8000.0, sr);
        for (int n = 0; n < Length; ++n) {
            hann[static_cast<std::size_t>(n)] = static_cast<float>(
                0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(n) / static_cast<double>(Length - 1)));
        }
        for (int b = 0; b < Bins; ++b) {
            const double t = static_cast<double>(b) / static_cast<double>(Bins - 1);
            const double hz = 24.0 * std::pow(18000.0 / 24.0, t);
            const double w = kTwoPi * std::min(hz, 0.48 * fs) / fs;
            cosStep[static_cast<std::size_t>(b)] = std::cos(w);
            sinStep[static_cast<std::size_t>(b)] = std::sin(w);
        }
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : ring)
            x = 0.0f;
        for (auto& x : smoothed)
            x = 0.0f;
        writePos = 0;
        sinceUpdate = 0;
        curHopPeak = 0.0f;
        prevHopPeak = 0.0f;
        settled = true;
    }

    void push(float mono) noexcept HBA_NONBLOCKING {
        ring[static_cast<std::size_t>(writePos)] = mono;
        writePos = (writePos + 1) & (Length - 1);
        curHopPeak = std::max(curHopPeak, std::abs(mono));
        ++sinceUpdate;
        if (sinceUpdate >= Length / 2) {
            sinceUpdate = 0;
            const float windowPeak = std::max(prevHopPeak, curHopPeak);
            prevHopPeak = curHopPeak;
            curHopPeak = 0.0f;
            if (windowPeak > 1.0e-5f) {
                settled = false;
                compute();
            } else if (!settled) {
                float maxBin = 0.0f;
                for (float& cur : smoothed) {
                    cur *= 0.84f;
                    maxBin = std::max(maxBin, cur);
                }
                if (maxBin < 1.0e-4f) {
                    for (auto& x : smoothed)
                        x = 0.0f;
                    settled = true;
                }
            }
        }
    }

    void compute() noexcept HBA_NONBLOCKING {
        // Advance independent bins together. This reads and windows each sample once
        // while keeping the original order of every bin's complex sum.
        std::array<double, Bins> wr{}, wi{}, re{}, im{};
        for (auto& x : wr)
            x = 1.0;
        for (int n = 0; n < Length; ++n) {
            const auto idx = static_cast<std::size_t>((writePos + n) & (Length - 1));
            const double x = static_cast<double>(ring[idx]) * hann[static_cast<std::size_t>(n)];
            for (std::size_t b = 0; b < Bins; ++b) {
                re[b] += x * wr[b];
                im[b] -= x * wi[b];
                const double nextWr = wr[b] * cosStep[b] - wi[b] * sinStep[b];
                wi[b] = wr[b] * sinStep[b] + wi[b] * cosStep[b];
                wr[b] = nextWr;
            }
        }
        for (std::size_t b = 0; b < Bins; ++b) {
            const double mag = std::sqrt(re[b] * re[b] + im[b] * im[b]) * (2.0 / static_cast<double>(Length));
            const double db = 20.0 * std::log10(std::max(1.0e-5, mag));
            const float norm = static_cast<float>(std::clamp((db + 66.0) / 60.0, 0.0, 1.0));
            auto& cur = smoothed[b];
            cur = norm > cur ? (cur + 0.55f * (norm - cur)) : (cur + 0.16f * (norm - cur));
        }
    }
};

} // namespace hba::dsp
