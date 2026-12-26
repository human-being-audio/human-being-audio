// SPDX-License-Identifier: GPL-3.0-or-later
// The kit's controls. Each parameter control takes the same hand: drag (Shift for free movement),
// wheel and arrows step a tick, click the number or press Return to type, double-click resets,
// right-click opens its menu, and a carried modulation source can land on it.
#pragma once

#include "anim.h"
#include "text.h"
#include "wheel.h"

#include <hba/ui/accessible_controls.h>
#include <hba/ui/controls.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hba::kit {

class Hotspot;

// A finger's press, acted on as it lifts: a finger held on a control opens its menu, and the cancelled release a hold
// sends must leave the control as it was.
class LiftedPress {
  public:
    // Keeps `e` until its lift where fingers play; false for a pointer, whose press acts at once.
    bool keep(const Context& context, const visage::MouseEvent& e) {
        if (context.touch)
            press_ = e;
        return context.touch;
    }
    // Keeps a pointer's press too, on a control it can also drag.
    void hold(const visage::MouseEvent& e) { press_ = e; }
    void drop() { press_.reset(); }
    // The press, given up, once the pointer has moved further than a click wanders: it drags from where it landed.
    std::optional<visage::MouseEvent> pull(const visage::MouseEvent& e);
    // The press to act on as `e` lifts it: none for one cancelled or slid off `frame`. One that stayed where it landed
    // counts beside the frame too, where a small control still answers (TouchRouter::kSquare).
    std::optional<visage::MouseEvent> lift(const visage::Frame& frame, const visage::MouseEvent& e);

  private:
    std::optional<visage::MouseEvent> press_;
};

// A finger on a list it can drag: moving scrolls, and only a finger that lifts without having moved chooses.
class DraggedPress {
  public:
    // Keeps `e` where fingers play; false for a pointer, whose press acts at once.
    bool keep(const Context& context, const visage::MouseEvent& e);
    // How far down the finger went since the last call, once it has moved far enough to be dragging; else none.
    std::optional<float> drag(const visage::MouseEvent& e);
    // The press to act on as `e` lifts it: none for one that dragged or was cancelled.
    std::optional<visage::MouseEvent> lift(const visage::MouseEvent& e);
    // Forgets a finger still down: the list it pressed has been replaced.
    void drop() { press_.reset(); }

  private:
    std::optional<visage::MouseEvent> press_;
    float from_ = 0.0f;
    bool dragging_ = false;
};

// A press that brings a value to where it landed. A finger resting there opens the menu, so its value comes only once
// it moves or lifts; a pointer's comes at once.
class JumpPress {
  public:
    // Whether the jump waits for the finger.
    bool keep(const Context& context, visage::Point at) {
        waits_ = context.touch;
        from_ = at;
        return waits_;
    }
    bool waits() const { return waits_; }
    // Whether the finger, now at `at`, still rests. Once it has moved it no longer waits.
    bool rests(visage::Point at);
    // Whether the finger lifted where it landed, so the value comes now.
    bool lift(bool cancelled) { return std::exchange(waits_, false) && !cancelled; }
    visage::Point from() const { return from_; }

  private:
    visage::Point from_;
    bool waits_ = false;
};

// A parameter control: keyboard, wheel, double-click reset, focus cue and accessibility.
class ParamFrame : public visage::Frame, public Live, public hba::ui::ParameterControl {
  public:
    ParamFrame(Context& context, int id);
    ~ParamFrame() override;

    int id() const { return id_; }
    const ParamInfo& info() const { return info_; }
    float value() const { return context_.model.get(id_); }
    float normalised() const;
    float fromNormal(float normalised) const;
    float clampReal(float real) const;
    std::string text() const { return context_.model.format(id_, value()); }

    std::string_view parameterKey() const override { return info_.key; }
    std::string valueText() const override { return text(); }
    void setFromNormalised(float v) override { commit(fromNormal(v)); }
    float shownNormalised() const override { return normalised(); }
    std::string_view description() const override { return info_.description; }
    // When this returns false the control recedes: still usable, but the rest of the patch plays nothing of it now (a
    // rate on a style that has none). Model::inPlay says the same of every control at once.
    void setRelevant(std::function<bool()> provider) { relevant_ = std::move(provider); }

