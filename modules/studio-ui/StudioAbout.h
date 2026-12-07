// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "studio/Product.h"
#include "HbaStudioArt.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <functional>

namespace hba {

// Shared masthead and navigation. Each product paints the page below it.
class StudioAbout : public juce::Component {
public:
    StudioAbout() {
        setComponentID("aboutSheet");
        setTitle(juce::String("About ") + product::name);
        setDescription(juce::String(product::publisher) + " / " + product::name + " " + product::version + " / " + product::license);
        setWantsKeyboardFocus(true);
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        source.setComponentID("aboutSource");
        source.setTitle(juce::String(product::name) + " source code on GitHub");
        manual.setComponentID("aboutManual");
        manual.setTitle(juce::String(product::name) + " user manual");
        whatsNew.setComponentID("aboutChangelog");
        whatsNew.setTitle("What's new in " + juce::String(product::name) + ": every version's changes");
        closeButton.setComponentID("closeAbout");
        closeButton.setTitle("Close");
        closeButton.setTooltip("Close About (Escape)");
        closeButton.setMouseCursor(juce::MouseCursor::PointingHandCursor);
        closeButton.onClick = [this] { close(); };
        addAndMakeVisible(whatsNew);
        addAndMakeVisible(manual);
        addAndMakeVisible(source);
        addAndMakeVisible(closeButton);
    }
    virtual void open() {
        setVisible(true);
        toFront(false);
        if (isShowing()) grabKeyboardFocus();
    }
    virtual void close() {
        setVisible(false);
        if (onClosed) onClosed();
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if (key != juce::KeyPress::escapeKey) return false;
        close();
        return true;
    }
    void resized() override {
        // A narrow editor (Ligature Link's at its smallest) shortens "Source code" rather than cover the mark.
        for (const char* sourceLabel : {"Source code", "Source"}) {
            source.setButtonText(sourceLabel);
            auto row = getLocalBounds().removeFromTop(64).reduced(16, 10);
            closeButton.setBounds(row.removeFromRight(44));
            row.removeFromRight(8);
            for (Link* link : {&source, &manual, &whatsNew}) {
                link->setBounds(row.removeFromRight(link->naturalWidth()));
                row.removeFromRight(4);
            }
            if (whatsNew.getX() >= kTitleLeft)
                break;
        }
    }
    void paintOverChildren(juce::Graphics& g) override {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(mark, {23.0f, 15.0f, 34.0f, 34.0f});
        const auto version = juce::String(product::name) + "  /  " + product::version + "  /  " + product::license;
        auto title = titleArea();
        if (title.getWidth() < kTitleMin) {
            // No room beside the links: the version goes under the masthead, where pageTop() leaves its line.
            g.setColour(juce::Colour(0xffa8afb8));
            g.setFont(juce::FontOptions(13.0f));
            g.drawText(version, juce::Rectangle<int>(23, kMasthead, getWidth() - 46, kVersionLine),
                       juce::Justification::centredLeft);
            return;
        }
        g.setColour(juce::Colour(0xfff3f4f6));
        g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
        g.drawText(product::publisher, title.removeFromTop(35), juce::Justification::bottomLeft);
        g.setColour(juce::Colour(0xffa8afb8));
        g.setFont(juce::FontOptions(13.0f));
        g.drawText(version, title.removeFromTop(21), juce::Justification::centredLeft);
    }
    // Where the page below the masthead starts: under the version line when the masthead has no room for it.
    int pageTop() const { return titleArea().getWidth() < kTitleMin ? kMasthead + kVersionLine : kMasthead; }
    void paint(juce::Graphics& g) override {
        g.setColour(juce::Colours::white.withAlpha(0.16f));
        g.fillRect(20, 63, getWidth() - 40, 1);
    }
    std::function<void()> onClosed;

private:
  static constexpr int kTitleLeft = 68, kTitleMin = 96, kMasthead = 64, kVersionLine = 22;
  juce::Rectangle<int> titleArea() const {
      return getLocalBounds().removeFromTop(kMasthead).withLeft(kTitleLeft).withRight(whatsNew.getX() - 12);
  }
  static juce::FontOptions linkFont() { return juce::FontOptions(14.0f); }
  static void paintFocus(juce::Graphics& g, const juce::Button& button) {
      if (!button.hasKeyboardFocus(true))
          return;
      g.setColour(juce::Colour(0xff86cce9));
      g.drawRoundedRectangle(button.getLocalBounds().toFloat().reduced(2), 4, 1);
  }
    struct Close : juce::Button {
        Close() : juce::Button("Close") {}
        void paintButton(juce::Graphics& g, bool hover, bool down) override {
            const auto c = getLocalBounds().toFloat().getCentre();
            g.setColour(hover || down ? juce::Colours::white : juce::Colour(0xffb6bec8));
            g.drawLine(c.x-6, c.y-6, c.x+6, c.y+6, 1.7f);
            g.drawLine(c.x+6, c.y-6, c.x-6, c.y+6, 1.7f);
            paintFocus(g, *this);
        }
    } closeButton;
    struct Link : juce::HyperlinkButton {
        Link(const char* label, const char* url) : HyperlinkButton(label, juce::URL(url)) {}
        // The label, a gap, the arrow, and the padding either side.
        int naturalWidth() const {
            const auto label = juce::GlyphArrangement::getStringWidth(juce::Font(linkFont()), getButtonText());
            return static_cast<int>(std::ceil(label)) + 6 + kArrow + 2 * kPad;
        }
        void paintButton(juce::Graphics& g, bool hover, bool down) override {
            g.setColour(hover || down ? juce::Colours::white : juce::Colour(0xffbac3cf));
            g.setFont(linkFont());
            auto area = getLocalBounds().toFloat().reduced(kPad, 0);
            auto arrow = area.removeFromRight(kArrow).getCentre();
            g.drawText(getButtonText(), area, juce::Justification::centredLeft);
            g.drawLine(arrow.x-3, arrow.y+3, arrow.x+3, arrow.y-3, 1.3f);
            g.drawLine(arrow.x-3, arrow.y-3, arrow.x+3, arrow.y-3, 1.3f);
            g.drawLine(arrow.x+3, arrow.y-3, arrow.x+3, arrow.y+3, 1.3f);
            paintFocus(g, *this);
        }
        static constexpr int kPad = 6, kArrow = 12;
    };
    Link whatsNew{"What's new", product::changelog};
    Link manual{"Manual", product::manual};
    Link source{"Source code", product::source};
    const juce::Image mark = juce::ImageCache::getFromMemory(HbaStudioArt::mark_png, HbaStudioArt::mark_pngSize);
};
}
