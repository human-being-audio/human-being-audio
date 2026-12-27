// SPDX-License-Identifier: GPL-3.0-or-later
// The off-screen harness's script language, shared by every kit editor. One command per line, with
// coordinates in design pixels:
//   focus PAGE [TAB] | move X Y | hover X Y [MS] | down X Y | drag X Y | up X Y | cancel X Y | dbl X Y | wheel X Y D
//   finger N down|drag|up|cancel|hold X Y | tap NAME | pull DX DY NAME
//   shift 0|1 | alt 0|1 | right 0|1 | type TEXT | key NAME | tick N | time N | still N | wait MS | size PERCENT
//   param KEY VALUE | print KEY | expect KEY VALUE [TOLERANCE] | note on|off | shot FILE
//   choose OPTION | offers OPTION | greyed OPTION | lacks OPTION | marked OPTION | dismiss | cc CC VALUE
//   focused NAME | named
//   touch on|off | touchTargets SIDE | window W H | leaf NAME | deck away|shown
// where KEY is gestures (the current gesture fault and open count), or a parameter's key or a matrix route's field:
// route.SLOT.amount|source|dest|points, or route.SLOT.at.X (its response at X across the source's travel; SLOT counts
// from 1); or the preset list: presets.count, presets.in.CATEGORY, presets.named.NAME ('_' for a space); or the hover
// text: tip (1 while one shows), tip.clear (1 when it is inside the editor and off its control), tip.PARAM (1 when it
// describes PARAM); or MIDI learn: learn.waiting (1 while a control waits for a controller), learn.keys (1 while that
// waiting holds the keyboard), learn.notice (1 while the editor says what came of it), learn.PARAM (the controller that
// moves PARAM, -1 for none); or what the session keeps: render (the on-render Quality's step, -1 for As live), mpe (1
// while on); or the picture: contrast.X.Y.W.H (how far the brightest pixel in that box stands above its darkest, 0 to
// 255, so near 0 where nothing is drawn on the ground). `choose` picks the option starting OPTION on the menu last
// opened on a control (a right-click); `offers` and `greyed` fail unless that menu has it enabled or greyed, `lacks` if
// it has it at all, `marked` unless it marks it as the one chosen; `dismiss` closes it. A `key` pressed while a control
// waits for a controller goes to the waiting itself, as the window's keyboard focus would take it: off screen there is
// no window to hand focus to. `cc` gives a MIDI controller to the model's MIDI learn table, and a move it makes sets
// the parameter through the kit's own mapping: the plug-in's processor (hba/host/midi_learn.h) and its JUCE range are
// not in the harness. `finger` is a finger on a touch screen, played by the iPad's rules (Shell::finger; N from 1): it
// presses the control it lands on, or one within reach, and keeps it until its `up`, while the pointer and the other
// fingers move theirs; `hold` holds it still until the control's menu opens, then lifts it. A `finger N drag` whose
// finger is not down ends the script, as a `drag` with no `down` does. `tap` puts a finger on the middle of the control
// showing whose name starts NAME and lifts it, and `pull` drags it by DX, DY first, so a script need not know where a
// layout puts things: the iPad's rules still say what the finger presses. `hover` moves the pointer and lets MS (1000)
// of editor time pass; `size` shows the editor at one of the size menu's steps (coordinates stay in design pixels).
// `key` presses F2, Delete, Backspace, Return, Escape, Tab, Space, an arrow, Home, End, PageUp, PageDown, a digit or a
// letter (by its capital: `key M`) on the control with the keyboard focus, which a click gives as a window's would and
// Tab moves, with Shift held while `shift 1` holds it. `focused` fails unless the control with the focus has a name
// starting NAME. `named` presses Tab until the focus comes back, a whole turn of the editor as it shows, and fails on a
// stop with no name, a stop Tab cannot leave, or a turn that does not come back. `touch on` lays the editor out for
// fingers, as an iPad's is (Context::touch). `touchTargets` fails, naming each, for every control showing that a finger
// cannot press anywhere in a square of SIDE points (the window's pixels at a display scale of 1: run it at the size an
// iPad shows the design), by the iPad's own hit rule (hba/ui/touch_router.h). `window` opens the editor in a window W
// by H points, as an iPad app in Split View or a Stage Manager window gives it: narrower than hba::ui::kNarrowBelow,
// with `touch on`, a product with a narrow layout (hba/kit/narrow.h) shows it, coordinates then in that window's design
// pixels. There `leaf` turns the page to the leaf whose tab starts NAME, and `touchTargets` goes through every leaf of
// the page, and fails too for a control not wholly inside the window or one the page puts on no leaf.
// `deck away` puts the deck away, as an iPad app does to make room for its playing surface, and a page the player opens
// brings it back, as that surface then folds; what only plays or sets something on the stage leaves it away. The key
// deck reads 1 while the deck is in sight.
// `still` first lets the library draw every fingerprint it is measuring, then counts its N frames.
// It prints "gestures open at end: N". A gesture left open, an `expect` that does not hold, a `still` during which
// anything redraws (an idle editor must not), a `type` with no text field showing or a `key` nothing took fails the
// script (non-zero exit), so each script is a UI test (see a product's tests/ui/scripts).
#pragma once

#include "shell.h"

#include <functional>
#include <istream>
#include <optional>
#include <string>

namespace hba::kit {

struct ScriptHooks {
    std::function<void(int page, int tab)> focus;
    std::function<void(bool on)> note;
    // Sets a parameter as automation would (no gesture of its own).
    std::function<void(int param, float value)> setParam;
    std::function<int()> openGestures;
    // A value of the product's own that `print` and `expect` can read before the parameters and routes (a song's
    // key, a chord): empty for a key it does not know.
    std::function<std::optional<float>(const std::string& key)> value;
    // False in a test run: `shot` still draws the frame, but saves nothing (encoding is the slow part).
    bool saveShots = true;
};

int runScript(std::istream& in, Shell& shell, Model& model, const ScriptHooks& hooks, const char* source = "script");

} // namespace hba::kit
