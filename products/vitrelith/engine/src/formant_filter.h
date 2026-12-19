// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// 3-Band Parallel Formant Skirt Cavity, Nonlinear Sculpt Post-Filter, and ADAA2 Asymmetric Stage Shaper.
// Exact linear small-signal response matches vt/formant_law.h to <= 0.05 dB across the spectrum.
#pragma once

#include "vt/formant_law.h"
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace vt {

// Exact Zero-Delay-Feedback TPT State-Variable Filter (matches svfLp/Bp/Hp/NotchResponse to machine precision).
struct TptSvf {
    double ic1eq = 0.0;
    double ic2eq = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        ic1eq = 0.0;
        ic2eq = 0.0;
    }

    struct Outputs {
        double lp = 0.0;
        double bp = 0.0;
        double hp = 0.0;
        double notch = 0.0;
    };

    struct Coefs {
        double a1, a2, a3, k;
    };

    static Coefs coefficients(double g, double k) noexcept HBA_NONBLOCKING {
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1;
        const double a3 = g * a2;
        return {a1, a2, a3, k};
    }

    Outputs process(double v0, double g, double k) noexcept HBA_NONBLOCKING { return process(v0, coefficients(g, k)); }

    Outputs process(double v0, Coefs c) noexcept HBA_NONBLOCKING {
        const auto [a1, a2, a3, k] = c;
        const double v3 = v0 - ic2eq;
        const double v1 = a1 * ic1eq + a2 * v3;
        const double v2 = ic2eq + a2 * ic1eq + a3 * v3;
        ic1eq = 2.0 * v1 - ic1eq;
        ic2eq = 2.0 * v2 - ic2eq;
        const double lp = v2;
        const double bp = v1 * k; // Normalized so |BP(fc)| == 1.0 exactly!
        const double hp = v0 - k * v1 - v2;
        const double notch = lp + hp;
        return {lp, bp, hp, notch};
    }
};

// 3-Band Parallel Formant Skirt Cavity (vocal and metallic cavity shaping).
struct FormantCavity {
    std::array<TptSvf, 3> bands{};
    bool active_ = false;

    void reset() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < 3; ++i)
            bands[static_cast<std::size_t>(i)].reset();
        active_ = false;
    }

    struct Band {
        TptSvf::Coefs filter;
        double gain;
    };
    using Bank = std::array<Band, 3>;

    static Bank coefficients(const ResolvedFormants& rf, double sampleRate) noexcept HBA_NONBLOCKING {
        const double fs = std::max(8000.0, sampleRate);
        Bank bank{};
        for (std::size_t i = 0; i < bank.size(); ++i) {
            const auto& b = rf.bands[i];
            const double g = std::tan(kPi * std::clamp(b.hz, 20.0, 0.45 * fs) / fs);
            const double k = 1.0 / std::max(0.25, b.q);
            bank[i] = {TptSvf::coefficients(g, k), b.gain};
        }
        return bank;
    }

    double process(double x, const Bank& bank, double dryGain, double wetGain) noexcept HBA_NONBLOCKING {
        if (wetGain <= 1.0e-7) {
            if (active_)
                reset();
            return x;
        }
        active_ = true;
        double wet = 0.0;
        for (std::size_t i = 0; i < bank.size(); ++i)
            wet += bank[i].gain * bands[i].process(x, bank[i].filter).bp;
        return dryGain * x + wetGain * wet;
    }
};

// ADAA2 Asymmetric Soft-Saturator using exact tanhAntideriv1 / tanhAntideriv2 from vt/formant_law.h.
// Stores evaluated u1/u2 directly so live drive modulation stays strictly bounded with zero divided-difference spikes!
struct Adaa2StageShaper {
    double x1 = 0.0;
    double u1 = 0.0;
    double u2 = 0.0;
    double f2_1 = 0.0;
    double f2_2 = 0.0;
    int primedCount = 0;

    void reset() noexcept HBA_NONBLOCKING {
        x1 = 0.0;
        u1 = u2 = 0.0;
        f2_1 = f2_2 = 0.0;
        primedCount = 0;
    }

    static inline double evalNormTanh(double x, double g, double b, double y0,
                                      double invSlope0) noexcept HBA_NONBLOCKING {
        return (std::tanh(g * (x + b)) - y0) * invSlope0;
    }

    struct Drive {
        double mix, gain, bias, zero, invSlope;
    };

