// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Browser.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace kd::ui {
using Colour = juce::Colour;
using Canvas = juce::Graphics;
using Rect = juce::Rectangle<float>;
using XY = juce::Point<float>;
using Text = juce::String;
using Align = juce::Justification;

// The studio's chrome, as hba::kit::Theme and design/studio/brand.py draw it: ink on near-black, one-pixel hairlines
// and space instead of boxes. Colour belongs to the data: the families, and the light, which is the pinned sound's.
inline const Colour ground{0xff09090bu}, well{0xff141417u}, alert{0xffff453au};
inline const Colour ink{0xfff3f1ecu};
inline const Colour secondary = ink.withAlpha(.62f), tertiary = ink.withAlpha(.40f), disabled = ink.withAlpha(.25f),
                    hairline = ink.withAlpha(.10f), hairlineStrong = ink.withAlpha(.18f),
                    hoverWash = ink.withAlpha(.05f), pressedWash = ink.withAlpha(.09f);
// Earlier names, as solid colours on the ground so they also fill.
inline const Colour muted{0xff9a9996u}, line{0xff232325u}, soft{0xff1f1f22u}, black{0xff09090bu}, header{0xff09090bu},
    rail{0xff09090bu}, inset{0xff141417u}, warning{0xffffb85cu}, iris{0xfff3f1ecu}, lit{0xfff3f1ecu}, desk{0xff09090bu},
    raised{0xff18181bu};

constexpr int width = 1536, height = 1024, split = 1110, top = 56;
constexpr int rowHeight = 56, listStart = 402;

// Type sizes at design scale. Nothing is drawn smaller than the caption.
namespace type {
constexpr float caption = 11, small = 12.5f, body = 14, title = 30, value = 25, unit = 13;
}

enum class Shape {
    pin,
    folder,
    help,
    fit,
    plus,
    minus,
    close,
    back,
    forward,
    search,
    map,
    nearby,
    sound,
    mute,
    stop,
    more,
    loop,
    shuffle,
    undo,
    redo,
    pads,
    sample,
    envelope,
    kit,
    star,
    starred,
    reveal,
    grip,
    sort,
    filter,
    chevron,
    play
};
enum Weight { regular, medium, bold };
using Region = Family;
inline constexpr const auto& regionNames = familyNames;
Region region(const Sound& s);
Colour paintFor(Region family);
Colour paintFor(const Sound* s);
Text labelFor(const Sound* s);
Text middle();
juce::Font font(float size, Weight face = regular, float spacing = 0);
float length(const Text& s, float size, Weight face = regular);
Text sampleLabel(const Text& name, float available, float size, Weight face = regular, float spacing = 0);
void text(Canvas& g, const Text& s, Rect rect, float size, Colour c = ink, Weight face = regular,
          int align = Align::centredLeft, float spacing = 0);
void panel(Canvas& g, Rect r, float radius, Colour fill, Colour edge = juce::Colours::transparentBlack,
           float stroke = 1);
void wash(Canvas&, Rect, Colour topColour, Colour bottomColour, float radius = 0);
void glow(Canvas&, XY, float radius, Colour);
void caption(Canvas&, const Text&, Rect, Colour = secondary, int align = Align::centredLeft);
void focusRing(Canvas& g, Rect r);
void rule(Canvas& g, float x, float y, float w, Colour c = hairline);
void playIcon(Canvas& g, Rect area, Colour accent, bool stop = false, bool glow = false);
void wave(Canvas& g, Rect r, const Sound& s, Colour colour, float progress = -1.f);
void symbol(Canvas& g, Shape shape, Rect rect, Colour c = ink);
void cap(Canvas& g, Rect r, const Text& s);
juce::Image mark();

// The caption voice: small tracked capitals. Returns the drawn width.
float caps(Canvas& g, const Text& s, Rect r, Colour c = secondary, int align = Align::centredLeft,
           float size = type::caption);
float capsWidth(const Text& s, float size = type::caption);
// A big value and its unit, baseline-aligned: "-9.0 dB". Returns the width drawn.
float value(Canvas& g, const Text& number, const Text& unit, Rect r, Colour c = ink, float size = type::value);
// A vertical hairline.
void hairlineAt(Canvas& g, float x, float y, float h, Colour c = hairline);
// A text button: its word (and an optional 16 px icon) in secondary ink, ink and the hover wash when hovered.
void textButton(Canvas& g, Rect r, const Text& word, bool over, bool down, std::optional<Shape> icon = {},
                bool on = false, float size = type::body);
