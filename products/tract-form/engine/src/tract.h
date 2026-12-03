// The tract: five parallel band-passes with alternating sign, one bank per
// channel. The vowels, their interpolation, the loudness constants and each
// band's coefficients are tf/tract_law.h's (the Tract page draws the same law);
// here they are smoothed and run.
#pragma once

#include "tf/nonblocking.h"
#include "tf/tract_law.h"

#include <hba/dsp/control.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace tf::dsp {

// Smoothed formant targets become SVF coefficients at control rate; between
// control points g, k and the gains move linearly, and a1..a3 are recomputed
// from them every sample.
class TractCoefs {
public:
    void setTarget(const FormantTargets& t, double sampleRate, int steps) noexcept TF_NONBLOCKING {
        for (std::size_t i = 0; i < kFormantCount; ++i) {
            const FormantBand b = formantBand(t, i, sampleRate);
            g_[i].to(b.g, steps);
            k_[i].to(b.k, steps);
            gain_[i].to(b.gain, steps);
        }
        comp_.to(hba::dsp::dbToGain(t.compDb), steps);
    }
    void snap(const FormantTargets& t, double sampleRate) noexcept TF_NONBLOCKING {
        setTarget(t, sampleRate, 0);
        for (std::size_t i = 0; i < kFormantCount; ++i) {
            g_[i].increment = k_[i].increment = gain_[i].increment = 0.0;
        }
        comp_.increment = 0.0;
        refresh();
    }
    // Moves one sample along the ramps.
    void advance() noexcept TF_NONBLOCKING {
        for (std::size_t i = 0; i < kFormantCount; ++i) {
            g_[i].next();
            k_[i].next();
            gain_[i].next();
        }
        comp_.next();
        refresh();
    }
    const std::array<hba::dsp::SvfCoefs, kFormantCount>& coefs() const noexcept TF_NONBLOCKING { return coefs_; }
    const std::array<double, kFormantCount>& gains() const noexcept TF_NONBLOCKING { return gains_; }
    double comp() const noexcept TF_NONBLOCKING { return comp_.value; }

private:
    void refresh() noexcept TF_NONBLOCKING {
        for (std::size_t i = 0; i < kFormantCount; ++i) {
            coefs_[i] = hba::dsp::SvfCoefs::fromGK(g_[i].value, k_[i].value);
            gains_[i] = gain_[i].value;
        }
    }

    std::array<hba::dsp::Ramp, kFormantCount> g_{}, k_{}, gain_{};
    hba::dsp::Ramp comp_{};
    std::array<hba::dsp::SvfCoefs, kFormantCount> coefs_{};
    std::array<double, kFormantCount> gains_ {};
};

class TractChannel {
public:
    void reset() noexcept TF_NONBLOCKING {
        for (auto& s : state_) s.reset();
    }
    // Returns (1 - amount) x + amount comp sum.
    double process(const TractCoefs& c, double amount, double x) noexcept TF_NONBLOCKING {
        double sum = 0.0;
        const auto& coefs = c.coefs();
        const auto& gains = c.gains();
        for (std::size_t i = 0; i < kFormantCount; ++i) sum += gains[i] * state_[i].bandpass(coefs[i], x);
        return (1.0 - amount) * x + amount * c.comp() * sum;
    }

private:
  std::array<hba::dsp::SvfState, kFormantCount> state_{};
};

}