    void tick() override;
    void draw(visage::Canvas& canvas) final;
    void focusChanged(bool focused, bool clicked) override;
    bool keyPress(const visage::KeyEvent& key) override;
    void mouseEnter(const visage::MouseEvent&) override;
    void mouseExit(const visage::MouseEvent&) override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseDrag(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent&) override;
    bool mouseWheel(const visage::MouseEvent& e) override;

  protected:
    virtual void paint(visage::Canvas& canvas) = 0;
    bool active() const { return hovered_ || dragging_; }
    bool dragging() const { return dragging_; }
    void startDrag(const visage::MouseEvent& press);
    // Whether the value goes in whole steps: a nudge moves it one, and a press or Return switches it or lists its
    // steps.
    virtual bool stepped() const { return info_.kind != Kind::continuous; }
    bool relevant() const { return context_.model.inPlay(id_) && (!relevant_ || relevant_()); }
    void commit(float real);
    // A discrete step: a burst on one control is one undo step.
    void nudge(float normalisedDelta);
    virtual void showMenu();
    // What choosing option `index` from that menu does.
    virtual void pick(int index) { commit(static_cast<float>(index)); }
    void keyboardUsed();

    Context& context_;
    LiftedPress press_; // of a switch, a dropdown or a row of words: a drag's control acts as it moves
    WheelSteps wheel_{*this};

  private:
    void choose(const visage::MouseEvent& press); // a switch's or a dropdown's press
    int id_;
    const ParamInfo& info_;
    float drawn_ = -1.0e30f;
    std::uint64_t learnDrawn_ = 0; // learnKey() when its MIDI learn mark was last drawn
    float dragPosition_ = 0.0f;
    float lastY_ = 0.0f;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    bool hovered_ = false;
    bool dragging_ = false;
    std::function<bool()> relevant_;
    hba::ui::FocusVisibility focusCue_;
};

// A row (or wrapped rows) of text tokens with one selected. Shared by parameter rows and tabs. With fingers a row
// answers as far above and below its words as the finger's square reaches, its short words spread towards a square
// each where the row has room (finger_row.h), and wrapped rows stand a square apart.
class TokenStrip {
  public:
    void setItems(std::vector<std::string> items) {
        items_ = std::move(items);
        dirty_ = true;
    }
    const std::vector<std::string>& items() const { return items_; }
    void setStyle(float designSize, float designGap, float designRowPitch) {
        size_ = designSize;
        gap_ = designGap;
        pitch_ = designRowPitch;
        dirty_ = true;
    }

    // Wraps past `width`; with fingers the words spread across `room`, `width` unless given, and rows stand a
    // finger's square apart as far as `tall` holds them, the last given unless given.
    void layout(const Context& context, float width, std::optional<float> room = {}, std::optional<float> tall = {});
    // All of it, whatever `tall` was.
    float contentHeight(const Context& context) const;
    int hit(float x, float y) const;
    // Where item `index` is pressed (what hit() finds there), in the frame's pixels.
    visage::Bounds cell(int index) const;
    // Where the next item would start on the last row, and that row's height: room for a mark after the tokens.
    visage::Bounds after(const Context& context) const;
    void setHover(int index) { hover_ = index; }
    int hover() const { return hover_; }
    // Returns true while the underline or a fade is still moving.
    bool step(const Context& context, int selected);
    void draw(visage::Canvas& canvas, const Context& context, int selected, float dim = 1.0f) const;

  private:
    struct Cell {
        float x = 0.0f, y = 0.0f, w = 0.0f;
        int row = 0;
        float left = 0.0f, right = 0.0f; // what answers for it with fingers
    };
    // The cells of each row spread for fingers across `room`.
    void spread(float gap, float room);
    std::vector<std::string> items_;
    std::vector<Cell> cells_;
    std::vector<Smooth> glow_;
    float size_ = 12.0f, gap_ = 14.0f, pitch_ = 24.0f;
    float laidOutWidth_ = -1.0f, laidOutRoom_ = -1.0f, laidOutScale_ = -1.0f, laidOutDisplay_ = -1.0f;
    float rowPitch_ = 0.0f, tall_ = 0.0f; // the window's pixels
    bool laidOutTouch_ = false, dirty_ = true;
    int hover_ = -1;
    Spring lineX_, lineW_, lineY_;
    bool primed_ = false;
};

