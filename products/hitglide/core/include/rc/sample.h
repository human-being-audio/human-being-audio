// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Stereo transient sample container and 8-band Goertzel spectral-imprint analyzer shared between
// Hitglide's engine (SampleExchange, CaptureRing, TransientKit) and plugin SampleStore.
#pragma once

#include "rc/telemetry.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace rc {

// 8 logarithmically spaced probe bands spanning fundamental body to crisp upper sheen.
inline constexpr std::array<double, 8> kImprintBandHz{140.0, 260.0, 480.0, 880.0, 1550.0, 2700.0, 4400.0, 6800.0};

// Precomputed 2*cos(2*pi*f/sr) Goertzel coefficients so audio-thread spectral imprint analysis
// needs zero transcendental calls and zero allocations.
struct ImprintCoefs {
    std::array<double, 8> coeff{};

    static ImprintCoefs make(double sampleRate) noexcept {
        constexpr double kTwoPi = 6.28318530717958647692;
        const double sr = std::max(sampleRate, 8000.0);
        const double nyq = 0.45 * sr;
        ImprintCoefs c{};
        for (std::size_t b = 0; b < kImprintBandHz.size(); ++b) {
            const double f = std::min(kImprintBandHz[b], nyq);
            c.coeff[b] = 2.0 * std::cos(kTwoPi * f / sr);
        }
        return c;
    }
};

// The frames of a hit its spectral imprint is read from.
inline int imprintFrames(double sampleRate) noexcept HBA_NONBLOCKING {
    return std::clamp(static_cast<int>(0.048 * std::max(sampleRate, 8000.0)), 64, 1024);
}

// Extracts a normalized 8-harmonic timbre profile from up to 64 ms of a stereo transient.
// Uses a gentle Hann window and perceptual tilt compensation so the Matched carrier tracks
// whether a transient is dark/woody, midrange-snappy, or bright/metallic without losing punch.
inline void computeSpectralImprint(const float* left, const float* right, int length, const ImprintCoefs& coefs,
                                   double sampleRate, std::array<float, 8>& out) noexcept HBA_NONBLOCKING {
    constexpr std::array<float, 8> kDefault{0.92f, 0.56f, 0.38f, 0.28f, 0.21f, 0.16f, 0.12f, 0.09f};
    if (left == nullptr || right == nullptr || length < 32) {
        out = kDefault;
        return;
    }

    const int n = std::min(length, imprintFrames(sampleRate));
    // Stride if sample rate is very high so we always stay <= 512 Goertzel steps (~4096 MACs).
    const int step = std::max(1, n / 384);
    const int steps = std::max(1, n / step);
    const double invSteps = 1.0 / static_cast<double>(steps);

    std::array<double, 8> mag{};
    double maxMag = 1.0e-7;
    // Recompute stride-adjusted Goertzel coefficients cleanly when step > 1 via Chebyshev recurrence T_k(cos w):
    // for typical 44.1/48 kHz (step == 1 or 2), 2*cos(2w) = c^2 - 2, zero trig needed.
    std::array<double, 8> cEff = coefs.coeff;
    if (step == 2) {
        for (double& c : cEff)
            c = c * c - 2.0;
    } else if (step == 3) {
        for (double& c : cEff)
            c = c * (c * c - 3.0);
    } else if (step >= 4) {
        for (double& c : cEff) {
            const double c2 = c * c - 2.0;
            c = c2 * c2 - 2.0;
        }
    }

    for (std::size_t b = 0; b < 8; ++b) {
        const double c = cEff[b];
        double s1 = 0.0;
        double s2 = 0.0;
        for (int k = 0; k < steps; ++k) {
            const int idx = k * step;
            const double u = static_cast<double>(k) * invSteps;
            // Lightweight parabolic Hann approximation (zero trig): 4u(1-u)
            const double win = 4.0 * u * (1.0 - u);
            const double x = 0.5 * (static_cast<double>(left[idx]) + static_cast<double>(right[idx])) * win;
            const double s0 = x + c * s1 - s2;
            s2 = s1;
            s1 = s0;
        }
        const double power = std::max(0.0, s1 * s1 + s2 * s2 - c * s1 * s2);
        // Gentle perceptual frequency weight (compensates natural 1/f rolloff of acoustic drums).
        const double tilt = 1.0 + 0.14 * static_cast<double>(b);
        mag[b] = std::sqrt(power) * tilt;
        maxMag = std::max(maxMag, mag[b]);
    }

    if (maxMag < 1.0e-5) {
        out = kDefault;
        return;
    }

    // Keep fundamental anchor present (>= 0.42) so Matched carrier always locks pitch cleanly,
    // while upper harmonics faithfully mirror the captured transient's spectral balance.
    const double invMax = 1.0 / maxMag;
    for (std::size_t b = 0; b < 8; ++b) {
        const double norm = std::clamp(mag[b] * invMax, 0.0, 1.0);
        const double shaped = std::sqrt(norm); // gentler contrast so quiet bands remain musical
        out[b] = static_cast<float>(b == 0 ? std::max(0.45, shaped) : shaped);
    }
}

