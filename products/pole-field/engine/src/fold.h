// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Second-order antiderivative anti-aliased (ADAA2) waveshaper for pre-, inter-,
// and post-lattice saturation, backed by hba::dsp::MultiShaperAdaa2.
#pragma once

#include "pf/params.h"
#include "pf/response.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>

#include <algorithm>
#include <bit>
#include <cstdint>

namespace pf::dsp {

class Saturator {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        dc_.prepare(10.0, sampleRate);
        xfadeInc_ = 1.0 / std::max(1.0, 0.005 * sampleRate); // 5 ms click-free shaper crossfade
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        dc_.reset();
        shaper_.reset();
        active_ = FoldType::tube;
        prev_ = FoldType::tube;
        xfade_ = 1.0;
        primed_ = false;
    }

    double process(double x, double drive01, double asym01, FoldType type) noexcept HBA_NONBLOCKING {
        if (drive01 <= 1.0e-5) {
            active_ = type;
            prev_ = type;
            xfade_ = 1.0;
            primed_ = false;
            dc_.reset();
            return shaper_.bypass(x);
        }

        if (!primed_) {
            active_ = type;
            prev_ = type;
            xfade_ = 1.0;
            primed_ = true;
        } else if (type != active_) {
            prev_ = active_;
            active_ = type;
            xfade_ = 0.0;
        }

        // Gain, offset, blend and level from the formula the editor draws the transfer with (pf/response.h).
        const auto& stage = stageAt(drive01, asym01);
        double dry = 0.0;
        const double shaped =
            shaper_.process(x, stage.gain, stage.offset, toShaperModel(prev_), toShaperModel(active_), xfade_, dry);
        if (xfade_ < 1.0)
            xfade_ = std::min(1.0, xfade_ + xfadeInc_);

        const double wet = dc_.process(shaped);
        return (1.0 - stage.blend) * dry + stage.blend * wet * stage.comp;
    }

  private:
    // Drive and asym move at most once a base-rate sample, and the oversampled samples between ask again for the
    // stage they had: its exp10 is made only for inputs it has not just made it for, bit for bit.
    const response::DriveStage& stageAt(double drive01, double asym01) noexcept HBA_NONBLOCKING {
        const auto driveBits = std::bit_cast<std::uint64_t>(drive01);
        const auto asymBits = std::bit_cast<std::uint64_t>(asym01);
        if (!stageValid_ || driveBits != stageDrive_ || asymBits != stageAsym_) {
            stage_ = response::driveStage(drive01, asym01);
            stageDrive_ = driveBits;
            stageAsym_ = asymBits;
            stageValid_ = true;
        }
        return stage_;
    }

    hba::dsp::DcBlocker dc_;
    hba::dsp::MultiShaperAdaa2 shaper_{};
    double xfade_ = 1.0;
    double xfadeInc_ = 1.0 / 960.0;
    FoldType active_ = FoldType::tube;
    FoldType prev_ = FoldType::tube;
    bool primed_ = false;
    response::DriveStage stage_{};
    std::uint64_t stageDrive_ = 0;
    std::uint64_t stageAsym_ = 0;
    bool stageValid_ = false;
};

} // namespace pf::dsp
