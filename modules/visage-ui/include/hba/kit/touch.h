// SPDX-License-Identifier: GPL-3.0-or-later
// A stage's Touch Play: a press on the stage auditions the patch only while the product's Touch Play parameter is on,
// and HOLD keeps an audition sounding hands-free whatever that parameter says. A product says how it plays (its
// Sound) and how many chords it has; what is sounding, what ends it and what the PLAY and HOLD chips do are the same
// in every instrument. Nothing here needs a frame but chipDown, so the modules suite tests the rest without Visage.
#pragma once

#include "model.h"

#include <hba/ui/held_press.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <utility>

namespace visage {
class Frame;
struct MouseEvent;
} // namespace visage

namespace hba::kit {

struct Context;

class TouchAudition {
  public:
    // Starts (on) or stops the product's audition of `chord` (0..chords-1). Called on while one sounds, it plays the
    // new chord, or the new place where the audition follows the press.
    using Sound = std::function<void(bool on, int chord)>;

    struct Setup {
        int touchPlay = -1; // the product's Touch Play parameter
        int chords = 1;
        int chord = 0; // the chord it opens on
        // The audition plays where the press is (a place on the stage, not only a note): a drag moves it, and a press
        // while HOLD sounds moves the held one there.
        bool follows = false;
        // Optional host toggle backing HOLD (for example a Drone / Pad Hold parameter); when set, HOLD reads and flips
        // this parameter as one gesture and stays in sync with host automation or another page's toggle.
        int holdParam = -1;
    };

    enum class Chip { play, hold };
    // What a press on a chip did: the control menu needs the frame, so chipPress leaves it to its caller.
    enum class Pressed { nothing, changed, menu };

    TouchAudition(Model& model, Setup setup, Sound sound)
        : model_(model), setup_(setup), sound_(std::move(sound)), chord_(wrap(setup.chord)) {}
    // Stops whatever sounds: its owner declares it after every member its Sound reads.
    ~TouchAudition() { silence(); }
    TouchAudition(const TouchAudition&) = delete;
    TouchAudition& operator=(const TouchAudition&) = delete;

    bool enabled() const { return setup_.touchPlay >= 0 && model_.get(setup_.touchPlay) >= 0.5f; }
    bool touching() const { return touching_; }
    bool held() const { return setup_.holdParam >= 0 ? model_.get(setup_.holdParam) >= 0.5f : held_; }
    bool sounding() const { return touching_ || held(); }
    int chord() const { return chord_; }
    int chords() const { return std::max(1, setup_.chords); }

    // A press on the stage. It sounds only while Touch Play is on; while HOLD sounds it adds nothing, or moves the
    // held audition where it follows the press.
    void press() {
        if (held() && setup_.follows) {
            start(false);
            return;
        }
        if (!held() && !touching_ && enabled())
            start(true);
    }

    // The press moved: an audition that follows it plays there.
    void drag() {
        if (setup_.follows && touching_)
            sound_(true, chord_);
    }

    // The press ended, by its button or cancelled. Local HOLD keeps sounding; host-backed HOLD has its own voice/gate,
    // so the temporary audition still releases independently of holdParam.
    void release() {
        if (!touching_)
            return;
        touching_ = false;
        if (setup_.holdParam >= 0 || !held_)
            sound_(false, chord_);
    }

    // A key that plays the audition while pressed, whatever Touch Play says.
    void audition() {
        if (!held() && !touching_)
            start(false);
    }

    // Each tick: a press sounding because Touch Play was on stops once it is off, however it was turned off (the
    // Setup page, the control menu, a key on the chip).
    void sync() {
        if (touching_ && gated_ && (setup_.holdParam >= 0 || !held_) && !enabled()) {
            touching_ = false;
            sound_(false, chord_);
        }
    }

    // Everything off, as an editor closes. A host-backed hold parameter keeps its state across editor close/reopen.
    void silence() {
        if (touching_ || (setup_.holdParam < 0 && held_))
            sound_(false, chord_);
        touching_ = false;
        held_ = false;
    }

    // Touch Play flipped as one gesture.
    void togglePlay() {
        if (setup_.touchPlay < 0)
            return;
        const bool on = !enabled();
        model_.begin(setup_.touchPlay);
        model_.set(setup_.touchPlay, on ? 1.0f : 0.0f);
        model_.end(setup_.touchPlay);
        sync();
    }

    // HOLD turned on mid-press keeps what the press plays, so a Sound that opens a gesture opens it once.
    void toggleHold() {
        if (setup_.holdParam >= 0) {
            const bool next = !held();
            if (touching_) {
                touching_ = false;
                sound_(false, chord_);
            }
            model_.begin(setup_.holdParam);
            model_.set(setup_.holdParam, next ? 1.0f : 0.0f);
            model_.end(setup_.holdParam);
            return;
        }
        held_ = !held_;
        if (held_ && touching_)
            return;
        touching_ = false;
        sound_(held_, chord_);
    }

    void stepChord(int by) {
        chord_ = wrap(chord_ + by);
        if (setup_.holdParam < 0 && held_)
            sound_(true, chord_);
    }

    // Whole chord steps from wheel deltas, so a trackpad's stream of fractions steps once per notch's worth rather
    // than once per event. True when it stepped.
    bool wheel(float deltaY) {
        wheel_ += deltaY;
        const int steps = static_cast<int>(std::trunc(wheel_));
        if (steps == 0)
            return false;
        wheel_ -= static_cast<float>(steps);
        stepChord(steps);
        return true;
    }

    // A mouse-up on the stage. A cancelled one carries no button (the window lost focus mid-press) and must still
    // end the press, or the audition sticks.
    template <class Event> void mouseUp(const Event& e) {
        if (e.isLeftButton() || e.isCancelled())
            release();
    }

    // The chips' grammar: a click on PLAY flips Touch Play and on HOLD latches; Shift-click on either steps the chord;
    // a right-click asks for the chip parameter's control menu.
    template <class Event> Pressed chipPress(Chip chip, const Event& e) {
        if (e.shouldTriggerPopup()) {
            const int param = chip == Chip::play ? setup_.touchPlay : setup_.holdParam;
            return param >= 0 ? Pressed::menu : Pressed::nothing;
        }
        if (!e.isLeftButton())
            return Pressed::nothing;
        if (e.isShiftDown() && chords() > 1)
            stepChord(1);
        else if (chip == Chip::play)
            togglePlay();
        else
            toggleHold();
        return Pressed::changed;
    }

    // chipPress on a frame: opens the menu there and redraws it (src/kit/touch.cpp). A held finger opens the chip's
    // menu, so where the chip has one a finger's press acts as it lifts. The frame itself tells of that release: not
    // every stage passes a chip's on to mouseUp.
    void chipDown(Chip chip, const visage::MouseEvent& e, Context& ctx, visage::Frame& frame);

  private:
    struct ChipLift;

    int wrap(int c) const { return ((c % chords()) + chords()) % chords(); }

    void start(bool gated) {
        hba::ui::HeldPress::sounds = true;
        touching_ = true;
        gated_ = gated;
        sound_(true, chord_);
    }

    Model& model_;
    Setup setup_;
    Sound sound_;
    int chord_ = 0;
    float wheel_ = 0.0f;
    bool touching_ = false;
    bool gated_ = false; // the press sounds because Touch Play is on, so it ends when it goes off
    bool held_ = false;
    std::shared_ptr<ChipLift> lift_; // the finger on a chip, from the first one there
};

} // namespace hba::kit
