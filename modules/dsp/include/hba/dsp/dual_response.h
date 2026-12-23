// SPDX-License-Identifier: GPL-3.0-or-later
// Exact analytical small-signal transfer functions for the 10 nonlinear filter topologies and 4 dual routings.
// Shared between UI filter response graphs and PictureTruthTests (measured against hba::dsp::probe to <= 0.05 dB).
#pragma once

#include <hba/dsp/nonblocking.h>
#include <hba/dsp/probe.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <complex>

namespace hba::dsp::dual {

enum class FilterModel : std::uint8_t {
    sineLp24 = 0,
    compLp24 = 1,
    edgeLp24 = 2,
    morph12 = 3,
    diode18 = 4,
    phaseWarp = 5,
    combPos = 6,
    combNeg = 7,
    bp24 = 8,
    hp24 = 9,
    bypass = 10,
    count = 11
};

enum class FilterRouting : std::uint8_t { series = 0, parallel = 1, split = 2, crossFb = 3, count = 4 };

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kTwoPi = 6.28318530717958647692;
inline constexpr int kCombMaxDelay = 32768;

struct FilterSpec {
    FilterModel model = FilterModel::sineLp24;
    double cutoffHz = 3800.0;
    double resonance = 0.24;
    double shape = 0.35;
    bool gainComp = true;
};

// Shared bilinear TPT coefficient g = tan(pi * fc / fs), safely capped below Nyquist.
inline double filterTptG(double cutoffHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sampleRate);
    const double fc = std::clamp(cutoffHz, 15.0, 0.45 * fs);
    return std::tan(kPi * fc / fs);
}

// 4-pole ladder feedback k in [0, 3.85] with smooth musical taper.
inline double ladderFeedbackK(FilterModel model, double res) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res, 0.0, 1.0);
    const double shaped = r * (0.42 + 0.58 * r);
    if (model == FilterModel::edgeLp24)
        return 3.78 * shaped;
    return 3.85 * shaped;
}

// Quadratic bass-preservation compensation for 4-pole ladders.
inline double ladderInputComp(FilterModel model, double k, bool gainComp) noexcept HBA_NONBLOCKING {
    if (!gainComp)
        return 1.0;
    if (model == FilterModel::compLp24)
        return 1.0 + 0.55 * k;
    return 1.0 + 0.35 * k;
}

// 3-pole Diode 18 dB feedback k in [0, 7.1] (3-pole self-oscillates at k = 8).
inline double diode18FeedbackK(double res) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res, 0.0, 1.0);
    return 7.1 * r * (0.45 + 0.55 * r);
}

// 2-pole SVF damping R = 1 / (2 Q) (self-oscillation threshold at R = 0).
inline double svfDampingR(double res) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res, 0.0, 1.0);
    // Smooth curve from overdamped (R = sqrt(2), Q = 0.35) down to near-self-oscillation (R = 0.035, Q = 14).
    return 0.035 + 1.37921356 * (1.0 - r) * (1.0 - 0.35 * r);
}

// Comb delay in samples and in-loop 1-pole LP damping coefficient a, in [0, 0.82] at 48 kHz.
inline double combDelaySamples(double cutoffHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sampleRate);
    const double hz = std::clamp(cutoffHz, 24.0, 0.25 * fs);
    return std::clamp(fs / hz, 4.0, static_cast<double>(kCombMaxDelay - 4));
}

inline double combFeedbackG(FilterModel model, double res) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res, 0.0, 1.0);
    const double mag = 0.94 * (1.0 - (1.0 - r) * (1.0 - r));
    return (model == FilterModel::combNeg) ? -mag : mag;
}

inline double combDampPole(double shape, double sampleRate = 48000.0) noexcept HBA_NONBLOCKING {
    const double a48 = 0.82 * std::clamp(shape, 0.0, 1.0);
    if (a48 <= 1.0e-6)
        return 0.0;
    return std::pow(a48, 48000.0 / std::max(8000.0, sampleRate));
}

