// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/Primitives.h"
#include "hba/dsp/nonblocking.h"

#include <algorithm>
#include <cstdint>

namespace livecut::engine {

// Humanise's small moves, each the same for its seed, bar and place. Drawn apart from the musical random numbers, as
// Accent's are, so turning it up never changes a pattern. Every move is a delay or a softer cut: a cut can't play what
// hasn't arrived yet, and louder ones could reach the limiter.
struct Humanise {
    static constexpr double kDelayBeats = .045; // at 100%: 16 ms at 172 BPM
    static constexpr double kRoom = .6;         // of the way to the next place, at most
    static constexpr double kLevel = .3;        // 3 dB

    double amount = 0;
    std::uint32_t seed = 1;

    // In beats, for a place with `room` beats before the next.
    double delay(std::int64_t bar, std::uint64_t place, double room) const noexcept HBA_NONBLOCKING {
        return amount <= 0 ? 0 : amount * draw(bar, place, 0x74696d65ULL) * std::min(kDelayBeats, kRoom * room);
    }
    float gain(std::int64_t bar, std::uint64_t cut) const noexcept HBA_NONBLOCKING {
        return amount <= 0 ? 1.f : static_cast<float>(1 - kLevel * amount * draw(bar, cut, 0x6c6576656cULL));
    }

  private:
    double draw(std::int64_t bar, std::uint64_t place, std::uint64_t what) const noexcept HBA_NONBLOCKING {
        const auto here = mix64(static_cast<std::uint64_t>(bar) ^ (static_cast<std::uint64_t>(seed) << 32) ^ what);
        return static_cast<double>(mix64(here ^ (place * 0x9e3779b97f4a7c15ULL)) >> 40) / 16777216.;
    }
};

} // namespace livecut::engine