// An engraved scale that slides under a fixed index line. Drag up to raise the value, or pull the
// tape sideways like a ruler; a flick keeps it gliding. Every tick drawn is a value it lands on;
// Shift moves freely. Under the read-out, a rail shows where the value sits in its whole range and
// how far each modulation source reaches; click or drag the rail to go straight to a value.
class Tape final : public ParamFrame, public Context::Settler {
  public:
    Tape(Context& context, int id, std::string label = {});
    template <ParamEnum E>
    Tape(Context& context, E id, std::string label = {}) : Tape(context, static_cast<int>(id), std::move(label)) {}
    ~Tape() override;

    // Live, modulated value in real units; drawn as a span from the index.
    void setLive(std::function<float()> provider) { live_ = std::move(provider); }
    // Replaces the numeric read-out (e.g. tempo divisions for a synced rate).
    void setText(std::function<std::string(float)> provider) { textProvider_ = std::move(provider); }
    // Replaces the labels engraved on the scale, for a control read in other terms than its units.
    void setTickText(std::function<std::string(float)> provider) { tickProvider_ = std::move(provider); }
    // A scale of named steps instead of the parameter's own ticks (a synced rate's note values). An
    // empty list means the ordinary scale.
    struct GridTick {
        float value = 0.0f; // real units
        std::string label;
    };
    void setGrid(std::function<std::vector<GridTick>()> grid) { grid_ = std::move(grid); }

    // The values the scale snaps to: the ticks it draws. Shift moves freely between them.
    std::vector<float> snapPoints() const;
    float snap(float real) const;
    // Width reserved for the label and read-out before the scale begins (design px).
    void setLabelWidth(float designPx) { labelWidth_ = designPx; }
    // Label, read-out and rail only, without the engraved scale: for a value that a display beside
    // it already shows, where a scale would only repeat the picture.
    void setCompact(bool compact) {
        compact_ = compact;
        redraw();
    }
    // Renames it, for a value whose meaning follows a choice (a filter's Shape is a slope on one model, a morph
    // on another).
    void setLabel(std::string label) {
        if (label == label_)
            return;
        label_ = std::move(label);
        redraw();
    }
    // Lets go of a glide when something else takes hold of this parameter.
    void settle(int param) override {
        if (param == id() && coasting_)
            endGesture();
    }

    void tick() override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseDrag(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent& e) override;
    void mouseEnter(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent& e) override;
    bool mouseWheel(const visage::MouseEvent& e) override;
    bool keyPress(const visage::KeyEvent& key) override;

    void typeValue(); // opens the text field over the read-out
    void toRail(float x, bool free); // the value at a place on the rail, on a tick unless free

  private:
    void paint(visage::Canvas& canvas) override;
    float toTape(float real) const;   // real value -> tape units (display units, or octaves for log)
    float fromTape(float tape) const; // inverse, clamped to the parameter range
    float pxPerUnit() const;          // physical pixels per tape unit
    std::string tickLabel(float tape) const;
    void endGesture();
    void cancelPress();
    float railWidth() const;          // the absolute-position rail under the read-out
    float readoutWidth() const;       // the label and read-out's share of the width (all of it when compact)
    float railNorm(float real) const; // where a value sits in the whole range, 0..1
    float railReal(float norm) const;
    float modKey() const; // changes whenever what is drawn about modulation changes

    void stepGrid(int direction); // one tick up or down, as one nudge
    bool chooseStep();            // a value of named steps: lists them instead (false: it has none)
    bool onReadout(float x, float y) const;

