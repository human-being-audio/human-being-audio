// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The vault, made from nothing but arithmetic: twelve 64-frame scan tables built as harmonic spectra (one inverse
// FFT per frame and mip), and twelve sampler sources synthesised at 32 kHz. Everything is seeded, so every build of
// Kymogram plays the same vault, bit for bit. Also the analysis that turns a loaded file into a source.
#include "vn/sample.h"

#include <hba/dsp/control.h>
#include <hba/dsp/partial_model.h>
#include <hba/dsp/sample_reader.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <functional>
#include <future>
#include <numeric>

namespace vn {

using hba::dsp::kPi;
using hba::dsp::kTwoPi;

namespace {

constexpr double kVaultRate = 32000.0;

// ---------------------------------------------------------------------------------------------------------------
// Offline helpers

class Rng {
  public:
    explicit Rng(std::uint32_t seed) : s_(seed ? seed : 0x9E3779B9u) {}
    std::uint32_t next() {
        s_ ^= s_ << 13;
        s_ ^= s_ >> 17;
        s_ ^= s_ << 5;
        return s_;
    }
    double uni() { return static_cast<double>(next()) / 4294967296.0; } // 0..1
    double bi() { return 2.0 * uni() - 1.0; }                           // -1..1

  private:
    std::uint32_t s_;
};

void fft(std::vector<std::complex<double>>& a, bool inverse) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double ang = (inverse ? 2.0 : -2.0) * kPi / static_cast<double>(len);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k];
                const auto v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    if (inverse) {
        for (auto& x : a)
            x /= static_cast<double>(n);
    }
}

