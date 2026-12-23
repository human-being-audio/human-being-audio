// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Clean-room bandlimited mipmapped wavetable bank built once per process via
// Radix-2 IFFT (hba::dsp::RealFft<512>) with 4-point Cubic Hermite interpolation.
// 16 banks x 32 morph frames x 8 mipmaps x 512 samples (shared immutable singleton: < 2 ms per instance).
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/stft.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace vl::detail {

class WavetableBank {
  public:
    static constexpr std::size_t kBanks = 16;
    static constexpr std::size_t kFrames = 32;
    static constexpr std::size_t kMips = 8;
    static constexpr std::size_t kSize = 512;
    static constexpr std::size_t kPad = 3; // wrap [kSize], [kSize+1], [kSize+2] for branch-free 4-pt Hermite
    static constexpr std::size_t kStride = kSize + kPad;
    static constexpr int kMaxHarmonics = 128;

    WavetableBank() { buildAll(); }

    // 4-point Cubic Hermite + morph-frame + mipmap trilinear lookup, strictly nonblocking.
    double sample(std::size_t bank, double phase, double morph01, double phaseInc) const noexcept HBA_NONBLOCKING {
        const std::size_t b = bank < kBanks ? bank : 0u;
        double p = phase - std::floor(phase);
        if (!std::isfinite(p) || p < 0.0 || p >= 1.0)
            p = 0.0;
        const double pos = p * static_cast<double>(kSize);
        const std::size_t i0 = std::min(static_cast<std::size_t>(pos), kSize - 1u);
        const double t = pos - static_cast<double>(i0);

        const double mClamped = std::clamp(morph01, 0.0, 1.0) * static_cast<double>(kFrames - 1u);
        const auto f0 = static_cast<std::size_t>(mClamped);
        const std::size_t f1 = std::min(f0 + 1u, kFrames - 1u);
        const double ff = mClamped - static_cast<double>(f0);

        const double safeDt = std::max(std::abs(phaseInc), 1.0e-6);
        const double maxSafeH = 0.46 / safeDt;
        double mipF = 0.0;
        if (maxSafeH < static_cast<double>(kMaxHarmonics))
            mipF = std::log2(static_cast<double>(kMaxHarmonics) / std::max(maxSafeH, 1.0));
        mipF = std::clamp(mipF, 0.0, static_cast<double>(kMips - 1u));
        const auto m0 = static_cast<std::size_t>(mipF);
        const std::size_t m1 = std::min(m0 + 1u, kMips - 1u);
        const double mf = mipF - static_cast<double>(m0);

        const auto readHermite = [&](std::size_t mip, std::size_t frame) noexcept HBA_NONBLOCKING {
            const float* tbl = framePtr(b, mip, frame);
            // Offset by +1 because tbl[0] holds sample kSize-1 and tbl[1..kSize] hold samples 0..kSize-1
            const double ym1 = static_cast<double>(tbl[i0]);
            const double y0 = static_cast<double>(tbl[i0 + 1u]);
            const double y1 = static_cast<double>(tbl[i0 + 2u]);
            const double y2 = static_cast<double>(tbl[i0 + 3u]);
            const double c0 = y0;
            const double c1 = 0.5 * (y1 - ym1);
            const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
            const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
            return ((c3 * t + c2) * t + c1) * t + c0;
        };

        const double s00 = readHermite(m0, f0);
        const double s01 = readHermite(m0, f1);
        const double s0 = s00 + ff * (s01 - s00);
        if (m0 == m1 || mf < 1.0e-4)
            return s0;

        const double s10 = readHermite(m1, f0);
        const double s11 = readHermite(m1, f1);
        const double s1 = s10 + ff * (s11 - s10);
        return s0 + mf * (s1 - s0);
    }

  private:
    const float* framePtr(std::size_t b, std::size_t m, std::size_t f) const noexcept HBA_NONBLOCKING {
        return data_.data() + (((b * kMips + m) * kFrames + f) * kStride);
    }

    float* framePtrMut(std::size_t b, std::size_t m, std::size_t f) noexcept {
        return data_.data() + (((b * kMips + m) * kFrames + f) * kStride);
    }

    static double lanczosSigma(int k, int maxK) noexcept {
        if (maxK <= 2 || k <= 1)
            return 1.0;
        const double x = hba::dsp::kPi * static_cast<double>(k) / static_cast<double>(maxK + 1);
        return std::sin(x) / x;
    }

    static double besselJ(int n, double x) noexcept {
        double sum = 0.0;
        const double halfX = 0.5 * x;
        double term = std::pow(halfX, static_cast<double>(n));
        double fact = 1.0;
        for (int i = 2; i <= n; ++i)
            fact *= static_cast<double>(i);
        term /= fact;
        sum += term;
        for (int k = 1; k <= 20; ++k) {
            term *= -(halfX * halfX) / (static_cast<double>(k) * static_cast<double>(k + n));
            sum += term;
            if (std::abs(term) < 1.0e-12)
                break;
        }
        return sum;
    }

    static void harmonicProfile(std::size_t bank, double t, std::array<double, kMaxHarmonics + 1>& amp,
                                std::array<double, kMaxHarmonics + 1>& ph) noexcept {
        amp.fill(0.0);
        ph.fill(0.0);
        const double twoPi = hba::dsp::kTwoPi;

        switch (bank) {
        case 0: {
            // 0: Prism Saw — sine -> warm tri -> classic saw -> resonant formant saw -> narrow edge pulse
            for (int k = 1; k <= kMaxHarmonics; ++k) {
                const double kd = static_cast<double>(k);
                const double saw = 1.0 / kd;
                const double tri = (k % 2 == 1) ? (1.0 / (kd * kd)) : 0.0;
                const double pw = 0.5 - 0.36 * t;
                const double pulse = std::abs(std::sin(hba::dsp::kPi * kd * pw)) / kd;
                const double formantCenter = 2.0 + 18.0 * t;
                const double formant = std::exp(-0.5 * std::pow((kd - formantCenter) / (2.2 + 3.0 * t), 2.0));
                if (t < 0.33) {
                    const double u = t / 0.33;
                    amp[static_cast<std::size_t>(k)] = (k == 1 ? (1.0 - u) : 0.0) + u * (0.4 * tri + 0.6 * saw);
                } else if (t < 0.66) {
                    const double u = (t - 0.33) / 0.33;
                    amp[static_cast<std::size_t>(k)] = (1.0 - u) * saw + u * (0.7 * saw + 0.65 * formant * saw * 3.0);
                } else {
                    const double u = (t - 0.66) / 0.34;
                    amp[static_cast<std::size_t>(k)] =
                        (1.0 - u) * (0.7 * saw + 0.65 * formant * saw * 3.0) + u * (0.35 * saw + 1.15 * pulse);
                }
                ph[static_cast<std::size_t>(k)] = 0.15 * t * kd;
            }
            break;
        }
        case 1: {
            // 1: Choir Pulse — human vowel formant morph (OO -> OH -> AH -> EH -> EE)
            static constexpr std::array<double, 5> kF1{2.4, 3.8, 6.2, 4.4, 2.2};
            static constexpr std::array<double, 5> kF2{6.5, 7.6, 10.5, 16.5, 22.0};
            static constexpr std::array<double, 5> kF3{19.0, 21.0, 23.0, 25.0, 29.0};
            const double vt = t * 4.0;
            const auto v0 = static_cast<std::size_t>(std::min(3.0, std::floor(vt)));
            const std::size_t v1 = std::min(v0 + 1u, std::size_t{4});
            const double vf = vt - static_cast<double>(v0);
            const double f1 = kF1[v0] + vf * (kF1[v1] - kF1[v0]);
            const double f2 = kF2[v0] + vf * (kF2[v1] - kF2[v0]);
            const double f3 = kF3[v0] + vf * (kF3[v1] - kF3[v0]);
            for (int k = 1; k <= kMaxHarmonics; ++k) {
                const double kd = static_cast<double>(k);
                const double g1 = 1.0 * std::exp(-0.5 * std::pow((kd - f1) / 1.5, 2.0));
                const double g2 = 0.72 * std::exp(-0.5 * std::pow((kd - f2) / 2.4, 2.0));
                const double g3 = 0.36 * std::exp(-0.5 * std::pow((kd - f3) / 3.6, 2.0));
                const double fund = (k == 1) ? 0.55 : (0.14 / kd);
                amp[static_cast<std::size_t>(k)] = fund + g1 + g2 + g3;
                ph[static_cast<std::size_t>(k)] = (k % 2 == 0) ? 0.4 : 0.0;
            }
            break;
        }
        case 2: {
            // 2: Glass Bell — crystalline bell & glassy harmonic clusters
            static constexpr std::array<int, 12> kBellH{1, 2, 3, 5, 7, 9, 11, 14, 17, 21, 27, 34};
            amp[1] = 1.0;
            for (std::size_t i = 0; i < kBellH.size(); ++i) {
                const int h = kBellH[i];
                const double idxNorm = static_cast<double>(i) / static_cast<double>(kBellH.size() - 1u);
                const double reveal = std::clamp((t * 1.35 - idxNorm * 0.75) * 2.2, 0.0, 1.0);
                amp[static_cast<std::size_t>(h)] += reveal * (0.95 / std::pow(static_cast<double>(h), 0.55));
                ph[static_cast<std::size_t>(h)] = twoPi * 0.13 * static_cast<double>(i * i);
            }
            break;
        }
        case 3: {
            // 3: Brass Stack — lush brass harmonics opening with filter-like spectral tilt & fifth overtones
            const double roll = 1.8 - 1.15 * t;
            for (int k = 1; k <= kMaxHarmonics; ++k) {
                const double kd = static_cast<double>(k);
                const double base = 1.0 / std::pow(kd, roll);
                const double hornPeak = 1.0 + 0.9 * t * std::exp(-0.5 * std::pow((kd - (3.0 + 7.0 * t)) / 2.5, 2.0));
                const double fifth = (k % 3 == 0) ? (1.0 + 0.45 * t) : 1.0;
                amp[static_cast<std::size_t>(k)] = base * hornPeak * fifth;
                ph[static_cast<std::size_t>(k)] = 0.08 * kd * kd * t;
            }
            break;
        }
        case 4: {
            // 4: Acid Hollow — odd-harmonic hollow squelch morphing to narrow pulse + resonant notch
            for (int k = 1; k <= kMaxHarmonics; ++k) {
                const double kd = static_cast<double>(k);
                const double odd = (k % 2 == 1) ? (1.0 / kd) : (0.12 * t / kd);
                const double resCenter = 3.0 + 24.0 * t;
                const double peak = 1.0 + 2.2 * std::exp(-0.5 * std::pow((kd - resCenter) / 1.8, 2.0));
                const double notch = 1.0 - 0.8 * std::exp(-0.5 * std::pow((kd - (1.0 + 10.0 * t)) / 1.2, 2.0));
                amp[static_cast<std::size_t>(k)] = std::max(0.0, odd * peak * notch);
            }
            break;
        }
        case 5: {
            // 5: Metal FM — Bessel-weighted C:M=1:2 & 1:3 phase modulation spectra
            const double beta = 0.15 + 5.2 * t;
            const int ratio = t < 0.55 ? 2 : 3;
            for (int n = -14; n <= 14; ++n) {
                const int freq = 1 + n * ratio;
                const int absFreq = std::abs(freq);
                if (absFreq >= 1 && absFreq <= kMaxHarmonics) {
                    const double j = besselJ(std::abs(n), beta);
                    const double sign = (n < 0 && ((-n) % 2 == 1)) ? -1.0 : 1.0;
                    const double val = sign * j * (freq < 0 ? -1.0 : 1.0);
                    amp[static_cast<std::size_t>(absFreq)] += std::abs(val);
                    ph[static_cast<std::size_t>(absFreq)] = (val < 0.0) ? hba::dsp::kPi : 0.0;
                }
            }
            amp[1] = std::max(amp[1], 0.35);
            break;
        }
        case 6: {
            // 6: Drawbar — organ additive registrations (1, 2, 3, 4, 6, 8, 10, 12, 16)
            static constexpr std::array<int, 9> kBars{1, 2, 3, 4, 6, 8, 10, 12, 16};
            static constexpr std::array<double, 9> kLow{1.0, 0.75, 0.25, 0.30, 0.0, 0.0, 0.0, 0.0, 0.0};
            static constexpr std::array<double, 9> kMid{0.85, 0.90, 0.70, 0.65, 0.45, 0.55, 0.15, 0.10, 0.20};
            static constexpr std::array<double, 9> kHi{0.80, 0.85, 0.85, 0.80, 0.70, 0.75, 0.55, 0.50, 0.65};
            for (std::size_t i = 0; i < kBars.size(); ++i) {
                double g = 0.0;
                if (t < 0.5) {
                    const double u = t * 2.0;
                    g = kLow[i] + u * (kMid[i] - kLow[i]);
                } else {
                    const double u = (t - 0.5) * 2.0;
                    g = kMid[i] + u * (kHi[i] - kMid[i]);
                }
                amp[static_cast<std::size_t>(kBars[i])] = g;
            }
            break;
        }
        case 7: {
            // 7: Spectral Swarm — phase-dispersed comb-sculpted pad spectrum
            for (int k = 1; k <= kMaxHarmonics; ++k) {
                const double kd = static_cast<double>(k);
                const double comb = 0.5 + 0.5 * std::cos(kd * (0.45 + 1.15 * t) + t * 5.0);
                amp[static_cast<std::size_t>(k)] = (0.25 + 0.75 * comb) / std::pow(kd, 0.72);
                ph[static_cast<std::size_t>(k)] = twoPi * 0.61803398875 * kd * kd * (0.2 + 0.8 * t);
            }
            break;
        }
        case 8: {
            // 8: Neuro Growl — vocal throat notch + ripping asymmetric saw-formant mid bark
            for (int k = 1; k <= kMaxHarmonics; ++k) {
                const double kd = static_cast<double>(k);
                const double base = 1.0 / std::pow(kd, 0.75);
                const double throat1 = 3.0 + 11.0 * t;
                const double throat2 = 14.0 + 22.0 * (1.0 - t);
                const double notchH = 7.0 + 16.0 * t;
                const double f1 = 1.8 * std::exp(-0.5 * std::pow((kd - throat1) / 1.9, 2.0));
                const double f2 = 1.5 * std::exp(-0.5 * std::pow((kd - throat2) / 3.2, 2.0));
                const double dip = 1.0 - 0.85 * std::exp(-0.5 * std::pow((kd - notchH) / 1.6, 2.0));
                amp[static_cast<std::size_t>(k)] = std::max(0.0, (base * 0.55 + (f1 + f2) * base) * dip);
                ph[static_cast<std::size_t>(k)] = 0.35 * std::sin(kd * (0.4 + 1.2 * t));
            }
            amp[1] = std::max(amp[1], 0.9);
            break;
        }
        case 9: {
            // 9: Reese Phase — sweeping phase-cancelled dual-saw hollow -> full tearing swarm
            for (int k = 1; k <= kMaxHarmonics; ++k) {
                const double kd = static_cast<double>(k);
                const double saw = 1.0 / std::pow(kd, 0.82);
                const double cancel = std::abs(std::cos(hba::dsp::kPi * kd * (0.04 + 0.42 * t)));
                const double edge = 1.0 + 0.9 * t * std::exp(-0.5 * std::pow((kd - (6.0 + 20.0 * t)) / 4.0, 2.0));
                amp[static_cast<std::size_t>(k)] = saw * (0.18 + 0.82 * cancel) * edge;
                ph[static_cast<std::size_t>(k)] = 0.22 * kd * (1.0 - t) + 0.05 * kd * kd * t;
            }
            amp[1] = std::max(amp[1], 0.85);
            break;
        }
        case 10: {
            // 10: Sub Harmonics — pure club fundamental morphing into warm 2nd/3rd/5th/7th saturated weight
            amp[1] = 1.0;
            amp[2] = 0.12 + 0.58 * t;
            amp[3] = 0.05 + 0.45 * t * t;
            amp[4] = 0.24 * std::max(0.0, t - 0.2);
            amp[5] = 0.22 * std::max(0.0, t - 0.3);
            amp[6] = 0.14 * std::max(0.0, t - 0.45);
            amp[7] = 0.16 * std::max(0.0, t - 0.5);
            for (int k = 8; k <= 24; ++k)
                amp[static_cast<std::size_t>(k)] =
                    std::max(0.0, t - 0.65) * 0.45 / std::pow(static_cast<double>(k), 1.35);
            for (int k = 2; k <= 24; ++k)
                ph[static_cast<std::size_t>(k)] = 0.12 * static_cast<double>(k) * t;
            break;
        }
        case 11: {
            // 11: Riddim Metal — dense metallic robot comb clusters + hollow fundamental
            amp[1] = 0.95;
            for (int k = 2; k <= kMaxHarmonics; ++k) {
                const double kd = static_cast<double>(k);
                const double metallic = 0.5 + 0.5 * std::cos(kd * (1.35 + 2.4 * t));
                const double cluster = std::exp(-0.5 * std::pow((kd - (8.0 + 34.0 * t)) / 4.5, 2.0)) +
                                       0.8 * std::exp(-0.5 * std::pow((kd - (28.0 - 18.0 * t)) / 5.5, 2.0));
                amp[static_cast<std::size_t>(k)] =
                    (0.12 + 0.88 * metallic * metallic) * (0.25 + 1.5 * cluster) / std::pow(kd, 0.58);
                ph[static_cast<std::size_t>(k)] = twoPi * 0.37 * kd * kd * (0.4 + 0.6 * t);
            }
            break;
        }
        case 12: {
            // 12: Talkbox Vowel — sharp talkbox YOY / YEAH nasal resonant trajectory
            const double f1 = 2.5 + 5.5 * std::sin(hba::dsp::kPi * t);
            const double f2 = 7.0 + 21.0 * t;
            const double f3 = 26.0 - 8.0 * t;
            for (int k = 1; k <= kMaxHarmonics; ++k) {
                const double kd = static_cast<double>(k);
                const double p1 = 1.4 * std::exp(-0.5 * std::pow((kd - f1) / 1.15, 2.0));
                const double p2 = 1.25 * std::exp(-0.5 * std::pow((kd - f2) / 1.85, 2.0));
                const double p3 = 0.85 * std::exp(-0.5 * std::pow((kd - f3) / 2.6, 2.0));
                amp[static_cast<std::size_t>(k)] = (k == 1 ? 0.68 : 0.08 / kd) + p1 + p2 + p3;
                ph[static_cast<std::size_t>(k)] = (k % 2 == 0) ? 0.75 : -0.25;
            }
            break;
        }
        case 13: {
            // 13: TZFM Tear — sweeping high-index Bessel through-zero FM ratios (1:2 -> 1:5)
            const double beta = 0.4 + 7.2 * t;
            const int rA = 2;
            const int rB = 5;
            const double blend = std::clamp((t - 0.35) / 0.35, 0.0, 1.0);
            for (int n = -16; n <= 16; ++n) {
                const double j = besselJ(std::abs(n), beta);
                const double sign = (n < 0 && ((-n) % 2 == 1)) ? -1.0 : 1.0;
                const int fA = 1 + n * rA;
                const int fB = 1 + n * rB;
                if (std::abs(fA) >= 1 && std::abs(fA) <= kMaxHarmonics)
                    amp[static_cast<std::size_t>(std::abs(fA))] += (1.0 - blend) * std::abs(sign * j);
                if (std::abs(fB) >= 1 && std::abs(fB) <= kMaxHarmonics)
                    amp[static_cast<std::size_t>(std::abs(fB))] += blend * std::abs(sign * j);
            }
            amp[1] = std::max(amp[1], 0.45);
            break;
        }
        case 14: {
            // 14: Dirty Organ — UK bassline / Donk percussive drawbars morphing to square grit
            static constexpr std::array<int, 10> kOrgan{1, 2, 3, 4, 6, 8, 9, 12, 15, 16};
            for (std::size_t i = 0; i < kOrgan.size(); ++i) {
                const int h = kOrgan[i];
                const double w = (h == 1 || h == 2 || h == 3) ? 0.95 : (0.15 + 0.75 * t);
                amp[static_cast<std::size_t>(h)] = w / std::pow(static_cast<double>(h), 0.55);
            }
            for (int k = 1; k <= 48; k += 2)
                amp[static_cast<std::size_t>(k)] += 0.65 * t * t / static_cast<double>(k);
            break;
        }
        case 15:
        default: {
            // 15: Laser Comb — dispersive allpass-like phase sweep + sharp harmonic comb teeth
            for (int k = 1; k <= kMaxHarmonics; ++k) {
                const double kd = static_cast<double>(k);
                const double teeth = std::pow(0.5 + 0.5 * std::cos(kd * (0.35 + 1.65 * t) - t * 6.28), 2.0);
                amp[static_cast<std::size_t>(k)] = (0.15 + 0.85 * teeth) / std::pow(kd, 0.65);
                ph[static_cast<std::size_t>(k)] = twoPi * (0.18 * kd * kd * t + 0.04 * kd * std::log(kd + 1.0));
            }
            amp[1] = std::max(amp[1], 0.8);
            break;
        }
        }
    }

    void buildAll() {
        data_.assign(kBanks * kMips * kFrames * kStride, 0.0f);

        hba::dsp::RealFft<static_cast<int>(kSize)> fft;
        fft.prepare(static_cast<int>(kSize));

        std::array<double, kMaxHarmonics + 1> amp{};
        std::array<double, kMaxHarmonics + 1> ph{};
        std::array<float, kSize> re{};
        std::array<float, kSize> im{};

        for (std::size_t b = 0; b < kBanks; ++b) {
            for (std::size_t f = 0; f < kFrames; ++f) {
                const double t = static_cast<double>(f) / static_cast<double>(kFrames - 1u);
                harmonicProfile(b, t, amp, ph);

                for (std::size_t m = 0; m < kMips; ++m) {
                    const int maxH = std::max(1, kMaxHarmonics >> static_cast<int>(m));
                    re.fill(0.0f);
                    im.fill(0.0f);

                    // Pack Hermitian spectrum for exact real-valued sum(a_k * sin(2*pi*k*n/N + ph_k))
                    for (int k = 1; k <= maxH; ++k) {
                        const double a = amp[static_cast<std::size_t>(k)] * lanczosSigma(k, maxH);
                        if (a < 1.0e-7)
                            continue;
                        const double p = ph[static_cast<std::size_t>(k)];
                        const float rk = static_cast<float>(0.5 * a * std::sin(p));
                        const float ik = static_cast<float>(-0.5 * a * std::cos(p));
                        const auto ku = static_cast<std::size_t>(k);
                        re[ku] = rk;
                        im[ku] = ik;
                        re[kSize - ku] = rk;
                        im[kSize - ku] = -ik;
                    }

                    fft.transformComplex(re.data(), im.data(), true);

                    // Remove any residual DC and RMS-normalize to 0.55 across every frame & mip
                    double mean = 0.0;
                    for (std::size_t n = 0; n < kSize; ++n)
                        mean += static_cast<double>(re[n]);
                    mean /= static_cast<double>(kSize);

                    double sumSq = 0.0;
                    for (std::size_t n = 0; n < kSize; ++n) {
                        const double v = static_cast<double>(re[n]) - mean;
                        re[n] = static_cast<float>(v);
                        sumSq += v * v;
                    }
                    const double rms = std::sqrt(sumSq / static_cast<double>(kSize));
                    const double scale = rms > 1.0e-9 ? (0.55 / rms) : 0.0;

                    float* dst = framePtrMut(b, m, f);
                    // Layout: dst[0] = sample[kSize-1], dst[1..kSize] = sample[0..kSize-1],
                    //         dst[kSize+1] = sample[0], dst[kSize+2] = sample[1] for branchless 4-pt Hermite.
                    for (std::size_t n = 0; n < kSize; ++n)
                        dst[n + 1u] = static_cast<float>(std::clamp(static_cast<double>(re[n]) * scale, -1.6, 1.6));
                    dst[0] = dst[kSize];
                    dst[kSize + 1u] = dst[1];
                    dst[kSize + 2u] = dst[2];
                }
            }
        }
    }

    std::vector<float> data_;
};

// Single immutable process-wide bank built once via Radix-2 IFFT (< 2 ms per subsequent instance!).
inline const WavetableBank& sharedWavetableBank() {
    static const WavetableBank bank;
    return bank;
}

// Per-instance resynthesized User WAV wavetable (Bank #16):
// Slices any user-dropped audio file into 32 frames x 8 bandlimited mipmaps x 512 samples
// via forward+inverse Radix-2 FFT with Lanczos sigma anti-Gibbs weighting and 4-pt Hermite wrap.
struct UserWavetable {
    static constexpr std::size_t kFrames = WavetableBank::kFrames;
    static constexpr std::size_t kMips = WavetableBank::kMips;
    static constexpr std::size_t kSize = WavetableBank::kSize;
    static constexpr std::size_t kStride = WavetableBank::kStride;
    static constexpr int kMaxHarmonics = WavetableBank::kMaxHarmonics;

    bool valid = false;
    std::array<float, kMips * kFrames * kStride> data{};

    void clear() noexcept { valid = false; }

    // `cycles`: `mono` is a whole cycle a frame, so each closes on itself and is taken untapered.
    void buildFromPcm(const float* mono, std::size_t count, bool cycles) {
        if (mono == nullptr || count < 16u) {
            valid = false;
            return;
        }
        const bool whole = cycles && count == kFrames * kSize;
        hba::dsp::RealFft<kSize> fft;
        std::array<float, kSize> srcRe{};
        std::array<float, kSize> srcIm{};
        std::array<float, kSize> re{};
        std::array<float, kSize> im{};

        for (std::size_t f = 0; f < kFrames; ++f) {
            srcRe.fill(0.0f);
            srcIm.fill(0.0f);
            // If file is shorter than 32*512, interpolate evenly across available frames/cycles
            const double startF = (count > kSize) ? (static_cast<double>(f) / static_cast<double>(kFrames - 1u)) *
                                                        static_cast<double>(count - kSize)
                                                  : 0.0;
            const auto startIdx = whole ? f * kSize : static_cast<std::size_t>(std::max(0.0, startF));
            for (std::size_t n = 0; n < kSize; ++n) {
                double s = 0.0;
                if (count >= kSize) {
                    s = static_cast<double>(mono[std::min(startIdx + n, count - 1u)]);
                } else {
                    const double pos =
                        (static_cast<double>(n) / static_cast<double>(kSize)) * static_cast<double>(count);
                    const auto i0 = static_cast<std::size_t>(pos) % count;
                    const std::size_t i1 = (i0 + 1u) % count;
                    const double fr = pos - std::floor(pos);
                    s = static_cast<double>(mono[i0]) + fr * static_cast<double>(mono[i1] - mono[i0]);
                }
                // Gentle edge taper ensures periodic loop continuity without frame-edge clicks
                const double edge =
                    0.5 - 0.5 * std::cos(hba::dsp::kTwoPi * static_cast<double>(n) / static_cast<double>(kSize));
                const double win = whole ? 1.0 : 0.25 + 0.75 * std::sqrt(edge);
                srcRe[n] = static_cast<float>(s * win);
            }

            // Forward FFT of frame
            fft.transformComplex(srcRe.data(), srcIm.data(), false);
            srcRe[0] = 0.0f;
            srcIm[0] = 0.0f;

            for (std::size_t m = 0; m < kMips; ++m) {
                const int maxH = std::max(1, kMaxHarmonics >> m);
                re.fill(0.0f);
                im.fill(0.0f);
                for (int k = 1; k <= maxH; ++k) {
                    const double x = hba::dsp::kPi * static_cast<double>(k) / static_cast<double>(maxH + 1);
                    const float sigma = (maxH <= 2 || k <= 1) ? 1.0f : static_cast<float>(std::sin(x) / x);
                    const auto ku = static_cast<std::size_t>(k);
                    re[ku] = srcRe[ku] * sigma;
                    im[ku] = srcIm[ku] * sigma;
                    re[kSize - ku] = srcRe[kSize - ku] * sigma;
                    im[kSize - ku] = srcIm[kSize - ku] * sigma;
                }
                fft.transformComplex(re.data(), im.data(), true);

                double mean = 0.0;
                for (std::size_t n = 0; n < kSize; ++n)
                    mean += static_cast<double>(re[n]);
                mean /= static_cast<double>(kSize);

                double sumSq = 0.0;
                for (std::size_t n = 0; n < kSize; ++n) {
                    const double v = static_cast<double>(re[n]) - mean;
                    re[n] = static_cast<float>(v);
                    sumSq += v * v;
                }
                const double rms = std::sqrt(sumSq / static_cast<double>(kSize));
                const double scale = rms > 1.0e-9 ? (0.55 / rms) : 0.0;

                float* dst = data.data() + ((m * kFrames + f) * kStride);
                for (std::size_t n = 0; n < kSize; ++n)
                    dst[n + 1u] = static_cast<float>(std::clamp(static_cast<double>(re[n]) * scale, -1.6, 1.6));
                dst[0] = dst[kSize];
                dst[kSize + 1u] = dst[1];
                dst[kSize + 2u] = dst[2];
            }
        }
        valid = true;
    }

    double sample(double phase, double morph01, double phaseInc) const noexcept HBA_NONBLOCKING {
        double p = phase - std::floor(phase);
        if (!std::isfinite(p) || p < 0.0 || p >= 1.0)
            p = 0.0;
        const double pos = p * static_cast<double>(kSize);
        const std::size_t i0 = std::min(static_cast<std::size_t>(pos), kSize - 1u);
        const double t = pos - static_cast<double>(i0);

        const double mClamped = std::clamp(morph01, 0.0, 1.0) * static_cast<double>(kFrames - 1u);
        const auto f0 = static_cast<std::size_t>(mClamped);
        const std::size_t f1 = std::min(f0 + 1u, kFrames - 1u);
        const double ff = mClamped - static_cast<double>(f0);

        const double safeDt = std::max(std::abs(phaseInc), 1.0e-6);
        const double maxSafeH = 0.46 / safeDt;
        double mipF = 0.0;
        if (maxSafeH < static_cast<double>(kMaxHarmonics))
            mipF = std::log2(static_cast<double>(kMaxHarmonics) / std::max(maxSafeH, 1.0));
        mipF = std::clamp(mipF, 0.0, static_cast<double>(kMips - 1u));
        const auto m0 = static_cast<std::size_t>(mipF);
        const std::size_t m1 = std::min(m0 + 1u, kMips - 1u);
        const double mf = mipF - static_cast<double>(m0);

        const auto readHermite = [&](std::size_t mip, std::size_t frame) noexcept HBA_NONBLOCKING {
            const float* tbl = data.data() + ((mip * kFrames + frame) * kStride);
            const double ym1 = static_cast<double>(tbl[i0]);
            const double y0 = static_cast<double>(tbl[i0 + 1u]);
            const double y1 = static_cast<double>(tbl[i0 + 2u]);
            const double y2 = static_cast<double>(tbl[i0 + 3u]);
            const double c0 = y0;
            const double c1 = 0.5 * (y1 - ym1);
            const double c2 = ym1 - 2.5 * y0 + 2.0 * y1 - 0.5 * y2;
            const double c3 = 0.5 * (y2 - ym1) + 1.5 * (y0 - y1);
            return ((c3 * t + c2) * t + c1) * t + c0;
        };

        const double s00 = readHermite(m0, f0);
        const double s01 = readHermite(m0, f1);
        const double s0 = s00 + ff * (s01 - s00);
        if (m0 == m1 || mf < 1.0e-4)
            return s0;
        const double s10 = readHermite(m1, f0);
        const double s11 = readHermite(m1, f1);
        const double s1 = s10 + ff * (s11 - s10);
        return s0 + mf * (s1 - s0);
    }
};

} // namespace vl::detail
