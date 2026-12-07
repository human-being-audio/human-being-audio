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

// The filter's cutoff in Hz for Reach (harmonics of f0), at the oversampled rate `osRate`.
inline double filterCutoffHz(double reach, double f0, double osRate) noexcept HBA_NONBLOCKING {
    return std::min(reach * f0, kMaxFilterRatio * osRate);
}
// The Pre position's Clean low-pass after the fold.
inline double topCutoffHz(double reach, double f0, double osRate) noexcept HBA_NONBLOCKING {
    return std::min(kTopHarmonicRatio * reach * f0, kMaxFilterRatio * osRate);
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
    case FilterType::clean:
    case FilterType::lowpass:
    case FilterType::notch:
        break;
    }
    return 1.0;
}

// The type's analogue prototype at s = jW, `drive` the linear gain into it (Clean ignores it and
// Resonance). At and past self-oscillation the loop rings at the cutoff by itself and has no
// small-signal response; the prototype there is its limit from below (feedback held a hair under the
// threshold), a spike at the cutoff.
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
    }
    return one;
}

// What the filter does at `hz` (its gain and phase), cut at `cutoffHz` (filterCutoffHz), running at
// `osRate` inside a host at `hostRate`: the prototype at the bilinear ratio, zero from the host's Nyquist up.
inline std::complex<double> filterResponse(FilterType type, double hz, double cutoffHz, double res, double drive,
                                           double osRate, double hostRate) noexcept {
    if (hz >= 0.5 * hostRate)
        return {};
    return filterPrototype(type, hba::dsp::probe::bilinearRatio(std::max(hz, 0.0), cutoffHz, osRate), res, drive);
}

// The same in dB (-240 dB for nothing at all).
inline double filterResponseDb(FilterType type, double hz, double cutoffHz, double res, double drive, double osRate,
                               double hostRate) noexcept {
    return 20.0 *
           std::log10(std::max(std::abs(filterResponse(type, hz, cutoffHz, res, drive, osRate, hostRate)), 1.0e-12));
}

} // namespace tf
