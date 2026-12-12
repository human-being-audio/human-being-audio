// SPDX-License-Identifier: GPL-3.0-or-later
// The 10 hardware-inspired nonlinear filter topologies & dual-filter matrix.
// Small-signal responses match dual_response.h analytically up to Nyquist (verified <= 0.05 dB).
#pragma once

#include <hba/dsp/dual_response.h>
#include <hba/dsp/dual_shaper.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace hba::dsp::dual {

// Smooth unit-slope saturator: tanh(a * x) / a -> exact slope 1.0 at x = 0, gentle limiting at large signals.
inline double unitTanh(double x, double a) noexcept HBA_NONBLOCKING {
    if (a <= 1.0e-5)
        return x;
    return std::tanh(a * x) / a;
}

// Smooth unit-slope sine-in-feedback nonlinearity: sin(b * clamp(x)) / b.
// Exact slope 1.0 at x = 0; at musical signal levels produces singing vocal/liquid harmonic overtones.
inline double unitSineFb(double x, double b) noexcept HBA_NONBLOCKING {
    if (b <= 1.0e-5)
        return x;
    const double limit = 2.2 / b; // Allows gentle fold past peak without blowing up.
    const double xc = std::clamp(x, -limit, limit);
    return std::sin(b * xc) / b;
}

struct VoiceFilter {
    // 4-pole ladder / 2-stage SVF / 6-stage allpass states
    std::array<double, 6> s{};
    // Non-owning view into sample-rate-sized Comb delay pool allocated in Engine::prepare().
    // Keeping the buffer out-of-line shrinks Voice from ~524 KB to <600 B for L1 cache locality.
    float* combBuf = nullptr;
    int combSize = 0;
    int combMask = 0;
    int combWrite = 0;
    double combLp = 0.0;
    bool combDirty = false;

    // Cached parameters to avoid recomputing tan() / pow() when cutoff or comb damping is stationary
    FilterModel lastModel = FilterModel::bypass;
    double lastCutoff = -1.0;
    double lastSr = -1.0;
    double cachedG = 0.1;
    double lastCombShape = -1.0;
    double lastCombSr = -1.0;
    double cachedCombDamp = 0.0;

