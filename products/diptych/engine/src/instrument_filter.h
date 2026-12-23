// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "dp/instrument.h"

#include <hba/dsp/dual_filter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/svf.h>

#include <array>
#include <cmath>
#include <cstddef>

namespace dp {

class InstrumentFilter {
  public:
    void reset() noexcept HBA_NONBLOCKING {
        nitride_.reset();
        for (auto& section : sections_)
            section.reset();
        target_.instrument = 0;
        remaining_ = 0;
    }

    // Once per host sample, with the rate at which process runs. Each new circuit starts at its exact setting.
    void set(InstrumentSpec spec, double rate) noexcept HBA_NONBLOCKING {
        if (target_.instrument != spec.instrument || rate_ != rate) {
            reset();
            rate_ = rate;
            target_ = spec;
            if (spec.instrument < kFirstKymogram)
                nitrideSpec_ = spec.nitride();
            else
                current_ = design(spec, rate);
            return;
        }
        if (spec.instrument < kFirstKymogram) {
            nitrideSpec_ = spec.nitride();
            return;
        }
        if (remaining_ == 0) {
            if (target_ == spec)
                return;
            target_ = spec;
            next_ = design(spec, rate);
            remaining_ = kKymogramTick;
        }
        advance();
    }

    double process(double x) noexcept HBA_NONBLOCKING {
        if (target_.instrument < kFirstKymogram)
            return nitride_.process(nitrideSpec_, rate_, x);
        for (std::size_t i = 0; i < sections_.size(); ++i) {
            x = sections_[i].mixed(current_[i].svf, x, current_[i].mix);
            if (i + 1 < sections_.size())
                x = hba::dsp::softS1Limit(x, vn::zplane::kStageCeiling);
        }
        return x;
    }

  private:
    // Direct-form history can feed energy back into a moving resonance even when every frozen pole is stable.
    // Play Kymogram's exact sections in the studio SVF instead. Substituting z^-1 = (1 - g*s)/(1 + g*s) gives
    // the denominator s² + k*s + 1 and the numerator mix from svf.h. Positive damping keeps the state passive.
    struct Section {
        hba::dsp::SvfCoefs svf;
        hba::dsp::SvfMix mix;

        static Section make(const vn::Biquad& q) noexcept HBA_NONBLOCKING {
            const double dc = 1.0 + q.a1 + q.a2;
            const double ny = 1.0 - q.a1 + q.a2;
            const double scale = 2.0 / std::sqrt(dc * ny);
            const double k = (1.0 - q.a2) * scale;
            const double high = (q.b0 - q.b1 + q.b2) / ny;
            const double low = (q.b0 + q.b1 + q.b2) / dc;
            return {hba::dsp::SvfCoefs::fromGK(std::sqrt(dc / ny), k),
                    {high, (q.b0 - q.b2) * scale - high * k, low - high}};
        }
    };
    using Bank = std::array<Section, vn::zplane::kMaxSections>;

    static Bank design(InstrumentSpec spec, double rate) noexcept HBA_NONBLOCKING {
        const auto d = vn::zplane::design(spec.kymogram(), rate);
        Bank bank;
        for (std::size_t i = 0; i < bank.size(); ++i)
            bank[i] = Section::make(d.sections[i]);
        return bank;
    }

    // Like Kymogram, redesign once per 32 host samples of movement and glide to the new setting.
    static constexpr int kKymogramTick = 32;
    void advance() noexcept HBA_NONBLOCKING {
        if (remaining_ == 1) {
            current_ = next_;
            remaining_ = 0;
            return;
        }
        const double t = 1.0 / static_cast<double>(remaining_--);
        const auto step = [t](double a, double b) noexcept { return a + (b - a) * t; };
        for (std::size_t i = 0; i < sections_.size(); ++i) {
            auto& c = current_[i];
            const auto& d = next_[i];
            c.svf = hba::dsp::SvfCoefs::fromGK(step(c.svf.g, d.svf.g), step(c.svf.k, d.svf.k));
            c.mix = {step(c.mix.m0, d.mix.m0), step(c.mix.m1, d.mix.m1), step(c.mix.m2, d.mix.m2)};
        }
    }

    InstrumentSpec target_{};
    double rate_ = 0.0;
    dual::FilterSpec nitrideSpec_{};
    dual::VoiceFilter nitride_{};
    std::array<hba::dsp::SvfState, vn::zplane::kMaxSections> sections_{};
    Bank current_{}, next_{};
    int remaining_ = 0;
};

} // namespace dp
