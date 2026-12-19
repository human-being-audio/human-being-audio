// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Roll.h"

namespace afterbar {
inline constexpr int designWidth = 1192, designHeight = 820;

// A part of a larger surface that only places and draws controls: clicks between its controls reach the surface, and
// the keyboard and screen readers take its controls as the surface's own, in the surface's order.
class Layer : public juce::Component {
  public:
    Layer() { setInterceptsMouseClicks(false, true); }

  protected:
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return createIgnoredAccessibilityHandler(*this);
    }
};

// A band of the editor's design, laid out and drawn in its own coordinates. It covers the whole editor and scales each
// control itself, so a control is drawn, clipped and hit exactly as one of the editor's own would be.
class Zone : public Layer {
  public:
    void setBand(juce::Rectangle<int> area) {
        band = area;
        layout();
    }
    // A rectangle of this band in the editor's design.
    juce::Rectangle<int> at(juce::Rectangle<int> r) const { return r + band.getPosition(); }
    juce::AffineTransform scale() const {
        return juce::AffineTransform::scale(float(getWidth()) / designWidth, float(getHeight()) / designHeight);
    }
    void resized() final {
        layout();
        if (!getLocalBounds().isEmpty())
            for (auto* child : getChildren())
                child->setTransform(scale());
    }
    void paint(juce::Graphics& g) final {
        g.addTransform(scale());
        g.setOrigin(band.getPosition());
        draw(g);
    }

  protected:
    virtual void layout() {}
    virtual void draw(juce::Graphics&) {}
    juce::Rectangle<int> area() const { return band.withZeroOrigin(); }
    void place(juce::Component& c, juce::Rectangle<int> r) { c.setBounds(at(r)); }
    template <class C> C& add(C& c, const juce::String& id) {
        c.setName(id);
        c.setComponentID(id);
        addAndMakeVisible(c);
        return c;
    }
    juce::TextButton& button(juce::TextButton& b, const juce::String& id) {
        add(b, id).setButtonText(id);
        b.setMouseCursor(juce::MouseCursor::PointingHandCursor);
        return b;
    }
    // A field's text sits in the middle of the height it is given here, which is the height it is placed at.
    juce::TextEditor& field(juce::TextEditor& c, const juce::String& id, const juce::String& hint, int limit,
                            const juce::String& allowed = {}, int height = 28) {
        add(c, id).setFont(font(15));
        c.setIndents(8, (height - 16) / 2);
        c.setTextToShowWhenEmpty(hint, quiet);
        c.setInputRestrictions(limit, allowed);
        c.setSelectAllWhenFocused(true);
        return c;
    }
    juce::ComboBox& menu(juce::ComboBox& c, const juce::String& id, const juce::StringArray& list) {
        add(c, id).addItemList(list, 1);
        c.setSelectedId(1, juce::dontSendNotification);
        return c;
    }

  private:
    juce::Rectangle<int> band;
};
} // namespace afterbar
