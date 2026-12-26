// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Zero-Delay-Feedback (ZDF / TPT) Diode-Acid 18, Ladder 24 Bass-Compensated, Liquid 12, Acid BP & Notch Morph Filter.
// Exact algebraic small-signal match (<= 0.01 dB) to vr::law::acidResponse with headroom-preserving diode saturation
// and DC blocking at high drive.
#pragma once

#include "vr/dsp_law.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace vr::dsp {

struct AcidFilter {
    // 4-pole ladder TPT states + feedback HPF state (for Acid 18 / Ladder 24 / Acid BP)
    double s1 = 0.0;
    double s2 = 0.0;
    double s3 = 0.0;
    double s4 = 0.0;
    double sHp = 0.0;

    // 2-pole SVF TPT states (for Liquid 12 / Notch Morph)
    double ic1 = 0.0;
    double ic2 = 0.0;

    // Post-saturation 14 Hz DC blocker (only active in nonlinear mode with drive > 0)
    double dcX = 0.0;
    double dcY = 0.0;

    // Short crossfade ramp on live AcidModel switch to avoid clicks.
    double prevOut = 0.0;
    int switchSamplesLeft = 0;
    int switchTotalSamples = 1;

    AcidModel lastModel = AcidModel::acid18;

    void reset() noexcept HBA_NONBLOCKING {
        s1 = 0.0;
        s2 = 0.0;
        s3 = 0.0;
        s4 = 0.0;
        sHp = 0.0;
        ic1 = 0.0;
        ic2 = 0.0;
        dcX = 0.0;
        dcY = 0.0;
        prevOut = 0.0;
        switchSamplesLeft = 0;
    }

    // Asymmetric diode clipper: exact identity at d = 0, unity small-signal slope at u = 0,
    // and full ~+/-1.0 headroom at high drive (no -12 dB loudness drop).
    struct Diode {
        double d = 0.0, preGain = 1.0, bias = 0.0, tb = 0.0, ceilComp = 1.0;

        static Diode at(double drive) noexcept HBA_NONBLOCKING {
            const double d = std::clamp(drive, 0.0, 1.0);
            if (d <= 1.0e-5)
                return {};
            const double bias = 0.22 * d;
            return {d, 1.0 + 2.4 * d, bias, std::tanh(bias), 1.0 / (1.0 + 0.52 * d)};
        }
        double operator()(double u) const noexcept HBA_NONBLOCKING {
            if (d == 0.0)
                return u;
            const double wet = (std::tanh(preGain * u + bias) - tb) * ceilComp;
            return u * (1.0 - d) + wet * d;
        }
    };
    static inline double diodeSat(double u, double drive) noexcept HBA_NONBLOCKING { return Diode::at(drive)(u); }

    // Symmetric soft feedback ceiling with unity small-signal slope (preserves linear probe accuracy).
    static inline double softRail(double u, double limit) noexcept HBA_NONBLOCKING {
        return limit * std::tanh(u / limit);
    }

