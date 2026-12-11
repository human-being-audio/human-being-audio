// SPDX-License-Identifier: GPL-3.0-or-later
// Measuring DSP the way a test bench does, so a test can hold a picture to the sound: a curve an editor
// draws (a filter's response, a crossover, an all-pass's phase) must be what the engine plays, within a
// stated tolerance. Drive the process with a sine, let it settle, and read its steady-state response at
// that frequency from Hann-windowed single-bin DFTs of input and output over whole cycles; the window
// keeps the negative-frequency image out of the bin, so the ratio is good to about 1e-5. Or play it one sample
// at 1 and read its response at every frequency from that one record (impulseResponse), where the process is
// linear from rest.
//
// For tests and offline tools: a sine runs the process for (settle + measure) samples per call, an impulse until
// it has died away.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/stft.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <memory>
#include <type_traits>
#include <vector>

namespace hba::dsp::probe {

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

// What a process plays of one sample at 1, until it has died away. Of a linear, time-invariant process the record's
// spectrum at a frequency is its response there, so one run measures every frequency a setting is checked at, where
// responseAt settles and measures once for each. A process that starts with something of its own (a noise seed, a
// bias its DC blocker has yet to take out) is measured as the difference of two of it, one fed the impulse and one
// its opposite or silence.
struct Impulse {
    std::vector<double> samples;
    double sampleRate = 0.0;
    // False when the process was still ringing at the limit: the record is cut short and its spectrum is not the
    // response. Require it, with a message that says to raise the limit or to measure that setting with sines.
    bool diedAway = false;

    double seconds() const { return static_cast<double>(samples.size()) / sampleRate; }
    std::complex<double> responseAt(double hz) const {
        return spectrumAt(samples.data(), samples.size(), hz, sampleRate);
    }
    double gainDbAt(double hz) const { return toDb(std::abs(responseAt(hz))); }
};

// The impulse responses of a process with several outputs (a stereo stage's two sides), from one run: `process`
// takes one sample and returns its outputs as a std::array, and is played for at most `limitSeconds`. Died away
// is every output 50 ms in a row under 1e-14 of the loudest peak: a comb at 20 Hz is silent that long between two
// echoes, so a process that delays by more than 50 ms is cut short.
template <class Process> auto impulseResponses(Process&& process, double sampleRate, double limitSeconds) {
    using Outputs = std::decay_t<std::invoke_result_t<Process&, double>>;
    std::array<Impulse, std::tuple_size<Outputs>::value> out;
    const auto quietFor = static_cast<std::size_t>(0.05 * sampleRate);
    const auto most = static_cast<std::size_t>(limitSeconds * sampleRate);
    double peak = 0.0;
    std::size_t quiet = 0;
    for (std::size_t played = 0; played < most && quiet < quietFor; ++played) {
        const Outputs y = process(played == 0 ? 1.0 : 0.0);
        double loudest = 0.0;
        for (std::size_t i = 0; i < out.size(); ++i) {
            out[i].samples.push_back(static_cast<double>(y[i]));
            loudest = std::max(loudest, std::abs(out[i].samples.back()));
        }
        peak = std::max(peak, loudest);
        quiet = loudest > 1.0e-14 * peak ? 0 : quiet + 1;
    }
    for (auto& impulse : out) {
        impulse.sampleRate = sampleRate;
        impulse.diedAway = quiet >= quietFor;
    }
    return out;
}

// The impulse response of `process` as responseAt takes it (see impulseResponses).
template <class Process> Impulse impulseResponse(Process&& process, double sampleRate, double limitSeconds) {
    return impulseResponses([&](double x) { return std::array<double, 1>{static_cast<double>(process(x))}; },
                            sampleRate, limitSeconds)[0];
}

// How much of a steady tone's power lies off the harmonics of `f0`, in dB against the power on them: the aliases a
// saturating stage folds back below Nyquist (and any noise). The record's first power-of-two samples, at most 65536,
// are windowed (4-term Blackman-Harris, sidelobes 92 dB down) and transformed; the bins within `halfWidth` of each
// harmonic count as harmonic, and only the band from 20 Hz to `topHz` counts at all: above 20 kHz lies the
// decimators' own transition band, which every oversampling factor leaves the same. Lower is cleaner. Pick an `f0`
// the sample rate is not a small multiple of, so the folded partials fall between the harmonics. NaN, which fails any
// comparison, for a record too short to measure or one with nothing on the harmonics: a silent take is not a clean
// one.
template <class Sample>
double inharmonicDb(const Sample* samples, std::size_t count, double f0, double sampleRate, int halfWidth = 8,
                    double topHz = 20000.0) {
    using Fft = RealFft<65536>;
    std::size_t n = 1;
    while (n * 2 <= std::min(count, static_cast<std::size_t>(Fft::kMaxSize)))
        n *= 2;
    if (n < 1024 || f0 <= 0.0)
        return std::numeric_limits<double>::quiet_NaN();
    const auto fft = std::make_unique<Fft>();
    fft->prepare(static_cast<int>(n));
    std::vector<float> re(n), im(n, 0.0f);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = 2.0 * kPi * static_cast<double>(i) / static_cast<double>(n);
        const double w = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2.0 * t) - 0.01168 * std::cos(3.0 * t);
        re[i] = static_cast<float>(static_cast<double>(samples[i]) * w);
    }
    fft->transformComplex(re.data(), im.data(), false);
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
    for (std::size_t b = static_cast<std::size_t>(std::ceil(20.0 / binHz)); b <= top; ++b) {
        const double power = static_cast<double>(re[b]) * re[b] + static_cast<double>(im[b]) * im[b];
        (harmonic[b] ? on : off) += power;
    }
    // About a tone at -150 dBFS: one at -120 dBFS sums to a thousand times this.
    if (!(on > 1.0e-12 * static_cast<double>(n)))
        return std::numeric_limits<double>::quiet_NaN();
    return 10.0 * std::log10(std::max(off, 1.0e-30) / on);
}

} // namespace hba::dsp::probe
