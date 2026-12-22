// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/DrumHits.h"
#include "hba/dsp/nonblocking.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

namespace livecut::engine {

// The incoming break's own timing: how early or late its hits come on each sixteenth of a bar, in beats, averaged over
// the bars with the latest counting most. A step that a bar leaves empty keeps what it had.
class BreakFeel {
  public:
    static constexpr std::size_t kSteps = 64; // a bar of sixteen beats
    // Under half a step, so a hit has one nearest sixteenth and two neighbours pulled towards each other stay in order.
    // An eighth swung past 61% is out of its own step's reach and reads as the next sixteenth, early.
    static constexpr double kReach = .112;

    struct Hit {
        std::size_t step;
        double error; // beats after the step
    };

    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        drums.prepare(sampleRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        drums.reset();
        forget();
    }

    void forget() noexcept HBA_NONBLOCKING {
        errors = {};
        heard = {};
    }

    // The hit that starts on this frame, `beat` beats into a bar of this many sixteenths.
    std::optional<Hit> process(StereoFrame input, DrumHits::Frame frame, double beat,
                               std::size_t bar) noexcept HBA_NONBLOCKING {
        if (!drums.process(input, frame))
            return std::nullopt;
        const auto nearest = std::round(beat * 4);
        // One just ahead of the bar line belongs to it.
        const auto length = static_cast<int>(std::clamp<std::size_t>(bar, 1, kSteps));
        const Hit hit{static_cast<std::size_t>((static_cast<int>(nearest) % length + length) % length),
                      beat - .25 * nearest};
        if (std::abs(hit.error) < kReach) {
            auto& kept = errors[hit.step];
            kept = heard[hit.step] ? .35 * kept + .65 * hit.error : hit.error;
            heard[hit.step] = true;
        }
        return hit;
    }

    double offset(std::size_t step) const noexcept HBA_NONBLOCKING { return errors[step]; }
    bool has(std::size_t step) const noexcept HBA_NONBLOCKING { return heard[step]; }

    DrumHits drums;

  private:
    std::array<double, kSteps> errors{};
    std::array<bool, kSteps> heard{};
};

} // namespace livecut::engine