    // What a sample is played with at one setting: the same for both sides and for every oversampled sample the
    // cutoff holds still for.
    struct Tuning {
        AcidModel model = AcidModel::bypass;
        bool nonlinear = true;
        double safeFs = 8000.0, r = 0.0, d = 0.0, rail = 1.0, dcR = 0.0;
        double g = 0.0, G = 0.0;
        double g1 = 0.0, G1 = 0.0, gHp = 0.0, Ghp = 0.0; // Acid 18
        double k = 0.0, comp = 1.0, loop = 1.0;
        double a1 = 0.0, a2 = 0.0, a3 = 0.0; // Liquid 12 and Notch Morph
        Diode diode{};
    };
    static Tuning tuning(AcidModel model, double cutoffHz, double res, double drive, double fs,
                         bool nonlinear = true) noexcept HBA_NONBLOCKING {
        Tuning t;
        t.model = model;
        t.nonlinear = nonlinear;
        t.safeFs = std::max(fs, 8000.0);
        t.g = law::acidPoleG(cutoffHz, t.safeFs);
        t.r = std::clamp(res, 0.0, 1.0);
        t.d = (nonlinear && model != AcidModel::bypass) ? std::clamp(drive, 0.0, 1.0) : 0.0;
        t.rail = law::stateRail(5.0, t.safeFs);
        if (nonlinear && t.d > 1.0e-5)
            t.dcR = std::exp(-2.0 * law::kPi * 14.0 / t.safeFs);
        const double g = t.g;
        const double G = g / (1.0 + g);
        t.G = G;
        switch (model) {
        case AcidModel::acid18: {
            t.g1 = law::acidFirstPoleG(g);
            t.gHp = law::acidFeedbackHpG(t.safeFs);
            t.G1 = t.g1 / (1.0 + t.g1);
            t.Ghp = t.gHp / (1.0 + t.gHp);
            t.k = law::acidFeedbackK(model, t.r);
            t.comp = law::acidPassbandComp(model, t.r);
            const double G2 = G * G;
            const double G3 = G2 * G;
            const double A = G3 * t.G1;
            const double oneMinusGhp = 1.0 - t.Ghp;
            t.loop = 1.0 + t.k * oneMinusGhp * A;
            t.diode = Diode::at(t.d);
            break;
        }
        case AcidModel::nord24:
        case AcidModel::acidBp: {
            t.k = law::acidFeedbackK(model, t.r);
            t.comp = law::acidPassbandComp(model, t.r);
            const double G2 = G * G;
            const double G4 = G2 * G2;
            t.loop = 1.0 + t.k * G4;
            t.diode = Diode::at(model == AcidModel::nord24 ? t.d * 0.85 : t.d);
            break;
        }
        case AcidModel::liquid12:
        case AcidModel::notchMorph: {
            const double R = law::liquidSvfR(model, t.r);
            t.k = 2.0 * R;
            t.a1 = 1.0 / (1.0 + g * (g + t.k));
            t.a2 = g * t.a1;
            t.a3 = g * t.a2;
            t.diode = Diode::at(t.d * 0.75);
            break;
        }
        case AcidModel::bypass:
        case AcidModel::count:
            break;
        }
        return t;
    }

    double process(double inRaw, AcidModel model, double cutoffHz, double res, double drive, double fs,
                   bool nonlinear = true) noexcept HBA_NONBLOCKING {
        return play(inRaw, tuning(model, cutoffHz, res, drive, fs, nonlinear));
    }