// Exact small-signal complex transfer function H(e^{j*w}) of a single Nitride filter at freqHz.
inline std::complex<double> filterComplex(const FilterSpec& spec, double freqHz,
                                          double sampleRate) noexcept HBA_NONBLOCKING {
    using C = std::complex<double>;
    const double fs = std::max(8000.0, sampleRate);
    if (spec.model == FilterModel::bypass)
        return C{1.0, 0.0};

    const double w = kTwoPi * std::clamp(freqHz, 0.0, 0.499 * fs) / fs;
    const double tanHalfW = std::tan(0.5 * w);
    const double g = filterTptG(spec.cutoffHz, fs);

    // Bilinear TPT integrator H_int(e^{jw}) = g / (j * tan(w/2)), so 1-pole LP = g / (g + j*tan(w/2)).
    const C s{0.0, tanHalfW};
    const C lp1 = g / (g + s);
    const C hp1 = s / (g + s);

    switch (spec.model) {
    case FilterModel::sineLp24:
    case FilterModel::compLp24:
    case FilterModel::edgeLp24: {
        const double k = ladderFeedbackK(spec.model, spec.resonance);
        const double comp = ladderInputComp(spec.model, k, spec.gainComp);
        const C lp2 = lp1 * lp1;
        const C lp4 = lp2 * lp2;
        if (spec.model == FilterModel::edgeLp24) {
            // Subtle crisp presence shelf characteristic of classic digital 24 dB filters.
            const double edgeBoost = 1.0 + 0.14 * std::clamp(spec.shape, 0.0, 1.0);
            const C num = (lp4 + (edgeBoost - 1.0) * (lp2 - lp4)) * comp;
            return num / (1.0 + k * lp4);
        }
        return (comp * lp4) / (1.0 + k * lp4);
    }

    case FilterModel::diode18: {
        const double k = diode18FeedbackK(spec.resonance);
        const double comp = spec.gainComp ? (1.0 + 0.16 * k) : 1.0;
        const C lp3 = lp1 * lp1 * lp1;
        return (comp * lp3) / (1.0 + k * lp3);
    }

    case FilterModel::morph12: {
        const double R = svfDampingR(spec.resonance);
        const C denom = (g * g) + (2.0 * R * g) * s + (s * s);
        const C lp = (g * g) / denom;
        const C hp = (s * s) / denom;
        // Continuous Morph: 0 = LP, 0.5 = Notch (LP + HP), 1.0 = HP.
        const double m = std::clamp(spec.shape, 0.0, 1.0);
        if (m <= 0.5) {
            const double t = m * 2.0; // 0 -> LP, 1 -> LP + HP (Notch)
            return lp + t * hp;
        }
        const double t = (m - 0.5) * 2.0; // 0 -> LP + HP (Notch), 1 -> HP
        return (1.0 - t) * lp + hp;
    }

    case FilterModel::phaseWarp: {
        // 6-stage cascaded TPT 1st-order allpass H_ap = (g - s) / (g + s) with resonant feedback.
        const C ap1 = (g - s) / (g + s);
        const C ap2 = ap1 * ap1;
        const C ap6 = ap2 * ap2 * ap2;
        const double fb = 0.84 * std::clamp(spec.resonance, 0.0, 1.0);
        const double wet = 0.5 + 0.5 * std::clamp(spec.shape, 0.0, 1.0);
        // Exact closed-loop transfer: y = dry*(1 - 0.5*wet) + 0.5*wet * ap6 / (1 + fb * ap6)
        const C loop = ap6 / (1.0 + fb * ap6);
        return (1.0 - 0.5 * wet) + 0.5 * wet * loop;
    }

    case FilterModel::combPos:
    case FilterModel::combNeg: {
        const double D = combDelaySamples(spec.cutoffHz, fs);
        const double fb = combFeedbackG(spec.model, spec.resonance);
        const double a = combDampPole(spec.shape, fs);
        const C zInv{std::cos(w), -std::sin(w)};
        // Exact in-loop 1-pole LP: (1 - a) / (1 - a*z^-1)
        const C lp = (1.0 - a) / (1.0 - a * zInv);
        // Exact 2-tap linear fractional delay response matching engine CombDelay: (1-f)*z^-di + f*z^-(di+1)
        const int di = static_cast<int>(std::floor(D));
        const double frac = D - static_cast<double>(di);
        const C zDi{std::cos(w * static_cast<double>(di)), -std::sin(w * static_cast<double>(di))};
        const C zDi1{std::cos(w * static_cast<double>(di + 1)), -std::sin(w * static_cast<double>(di + 1))};
        const C delayResp = (1.0 - frac) * zDi + frac * zDi1;
        // Normalised comb gain so peak resonance stays musical across feedback settings.
        const double inGain = 1.0 - 0.45 * std::abs(fb);
        return inGain / (1.0 - fb * lp * delayResp);
    }

    case FilterModel::bp24: {
        // Two cascaded 2-pole SVF bandpasses (24 dB/oct skirts).
        const double R = 0.14 + 1.27421356 * (1.0 - std::clamp(spec.resonance, 0.0, 1.0));
        const C denom = (g * g) + (2.0 * R * g) * s + (s * s);
        const C bp1 = (2.0 * R * g * s) / denom;
        return bp1 * bp1;
    }

    case FilterModel::hp24: {
        const double k = ladderFeedbackK(FilterModel::compLp24, spec.resonance);
        const double comp = spec.gainComp ? (1.0 + 0.30 * k) : 1.0;
        const C hp2 = hp1 * hp1;
        const C hp4 = hp2 * hp2;
        return (comp * hp4) / (1.0 + k * hp4);
    }

    case FilterModel::bypass:
    case FilterModel::count:
    default:
        return C{1.0, 0.0};
    }
}

