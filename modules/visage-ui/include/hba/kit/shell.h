// SPDX-License-Identifier: GPL-3.0-or-later
// An editor's frame: the window and its 60 fps clock, the one text field every control types into,
// the modulation overlay drawn over everything, and a way to drive all of it with no screen at all
// (pointer, typing, time, capture) for the off-screen harness and UI tests.
#pragma once

#include "field.h"
#include "tip.h"

#include <hba/ui/editor_window.h>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace hba::kit {

class Shell {
  public:
    Shell(Context& context, float designWidth, float designHeight);
    ~Shell();
    Shell(const Shell&) = delete;
    Shell& operator=(const Shell&) = delete;

    // Places a frame (in design pixels); later frames draw over earlier ones. Call finish() once
    // everything is placed: it lays the modulation overlay over the lot.
    void place(visage::Frame* frame, hba::ui::DesignRect rect) { host_.addPlaced(frame, rect); }
    void finish();

    // The deck: the frame an editor puts away where its area is too short for the whole design, the stage above it
    // and whatever is placed below it closing up (hba/kit/editor.h). An editor without one shows its design whole.
    void setDeck(visage::Frame* deck) {
        deck_ = deck;
        host_.setDeck(deck);
    }
    void showDeck(bool shown);
    // The player opened a page while the deck is away: whoever put it away gives it room again (showDeck).
    std::function<void()> onDeckWanted;
    // The design's height with the deck away.
    float heightWithoutDeck() const;

    // Takes the text field off whatever control it is over and unhooks it. Call it before the frames
    // placed in the shell are destroyed (the editor's destructor), since the field may sit on one.
    void release();

    hba::ui::StudioEditorWindow<Context>& host() { return host_; }
    const Context& context() const { return context_; }
    visage::Frame& rootFrame() { return host_.window(); }
    void showMenu(visage::PopupMenu& menu, visage::Frame& anchor) { context_.showMenu(menu, anchor); }

    enum class Pointer { move, down, drag, up, cancel, doubleClick, wheel };
    // The display's scale the editor draws at off-screen, from the next openOffscreen or showAt: 2 draws a design
    // pixel as four, as a Retina display does. 1 unless set, never the main screen's, so an editor lays out and draws
    // the same on every machine.
    void setDisplayScale(float scale) { displayScale_ = scale; }
    float displayScale() const { return displayScale_; }
    void openOffscreen(int width, int height);
    // Shows the editor at `scale` of its design size (1 = 100 %), as the size menu does.
    // Lays the editor out for fingers, as an iPad's is (Context::touch), or for a pointer.
    void setTouch(bool touch);
    // How far the window's own controls reach in from its top-left corner, in logical pixels (Context::cornerInset).
    void setCornerInset(float logicalPixels);
    void showAt(float scale);
    // Ticks the editor as if `ticks` frames of `dtSeconds` passed.
    void advance(int ticks, float dtSeconds = 1.0f / 60.0f);
    bool pointerHeld() const { return pressed_ != nullptr; }
    void pointer(Pointer phase, float designX, float designY, bool shift = false, float wheel = 0.0f);
    // One event of two fingers scrolling on a trackpad, which macOS sends as many as a swipe lasts frames: `points` of
    // travel, up above 0.
    void trackpad(float designX, float designY, float points);
    // A finger on a touch screen, played by the iPad's own rules (hba/ui/touch_router.h): it presses the control it
    // lands on, or one within reach, and keeps it until it lifts, so two controls move at once; held still it opens
    // the control's menu as time passes (advance); two quick taps are a double-click. The pointer is a mouse beside
    // the fingers: a finger landing on what the pointer presses does nothing until it lifts, and so does the pointer
    // where a finger holds the control, unless the control takes many fingers. The phases are down, drag, up and
    // cancel.
    void finger(int finger, Pointer phase, float designX, float designY);
    bool fingerHeld(int finger) const;
    // Types into a text field and presses Return: the one open over a control if there is one, else the
    // first visible field (a search box). False if none is showing.
    bool typeText(const std::string& text);
    // Held for the pointer events that follow: the Alt modifier, and the right button.
    void setPointerState(bool alt, bool rightButton);
    // Presses a key on the control with the keyboard focus, then on its parents that take keys, as a window would:
    // a click gives the focus to the control clicked that takes keys (or the first of its parents that does) and Tab
    // moves it. While a control waits for a MIDI controller, the waiting holds the keyboard and nothing else sees the
    // key. False when none took it.
    bool key(visage::KeyCode code, int modifiers = 0);
    // The name of the control with the keyboard focus, empty when none has it.
    std::string focusedName();
    // A whole turn of the editor with Tab, from the stop after the focus until the focus is back where it was (or,
    // when none had it, from the first stop until Tab returns there): each stop's name in order, and whether the turn
    // came back. A stop that keeps Tab while there are others ends it, `kept`.
    struct TabTurn {
        std::vector<std::string> names;
        bool closed = false, kept = false;
    };
    TabTurn turnTabs(int limit = 1000);
    // Chooses the option of the menu last opened on a control whose name starts with `label` (in its submenus too),
    // as a click on it would, and closes the menu. False when no menu is open or no enabled option is so named.
    bool choose(const std::string& label);
    // Whether the menu last opened on a control has an option so named: true enabled, false greyed, nothing if none.
    std::optional<bool> offers(const std::string& label) const;
    // The options that menu marks as chosen, its submenus' included.
    std::vector<std::string> marked() const;
    // Closes that menu without choosing.
    void dismiss();
    // Whether the overlay of a control waiting for a MIDI controller holds the keyboard.
    bool learnHoldsKeys() const;
    void capture(const std::string& path);
    // The hover text showing now and where, in window pixels; nothing when none is.
    std::optional<TipLayout> tip();
    // The editor as it draws now, in pixels.
    visage::Screenshot screenshot();
    void draw(); // draws the current state, as a frame on screen would
    // Ticks and draws `frames` frames; returns the mean wall time of one, in milliseconds.
    double measureFrame(int frames);
    // Ticks and draws `frames` frames; returns how many of them anything asked to be drawn again, and in `who`, what
    // asked (the frames' names, or their types). An editor at rest asks for none. With no window open, every frame
    // counts.
    int framesRedrawn(int frames, std::vector<std::string>* who = nullptr);
    void renderToPng(const std::string& path, int width, int height);

  private:
    Context& context_;
    float designWidth_, designHeight_;
    float displayScale_ = 1.0f;
    hba::ui::StudioEditorWindow<Context> host_;
    EditField field_;
    std::unique_ptr<Panel> overlay_;
    std::unique_ptr<Panel> tipOverlay_;
    std::unique_ptr<Panel> learnOverlay_;
    std::chrono::steady_clock::time_point last_{};
    bool primed_ = false;
    float forcedDt_ = 0.0f; // > 0 while a script steps time itself
    visage::Frame* pressed_ = nullptr;
    visage::Frame* hovered_ = nullptr;
    // Off screen no window keeps the keyboard focus, so the shell keeps it as one would.
    visage::Frame* focused_ = nullptr;
    visage::Frame* deck_ = nullptr;
    void setFocus(visage::Frame* frame, bool clicked);
    bool showing(const visage::Frame* frame);
    bool alt_ = false, right_ = false;
};

} // namespace hba::kit
