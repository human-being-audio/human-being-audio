// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// LR4 Sub Pivot mono-safe crossover + 1 kHz Tilt EQ law shared by engine and Pickups response display.
#pragma once

#include <hba/dsp/crossover.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/tilt.h>

#include <array>

namespace wk {

class WetTone {
  public:
    void reset() noexcept HBA_NONBLOCKING {
        for (int ch = 0; ch < 2; ++ch) {
            const auto u = static_cast<std::size_t>(ch);
            wetSubHp_[u].reset();
            tilt_[u].reset();
        }
    }

    std::array<double, 2> process(double wetL, double wetR, const hba::dsp::SvfCoefs& split,
                                  const hba::dsp::TiltCoefs& coefs, bool subMono) noexcept HBA_NONBLOCKING {
        const double hiL = wetSubHp_[0].process(split, wetL);
        const double hiR = wetSubHp_[1].process(split, wetR);
        const double eqL = tilt_[0].process(coefs, hiL) - hiL;
        const double eqR = tilt_[1].process(coefs, hiR) - hiR;
        if (subMono) {
            const double mid = 0.5 * (wetL + wetR);
            const double side = 0.5 * (hiL - hiR);
            wetL = mid + side;
            wetR = mid - side;
        }
        return {wetL + eqL, wetR + eqR};
    }

  private:
    std::array<hba::dsp::Lr4Highpass, 2> wetSubHp_{};
    std::array<hba::dsp::TiltState, 2> tilt_{};
};

} // namespace wk
