// SPDX-License-Identifier: AGPL-3.0-or-later
// The filter at Reach as one law with two readers: the engine runs it (engine/src/voice_core.h) and the
// Filter page draws it (ui/src/graph_curves.cpp); tests/engine/PictureTruthTests.cpp holds the two together.
//
// Every type runs at the oversampled rate fo (the host's rate times Quality's factor) at the cutoff
// fc = min(Reach x f0, 0.45 fo), and is a TPT (bilinear) filter: at a frequency f it plays its analogue
// prototype read at W = tan(pi f / fo) / tan(pi fc / fo) (hba::dsp::probe::bilinearRatio), exactly, up to
// Nyquist. The prototypes, small-signal (every saturator in a loop at its unit slope), s = jW:
//   Clean     Butterworth 4 (two SVF sections), 1 / sqrt(1 + W^8) in level; ignores Resonance and Drive
//   Ladder    drive (1 + 0.4 k) / ((1 + s)^4 + k),  k = 1.05 x 4 x res
//   Post-P1   drive (1 + 0.32 r) / ((1 + s)^4 + k), k = 4.65 r (0.62 + 0.38 r), no make-up
//   Sallen-Key drive / (s^2 + (2 - k) s + 1),       k = 1.05 x 2 x res
//   Low-pass  drive / (s^2 + d s + 1)
//   Notch     drive (s^2 + 1) / (s^2 + d s + 1),    d = sqrt2 (1 - 0.98 res)
// with drive = 10^(24 x Filter drive / 20). The decimator back to the host's rate removes everything
// from the host's Nyquist up. In the Pre position a Clean low-pass at 4 x Reach runs after the fold.
#pragma once

#include "tf/params.h"

#include <hba/dsp/crossover.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/filter_response.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/probe.h>
#include <hba/dsp/va_filter.h>

#include <algorithm>
#include <cmath>
#include <complex>