// The one primary action of a view: ink-filled, the word in the ground's colour.
void primaryButton(Canvas& g, Rect r, const Text& word, bool over, bool down, float size = type::body);
// A field's well, with a stronger hairline while it has focus.
void fieldWell(Canvas& g, Rect r, bool focused);
// A raised surface for cards and tooltips: the well, a hairline, radius 4.
void card(Canvas& g, Rect r);
// A ring around a dot: the pin's in ink, a star's thinner.
void ring(Canvas& g, XY centre, float radius, Colour c, float stroke);

// The tape: caption above, a big value, a one-pixel rail the full width with a two-pixel fill from the origin to the
// value in the light and a small index mark. It replaces dials and boxed sliders.
struct TapeLook {
    Text caption, number, unit;
    float position = 0, origin = 0;
    Colour light = ink;
    bool over = false, compact = false, enabled = true;
};
void tape(Canvas& g, Rect r, const TapeLook& look);
// Where the rail sits within a tape's bounds, for hit tests and drags.
Rect tapeRail(Rect r, bool compact);

// The product's light: the pinned sound's family colour, ink when nothing is pinned. It cross-fades on a change.
class Light {
  public:
    Colour now() const { return current; }
    void aim(Colour target, bool animate);
    // Steps the fade; true while it is still moving.
    bool step(double seconds);

  private:
    Colour current = ink, from = ink, to = ink;
    double elapsed = 1, duration = .22;
};

// JUCE keeps focus after a mouse press. Track input modality separately so a
// click on an already tab-focused control also clears its keyboard cue.
template <class Control> class Navigable : public Control {
  public:
    using Control::Control;
    void focusGained(juce::Component::FocusChangeType why) override {
        Control::focusGained(why);
        showCue(why == juce::Component::focusChangedByTabKey);
    }
    void focusLost(juce::Component::FocusChangeType why) override {
        showCue(false);
        Control::focusLost(why);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        showCue(false);
        Control::mouseDown(e);
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if (!Control::keyPressed(key))
            return false;
        showCue(true);
        return true;
    }
    void paintOverChildren(Canvas& g) override {
        if (cue && this->isEnabled())
            focusRing(g, this->getLocalBounds().toFloat());
    }
    bool keyboardCue() const { return cue; }

  private:
    bool cue{};
    void showCue(bool on) {
        if (cue == on)
            return;
        cue = on;
        this->repaint();
    }
};

class Action final : public Navigable<juce::Button> {
  public:
    using Draw = std::function<void(Canvas&, Rect, bool)>;
    Action();
    void setup(juce::Component& parent, const Text& key, const Text& label, Draw art, std::function<void()> fn);
    void label(const Text& title);
    void paintButton(Canvas& g, bool over, bool down) override;
    std::function<void(bool)> hover;
    // A secondary click or a drag that leaves the button. Unset, the button behaves as any button.
    std::function<void(const juce::MouseEvent&)> context, dragOut;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;

  private:
    Draw draw;
    bool dragged = false;
};

// Keep the stored Match values stable across preview versions.
inline constexpr std::array matchOrder{Match::overall, Match::instrument, Match::variety,
                                       Match::attack,  Match::body,       Match::tail};
inline int matchIndex(Match match) {
    return static_cast<int>(std::find(matchOrder.begin(), matchOrder.end(), match) - matchOrder.begin());
}

// Tabs: plain words, the selected one in ink over a two-pixel underline in the light that slides to it.
class Segments final : public juce::Component, private juce::Timer {
  public:
    struct Choice {
        Text name, help, key;
    };
    void setup(std::initializer_list<Choice> words, std::function<void(int)> action, bool views = false, int rows = 1);
    void select(int index);
    int selected() const { return chosen; }
    void label(int index, const Text& word);
    void useTools() {}
    void setLight(Colour c);
    void setMotion(bool animate) { motion = animate; }
    void setTextSize(float size);
    // The width the words need with `gap` between them.
    float naturalWidth(float gap = 24) const;
    void paint(Canvas& g) override;
    void resized() override;

  private:
    void timerCallback() override;
    Rect underline(int index) const;
    std::vector<std::unique_ptr<Action>> buttons;
    std::vector<Text> words;
    int chosen = 0, rowCount = 1;
    float size = type::body;
    Colour light = ink;
    bool motion = true;
    Rect slide, slideFrom;
    double slideStart = 0;
};
} // namespace kd::ui