// Exact composite response of Filter 1 + Filter 2 for the active routing (small-signal linear regime).
inline std::complex<double> dualFilterComplex(const FilterSpec& f1, const FilterSpec& f2, FilterRouting routing,
                                              double balance, double freqHz,
                                              double sampleRate) noexcept HBA_NONBLOCKING {
    const auto h1 = filterComplex(f1, freqHz, sampleRate);
    if (f2.model == FilterModel::bypass)
        return h1;
    const auto h2 = filterComplex(f2, freqHz, sampleRate);
    const double share2 = std::clamp(0.5 * (balance + 1.0), 0.0, 1.0);
    const double share1 = 1.0 - share2;

    switch (routing) {
    case FilterRouting::series:
        return h1 * h2;
    case FilterRouting::parallel:
    case FilterRouting::split:
        return share1 * h1 + share2 * h2;
    case FilterRouting::crossFb: {
        // Gentle negative cross-coupling from F2 back to F1 input with the exact 1-sample feedback delay z^-1.
        const double fs = std::max(8000.0, sampleRate);
        const double w = kTwoPi * std::clamp(freqHz, 0.0, 0.499 * fs) / fs;
        const std::complex<double> zInv{std::cos(w), -std::sin(w)};
        const double kCross = 0.32 * std::abs(balance);
        const auto hSeries = h1 * h2;
        return hSeries / (1.0 + kCross * zInv * hSeries);
    }
    case FilterRouting::count:
    default:
        return h1 * h2;
    }
}

inline double complexToDb(std::complex<double> h) noexcept HBA_NONBLOCKING {
    const double mag = std::abs(h);
    return 20.0 * std::log10(std::max(1.0e-6, mag));
}

inline double filterMagnitudeDb(const FilterSpec& spec, double freqHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return complexToDb(filterComplex(spec, freqHz, sampleRate));
}

inline double dualFilterMagnitudeDb(const FilterSpec& f1, const FilterSpec& f2, FilterRouting routing, double balance,
                                    double freqHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return complexToDb(dualFilterComplex(f1, f2, routing, balance, freqHz, sampleRate));
}

// How many points a picture draws one of these responses with, and what separates two of them, as a ratio of
// frequencies, on a log axis from lowHz to highHz.
inline constexpr int kPicturePoints = 512;
inline double pictureStep(double lowHz, double highHz) noexcept HBA_NONBLOCKING {
    return std::pow(highHz / lowHz, 1.0 / (kPicturePoints - 1));
}

// Where a picture whose points are `step` apart reads the filter at freqHz. A comb's teeth stand closer than the
// points towards the top of a log axis and are narrower than them, so a point reads the crest of the tooth it covers.
// The loop is in phase with itself there. Every other model is read where it is asked.
inline double pictureHz(const FilterSpec& spec, double freqHz, double step,
                        double sampleRate) noexcept HBA_NONBLOCKING {
    if (spec.model != FilterModel::combPos && spec.model != FilterModel::combNeg)
        return freqHz;
    const double fs = std::max(8000.0, sampleRate);
    const double w = kTwoPi * freqHz / fs;
    const double D = combDelaySamples(spec.cutoffHz, fs);
    const double a = combDampPole(spec.shape, fs);
    const double whole = std::floor(D), frac = D - whole;
    const double lag = w * whole + std::atan2(frac * std::sin(w), 1.0 - frac + frac * std::cos(w)) +
                       std::atan2(a * std::sin(w), 1.0 - a * std::cos(w));
    const double lagPerW = D + (a * std::cos(w) - a * a) / (1.0 - 2.0 * a * std::cos(w) + a * a);
    const double half = spec.model == FilterModel::combNeg ? 0.5 : 0.0;
    const double inPhase = kTwoPi * (std::round(lag / kTwoPi - half) + half);
    const double crest = freqHz + (inPhase - lag) / lagPerW * fs / kTwoPi;
    const double reach = std::sqrt(step);
    return crest > freqHz / reach && crest < freqHz * reach && crest < 0.499 * fs ? crest : freqHz;
}

inline double pictureDb(const FilterSpec& spec, double freqHz, double step,
                        double sampleRate) noexcept HBA_NONBLOCKING {
    return filterMagnitudeDb(spec, pictureHz(spec, freqHz, step, sampleRate), sampleRate);
}

// Both filters together: the higher of the two where each has a tooth of its own.
inline double dualPictureDb(const FilterSpec& f1, const FilterSpec& f2, FilterRouting routing, double balance,
                            double freqHz, double step, double sampleRate) noexcept HBA_NONBLOCKING {
    const double hz1 = pictureHz(f1, freqHz, step, sampleRate), hz2 = pictureHz(f2, freqHz, step, sampleRate);
    const double at1 = dualFilterMagnitudeDb(f1, f2, routing, balance, hz1, sampleRate);
    return hz2 == hz1 ? at1 : std::max(at1, dualFilterMagnitudeDb(f1, f2, routing, balance, hz2, sampleRate));
}

} // namespace hba::dsp::dual