namespace tf {

// Pitch-tracked cutoffs stay below this fraction of the rate they run at.
inline constexpr double kMaxFilterRatio = 0.45;
// Filter drive's range in dB: the gain into every type but Clean.
inline constexpr double kFilterMaxDriveDb = 24.0;
// In the Pre position, the Clean low-pass that bounds the fold sits this many times above Reach.
inline constexpr double kTopHarmonicRatio = 4.0;

// Cutoff in Hz for `cutoffHz` (28..18000 Hz) pivoted around C2 (65.406 Hz) by `keytrack` (0..1).
inline double filterCutoffHz(double cutoffHz, double keytrack, double f0, double osRate) noexcept HBA_NONBLOCKING {
    const double ratio = std::pow(std::max(f0, 16.0) / 65.40639132514966, std::clamp(keytrack, 0.0, 1.0));
    return std::clamp(cutoffHz * ratio, 20.0, kMaxFilterRatio * osRate);
}
// Compatibility 3-arg overload (fixed Hz cutoff without keytrack).
inline double filterCutoffHz(double cutoffHz, double /*f0*/, double osRate) noexcept HBA_NONBLOCKING {
    return std::clamp(cutoffHz, 20.0, kMaxFilterRatio * osRate);
}
// In the Pre position, a gentle bounding low-pass sits four times above Filter 1's cutoff.
inline double topCutoffHz(double cutoffHz, double keytrack, double f0, double osRate) noexcept HBA_NONBLOCKING {
    return std::min(kTopHarmonicRatio * filterCutoffHz(cutoffHz, keytrack, f0, osRate), kMaxFilterRatio * osRate);
}
// Filter drive (0..1) as the linear gain into the filter.
inline double filterDriveGain(double filterDrive) noexcept HBA_NONBLOCKING {
    return hba::dsp::dbToGain(kFilterMaxDriveDb * filterDrive);
}

// Resonance (0..1) to each type's feedback or damping.
inline double ladderFeedback(double res) noexcept HBA_NONBLOCKING {
    return 1.05 * hba::dsp::TptLadder::kSelfOscillation * std::clamp(res, 0.0, 1.0);
}
// The ladder's passband loss, 1 / (1 + k), made up part way.
inline double ladderMakeup(double k) noexcept HBA_NONBLOCKING { return 1.0 + 0.4 * k; }
inline double korg35Feedback(double res) noexcept HBA_NONBLOCKING {
    return 1.05 * hba::dsp::TptKorg35::kSelfOscillation * std::clamp(res, 0.0, 1.0);
}
// SVF damping k = 1 / Q, Q from Butterworth (0.707) up to about 35.
inline double svfDamping(double res) noexcept HBA_NONBLOCKING {
    return std::sqrt(2.0) * (1.0 - 0.98 * std::clamp(res, 0.0, 1.0));
}
// Post-P1 is hba::dsp::TptPostPole1Ladder, which keeps these laws inside it; the truth test measures that
// class against them.
inline double postPole1Feedback(double res) noexcept HBA_NONBLOCKING {
    const double r = std::clamp(res, 0.0, 1.0);
    return 4.65 * r * (0.62 + 0.38 * r);
}
inline double postPole1InputGain(double res) noexcept HBA_NONBLOCKING { return 1.0 + 0.32 * std::clamp(res, 0.0, 1.0); }

// Filter A types 6..15 delegate to the shared studio filter catalogue (hba::dsp::Filter).
constexpr bool isSharedFilter(FilterType type) noexcept HBA_NONBLOCKING {
    return static_cast<int>(type) >= static_cast<int>(FilterType::lp24);
}

constexpr hba::dsp::FilterModel filterTypeToSharedModel(FilterType type) noexcept HBA_NONBLOCKING {
    switch (type) {
    case FilterType::lp24:
        return hba::dsp::FilterModel::lp24;
    case FilterType::hp12:
        return hba::dsp::FilterModel::hp12;
    case FilterType::bp12:
        return hba::dsp::FilterModel::bp12;
    case FilterType::bp24:
        return hba::dsp::FilterModel::bp24;
    case FilterType::peak:
        return hba::dsp::FilterModel::peak;
    case FilterType::allpass:
        return hba::dsp::FilterModel::allpass;
    case FilterType::vowel:
        return hba::dsp::FilterModel::vowel;
    case FilterType::stagger5:
        return hba::dsp::FilterModel::stagger5;
    case FilterType::combPos:
        return hba::dsp::FilterModel::combPos;
    case FilterType::combNeg:
        return hba::dsp::FilterModel::combNeg;
    default:
        return hba::dsp::FilterModel::thru;
    }
}

constexpr hba::dsp::FilterModel filter2TypeToSharedModel(Filter2Type type) noexcept HBA_NONBLOCKING {
    switch (type) {
    case Filter2Type::off:
        return hba::dsp::FilterModel::thru;
    case Filter2Type::lp12:
        return hba::dsp::FilterModel::lp12;
    case Filter2Type::lp24:
        return hba::dsp::FilterModel::lp24;
    case Filter2Type::hp12:
        return hba::dsp::FilterModel::hp12;
    case Filter2Type::bp12:
        return hba::dsp::FilterModel::bp12;
    case Filter2Type::bp24:
        return hba::dsp::FilterModel::bp24;
    case Filter2Type::notch:
        return hba::dsp::FilterModel::notch;
    case Filter2Type::peak:
        return hba::dsp::FilterModel::peak;
    case Filter2Type::allpass:
        return hba::dsp::FilterModel::allpass;
    case Filter2Type::ladder24:
        return hba::dsp::FilterModel::ladder24;
    case Filter2Type::ms20:
        return hba::dsp::FilterModel::ms20;
    case Filter2Type::vowel:
        return hba::dsp::FilterModel::vowel;
    case Filter2Type::stagger5:
        return hba::dsp::FilterModel::stagger5;
    case Filter2Type::combPos:
        return hba::dsp::FilterModel::combPos;
    case Filter2Type::combNeg:
        return hba::dsp::FilterModel::combNeg;
    case Filter2Type::freqShift:
        return hba::dsp::FilterModel::freqShift;
    }
    return hba::dsp::FilterModel::thru;
}

// Split routing crossover frequency (125..2000 Hz controlled by Filter Mix 0..1):
// lows feed Filter 1, highs feed Filter 2 via a complementary 1-pole TPT split (H_lp + H_hp = 1).
inline double splitCrossoverHz(double filterMix) noexcept HBA_NONBLOCKING {
    return 125.0 * std::exp2(4.0 * std::clamp(filterMix, 0.0, 1.0));
}

// The resonance at which the type's linear loop reaches self-oscillation (the ladders at k = 4, the
// Sallen-Key at k = 2); 1 for the types that never do. Below it the response at the cutoff rises
// monotonically with resonance.
inline double filterSelfOscillationRes(FilterType type) noexcept {
    switch (type) {
    case FilterType::ladder:
        return hba::dsp::TptLadder::kSelfOscillation / (1.05 * hba::dsp::TptLadder::kSelfOscillation);
    case FilterType::ms20:
        return hba::dsp::TptKorg35::kSelfOscillation / (1.05 * hba::dsp::TptKorg35::kSelfOscillation);
    case FilterType::postPole1: {
        // 4.65 r (0.62 + 0.38 r) = 4: 1.767 r^2 + 2.883 r - 4 = 0.
        constexpr double a = 4.65 * 0.38, b = 4.65 * 0.62, c = -hba::dsp::TptLadder::kSelfOscillation;
        return (-b + std::sqrt(b * b - 4.0 * a * c)) / (2.0 * a);
    }
    case FilterType::stagger5:
        return 0.80;
    default:
        break;
    }
    return 1.0;
}

inline double filter2SelfOscillationRes(Filter2Type type) noexcept {
    switch (type) {
    case Filter2Type::ladder24:
        return 0.8957;
    case Filter2Type::ms20:
        return hba::dsp::TptKorg35::kSelfOscillation / hba::dsp::filter_law::kMs20Feedback;
    case Filter2Type::stagger5:
        return 0.80;
    default:
        break;
    }
    return 1.0;
}

// The type's analogue prototype at s = jW, `drive` the linear gain into it (Clean ignores it and
// Resonance). Only used for the six built-in models (0..5); models 6..15 use hba::dsp::FilterResponse.
inline std::complex<double> filterPrototype(FilterType type, double w, double res, double drive) noexcept {
    using C = std::complex<double>;
    const C s{0.0, w}, one{1.0, 0.0};
    constexpr double kUnder = 1.0 - 1.0e-6;
    switch (type) {
    case FilterType::clean:
        return one / ((s * s + hba::dsp::kButterworth4K1 * s + one) * (s * s + hba::dsp::kButterworth4K2 * s + one));
    case FilterType::ladder: {
        const double k = std::min(ladderFeedback(res), kUnder * hba::dsp::TptLadder::kSelfOscillation);
        const C p = (one + s) * (one + s);
        return drive * ladderMakeup(k) / (p * p + k);
    }
    case FilterType::postPole1: {
        const double k = std::min(postPole1Feedback(res), kUnder * hba::dsp::TptLadder::kSelfOscillation);
        const C p = (one + s) * (one + s);
        return drive * postPole1InputGain(res) / (p * p + k);
    }
    case FilterType::ms20: {
        const double k = std::min(korg35Feedback(res), kUnder * hba::dsp::TptKorg35::kSelfOscillation);
        return drive / (s * s + (2.0 - k) * s + one);
    }
    case FilterType::lowpass:
        return drive / (s * s + svfDamping(res) * s + one);
    case FilterType::notch:
        return drive * (s * s + one) / (s * s + svfDamping(res) * s + one);
    default:
        break;
    }
    return one;
}

// Cached evaluator for both filters and their composite routing: computes FilterRate and FilterResponse
// once per frame/sweep so graphing hundreds of frequency points is near-free.
class DualFilterLaw {
  public:
    void set(FilterRouting routing, FilterType typeA, double cutA, double resA, double driveA, Filter2Type typeB,
             double cutB, double resB, double mix, double osRate, double hostRate) noexcept {
        routing_ = routing;
        typeA_ = typeA;
        typeB_ = typeB;
        cutA_ = cutA;
        resA_ = resA;
        driveA_ = driveA;
        mix_ = std::clamp(mix, 0.0, 1.0);
        osRate_ = osRate;
        hostRate_ = hostRate;
        splitG_ = hba::dsp::SvfCoefs::prewarp(std::min(splitCrossoverHz(mix_), kMaxFilterRatio * osRate_), osRate_);

        const bool needRate = isSharedFilter(typeA_) || typeB_ != Filter2Type::off;
        if (needRate) {
            rate_ = hba::dsp::FilterRate::make(osRate_);
            if (isSharedFilter(typeA_)) {
                hba::dsp::FilterCoefs ca;
                ca.set({filterTypeToSharedModel(typeA_), cutA_, resA_, 0.5, true}, rate_);
                respA_.set(ca);
            }
            if (typeB_ != Filter2Type::off) {
                hba::dsp::FilterCoefs cb;
                cb.set({filter2TypeToSharedModel(typeB_), cutB, resB, 0.5, true}, rate_);
                respB_.set(cb);
            }
        }
    }

