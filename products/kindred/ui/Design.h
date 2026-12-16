// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Browser.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace kd::ui {
using Colour = juce::Colour;
using Canvas = juce::Graphics;
using Rect = juce::Rectangle<float>;
using XY = juce::Point<float>;
using Text = juce::String;
using Align = juce::Justification;
inline const Colour ink{0xfff7f7ffu}, muted{0xffabb3c9u}, line{0xff33384bu}, soft{0xff262c40u}, black{0xff070912u},
    header{0xff151825u}, rail{0xff151927u}, inset{0xff0d101cu}, warning{0xffffbc78u}, iris{0xffc4b4ffu},
    lit{0xffa4f5e4u}, desk{0xff0c0e18u}, raised{0xff1e2334u};

constexpr int width = 1536, height = 1024, split = 1110, top = 70;
constexpr int rowHeight = 56, listStart = 402;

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
    kit
};
enum Weight { regular, medium, bold };
enum class Region { kicks, snares, claps, hats, toms, percussion, bass, synths, piano, harp, wind, guitar, pitched };
constexpr std::array<const char*, 13> regionNames{"Kicks",  "Snares", "Claps", "Hats",  "Toms",   "Percussion", "Bass",
                                                  "Synths", "Piano",  "Harp",  "Winds", "Guitar", "Pitched"};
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
void caption(Canvas&, const Text&, Rect, Colour = muted, int align = Align::centredLeft);
void focusRing(Canvas& g, Rect r);
void rule(Canvas& g, float x, float y, float w, Colour c = line);
void playIcon(Canvas& g, Rect area, Colour accent, bool stop = false, bool glow = false);
void wave(Canvas& g, Rect r, const Sound& s, Colour colour, float progress = -1.f);
void symbol(Canvas& g, Shape shape, Rect rect, Colour c = ink);
void cap(Canvas& g, Rect r, const Text& s);
juce::Image mark();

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
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;

  private:
    Draw draw;
};

// Keep the stored Match values stable across preview versions.
inline constexpr std::array matchOrder{Match::overall, Match::instrument, Match::variety,
                                       Match::attack,  Match::body,       Match::tail};
inline int matchIndex(Match match) {
    return static_cast<int>(std::find(matchOrder.begin(), matchOrder.end(), match) - matchOrder.begin());
}

class Segments final : public juce::Component {
  public:
    struct Choice {
        Text name, help;
    };
    void setup(std::initializer_list<Choice> words, std::function<void(int)> action, bool views = false, int rows = 1);
    void select(int index);
    void useTools() { tools = true; }
    void paint(Canvas& g) override;
    void resized() override;

  private:
    std::vector<std::unique_ptr<Action>> buttons;
    int selected = 0, rowCount = 1;
    bool withIcon = false, tools = false;
};
} // namespace kd::ui
