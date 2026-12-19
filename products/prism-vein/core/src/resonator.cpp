// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pv/resonator.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <cstdio>
#include <limits>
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

double partialRatio(Series series, int n, double stretch) noexcept HBA_NONBLOCKING {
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

LatticeShape latticeShape(const Params& p, double spinCycles) noexcept HBA_NONBLOCKING {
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
                ModeTable& out) noexcept HBA_NONBLOCKING {
    const double fs = std::max(sampleRate, 8000.0);
    const int count = std::clamp(voices.count, 0, kMaxVoices);
    out.count = count * kMaxPartials;
    const double weight = count > 0 ? 1.0 / std::sqrt(static_cast<double>(count)) : 0.0;
    std::array<double, kMaxPartials> ratios{};
    std::array<double, kMaxPartials> fades{};
    std::array<double, kMaxPartials> pGains{};
    for (int n = 1; n <= kMaxPartials; ++n) {
        const auto idx = static_cast<std::size_t>(n - 1);
        const double r = partialRatio(shape.series, n, shape.stretch);
        const double f = partialFade(n, shape.partials);
        ratios[idx] = r;
        fades[idx] = f;
        pGains[idx] = f > 0.0 ? (kExcite * weight * partialGain(r, shape.tiltDb) * f) : 0.0;
    }
    const double maxHz = kModeTopRatio * fs;
    const double invFs = 1.0 / fs;
    for (int v = 0; v < count; ++v) {
        const Voice& voice = voices.voice[static_cast<std::size_t>(v)];
        for (int n = 1; n <= kMaxPartials; ++n) {
            const auto pIdx = static_cast<std::size_t>(n - 1);
            const int slot = v * kMaxPartials + (n - 1);
            Mode& m = out.mode[static_cast<std::size_t>(slot)];
            m.voice = v;
            m.partial = n;
            m.hz = voice.hz * ratios[pIdx];
            if (m.hz >= maxHz || m.hz < 20.0 || fades[pIdx] <= 0.0) {
                m.hz = std::clamp(m.hz, 20.0, maxHz);
                m.g = 0.1;
                m.k = m.kOut = 1.0;
                m.gainL = m.gainR = 0.0;
                continue;
            }
            const double ring = modeT60Seconds(m.hz, shape.decayMs, shape.damp);
            m.g = std::tan(kPi * m.hz * invFs);
            m.kOut = svfKForT60WithG(m.g, ring, fs);
            const double catchAmount = shape.frozen ? 1.0 : voice.pressure * voice.pressure;
            m.k = m.kOut;
            if (catchAmount > 0.0)
                m.k = std::lerp(m.kOut, svfKForT60WithG(m.g, kFreezeT60Seconds, fs), catchAmount);
            // Slide scans by partial number, so the same gesture plays the bar and bell series too.
            double focus = 1.0;
            if (voice.slide > 0.0) {
                const double centre = 1.0 + voice.slide * (std::min(8.0, shape.partials) - 1.0);
                const double delta = (static_cast<double>(n) - centre) / (0.55 + 0.08 * centre);
                focus += voice.slide * (3.5 / (1.0 + delta * delta) - 0.68);
            } else if (voice.slide < 0.0) {
                focus = std::exp2(voice.slide * static_cast<double>(n - 1));
            }
            const double gain = pGains[pIdx] * modeLoudness(ring) * voice.level * focus * (1.0 + voice.pressure);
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

namespace {

constexpr double kCombMinDelay = 2.0;
constexpr double kCombMaxDelay = 8180.0;

// A Butterworth high-pass (the cookbook's at Q 1/sqrt 2) from t = tan(pi fc / fs): cos and sin of 2 pi fc / fs are
// (1 - t^2) / (1 + t^2) and 2 t / (1 + t^2).
hba::dsp::BiquadCoefs butterworthHighPass(double t) noexcept HBA_NONBLOCKING {
    const double t2 = t * t;
    const double c = (1.0 - t2) / (1.0 + t2);
    const double alpha = std::numbers::sqrt2 * t / (1.0 + t2);
    const double inv = 1.0 / (1.0 + alpha);
    return {0.5 * (1.0 + c) * inv, -(1.0 + c) * inv, 0.5 * (1.0 + c) * inv, -2.0 * c * inv, (1.0 - alpha) * inv};
}

std::complex<double> biquadAt(const hba::dsp::BiquadCoefs& c, std::complex<double> zi) noexcept HBA_NONBLOCKING {
    return (c.b0 + zi * (c.b1 + zi * c.b2)) / (1.0 + zi * (c.a1 + zi * c.a2));
}

// The loop's filters at z^-1 = `zi`, its whole samples of delay aside.
std::complex<double> combFilters(const CombLoop& loop, std::complex<double> zi) noexcept HBA_NONBLOCKING {
    const double frac = loop.delay - std::floor(loop.delay);
    return biquadAt(loop.highPass, zi) * (loop.lpCoef / (1.0 - (1.0 - loop.lpCoef) * zi)) * ((1.0 - frac) + frac * zi);
}

// The loop's group delay at w (radians per sample), in samples.
double combGroupDelay(const CombLoop& loop, double w) noexcept HBA_NONBLOCKING {
    constexpr double kStep = 1.0e-4;
    const auto above = combFilters(loop, std::polar(1.0, -w * (1.0 + kStep)));
    const auto below = combFilters(loop, std::polar(1.0, -w * (1.0 - kStep)));
    return std::floor(loop.delay) - std::arg(above / below) / (2.0 * kStep * w);
}

} // namespace

std::complex<double> combLoopFilter(const CombLoop& loop, double hz, double sampleRate) noexcept {
    const double w = 2.0 * kPi * hz / sampleRate;
    return combFilters(loop, std::polar(1.0, -w)) * std::polar(1.0, -w * std::floor(loop.delay));
}

CombLoop combTuning(double noteHz, double damp, double sampleRate) noexcept HBA_NONBLOCKING {
    const double fs = std::max(sampleRate, 8000.0);
    CombLoop loop;
    loop.noteHz = noteHz;
    loop.damp = damp;
    loop.sampleRate = sampleRate;
    loop.lpCoef = 1.0 - std::exp(-2.0 * kPi * combDampHz(damp, fs) / fs);
    const double f0 = std::clamp(noteHz, fs / 8000.0, 0.35 * fs);
    const double w0 = 2.0 * kPi * f0 / fs;
    const auto zi = std::polar(1.0, -w0);
    const double q = 1.0 - loop.lpCoef;
    const double cosW = std::cos(w0);
    const double halfSin2 = 0.5 * std::sin(w0) * std::sin(w0);
    const double tanNote = std::tan(0.5 * w0);
    const double tanFloor = std::tan(0.5 * w0 * kCombHighPassFloor);
    const double damping = q / (1.0 - 2.0 * q * cosW + q * q);
    // The high-pass for a delay (its fraction sets the interpolation's droop), then the loop's phase error at the
    // note. At the corner the high-pass's rise per log frequency, 4 X / (1 + X) w0 / sin w0 with
    // X = (tan(pi fc / fs) / tan(w0 / 2))^4, matches the damping's and the interpolation's fall there, so the loop's
    // gain peaks at the note.
    double tanCorner = tanFloor;
    const auto phaseError = [&](double delay) {
        loop.delay = delay;
        const double frac = delay - std::floor(delay);
        const double droop = frac * (1.0 - frac);
        const double rise = std::min(0.999, halfSin2 * (damping + droop / (1.0 - 2.0 * droop * (1.0 - cosW))));
        tanCorner = rise > 0.0 ? std::max(tanNote * std::sqrt(std::sqrt(rise / (1.0 - rise))), tanFloor) : tanFloor;
        loop.highPass = butterworthHighPass(tanCorner);
        return wrapPi(std::arg(combFilters(loop, zi)) - w0 * std::floor(delay));
    };
    constexpr double kInTune = 1.0e-7;
    double delay = fs / f0;
    double error = phaseError(delay);
    for (int i = 0; i < 6 && std::abs(error) >= kInTune; ++i) {
        delay = std::clamp(delay + error / w0, kCombMinDelay, kCombMaxDelay);
        error = phaseError(delay);
    }
    // Where the high-pass's turn with the fraction outpaces those steps (the top notes), bracket the root within two
    // samples and close in on it (Illinois).
    if (std::abs(error) >= kInTune) {
        constexpr double kStep = 0.125;
        double lo = 0.0, hi = 0.0, errorLo = 0.0, errorHi = 0.0;
        bool found = false;
        for (int k = 1; k <= 16 && !found; ++k)
            for (const double start : {delay - kStep * k, delay + kStep * (k - 1)}) {
                const double end = start + kStep;
                if (start < kCombMinDelay || end > kCombMaxDelay)
                    continue;
                const double a = phaseError(start), b = phaseError(end);
                if (a > 0.0 && b <= 0.0 && a < 2.0 && b > -2.0) {
                    lo = start;
                    hi = end;
                    errorLo = a;
                    errorHi = b;
                    found = true;
                    break;
                }
            }
        if (found) {
            int side = 0;
            for (int i = 0; i < 40; ++i) {
                delay = (lo * errorHi - hi * errorLo) / (errorHi - errorLo);
                error = phaseError(delay);
                if (std::abs(error) < kInTune || hi - lo < 1.0e-9)
                    break;
                if (error > 0.0) {
                    lo = delay;
                    errorLo = error;
                    if (side == 1)
                        errorHi *= 0.5;
                    side = 1;
                } else {
                    hi = delay;
                    errorHi = error;
                    if (side == -1)
                        errorLo *= 0.5;
                    side = -1;
                }
            }
        }
    }
    (void)phaseError(delay);
    loop.highPassHz = std::atan(tanCorner) * fs / kPi;
    loop.gainAtNote = std::abs(combFilters(loop, zi));
    loop.roundTrip = std::max(combGroupDelay(loop, w0), 1.0);
    return loop;
}

void setCombDecay(CombLoop& loop, double t60) noexcept HBA_NONBLOCKING {
    loop.t60 = std::max(t60, 1.0e-3);
    const double perTrip = std::pow(10.0, -3.0 * loop.roundTrip / (std::max(loop.sampleRate, 8000.0) * loop.t60));
    loop.feedback = perTrip / std::max(loop.gainAtNote, 1.0e-9);
}

CombLoop combLoop(double noteHz, double t60, double damp, double sampleRate) noexcept HBA_NONBLOCKING {
    CombLoop loop = combTuning(noteHz, damp, sampleRate);
    setCombDecay(loop, t60);
    return loop;
}

double combRingSeconds(const CombLoop& loop, double hz, double sampleRate) noexcept {
    const double fs = std::max(sampleRate, 8000.0);
    const double w = 2.0 * kPi * std::clamp(hz, 1.0, 0.4999 * fs) / fs;
    const double gain = loop.feedback * std::abs(combFilters(loop, std::polar(1.0, -w)));
    if (gain >= 1.0)
        return std::numeric_limits<double>::infinity();
    return -3.0 * std::max(combGroupDelay(loop, w), 1.0) / (fs * std::log10(std::max(gain, 1.0e-300)));
}

std::complex<double> combResponse(const CombLoop& loop, double hz, double sampleRate) noexcept {
    const auto a = combLoopFilter(loop, hz, sampleRate);
    return a / (1.0 - loop.feedback * a);
}

void buildCombs(const Voices& voices, const LatticeShape& shape, double sampleRate,
                CombTable& out) noexcept HBA_NONBLOCKING {
    const int count = std::clamp(voices.count, 0, kMaxVoices);
    out.count = count;
    const double weight = count > 0 ? 1.0 / std::sqrt(static_cast<double>(count)) : 0.0;
    for (int v = 0; v < count; ++v) {
        const Voice& voice = voices.voice[static_cast<std::size_t>(v)];
        auto& c = out.voice[static_cast<std::size_t>(v)];
        const double ring = modeT60Seconds(voice.hz, shape.decayMs, shape.damp);
        // The tuning is kept while its note, Damp and rate hold (the table is rebuilt every control block).
        const double damp = std::clamp(shape.damp - 0.75 * voice.slide, 0.0, 1.0);
        if (c.loop.noteHz != voice.hz || c.loop.damp != damp || c.loop.sampleRate != sampleRate)
            c.loop = combTuning(voice.hz, damp, sampleRate);
        const double decay = ring + voice.pressure * voice.pressure * (std::max(8.0, ring) - ring);
        setCombDecay(c.loop, shape.frozen ? kFreezeT60Seconds : decay);
        // Its level from the ring it had before Freeze held it.
        const double f0 = std::clamp(voice.hz, sampleRate / 8000.0, 0.35 * sampleRate);
        const double loudness = combLoudness(std::pow(10.0, -3.0 / (f0 * ring)));
        const double side = std::clamp(2.0 * shape.width * static_cast<double>(voice.side), -1.0, 1.0);
        const PanGains pan = panGains(spunPan(side, v * kMaxPartials, shape.spin, shape.spinCycles));
        c.gainL = kExcite * weight * loudness * pan.left * voice.level;
        c.gainR = kExcite * weight * loudness * pan.right * voice.level;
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

double vocoderBandHz(int band, int count, double sampleRate) noexcept HBA_NONBLOCKING {
    const double top = std::min(kVocoderHighHz, 0.45 * std::max(sampleRate, 8000.0));
    const int n = std::clamp(count, 2, kMaxVocoderBands);
    const double u = static_cast<double>(std::clamp(band, 0, n - 1)) / static_cast<double>(n - 1);
    return kVocoderLowHz * std::pow(top / kVocoderLowHz, u);
}

double vocoderBandWeight(int band, int count, double hz, double sampleRate) noexcept HBA_NONBLOCKING {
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

Formants vowelFormants(double vowel, double sizeSt, double sampleRate) noexcept HBA_NONBLOCKING {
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

std::complex<double> crossoverLow(double hz, double cutoff, double sampleRate) noexcept {
    return hba::dsp::response::lr4Lp(hz, cutoff, sampleRate);
}

std::complex<double> crossoverHigh(double hz, double cutoff, double sampleRate) noexcept {
    return hba::dsp::response::lr4Hp(hz, cutoff, sampleRate);
}

int barkBandOf(double hz) noexcept HBA_NONBLOCKING {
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

double combTameGain(const hba::dsp::BiquadCoefs& c, double hz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double w = 2.0 * std::numbers::pi * hz / std::max(sampleRate, 8000.0);
    const double c1 = std::cos(w), c2 = std::cos(2.0 * w), s1 = std::sin(w), s2 = std::sin(2.0 * w);
    const double nr = c.b0 + c.b1 * c1 + c.b2 * c2, ni = -(c.b1 * s1 + c.b2 * s2);
    const double dr = 1.0 + c.a1 * c1 + c.a2 * c2, di = -(c.a1 * s1 + c.a2 * s2);
    return std::sqrt((nr * nr + ni * ni) / std::max(dr * dr + di * di, 1.0e-30));
}

double combTameGain(double focusHz, double select, double cutDb, double hz,
                    double sampleRate) noexcept HBA_NONBLOCKING {
    return combTameGain(hba::dsp::BiquadCoefs::peak(focusHz, combTameQ(select), -cutDb, sampleRate), hz, sampleRate);
}

} // namespace pv

namespace pv {

void hannBinKernel(double bin, double fractionalBin, int fftSize, double& re, double& im) noexcept HBA_NONBLOCKING {
    const double n = static_cast<double>(std::max(fftSize, 8));
    double d = bin - fractionalBin;
    // The closed form divides by d, d - 1 and d + 1: a whole-bin offset is read a hair away (1e-6 of a bin).
    const double nearest = std::round(d);
    if (std::abs(d - nearest) < 1.0e-6)
        d = nearest + 1.0e-6;
    const double theta = hba::dsp::kPi * (n - 1.0) / n;
    // [0.5 / d + 0.25 e^{j theta} / (d - 1) + 0.25 e^{-j theta} / (d + 1)]
    const double ct = std::cos(theta), st = std::sin(theta);
    const double sumRe = 0.5 / d + 0.25 * ct / (d - 1.0) + 0.25 * ct / (d + 1.0);
    const double sumIm = 0.25 * st / (d - 1.0) - 0.25 * st / (d + 1.0);
    // times e^{-j pi d (N - 1) / N} 2 sin(pi d) / pi
    const double scale = 2.0 * std::sin(hba::dsp::kPi * d) / hba::dsp::kPi;
    const double ph = -hba::dsp::kPi * d * (n - 1.0) / n;
    const double pr = std::cos(ph), pi_ = std::sin(ph);
    re = scale * (pr * sumRe - pi_ * sumIm);
    im = scale * (pr * sumIm + pi_ * sumRe);
}

} // namespace pv
