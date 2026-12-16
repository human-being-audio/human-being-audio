// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Design.h"

namespace kd::ui {
// What every sound offers wherever it is shown: on the map, in a list or as the pin.
enum MenuItem { pinItem = 1, starItem, revealItem, copyItem, padItem = 100 };
juce::PopupMenu soundMenu(Browser& browser, Id sound);
// Shows the menu at `area` of `target` and does what is chosen. With a `parent` the menu is drawn inside it rather
// than in a window of its own.
void showSoundMenu(Browser& browser, Id sound, juce::Component& target, Rect area, juce::Component* parent = nullptr);
void chooseFromMenu(Browser& browser, Id sound, int item);
// The file a drag of this sound carries, or none when it is not on disk.
juce::File dragFile(const Browser& browser, Id sound);
// Starts the operating system's file drag. False when there is no file to carry.
bool dragSound(const Browser& browser, Id sound, juce::Component& source);
// Puts a sound on a kit pad.
void useOnPad(Browser& browser, Id pad, Id sound);
Text revealLabel();
// The menus' look: the well, a hairline and the body type.
juce::LookAndFeel& menuStyle();
} // namespace kd::ui
