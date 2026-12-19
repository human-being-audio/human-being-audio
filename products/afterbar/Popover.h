// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Zone.h"

namespace afterbar {
// A box over the editor, pointing at what opened it, around content it does not own. A click outside it, Escape or its
// owner closes it. Opening it leaves the keyboard on what opened it, so a key meant for the editor or the host is not
// typed into one of its fields; Tab steps into it. When it closes holding the keyboard, a player who was using Tab
// gets it back at what opened the box, and one who clicked into it is left on no control. The box is drawn in the
// editor's design, so the rectangles it is given are design rectangles.
class Popover {
    class Box final : public juce::CallOutBox {
      public:
        Box(Popover& o, juce::Component& content, juce::Rectangle<int> target, juce::Component& parent)
            : CallOutBox(content, target, &parent), owner(o) {}
        bool keyPressed(const juce::KeyPress& key) override {
            if (key.isKeyCode(juce::KeyPress::tabKey)) {
                owner.tabbing = true;
                if (!held) {
                    owner.enter();
                    return true;
                }
            }
            const bool back = held && key.isKeyCode(juce::KeyPress::escapeKey);
            const bool used = CallOutBox::keyPressed(key);
            if (back)
                owner.giveBack();
            return used;
        }
        // JUCE hides a component before it moves the keyboard off it, so this still says where the keyboard was.
        void focusOfChildComponentChanged(FocusChangeType) override {
            if (isVisible())
                held = hasKeyboardFocus(true);
        }
        void visibilityChanged() override {
            if (!isVisible())
                owner.hidden(*this);
        }
        bool held = false;

      private:
        Popover& owner;
    };
    // A closed box is deleted once the event that closed it has finished with it.
    struct Retired final : juce::AsyncUpdater {
        std::vector<std::unique_ptr<Box>> boxes;
        void handleAsyncUpdate() override { boxes.clear(); }
    };
    std::unique_ptr<Box> box;
    Retired retired;
    juce::Component::SafePointer<juce::Component> opener, content;
    juce::Rectangle<int> target, fit;
    bool tabbing = false;

    void hidden(Box& closing) {
        if (box.get() != &closing)
            return;
        const bool held = closing.held;
        if (auto* parent = box->getParentComponent())
            parent->removeChildComponent(box.get());
        retired.boxes.push_back(std::move(box));
        retired.triggerAsyncUpdate();
        // JUCE has handed the keyboard to the editor's first control.
        if (held && !(tabbing && giveBack()))
            juce::Component::unfocusAllComponents();
    }
    void enter() {
        if (content != nullptr)
            content->grabKeyboardFocus();
    }

  public:
    bool isOpen() const { return box != nullptr; }
    bool holds(const juce::Component* c) const { return box && c == box.get(); }
    // Where the box is drawn in the editor's design, or nothing while it is closed.
    juce::Rectangle<int> covers() const { return box ? box->getBounds() : juce::Rectangle<int>{}; }
    // first: a control that takes the keyboard as the box opens, as a new part's name does.
    void open(juce::Component& inside, juce::Component& parent, juce::Component& from, juce::Rectangle<int> at,
              juce::Rectangle<int> within, juce::AffineTransform scale, juce::Component* first = nullptr) {
        close();
        tabbing = false;
        opener = &from;
        content = &inside;
        target = at;
        fit = within;
        box = std::make_unique<Box>(*this, inside, target, parent);
        box->setArrowSize(9);
        box->setTransform(scale);
        box->updatePosition(target, fit);
        box->setTitle(inside.getTitle());
        box->enterModalState(false);
        if (first)
            first->grabKeyboardFocus();
    }
    // The opener moved, or the content changed its size or its title.
    void place(juce::Rectangle<int> at) {
        target = at;
        if (box) {
            box->updatePosition(target, fit);
            if (content != nullptr)
                box->setTitle(content->getTitle());
        }
    }
    void rescale(juce::AffineTransform scale) {
        if (box)
            box->setTransform(scale);
    }
    void close() {
        if (box) {
            box->exitModalState(0);
            box->setVisible(false);
        }
    }
    // False when what opened the box is no longer there to take the keyboard, as the name of a part just removed.
    bool giveBack() {
        const bool there = opener != nullptr && opener->isShowing() && opener->isEnabled();
        if (there)
            opener->grabKeyboardFocus();
        return there;
    }
};
} // namespace afterbar
