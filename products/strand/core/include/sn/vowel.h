// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/svf.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <cmath>
#include <complex>

namespace sn {

struct VowelLaw {
    using Filter = hba::dsp::VowelFilter;
    double position = 0., focus = .42, mix = 0.;
    static constexpr double kSend = 2.3;

    Filter::Coefs coefficients(double rate) const noexcept HBA_NONBLOCKING {
        return Filter::Coefs::make(120. * std::exp2(6. * position), focus, rate);
    }

    // The parallel return sums with the dry signal in complex amplitude.
    static double gainDb(const Filter::Coefs& c, double mix, double hz, double rate) noexcept {
        std::complex<double> wet{};
        const double g = hba::dsp::SvfCoefs::prewarp(hz, rate);
        for (std::size_t i = 0; i < c.formants.size(); ++i) {
            const auto& f = c.formants[i];
            const hba::dsp::response::SvfPrototype section({0., g / f.g}, f.k);
            wet += Filter::kGains[i] * section.band();
        }
        return 20. * std::log10(std::abs(1. + mix * kSend * Filter::kOutputGain * wet));
    }
};

class VowelBus {
    VowelLaw::Filter left_, right_;
    VowelLaw::Filter::Coefs coefs_;
    VowelLaw played_{}, target_{};
    double rate_ = 0., alpha_ = 0.;
    bool enabled_ = false;
    int refresh_ = 0;

  public:
    void reset() noexcept HBA_NONBLOCKING {
        enabled_ = false;
        refresh_ = 0;
        left_.reset();
        right_.reset();
    }
    bool set(VowelLaw values, double rate, bool first) noexcept HBA_NONBLOCKING {
        if (values.mix == 0. && (!enabled_ || played_.mix < 1.e-7)) {
            if (enabled_)
                reset();
            return false;
        }
        if (rate != rate_) {
            reset();
            rate_ = rate;
            alpha_ = 1. - std::exp(-1. / (.004 * rate));
        }
        target_ = values;
        if (!enabled_) {
            played_ = target_;
            if (!first)
                played_.mix = 0.;
            coefs_ = played_.coefficients(rate_);
            enabled_ = true;
        }
        return true;
    }
    const VowelLaw& played() const noexcept HBA_NONBLOCKING { return played_; }
    void add(double inputL, double inputR, double& left, double& right) noexcept HBA_NONBLOCKING {
        played_.mix += alpha_ * (target_.mix - played_.mix);
        // Move the perceptual coordinates smoothly. Share one set of poles
        // across the stereo pair, refreshing only while the shape moves.
        if (played_.position != target_.position || played_.focus != target_.focus) {
            const auto follow = [this](double& x, double end) noexcept HBA_NONBLOCKING {
                x = std::abs(end - x) < 1.e-7 ? end : x + alpha_ * (end - x);
            };
            follow(played_.position, target_.position);
            follow(played_.focus, target_.focus);
            if (++refresh_ == 8 || (played_.position == target_.position && played_.focus == target_.focus)) {
                refresh_ = 0;
                coefs_ = played_.coefficients(rate_);
            }
        }
        const double send = VowelLaw::kSend * played_.mix;
        left += send * left_.process(inputL, coefs_);
        right += send * right_.process(inputR, coefs_);
    }
};

} // namespace sn