// A real signal of length n from harmonic amplitudes and phases (harmonic h at index h; sine phase).
std::vector<float> synthHarmonics(const std::vector<double>& amp, const std::vector<double>& phase, int n,
                                  double gain) {
    std::vector<std::complex<double>> spec(static_cast<std::size_t>(n));
    const int maxH = std::min(static_cast<int>(amp.size()) - 1, n / 2 - 1);
    for (int h = 1; h <= maxH; ++h) {
        const auto a = amp[static_cast<std::size_t>(h)] * 0.5 * static_cast<double>(n);
        const auto p = phase[static_cast<std::size_t>(h)] - 0.5 * kPi;
        spec[static_cast<std::size_t>(h)] = std::polar(a, p);
        spec[static_cast<std::size_t>(n - h)] = std::conj(spec[static_cast<std::size_t>(h)]);
    }
    fft(spec, true);
    std::vector<float> out(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        out[static_cast<std::size_t>(i)] = static_cast<float>(spec[static_cast<std::size_t>(i)].real() * gain);
    return out;
}

// Halves the rate: a 95-tap Blackman-windowed sinc low-pass at 0.45 of the new Nyquist, then every other sample.
std::vector<float> decimate2(const std::vector<float>& in) {
    constexpr int kTaps = 95;
    constexpr int kHalf = kTaps / 2;
    static_assert(kHalf <= hba::dsp::SampleReader::kLevelReach,
                  "Shorten the FIR so an octave read cannot include audio outside a slice.");
    static const std::array<double, kTaps> kernel = [] {
        std::array<double, kTaps> k{};
        const double fc = 0.225; // cycles per input sample
        double sum = 0.0;
        for (int i = 0; i < kTaps; ++i) {
            const double x = static_cast<double>(i - kHalf);
            const double sinc = (i == kHalf) ? 2.0 * fc : std::sin(kTwoPi * fc * x) / (kPi * x);
            const double w =
                0.42 - 0.5 * std::cos(kTwoPi * i / (kTaps - 1)) + 0.08 * std::cos(2.0 * kTwoPi * i / (kTaps - 1));
            k[static_cast<std::size_t>(i)] = sinc * w;
            sum += k[static_cast<std::size_t>(i)];
        }
        for (auto& v : k)
            v /= sum;
        return k;
    }();
    const int n = static_cast<int>(in.size());
    std::vector<float> out(static_cast<std::size_t>(n / 2));
    for (int o = 0; o < n / 2; ++o) {
        const int c = 2 * o;
        double acc = 0.0;
        if (c >= kHalf && c + kHalf < n) {
            auto i = static_cast<std::size_t>(c - kHalf);
            for (const double k : kernel)
                acc += k * static_cast<double>(in[i++]);
        } else {
            for (int t = 0; t < kTaps; ++t) {
                const int idx = std::clamp(c + t - kHalf, 0, n - 1);
                acc += kernel[static_cast<std::size_t>(t)] * static_cast<double>(in[static_cast<std::size_t>(idx)]);
            }
        }
        out[static_cast<std::size_t>(o)] = static_cast<float>(acc);
    }
    return out;
}

using Levels = std::span<std::vector<float>>;
void buildSampleMips(Levels left, Levels right = {}) {
    // A band-limited octave can ring past the source's peak on sharp hits. Keep one gain across all levels
    // and both sides, so changing octave never moves the stereo image.
    float peak = 0.0f;
    for (auto plane : {left, right}) {
        for (std::size_t k = 1; k < plane.size(); ++k)
            plane[k] = decimate2(plane[k - 1]);
        for (auto& level : plane)
            for (float v : level)
                peak = std::max(peak, std::abs(v));
    }
    if (peak > 0.97f) {
        const float g = 0.97f / peak;
        for (auto plane : {left, right})
            for (auto& level : plane)
                for (float& v : level)
                    v *= g;
    }
}

bool analyse(SampleData& s, const std::function<bool()>& cancelled = {}) {
    auto model = std::make_shared<hba::dsp::PartialModel>();
    if (hba::dsp::analysePartials(sampleView(s), *model, [&] { return cancelled && cancelled(); }) !=
        hba::dsp::PartialAnalysis::done)
        return false;
    s.partials = std::move(model);
    return true;
}

void equalSlices(SampleData& s, int count) {
    const int n = std::clamp(count, 1, kMaxSlices);
    s.sliceCount = n;
    for (int i = 0; i <= n; ++i)
        s.slices[static_cast<std::size_t>(i)] = static_cast<int>(static_cast<std::int64_t>(s.length) * i / n);
}

void normalizePeak(std::vector<float>& x, double target) {
    float peak = 0.0f;
    for (float v : x)
        peak = std::max(peak, std::abs(v));
    if (peak < 1.0e-9f)
        return;
    const float k = static_cast<float>(target) / peak;
    for (float& v : x)
        v *= k;
}

// ---------------------------------------------------------------------------------------------------------------
// Scan tables

using SpectrumFn = std::function<void(double t, std::vector<double>& amp, std::vector<double>& phase)>;
using FrameFn = std::function<double(double theta, double t)>;

constexpr int kHarmonics = kScanFrameLength / 2; // up to 511 used

double gauss(double x, double mu, double sigma) {
    const double d = (x - mu) / sigma;
    return std::exp(-0.5 * d * d);
}

// The table's frames at every mip from per-frame spectra. Each frame is scaled to one loudness (RMS 0.25, its peak
// kept under 0.97), the same scale at every mip, so scanning never pumps.
std::shared_ptr<SampleData> buildScan(const std::string& name, const SpectrumFn& spectrum) {
    auto s = std::make_shared<SampleData>();
    s->name = name;
    s->frames = kScanFrames;
    s->rootHz = 261.626;
    s->rate = static_cast<double>(kScanFrameLength) * s->rootHz;
    s->length = kScanFrames * kScanFrameLength;
    s->mipCount = kScanMips;
    for (int k = 0; k < kScanMips; ++k)
        s->mips[static_cast<std::size_t>(k)].assign(static_cast<std::size_t>(s->length >> k), 0.0f);
    std::vector<double> amp(static_cast<std::size_t>(kHarmonics), 0.0),
        phase(static_cast<std::size_t>(kHarmonics), 0.0);
    for (int f = 0; f < kScanFrames; ++f) {
        const double t = static_cast<double>(f) / static_cast<double>(kScanFrames - 1);
        std::fill(amp.begin(), amp.end(), 0.0);
        std::fill(phase.begin(), phase.end(), 0.0);
        spectrum(t, amp, phase);
        auto top = synthHarmonics(amp, phase, kScanFrameLength, 1.0);
        double sum = 0.0;
        float peak = 0.0f;
        for (float v : top) {
            sum += static_cast<double>(v) * v;
            peak = std::max(peak, std::abs(v));
        }
        const double rms = std::sqrt(sum / static_cast<double>(top.size()));
        double gain = rms > 1.0e-9 ? 0.25 / rms : 1.0;
        if (peak * gain > 0.97)
            gain = 0.97 / std::max(1.0e-9, static_cast<double>(peak));
        for (int k = 0; k < kScanMips; ++k) {
            const int len = kScanFrameLength >> k;
            const auto frame = synthHarmonics(amp, phase, len, gain);
            std::copy(frame.begin(), frame.end(),
                      s->mips[static_cast<std::size_t>(k)].begin() + static_cast<std::ptrdiff_t>(f) * len);
        }
    }
    equalSlices(*s, 8);
    buildOverview(*s);
    return s;
}

// The same from a drawn cycle: each frame drawn in time, analysed, and rebuilt band-limited.
std::shared_ptr<SampleData> buildScanFromFrames(const std::string& name, const FrameFn& frameFn) {
    return buildScan(name, [&frameFn](double t, std::vector<double>& amp, std::vector<double>& phase) {
        std::vector<std::complex<double>> x(static_cast<std::size_t>(kScanFrameLength));
        for (int i = 0; i < kScanFrameLength; ++i)
            x[static_cast<std::size_t>(i)] = frameFn(static_cast<double>(i) / kScanFrameLength, t);
        fft(x, false);
        for (int h = 1; h < kHarmonics; ++h) {
            const auto c = x[static_cast<std::size_t>(h)] * (2.0 / kScanFrameLength);
            amp[static_cast<std::size_t>(h)] = std::abs(c);
            phase[static_cast<std::size_t>(h)] = std::arg(c) + 0.5 * kPi;
        }
    });
}

struct Vowel {
    double f1, f2, f3;
};
constexpr std::array<Vowel, 5> kVowels{
    {{730, 1090, 2440}, {530, 1840, 2480}, {270, 2290, 3010}, {570, 840, 2410}, {300, 870, 2240}}};

Vowel vowelAt(double t) {
    const double x = std::clamp(t, 0.0, 1.0) * 4.0;
    const int i = std::min(3, static_cast<int>(x));
    const double u = x - i;
    const auto& a = kVowels[static_cast<std::size_t>(i)];
    const auto& b = kVowels[static_cast<std::size_t>(i + 1)];
    const auto mix = [u](double p, double q) { return std::exp(std::log(p) + (std::log(q) - std::log(p)) * u); };
    return {mix(a.f1, b.f1), mix(a.f2, b.f2), mix(a.f3, b.f3)};
}

double formantEnvelope(double hz, const Vowel& v, double width) {
    return 0.06 + gauss(hz, v.f1, 90.0 * width) + 0.7 * gauss(hz, v.f2, 130.0 * width) +
           0.45 * gauss(hz, v.f3, 180.0 * width);
}

std::vector<std::shared_ptr<SampleData>> buildScanTables() {
    constexpr double kRoot = 261.626;
    std::vector<std::shared_ptr<SampleData>> out;
    // Formant Choir: a soft saw through vowels a, e, i, o, u.
    out.push_back(buildScan("Formant Choir", [](double t, auto& amp, auto&) {
        const auto v = vowelAt(t);
        for (int h = 1; h < kHarmonics; ++h)
            amp[static_cast<std::size_t>(h)] = std::pow(h, -0.85) * formantEnvelope(h * kRoot, v, 1.0);
    }));
    // Spectral Metal: a comb of gaps sliding through a bright series.
    out.push_back(buildScan("Spectral Metal", [](double t, auto& amp, auto&) {
        for (int h = 1; h < kHarmonics; ++h) {
            const double comb = std::pow(0.5 + 0.5 * std::cos(kTwoPi * h * (0.061 + 0.27 * t)), 4.0);
            amp[static_cast<std::size_t>(h)] = std::pow(h, -0.55) * (0.08 + comb) * (h == 1 ? 1.4 : 1.0);
        }
    }));
    // Brass Sweep: a saw whose resonant low-pass opens across the table.
    out.push_back(buildScan("Brass Sweep", [](double t, auto& amp, auto&) {
        const double hc = 2.0 + 70.0 * std::pow(t, 1.6);
        for (int h = 1; h < kHarmonics; ++h) {
            const double lp = 1.0 / std::sqrt(1.0 + std::pow(h / hc, 4.0));
            const double bump = 1.0 + 1.6 * gauss(h, hc, 0.18 * hc + 0.8);
            amp[static_cast<std::size_t>(h)] = lp * bump / h;
        }
    }));
    // Bell Glass: a sparse, glassy series that brightens.
    out.push_back(buildScan("Bell Glass", [](double t, auto& amp, auto&) {
        constexpr std::array<int, 9> kSet{1, 3, 7, 12, 19, 27, 38, 51, 67};
        const double reach = 3.0 + 45.0 * t;
        for (int h : kSet)
            amp[static_cast<std::size_t>(h)] = std::exp(-h / reach) * (h == 1 ? 1.0 : 0.8);
        amp[2] = 0.12 * (1.0 - t);
    }));
    // Hollow Reed: a pulse narrowing from square to thin, with a reedy bump.
    out.push_back(buildScan("Hollow Reed", [](double t, auto& amp, auto&) {
        const double w = 0.5 - 0.44 * t;
        for (int h = 1; h < kHarmonics; ++h)
            amp[static_cast<std::size_t>(h)] =
                std::abs(std::sin(kPi * h * w)) / h * (1.0 + 0.8 * gauss(h * kRoot, 1250.0, 500.0));
    }));
    // Dark Reese: a saw whose harmonics' phases twist (the shape writhes), darkening as it goes.
    out.push_back(buildScan("Dark Reese", [](double t, auto& amp, auto& phase) {
        const double hc = 40.0 - 30.0 * t;
        for (int h = 1; h < kHarmonics; ++h) {
            amp[static_cast<std::size_t>(h)] = 1.0 / (h * std::sqrt(1.0 + std::pow(h / hc, 3.0)));
            phase[static_cast<std::size_t>(h)] = t * 0.07 * h * h + 0.9 * std::sin(0.37 * h * (1.0 + 3.0 * t));
        }
    }));
    // Acid Harmonic: saw to square with a sharp resonance climbing the series.
    out.push_back(buildScan("Acid Harmonic", [](double t, auto& amp, auto&) {
        const double hr = 3.0 + 42.0 * t;
        for (int h = 1; h < kHarmonics; ++h) {
            const double base = (h % 2 == 1) ? 1.0 / h : (1.0 - 0.8 * t) / h;
            const double lp = 1.0 / std::sqrt(1.0 + std::pow(h / (hr * 1.1), 6.0));
            amp[static_cast<std::size_t>(h)] = base * lp * (1.0 + 5.0 * gauss(h, hr, 0.9 + 0.05 * hr));
        }
    }));
    // Digital Organ: eight drawbar registrations, one into the next.
    out.push_back(buildScan("Digital Organ", [](double t, auto& amp, auto&) {
        constexpr std::array<int, 9> kBars{1, 2, 3, 4, 6, 8, 10, 12, 16};
        constexpr std::array<std::array<double, 9>, 8> kReg{{{1, 0.8, 0, 0, 0, 0, 0, 0, 0},
                                                             {1, 0.8, 0.8, 0, 0, 0, 0, 0, 0},
                                                             {1, 0, 0.8, 0.6, 0, 0.4, 0, 0, 0},
                                                             {0.8, 0.8, 0.8, 0.8, 0, 0, 0, 0, 0},
                                                             {1, 0.6, 0.8, 0.4, 0.6, 0.4, 0.2, 0.2, 0},
                                                             {0.6, 1, 0.4, 0.8, 0.3, 0.6, 0.2, 0.4, 0.3},
                                                             {1, 0.8, 1, 0.8, 0.8, 0.8, 0.6, 0.6, 0.6},
                                                             {0.5, 0.3, 1, 0.2, 1, 0.3, 0.8, 0.4, 1}}};
        const double x = t * 7.0;
        const int i = std::min(6, static_cast<int>(x));
        const double u = x - i;
        for (std::size_t b = 0; b < kBars.size(); ++b)
            amp[static_cast<std::size_t>(kBars[b])] +=
                kReg[static_cast<std::size_t>(i)][b] * (1.0 - u) + kReg[static_cast<std::size_t>(i + 1)][b] * u;
    }));
    // Bowed Formant: a bowed saw through a wooden body whose resonances move.
    out.push_back(buildScan("Bowed Formant", [](double t, auto& amp, auto&) {
        for (int h = 1; h < kHarmonics; ++h) {
            const double hz = h * kRoot;
            const double body = 0.25 + gauss(hz, 280.0, 60.0) + 0.8 * gauss(hz, 460.0 + 120.0 * t, 90.0) +
                                0.7 * gauss(hz, 1200.0 + 900.0 * t, 260.0) + 0.5 * gauss(hz, 2500.0 + 600.0 * t, 400.0);
            amp[static_cast<std::size_t>(h)] = body * std::pow(h, -0.95 + 0.25 * t);
        }
    }));
    // Crystal Pad: a soft fundamental under a bright cluster that climbs.
    out.push_back(buildScan("Crystal Pad", [](double t, auto& amp, auto&) {
        const double centre = 2.5 + 3.5 * t;
        for (int h = 1; h < kHarmonics; ++h) {
            const double oct = std::log2(static_cast<double>(h));
            amp[static_cast<std::size_t>(h)] = 0.45 * gauss(oct, centre, 0.55) / std::sqrt(static_cast<double>(h));
        }
        amp[1] += 0.6;
        amp[2] += 0.15;
    }));
    // Sub Fold: an octave-down sine under a sine folded harder and harder.
    out.push_back(buildScanFromFrames("Sub Fold", [](double theta, double t) {
        const double fold = std::sin((1.0 + 6.5 * t) * 0.5 * kPi * std::sin(2.0 * kTwoPi * theta));
        return 0.5 * std::sin(kTwoPi * theta) + 0.55 * fold;
    }));
    // Synth String: a saw that tilts brighter, its even harmonics lifting.
    out.push_back(buildScan("Synth String", [](double t, auto& amp, auto&) {
        const double hc = 18.0 + 100.0 * t;
        for (int h = 1; h < kHarmonics; ++h) {
            const double even = (h % 2 == 0) ? 1.0 + 0.6 * t : 1.0;
            amp[static_cast<std::size_t>(h)] =
                even * std::pow(h, -1.15 + 0.35 * t) / std::sqrt(1.0 + std::pow(h / hc, 4.0));
        }
    }));
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
// Samples, synthesised at 32 kHz

constexpr double midiHz(double note) { return 440.0 * std::exp2((note - 69.0) / 12.0); }

double polyBlep(double t, double dt) {
    if (t < dt) {
        const double x = t / dt;
        return x + x - x * x - 1.0;
    }
    if (t > 1.0 - dt) {
        const double x = (t - 1.0) / dt;
        return x * x + x + x + 1.0;
    }
    return 0.0;
}

struct Saw {
    double phase = 0.0;
    double tick(double hz) {
        const double dt = std::clamp(hz / kVaultRate, 0.0, 0.45);
        phase += dt;
        phase -= std::floor(phase);
        return 2.0 * phase - 1.0 - polyBlep(phase, dt);
    }
};

struct Filter {
    hba::dsp::SvfState state;
    double low(double x, double hz, double q) { return state.lowpass(hba::dsp::SvfCoefs::make(hz, q, kVaultRate), x); }
    double band(double x, double hz, double q) {
        return state.bandpass(hba::dsp::SvfCoefs::make(hz, q, kVaultRate), x);
    }
    double high(double x, double hz, double q) {
        return state.highpass(hba::dsp::SvfCoefs::make(hz, q, kVaultRate), x);
    }
};

double expDecay(double t, double seconds) { return std::exp(-t / std::max(1.0e-4, seconds)); }

double attackDecay(double t, double attack, double decay) {
    if (t < attack)
        return t / attack;
    return expDecay(t - attack, decay);
}

std::shared_ptr<SampleData> makeSample(const std::string& name, double seconds, double rootHz,
                                       const std::function<void(std::vector<float>&)>& render, int slices) {
    auto s = std::make_shared<SampleData>();
    s->name = name;
    s->rate = kVaultRate;
    s->rootHz = rootHz;
    s->length = static_cast<int>(seconds * kVaultRate);
    auto& data = s->mips[0];
    data.assign(static_cast<std::size_t>(s->length), 0.0f);
    render(data);
    normalizePeak(data, 0.891);
    s->mipCount = kSampleMips;
    buildSampleMips(Levels(s->mips).first(kSampleMips));
    equalSlices(*s, slices);
    buildOnsets(*s);
    buildOverview(*s);
    return s;
}

// A chord of detuned saws through a decaying resonant low-pass: the house and garage minor-ninth stab.
void renderMinor9Stab(std::vector<float>& out) {
    constexpr std::array<double, 5> kNotes{48, 51, 55, 58, 62};
    Filter filt;
    std::array<Saw, 15> saws{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kVaultRate;
        double sum = 0.0;
        for (std::size_t n = 0; n < kNotes.size(); ++n) {
            const double hz = midiHz(kNotes[n]);
            for (int d = 0; d < 3; ++d)
                sum += saws[n * 3 + static_cast<std::size_t>(d)].tick(hz * std::exp2((d - 1) * 7.0 / 1200.0));
        }
        const double cutoff = 700.0 + 5200.0 * expDecay(t, 0.12);
        const double y = filt.low(sum * 0.12, cutoff, 1.4);
        out[i] = static_cast<float>(std::tanh(1.3 * y) * attackDecay(t, 0.003, 0.32));
    }
}

// A minor-seventh chord of FM tines: a bright strike that falls into a round bell.
void renderTineChord(std::vector<float>& out) {
    constexpr std::array<double, 4> kNotes{48, 51, 55, 58};
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kVaultRate;
        double sum = 0.0;
        for (std::size_t n = 0; n < kNotes.size(); ++n) {
            const double hz = midiHz(kNotes[n]) * (1.0 + 0.0007 * static_cast<double>(n));
            const double strike = 2.8 * expDecay(t, 0.025) * std::sin(kTwoPi * hz * 14.0 * t);
            const double bark = 0.9 * expDecay(t, 0.6) * std::sin(kTwoPi * hz * t);
            sum +=
                std::sin(kTwoPi * hz * t + strike + bark) * attackDecay(t, 0.002, 1.4 - 0.1 * static_cast<double>(n));
        }
        const double trem = 1.0 + 0.12 * std::sin(kTwoPi * 4.8 * t);
        out[i] = static_cast<float>(0.25 * sum * trem);
    }
}

void addKick(std::vector<float>& out, double at, double vel) {
    const auto start = static_cast<std::size_t>(at * kVaultRate);
    double phase = 0.0;
    for (std::size_t i = start; i < out.size() && i < start + static_cast<std::size_t>(0.4 * kVaultRate); ++i) {
        const double t = static_cast<double>(i - start) / kVaultRate;
        const double hz = 52.0 + 120.0 * expDecay(t, 0.03);
        phase += hz / kVaultRate;
        const double body = std::sin(kTwoPi * phase) * expDecay(t, 0.22);
        const double click = (t < 0.004) ? (1.0 - t / 0.004) * 0.6 : 0.0;
        out[i] += static_cast<float>(vel * std::tanh(1.6 * (body + click)));
    }
}

void addSnare(std::vector<float>& out, double at, double vel, Rng& rng, double decay = 0.16) {
    const auto start = static_cast<std::size_t>(at * kVaultRate);
    Filter bp, hp;
    for (std::size_t i = start; i < out.size() && i < start + static_cast<std::size_t>(0.45 * kVaultRate); ++i) {
        const double t = static_cast<double>(i - start) / kVaultRate;
        const double tone =
            std::sin(kTwoPi * 190.0 * t) * expDecay(t, 0.05) + 0.5 * std::sin(kTwoPi * 330.0 * t) * expDecay(t, 0.03);
        const double noise = bp.band(rng.bi(), 2200.0, 0.8) + 0.4 * hp.high(rng.bi(), 6000.0, 0.7);
        out[i] += static_cast<float>(vel * (0.55 * tone + 0.9 * noise * expDecay(t, decay)));
    }
}

void addHat(std::vector<float>& out, double at, double vel, Rng& rng, double decay) {
    const auto start = static_cast<std::size_t>(at * kVaultRate);
    Filter hp;
    for (std::size_t i = start; i < out.size() && i < start + static_cast<std::size_t>(6.0 * decay * kVaultRate); ++i) {
        const double t = static_cast<double>(i - start) / kVaultRate;
        out[i] += static_cast<float>(vel * 0.5 * hp.high(rng.bi(), 7500.0, 0.9) * expDecay(t, decay));
    }
}

// Two bars at 170 BPM: a broken kick and snare with ghost notes and an open hat, slightly crushed.
void renderJungleBreak(std::vector<float>& out) {
    Rng rng(0xB12EA4u);
    const double step = 60.0 / 170.0 / 4.0; // a sixteenth
    constexpr std::array<int, 6> kKicks{0, 10, 16, 18, 26, 27};
    constexpr std::array<int, 4> kSnares{4, 12, 20, 28};
    constexpr std::array<int, 6> kGhosts{7, 9, 15, 23, 25, 31};
    for (int k : kKicks)
        addKick(out, k * step, k == 27 ? 0.6 : 0.95);
    for (int s : kSnares)
        addSnare(out, s * step, 0.85, rng);
    for (int g : kGhosts)
        addSnare(out, g * step, 0.28, rng, 0.07);
    for (int h = 0; h < 32; h += 2)
        addHat(out, h * step, (h % 4 == 0) ? 0.55 : 0.35, rng, (h == 14 || h == 30) ? 0.18 : 0.035);
    for (auto& v : out)
        v = static_cast<float>(std::tanh(1.4 * v));
}

// A slow, wide chord of detuned saws behind vinyl crackle and hiss, gently wowing.
void renderDustyPad(std::vector<float>& out) {
    constexpr std::array<double, 4> kNotes{48, 51, 55, 62};
    std::array<Saw, 16> saws{};
    std::array<Filter, 2> lp{};
    Filter crackleBp;
    Rng rng(0xD057u);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kVaultRate;
        const double wow = std::exp2(3.0 / 1200.0 * std::sin(kTwoPi * 0.5 * t));
        double sum = 0.0;
        for (std::size_t n = 0; n < kNotes.size(); ++n) {
            for (int d = 0; d < 4; ++d) {
                const double cents = (d - 1.5) * 6.0;
                sum +=
                    saws[n * 4 + static_cast<std::size_t>(d)].tick(midiHz(kNotes[n]) * wow * std::exp2(cents / 1200.0));
            }
        }
        double y = lp[1].low(lp[0].low(sum * 0.06, 1500.0, 0.7), 1800.0, 0.7);
        const double env =
            std::min(1.0, t / 0.45) * std::min(1.0, (static_cast<double>(out.size()) / kVaultRate - t) / 0.3);
        double crackle = (rng.uni() < 0.0009) ? rng.bi() * 0.9 : 0.0;
        crackle = crackleBp.band(crackle, 3000.0, 0.6);
        y = y * env + 0.35 * crackle + 0.006 * rng.bi();
        out[i] = static_cast<float>(y);
    }
}