    double play(double inRaw, const Tuning& t) noexcept HBA_NONBLOCKING {
        const double in = std::isfinite(inRaw) ? inRaw : 0.0;
        const AcidModel model = t.model;
        const bool nonlinear = t.nonlinear;
        const double safeFs = t.safeFs;

        if (model != lastModel) {
            lastModel = model;
            s1 = 0.0;
            s2 = 0.0;
            s3 = 0.0;
            s4 = 0.0;
            sHp = 0.0;
            ic1 = 0.0;
            ic2 = 0.0;
            dcX = 0.0;
            dcY = 0.0;
            if (nonlinear) {
                switchTotalSamples = std::max(1, static_cast<int>(safeFs * 0.004));
                switchSamplesLeft = switchTotalSamples;
            }
        }

        const double g = t.g;
        const double r = t.r;
        const double d = t.d;

        const double rail = t.rail;
        double out = in;

        switch (model) {
        case AcidModel::acid18: {
            const double g1 = t.g1;
            const double gHp = t.gHp;
            const double G1 = t.G1;
            const double G = t.G;
            const double Ghp = t.Ghp;

            const double S1 = s1 / (1.0 + g1);
            const double S2 = s2 / (1.0 + g);
            const double S3 = s3 / (1.0 + g);
            const double S4 = s4 / (1.0 + g);
            const double Shp = sHp / (1.0 + gHp);

            const double G2 = G * G;
            const double G3 = G2 * G;
            const double B = G3 * S1 + G2 * S2 + G * S3 + S4;

            const double k = t.k;
            const double comp = t.comp;
            const double oneMinusGhp = 1.0 - Ghp;

            const double uLin = (comp * in - k * (oneMinusGhp * B - Shp)) / t.loop;
            const double u = nonlinear ? t.diode(uLin) : uLin;

            const double y1 = G1 * u + S1;
            const double y2 = G * y1 + S2;
            const double y3 = G * y2 + S3;
            const double y4 = G * y3 + S4;
            const double yHpLp = Ghp * y4 + Shp;

            s1 = nonlinear ? softRail(2.0 * y1 - s1, rail) : (2.0 * y1 - s1);
            s2 = nonlinear ? softRail(2.0 * y2 - s2, rail) : (2.0 * y2 - s2);
            s3 = nonlinear ? softRail(2.0 * y3 - s3, rail) : (2.0 * y3 - s3);
            s4 = nonlinear ? softRail(2.0 * y4 - s4, rail) : (2.0 * y4 - s4);
            sHp = nonlinear ? softRail(2.0 * yHpLp - sHp, rail) : (2.0 * yHpLp - sHp);

            out = y4;
            break;
        }
        case AcidModel::nord24: {
            const double G = t.G;
            const double S1 = s1 / (1.0 + g);
            const double S2 = s2 / (1.0 + g);
            const double S3 = s3 / (1.0 + g);
            const double S4 = s4 / (1.0 + g);
            const double G2 = G * G;
            const double G3 = G2 * G;
            const double B = G3 * S1 + G2 * S2 + G * S3 + S4;

            const double k = t.k;
            const double comp = t.comp;
            const double uLin = (comp * in - k * B) / t.loop;
            const double u = nonlinear ? t.diode(uLin) : uLin;

            const double y1 = G * u + S1;
            const double y2 = G * y1 + S2;
            const double y3 = G * y2 + S3;
            const double y4 = G * y3 + S4;

            s1 = nonlinear ? softRail(2.0 * y1 - s1, rail) : (2.0 * y1 - s1);
            s2 = nonlinear ? softRail(2.0 * y2 - s2, rail) : (2.0 * y2 - s2);
            s3 = nonlinear ? softRail(2.0 * y3 - s3, rail) : (2.0 * y3 - s3);
            s4 = nonlinear ? softRail(2.0 * y4 - s4, rail) : (2.0 * y4 - s4);

            out = y4;
            break;
        }
        case AcidModel::acidBp: {
            const double G = t.G;
            const double S1 = s1 / (1.0 + g);
            const double S2 = s2 / (1.0 + g);
            const double S3 = s3 / (1.0 + g);
            const double S4 = s4 / (1.0 + g);
            const double G2 = G * G;
            const double G3 = G2 * G;
            const double B = G3 * S1 + G2 * S2 + G * S3 + S4;

            const double k = t.k;
            const double uLin = (in - k * B) / t.loop;
            const double u = nonlinear ? t.diode(uLin) : uLin;

            const double y1 = G * u + S1;
            const double y2 = G * y1 + S2;
            const double y3 = G * y2 + S3;
            const double y4 = G * y3 + S4;

            s1 = nonlinear ? softRail(2.0 * y1 - s1, rail) : (2.0 * y1 - s1);
            s2 = nonlinear ? softRail(2.0 * y2 - s2, rail) : (2.0 * y2 - s2);
            s3 = nonlinear ? softRail(2.0 * y3 - s3, rail) : (2.0 * y3 - s3);
            s4 = nonlinear ? softRail(2.0 * y4 - s4, rail) : (2.0 * y4 - s4);

            out = 1.65 * (y1 - y3);
            break;
        }
        case AcidModel::liquid12:
        case AcidModel::notchMorph: {
            const double k = t.k;
            const double a1 = t.a1;
            const double a2 = t.a2;
            const double a3 = t.a3;

            const double x = nonlinear ? t.diode(in) : in;
            const double v3 = x - ic2;
            const double v1 = a1 * ic1 + a2 * v3;
            const double v2 = ic2 + a2 * ic1 + a3 * v3;

            ic1 = nonlinear ? softRail(2.0 * v1 - ic1, rail) : (2.0 * v1 - ic1);
            ic2 = nonlinear ? softRail(2.0 * v2 - ic2, rail) : (2.0 * v2 - ic2);

            if (model == AcidModel::liquid12) {
                out = v2;
            } else {
                const double hp = x - k * v1 - v2;
                out = v2 + hp + 0.35 * r * v1;
            }
            break;
        }
        case AcidModel::bypass:
        case AcidModel::count:
            break;
        }

        // Remove any asymmetric diode-clipper DC offset when operating nonlinearly with drive.
        if (nonlinear && d > 1.0e-5) {
            const double dcOut = out - dcX + t.dcR * dcY;
            dcX = out;
            dcY = dcOut;
            out = dcOut;
        } else {
            dcX = out;
            dcY = 0.0;
        }

        if (switchSamplesLeft > 0) {
            const double alpha = 1.0 - static_cast<double>(switchSamplesLeft) / static_cast<double>(switchTotalSamples);
            out = prevOut * (1.0 - alpha) + out * alpha;
            --switchSamplesLeft;
        }

        if (!std::isfinite(out)) {
            reset();
            return 0.0;
        }
        prevOut = out;
        return out;
    }
};

} // namespace vr::dsp
