// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Shared analytical laws for Vitrelith's 3-Band Formant Skirt Cavity, Nonlinear Post-Filter, and ADAA2 Stage Shaper.
// Both vt_engine and vt_ui call these exact formulas so pictures match hba::dsp::probe to <= 0.05 dB.
#pragma once

#include <hba/dsp/nonblocking.h>
#include "vt/params.h"
#include "vt/resonator_law.h"

#include <hba/dsp/adaa.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>

namespace vt {

inline double bilinearFreqRatio(double fHz, double fcHz, double sampleRate) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sampleRate);
    const double f = std::clamp(fHz, 1.0, 0.495 * fs);
    const double fc = std::clamp(fcHz, 1.0, 0.495 * fs);
    const double den = std::max(1.0e-9, std::tan(kPi * fc / fs));
    return std::tan(kPi * f / fs) / den;
}

inline double linearMagToDb(double mag) noexcept HBA_NONBLOCKING { return 20.0 * std::log10(std::max(1.0e-7, mag)); }

// Seven expressive formant cavity stops: A, E, I, O, U, Chrome (metallic upper cluster), Hollow (wood/pipe cavity).
struct FormantStop {
    double f1;
    double f2;
    double f3;
    double g1;
    double g2;
    double g3;
};

inline constexpr std::array<FormantStop, 7> kFormantStops{{
    {730.0, 1180.0, 2550.0, 1.00, 0.82, 0.56}, // A (Open warm)
    {520.0, 1860.0, 2680.0, 0.92, 0.88, 0.64}, // E (Bright mid)
    {310.0, 2320.0, 3150.0, 0.86, 0.94, 0.72}, // I (Laser high)
    {450.0, 820.0, 2420.0, 1.00, 0.86, 0.48},  // O (Deep round)
    {330.0, 680.0, 2280.0, 0.98, 0.78, 0.44},  // U (Dark sub-throat)
    {620.0, 2150.0, 4480.0, 0.78, 0.96, 0.92}, // Chrome (Metallic ring)
    {260.0, 1340.0, 3520.0, 0.94, 0.76, 0.70}, // Hollow (Pipe/cavity)
}};

struct FormantSpec {
    double mix = 0.28;
    double vowel = 0.35; // 0..1 across 7 stops
    double shiftSt = 0.0;
    double skirt = 0.48; // 0..1 (bandwidth Q & spectral skirt steepness)
};

struct ResolvedFormantBand {
    double hz = 730.0;
    double q = 4.0;
    double gain = 1.0;
};

struct ResolvedFormants {
    std::array<ResolvedFormantBand, 3> bands{};
    double wetGain = 0.0;
    double dryGain = 1.0;
};

inline ResolvedFormants resolveFormants(const FormantSpec& spec, double sampleRate) noexcept HBA_NONBLOCKING {
    ResolvedFormants out{};
    const double fs = std::max(8000.0, sampleRate);
    const double maxHz = std::min(16000.0, 0.43 * fs);
    const double pos = std::clamp(spec.vowel, 0.0, 1.0) * static_cast<double>(kFormantStops.size() - 1u);
    const auto i0 =
        static_cast<std::size_t>(std::min<int>(static_cast<int>(pos), static_cast<int>(kFormantStops.size()) - 2));
    const double frac = pos - static_cast<double>(i0);
    const auto& a = kFormantStops[i0];
    const auto& b = kFormantStops[i0 + 1u];

    const double shift = std::exp2(std::clamp(spec.shiftSt, -24.0, 24.0) / 12.0);
    const double skirt = std::clamp(spec.skirt, 0.0, 1.0);
    // Log-space interpolation of formant peaks keeps sweeps smooth and vocal-accurate.
    const double f1 = std::clamp(a.f1 * std::pow(b.f1 / a.f1, frac) * shift, 90.0, maxHz);
    const double f2 = std::clamp(a.f2 * std::pow(b.f2 / a.f2, frac) * shift, 140.0, maxHz);
    const double f3 = std::clamp(a.f3 * std::pow(b.f3 / a.f3, frac) * shift, 240.0, maxHz);

    // Skirt controls Q (2.4 broad acoustic body -> 12.0 sharp vocal/metallic formant) and inter-band skirt focus.
    const double qBase = 2.4 + 9.6 * skirt * skirt;
    const double peakComp = 0.96 + 0.72 * skirt;
    out.bands[0] = {f1, qBase * 0.88, (a.g1 + (b.g1 - a.g1) * frac) * peakComp};
    out.bands[1] = {f2, qBase * 1.05, (a.g2 + (b.g2 - a.g2) * frac) * peakComp};
    out.bands[2] = {f3, qBase * 1.22, (a.g3 + (b.g3 - a.g3) * frac) * peakComp};

    const double mix = std::clamp(spec.mix, 0.0, 1.0);
    // Dry skirt floor decreases as both mix and skirt increase, carving expressive vocal/metallic cavities!
    out.dryGain = 1.0 - mix * (0.66 + 0.30 * skirt);
    out.wetGain = mix * (0.82 + 0.28 * skirt);
    return out;
}

