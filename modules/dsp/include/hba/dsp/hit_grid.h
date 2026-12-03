// SPDX-License-Identifier: GPL-3.0-or-later
// A one-shot (a drum hit, a kick) measured as frequency over time, the way the studio's hit pictures draw it:
// each cell's power on a grid of square-root-spaced time columns (fine at the attack, coarse in the tail) and
// log-spaced frequency rows from 30 Hz to 20 kHz. Products render their hit (and each layer of it, solo) and
// measure it here; the kit paints it (hba/kit/hit.h). Offline: it allocates, and must never run on the audio
// thread. A 2 s hit at 48 kHz measures in a few tens of milliseconds.
//
// How: a multi-band, multi-rate short-time FFT with frequency reassignment (each bin's instantaneous frequency
// from a Hann frame and its derivative frame). Below 300 Hz at 1/8 the rate (frames up to 170 ms), 300 Hz..3 kHz
// at 1/2 (up to 43 ms), above 3 kHz at the full rate (up to 10.7 ms), no frame longer than 1.5 x the time since
// the hit. A bin whose instantaneous frequency agrees with its neighbours' (a partial: a falling pitch, a mode)
// lands at that frequency as a line, however wide the bins are; one that scatters (noise, a transient) is spread
// over its frame's main lobe, so the picture never claims a resolution the frame doesn't have. Left and right
// are measured and their powers averaged. Strike Body's truth tests (products/strike-body/tests/engine/
// AnatomyTests.cpp) hold it to sines, white noise and the layers' own energy.
#pragma once

#include "hba/dsp/biquad.h"
#include "hba/dsp/stft.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace hba::dsp::hit {

inline constexpr int kColumns = 128; // across time: square-root spaced from 0 to the hit's length
inline constexpr int kRows = 96;     // up frequency: logarithmic from kLowHz to kHighHz
inline constexpr float kLowHz = 30.0f;
inline constexpr float kHighHz = 20000.0f;
inline constexpr float kFloorDb = -90.0f;

// One layer's cells, column-major: cell (column, row) at column * kRows + row.
using Cells = std::array<float, static_cast<std::size_t>(kColumns* kRows)>;

// Where a column sits along the hit, 0..1 (its time is seconds * u^2), and a row's centre frequency.
constexpr float columnU(int column) { return (static_cast<float>(column) + 0.5f) / static_cast<float>(kColumns); }
inline float rowHz(int row) {
    return kLowHz * std::pow(kHighHz / kLowHz, (static_cast<float>(row) + 0.5f) / static_cast<float>(kRows));
}

namespace detail {

// The three bands: their rows, the rate each is measured at (about this many Hz), and its longest frame.
struct Band {
    double lowHz;
    double highHz;
    double rateHz; // 0: the full rate
    double maxWindowSeconds;
};
inline constexpr std::array<Band, 3> kBands{{
    {0.0, 300.0, 6000.0, 0.1707},
    {300.0, 3000.0, 24000.0, 0.0427},
    {3000.0, 1.0e9, 0.0, 0.0107},
}};
inline constexpr int kMinWindow = 32;
inline constexpr int kMaxFft = 2048;
inline constexpr double kStrongestBelowHz = 4000.0;

inline int rowOf(double hz) {
    if (!(hz > 0.0))
        return -1;
    const double x = std::log(hz / static_cast<double>(kLowHz)) /
                     std::log(static_cast<double>(kHighHz) / static_cast<double>(kLowHz));
    return static_cast<int>(std::floor(x * kRows));
}

inline int nextPow2(int n) {
    int m = 64;
    while (m < n)
        m <<= 1;
    return m;
}

// Low-passes (8th-order Butterworth at `cutoffHz`) and keeps every `factor`-th sample.
inline std::vector<float> decimate(const std::vector<float>& x, int factor, double sampleRate, double cutoffHz) {
    if (factor <= 1)
        return x;
    static constexpr std::array<double, 4> kQ{0.50979558, 0.60134489, 0.89997622, 2.56291545};
    std::array<hba::dsp::BiquadCoefs, 4> c{};
    std::array<hba::dsp::BiquadState, 4> s{};
    for (std::size_t i = 0; i < c.size(); ++i)
        c[i] = hba::dsp::BiquadCoefs::lowpass(cutoffHz, kQ[i], sampleRate);
    std::vector<float> out;
    out.reserve(x.size() / static_cast<std::size_t>(factor) + 1);
    for (std::size_t n = 0; n < x.size(); ++n) {
        double y = static_cast<double>(x[n]);
        for (std::size_t i = 0; i < c.size(); ++i)
            y = s[i].process(c[i], y);
        if (n % static_cast<std::size_t>(factor) == 0)
            out.push_back(static_cast<float>(y));
    }
    return out;
}

} // namespace detail