    std::complex<double> responseA(double hz) const noexcept {
        if (hz >= 0.5 * hostRate_)
            return {};
        const double f = std::max(hz, 0.0);
        if (isSharedFilter(typeA_))
            return driveA_ * respA_(f);
        return filterPrototype(typeA_, hba::dsp::probe::bilinearRatio(f, cutA_, osRate_), resA_, driveA_);
    }

    std::complex<double> responseB(double hz) const noexcept {
        if (hz >= 0.5 * hostRate_)
            return {};
        if (typeB_ == Filter2Type::off || typeB_ == Filter2Type::freqShift)
            return {1.0, 0.0};
        return respB_(std::max(hz, 0.0));
    }

    std::complex<double> composite(double hz) const noexcept {
        if (hz >= 0.5 * hostRate_)
            return {};
        const auto h1 = responseA(hz);
        if (typeB_ == Filter2Type::off)
            return h1;
        const auto h2 = responseB(hz);
        switch (routing_) {
        case FilterRouting::serial:
        case FilterRouting::interFold:
            return h1 * ((1.0 - mix_) + mix_ * h2);
        case FilterRouting::parallel:
            return (1.0 - mix_) * h1 + mix_ * h2;
        case FilterRouting::split: {
            const double w =
                std::tan(hba::dsp::kPi * std::min(std::max(hz, 0.0), 0.4999 * osRate_) / osRate_) / splitG_;
            const std::complex<double> s{0.0, w};
            const std::complex<double> one{1.0, 0.0};
            const auto lp = one / (one + s);
            const auto hp = s / (one + s);
            return lp * h1 + hp * h2;
        }
        }
        return h1;
    }