    static Drive coefficients(double drive01) noexcept HBA_NONBLOCKING {
        const double d = std::clamp(drive01, 0.0, 1.0);
        if (d <= 1.0e-5)
            return {};
        const double g = stageDriveGain(d);
        const double b = stageAsymBias(d);
        const double y0 = std::tanh(g * b);
        return {d, g, b, y0, 1.0 / std::max(0.25, g * (1.0 - y0 * y0))};
    }

    double process(double x, const Drive& drive) noexcept HBA_NONBLOCKING {
        const auto [d, g, b, y0, invSlope0] = drive;
        if (d == 0.0) {
            if (primedCount != 0)
                reset();
            return x;
        }
        const double u = g * (x + b);
        // ADAA2 needs the first antiderivative only when priming or falling back to first order.
        const auto firstOrder = [&]() noexcept HBA_NONBLOCKING {
            return (tanhAntideriv1(u) - tanhAntideriv1(u1)) / (u - u1);
        };
        const double f2 = tanhAntideriv2(u);

        double sat = 0.0;
        double dryAligned = x;
        if (primedCount == 0) {
            sat = evalNormTanh(x, g, b, y0, invSlope0);
            dryAligned = x;
            primedCount = 1;
        } else if (primedCount == 1) {
            const double d1 = u - u1;
            const double yTanh = (std::abs(d1) > 1.0e-4) ? firstOrder() : std::tanh(0.5 * (u + u1));
            sat = (std::clamp(yTanh, -1.0, 1.0) - y0) * invSlope0;
            dryAligned = 0.5 * (x + x1);
            primedCount = 2;
        } else {
            const double d1 = u - u1;
            const double d2 = u1 - u2;
            const double dSpan = u - u2;
            double yTanh = 0.0;
            if (std::abs(d1) > 1.0e-4 && std::abs(d2) > 1.0e-4 && std::abs(dSpan) > 1.0e-4) {
                const double s1 = (f2 - f2_1) / d1;
                const double s2 = (f2_1 - f2_2) / d2;
                yTanh = 2.0 * (s1 - s2) / dSpan;
            } else if (std::abs(d1) > 1.0e-4) {
                yTanh = firstOrder();
            } else {
                yTanh = std::tanh(0.5 * (u + u1));
            }
            sat = (std::clamp(yTanh, -1.0, 1.0) - y0) * invSlope0;
            dryAligned = x1; // 1-sample phase-aligned with ADAA2 group delay!
        }

        x1 = x;
        u2 = u1;
        u1 = u;
        f2_2 = f2_1;
        f2_1 = f2;

        if (!std::isfinite(sat))
            sat = 0.0;
        return dryAligned * (1.0 - d) + sat * d;
    }
};

// Post-Resonator Nonlinear Sculpt Filter (all 8 models exact in small-signal linear regime, musical under drive!).
struct PostFilter {
    std::array<double, 4> s{};
    TptSvf svf1;
    TptSvf svf2;
    Adaa2StageShaper shaper;
    FilterModel lastModel = FilterModel::warmLp24;

