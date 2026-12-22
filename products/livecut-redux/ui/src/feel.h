// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "deck.h"

#include "engine/FeelGrid.h"

namespace lc::ui {

// The bar now playing, as the engine lays it out from what it plays and hears. Its places are where a hit is heard,
// which is a millisecond after the cut that holds it opens.
livecut::engine::FeelGrid feelGrid(const Context& ctx);

// `player`: for the four-bar player, whose cuts take no accent.
std::unique_ptr<Page> feelPage(Context& ctx, bool player);

} // namespace lc::ui