    double responseADb(double hz) const noexcept {
        return 20.0 * std::log10(std::max(std::abs(responseA(hz)), 1.0e-12));
    }
    double responseBDb(double hz) const noexcept {
        return 20.0 * std::log10(std::max(std::abs(responseB(hz)), 1.0e-12));
    }
    double compositeDb(double hz) const noexcept {
        return 20.0 * std::log10(std::max(std::abs(composite(hz)), 1.0e-12));
    }

  private:
    FilterRouting routing_ = FilterRouting::serial;
    FilterType typeA_ = FilterType::clean;
    Filter2Type typeB_ = Filter2Type::off;
    double cutA_ = 1000.0, resA_ = 0.0, driveA_ = 1.0, mix_ = 0.5;
    double osRate_ = 192000.0, hostRate_ = 48000.0, splitG_ = 0.01;
    hba::dsp::FilterRate rate_{};
    hba::dsp::FilterResponse respA_{}, respB_{};
};

// What Filter A does at `hz` (its gain and phase), cut at `cutoffHz` (filterCutoffHz), running at
// `osRate` inside a host at `hostRate`.
inline std::complex<double> filterResponse(FilterType type, double hz, double cutoffHz, double res, double drive,
                                           double osRate, double hostRate) noexcept {
    if (hz >= 0.5 * hostRate)
        return {};
    if (!isSharedFilter(type))
        return filterPrototype(type, hba::dsp::probe::bilinearRatio(std::max(hz, 0.0), cutoffHz, osRate), res, drive);
    DualFilterLaw law;
    law.set(FilterRouting::serial, type, cutoffHz, res, drive, Filter2Type::off, cutoffHz, 0.0, 0.0, osRate, hostRate);
    return law.responseA(hz);
}

// The same in dB (-240 dB for nothing at all).
inline double filterResponseDb(FilterType type, double hz, double cutoffHz, double res, double drive, double osRate,
                               double hostRate) noexcept {
    return 20.0 *
           std::log10(std::max(std::abs(filterResponse(type, hz, cutoffHz, res, drive, osRate, hostRate)), 1.0e-12));
}

inline std::complex<double> filter2Response(Filter2Type type, double hz, double cutoffHz, double res, double osRate,
                                            double hostRate) noexcept {
    if (hz >= 0.5 * hostRate)
        return {};
    DualFilterLaw law;
    law.set(FilterRouting::serial, FilterType::clean, cutoffHz, 0.0, 1.0, type, cutoffHz, res, 1.0, osRate, hostRate);
    return law.responseB(hz);
}

inline double filter2ResponseDb(Filter2Type type, double hz, double cutoffHz, double res, double osRate,
                                double hostRate) noexcept {
    return 20.0 * std::log10(std::max(std::abs(filter2Response(type, hz, cutoffHz, res, osRate, hostRate)), 1.0e-12));
}

} // namespace tf
