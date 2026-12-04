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

// Where an analogue prototype must be read so it equals a bilinear (TPT) filter exactly: the digital
// filter at `hz` is the prototype at this ratio to its cutoff (both pre-warped by tan). A picture that
// draws prototype(bilinearRatio(...)) draws what the filter plays, Nyquist included.
inline double bilinearRatio(double hz, double cutoff, double sampleRate) {
    const double nyquistGuard = 0.4999999 * sampleRate;
    return std::tan(kPi * std::min(hz, nyquistGuard) / sampleRate) / std::tan(kPi * cutoff / sampleRate);
}

} // namespace hba::dsp::probe
