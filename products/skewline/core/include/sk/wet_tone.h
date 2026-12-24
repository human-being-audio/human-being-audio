// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/crossover.h>
#include <hba/dsp/tilt.h>
#include <array>

namespace sk {
class WetTone {
  public:
    void reset() noexcept HBA_NONBLOCKING {
        for (int ch = 0; ch < 2; ++ch) {
            const auto u = static_cast<std::size_t>(ch);
            wetSubHp[u].reset();
            tilt[u].reset();
        }
    }

    std::array<double, 2> process(double wetL, double wetR, const hba::dsp::SvfCoefs& split,
                                  const hba::dsp::TiltCoefs& coefs, bool subMono) noexcept HBA_NONBLOCKING {
        // Add only the upper band's EQ difference. Summing low and high LR4 paths would rotate
        // the entire mid signal, including bass protected by the spectral mask.
        const double hiL = wetSubHp[0].process(split, wetL);
        const double hiR = wetSubHp[1].process(split, wetR);
        const double eqL = tilt[0].process(coefs, hiL) - hiL;
        const double eqR = tilt[1].process(coefs, hiR) - hiR;
        if (subMono) {
            const double mid = 0.5 * (wetL + wetR);
            const double side = 0.5 * (hiL - hiR);
            wetL = mid + side;
            wetR = mid - side;
        }
        return {wetL + eqL, wetR + eqR};
    }

  private:
    std::array<hba::dsp::Lr4Highpass, 2> wetSubHp{};
    std::array<hba::dsp::TiltState, 2> tilt{};
};
} // namespace sk
