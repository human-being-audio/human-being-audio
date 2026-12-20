// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "theme.h"
#include "engine/Performance.h"

namespace lc::ui {

// A move keeps its colour across the playable surface, its assignment and the timeline.
// Text, the step pattern and the white cursor still identify it without colour.
enum class Family { repeat, roll, reverse, exchange, stretch };

inline unsigned tint(Family family, float alpha = 1.f) {
    static const std::array colours{
        hba::kit::oklchArgb(186, .812f, .121f), hba::kit::oklchArgb(83, .842f, .141f),
        hba::kit::oklchArgb(355, .766f, .142f), hba::kit::oklchArgb(235, .805f, .126f),
        hba::kit::oklchArgb(304, .775f, .136f),
    };
    return hba::ui::colour::withAlpha(colours[static_cast<std::size_t>(family)], alpha);
}

inline Family padFamily(const Context& ctx, int pad) {
    // In choices::padMoves order.
    using enum Family;
    constexpr std::array moves{repeat, repeat, roll,    reverse, exchange, stretch, stretch, exchange,
                               repeat, repeat, reverse, roll,    roll,     stretch, stretch, stretch};
    static_assert(moves.size() == choices::padMoves.size());
    return moves[static_cast<std::size_t>(choiceOf(ctx, padMove(pad)))];
}

constexpr Family gestureFamily(livecut::engine::Gesture move) {
    using G = livecut::engine::Gesture;
    switch (move) {
    case G::stretch:
        return Family::stretch;
    case G::tape:
        return Family::reverse;
    case G::flip:
    case G::sqPusher:
    case G::reply:
        return Family::exchange;
    case G::bounce:
    case G::warpCut:
    case G::rush:
        return Family::roll;
    default:
        return Family::repeat;
    }
}

constexpr Family blockFamily(BlockKind kind) {
    using enum BlockKind;
    switch (kind) {
    case stutter:
    case roll:
    case accel:
    case ritard:
    case bounce:
    case ratchet:
    case rush:
        return Family::roll;
    case fill:
        return Family::exchange;
    case grain:
    case halftime:
        return Family::stretch;
    case tape:
        return Family::reverse;
    default:
        return Family::repeat;
    }
}
} // namespace lc::ui
