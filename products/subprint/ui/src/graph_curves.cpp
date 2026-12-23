// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "graph_curves.h"

#include <algorithm>
#include <cmath>

namespace ln::ui {

namespace {
float logFreqAt(std::size_t i) {
    const float u = static_cast<float>(i) / static_cast<float>(kCurvePoints - 1);
    return kFreqMinHz * std::pow(kFreqMaxHz / kFreqMinHz, u);
}
} // namespace

std::array<float, kCurvePoints> coreWaveCurve(CoreMode mode, float tone01, float phaseOffset) {
    std::array<float, kCurvePoints> out{};
    for (std::size_t i = 0; i < kCurvePoints; ++i) {
        const double u = static_cast<double>(i) / static_cast<double>(kCurvePoints - 1);
        const double p = hba::dsp::frac(u + static_cast<double>(phaseOffset));
        out[i] = static_cast<float>(law::coreWaveformSample(mode, p, static_cast<double>(tone01)));
    }
    return out;
}

std::array<float, kCurvePoints> filt1DbCurve(Filt1Mode mode, float cutoffHz, float res01, float tone01, double osRate) {
    std::array<float, kCurvePoints> out{};
    const double sr = std::max(osRate, 44100.0);
    const double step = hba::dsp::pictureStep(static_cast<double>(kFreqMinHz), static_cast<double>(kFreqMaxHz));
    for (std::size_t i = 0; i < kCurvePoints; ++i) {
        const double hz = static_cast<double>(logFreqAt(i));
        if (mode == Filt1Mode::freqShift) {
            // Bode Hilbert SSB frequency shifter is unity allpass magnitude (0 dB across the passband).
            out[i] = 0.0f;
        } else {
            const double cutoff = static_cast<double>(cutoffHz), res = static_cast<double>(res01);
            const auto h = law::filt1Response(mode, law::filt1PictureRead(mode, hz, step, cutoff, res, sr).hz, cutoff,
                                              res, static_cast<double>(tone01), sr);
            out[i] = static_cast<float>(std::clamp(law::toDb(std::abs(h)), -42.0, 24.0));
        }
    }
    return out;
}

std::array<float, kCurvePoints> filt2DbCurve(Filt2Mode mode, float cutoffHz, float res01, float width01, bool right,
                                             double osRate) {
    std::array<float, kCurvePoints> out{};
    const double sr = std::max(osRate, 44100.0);
    for (std::size_t i = 0; i < kCurvePoints; ++i) {
        const double hz = static_cast<double>(logFreqAt(i));
        const auto h = law::filt2Response(mode, hz, static_cast<double>(cutoffHz), static_cast<double>(res01),
                                          static_cast<double>(width01), right, sr);
        out[i] = static_cast<float>(std::clamp(law::toDb(std::abs(h)), -42.0, 24.0));
    }
    return out;
}

std::array<float, kCurvePoints> shaperTransferCurve(DriveType dt, float drive01, float asym) {
    std::array<float, kCurvePoints> out{};
    for (std::size_t i = 0; i < kCurvePoints; ++i) {
        const double x = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(kCurvePoints - 1);
        out[i] =
            static_cast<float>(law::shaperTransfer(dt, x, static_cast<double>(drive01), static_cast<double>(asym)));
    }
    return out;
}

std::array<float, kCurvePoints> dispersePhaseNormCurve(float filt1Hz, float disperse01, float width01, bool right,
                                                       double sampleRate) {
    std::array<float, kCurvePoints> out{};
    const double sr = std::max(sampleRate, 22050.0);
    const double disp = std::clamp(static_cast<double>(disperse01), 0.0, 1.0);
    for (std::size_t i = 0; i < kCurvePoints; ++i) {
        const double hz = static_cast<double>(logFreqAt(i));
        // 6 SVF 2nd-order allpass stages = 12 poles, sweeping 0 down to -12*pi radians (exact match to 0..-12pi axis)
        const double ph =
            law::dispersePhaseRad(hz, static_cast<double>(filt1Hz), disp, static_cast<double>(width01), right, sr);
        const double norm = ph / (12.0 * law::kPi); // 0 down to -1.0
        out[i] = static_cast<float>(std::clamp(1.0 + norm, 0.0, 1.0));
    }
    return out;
}

std::array<float, kCurvePoints> subWaveCurve(float subLevel, float subWarmth, float subPhaseDeg) {
    std::array<float, kCurvePoints> out{};
    const double rad = static_cast<double>(subPhaseDeg) * law::kTwoPi / 360.0;
    const double lvl = std::clamp(static_cast<double>(subLevel), 0.0, 1.0);
    const double warm = std::clamp(static_cast<double>(subWarmth), 0.0, 1.0);
    const double norm = 1.0 / (1.0 + 0.25 * warm);
    for (std::size_t i = 0; i < kCurvePoints; ++i) {
        // Constant-phase Hilbert rotation (+rad to every harmonic), matching subRotator in engine.cpp.
        const double th = law::kTwoPi * 2.0 * static_cast<double>(i) / static_cast<double>(kCurvePoints - 1);
        const double y =
            (std::sin(th + rad) + warm * (0.34 * std::sin(2.0 * th + rad) + 0.14 * std::sin(3.0 * th + rad))) * norm *
            lvl;
        out[i] = static_cast<float>(y);
    }
    return out;
}

} // namespace ln::ui
