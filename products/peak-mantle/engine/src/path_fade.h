// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A switch between two paths whose phase differs, which would click if it happened in one sample.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

namespace cr {

class PathFade {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        steps_ = static_cast<int>(kSeconds * sampleRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING { primed_ = false; }

    // How much of the second path plays, exactly 0 or 1 once a switch is over. The first call after a reset starts
    // on the path it asks for.
    double step(bool second) noexcept HBA_NONBLOCKING {
        const double end = second ? 1.0 : 0.0;
        if (!primed_)
            ramp_.snap(end);
        else if (second != second_)
            ramp_.to(end, steps_);
        primed_ = true;
        second_ = second;
        const double u = ramp_.next();
        return u * u * (3.0 - 2.0 * u);
    }

    // Whether the second path is silent, and so need not run.
    bool off() const noexcept HBA_NONBLOCKING { return primed_ && !second_ && ramp_.remaining == 0; }

  private:
    static constexpr double kSeconds = 0.008;

    hba::dsp::Ramp ramp_{};
    int steps_ = 384;
    bool second_ = false;
    bool primed_ = false;
};

} // namespace cr
