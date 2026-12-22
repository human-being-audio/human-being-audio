// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/DrumHits.h"
#include "hba/dsp/nonblocking.h"
#include "lc/telemetry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

namespace livecut::engine {

// Measures the incoming break's own timing, averaged over the bars with the latest counting most. A step keeps what it
// had through a few empty bars, as breaks repeat after up to four and lose a hit to a fill.
class BreakFeel {
  public:
    static constexpr std::size_t kSteps = lc::BreakTiming::kSteps;
    static constexpr int kBarsKept = 8;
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
        measured = {};
        lastBeat = 0;
    }

    // The hit that starts on this frame, `beat` beats into a bar of this many sixteenths.
    std::optional<Hit> process(StereoFrame input, DrumHits::Frame frame, double beat,
                               std::size_t bar) noexcept HBA_NONBLOCKING {
        if (beat < lastBeat - .5)
            nextBar();
        lastBeat = beat;
        if (!drums.process(input, frame))
            return std::nullopt;
        const auto nearest = std::round(beat * 4);
        // One just ahead of the bar line belongs to it.
        const auto length = static_cast<int>(std::clamp<std::size_t>(bar, 1, kSteps));
        const Hit hit{static_cast<std::size_t>((static_cast<int>(nearest) % length + length) % length),
                      beat - .25 * nearest};
        if (std::abs(hit.error) < kReach) {
            auto& late = measured.late[hit.step];
            late = measured.heard[hit.step] ? .35 * late + .65 * hit.error : hit.error;
            measured.heard[hit.step] = true;
            barsLeft[hit.step] = kBarsKept;
        }
        return hit;
    }

    const lc::BreakTiming& timing() const noexcept HBA_NONBLOCKING { return measured; }

    DrumHits drums;

  private:
    void nextBar() noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < kSteps; ++i)
            if (measured.heard[i] && --barsLeft[i] <= 0) {
                measured.heard[i] = false;
                measured.late[i] = 0;
            }
    }

    lc::BreakTiming measured{};
    std::array<int, kSteps> barsLeft{};
    double lastBeat = 0;
};

} // namespace livecut::engine
