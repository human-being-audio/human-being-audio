// The fold: x' = g x + 0.5 asym through the studio-shared ADAA2 multi-shaper
// (hba::dsp::MultiShaperAdaa2).
#pragma once

#include "tf/fold_law.h"
#include "tf/nonblocking.h"
#include "tf/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>

#include <cmath>

namespace tf::dsp {

// toShaperModel, the DC blocker's corner and the fold's rate: tf/fold_law.h, which the Fold page draws.

inline double shape(FoldType type, double u) noexcept TF_NONBLOCKING {
    return hba::dsp::evalShaper(toShaperModel(type), u);
}

inline double shapeAntiderivative(FoldType type, double u) noexcept TF_NONBLOCKING {
    return hba::dsp::ad1Shaper(toShaperModel(type), u);
}

class Folder {
public:
    void prepare(double sampleRate) noexcept TF_NONBLOCKING {
        dc_.prepare(kFoldDcHz, sampleRate);
        reset();
    }

    void reset() noexcept TF_NONBLOCKING {
        dc_.reset();
        shaper_.reset();
    }

    // `mix` crossfades from shaper `from` (0) to `to` (1) when the type changes.
    double process(double x, double gain, double offset, double warp, FoldType from, FoldType to,
                   double mix) noexcept TF_NONBLOCKING {
        double dry = 0.0;
        const double wet =
            dc_.process(shaper_.process(x, gain, offset, toShaperModel(from), toShaperModel(to), mix, dry));
        return (1.0 - warp) * dry + warp * wet;
    }

  private:
    hba::dsp::DcBlocker dc_;
    hba::dsp::MultiShaperAdaa2 shaper_{};
};

}
