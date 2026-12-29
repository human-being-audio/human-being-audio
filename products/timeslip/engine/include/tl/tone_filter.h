// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/filter.h>

#include <array>
#include <cstddef>

namespace tl {

// The old response keeps sounding while the incoming circuit starts with empty memories.
// A third model request during the changeover waits for one of the two paths to be free.
class ToneFilter {
    using Model = hba::dsp::FilterModel;
    struct Path {
        hba::dsp::FilterCoefs coefs{};
        std::array<hba::dsp::Filter, 2> channels{};

        void reset() noexcept HBA_NONBLOCKING {
            for (auto& ch : channels)
                ch.reset();
        }

        void process(double& l, double& r) noexcept HBA_NONBLOCKING {
            if (coefs.model == Model::thru)
                return;
            l = channels[0].process(coefs, l, -1.0);
            r = channels[1].process(coefs, r, 1.0);
        }
    };

  public:
    void prepare(double rate) {
        rate_ = hba::dsp::FilterRate::make(rate);
        for (auto& path : paths_)
            for (auto& ch : path.channels)
                ch.prepare(rate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        primed_ = false;
        current_ = 0;
        paths_[0].reset();
        fade_.snap(1.0);
    }

    bool beginSample(const hba::dsp::FilterSpec& spec, int steps) noexcept HBA_NONBLOCKING {
        const bool switchModel = primed_ && paths_[current_].coefs.model != spec.model;
        if (switchModel && fade_.remaining == 0) {
            current_ = 1 - current_;
            paths_[current_].reset();
            fade_.snap(0.0);
            fade_.to(1.0, steps);
            paths_[current_].coefs.set(spec, rate_);
        } else if (!switchModel) {
            paths_[current_].coefs.set(spec, rate_);
        }
        primed_ = true;
        fade_.next();
        return fade_.remaining > 0 || paths_[current_].coefs.model != Model::thru;
    }

    void process(double& l, double& r) noexcept HBA_NONBLOCKING {
        double fromL = l, fromR = r;
        paths_[current_].process(l, r);
        if (fade_.remaining > 0) {
            paths_[1 - current_].process(fromL, fromR);
            l = fromL + fade_.value * (l - fromL);
            r = fromR + fade_.value * (r - fromR);
        }
    }

  private:
    std::array<Path, 2> paths_{};
    hba::dsp::FilterRate rate_{};
    hba::dsp::Ramp fade_{};
    std::size_t current_ = 0;
    bool primed_ = false;
};

} // namespace tl
