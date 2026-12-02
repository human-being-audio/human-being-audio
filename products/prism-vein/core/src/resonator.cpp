// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pv/resonator.h"

#include <hba/dsp/biquad.h>

#include <algorithm>
#include <cstdio>
#include <numbers>

namespace pv {

namespace {

constexpr double kPi = std::numbers::pi;

// Rossing's church bell above its hum (0.5): prime, tierce, quint, nominal, deciem, undeciem, duodeciem, upper
// octave, then the upper partials a third of an octave-ish apart.
constexpr std::array<double, kMaxPartials> kBell{0.5, 1.0,  1.19, 1.5, 2.0,  2.5,   2.66, 3.0,
                                                 4.0, 5.33, 6.67, 8.0, 9.33, 10.67, 12.0, 13.33};
// A free-free bar's first four modes, exactly; ((2n + 1) / 3)^2 above them.
constexpr std::array<double, 4> kBar{1.0, 2.7565, 5.4039, 8.9330};

std::complex<double> zAt(double hz, double sampleRate) noexcept { return std::polar(1.0, 2.0 * kPi * hz / sampleRate); }

double wrapPi(double phase) noexcept { return phase - 2.0 * kPi * std::floor((phase + kPi) / (2.0 * kPi)); }

} // namespace

double partialRatio(Series series, int n, double stretch) noexcept PV_NONBLOCKING {
    const int i = std::clamp(n, 1, kMaxPartials);
    double r = 1.0;
    switch (series) {
    case Series::harmonic:
        r = static_cast<double>(i);
        break;
    case Series::odd:
        r = static_cast<double>(2 * i - 1);
        break;
    case Series::bell:
        r = kBell[static_cast<std::size_t>(i - 1)];
        break;
    case Series::bar:
        if (i <= 4) {
            r = kBar[static_cast<std::size_t>(i - 1)];
        } else {
            const double x = (2.0 * static_cast<double>(i) + 1.0) / 3.0;
            r = x * x;
        }
        break;
    }
    return std::pow(r, 1.0 + 0.5 * std::clamp(stretch, -1.0, 1.0));
}

LatticeShape latticeShape(const Params& p, double spinCycles) noexcept PV_NONBLOCKING {
    LatticeShape s;
    s.series = static_cast<Series>(p.choice(ParamId::series));
    s.partials = static_cast<double>(p[ParamId::partials]);
    s.stretch = static_cast<double>(p[ParamId::stretch]);
    s.tiltDb = static_cast<double>(p[ParamId::tilt]);
    s.decayMs = static_cast<double>(p[ParamId::decay]);
    s.damp = static_cast<double>(p[ParamId::damp]);
    s.width = static_cast<double>(p[ParamId::width]);
    s.spin = static_cast<double>(p[ParamId::spin]);
    s.spinCycles = spinCycles;
    s.frozen = p.flag(ParamId::freeze);
    return s;
}

void buildModes(const Voices& voices, const LatticeShape& shape, double sampleRate,
                ModeTable& out) noexcept PV_NONBLOCKING {
    const double fs = std::max(sampleRate, 8000.0);
    const int count = std::clamp(voices.count, 0, kMaxVoices);
    out.count = count * kMaxPartials;
    const double weight = count > 0 ? 1.0 / std::sqrt(static_cast<double>(count)) : 0.0;
    for (int v = 0; v < count; ++v) {
        const Voice& voice = voices.voice[static_cast<std::size_t>(v)];
        for (int n = 1; n <= kMaxPartials; ++n) {
            const int slot = v * kMaxPartials + (n - 1);
            Mode& m = out.mode[static_cast<std::size_t>(slot)];
            const double ratio = partialRatio(shape.series, n, shape.stretch);
            m.voice = v;
            m.partial = n;
            m.hz = voice.hz * ratio;
            const double fade = partialFade(n, shape.partials);
            if (m.hz >= kModeTopRatio * fs || m.hz < 20.0 || fade <= 0.0) {
                m.hz = std::clamp(m.hz, 20.0, kModeTopRatio * fs);
                m.g = std::tan(kPi * m.hz / fs);
                m.k = m.kOut = 1.0;
                m.gainL = m.gainR = 0.0;
                continue;
            }
            const double ring = modeT60Seconds(m.hz, shape.decayMs, shape.damp);
            const double t60 = shape.frozen ? kFreezeT60Seconds : ring;
            m.g = std::tan(kPi * m.hz / fs);
            m.k = svfKForT60(m.hz, t60, fs);
            m.kOut = svfKForT60(m.hz, ring, fs);
            const double gain = kExcite * weight * modeLoudness(ring) * partialGain(ratio, shape.tiltDb) * fade;
            const double side = partialSide(voice, v, n, shape.width);
            const PanGains pan = panGains(spunPan(side, slot, shape.spin, shape.spinCycles));
            m.gainL = gain * pan.left;
            m.gainR = gain * pan.right;
        }
    }
}

std::complex<double> modeResponse(const Mode& mode, double hz, double sampleRate) noexcept {
    const double fs = std::max(sampleRate, 8000.0);
    const std::complex<double> s{0.0, std::tan(kPi * std::min(hz, 0.4999999 * fs) / fs) / std::max(mode.g, 1.0e-12)};
    return mode.k * s / (s * s + mode.k * s + 1.0);
}

void latticeResponse(const ModeTable& modes, double hz, double sampleRate, std::complex<double>& left,
                     std::complex<double>& right) noexcept {
    left = right = {};
    for (int i = 0; i < std::clamp(modes.count, 0, kMaxModes); ++i) {
        const Mode& m = modes.mode[static_cast<std::size_t>(i)];
        if (m.gainL == 0.0 && m.gainR == 0.0)
            continue;
        const auto h = modeResponse(m, hz, sampleRate);
        left += m.gainL * h;
        right += m.gainR * h;
    }
}

std::complex<double> combLoopFilter(const CombLoop& loop, double hz, double sampleRate) noexcept {
    const auto z = zAt(hz, sampleRate);
    const auto zi = 1.0 / z;
    const auto lp = loop.lpCoef / (1.0 - (1.0 - loop.lpCoef) * zi);
    const auto dc = (1.0 - zi) / (1.0 - loop.dcPole * zi);
    const double whole = std::floor(loop.delay);
    const double frac = loop.delay - whole;
    const auto interp = ((1.0 - frac) + frac * zi) * std::pow(zi, whole);
    return dc * lp * interp;
}

CombLoop combLoop(double noteHz, double t60, double damp, double sampleRate) noexcept PV_NONBLOCKING {
    const double fs = std::max(sampleRate, 8000.0);
    CombLoop loop;
    loop.lpCoef = 1.0 - std::exp(-2.0 * kPi * combDampHz(damp, fs) / fs);
    loop.dcPole = std::exp(-2.0 * kPi * kCombDcHz / fs);
    const double f0 = std::clamp(noteHz, fs / 8000.0, 0.35 * fs);
    const double w0 = 2.0 * kPi * f0 / fs;
    // Tune the delay so the whole loop turns exactly one period at the note.
    loop.delay = fs / f0;
    for (int i = 0; i < 4; ++i) {
        const double phase = std::arg(combLoopFilter(loop, f0, fs));
        loop.delay = std::clamp(loop.delay + wrapPi(phase) / w0, 2.0, 8180.0);
    }
    const double gain0 = std::abs(combLoopFilter(loop, f0, fs));
    double gainMax = gain0;
    for (int h = 2; h <= 4 && static_cast<double>(h) * f0 < 0.45 * fs; ++h)
        gainMax = std::max(gainMax, std::abs(combLoopFilter(loop, static_cast<double>(h) * f0, fs)));
    const double perPeriod = std::pow(10.0, -3.0 / (f0 * std::max(t60, 1.0e-3)));
    loop.feedback = std::min(perPeriod / std::max(gain0, 1.0e-9), 0.9995 / std::max(gainMax, 1.0e-9));
    const double loopGain = std::min(loop.feedback * gain0, 0.99999999);
    loop.t60 = -3.0 / (f0 * std::log10(loopGain));
    return loop;
}

std::complex<double> combResponse(const CombLoop& loop, double hz, double sampleRate) noexcept {
    const auto a = combLoopFilter(loop, hz, sampleRate);
    return a / (1.0 - loop.feedback * a);
}

void buildCombs(const Voices& voices, const LatticeShape& shape, double sampleRate,
                CombTable& out) noexcept PV_NONBLOCKING {
    const int count = std::clamp(voices.count, 0, kMaxVoices);
    out.count = count;
    const double weight = count > 0 ? 1.0 / std::sqrt(static_cast<double>(count)) : 0.0;
    for (int v = 0; v < count; ++v) {
        const Voice& voice = voices.voice[static_cast<std::size_t>(v)];
        auto& c = out.voice[static_cast<std::size_t>(v)];
        const double ring = modeT60Seconds(voice.hz, shape.decayMs, shape.damp);
        c.loop = combLoop(voice.hz, shape.frozen ? kFreezeT60Seconds : ring, shape.damp, sampleRate);
        // Its level from the ring it had before Freeze held it.
        const double f0 = std::clamp(voice.hz, sampleRate / 8000.0, 0.35 * sampleRate);
        const double loudness = combLoudness(std::pow(10.0, -3.0 / (f0 * ring)));
        const double side = std::clamp(2.0 * shape.width * static_cast<double>(voice.side), -1.0, 1.0);
        const PanGains pan = panGains(spunPan(side, v * kMaxPartials, shape.spin, shape.spinCycles));
        c.gainL = kExcite * weight * loudness * pan.left;
        c.gainR = kExcite * weight * loudness * pan.right;
    }
}

void combBankResponse(const CombTable& table, double hz, double sampleRate, std::complex<double>& left,
                      std::complex<double>& right) noexcept {
    left = right = {};
    for (int v = 0; v < std::clamp(table.count, 0, kMaxVoices); ++v) {
        const auto& c = table.voice[static_cast<std::size_t>(v)];
        const auto h = combResponse(c.loop, hz, sampleRate);
        left += c.gainL * h;
        right += c.gainR * h;
    }
}

double vocoderBandHz(int band, int count, double sampleRate) noexcept PV_NONBLOCKING {
    const double top = std::min(kVocoderHighHz, 0.45 * std::max(sampleRate, 8000.0));
    const int n = std::clamp(count, 2, kMaxVocoderBands);
    const double u = static_cast<double>(std::clamp(band, 0, n - 1)) / static_cast<double>(n - 1);
    return kVocoderLowHz * std::pow(top / kVocoderLowHz, u);
}

double vocoderBandWeight(int band, int count, double hz, double sampleRate) noexcept PV_NONBLOCKING {
    const double top = std::min(kVocoderHighHz, 0.45 * std::max(sampleRate, 8000.0));
    const int n = std::clamp(count, 2, kMaxVocoderBands);
    const double u =
        std::log2(std::max(hz, 1.0) / kVocoderLowHz) / std::log2(top / kVocoderLowHz) * static_cast<double>(n - 1);
    if (u <= 0.0)
        return band == 0 ? 1.0 : 0.0;
    if (u >= static_cast<double>(n - 1))
        return band == n - 1 ? 1.0 : 0.0;
    const double lo = std::floor(u);
    const double frac = u - lo;
    if (band == static_cast<int>(lo))
        return 1.0 - frac;
    if (band == static_cast<int>(lo) + 1)
        return frac;
    return 0.0;
}

Formants vowelFormants(double vowel, double sizeSt, double sampleRate) noexcept PV_NONBLOCKING {
    // A, E, I, O, U: Peterson and Barney's averages for an adult voice.
    static constexpr std::array<std::array<double, 3>, 5> kHz{{{730.0, 1090.0, 2440.0},
                                                               {530.0, 1840.0, 2480.0},
                                                               {270.0, 2290.0, 3010.0},
                                                               {570.0, 840.0, 2410.0},
                                                               {300.0, 870.0, 2240.0}}};
    static constexpr std::array<double, 3> kQ{6.0, 9.0, 12.0};
    static constexpr std::array<double, 3> kGain{1.0, 0.5, 0.25};
    const double v = std::clamp(vowel, 0.0, 4.0);
    const int i = std::min(static_cast<int>(std::floor(v)), 3);
    const double t = v - static_cast<double>(i);
    const double scale = std::exp2(std::clamp(sizeSt, -24.0, 24.0) / 12.0);
    const double top = 0.45 * std::max(sampleRate, 8000.0);
    Formants f{};
    for (std::size_t k = 0; k < 3; ++k) {
        const double a = std::log(kHz[static_cast<std::size_t>(i)][k]);
        const double b = std::log(kHz[static_cast<std::size_t>(i + 1)][k]);
        f[k].hz = std::min(std::exp(a + (b - a) * t) * scale, top);
        f[k].q = kQ[k];
        f[k].gain = kGain[k];
    }
    return f;
}

std::complex<double> formantResponse(const Formants& formants, double hz, double sampleRate) noexcept {
    const double fs = std::max(sampleRate, 8000.0);
    const double tf = std::tan(kPi * std::min(hz, 0.4999999 * fs) / fs);
    std::complex<double> sum{};
    for (const auto& f : formants) {
        const std::complex<double> s{0.0, tf / std::tan(kPi * f.hz / fs)};
        const double k = 1.0 / f.q;
        sum += f.gain * k * s / (s * s + k * s + 1.0);
    }
    return sum;
}

std::string vowelName(double vowel) {
    static constexpr std::array<const char*, 5> kNames{"A", "E", "I", "O", "U"};
    const double v = std::clamp(vowel, 0.0, 4.0);
    const int i = std::min(static_cast<int>(std::floor(v)), 3);
    const double t = v - static_cast<double>(i);
    const int pct = static_cast<int>(std::lround(t * 100.0));
    if (pct == 0)
        return kNames[static_cast<std::size_t>(i)];
    if (pct == 100)
        return kNames[static_cast<std::size_t>(i + 1)];
    char buf[24];
    std::snprintf(buf, sizeof buf, "%s-%s %d%%", kNames[static_cast<std::size_t>(i)],
                  kNames[static_cast<std::size_t>(i + 1)], pct);
    return buf;
}

namespace {
std::complex<double> butterworthS(double hz, double cutoff, double sampleRate) {
    const double fs = std::max(sampleRate, 8000.0);
    const double ratio =
        std::tan(kPi * std::min(hz, 0.4999999 * fs) / fs) / std::tan(kPi * std::clamp(cutoff, 1.0, 0.49 * fs) / fs);
    return {0.0, ratio};
}
} // namespace

std::complex<double> crossoverLow(double hz, double cutoff, double sampleRate) noexcept {
    const auto s = butterworthS(hz, cutoff, sampleRate);
    const auto b = 1.0 / (s * s + std::numbers::sqrt2 * s + 1.0);
    return b * b;
}

std::complex<double> crossoverHigh(double hz, double cutoff, double sampleRate) noexcept {
    const auto s = butterworthS(hz, cutoff, sampleRate);
    const auto b = s * s / (s * s + std::numbers::sqrt2 * s + 1.0);
    return b * b;
}

int barkBandOf(double hz) noexcept PV_NONBLOCKING {
    for (int b = 0; b < kBarkBands; ++b)
        if (hz < kBarkEdges[static_cast<std::size_t>(b + 1)])
            return b;
    return kBarkBands - 1;
}

std::complex<double> combTameResponse(double focusHz, double select, double cutDb, double hz,
                                      double sampleRate) noexcept {
    const auto c = hba::dsp::BiquadCoefs::peak(focusHz, combTameQ(select), -cutDb, sampleRate);
    const auto zi = 1.0 / zAt(hz, sampleRate);
    return (c.b0 + c.b1 * zi + c.b2 * zi * zi) / (1.0 + c.a1 * zi + c.a2 * zi * zi);
}

} // namespace pv