// Two saws twelve cents apart over a sine sub: a held Reese, loopable from end to end.
void renderReeseSub(std::vector<float>& out) {
    const double hz = midiHz(36);
    Saw a, b;
    Filter lp;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kVaultRate;
        const double saws = a.tick(hz * std::exp2(-12.0 / 1200.0)) + b.tick(hz * std::exp2(12.0 / 1200.0));
        const double y = lp.low(0.4 * saws, 2400.0, 0.9) + 0.55 * std::sin(kTwoPi * hz * t);
        out[i] = static_cast<float>(std::tanh(1.2 * y) * std::min(1.0, t / 0.004));
    }
}

// A sung "ah" turning to "oh": a glottal pulse with a little breath through three moving formants.
void renderVocalChop(std::vector<float>& out) {
    Rng rng(0x70CA1u);
    std::array<Filter, 3> formants{};
    Saw glottis;
    Filter tilt;
    const double seconds = static_cast<double>(out.size()) / kVaultRate;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kVaultRate;
        const double vib = std::exp2(0.25 / 12.0 * std::sin(kTwoPi * 5.2 * t) * std::min(1.0, t / 0.3));
        const double src = tilt.low(glottis.tick(midiHz(60) * vib), 1800.0, 0.6) + 0.12 * rng.bi();
        const double u = std::clamp((t - 0.15) / 0.4, 0.0, 1.0);
        const double f1 = 730.0 + (570.0 - 730.0) * u, f2 = 1090.0 + (840.0 - 1090.0) * u,
                     f3 = 2440.0 + (2410.0 - 2440.0) * u;
        const double y = formants[0].band(src, f1, 8.0) + 0.6 * formants[1].band(src, f2, 10.0) +
                         0.35 * formants[2].band(src, f3, 12.0);
        const double env = std::min(1.0, t / 0.02) * std::clamp((seconds - t) / 0.15, 0.0, 1.0);
        out[i] = static_cast<float>(y * env);
    }
}

