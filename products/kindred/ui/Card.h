// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Design.h"

namespace kd::ui {
// The card a hovered or keyboard-stepped sound shows on the map: its name, source and variation, family and how
// sure the model is, length and rate, and its waveform in the family's colour.
inline constexpr float cardWidth = 196, cardHeight = 136;
// Beside the dot, clear of it by `clearance`, and inside `bounds`. Right, left, below, then above, whichever first
// fits without covering the dot, and if one can, without covering any of `keep` either.
Rect cardPlace(XY dot, float clearance, Rect bounds, std::span<const XY> keep = {});
void drawCard(Canvas& g, Rect r, const Sound& sound);
Text lengthText(const Sound& sound);
} // namespace kd::ui