namespace pv {

double combTameGain(double focusHz, double select, double cutDb, double hz, double sampleRate) noexcept PV_NONBLOCKING {
    const auto c = hba::dsp::BiquadCoefs::peak(focusHz, combTameQ(select), -cutDb, sampleRate);
    const double w = 2.0 * std::numbers::pi * hz / std::max(sampleRate, 8000.0);
    const double c1 = std::cos(w), c2 = std::cos(2.0 * w), s1 = std::sin(w), s2 = std::sin(2.0 * w);
    const double nr = c.b0 + c.b1 * c1 + c.b2 * c2, ni = -(c.b1 * s1 + c.b2 * s2);
    const double dr = 1.0 + c.a1 * c1 + c.a2 * c2, di = -(c.a1 * s1 + c.a2 * s2);
    return std::sqrt((nr * nr + ni * ni) / std::max(dr * dr + di * di, 1.0e-30));
}

} // namespace pv

namespace pv {

void hannBinKernel(double bin, double fractionalBin, int fftSize, double& re, double& im) noexcept PV_NONBLOCKING {
    const double n = static_cast<double>(std::max(fftSize, 8));
    double d = bin - fractionalBin;
    // The closed form divides by d, d - 1 and d + 1: a whole-bin offset is read a hair away (1e-6 of a bin).
    const double nearest = std::round(d);
    if (std::abs(d - nearest) < 1.0e-6)
        d = nearest + 1.0e-6;
    const double pi = 3.14159265358979323846;
    const double theta = pi * (n - 1.0) / n;
    // [0.5 / d + 0.25 e^{j theta} / (d - 1) + 0.25 e^{-j theta} / (d + 1)]
    const double ct = std::cos(theta), st = std::sin(theta);
    const double sumRe = 0.5 / d + 0.25 * ct / (d - 1.0) + 0.25 * ct / (d + 1.0);
    const double sumIm = 0.25 * st / (d - 1.0) - 0.25 * st / (d + 1.0);
    // times e^{-j pi d (N - 1) / N} 2 sin(pi d) / pi
    const double scale = 2.0 * std::sin(pi * d) / pi;
    const double ph = -pi * d * (n - 1.0) / n;
    const double pr = std::cos(ph), pi_ = std::sin(ph);
    re = scale * (pr * sumRe - pi_ * sumIm);
    im = scale * (pr * sumIm + pi_ * sumRe);
}

} // namespace pv
