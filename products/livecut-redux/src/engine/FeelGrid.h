// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/Humanise.h"
#include "engine/SwingGrid.h"
#include "hba/dsp/nonblocking.h"
#include "lc/telemetry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace livecut::engine {

// When a bar's places are played, and where the input has them, in beats from the bar line. Swing plays the straight
// break's off-beats late. Groove trades that for the break's own timing, by its amount: a place is then both played and
// read where the break has it. Humanise delays each sixteenth a little more.
//
// A place is never played before it is read, and the bar line never moves, so a new grid can take over on any bar.
class FeelGrid {
  public:
    struct Settings {
        double swing = 50; // percent, as SwingGrid's
        double groove = 0;
        Humanise humanise{};
        // A cut opens this far ahead of the hit it is placed by, in beats, so one played a little early keeps its
        // attack.
        double lead = 0;
    };

    static std::size_t stepsIn(double beatsPerBar) noexcept HBA_NONBLOCKING {
        return std::clamp<std::size_t>(static_cast<std::size_t>(std::ceil(beatsPerBar * 4 - 1e-9)), 1, kMostSteps);
    }

    // For the bar now starting, though any other can be asked about.
    void set(const Settings& settings, const lc::BreakTiming& timing, double beatsPerBar,
             std::int64_t thisBar) noexcept HBA_NONBLOCKING {
        swing = settings.swing;
        humanise = settings.humanise;
        beats = beatsPerBar;
        bar = thisBar;
        steps = stepsIn(beats);
        const auto follows = [&](std::size_t i) noexcept HBA_NONBLOCKING {
            return settings.groove > 0 && timing.heard[i] && straight(i + 1) - straight(i) >= .25 - 1e-9;
        };
        bool heard = false;
        for (std::size_t i = 1; i < steps; ++i)
            heard |= follows(i);
        bends = beats >= 1 && (heard || humanise.amount > 0);
        if (!bends)
            return;
        // A step the break leaves empty lies between its neighbours, which keeps the places in order.
        std::array<double, kMostSteps + 1> own{};
        std::size_t from = 0;
        for (std::size_t i = 1; i <= steps; ++i) {
            if (i < steps && !follows(i))
                continue;
            own[i] = i < steps ? timing.late[i] - settings.lead : 0;
            for (std::size_t j = from + 1; j < i; ++j)
                own[j] =
                    own[from] + (own[i] - own[from]) * (straight(j) - straight(from)) / (straight(i) - straight(from));
            from = i;
        }
        const double groove = heard ? std::min(1., settings.groove) : 0;
        for (std::size_t i = 0; i <= steps; ++i) {
            const double at = straight(i);
            read[i] = at + groove * own[i];
            played[i] = read[i] + (1 - groove) * (SwingGrid::toPhysical(at, beats, swing).value_or(at) - at);
        }
        for (std::size_t i = 0; i <= steps; ++i)
            loosened[i] = loosen(i, bar);
    }

    // Whether the places differ from Swing's.
    bool bent() const noexcept HBA_NONBLOCKING { return bends; }
    // Whether they differ from the straight grid's in a bar this long. Swing moves the off-beats of whole quarters
    // only.
    bool warps(double beatsPerBar) const noexcept HBA_NONBLOCKING { return beatsPerBar >= 1 && (bends || swing > 50); }

    double playedAt(double logical, std::int64_t inBar) const noexcept HBA_NONBLOCKING {
        logical = std::clamp(logical, 0., beats);
        if (!bends)
            return SwingGrid::toPhysical(logical, beats, swing).value_or(logical);
        const auto i = stepAt(logical);
        const double from = place(i, inBar);
        return from + (place(i + 1, inBar) - from) * (logical - straight(i)) / (straight(i + 1) - straight(i));
    }

    // playedAt's inverse: the place that plays at `physical`.
    double placeAt(double physical, std::int64_t inBar) const noexcept HBA_NONBLOCKING {
        physical = std::clamp(physical, 0., beats);
        if (!bends)
            return SwingGrid::toLogical(physical, beats, swing).value_or(physical);
        auto i = stepAt(physical);
        while (i > 0 && place(i, inBar) > physical)
            --i;
        while (i + 1 < steps && place(i + 1, inBar) <= physical)
            ++i;
        const double from = place(i, inBar), to = place(i + 1, inBar);
        return straight(i) + (straight(i + 1) - straight(i)) * (physical - from) / (to - from);
    }

    double readAt(double logical) const noexcept HBA_NONBLOCKING {
        logical = std::clamp(logical, 0., beats);
        if (!bends)
            return logical;
        const auto i = stepAt(logical);
        return read[i] + (read[i + 1] - read[i]) * (logical - straight(i)) / (straight(i + 1) - straight(i));
    }

  private:
    static constexpr std::size_t kMostSteps = lc::BreakTiming::kSteps;
    using Places = std::array<double, kMostSteps + 1>;

    double straight(std::size_t i) const noexcept HBA_NONBLOCKING {
        return i >= steps ? beats : .25 * static_cast<double>(i);
    }
    std::size_t stepAt(double at) const noexcept HBA_NONBLOCKING {
        return std::min(steps - 1, static_cast<std::size_t>(at * 4));
    }
    double loosen(std::size_t i, std::int64_t inBar) const noexcept HBA_NONBLOCKING {
        return i == 0 || i >= steps ? played[i] : played[i] + humanise.delay(inBar, i, played[i + 1] - played[i]);
    }
    double place(std::size_t i, std::int64_t inBar) const noexcept HBA_NONBLOCKING {
        return inBar == bar ? loosened[i] : loosen(i, inBar);
    }

    double swing = 50, beats = 4;
    Humanise humanise{};
    std::int64_t bar = 0;
    bool bends = false;
    std::size_t steps = 16;
    Places read{}, played{}, loosened{};
};

} // namespace livecut::engine