inline void measure(const std::vector<float>& left, const std::vector<float>& right, double sampleRate, double seconds,
                    Cells& power, std::array<float, kColumns>* strongestHz) {
    power.fill(0.0f);
    std::vector<double> acc(static_cast<std::size_t>(kColumns * kRows)), accHz(acc.size()); // off the stack
    hba::dsp::RealFft<detail::kMaxFft> fft;
    std::vector<float> h(detail::kMaxFft), d(detail::kMaxFft), reH(detail::kMaxFft / 2 + 1),
        imH(detail::kMaxFft / 2 + 1), reD(detail::kMaxFft / 2 + 1), imD(detail::kMaxFft / 2 + 1), sRe(detail::kMaxFft),
        sIm(detail::kMaxFft), w(detail::kMaxFft), dw(detail::kMaxFft);
    std::vector<double> ifHz(detail::kMaxFft / 2 + 1);
    // The rows' edges (Hz).
    std::array<double, kRows + 1> rowEdge{};
    for (int r = 0; r <= kRows; ++r)
        rowEdge[static_cast<std::size_t>(r)] =
            static_cast<double>(kLowHz) *
            std::pow(static_cast<double>(kHighHz) / static_cast<double>(kLowHz), static_cast<double>(r) / kRows);

    for (const auto& band : detail::kBands) {
        const int factor = band.rateHz > 0.0 ? std::max(1, static_cast<int>(std::lround(sampleRate / band.rateHz))) : 1;
        const double rate = sampleRate / factor;
        const double cutoff = std::min(0.45 * rate, band.highHz * 4.0);
        const std::array<std::vector<float>, 2> channels{detail::decimate(left, factor, sampleRate, cutoff),
                                                         detail::decimate(right, factor, sampleRate, cutoff)};
        int rowsFrom = 0, rowsTo = 0; // [from, to): the rows whose centres are in the band
        for (int r = 0; r < kRows; ++r) {
            const double hz = static_cast<double>(rowHz(r));
            if (hz < band.lowHz)
                rowsFrom = r + 1;
            if (hz < band.highHz)
                rowsTo = r + 1;
        }
        const int maxWindow =
            std::min(detail::kMaxFft, std::max(detail::kMinWindow, static_cast<int>(band.maxWindowSeconds * rate)));

        for (int c = 0; c < kColumns; ++c) {
            const double t = seconds * static_cast<double>(columnU(c)) * static_cast<double>(columnU(c));
            // At most 1.5 x the time since the hit: the frame starts a quarter of that time after the hit, so the
            // onset never sits on a window's edge (where its weight would jump from column to column).
            int length = std::clamp(static_cast<int>(std::lround(1.5 * t * rate)), detail::kMinWindow, maxWindow);
            length &= ~1;
            const int size = detail::nextPow2(length);
            fft.prepare(size);
            double windowSquares = 0.0;
            for (int n = 0; n < length; ++n) {
                const double phase = hba::dsp::kPi * (static_cast<double>(n) + 0.5) / static_cast<double>(length);
                w[static_cast<std::size_t>(n)] = static_cast<float>(std::sin(phase) * std::sin(phase));
                dw[static_cast<std::size_t>(n)] =
                    static_cast<float>(hba::dsp::kPi / static_cast<double>(length) * std::sin(2.0 * phase));
                windowSquares += static_cast<double>(w[static_cast<std::size_t>(n)]) * w[static_cast<std::size_t>(n)];
            }
            const long start = std::lround(t * rate) - length / 2;
            const double norm =
                2.0 / (static_cast<double>(size) * windowSquares) / static_cast<double>(channels.size());
            for (const auto& x : channels) {
                std::fill(h.begin(), h.begin() + size, 0.0f);
                std::fill(d.begin(), d.begin() + size, 0.0f);
                for (int n = 0; n < length; ++n) {
                    const long i = start + n;
                    if (i < 0 || i >= static_cast<long>(x.size()))
                        continue;
                    const float v = x[static_cast<std::size_t>(i)];
                    h[static_cast<std::size_t>(n)] = v * w[static_cast<std::size_t>(n)];
                    d[static_cast<std::size_t>(n)] = v * dw[static_cast<std::size_t>(n)];
                }
                fft.forwardStereo(h.data(), d.data(), reH.data(), imH.data(), reD.data(), imD.data(), sRe.data(),
                                  sIm.data());
                // Each bin's instantaneous frequency: omega - Im(X_dw conj(X_w)) / |X_w|^2.
                const int bins = size / 2;
                for (int k = 1; k < bins; ++k) {
                    const auto ki = static_cast<std::size_t>(k);
                    const double xr = reH[ki], xi = imH[ki];
                    const double mag2 = xr * xr + xi * xi;
                    if (mag2 < 1.0e-24) {
                        ifHz[ki] = -1.0;
                        continue;
                    }
                    const double cross = static_cast<double>(imD[ki]) * xr - static_cast<double>(reD[ki]) * xi;
                    ifHz[ki] = (hba::dsp::kTwoPi * k / size - cross / mag2) * rate / hba::dsp::kTwoPi;
                }
                // Where each bin's power goes. A partial: every bin of its lobe agrees on its instantaneous
                // frequency, so its power lands there, a line however wide the bins. Noise or a transient: the bins
                // disagree (an impulse's bins each read their own centre), so its power is spread over what the
                // frame can resolve, its main lobe (6 dB wide over two of the frame's own bins), around the bin's
                // centre: rows narrower than that share it evenly instead of catching a few reassigned bins and
                // leaving holes between them. In between, both blend. The spread below 0 Hz folds back (a real
                // signal's negative frequencies), and DC counts once, so white noise reads flat down to the lowest
                // row.
                const double binHz = rate / size;
                const double lobeHz = 2.0 * rate / static_cast<double>(length);
                for (int k = 0; k < bins; ++k) {
                    const auto ki = static_cast<std::size_t>(k);
                    const double xr = reH[ki], xi = imH[ki];
                    const double p = (xr * xr + xi * xi) * norm * (k == 0 ? 0.5 : 1.0);
                    if (!(p > 0.0))
                        continue;
                    double centre = static_cast<double>(k) * binHz, width = lobeHz;
                    if (k >= 1 && ifHz[ki] > 0.0) {
                        // How far it disagrees with its neighbours (two each side), per bin apart.
                        double disagree = 0.0;
                        for (const int j : {k - 2, k - 1, k + 1, k + 2}) {
                            const bool known = j >= 1 && j < bins && ifHz[static_cast<std::size_t>(j)] > 0.0;
                            disagree =
                                std::max(disagree, known ? std::abs(ifHz[ki] - ifHz[static_cast<std::size_t>(j)]) /
                                                               std::abs(static_cast<double>(j - k))
                                                         : binHz);
                        }
                        // Within a quarter of a bin: a partial; from half a bin: noise or a transient.
                        const double partial = std::clamp((0.5 - disagree / binHz) / 0.25, 0.0, 1.0);
                        centre = partial * ifHz[ki] + (1.0 - partial) * centre;
                        width = partial * std::min(disagree, binHz) + (1.0 - partial) * lobeHz;
                    }
                    const double lo = centre - 0.5 * width, hi = centre + 0.5 * width;
                    // [from, to) Hz takes `weight` of the bin's power, spread evenly over it (a point if empty).
                    const auto deposit = [&](double from, double to, double weight) {
                        const int r0 = std::max(rowsFrom, detail::rowOf(std::max(from, 1.0e-9)));
                        const int r1 = std::min(rowsTo - 1, detail::rowOf(to));
                        for (int r = std::max(r0, 0); r <= r1; ++r) {
                            const double share = to > from ? (std::min(to, rowEdge[static_cast<std::size_t>(r + 1)]) -
                                                              std::max(from, rowEdge[static_cast<std::size_t>(r)])) /
                                                                 (to - from)
                                                           : 1.0;
                            if (share <= 0.0)
                                continue;
                            const auto cell = static_cast<std::size_t>(c * kRows + r);
                            acc[cell] += p * weight * share;
                            accHz[cell] += p * weight * share * centre;
                        }
                    };
                    if (lo < 0.0) {
                        const double below = -lo / (hi - lo);
                        deposit(0.0, -lo, below);
                        deposit(0.0, hi, 1.0 - below);
                    } else {
                        deposit(lo, hi, 1.0);
                    }
                }
            }
        }
    }
    for (std::size_t i = 0; i < acc.size(); ++i)
        power[i] = static_cast<float>(acc[i]);

    if (strongestHz == nullptr)
        return;
    const int topRow = std::min(kRows, detail::rowOf(detail::kStrongestBelowHz) + 1);
    for (int c = 0; c < kColumns; ++c) {
        int best = -1;
        double bestPower = 0.0;
        for (int r = 0; r < topRow; ++r)
            if (acc[static_cast<std::size_t>(c * kRows + r)] > bestPower) {
                bestPower = acc[static_cast<std::size_t>(c * kRows + r)];
                best = r;
            }
        double num = 0.0, den = 0.0;
        for (int r = std::max(0, best - 1); best >= 0 && r <= std::min(kRows - 1, best + 1); ++r) {
            num += accHz[static_cast<std::size_t>(c * kRows + r)];
            den += acc[static_cast<std::size_t>(c * kRows + r)];
        }
        (*strongestHz)[static_cast<std::size_t>(c)] = den > 0.0 ? static_cast<float>(num / den) : 0.0f;
    }
}

// Each cell's power in dB re `loudest` (a ratio, so the loudest cell reads exactly 0 dB), floored at kFloorDb.
inline void toDb(const Cells& power, double loudest, Cells& db) {
    loudest = std::max(1.0e-30, loudest);
    for (std::size_t i = 0; i < power.size(); ++i) {
        const double v = 10.0 * std::log10(std::max(1.0e-30, static_cast<double>(power[i]) / loudest));
        db[i] = static_cast<float>(std::max(static_cast<double>(kFloorDb), v));
    }
}

} // namespace hba::dsp::hit
