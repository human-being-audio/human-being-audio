// SPDX-License-Identifier: GPL-3.0-or-later
// Measuring DSP the way a test bench does, so a test can hold a picture to the sound: a curve an editor
// draws (a filter's response, a crossover, an all-pass's phase) must be what the engine plays, within a
// stated tolerance. Drive the process with a sine, let it settle, and read its steady-state response at
// that frequency from Hann-windowed single-bin DFTs of input and output over whole cycles; the window
// keeps the negative-frequency image out of the bin, so the ratio is good to about 1e-5.
//
// For tests and offline tools: it runs the process for (settle + measure) samples per call.
#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

namespace hba::dsp::probe {

inline constexpr double kPi = 3.14159265358979323846;

// The complex response (gain and phase) of `process` at `hz`. `process` takes one sample and returns
// one; it must be linear and time-invariant while measured (a filter, a delay, a crossover band).
// Settles for at least `settleSeconds` and 40 periods, then measures `cycles` whole periods.
template <class Process>
std::complex<double> responseAt(Process&& process, double hz, double sampleRate, double settleSeconds = 0.25,
                                int cycles = 64) {
    const double w = 2.0 * kPi * hz / sampleRate;
    const double period = sampleRate / hz;
    const auto settle = static_cast<long>(std::ceil(std::max(settleSeconds * sampleRate, 40.0 * period)));
    const auto n = static_cast<long>(std::lround(static_cast<double>(std::max(cycles, 4)) * period));
    for (long i = 0; i < settle; ++i)
        (void)process(std::sin(w * static_cast<double>(i)));
    std::complex<double> in{}, out{};
    for (long i = 0; i < n; ++i) {
        const double t = static_cast<double>(settle + i);
        const double x = std::sin(w * t);
        const double y = static_cast<double>(process(x));
        const double hann = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(n));
        const std::complex<double> bin = std::polar(hann, -w * t);
        in += x * bin;
        out += y * bin;
    }
    return std::abs(in) > 0.0 ? out / in : std::complex<double>{};
}

inline double toDb(double gain) { return 20.0 * std::log10(std::max(gain, 1.0e-12)); }

// The gain in dB of `process` at `hz` (see responseAt).
template <class Process> double gainDbAt(Process&& process, double hz, double sampleRate) {
    return toDb(std::abs(responseAt(process, hz, sampleRate)));
}

// The phase in degrees (-180..180) of `process` at `hz` (see responseAt).
template <class Process> double phaseDegAt(Process&& process, double hz, double sampleRate) {
    return std::arg(responseAt(process, hz, sampleRate)) * 180.0 / kPi;
}

// A record's spectrum at `hz`: its discrete-time Fourier transform there. Of an impulse response that has died
// away inside the record this is the frequency response itself, so one short run measures a filter at as many
// frequencies as wanted (a sine per frequency, responseAt, is the bench's other way and the slower one).
template <class Sample>
std::complex<double> spectrumAt(const Sample* samples, std::size_t count, double hz, double sampleRate) {
    const std::complex<double> step = std::polar(1.0, -2.0 * kPi * hz / sampleRate);
    std::complex<double> phasor{1.0, 0.0}, sum{};
    for (std::size_t i = 0; i < count; ++i) {
        sum += static_cast<double>(samples[i]) * phasor;
        phasor *= step;
    }
    return sum;
}

// How much of a steady tone's power lies off the harmonics of `f0`, in dB against the power on them: the aliases a
// saturating stage folds back below Nyquist (and any noise). The record's first power-of-two samples are windowed
// (4-term Blackman-Harris, sidelobes 92 dB down) and transformed; the bins within `halfWidth` of each harmonic count
// as harmonic, and only the band from 20 Hz to `topHz` counts at all: above 20 kHz lies the decimators' own
// transition band, which every oversampling factor leaves the same. Lower is cleaner. Pick an `f0` the sample rate
// is not a small multiple of, so the folded partials fall between the harmonics. NaN, which fails any comparison,
// for a record too short to measure or one with nothing on the harmonics: a silent take is not a clean one.
template <class Sample>
double inharmonicDb(const Sample* samples, std::size_t count, double f0, double sampleRate, int halfWidth = 8,
                    double topHz = 20000.0) {
    std::size_t n = 1;
    while (n * 2 <= count)
        n *= 2;
    if (n < 1024 || f0 <= 0.0)
        return std::numeric_limits<double>::quiet_NaN();
    std::vector<std::complex<double>> x(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = 2.0 * kPi * static_cast<double>(i) / static_cast<double>(n);
        const double w = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2.0 * t) - 0.01168 * std::cos(3.0 * t);
        x[i] = static_cast<double>(samples[i]) * w;
    }
    for (std::size_t i = 1, j = 0; i < n; ++i) { // bit reversal
        std::size_t bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(x[i], x[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> step = std::polar(1.0, -2.0 * kPi / static_cast<double>(len));
        for (std::size_t start = 0; start < n; start += len) {
            std::complex<double> w{1.0, 0.0};
            for (std::size_t k = 0; k < len / 2; ++k) {
                const auto a = x[start + k], b = x[start + k + len / 2] * w;
                x[start + k] = a + b;
                x[start + k + len / 2] = a - b;
                w *= step;
            }
        }
    }
    const double binHz = sampleRate / static_cast<double>(n);
    std::vector<bool> harmonic(n / 2 + 1, false);
    for (double h = f0; h < 0.5 * sampleRate; h += f0) {
        const auto centre = static_cast<long>(std::lround(h / binHz));
        for (long b = centre - halfWidth; b <= centre + halfWidth; ++b)
            if (b >= 0 && b <= static_cast<long>(n / 2))
                harmonic[static_cast<std::size_t>(b)] = true;
    }
    double on = 0.0, off = 0.0;
    const auto top = std::min(n / 2, static_cast<std::size_t>(std::max(0.0, std::floor(topHz / binHz))));
    for (std::size_t b = static_cast<std::size_t>(std::ceil(20.0 / binHz)); b <= top; ++b)
        (harmonic[b] ? on : off) += std::norm(x[b]);
    // About a tone at -150 dBFS: one at -120 dBFS sums to a thousand times this.
    if (!(on > 1.0e-12 * static_cast<double>(n)))
        return std::numeric_limits<double>::quiet_NaN();
    return 10.0 * std::log10(std::max(off, 1.0e-30) / on);
}

// Where an analogue prototype must be read so it equals a bilinear (TPT) filter exactly: the digital
// filter at `hz` is the prototype at this ratio to its cutoff (both pre-warped by tan). A picture that
// draws prototype(bilinearRatio(...)) draws what the filter plays, Nyquist included.
inline double bilinearRatio(double hz, double cutoff, double sampleRate) {
    const double nyquistGuard = 0.4999999 * sampleRate;
    return std::tan(kPi * std::min(hz, nyquistGuard) / sampleRate) / std::tan(kPi * cutoff / sampleRate);
}

} // namespace hba::dsp::probe
