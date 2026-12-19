// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "tf/fseq.h"
#include <hba/dsp/svf.h>

namespace tf {
// Two local spectral centroids estimate F1 and F2 independently. Squaring the
// band powers keeps the tail of a strong first formant out of the second.
class Listener {
    static constexpr std::array<double, 16> hz{250,  310,  390,  480,  580,  700,  820,  940,
                                               1110, 1330, 1590, 1900, 2260, 2700, 4700, 6800};
    std::array<hba::dsp::SvfState, hz.size()> filters_{};
    std::array<hba::dsp::SvfCoefs, hz.size()> coefs_{};
    std::array<double, hz.size()> power_{};
    double sr_ = 0., alpha_ = 0., rms_ = 0.;
    double center(std::size_t start, std::size_t end, double low, double span) const noexcept HBA_NONBLOCKING {
        double sum = 0., weighted = 0.;
        for (auto i = start; i < end; i++) {
            const double w = power_[i] * power_[i];
            sum += w;
            weighted += w * hz[i];
        }
        return sum < 1.e-16 ? .5 : std::clamp((weighted / sum - low) / span, 0., 1.);
    }

  public:
    void reset() noexcept HBA_NONBLOCKING { *this = {}; }
    void push(float sample, double sr) noexcept HBA_NONBLOCKING {
        if (sr != sr_) {
            sr_ = sr;
            alpha_ = 1. - std::exp(-1. / (.008 * sr));
            for (std::size_t i = 0; i < hz.size(); i++)
                coefs_[i] = hba::dsp::SvfCoefs::make(hz[i], i < 14 ? 4.2 : 1.6, sr);
        }
        const double x = std::isfinite(sample) ? std::clamp(static_cast<double>(sample), -8., 8.) : 0.;
        rms_ += alpha_ * (x * x - rms_);
        for (std::size_t i = 0; i < hz.size(); i++) {
            const double b = filters_[i].bandpass(coefs_[i], x);
            power_[i] += alpha_ * (b * b - power_[i]);
        }
    }
    Articulation read() const noexcept HBA_NONBLOCKING {
        const float level = static_cast<float>(std::clamp((std::sqrt(rms_) - .0006) * 10., 0., 1.));
        double vowel = 0.;
        for (std::size_t i = 0; i < 14; i++)
            vowel += power_[i];
        const double hiss = power_[14] + power_[15];
        return {static_cast<float>(center(0, 7, 255, 555)), static_cast<float>(center(7, 14, 900, 1580)),
                static_cast<float>(hiss / (hiss + .62 * vowel + 1.e-8)), level};
    }
};
} // namespace tf