// Exact digital TPT-SVF transfer functions at bilinear frequency ratio w = tan(pi*f/fs) / tan(pi*fc/fs).
inline std::complex<double> svfBpResponse(double fHz, double fcHz, double q, double fs) noexcept HBA_NONBLOCKING {
    const double w = bilinearFreqRatio(fHz, fcHz, fs);
    const double k = 1.0 / std::max(0.25, q);
    const std::complex<double> jw(0.0, w);
    // TPT SVF bandpass output (scaled by k so peak gain at fc is exactly 1.0!).
    const std::complex<double> den(1.0 - w * w, k * w);
    return (k * jw) / den;
}

inline std::complex<double> svfLpResponse(double fHz, double fcHz, double q, double fs) noexcept HBA_NONBLOCKING {
    const double w = bilinearFreqRatio(fHz, fcHz, fs);
    const double k = 1.0 / std::max(0.25, q);
    const std::complex<double> den(1.0 - w * w, k * w);
    return std::complex<double>(1.0, 0.0) / den;
}

inline std::complex<double> svfHpResponse(double fHz, double fcHz, double q, double fs) noexcept HBA_NONBLOCKING {
    const double w = bilinearFreqRatio(fHz, fcHz, fs);
    const double k = 1.0 / std::max(0.25, q);
    const std::complex<double> den(1.0 - w * w, k * w);
    return std::complex<double>(-w * w, 0.0) / den;
}

inline std::complex<double> svfNotchResponse(double fHz, double fcHz, double q, double fs) noexcept HBA_NONBLOCKING {
    const double w = bilinearFreqRatio(fHz, fcHz, fs);
    const double k = 1.0 / std::max(0.25, q);
    const std::complex<double> den(1.0 - w * w, k * w);
    return std::complex<double>(1.0 - w * w, 0.0) / den;
}

inline std::complex<double> formantResponse(const FormantSpec& spec, double fHz,
                                            double sampleRate) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sampleRate);
    const auto rf = resolveFormants(spec, fs);
    if (rf.wetGain <= 1.0e-7)
        return {1.0, 0.0};
    std::complex<double> wet(0.0, 0.0);
    for (int i = 0; i < 3; ++i) {
        const auto& b = rf.bands[static_cast<std::size_t>(i)];
        wet += b.gain * svfBpResponse(fHz, b.hz, b.q, fs);
    }
    return std::complex<double>(rf.dryGain, 0.0) + rf.wetGain * wet;
}

inline double formantMagnitudeDb(const FormantSpec& spec, double fHz, double sampleRate) noexcept HBA_NONBLOCKING {
    return linearMagToDb(std::abs(formantResponse(spec, fHz, sampleRate)));
}

struct PostFilterSpec {
    FilterModel model = FilterModel::warmLp24;
    double cutoffHz = 8500.0;
    double res = 0.20;   // 0..1
    double drive = 0.16; // 0..1
};