    void bindCombBuffer(float* buf, int size) noexcept HBA_NONBLOCKING {
        combBuf = buf;
        combSize = size;
        combMask = (size > 0) ? (size - 1) : 0;
        combWrite = 0;
        combLp = 0.0;
        combDirty = false;
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : s)
            x = 0.0;
        // Only zero the comb buffer when a Comb model actually wrote to it; non-comb noteOn clears just 48 bytes.
        if (combDirty && combBuf != nullptr && combSize > 0) {
            for (int i = 0; i < combSize; ++i)
                combBuf[i] = 0.0f;
            combDirty = false;
        }
        combWrite = 0;
        combLp = 0.0;
    }

    void softResetIfModelChanged(FilterModel m) noexcept HBA_NONBLOCKING {
        if (m != lastModel) {
            reset();
            lastModel = m;
        }
    }

    double gFor(double cutoffHz, double sampleRate) noexcept HBA_NONBLOCKING {
        if (cutoffHz != lastCutoff || sampleRate != lastSr) {
            lastCutoff = cutoffHz;
            lastSr = sampleRate;
            cachedG = filterTptG(cutoffHz, sampleRate);
        }
        return cachedG;
    }

    double combDampFor(double shape, double sampleRate) noexcept HBA_NONBLOCKING {
        if (shape != lastCombShape || sampleRate != lastCombSr) {
            lastCombShape = shape;
            lastCombSr = sampleRate;
            cachedCombDamp = combDampPole(shape, sampleRate);
        }
        return cachedCombDamp;
    }

    double process(const FilterSpec& spec, double sampleRate, double x) noexcept HBA_NONBLOCKING {
        softResetIfModelChanged(spec.model);
        if (spec.model == FilterModel::bypass)
            return x;

        const double g = gFor(spec.cutoffHz, sampleRate);
        const double G = g / (1.0 + g);

        switch (spec.model) {
        case FilterModel::sineLp24:
        case FilterModel::compLp24:
        case FilterModel::edgeLp24: {
            const double k = ladderFeedbackK(spec.model, spec.resonance);
            const double comp = ladderInputComp(spec.model, k, spec.gainComp);
            const double G2 = G * G;
            const double G3 = G2 * G;
            const double G4 = G2 * G2;
            const double oneMinusG = 1.0 - G;

            const double S = oneMinusG * (G3 * s[0] + G2 * s[1] + G * s[2] + s[3]);
            double fbTerm = S;
            if (spec.model == FilterModel::sineLp24) {
                const double beta = 0.45 + 2.35 * std::clamp(spec.shape, 0.0, 1.0);
                fbTerm = unitSineFb(S, beta);
            } else if (spec.model == FilterModel::compLp24) {
                fbTerm = unitTanh(S, 0.55 + 0.65 * std::clamp(spec.shape, 0.0, 1.0));
            } else {
                fbTerm = unitTanh(S, 0.35);
            }

            double u = (comp * x - k * fbTerm) / (1.0 + k * G4);
            if (spec.model == FilterModel::compLp24)
                u = unitTanh(u, 0.45 + 0.40 * std::clamp(spec.shape, 0.0, 1.0));
            else if (spec.model == FilterModel::sineLp24)
                u = unitTanh(u, 0.30);

            double v = u;
            double y2 = 0.0;
            for (int i = 0; i < 4; ++i) {
                const double dv = G * (v - s[static_cast<std::size_t>(i)]);
                const double y = dv + s[static_cast<std::size_t>(i)];
                s[static_cast<std::size_t>(i)] = y + dv;
                v = y;
                if (i == 1)
                    y2 = y;
            }
            if (spec.model == FilterModel::edgeLp24) {
                const double edgeBoost = 0.14 * std::clamp(spec.shape, 0.0, 1.0);
                return v + edgeBoost * (y2 - v);
            }
            return v;
        }

        case FilterModel::diode18: {
            const double k = diode18FeedbackK(spec.resonance);
            const double comp = spec.gainComp ? (1.0 + 0.16 * k) : 1.0;
            const double G2 = G * G;
            const double G3 = G2 * G;
            const double S = (1.0 - G) * (G2 * s[0] + G * s[1] + s[2]);
            const double fbSat = unitTanh(S, 0.50 + 0.70 * std::clamp(spec.shape, 0.0, 1.0));
            const double u = unitTanh((comp * x - k * fbSat) / (1.0 + k * G3), 0.35);

            double v = u;
            for (int i = 0; i < 3; ++i) {
                const double dv = G * (v - s[static_cast<std::size_t>(i)]);
                const double y = dv + s[static_cast<std::size_t>(i)];
                s[static_cast<std::size_t>(i)] = y + dv;
                v = y;
            }
            return v;
        }

        case FilterModel::morph12: {
            const double R = svfDampingR(spec.resonance);
            const double twoR = 2.0 * R;
            const double denom = 1.0 + twoR * g + g * g;
            const double hp = (x - (twoR + g) * s[0] - s[1]) / denom;
            const double bp = g * hp + s[0];
            const double lp = g * bp + s[1];
            // Saturate integrator state updates rather than feedback subtraction so damping stays passive at all
            // levels.
            s[0] = unitTanh(g * hp + bp, 0.28);
            s[1] = unitTanh(g * bp + lp, 0.28);

            const double m = std::clamp(spec.shape, 0.0, 1.0);
            if (m <= 0.5)
                return lp + (2.0 * m) * hp;
            return (1.0 - 2.0 * (m - 0.5)) * lp + hp;
        }

        case FilterModel::phaseWarp: {
            // Exact zero-delay 6-stage TPT allpass network with resonant feedback.
            const double gamma = 2.0 * G - 1.0;
            const double twoOneMinusG = 2.0 * (1.0 - G);
            double zeroInput = 0.0;
            double gammaPow = 1.0;
            for (int i = 0; i < 6; ++i) {
                zeroInput = gamma * zeroInput + twoOneMinusG * s[static_cast<std::size_t>(i)];
                gammaPow *= gamma;
            }
            const double fb = 0.84 * std::clamp(spec.resonance, 0.0, 1.0);
            const double wet = 0.5 + 0.5 * std::clamp(spec.shape, 0.0, 1.0);
            const double u = (x - fb * unitTanh(zeroInput, 0.30)) / (1.0 + fb * gammaPow);

            double v = u;
            for (int i = 0; i < 6; ++i) {
                const double dv = G * (v - s[static_cast<std::size_t>(i)]);
                const double lp = dv + s[static_cast<std::size_t>(i)];
                s[static_cast<std::size_t>(i)] = lp + dv;
                v = 2.0 * lp - v;
            }
            return (1.0 - 0.5 * wet) * x + 0.5 * wet * v;
        }

        case FilterModel::combPos:
        case FilterModel::combNeg: {
            if (combBuf == nullptr || combSize < 16)
                return x;
            const double D = std::min(combDelaySamples(spec.cutoffHz, sampleRate), static_cast<double>(combSize - 4));
            const double fb = combFeedbackG(spec.model, spec.resonance);
            const double a = combDampFor(spec.shape, sampleRate);
            const int di = static_cast<int>(std::floor(D));
            const double frac = D - static_cast<double>(di);
            const int idx0 = (combWrite - di) & combMask;
            const int idx1 = (combWrite - di - 1) & combMask;
            const double tap =
                (1.0 - frac) * static_cast<double>(combBuf[idx0]) + frac * static_cast<double>(combBuf[idx1]);
            combLp = (1.0 - a) * tap + a * combLp;
            const double inGain = 1.0 - 0.45 * std::abs(fb);
            double y = inGain * x + fb * combLp;
            // Soft safety clamp well above linear probe range so self-oscillation stays musical.
            if (std::abs(y) > 2.0)
                y = 2.0 * std::tanh(y * 0.5);
            combBuf[combWrite] = static_cast<float>(y);
            combWrite = (combWrite + 1) & combMask;
            combDirty = true;
            return y;
        }

        case FilterModel::bp24: {
            const double R = 0.14 + 1.27421356 * (1.0 - std::clamp(spec.resonance, 0.0, 1.0));
            const double twoR = 2.0 * R;
            const double denom = 1.0 + twoR * g + g * g;
            double v = x;
            for (int st = 0; st < 2; ++st) {
                const auto o = static_cast<std::size_t>(st * 2);
                const double hp = (v - (twoR + g) * s[o] - s[o + 1]) / denom;
                const double bp = g * hp + s[o];
                const double lp = g * bp + s[o + 1];
                s[o] = unitTanh(g * hp + bp, 0.28);
                s[o + 1] = unitTanh(g * bp + lp, 0.28);
                v = twoR * bp;
            }
            return v;
        }

        case FilterModel::hp24: {
            const double k = ladderFeedbackK(FilterModel::compLp24, spec.resonance);
            const double comp = spec.gainComp ? (1.0 + 0.30 * k) : 1.0;
            const double H = 1.0 / (1.0 + g);
            // Each 1-pole TPT HP is y_i = H * (x_i - s_i).
            double zeroInput = 0.0;
            double hPow = 1.0;
            for (int i = 0; i < 4; ++i) {
                zeroInput = H * (zeroInput - s[static_cast<std::size_t>(i)]);
                hPow *= H;
            }
            const double u = (comp * x - k * unitTanh(zeroInput, 0.35)) / (1.0 + k * hPow);
            double v = u;
            for (int i = 0; i < 4; ++i) {
                const double dv = G * (v - s[static_cast<std::size_t>(i)]);
                const double lp = dv + s[static_cast<std::size_t>(i)];
                s[static_cast<std::size_t>(i)] = lp + dv;
                v = v - lp;
            }
            return v;
        }

        case FilterModel::bypass:
        case FilterModel::count:
        default:
            return x;
        }
    }
};