    std::string label_;
    std::function<float()> live_;
    std::function<std::string(float)> textProvider_, tickProvider_;
    std::function<std::vector<GridTick>()> grid_;
    bool readoutPress_ = false; // the press began on the number: a click there types a value
    bool coastFree_ = false;    // a flick made with Shift glides off the grid
    float pressX_ = 0.0f, pressY_ = 0.0f;
    Smooth presence_;
    float shownPresence_ = 1.0f;
    bool log_ = false;
    float mul_ = 1.0f; // real -> display units
    float designPx_ = 6.4f;
    float labelWidth_ = 148.0f;
    bool compact_ = false;
    float minor_ = 2.0f, major_ = 10.0f;
    Spring shown_; // tape position being drawn
    Smooth hover_;
    Smooth grab_;
    bool dragging_ = false;
    bool coasting_ = false;
    bool railDrag_ = false;  // dragging the rail: the value follows the pointer absolutely
    JumpPress railPress_;
    bool depthDrag_ = false; // Alt-drag: setting how far the selected source moves this control
    visage::MouseButton button_ = visage::kMouseButtonNone;
    bool createdRoute_ = false;
    int depthSlot_ = -1;
    Route depthRoute_{};      // the route being set, to notice if the matrix changes underneath
    bool railJumped_ = false; // the last press was a plain click on the rail
    bool isDest_ = false;
    float modKey_ = -1.0f;
    float lastX_ = 0.0f, lastY_ = 0.0f;
    float velocity_ = 0.0f;   // tape units per second
    float pulled_ = 0.0f;     // sideways travel since the last tick, in tape units
    float dragTape_ = 0.0f;   // un-snapped tape position while dragging
    float coastValue_ = 0.0f; // what the coast last wrote; a different value means someone else moved it
    float drawnLive_ = 0.0f;
    std::string drawnText_;
    bool primed_ = false;
};

// A choice parameter as a row of tokens; the underline slides to the selection.
class TokenRow final : public ParamFrame {
  public:
    TokenRow(Context& context, int id, float designSize = 12.0f, float designGap = 14.0f, float designPitch = 24.0f);
    template <ParamEnum E>
    TokenRow(Context& context, E id, float designSize = 12.0f, float designGap = 14.0f, float designPitch = 24.0f)
        : TokenRow(context, static_cast<int>(id), designSize, designGap, designPitch) {}

    float preferredHeight(float width);
    void tick() override;
    void resized() override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent& e) override;
    void mouseMove(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent& e) override;

  private:
    void paint(visage::Canvas& canvas) override;
    void pickAt(visage::Point at);
    TokenStrip strip_;
    bool drawnRelevant_ = true;
};

// Choices that are not a parameter (a section's key, a bridge's length): the tokens of a TokenRow, with what they
// are, which is selected and what a pick does supplied by the product, read as it draws (the list may change).
// A pick of the selected token does nothing. Wraps onto more rows when the column is narrow.
class ChoiceRow final : public visage::Frame, public Live {
  public:
    ChoiceRow(Context& context, std::function<std::vector<std::string>()> items, std::function<int()> selected,
              std::function<void(int)> pick, float designSize = 12.0f, float designGap = 14.0f,
              float designPitch = 24.0f);
    ~ChoiceRow() override;

    float preferredHeight(float width);
    void tick() override;
    void resized() override;
    void draw(visage::Canvas& canvas) override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseMove(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent& e) override;

  private:
    void refresh();
    void placeSpots();
    void pickAt(int index);
    Context& context_;
    TokenStrip strip_;
    std::function<std::vector<std::string>()> items_;
    std::function<int()> selected_;
    std::function<void(int)> pick_;
    std::vector<std::string> shown_;
    // Each choice for the keyboard and a screen reader ("Phase", "Magnitude, selected"), stepped with the arrows.
    std::vector<std::unique_ptr<Hotspot>> spots_;
    std::vector<Hotspot*> row_;
};

// A two-state parameter: a small switch with its sentence.
class Toggle final : public ParamFrame {
  public:
    Toggle(Context& context, int id, std::string label);
    template <ParamEnum E>
    Toggle(Context& context, E id, std::string label) : Toggle(context, static_cast<int>(id), std::move(label)) {}
    void tick() override;

  private:
    void paint(visage::Canvas& canvas) override;
    std::string label_;
    Spring knob_;
    Smooth hover_;
    bool primed_ = false;
    bool drawnRelevant_ = true;
};

// Tabs that are not parameters (deck pages, modulator pages).
class TabRow final : public visage::Frame, public Live {
  public:
    TabRow(Context& context, std::vector<std::string> items, std::function<int()> selected,
           std::function<void(int)> onSelect, float designSize = 11.5f, float designGap = 18.0f);
    ~TabRow() override;