// An inharmonic FM strike: a carrier under two modulators at 3.5 and 1.41 times it.
void renderFmHit(std::vector<float>& out) {
    const double hz = midiHz(60);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kVaultRate;
        const double m1 = 7.0 * expDecay(t, 0.12) * std::sin(kTwoPi * hz * 3.5 * t);
        const double m2 = 2.5 * expDecay(t, 0.4) * std::sin(kTwoPi * hz * 1.41 * t);
        out[i] = static_cast<float>(std::sin(kTwoPi * hz * t + m1 + m2) * attackDecay(t, 0.001, 0.38));
    }
}

// The rave whirl: three detuned saws and a sub-octave pulse that swoop down into the note and swirl.
void renderRaveWhirl(std::vector<float>& out) {
    const double hz = midiHz(48);
    std::array<Saw, 3> saws{};
    double subPhase = 0.0;
    Filter lp;
    const double seconds = static_cast<double>(out.size()) / kVaultRate;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kVaultRate;
        const double swoop =
            std::exp2(7.0 * expDecay(t, 0.05) / 12.0) * std::exp2(0.18 / 12.0 * std::sin(kTwoPi * 6.0 * t));
        const double f = hz * swoop;
        double y = saws[0].tick(f) + saws[1].tick(f * 1.0072) + saws[2].tick(f * 0.9931);
        subPhase += 0.5 * f / kVaultRate;
        subPhase -= std::floor(subPhase);
        const double width = 0.35 * std::sin(kTwoPi * 0.9 * t);
        y += 0.7 * std::tanh(4.0 * (std::sin(kTwoPi * subPhase) + width));
        y = lp.low(0.22 * y, 3200.0 + 2400.0 * expDecay(t, 0.2), 1.1);
        const double env = std::min(1.0, t / 0.005) * std::clamp((seconds - t) / 0.2, 0.0, 1.0);
        out[i] = static_cast<float>(std::tanh(1.5 * y) * env);
    }
}

