// SPDX-License-Identifier: GPL-3.0-or-later
// Trapezoidal (TPT) state-variable filter after Andrew Simper, Cytomic,
// "Linear trap optimised 2".
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace hba::dsp {

// make() clamps the cutoff to 0.001 Hz .. 0.49 fs and floors Q at 1e-6; non-finite arguments fall back to
// safe values, so the result is always usable.
struct SvfCoefs {
    double g = 0.0;  // tan(pi f / fs)
    double k = 1.0;  // 1 / Q
    double a1 = 1.0, a2 = 0.0, a3 = 0.0;

    static SvfCoefs fromGK(double g, double k) noexcept HBA_NONBLOCKING {
        SvfCoefs c;
        c.g = g;
        c.k = k;
        c.a1 = 1.0 / (1.0 + g * (g + k));
        c.a2 = g * c.a1;
        c.a3 = g * c.a2;
        return c;
    }
    static double prewarp(double hz, double sampleRate) noexcept HBA_NONBLOCKING {
        const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 1.0) : 48000.0;
        const double safeHz = std::isfinite(hz) ? hz : 1e-3;
        const double f = std::clamp(safeHz, 1e-3, 0.49 * sr);
        return std::tan(kPi * f / sr);
    }
    static SvfCoefs make(double hz, double q, double sampleRate) noexcept HBA_NONBLOCKING {
        const double safeQ = (std::isfinite(q) && q > 1e-6) ? q : 1e-6;
        return fromGK(prewarp(hz, sampleRate), 1.0 / safeQ);
    }
};

inline constexpr double kButterworthQ = 0.70710678118654752440;

// The SVF's outputs mixed: out = m0 x + m1 v1 + m2 v2 (Simper's m0, m1, m2). With D = s^2 + k s + 1 the mix
// plays (m0 s^2 + (m0 k + m1) s + (m0 + m2)) / D, so one state serves every second-order response and a
// morph between them is a line between two mixes.
struct SvfMix {
    double m0 = 0.0, m1 = 0.0, m2 = 1.0;

    static constexpr SvfMix lowpass() noexcept { return {0.0, 0.0, 1.0}; }
    static constexpr SvfMix bandpass(double k) noexcept { return {0.0, k, 0.0}; }
    static constexpr SvfMix highpass(double k) noexcept { return {1.0, -k, -1.0}; }
    static constexpr SvfMix notch(double k) noexcept { return {1.0, -k, 0.0}; }
    static constexpr SvfMix allpass(double k) noexcept { return {1.0, -2.0 * k, 0.0}; }
    // Low minus high: unity either side of the cutoff (turned over above it), 2 Q at it.
    static constexpr SvfMix peak(double k) noexcept { return {-1.0, k, 2.0}; }
    // Low-pass at 0, band-pass at 0.5, high-pass at 1. The band here is the SVF's own (s / D, as tall at the
    // cutoff as the low and the high: Q), and each stretch is an equal-power crossfade, so with the three a
    // quarter turn apart at the cutoff the resonant peak keeps its height, exactly, the whole way across.
    static SvfMix morph(double position, double k) noexcept HBA_NONBLOCKING {
        const double t = 2.0 * std::clamp(position, 0.0, 1.0);
        if (t < 1.0)
            return {0.0, std::sin(0.5 * kPi * t), std::cos(0.5 * kPi * t)};
        const double high = std::sin(0.5 * kPi * (t - 1.0)), band = std::cos(0.5 * kPi * (t - 1.0));
        return {high, band - k * high, -high};
    }
};

struct SvfState {
    double ic1 = 0.0, ic2 = 0.0;

    void reset() noexcept HBA_NONBLOCKING { ic1 = ic2 = 0.0; }

