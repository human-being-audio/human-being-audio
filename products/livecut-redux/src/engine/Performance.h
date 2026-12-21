// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "engine/ExactEquality.h"
#include <lc/params.h>
#include <array>
#include <cmath>
#include <cstdint>

namespace livecut::engine {
enum class Gesture { phrase, stretch, reply, cutProc11, warpCut, sqPusher, bounce, rush, loops, flip, tape };

struct PerformanceMove {
    bool active = false;
    Gesture mode = Gesture::phrase;
    float x = 0, y = 0;
    int variant = 0;
    bool end = false;
    lc::FlipHits hits = lc::FlipHits::any; // read only by Flip
    LIVECUT_EXACT_EQUALITY(PerformanceMove)
};

constexpr int positions = lc::kPadPositions;
inline int stepIndex(float value) noexcept HBA_NONBLOCKING {
    return static_cast<int>(std::lround(value * (positions - 1)));
}
inline float coordinate(int step) noexcept HBA_NONBLOCKING { return static_cast<float>(step) / (positions - 1); }

// Zero follows the seed. One pins the original beat. The remaining values
// hold a gesture, one of its three figures and both pad coordinates.
inline int encodePin(const PerformanceMove& m) noexcept HBA_NONBLOCKING {
    if (!m.active || m.mode == Gesture::phrase)
        return 1;
    const int figure = (static_cast<int>(m.mode) - 1) * 3 + m.variant;
    return 2 + (figure * positions + stepIndex(m.x)) * positions + stepIndex(m.y);
}

constexpr lc::ParamId pinId(int beat) noexcept {
    return static_cast<lc::ParamId>(static_cast<int>(lc::ParamId::pin1) + (beat / 4) * 3 + beat % 4 - 1);
}

struct Performance {
    bool enabled = false;
    Gesture mode = Gesture::phrase;
    float chance = .5f, late = .72f, x = .59f, y = .79f;
    std::array<int, 12> pins{};
    lc::FlipHits hits = lc::FlipHits::any;
    LIVECUT_EXACT_EQUALITY(Performance)

    static double draw(std::uint32_t seed, int index) noexcept HBA_NONBLOCKING {
        auto v = seed ^ (static_cast<std::uint32_t>(index + 7) * 0x9e3779b1U);
        v = (v ^ (v >> 16)) * 0x7feb352dU;
        v = (v ^ (v >> 15)) * 0x846ca68bU;
        return static_cast<double>(v ^ (v >> 16)) / 4294967296.0;
    }
    PerformanceMove move(int beat, std::uint32_t seed, bool force = false) const noexcept HBA_NONBLOCKING {
        if (!enabled || beat < 0 || beat >= 16 || beat % 4 == 0)
            return {};
        const int b = beat % 4, role = (beat / 4) % 2;
        const bool end = beat == 15;
        const int pin = pins[static_cast<std::size_t>((beat / 4) * 3 + b - 1)];
        if (pin == 1)
            return {};
        if (pin > 1) {
            const int code = pin - 2, figure = code / (positions * positions);
            return {true,
                    static_cast<Gesture>(1 + figure / 3),
                    coordinate(code / positions % positions),
                    coordinate(code % positions),
                    figure % 3,
                    end,
                    hits};
        }
        // Raising chance adds moves without changing a figure already in the phrase.
        const bool hook = b == (role ? 3 : 1);
        constexpr std::array<double, 4> early{0, 1.85, 1.52, .37}, last{0, .28, .63, 1.68};
        const auto i = static_cast<std::size_t>(b);
        const double weight = (hook     ? (end    ? 3.6
                                           : role ? 2.55
                                                  : 1.1)
                               : b == 2 ? .56
                                        : .46) *
                              (early[i] + (last[i] - early[i]) * late);
        if (!force && (chance <= 0 || chance < 1 - std::pow(1 - draw(seed, beat), 1 / weight)))
            return {};
        // A move plays on exactly the same grid that Write and a pinned beat can recall.
        const auto make = [&](Gesture gesture, float a, float z) noexcept HBA_NONBLOCKING {
            return PerformanceMove{true,
                                   gesture,
                                   coordinate(stepIndex(a)),
                                   coordinate(stepIndex(z)),
                                   static_cast<int>(draw(seed, 32 + role) * 3),
                                   end,
                                   hits};
        };
        if (mode != Gesture::phrase)
            return make(mode, x, y);
        if (b == 2)
            return make(Gesture::loops, .2f + .55f * x, .3f * y);
        if (!role)
            return make(Gesture::stretch, .58f - .5f * y, .19f + .8f * y);
        if (end && x > .76f)
            return make(Gesture::rush, x * .8f, .34f + .46f * y);
        return make(Gesture::reply, .1f + .76f * x, .36f + .64f * y);
    }
};

inline Performance performanceFrom(const lc::Params& p) noexcept HBA_NONBLOCKING {
    using Id = lc::ParamId;
    const auto choice = p.choice(Id::gesture);
    if (!choice) {
        if (p.choice(Id::procedure) == static_cast<int>(lc::Procedure::tape) &&
            p.choice(Id::tapeLayout) == static_cast<int>(lc::TapeLayout::splice))
            return {true,
                    Gesture::tape,
                    p.real(Id::spliceChance),
                    p.real(Id::spliceEnd),
                    p.real(Id::splicePattern),
                    p.real(Id::spliceBrake)};
        if (p.choice(Id::procedure) != static_cast<int>(lc::Procedure::flip))
            return {};
        return {true,
                Gesture::flip,
                p.real(Id::flipChance),
                p.real(Id::flipEnd),
                p.real(Id::flipPattern),
                p.real(Id::flipReach),
                {},
                static_cast<lc::FlipHits>(p.choice(Id::flipHits))};
    }
    const bool local = p.flag(Id::playerLocal);
    Performance out{true,
                    static_cast<Gesture>(choice - 1),
                    p.real(local ? Id::playerChance : Id::macro1),
                    p.real(local ? Id::playerEnd : Id::macro2),
                    p.real(local ? Id::playerX : Id::macro3),
                    p.real(local ? Id::playerY : Id::macro4)};
    for (std::size_t i = 0; i < out.pins.size(); ++i)
        out.pins[i] = p.whole(static_cast<Id>(static_cast<int>(Id::pin1) + static_cast<int>(i)));
    out.hits = static_cast<lc::FlipHits>(p.choice(Id::flipHits));
    return out;
}
} // namespace livecut::engine