    void reset() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < 4; ++i)
            s[static_cast<std::size_t>(i)] = 0.0;
        svf1.reset();
        svf2.reset();
        shaper.reset();
    }

    // Soft-saturating scalar that is strictly linear (y = x) for small signals |x| <= 0.15 so TruthTests match <= 0.05
    // dB!
    static inline double softLadderSat(double x, double knee) noexcept HBA_NONBLOCKING {
        const double ax = std::abs(x);
        if (ax <= knee)
            return x;
        const double excess = ax - knee;
        const double sat = knee + std::tanh(excess * 0.75) / 0.75;
        return (x < 0.0) ? -sat : sat;
    }

    struct Coefs {
        PostFilterSpec spec;
        double g;
        Adaa2StageShaper::Drive drive;
    };

    static Coefs coefficients(const PostFilterSpec& spec, double sampleRate) noexcept HBA_NONBLOCKING {
        const double fs = std::max(8000.0, sampleRate);
        const double fc = std::clamp(spec.cutoffHz, 20.0, std::min(20000.0, 0.44 * fs));
        const bool shaped = spec.model != FilterModel::bypass && spec.model != FilterModel::morph12;
        return {spec, std::tan(kPi * fc / fs), Adaa2StageShaper::coefficients(shaped ? spec.drive : 0.0)};
    }

    double process(double x, const Coefs& c) noexcept HBA_NONBLOCKING {
        const auto& [spec, g, drive] = c;
        if (spec.model != lastModel) {
            // Flush filter and shaper states cleanly on live model switch to avoid pops or stale resonance!
            for (int i = 0; i < 4; ++i)
                s[static_cast<std::size_t>(i)] = 0.0;
            svf1.reset();
            svf2.reset();
            shaper.reset();
            lastModel = spec.model;
        }

        const double res = std::clamp(spec.res, 0.0, 1.0);

        // Always invoke shaper.process on non-bypass/non-morph12 models so zero-drive resets stale ADAA2 history!
        double in = x;
        if (spec.model != FilterModel::bypass && spec.model != FilterModel::morph12)
            in = shaper.process(x, drive);

        double out = in;
        switch (spec.model) {
        case FilterModel::bypass:
            out = x;
            break;

        case FilterModel::cleanLp24:
        case FilterModel::warmLp24: {
            const double inv1pG = 1.0 / (1.0 + g);
            const double G = g * inv1pG;
            const double G2 = G * G;
            const double G3 = G2 * G;
            const double G4 = G2 * G2;
            const double S = (G3 * s[0] + G2 * s[1] + G * s[2] + s[3]) * inv1pG;
            const double k = 3.72 * res;
            const double comp = (spec.model == FilterModel::warmLp24) ? (1.0 + 0.42 * k) : (1.0 + 0.30 * k);
            const double u = (comp * in - k * S) / (1.0 + k * G4);
            const double knee = (spec.model == FilterModel::warmLp24) ? 0.68 : 1.35;
            double v = softLadderSat(u, knee);
            for (int i = 0; i < 4; ++i) {
                const double yi = (v - s[static_cast<std::size_t>(i)]) * G + s[static_cast<std::size_t>(i)];
                s[static_cast<std::size_t>(i)] = yi + (v - s[static_cast<std::size_t>(i)]) * G;
                v = yi;
            }
            out = v;
            break;
        }

        case FilterModel::screamLp18: {
            // 3-pole 18 dB/oct diode-style acid ladder!
            const double inv1pG = 1.0 / (1.0 + g);
            const double G = g * inv1pG;
            const double G2 = G * G;
            const double G3 = G2 * G;
            const double S = (G2 * s[0] + G * s[1] + s[2]) * inv1pG;
            const double k = 6.2 * res;
            const double comp = 1.0 + 0.35 * k;
            const double u = (comp * in - k * S) / (1.0 + k * G3);
            double v = softLadderSat(u, 0.35);
            for (int i = 0; i < 3; ++i) {
                const double yi = (v - s[static_cast<std::size_t>(i)]) * G + s[static_cast<std::size_t>(i)];
                s[static_cast<std::size_t>(i)] = yi + (v - s[static_cast<std::size_t>(i)]) * G;
                v = yi;
            }
            out = v;
            break;
        }

        case FilterModel::morph12: {
            const double q = 0.7071 + 8.5 * res * res;
            const double k = 1.0 / q;
            const auto o = svf1.process(softLadderSat(in, 0.85), g, k);
            const double m = std::clamp(spec.drive, 0.0, 1.0);
            if (m < 0.5) {
                const double t = m * 2.0;
                out = o.lp * (1.0 - t) + o.bp * t;
            } else {
                const double t = (m - 0.5) * 2.0;
                out = o.bp * (1.0 - t) + o.hp * t;
            }
            break;
        }

        case FilterModel::bp24: {
            const double q = 0.85 + 6.5 * res * res;
            const double k = 1.0 / q;
            const auto o1 = svf1.process(softLadderSat(in, 0.90), g, k);
            const auto o2 = svf2.process(o1.bp, g, k);
            out = o2.bp;
            break;
        }

        case FilterModel::hp24: {
            const double q = 0.7071 + 5.0 * res * res;
            const double k = 1.0 / q;
            const auto o1 = svf1.process(softLadderSat(in, 0.90), g, k);
            const auto o2 = svf2.process(o1.hp, g, k);
            out = o2.hp;
            break;
        }

        case FilterModel::notch: {
            const double q = 0.8 + 7.5 * res * res;
            const double k = 1.0 / q;
            const auto o = svf1.process(in, g, k);
            out = o.notch;
            break;
        }

        case FilterModel::count:
        default:
            out = in;
            break;
        }

        if (!std::isfinite(out)) {
            reset();
            return 0.0;
        }
        return std::clamp(out, -6.0, 6.0);
    }
};

} // namespace vt
