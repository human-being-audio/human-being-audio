// SPDX-License-Identifier: GPL-3.0-or-later
// MIDI learn in the editor (the table is hba/core/midi_learn.h): the items on a control's menu, the small mark a
// learned or waiting control carries, and the overlay that, while one waits, takes the next click (anywhere: it
// cancels) and the keyboard (Escape cancels), says what came of it beside the control, and then hands the keyboard
// back to the control that had it.
#pragma once

#include "context.h"

#include <cstdint>
#include <memory>
#include <string>

namespace hba::kit {

// The index the MIDI learn table knows `param` by (one it refuses too), or -1 when the host has no such parameter.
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

// "Learn MIDI CC" and "Forget MIDI CC 74"; for a parameter the table refuses, a greyed "No MIDI learn: why".
void addLearnOptions(const Context& ctx, visage::PopupMenu& menu, int param);
// Where a control waits, for a menu opened on `anchor` at `at` (the anchor's own pixels): the control itself, or the
// place clicked on a display that holds several, in window pixels; and the frame that had the keyboard then.
struct LearnPlace {
    visage::Bounds at;
    visage::Frame* focus = nullptr;
    std::weak_ptr<bool> focusAlive;
};
LearnPlace learnPlace(const Context& ctx, const visage::Frame& anchor, visage::Point at);
// Acts on one of those options; false for any other option.
bool takeLearnOption(Context& ctx, int param, int option, const LearnPlace& place);
// A display that moves several parameters (a pad's X and Y) offers each one's options in a submenu titled for it;
// `tag` (0..15) keeps one parameter's options apart from another's in the same menu.
void addLearnSubmenu(const Context& ctx, visage::PopupMenu& menu, const std::string& title, int param, int tag);
bool takeLearnSubmenuOption(Context& ctx, int param, int tag, int option, const LearnPlace& place);

// Placed over everything by Shell::finish.
std::unique_ptr<Panel> makeLearnOverlay(Context& context);

} // namespace hba::kit