// A drawbar organ chord with key click and a decaying second-harmonic percussion.
void renderGarageOrgan(std::vector<float>& out) {
    constexpr std::array<double, 4> kNotes{48, 51, 55, 58};
    constexpr std::array<double, 4> kBars{0.5, 1.0, 2.0, 3.0};
    constexpr std::array<double, 4> kLevels{0.7, 1.0, 0.55, 0.4};
    Rng rng(0x0A6Au);
    Filter click;
    const double seconds = static_cast<double>(out.size()) / kVaultRate;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kVaultRate;
        double sum = 0.0;
        for (double n : kNotes) {
            const double hz = midiHz(n);
            for (std::size_t b = 0; b < kBars.size(); ++b)
                sum += kLevels[b] * std::sin(kTwoPi * hz * kBars[b] * t);
            sum += 0.6 * expDecay(t, 0.18) * std::sin(kTwoPi * hz * 2.0 * t);
        }
        const double k = (t < 0.006) ? click.band(rng.bi(), 2500.0, 0.8) * 2.0 : 0.0;
        const double env = std::min(1.0, t / 0.004) * std::clamp((seconds - t) / 0.12, 0.0, 1.0);
        out[i] = static_cast<float>((0.09 * sum + k) * env);
    }
}

// One bar at 130 BPM of clanks, ring-modulated noise and a driven kick: a percussion loop with a metal edge.
void renderIndustrialLoop(std::vector<float>& out) {
    Rng rng(0x1D057u);
    const double step = 60.0 / 130.0 / 4.0;
    for (int k : {0, 6, 8, 11})
        addKick(out, k * step, 1.0);
    constexpr std::array<double, 3> kClank{317.0, 811.0, 1529.0};
    for (int c : {4, 12, 14}) {
        const auto start = static_cast<std::size_t>(c * step * kVaultRate);
        for (std::size_t i = start; i < out.size() && i < start + static_cast<std::size_t>(0.35 * kVaultRate); ++i) {
            const double t = static_cast<double>(i - start) / kVaultRate;
            double y = 0.0;
            for (std::size_t p = 0; p < kClank.size(); ++p)
                y += std::sin(kTwoPi * kClank[p] * t) * expDecay(t, 0.09 / (1.0 + 0.5 * static_cast<double>(p)));
            out[i] += static_cast<float>(0.5 * y + 0.5 * rng.bi() * std::sin(kTwoPi * 3170.0 * t) * expDecay(t, 0.05));
        }
    }
    for (int h = 0; h < 16; ++h)
        addHat(out, h * step, (h % 4 == 2) ? 0.7 : 0.3, rng, 0.03);
    for (auto& v : out)
        v = static_cast<float>(std::tanh(2.0 * v));
}