    // Advances one sample; v1 is the band output, v2 the low output.
    void tick(const SvfCoefs& c, double x, double& v1, double& v2) noexcept HBA_NONBLOCKING {
        const double v3 = x - ic2;
        v1 = c.a1 * ic1 + c.a2 * v3;
        v2 = ic2 + c.a2 * ic1 + c.a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
    }
    double lowpass(const SvfCoefs& c, double x) noexcept HBA_NONBLOCKING {
        double v1, v2;
        tick(c, x, v1, v2);
        return v2;
    }
    double highpass(const SvfCoefs& c, double x) noexcept HBA_NONBLOCKING {
        double v1, v2;
        tick(c, x, v1, v2);
        return x - c.k * v1 - v2;
    }
    // Band-pass normalised to unity gain at the centre frequency.
    double bandpass(const SvfCoefs& c, double x) noexcept HBA_NONBLOCKING {
        double v1, v2;
        tick(c, x, v1, v2);
        return c.k * v1;
    }
    double allpass(const SvfCoefs& c, double x) noexcept HBA_NONBLOCKING {
        double v1, v2;
        tick(c, x, v1, v2);
        return x - 2.0 * c.k * v1;
    }
    double notch(const SvfCoefs& c, double x) noexcept HBA_NONBLOCKING {
        double v1, v2;
        tick(c, x, v1, v2);
        return x - c.k * v1;
    }
    // Any second-order response as a mix of the input, the band and the low outputs (see SvfMix).
    double mixed(const SvfCoefs& c, double x, const SvfMix& mix) noexcept HBA_NONBLOCKING {
        double v1, v2;
        tick(c, x, v1, v2);
        return mix.m0 * x + mix.m1 * v1 + mix.m2 * v2;
    }
};

// Soft S1-style inter-stage peak limiter modeling DSP56300 hardware 24-bit S1 saturation
// between cascaded filter sections (unity small-signal slope, smooth saturation near ceiling).
inline double softS1Limit(double x, double ceiling) noexcept HBA_NONBLOCKING {
    return ceiling > 1.0e-6 ? ceiling * std::tanh(x / ceiling) : x;
}

// Cascaded 4-pole (24 dB/oct) TPT SVF with tunable inter-stage soft limiting
// between Stage 1 and Stage 2, modeling fixed-point hardware inter-stage peak warmth.
struct SvfCascade24 {
    SvfState s1{};
    SvfState s2{};

    void reset() noexcept HBA_NONBLOCKING {
        s1.reset();
        s2.reset();
    }

    double lowpass(const SvfCoefs& c, double x, double stageCeiling = 1.4) noexcept HBA_NONBLOCKING {
        const double mid = softS1Limit(s1.lowpass(c, x), stageCeiling);
        return s2.lowpass(c, mid);
    }

    double highpass(const SvfCoefs& c, double x, double stageCeiling = 1.4) noexcept HBA_NONBLOCKING {
        const double mid = softS1Limit(s1.highpass(c, x), stageCeiling);
        return s2.highpass(c, mid);
    }

    // Two unity-gain band-passes: 12 dB/oct either side of the centre.
    double bandpass(const SvfCoefs& c, double x, double stageCeiling = 1.4) noexcept HBA_NONBLOCKING {
        const double mid = softS1Limit(s1.bandpass(c, x), stageCeiling);
        return s2.bandpass(c, mid);
    }
};

// 5-Stage Staggered Multi-Band / Multi-Resonance Filter (inspired by DSP56300 @05DC03).
// Runs 5 staggered ZDF resonant bandpass stages in parallel around the cutoff (0.36x .. 2.55x), summed
// with alternating sign so notches form between the peaks, each S1-limited, with global feedback of the
// output scaled by res01 for liquid talking neuro sweeps.
struct StaggeredFilter5 {
    static constexpr std::array<double, 5> kRatios{0.36, 0.64, 1.00, 1.62, 2.55};
    static constexpr std::array<double, 5> kWeights{0.72, -0.58, 0.92, -0.64, 0.52};
    static constexpr double kSumGain = 0.78; // the five bands
    static constexpr double kBodyLow = 0.35; // the lowest stage's low-pass state
    static constexpr double kBodyDry = 0.25; // the input

