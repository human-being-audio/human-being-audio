// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Exact shared frequency-response and transfer formulas for Timeslip's crossover, studio filter, ADAA2 drive and tilt.
#pragma once

#include <hba/dsp/adaa.h>
#include <hba/dsp/crossover.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/filter_response.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf_response.h>
#include <hba/dsp/tilt.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace tl {

inline constexpr int kActiveFilterModelCount = static_cast<int>(hba::dsp::FilterModel::thru); // 23 active models

constexpr hba::dsp::FilterModel filterModelAt(int index) noexcept {
    const int i = std::clamp(index, 0, kActiveFilterModelCount - 1);
    return static_cast<hba::dsp::FilterModel>(i);
}

inline constexpr std::array<int, 3> kQualityFactors{{2, 4, 8}};

inline double brakeWeight(double speed) noexcept HBA_NONBLOCKING {
    const double u = std::clamp(2.0 * (1.0 - std::abs(speed)), 0.0, 1.0);
    return u * u * (3.0 - 2.0 * u);
}

inline double airFilterGain(double hz, double edge, double rate) noexcept {
    using hba::dsp::response::svfHp;
    return std::abs(svfHp(hz, edge, 1.0 / hba::dsp::kButterworth4K1, rate) *
                    svfHp(hz, edge, 1.0 / hba::dsp::kButterworth4K2, rate));
}

// ADAA2 tape/console saturation drive gain, wet blend and RMS-matched makeup gain.
inline double driveInputGain(double drive) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(drive, 0.0, 1.0);
    return 1.0 + 18.0 * d;
}

inline double driveWetMix(double drive) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(drive, 0.0, 1.0);
    return 1.0 - (1.0 - d) * (1.0 - d);
}

inline double driveMakeupGain(double drive) noexcept HBA_NONBLOCKING {
    const double g = driveInputGain(drive);
    return 1.0 / std::pow(g, 0.76);
}

// Static transfer curve drawn by the Tone page and verified against ADAA2 at DC/low-frequency ramp.
inline double evalDriveStatic(double x, double drive) noexcept HBA_NONBLOCKING {
    const double d = std::clamp(drive, 0.0, 1.0);
    if (d <= 1.0e-6)
        return x;
    const double g = driveInputGain(d);
    const double wet = driveWetMix(d);
    const double makeup = driveMakeupGain(d);
    const double sat = std::tanh(g * x);
    return (1.0 - wet) * x + wet * sat * makeup;
}

// Exact digital magnitude response of the 23-model Studio Filter (at oversampled rate `filterRate`) + 1 kHz Tilt
// (at base `sampleRate`). Not for the audio thread.
inline double filterAndTiltGain(hba::dsp::FilterModel model, bool filterOn, double cutoffHz, double res, double shape,
                                double tiltDb, double hz, double sampleRate, double filterRate) noexcept {
    double mag = 1.0;
    if (filterOn && hba::dsp::filterInfo(model).response) {
        const auto rate = hba::dsp::FilterRate::make(filterRate);
        hba::dsp::FilterCoefs coefs;
        coefs.set({model, cutoffHz, res, shape, true}, rate);
        const hba::dsp::FilterResponse resp(coefs);
        mag *= std::abs(resp(hz));
    }
    if (std::abs(tiltDb) > 1.0e-5)
        mag *= std::abs(hba::dsp::response::tiltResponse(hz, tiltDb, sampleRate));
    return mag;
}

// Exact bilinear magnitude of each band of the LR4 ThreeBandSplit (low, mid, high) at `hz`. Not for the audio thread.
inline void threeBandMagnitudes(double lowSplitHz, double highSplitHz, double hz, double sampleRate, double& lowMag,
                                double& midMag, double& highMag) noexcept {
    const double lo = std::clamp(lowSplitHz, 40.0, 600.0);
    const double hi = std::clamp(highSplitHz, std::max(lo * 1.5, 800.0), 12000.0);
    const auto loLp = hba::dsp::response::lr4Lp(hz, lo, sampleRate);
    const auto loHp = hba::dsp::response::lr4Hp(hz, lo, sampleRate);
    const auto hiLp = hba::dsp::response::lr4Lp(hz, hi, sampleRate);
    const auto hiHp = hba::dsp::response::lr4Hp(hz, hi, sampleRate);
    // ThreeBandSplit: low = AP_hi(LP_lo), mid = LP_hi(HP_lo), high = HP_hi(HP_lo); |AP_hi| == 1.
    lowMag = std::abs(loLp);
    midMag = std::abs(loHp * hiLp);
    highMag = std::abs(loHp * hiHp);
}

} // namespace tl