// Three struck glass bells, a cluster rung one after another.
void renderGlassBells(std::vector<float>& out) {
    constexpr std::array<double, 3> kNotes{72, 74, 79};
    constexpr std::array<double, 3> kTimes{0.0, 0.06, 0.13};
    constexpr std::array<double, 4> kRatios{1.0, 2.32, 4.25, 6.63};
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double tt = static_cast<double>(i) / kVaultRate;
        double sum = 0.0;
        for (std::size_t n = 0; n < kNotes.size(); ++n) {
            const double t = tt - kTimes[n];
            if (t < 0.0)
                continue;
            for (std::size_t p = 0; p < kRatios.size(); ++p)
                sum += std::sin(kTwoPi * midiHz(kNotes[n]) * kRatios[p] * t) *
                       attackDecay(t, 0.001, 1.6 / (1.0 + 1.2 * static_cast<double>(p))) /
                       (1.0 + static_cast<double>(p));
        }
        out[i] = static_cast<float>(0.3 * sum);
    }
}

// A choir on "ah": six voices a note through formants, swelling in, with tape wow, flutter and a little hiss.
void renderTapeChoir(std::vector<float>& out) {
    constexpr std::array<double, 3> kNotes{48, 55, 63};
    Rng rng(0xC401Au);
    std::array<Saw, 18> voices{};
    std::array<Filter, 3> formants{};
    Filter tilt;
    const double seconds = static_cast<double>(out.size()) / kVaultRate;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / kVaultRate;
        const double wow = std::exp2((8.0 * std::sin(kTwoPi * 0.6 * t) + 2.0 * std::sin(kTwoPi * 7.0 * t)) / 1200.0);
        double src = 0.0;
        for (std::size_t n = 0; n < kNotes.size(); ++n) {
            for (int v = 0; v < 6; ++v) {
                const double cents = (v - 2.5) * 5.0 + 3.0 * std::sin(kTwoPi * (0.2 + 0.07 * v) * t + v);
                src += voices[n * 6 + static_cast<std::size_t>(v)].tick(midiHz(kNotes[n]) * wow *
                                                                        std::exp2(cents / 1200.0));
            }
        }
        src = tilt.low(src * 0.05, 2500.0, 0.6) + 0.02 * rng.bi();
        const double y = formants[0].band(src, 750.0, 6.0) + 0.6 * formants[1].band(src, 1150.0, 8.0) +
                         0.3 * formants[2].band(src, 2600.0, 10.0);
        const double env = std::min(1.0, t / 1.2) * std::clamp((seconds - t) / 0.4, 0.0, 1.0);
        out[i] = static_cast<float>(std::tanh(2.5 * y * env) + 0.004 * rng.bi());
    }
}

std::vector<std::shared_ptr<SampleData>> buildSamples() {
    std::vector<std::shared_ptr<SampleData>> out;
    const double c3 = midiHz(48), c4 = midiHz(60), c2 = midiHz(36), c5 = midiHz(72);
    out.push_back(makeSample("Minor 9 Stab", 0.9, c3, renderMinor9Stab, 8));
    out.push_back(makeSample("Tine Dub Chord", 2.2, c3, renderTineChord, 8));
    out.push_back(makeSample("Jungle Break", 8.0 * 60.0 / 170.0, c4, renderJungleBreak, 16));
    out.push_back(makeSample("Dusty Pad", 3.5, c3, renderDustyPad, 8));
    out.push_back(makeSample("Reese Sub", 2.0, c2, renderReeseSub, 8));
    out.push_back(makeSample("Vocal Chop", 0.8, c4, renderVocalChop, 8));
    out.push_back(makeSample("FM Metal Hit", 1.0, c4, renderFmHit, 8));
    out.push_back(makeSample("Rave Whirl", 1.0, c3, renderRaveWhirl, 8));
    out.push_back(makeSample("Garage Organ", 1.2, c3, renderGarageOrgan, 8));
    out.push_back(makeSample("Industrial Loop", 4.0 * 60.0 / 130.0, c4, renderIndustrialLoop, 16));
    out.push_back(makeSample("Glass Bells", 2.5, c5, renderGlassBells, 8));
    out.push_back(makeSample("Tape Choir", 3.5, c3, renderTapeChoir, 8));
    return out;
}

void assignOnsets(SampleData& data, std::span<const int> starts) {
    data.onsetCount = 0;
    for (int at : starts)
        if (at > 0 && data.onsetCount < kMaxOnsets)
            data.onsets[static_cast<std::size_t>(data.onsetCount++)] = at;
}

} // namespace

void buildOnsets(SampleData& data) { assignOnsets(data, detectSlices(data.mips[0], data.rate, kMaxOnsets + 1)); }

void buildOverview(SampleData& data) {
    const auto& src = data.mips[0];
    const int n = static_cast<int>(src.size());
    for (int p = 0; p < kOverviewPoints; ++p) {
        const int a = static_cast<int>(static_cast<std::int64_t>(n) * p / kOverviewPoints);
        const int b = std::max(a + 1, static_cast<int>(static_cast<std::int64_t>(n) * (p + 1) / kOverviewPoints));
        float lo = 0.0f, hi = 0.0f;
        for (int i = a; i < std::min(b, n); ++i) {
            lo = std::min(lo, src[static_cast<std::size_t>(i)]);
            hi = std::max(hi, src[static_cast<std::size_t>(i)]);
        }
        data.overviewMin[static_cast<std::size_t>(p)] = lo;
        data.overviewMax[static_cast<std::size_t>(p)] = hi;
    }
}

const std::array<std::shared_ptr<const SampleData>, kVaultCount>& vault() {
    static const std::array<std::shared_ptr<const SampleData>, kVaultCount> bank = [] {
        std::array<std::shared_ptr<const SampleData>, kVaultCount> b{};
        auto sources = buildScanTables();
        const auto samples = buildSamples();
        sources.insert(sources.end(), samples.begin(), samples.end());
        // Every engine instance shares these models. Finish the vault once at construction so even a first
        // offline note can play Additive, with no workers or lazy initialisation on the audio path.
        std::atomic<std::size_t> next{0};
        const auto work = [&] {
            for (;;) {
                const auto i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= sources.size())
                    break;
                analyse(*sources[i]);
                b[i] = sources[i];
            }
        };
        std::array<std::future<void>, 3> workers;
        for (auto& worker : workers)
            worker = std::async(std::launch::async | std::launch::deferred, work);
        work();
        for (auto& worker : workers)
            worker.get();
        return b;
    }();
    return bank;
}

