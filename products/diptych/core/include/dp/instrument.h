// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "dp/params.h"

#include <vn/zplane_law.h>

#include <hba/dsp/control.h>
#include <hba/dsp/dual_response.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>

namespace dp {
namespace dual = hba::dsp::dual;

// Choice zero leaves the studio selector in charge. The next six are Nitride, then Kymogram in its own order.
inline constexpr std::array kNitrideModels{
    dual::FilterModel::sineLp24, dual::FilterModel::compLp24, dual::FilterModel::edgeLp24,
    dual::FilterModel::diode18,  dual::FilterModel::morph12,  dual::FilterModel::phaseWarp,
};
inline constexpr int kFirstKymogram = 1 + static_cast<int>(kNitrideModels.size());

static_assert(kFirstKymogram + vn::kZModelCount == kInstrumentCount, "Keep the Instrument menu and its DSP in sync");

struct InstrumentSpec {
    int instrument = 0;
    double cutoffHz = 1000.0;
    double res = 0.0;
    double shape = 0.5;

    friend bool operator==(const InstrumentSpec&, const InstrumentSpec&) = default;

    dual::FilterSpec nitride() const noexcept HBA_NONBLOCKING {
        return {kNitrideModels[static_cast<std::size_t>(instrument - 1)], cutoffHz, res, shape, true};
    }

    // Kymogram slides the entire pole map. The middle of Diptych's logarithmic cutoff travel plays it as designed.
    vn::zplane::Setting kymogram() const noexcept HBA_NONBLOCKING {
        constexpr double lo = kCutoffMinHz, hi = kCutoffMaxHz;
        const double frequency = std::log2(std::clamp(cutoffHz, lo, hi) / lo) / std::log2(hi / lo);
        return {instrument - kFirstKymogram, shape, frequency, res, 1.0, true};
    }
};

class InstrumentResponse {
  public:
    void set(InstrumentSpec spec, double rate) noexcept {
        rate_ = rate;
        kymogram_ = spec.instrument >= kFirstKymogram;
        if (kymogram_)
            design_ = vn::zplane::design(spec.kymogram(), rate);
        else
            nitride_ = spec.nitride();
    }

    // Parallel routing sums complex gains. Kymogram's magnitude alone would lose the cancellation between paths.
    std::complex<double> operator()(double hz) const noexcept {
        if (!kymogram_)
            return dual::filterComplex(nitride_, hz, rate_);
        const auto z = std::polar(1.0, -hba::dsp::kTwoPi * hz / rate_);
        const auto z2 = z * z;
        std::complex<double> gain = 1.0;
        for (const auto& q : design_.sections)
            gain *= (q.b0 + q.b1 * z + q.b2 * z2) / (1.0 + q.a1 * z + q.a2 * z2);
        return gain;
    }

  private:
    double rate_ = 48000.0;
    bool kymogram_ = false;
    dual::FilterSpec nitride_{};
    vn::zplane::Design design_{};
};

} // namespace dp
