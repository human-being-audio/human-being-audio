// SPDX-License-Identifier: GPL-3.0-or-later
// MIDI learn in the editor (the table is hba/core/midi_learn.h): two items on a control's menu, the small mark a
// learned or waiting control carries, and the overlay that, while one waits, takes the next click (anywhere: it
// cancels) and Escape, and says what came of it beside the control.
#pragma once

#include "context.h"

#include <cstdint>
#include <memory>
#include <string>

namespace hba::kit {

// The index the MIDI learn table knows `param` by, or -1 when no controller can move it.
int learnIndex(const Context& ctx, int param);
// "CC 74" on a learned control, "MIDI" on the one waiting for a controller, else empty.
std::string learnMark(const Context& ctx, int param);
bool learnWaiting(const Context& ctx, int param);
// The mark in the label voice the modulation tags use (8 px capitals, half ink; the accent while it waits). Returns
// the width drawn, zero when there is none.
float drawLearnMark(visage::Canvas& canvas, const Context& ctx, int param, float x, float y, float h,
                    visage::Font::Justification just = visage::Font::kLeft, float w = 0.0f);
float learnMarkWidth(const Context& ctx, int param);
// Changes whenever a mark might: a control redraws on it.
std::uint64_t learnKey(const Context& ctx);

// "Learn MIDI CC" (or "Cancel MIDI learn" while it waits) and "Forget MIDI CC 74", when a controller can move it.
void addLearnOptions(const Context& ctx, visage::PopupMenu& menu, int param);
// Where the waiting control sits, for a menu opened on `anchor` at `at` (window pixels): the control itself, or
// the place clicked on a display that holds several.
visage::Bounds learnBounds(const Context& ctx, const visage::Frame& anchor, visage::Point at);
// Acts on one of those options; false for any other option.
bool takeLearnOption(Context& ctx, int param, int option, visage::Bounds at);

// Placed over everything by Shell::finish.
std::unique_ptr<Panel> makeLearnOverlay(Context& context);

} // namespace hba::kit
