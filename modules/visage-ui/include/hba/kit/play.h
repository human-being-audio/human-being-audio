// SPDX-License-Identifier: GPL-3.0-or-later
// What a one-shot instrument (a drum) plays from its own editor: pads that strike it, and the corner that hands
// a rendered hit to the host as a file. Pointer and Return only: Space and letters belong to the host
// (Live's transport and its computer keyboard).
#pragma once

#include "controls.h"

#include <functional>
#include <string>
#include <vector>

namespace hba::kit {

// A row of pads, one per thing the instrument plays (an articulation, a kit slot). A press strikes the pad,
// louder toward its top; the release lets it go. A pad lights while the product says it sounds. Left and
// Right choose a pad from the keyboard, Return strikes it.
class AuditionPads final : public visage::Frame, public Live {
  public:
    struct Pad {
        std::string name;   // "Main", "Rim", "A · Main"
        std::string detail; // its key or note: "C2"
    };
    // `strike(pad, velocity)` with velocity in 0..1; `level(pad)` how loud it sounds now, 0..1.
    AuditionPads(Context& context, std::vector<Pad> pads, std::function<void(int, float)> strike,
                 std::function<void(int)> release, std::function<float(int)> level = {});
    ~AuditionPads() override;

    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent& e) override;
    void mouseMove(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent& e) override;
    bool keyPress(const visage::KeyEvent& key) override;
    bool keyRelease(const visage::KeyEvent& key) override;
    void focusChanged(bool focused, bool clicked) override;

    // A pad's name or detail from the product, read as it draws (replaces the fixed one).
    void setPadName(std::function<std::string(int)> name) { name_ = std::move(name); }
    void setDetail(std::function<std::string(int)> detail) { detail_ = std::move(detail); }

    // The velocity a press at `y` (0 at the pad's top) strikes with: 1 at the top, 0.25 at the bottom.
    static float velocityAt(float y, float height);

  private:
    int padAt(float x) const;
    float padWidth() const;

    Context& context_;
    std::vector<Pad> pads_;
    std::function<void(int, float)> strike_;
    std::function<void(int)> release_;
    std::function<float(int)> level_;
    std::function<std::string(int)> name_;
    std::function<std::string(int)> detail_;
    std::vector<std::string> shownName_;
    std::vector<std::string> shownDetail_;
    std::vector<float> shown_;  // each pad's light as drawn
    std::vector<float> flash_;  // each pad's press flash, decaying
    std::vector<float> mark_;   // each pad's last strike mark, fading slower than the flash
    std::vector<float> markAt_; // ... and where on the pad it landed (0 top .. 1 bottom)
    float pointerY_ = -1.0f;    // where the pointer is over a pad, for the velocity it would strike with
    int held_ = -1, hovered_ = -1, selected_ = 0;
    bool keyHeld_ = false;
    visage::MouseButton button_ = visage::kMouseButtonNone; // the button holding a pad
    hba::ui::FocusVisibility focusCue_;
};

// The corner that hands what is set to the host as a file: drag it onto a track for a WAV (or a MIDI clip),
// or click it to render again. The product renders off the audio thread and starts the operating system's
// drag (the plugin layer: `hba::host::dragExternalFile`).
class DragOut final : public visage::Frame, public Live {
  public:
    struct Status {
        bool ready = false; // a file is there to drag
        bool working = false;
        bool failed = false;
        std::string detail; // "G3  ·  0.84 s"
        bool empty = false; // the product has nothing to hand over: greyed, and no press, drag or key does anything
    };
    DragOut(Context& context, std::string label, std::function<Status()> status, std::function<void()> render,
            std::function<void()> drag);
    ~DragOut() override;
    // What the corner asks of the product when the pointer comes over it: a file rendered only when asked for is
    // then ready by the time it is dragged.
    void onHover(std::function<void()> ask) { hoverAsk_ = std::move(ask); }

    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseDrag(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent& e) override;
    void mouseEnter(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent& e) override;
    bool keyPress(const visage::KeyEvent& key) override;
    void focusChanged(bool focused, bool clicked) override;

  private:
    void showCursor();

    Context& context_;
    std::string label_;
    std::function<Status()> status_;
    std::function<void()> render_, drag_, hoverAsk_;
    Status shown_;
    visage::Point pressAt_{};
    visage::MouseButton button_ = visage::kMouseButtonNone;
    bool pressed_ = false, dragged_ = false;
    Smooth hover_;
    hba::ui::FocusVisibility focusCue_;
};

} // namespace hba::kit