// Dual-filter stereo voice stage with inter-stage ADAA1 shaper and 4 routings.
struct DualFilterChannel {
    VoiceFilter f1;
    VoiceFilter f2;
    AdaaShaper shaper;
    double crossState = 0.0;

    void bindCombBuffers(float* buf1, float* buf2, int size) noexcept HBA_NONBLOCKING {
        f1.bindCombBuffer(buf1, size);
        f2.bindCombBuffer(buf2, size);
    }

    void reset() noexcept HBA_NONBLOCKING {
        f1.reset();
        f2.reset();
        shaper.reset();
        crossState = 0.0;
    }

    double process(const FilterSpec& spec1, const FilterSpec& spec2, FilterRouting routing, double balance,
                   DriveMode driveMode, double driveAmt, double sampleRate, double inA,
                   double inB) noexcept HBA_NONBLOCKING {
        const double sumIn = inA + inB;
        if (spec2.model == FilterModel::bypass) {
            f2.softResetIfModelChanged(FilterModel::bypass);
            crossState = 0.0;
            const double y1 = f1.process(spec1, sampleRate, sumIn);
            return shaper.process(driveMode, driveAmt, y1);
        }

        const double share2 = std::clamp(0.5 * (balance + 1.0), 0.0, 1.0);
        const double share1 = 1.0 - share2;

        switch (routing) {
        case FilterRouting::series: {
            const double y1 = f1.process(spec1, sampleRate, sumIn);
            const double drv = shaper.process(driveMode, driveAmt, y1);
            return f2.process(spec2, sampleRate, drv);
        }
        case FilterRouting::parallel: {
            const double y1 = f1.process(spec1, sampleRate, sumIn);
            const double y2 = f2.process(spec2, sampleRate, sumIn);
            return shaper.process(driveMode, driveAmt, share1 * y1 + share2 * y2);
        }
        case FilterRouting::split: {
            const double y1 = f1.process(spec1, sampleRate, inA);
            const double y2 = f2.process(spec2, sampleRate, inB);
            return shaper.process(driveMode, driveAmt, share1 * y1 + share2 * y2);
        }
        case FilterRouting::crossFb: {
            const double kCross = 0.32 * std::abs(balance);
            const double x1 = sumIn - kCross * unitTanh(crossState, 0.45);
            const double y1 = f1.process(spec1, sampleRate, x1);
            const double drv = shaper.process(driveMode, driveAmt, y1);
            const double y2 = f2.process(spec2, sampleRate, drv);
            crossState = y2;
            return y2;
        }
        case FilterRouting::count:
        default:
            return f2.process(spec2, sampleRate,
                              shaper.process(driveMode, driveAmt, f1.process(spec1, sampleRate, sumIn)));
        }
    }
};

} // namespace hba::dsp::dual