// Exact small-signal linear transfer function of the post-resonator nonlinear sculpt filter.
inline std::complex<double> postFilterResponse(const PostFilterSpec& spec, double fHz,
                                               double sampleRate) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sampleRate);
    const double fc = std::clamp(spec.cutoffHz, 20.0, std::min(20000.0, 0.44 * fs));
    const double res = std::clamp(spec.res, 0.0, 1.0);

    switch (spec.model) {
    case FilterModel::bypass:
        return {1.0, 0.0};
    case FilterModel::cleanLp24:
    case FilterModel::warmLp24: {
        // 4-pole ZDF ladder with gain-compensated passband (k = 3.72 * res, comp = 1 + 0.45 * k).
        const double w = bilinearFreqRatio(fHz, fc, fs);
        const std::complex<double> s(1.0, w);
        const std::complex<double> s4 = s * s * s * s;
        const double k = 3.72 * res;
        const double comp = (spec.model == FilterModel::warmLp24) ? (1.0 + 0.42 * k) : (1.0 + 0.30 * k);
        return std::complex<double>(comp, 0.0) / (s4 + std::complex<double>(k, 0.0));
    }
    case FilterModel::screamLp18: {
        // 3-pole resonant 18 dB/oct diode-style acid ladder (k = 6.2 * res, max stable < 8.0).
        const double w = bilinearFreqRatio(fHz, fc, fs);
        const std::complex<double> s(1.0, w);
        const std::complex<double> s3 = s * s * s;
        const double k = 6.2 * res;
        const double comp = 1.0 + 0.35 * k;
        return std::complex<double>(comp, 0.0) / (s3 + std::complex<double>(k, 0.0));
    }
    case FilterModel::morph12: {
        // Continuous 12 dB SVF morphing LP -> BP -> HP driven by drive parameter (or LP + BP warmth at rest).
        const double q = 0.7071 + 8.5 * res * res;
        const double m = std::clamp(spec.drive, 0.0, 1.0);
        const auto lp = svfLpResponse(fHz, fc, q, fs);
        const auto bp = svfBpResponse(fHz, fc, q, fs);
        const auto hp = svfHpResponse(fHz, fc, q, fs);
        if (m < 0.5) {
            const double t = m * 2.0;
            return lp * (1.0 - t) + bp * t;
        }
        const double t = (m - 0.5) * 2.0;
        return bp * (1.0 - t) + hp * t;
    }
    case FilterModel::bp24: {
        const double q = 0.85 + 6.5 * res * res;
        const auto bp = svfBpResponse(fHz, fc, q, fs);
        return bp * bp;
    }
    case FilterModel::hp24: {
        const double q = 0.7071 + 5.0 * res * res;
        const auto hp = svfHpResponse(fHz, fc, q, fs);
        return hp * hp;
    }
    case FilterModel::notch: {
        const double q = 0.8 + 7.5 * res * res;
        return svfNotchResponse(fHz, fc, q, fs);
    }
    case FilterModel::count:
        break;
    }
    return {1.0, 0.0};
}

inline double postFilterMagnitudeDb(const PostFilterSpec& spec, double fHz,
                                    double sampleRate) noexcept HBA_NONBLOCKING {
    return linearMagToDb(std::abs(postFilterResponse(spec, fHz, sampleRate)));
}

inline double combinedFormantFilterDb(const FormantSpec& form, const PostFilterSpec& filt, double fHz,
                                      double sampleRate) noexcept HBA_NONBLOCKING {
    const auto h = formantResponse(form, fHz, sampleRate) * postFilterResponse(filt, fHz, sampleRate);
    return linearMagToDb(std::abs(h));
}

// Smooth ADAA2-ready asymmetric tanh shaper f(x) = tanh(g*(x + b)) - tanh(g*b), normalized to unity small-signal slope!
inline double stageDriveGain(double drive01) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(drive01, 0.0, 1.0);
    return 1.0 + 7.5 * d * d;
}

inline double stageAsymBias(double drive01) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(drive01, 0.0, 1.0);
    return 0.14 * d;
}

inline double evalStageShaper(double x, double drive01) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(drive01, 0.0, 1.0);
    if (d <= 1.0e-5)
        return x;
    const double g = stageDriveGain(d);
    const double b = stageAsymBias(d);
    const double y0 = std::tanh(g * b);
    const double slope0 = g * (1.0 - y0 * y0);
    const double y = (std::tanh(g * (x + b)) - y0) / std::max(0.25, slope0);
    // Blend smoothly from linear to soft-saturated transfer while keeping small-signal gain == 1.0!
    return x * (1.0 - d) + y * d;
}

// First and second antiderivatives of tanh(u) delegated to hba::dsp::TanhShaper (~1e-15 accuracy, C^2 everywhere).
inline double tanhAntideriv1(double u) noexcept HBA_NONBLOCKING { return hba::dsp::TanhShaper::ad1(u); }
inline double tanhAntideriv2(double u) noexcept HBA_NONBLOCKING { return hba::dsp::TanhShaper::ad2(u); }

} // namespace vt