double detectPitch(std::span<const float> mono, double rate) {
    // 2048 samples at 48 kHz, in proportion at other rates, so a 40 Hz period fits at every rate.
    const int kWindow = std::max(2048, static_cast<int>(std::ceil(rate * (2048.0 / 48000.0))));
    const int n = static_cast<int>(mono.size());
    if (n < kWindow * 2 || rate < 4000.0)
        return 0.0;
    // The loudest stretch after the first tenth of the sound (its attack).
    const int hop = kWindow / 2;
    int best = n / 10;
    double bestEnergy = -1.0;
    for (int s = n / 10; s + 2 * kWindow < n; s += hop) {
        double e = 0.0;
        for (int i = 0; i < kWindow; ++i)
            e += static_cast<double>(mono[static_cast<std::size_t>(s + i)]) * mono[static_cast<std::size_t>(s + i)];
        if (e > bestEnergy) {
            bestEnergy = e;
            best = s;
        }
    }
    if (bestEnergy <= 1.0e-8)
        return 0.0;
    const int tauMin = std::max(2, static_cast<int>(rate / 2000.0));
    const int tauMax = std::min(kWindow - 1, static_cast<int>(rate / 40.0));
    std::vector<double> d(static_cast<std::size_t>(tauMax + 2), 0.0);
    for (int tau = 1; tau <= tauMax + 1; ++tau) {
        double sum = 0.0;
        for (int i = 0; i < kWindow; ++i) {
            const double diff = static_cast<double>(mono[static_cast<std::size_t>(best + i)]) -
                                mono[static_cast<std::size_t>(best + i + tau)];
            sum += diff * diff;
        }
        d[static_cast<std::size_t>(tau)] = sum;
    }
    // Cumulative mean normalised difference.
    std::vector<double> cm(d.size(), 1.0);
    double running = 0.0;
    for (int tau = 1; tau <= tauMax + 1; ++tau) {
        running += d[static_cast<std::size_t>(tau)];
        cm[static_cast<std::size_t>(tau)] = running > 0.0 ? d[static_cast<std::size_t>(tau)] * tau / running : 1.0;
    }
    int found = -1;
    for (int tau = tauMin; tau <= tauMax; ++tau) {
        if (cm[static_cast<std::size_t>(tau)] < 0.12) {
            while (tau + 1 <= tauMax && cm[static_cast<std::size_t>(tau + 1)] < cm[static_cast<std::size_t>(tau)])
                ++tau;
            found = tau;
            break;
        }
    }
    if (found < 0) {
        double minVal = 1.0;
        for (int tau = tauMin; tau <= tauMax; ++tau) {
            if (cm[static_cast<std::size_t>(tau)] < minVal) {
                minVal = cm[static_cast<std::size_t>(tau)];
                found = tau;
            }
        }
        if (minVal > 0.3)
            return 0.0;
    }
    const double a = cm[static_cast<std::size_t>(found - 1)], b = cm[static_cast<std::size_t>(found)],
                 c = cm[static_cast<std::size_t>(found + 1)];
    const double denom = a - 2.0 * b + c;
    const double shift = std::abs(denom) > 1.0e-12 ? 0.5 * (a - c) / denom : 0.0;
    const double period = static_cast<double>(found) + std::clamp(shift, -0.5, 0.5);
    return period > 0.0 ? rate / period : 0.0;
}

namespace {
// The start, then onsets in order of strength. Slice keys and Beats keep different counts of the same hits.
std::vector<int> strongestStarts(std::span<const float> mono, double rate, int maxSlices) {
    const int n = static_cast<int>(mono.size());
    std::vector<int> starts{0};
    if (n < 4096 || maxSlices <= 1)
        return starts;
    // The onset strength is the log-magnitude spectral flux (Dixon, "Onset Detection Revisited", 2006; librosa's
    // onset_strength): how much each bin rose since the frame before, summed. A hit rises across the spectrum even
    // over a kick's ringing low end, where the level alone barely moves.
    constexpr int kSize = 1024;
    constexpr int kHop = 256;
    hba::dsp::RealFft<kSize> fft;
    fft.prepare(kSize);
    std::array<float, kSize> re{}, im{}, window{};
    for (int i = 0; i < kSize; ++i)
        window[static_cast<std::size_t>(i)] =
            static_cast<float>(0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(i) / kSize));
    const int bins = std::min(kSize / 2, static_cast<int>(16000.0 / rate * kSize));
    std::vector<float> prev(static_cast<std::size_t>(bins), 0.0f), now(prev.size());
    std::vector<double> flux, levelDb;
    for (int at = -kSize / 2; at + kSize / 2 < n; at += kHop) {
        double e = 0.0;
        for (int i = 0; i < kSize; ++i) {
            const int j = at + i;
            const float x = j >= 0 && j < n ? mono[static_cast<std::size_t>(j)] : 0.0f;
            re[static_cast<std::size_t>(i)] = x * window[static_cast<std::size_t>(i)];
            im[static_cast<std::size_t>(i)] = 0.0f;
            e += static_cast<double>(x) * x;
        }
        fft.transformComplex(re.data(), im.data(), false);
        double f = 0.0;
        for (int k = 1; k < bins; ++k) {
            const auto kk = static_cast<std::size_t>(k);
            now[kk] = std::log1p(100.0f * std::hypot(re[kk], im[kk]));
            f += std::max(0.0f, now[kk] - prev[kk]);
        }
        flux.push_back(levelDb.empty() ? 0.0 : f / static_cast<double>(bins));
        levelDb.push_back(10.0 * std::log10(e / kSize + 1.0e-10));
        std::swap(prev, now);
    }
    // Peak picking as librosa's peak_pick: the highest within 30 ms either side, above the mean of the 100 ms
    // around it by a fixed share of the strongest.
    const int frames = static_cast<int>(flux.size());
    const double top = *std::max_element(flux.begin(), flux.end());
    if (!(top > 0.0))
        return starts;
    const int nearFrames = std::max(1, static_cast<int>(0.03 * rate / kHop));
    const int meanFrames = std::max(2, static_cast<int>(0.1 * rate / kHop));
    struct Onset {
        int at;
        double strength;
    };
    std::vector<Onset> onsets;
    for (int t = 1; t < frames; ++t) {
        const double f = flux[static_cast<std::size_t>(t)];
        bool peak = true;
        for (int j = std::max(0, t - nearFrames); j <= std::min(frames - 1, t + nearFrames) && peak; ++j)
            peak = j == t || flux[static_cast<std::size_t>(j)] < f || (j > t && flux[static_cast<std::size_t>(j)] <= f);
        if (!peak || levelDb[static_cast<std::size_t>(t)] < -50.0)
            continue;
        double mean = 0.0;
        const int a = std::max(0, t - meanFrames), b = std::min(frames - 1, t + meanFrames);
        for (int j = a; j <= b; ++j)
            mean += flux[static_cast<std::size_t>(j)];
        mean /= static_cast<double>(b - a + 1);
        if (f < mean + 0.07 * top)
            continue;
        // Frame t is centred at t·hop. The hit starts where its attack does: walking back from the loudest
        // 2 ms of the first difference (the high end, which a kick's low wave does not hide) to the last point
        // still above a tenth of it.
        const int centre = t * kHop;
        const auto hf = [&](int c) {
            double e = 0.0;
            for (int i = c; i < c + 64; ++i) {
                const double d = static_cast<double>(mono[static_cast<std::size_t>(i)]) -
                                 static_cast<double>(mono[static_cast<std::size_t>(i - 1)]);
                e += d * d;
            }
            return e;
        };
        const int lo = std::max(1, centre - kSize / 2 - kHop), hi = std::min(n - 64, centre + kSize / 4);
        if (hi <= lo)
            continue;
        int best = lo;
        double loudest = -1.0;
        for (int c = lo; c <= hi; c += 16) {
            const double e = hf(c);
            if (e > loudest) {
                loudest = e;
                best = c;
            }
        }
        while (best - 16 >= lo && hf(best - 16) >= 0.1 * loudest)
            best -= 16;
        onsets.push_back({best, f - mean});
    }
    std::sort(onsets.begin(), onsets.end(), [](const Onset& a, const Onset& b) { return a.strength > b.strength; });
    const int minGap = static_cast<int>(0.06 * rate);
    for (const auto& o : onsets) {
        if (static_cast<int>(starts.size()) >= maxSlices)
            break;
        bool clear = true;
        for (int s : starts)
            clear = clear && std::abs(s - o.at) >= minGap;
        if (clear)
            starts.push_back(o.at);
    }
    return starts;
}
} // namespace