    float widthWithTrailingGap() {
        strip_.layout(context_, 4096.0f);
        return strip_.after(context_).x();
    }
    void setItems(std::vector<std::string> items) {
        strip_.setItems(std::move(items));
        redraw();
    }
    // One row, except in a narrow window (Context::narrow), where the tabs wrap onto as many as `width` needs.
    float preferredHeight(float width) {
        strip_.layout(context_, width);
        return strip_.contentHeight(context_);
    }
    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void resized() override { strip_.layout(context_, across(), width(), height()); }
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseMove(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent& e) override;
    bool keyPress(const visage::KeyEvent& key) override;
    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }

  private:
    float across() const { return context_.narrow ? width() : 4096.0f; }
    Context& context_;
    TokenStrip strip_;
    std::function<int()> selected_;
    std::function<void(int)> onSelect_;
    int drawn_ = -2;
    hba::ui::FocusVisibility focusCue_;
};

// A quiet text button. An action control, so keyboard focus and screen readers reach it.
class TextButton final : public visage::Frame, public Live, public hba::ui::ActionControl {
  public:
    TextButton(Context& context, std::string label, std::function<void()> onClick, float designSize = 11.5f);
    ~TextButton() override;

    // How it is drawn: bare text (the default), framed as an action the page offers (as DragOut is), or framed in
    // the product's light as the page's main action.
    enum class Look { text, framed, primary };

    void setLabel(std::string label);
    void setEnabled(bool enabled);
    void setActive(bool active);
    void setLook(Look look);
    // Marks it as a button that opens a menu: a chevron after its label, as a Chooser draws one.
    void setMenu(bool menu) {
        menu_ = menu;
        redraw();
    }
    void setJustification(visage::Font::Justification j) { just_ = j; }
    void setWeight(Weight w) { weight_ = w; }
    void setOnRightClick(std::function<void()> fn) { onRight_ = std::move(fn); }
    void setOnClick(std::function<void()> fn) { onClick_ = std::move(fn); }
    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void mouseEnter(const visage::MouseEvent&) override;
    void mouseExit(const visage::MouseEvent&) override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent& e) override;
    bool keyPress(const visage::KeyEvent& key) override;
    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }
    void activate() override;

  private:
    Context& context_;
    std::string label_;
    std::function<void()> onClick_, onRight_;
    float size_;
    Weight weight_ = Weight::regular;
    visage::Font::Justification just_ = visage::Font::kCenter;
    Look look_ = Look::text;
    Smooth hover_;
    Smooth press_;
    LiftedPress finger_;
    bool enabled_ = true, active_ = false, hovered_ = false, menu_ = false, armed_ = false;
    hba::ui::FocusVisibility focusCue_;
};

// Interactive ADSR. Drag the nodes: attack and release sideways, the decay/sustain corner both ways.
class EnvGraph final : public visage::Frame, public Live {
  public:
    EnvGraph(Context& context, std::array<int, 4> adsr, std::function<float()> liveLevel);
    template <ParamEnum E>
    EnvGraph(Context& context, E attack, E decay, E sustain, E release, std::function<float()> liveLevel)
        : EnvGraph(
              context,
              {static_cast<int>(attack), static_cast<int>(decay), static_cast<int>(sustain), static_cast<int>(release)},
              std::move(liveLevel)) {}
    ~EnvGraph() override;

    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseDrag(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent& e) override;
    void mouseMove(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent& e) override;

  private:
    struct Geometry {
        float x0, y0, w, h, xa, xd, xs, xr, ys;
    };
    Geometry geometry() const;
    int nodeAt(float x, float y) const;
    float timeNorm(int id) const;
    void finishDrag();

    Context& context_;
    std::array<int, 4> ids_;
    std::function<float()> live_;
    std::array<Smooth, 3> nodeGlow_{};
    Smooth presence_{1.0f, 1.0f};
    std::array<float, 4> drawn_{};
    int hover_ = -1, drag_ = -1;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    float lastX_ = 0.0f, lastY_ = 0.0f;
    float drawnLive_ = 0.0f;
};

} // namespace hba::kit
