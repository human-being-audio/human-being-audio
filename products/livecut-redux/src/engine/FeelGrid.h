// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/BreakFeel.h"
#include "engine/Humanise.h"
#include "engine/SwingGrid.h"
#include "hba/dsp/nonblocking.h"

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
    };

    void set(const Settings& settings, const BreakFeel& feel, double beatsPerBar) noexcept HBA_NONBLOCKING {
        swing = settings.swing;
        humanise = settings.humanise;
        beats = beatsPerBar;
        bool follows = false;
        for (std::size_t i = 1; i < BreakFeel::kSteps; ++i)
            follows |= settings.groove > 0 && feel.has(i);
        bends = beats >= 1 && (follows || humanise.amount > 0);
        if (!bends)
            return;
        steps = std::min(kMostSteps, static_cast<std::size_t>(std::ceil(beats * 4 - 1e-9)));
        const double groove = follows ? std::min(1., settings.groove) : 0;
        // A step the break leaves empty lies between its neighbours, which keeps the places in order.
        std::array<double, kMostSteps + 1> own{};
        std::size_t from = 0;
        for (std::size_t i = 1; i <= steps; ++i) {
            const bool end = i == steps;
            const auto step = i % BreakFeel::kSteps;
            if (!end && !(follows && feel.has(step)))
                continue;
            own[i] = end ? 0 : feel.offset(step);
            for (std::size_t j = from + 1; j < i; ++j)
                own[j] = own[from] + (own[i] - own[from]) * (straight(j) - straight(from)) /
                                         (straight(i) - straight(from));
            from = i;
        }
        for (std::size_t i = 0; i <= steps; ++i) {
            const double at = straight(i);
            const double swung = SwingGrid::toPhysical(at, beats, swing).value_or(at);
            read[i] = at + groove * own[i];
            played[i] = read[i] + (1 - groove) * (swung - at);
        }
    }

    // Whether the places differ from Swing's.
    bool bent() const noexcept HBA_NONBLOCKING { return bends; }
    // Whether they differ from the straight grid's in a bar this long. Swing moves whole quarters' off-beats only.
    bool warps(double beatsPerBar) const noexcept HBA_NONBLOCKING {
        return beatsPerBar >= 1 && (bends || swing > 50);
    }

    double playedAt(double logical, std::int64_t bar) const noexcept HBA_NONBLOCKING {
        logical = std::clamp(logical, 0., beats);
        if (!bends)
            return SwingGrid::toPhysical(logical, beats, swing).value_or(logical);
        const auto i = std::min(steps - 1, static_cast<std::size_t>(logical * 4));
        const double from = place(i, bar);
        return from + (place(i + 1, bar) - from) * (logical - straight(i)) / (straight(i + 1) - straight(i));
    }

    // playedAt's inverse: the place that plays at `physical`.
    double placeAt(double physical, std::int64_t bar) const noexcept HBA_NONBLOCKING {
        physical = std::clamp(physical, 0., beats);
        if (!bends)
            return SwingGrid::toLogical(physical, beats, swing).value_or(physical);
        auto i = std::min(steps - 1, static_cast<std::size_t>(physical * 4));
        while (i > 0 && place(i, bar) > physical)
            --i;
        while (i + 1 < steps && place(i + 1, bar) <= physical)
            ++i;
        const double from = place(i, bar), to = place(i + 1, bar);
        return straight(i) + (straight(i + 1) - straight(i)) * (physical - from) / (to - from);
    }

    double readAt(double logical) const noexcept HBA_NONBLOCKING {
        logical = std::clamp(logical, 0., beats);
        if (!bends)
            return logical;
        const auto i = std::min(steps - 1, static_cast<std::size_t>(logical * 4));
        return read[i] + (read[i + 1] - read[i]) * (logical - straight(i)) / (straight(i + 1) - straight(i));
    }

  private:
    static constexpr std::size_t kMostSteps = 64;

    double straight(std::size_t i) const noexcept HBA_NONBLOCKING {
        return i >= steps ? beats : .25 * static_cast<double>(i);
    }
    double place(std::size_t i, std::int64_t bar) const noexcept HBA_NONBLOCKING {
        return i == 0 || i >= steps ? played[i] : played[i] + humanise.delay(bar, i, played[i + 1] - played[i]);
    }

    double swing = 50, beats = 4;
    Humanise humanise{};
    bool bends = false;
    std::size_t steps = 0;
    std::array<double, kMostSteps + 1> read{}, played{};
};

} // namespace livecut::engine