    struct Coefs {
        std::array<SvfCoefs, 5> stages{};
        double fb = 0.0;

        static Coefs make(double cutoffHz, double res01, double sampleRate) noexcept HBA_NONBLOCKING {
            const double r = std::clamp(res01, 0.0, 1.0);
            const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
            const double fc = std::clamp(cutoffHz, 40.0, 0.32 * sr);
            const double q = 1.6 + 8.5 * r * r;
            Coefs out{};
            out.fb = 0.42 * r;
            for (std::size_t i = 0; i < 5u; ++i)
                out.stages[i] = SvfCoefs::make(std::clamp(fc * kRatios[i], 30.0, 0.45 * sr), q, sr);
            return out;
        }
    };

    std::array<SvfState, 5> stages{};
    double fbState = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& s : stages)
            s.reset();
        fbState = 0.0;
    }

    double process(double x, const Coefs& c) noexcept HBA_NONBLOCKING {
        const double in = softS1Limit(x - c.fb * fbState, 2.4);

        double sum = 0.0;
        for (std::size_t i = 0; i < 5u; ++i) {
            const double bp = stages[i].bandpass(c.stages[i], in);
            sum += kWeights[i] * softS1Limit(bp, 1.45);
        }
        // Preserve low-end anchor below the staggered peaks so bass lines stay weighty
        const double body = stages[0].ic2 * kBodyLow + kBodyDry * in;
        const double out = softS1Limit(sum * kSumGain + body, 1.8);
        fbState = out;
        return out;
    }

    double process(double x, double cutoffHz, double res01, double sampleRate) noexcept HBA_NONBLOCKING {
        return process(x, Coefs::make(cutoffHz, res01, sampleRate));
    }
};

// Continuous Variable-Slope Filter (6 -> 12 -> 24 -> 36 dB/oct, inspired by VariSlope / XFade).
// Runs a TPT 1-pole tap + 3 cascaded 2-pole ZDF SVFs with S1 inter-stage soft limiting and
// gentle resonant feedback so sweeping slope01 in [0, 1] morphs seamlessly from 1 to 6 poles.
struct VariSlopeFilter {
    struct Coefs {
        double G = 0.0;
        SvfCoefs c1{};
        SvfCoefs c2{};
        SvfCoefs c3{};
        double fb = 0.0;

        static Coefs make(double cutoffHz, double res01, double sampleRate, int mode = 0) noexcept HBA_NONBLOCKING {
            const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
            const double fc = std::clamp(cutoffHz, 24.0, 0.44 * sr);
            const double r = std::clamp(res01, 0.0, 1.0);
            const double g = std::tan(kPi * fc / sr);
            Coefs out{};
            out.G = g / (1.0 + g);
            // Gentle per-stage Q + global feedback yields smooth self-oscillation across all slopes
            out.c1 = SvfCoefs::fromGK(g, 1.0 / (0.707 + 3.4 * r * r));
            out.c2 = SvfCoefs::fromGK(g, 1.0 / (0.707 + 1.8 * r * r));
            out.c3 = SvfCoefs::fromGK(g, 1.0 / (0.707 + 1.2 * r * r));
            out.fb = (mode == 0) ? (0.48 * r * r) : (0.28 * r * r);
            return out;
        }
    };

