// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Roll.h"

namespace afterbar {
// The frame every sheet opens in: the scrim over the editor, Apply and Cancel, Escape, focus, and the project as the
// sheet was opened. Each sheet is a Page with its own component, as large as the frame, drawing its card in place.
class Sheet final : public juce::Component {
  public:
    class Page {
      public:
        explicit Page(Sheet& frame) : sheet(frame) {}
        virtual ~Page() = default;
        virtual juce::Component& body() = 0;
        // Labels, places or hides Apply and Cancel, which start each opening as Apply and Cancel of a part card.
        virtual void prepare(juce::TextButton& apply, juce::TextButton& cancel) = 0;
        virtual void accept() = 0;
        virtual void escape() { sheet.close(); }
        virtual bool focus() { return false; }
        // True when the sheet shows the project as it was opened, so a later change to the project closes it.
        virtual bool tied() const { return false; }
        virtual void collect() {}
        virtual void hidden() {}
        virtual void closed(bool) {}

      protected:
        Sheet& sheet;
    };
    juce::TextButton apply, cancel;
    // changed: the project or the sheet on show changed. linked: only the account's state did.
    std::function<void()> changed, linked;
    Sheet() {
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        setWantsKeyboardFocus(true);
        for (auto* b : {&cancel, &apply}) {
            const juce::String id = b == &apply ? "Apply" : "Cancel";
            b->setName(id);
            b->setComponentID(id);
            b->setButtonText(id);
            b->setMouseCursor(juce::MouseCursor::PointingHandCursor);
            addChildComponent(*b);
        }
        cancel.onClick = [this] { close(); };
        apply.onClick = [this] { page->accept(); };
        apply.setColour(juce::TextButton::buttonColourId, accent);
        apply.setColour(juce::TextButton::textColourOffId, ground);
    }
    void add(Page& p) {
        addChildComponent(p.body());
        cancel.toFront(false);
        apply.toFront(false);
        pages.push_back(&p);
    }
    const Song& song() const { return layout; }
    bool showing(const Page& p) const { return isVisible() && page == &p; }
    bool stale(const Song& current) const { return isVisible() && page->tied() && layout != current; }
    void close() {
        setVisible(false);
        changed();
    }
    void open(Page& next, Song s) {
        page = &next;
        setDescription({});
        apply.setBounds(716, 519, 142, 34);
        cancel.setBounds(617, 519, 91, 34);
        layout = std::move(s);
        // Apply and Cancel are hidden too: that clears the pressed look a click on the last sheet left on them.
        for (auto* c : getChildren())
            c->setVisible(false);
        for (auto* p : pages)
            if (p != &next)
                p->hidden();
        next.body().setVisible(true);
        cancel.setVisible(true);
        apply.setVisible(true);
        apply.setEnabled(true);
        next.prepare(apply, cancel);
        setVisible(true);
        toFront(false);
        changed();
        if (isShowing() && !next.focus())
            grabKeyboardFocus();
        repaint();
    }
    void collect() {
        for (auto* p : pages)
            p->collect();
    }
    bool keyPressed(const juce::KeyPress& k) override {
        if (k.getKeyCode() != juce::KeyPress::escapeKey)
            return false;
        page->escape();
        return true;
    }
    void visibilityChanged() override {
        if (!isVisible())
            for (auto* p : pages)
                p->closed(p == page);
    }
    void paint(juce::Graphics& g) override { g.fillAll(ground.withAlpha(.84f)); }

  private:
    std::vector<Page*> pages;
    Page* page = nullptr;
    Song layout;
};

// A sheet drawn over the whole frame. Clicks between its controls reach the frame, and screen readers see its
// controls as the frame's own.
class Card : public juce::Component, public Sheet::Page {
  public:
    explicit Card(Sheet& frame) : Page(frame) {
        setInterceptsMouseClicks(false, true);
        setBounds(0, 0, 1192, 820);
        frame.add(*this);
    }
    juce::Component& body() final { return *this; }

  protected:
    template <class C> C& place(C& c, const juce::String& id, int x, int y, int w, int h = 34) {
        c.setName(id);
        c.setComponentID(id);
        c.setBounds(x, y, w, h);
        addAndMakeVisible(c);
        return c;
    }
    // Outline is how much the card's edge is brightened, none when zero.
    static void paintCard(juce::Graphics& g, juce::Rectangle<float> box, float radius, float outline = 0) {
        g.setColour(panel);
        g.fillRoundedRectangle(box, radius);
        if (outline > 0) {
            g.setColour(line.brighter(outline));
            g.drawRoundedRectangle(box, radius, 1);
        }
    }
    // The small card that asks one thing: a part's name and voicing, or whether to analyse a recording.
    static void paintPrompt(juce::Graphics& g, const juce::String& heading, const juce::String& text) {
        paintCard(g, {304, 226, 584, 354}, 12, .18f);
        g.setColour(accent);
        g.fillRoundedRectangle(335, 249, 34, 3, 1);
        label(g, heading, {334, 263, 524, 31}, 23, ink, true);
        g.setFont(font(15));
        g.setColour(muted);
        g.drawFittedText(text, 334, 299, 524, 49, juce::Justification::centredLeft, 3, .94f);
    }
    static void paintFootnote(juce::Graphics& g, const juce::String& text, juce::Colour colour) {
        g.setColour(colour);
        g.setFont(font(13));
        g.drawFittedText(text, 334, 477, 524, 34, juce::Justification::centredLeft, 2, .95f);
    }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return createIgnoredAccessibilityHandler(*this);
    }
};
} // namespace afterbar
