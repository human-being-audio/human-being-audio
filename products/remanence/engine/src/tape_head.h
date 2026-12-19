// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Biased tape: the hysteresis head of hba/dsp/wdf.h alone is unbiased tape, whose gain climbs about 8 dB from
// quiet to moderate levels (the Rayleigh region), so quiet repeats fade faster than Feedback says and pick up
// crossover grit. A recorder adds an ultrasonic AC bias, and ideal bias records along the anhysteretic curve:
// linear when quiet, saturating when loud. This head blends that curve with the hysteresis by the formulation's
// bias share and scales the sum to unity gain for quiet signals, so Feedback is the loop gain of a quiet repeat
// and Drive sets only how soon the tape saturates.
#pragma once

#include "rm/tape.h"

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/wdf.h>

#include <algorithm>
#include <cmath>

namespace rm::detail {

class BiasedTapeHead {
  public:
    void prepare(double sampleRate) {
        head_.prepare(sampleRate);
        dcCoef_ = hba::dsp::onePoleCoef(0.018, 1.0 / sampleRate);
        // The head circuit's gain from input to field at 1 kHz, measured once at drive 1.
        hba::dsp::wdf::TapeHeadWdf probe;
        probe.prepare(sampleRate);
        probe.setFormulation(hba::dsp::wdf::TapeFormulation::ferric);
        double in = 0.0, field = 0.0;
        const int n = static_cast<int>(sampleRate * 0.05);
        for (int i = 0; i < n; ++i) {
            const double x = 1.0e-3 * std::sin(hba::dsp::kTwoPi * 1000.0 * i / sampleRate);
            (void)probe.process(x, 1.0, 0.0);
            if (i >= n / 2) {
                in += x * x;
                field += probe.lastH() * probe.lastH();
            }
        }
        fieldPerInput_ = in > 0.0 ? std::sqrt(field / in) : 1.8;
        setFormulation(TapeFormulation::ferric);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        head_.reset();
        dc_ = 0.0;
        recorded_ = 0.0;
    }

    void setFormulation(TapeFormulation f) noexcept HBA_NONBLOCKING {
        head_.setFormulation(wdfFormulation(f));
        const auto p = hba::dsp::wdf::formulationParams(wdfFormulation(f));
        a_ = std::max(p.a, 0.04);
        alpha_ = p.alpha;
        Ms_ = std::max(p.Ms, 0.2);
        share_ = biasShare(f);
        // Quiet-signal magnetisation per unit field: the anhysteretic Ms / 3a, and c times it in the virgin
        // hysteresis (dM/dH at the origin of Jiles-Atherton).
        quietSlope_ = ((1.0 - share_) * std::clamp(p.c, 0.02, 0.95) + share_) / (3.0 * a_);
    }

    double process(double x, double drive, double bias) noexcept HBA_NONBLOCKING {
        (void)head_.process(x, drive, bias);
        const double h = head_.lastH();
        const double m = head_.lastM();
        const double anhysteretic = hba::dsp::wdf::langevin((h + alpha_ * m * Ms_) / a_);
        const double mixed = (1.0 - share_) * m + share_ * anhysteretic;
        recorded_ = mixed;
        dc_ += dcCoef_ * (mixed - dc_);
        const double drv = std::clamp(drive, 0.05, 6.0);
        return (mixed - dc_) / (quietSlope_ * fieldPerInput_ * drv);
    }

    // The head circuit's measured gain from input to field at 1 kHz, at drive 1 (rm/tape.h's kHeadFieldPerInput).
    double fieldPerInput() const noexcept HBA_NONBLOCKING { return fieldPerInput_; }
    double lastH() const noexcept HBA_NONBLOCKING { return head_.lastH(); }
    // What the tape records (the blend the B-H picture draws), as a share of saturation.
    double lastM() const noexcept HBA_NONBLOCKING { return recorded_; }

  private:
    hba::dsp::wdf::TapeHeadWdf head_{};
    double fieldPerInput_ = 1.8;
    double a_ = 0.25, alpha_ = 0.0012, Ms_ = 1.0;
    double share_ = 0.8, quietSlope_ = 1.0;
    double dc_ = 0.0, dcCoef_ = 0.001, recorded_ = 0.0;
};

} // namespace rm::detail