    double onePoleState = 0.0;
    SvfState s1{};
    SvfState s2{};
    SvfState s3{};
    double fbState = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        onePoleState = 0.0;
        s1.reset();
        s2.reset();
        s3.reset();
        fbState = 0.0;
    }

    // mode: 0 = LP, 1 = HP, 2 = BP
    double process(double x, const Coefs& c, double slope01, int mode = 0) noexcept HBA_NONBLOCKING {
        const double sl = std::clamp(slope01, 0.0, 1.0);
        const double in = softS1Limit(x - c.fb * fbState, 2.2);

        // 1-pole TPT tap (6 dB/oct)
        const double v1 = (in - onePoleState) * c.G;
        const double lp6 = v1 + onePoleState;
        onePoleState = lp6 + v1;
        const double p1 = (mode == 1) ? (in - lp6) : lp6;

        // 2-pole, 4-pole, 6-pole cascaded ZDF SVFs with S1 inter-stage soft limiting
        const auto runStage = [mode](SvfState& st, const SvfCoefs& cf, double sig) noexcept HBA_NONBLOCKING {
            if (mode == 1)
                return st.highpass(cf, sig);
            if (mode == 2)
                return st.bandpass(cf, sig);
            return st.lowpass(cf, sig);
        };

        const double p2 = runStage(s1, c.c1, in);
        const double p4 = runStage(s2, c.c2, softS1Limit(p2, 1.55));
        const double p6 = runStage(s3, c.c3, softS1Limit(p4, 1.55));

        double out = p4;
        const double seg = sl * 3.0;
        if (seg < 1.0) {
            out = p1 + seg * (p2 - p1);
        } else if (seg < 2.0) {
            const double t = seg - 1.0;
            out = p2 + t * (p4 - p2);
        } else {
            const double t = seg - 2.0;
            out = p4 + t * (p6 - p4);
        }

        fbState = softS1Limit(out, 1.8);
        return out;
    }

    double process(double x, double cutoffHz, double res01, double slope01, double sampleRate,
                   int mode = 0) noexcept HBA_NONBLOCKING {
        return process(x, Coefs::make(cutoffHz, res01, sampleRate, mode), slope01, mode);
    }
};

// Three-formant vowel filter: the cutoff walks A, E, I, O, U (120 Hz to 7.68 kHz, an octave and a half a
// vowel) and three unity-gain band-passes sit on the vowel's formants, their Q from the resonance.
struct VowelFilter {
    static constexpr std::array<std::array<double, 3>, 5> kFormants{{
        {730.0, 1090.0, 2440.0},
        {530.0, 1840.0, 2480.0},
        {270.0, 2290.0, 3010.0},
        {570.0, 840.0, 2410.0},
        {300.0, 870.0, 2240.0},
    }};
    static constexpr std::array<double, 3> kGains{0.95, 0.72, 0.42};
    static constexpr double kOutputGain = 0.9;

    // Where the cutoff sits among the five vowels: 0 (A) .. 4 (U).
    static double position(double cutoffHz) noexcept HBA_NONBLOCKING {
        return std::clamp(std::log2(std::max(cutoffHz, 60.0) / 120.0) / 6.0, 0.0, 1.0) * 4.0;
    }

    struct Coefs {
        std::array<SvfCoefs, 3> formants{};

        static Coefs make(double cutoffHz, double res01, double sampleRate) noexcept HBA_NONBLOCKING {
            const double norm = position(cutoffHz);
            const auto v0 = static_cast<std::size_t>(std::min(3.0, std::floor(norm)));
            const std::size_t v1 = std::min(v0 + 1u, std::size_t{4});
            const double frac = norm - static_cast<double>(v0);
            const double q = 3.5 + 9.5 * std::clamp(res01, 0.0, 1.0);
            Coefs out{};
            for (std::size_t i = 0; i < 3u; ++i) {
                const double hz = kFormants[v0][i] + frac * (kFormants[v1][i] - kFormants[v0][i]);
                out.formants[i] = SvfCoefs::make(hz, q, sampleRate);
            }
            return out;
        }
    };

    std::array<SvfState, 3> formants{};

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& s : formants)
            s.reset();
    }

    double process(double x, const Coefs& c) noexcept HBA_NONBLOCKING {
        double sum = 0.0;
        for (std::size_t i = 0; i < 3u; ++i)
            sum += kGains[i] * formants[i].bandpass(c.formants[i], x);
        return sum * kOutputGain;
    }

    double process(double x, double cutoffHz, double res01, double sampleRate) noexcept HBA_NONBLOCKING {
        return process(x, Coefs::make(cutoffHz, res01, sampleRate));
    }
};

}  // namespace hba::dsp