struct UserSample {
    static constexpr double kMaxSeconds = 2.0;
    static constexpr int kMaxFrames = 384000; // 2.0 s @ 192 kHz

    double sampleRate = 48000.0;
    std::string name;
    std::vector<float> left;
    std::vector<float> right;
    double refRms = 0.20;
    std::array<float, TelemetrySnapshot::kWaveBins> wave{};
    std::array<float, 8> imprint{0.92f, 0.56f, 0.38f, 0.28f, 0.21f, 0.16f, 0.12f, 0.09f};

    static constexpr bool supportedRate(double sr) noexcept { return sr >= 8000.0 && sr <= 384000.0; }

    bool valid() const noexcept HBA_NONBLOCKING {
        return supportedRate(sampleRate) && left.size() >= 64 && left.size() == right.size();
    }

    int frames() const noexcept HBA_NONBLOCKING { return static_cast<int>(std::min(left.size(), right.size())); }

    void analyse() noexcept {
        if (!valid()) {
            refRms = 0.20;
            wave.fill(0.0f);
            imprint = {0.92f, 0.56f, 0.38f, 0.28f, 0.21f, 0.16f, 0.12f, 0.09f};
            return;
        }
        const int n = frames();
        const int refN = std::min(n, std::max(64, static_cast<int>(0.060 * sampleRate)));
        double sumSq = 0.0;
        for (int i = 0; i < refN; ++i) {
            const double l = left[static_cast<std::size_t>(i)];
            const double r = right[static_cast<std::size_t>(i)];
            sumSq += 0.5 * (l * l + r * r);
        }
        const double rms = std::sqrt(sumSq / static_cast<double>(std::max(1, refN)));
        refRms = std::clamp(rms >= 0.002 ? rms : 0.20, 0.04, 0.65);

        float maxPeak = 1.0e-4f;
        for (int b = 0; b < TelemetrySnapshot::kWaveBins; ++b) {
            const int i0 = (b * n) / TelemetrySnapshot::kWaveBins;
            const int i1 = std::max(i0 + 1, ((b + 1) * n) / TelemetrySnapshot::kWaveBins);
            float peak = 0.0f;
            for (int i = i0; i < i1 && i < n; ++i) {
                const float m =
                    0.5f * (std::abs(left[static_cast<std::size_t>(i)]) + std::abs(right[static_cast<std::size_t>(i)]));
                peak = std::max(peak, m);
            }
            wave[static_cast<std::size_t>(b)] = peak;
            maxPeak = std::max(maxPeak, peak);
        }
        const float inv = 1.0f / maxPeak;
        for (float& w : wave)
            w = std::clamp(w * inv, 0.0f, 1.0f);

        computeSpectralImprint(left.data(), right.data(), n, ImprintCoefs::make(sampleRate), sampleRate, imprint);
    }

    void readHermite(double pos, double& outL, double& outR) const noexcept HBA_NONBLOCKING {
        const int n = frames();
        if (n < 4 || pos < 0.0 || pos >= static_cast<double>(n - 1)) {
            outL = 0.0;
            outR = 0.0;
            return;
        }
        const int i1 = static_cast<int>(pos);
        const double t = pos - static_cast<double>(i1);
        const int i0 = std::max(0, i1 - 1);
        const int i2 = std::min(n - 1, i1 + 1);
        const int i3 = std::min(n - 1, i1 + 2);

        const auto hermite = [t](double y0, double y1, double y2, double y3) noexcept HBA_NONBLOCKING {
            const double c0 = y1;
            const double c1 = 0.5 * (y2 - y0);
            const double c2 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
            const double c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + c0;
        };

        outL = hermite(left[static_cast<std::size_t>(i0)], left[static_cast<std::size_t>(i1)],
                       left[static_cast<std::size_t>(i2)], left[static_cast<std::size_t>(i3)]);
        outR = hermite(right[static_cast<std::size_t>(i0)], right[static_cast<std::size_t>(i1)],
                       right[static_cast<std::size_t>(i2)], right[static_cast<std::size_t>(i3)]);
    }
};

} // namespace rc