std::vector<int> detectSlices(std::span<const float> mono, double rate, int maxSlices) {
    auto starts = strongestStarts(mono, rate, maxSlices);
    std::sort(starts.begin(), starts.end());
    return starts;
}

namespace {
float removeDc(std::span<const float> input, std::vector<float>& data, double rate, std::size_t padded) {
    data.assign(padded, 0.0f);
    const double r = 1.0 - kTwoPi * 10.0 / rate;
    const auto count = std::min<std::size_t>(input.size(), 4096);
    double xPrev = 0.0, yPrev = 0.0;
    for (const auto v : input.first(count))
        xPrev += std::isfinite(v) ? static_cast<double>(v) : 0.0;
    xPrev /= static_cast<double>(std::max<std::size_t>(1, count));
    float peak = 0.0f;
    for (std::size_t i = 0; i < input.size(); ++i) {
        const double x = std::isfinite(input[i]) ? static_cast<double>(input[i]) : 0.0;
        const double y = x - xPrev + r * yPrev;
        xPrev = x;
        yPrev = y;
        data[i] = static_cast<float>(y);
        peak = std::max(peak, std::abs(data[i]));
    }
    return peak;
}
} // namespace

std::shared_ptr<SampleData> buildUserSample(std::span<const float> mono, double rate, const std::string& name,
                                            ImportReport* report) {
    return buildUserSample(mono, {}, rate, name, report);
}

std::shared_ptr<SampleData> buildUserSample(std::span<const float> left, std::span<const float> right, double rate,
                                            const std::string& name, ImportReport* report,
                                            std::shared_ptr<const hba::dsp::PartialModel> saved,
                                            const std::function<bool()>& cancelled) {
    if (!right.empty() && left.size() != right.size())
        return {};
    auto s = std::make_shared<SampleData>();
    s->name = name;
    s->user = true;
    s->rate = std::clamp(std::isfinite(rate) ? rate : 48000.0, 4000.0, 384000.0);
    const auto maxLen = static_cast<std::size_t>(kMaxImportSeconds * s->rate);
    const bool truncated = left.size() > maxLen;
    const std::size_t len = std::min(left.size(), maxLen);
    // At least a few hundred samples, so the shortest loop and the mips always have room.
    const std::size_t padded = std::max<std::size_t>(len, 512);
    auto& data = s->mips[0];
    float peak;
    if (right.empty()) {
        peak = removeDc(left.first(len), data, s->rate, padded);
    } else {
        auto& l = s->stereo[0][0];
        auto& r = s->stereo[1][0];
        const float pl = removeDc(left.first(len), l, s->rate, padded);
        const float pr = removeDc(right.first(len), r, s->rate, padded);
        peak = std::max(pl, pr);
        const float gain = peak > 1.0e-9f ? 0.891f / peak : 1.0f;
        data.resize(padded);
        float mid = 0.0f;
        for (std::size_t i = 0; i < padded; ++i) {
            l[i] *= gain;
            r[i] *= gain;
            data[i] = 0.5f * (l[i] + r[i]);
            mid = std::max(mid, std::abs(data[i]));
        }
        // Phase-inverted sides still need a waveform and a pitch, and must play on Classic too.
        if (mid < 1.0e-6f)
            data = pl >= pr ? l : r;
        if (cancelled && cancelled())
            return {};
        buildSampleMips(s->stereo[0], s->stereo[1]);
    }
    const double peakDb = 20.0 * std::log10(std::max(1.0e-9, static_cast<double>(peak)));
    normalizePeak(data, 0.891);
    s->length = static_cast<int>(padded);
    if (cancelled && cancelled())
        return {};
    const double hz = detectPitch(data, s->rate);
    s->rootHz = hz > 0.0 ? hz : midiHz(60);
    s->mipCount = kSampleMips;
    buildSampleMips(Levels(s->mips).first(kSampleMips));
    if (cancelled && cancelled())
        return {};
    auto starts = strongestStarts(data, s->rate, kMaxOnsets + 1);
    s->sliceCount = std::min(kMaxSlices, static_cast<int>(starts.size()));
    std::copy_n(starts.begin(), s->sliceCount, s->slices.begin());
    std::sort(s->slices.begin(), s->slices.begin() + s->sliceCount);
    s->slices[static_cast<std::size_t>(s->sliceCount)] = s->length;
    std::sort(starts.begin(), starts.end());
    assignOnsets(*s, starts);
    buildOverview(*s);
    if (saved && saved->frames == padded && hba::dsp::matches({saved.get(), sampleView(*s)}))
        s->partials = std::move(saved);
    else if (!analyse(*s, cancelled))
        return {};
    if (report) {
        report->detectedHz = hz;
        report->slices = s->sliceCount;
        report->peakDb = peakDb;
        report->truncated = truncated;
    }
    return s;
}

} // namespace vn
