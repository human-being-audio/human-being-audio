// SPDX-License-Identifier: GPL-3.0-or-later
// Trapezoidal (TPT) state-variable filter after Andrew Simper, Cytomic,
// "Linear trap optimised 2".
#pragma once

#include <hba/dsp/control.h>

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
};

// 5-Stage Staggered Multi-Band / Multi-Resonance Filter (inspired by DSP56300 @05DC03).
// Runs 5 staggered ZDF resonant bandpass stages in parallel around the cutoff (0.36x .. 2.55x), summed
// with alternating sign so notches form between the peaks, each S1-limited, with global feedback of the
// output scaled by res01 for liquid talking neuro sweeps.
struct StaggeredFilter5 {
    struct Coefs {
        std::array<SvfCoefs, 5> stages{};
        double fb = 0.0;

        static Coefs make(double cutoffHz, double res01, double sampleRate) noexcept HBA_NONBLOCKING {
            const double r = std::clamp(res01, 0.0, 1.0);
            const double sr = std::max(sampleRate, 8000.0);
            const double fc = std::clamp(cutoffHz, 40.0, 0.32 * sr);
            constexpr std::array<double, 5> kRatios{0.36, 0.64, 1.00, 1.62, 2.55};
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
        constexpr std::array<double, 5> kWeights{0.72, -0.58, 0.92, -0.64, 0.52};
        const double in = softS1Limit(x - c.fb * fbState, 2.4);

        double sum = 0.0;
        for (std::size_t i = 0; i < 5u; ++i) {
            const double bp = stages[i].bandpass(c.stages[i], in);
            sum += kWeights[i] * softS1Limit(bp, 1.45);
        }
        // Preserve low-end anchor below the staggered peaks so bass lines stay weighty
        const double body = stages[0].ic2 * 0.35 + 0.25 * in;
        const double out = softS1Limit(sum * 0.78 + body, 1.8);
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
            const double sr = std::max(sampleRate, 8000.0);
            const double fc = std::clamp(cutoffHz, 24.0, 0.44 * sr);
            const double r = std::clamp(res01, 0.0, 1.0);
            const double g = std::tan(kPi * fc / sr);
            Coefs out{};
            out.G = g / (1.0 + g);
            // Gentle per-stage Q + global feedback yields smooth self-oscillation across all slopes
            out.c1 = SvfCoefs::make(fc, 0.707 + 3.4 * r * r, sr);
            out.c2 = SvfCoefs::make(fc, 0.707 + 1.8 * r * r, sr);
            out.c3 = SvfCoefs::make(fc, 0.707 + 1.2 * r * r, sr);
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

}  // namespace hba::dsp
