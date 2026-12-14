// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Zone.h"

namespace afterbar {
// A box over the editor, pointing at what opened it, around content it does not own. A click outside it, Escape or its
// owner closes it; Escape also gives the keyboard back to what opened it. The box is drawn in the editor's design, so
// the rectangles it is given are design rectangles.
class Popover {
    class Box final : public juce::CallOutBox {
      public:
        Box(Popover& o, juce::Component& content, juce::Rectangle<int> target, juce::Component& parent)
            : CallOutBox(content, target, &parent), owner(o) {}
        bool keyPressed(const juce::KeyPress& key) override {
            const bool escape = key.isKeyCode(juce::KeyPress::escapeKey);
            const bool used = CallOutBox::keyPressed(key);
            if (escape)
                owner.giveBack();
            return used;
        }
        void visibilityChanged() override {
            if (!isVisible())
                owner.hidden(*this);
        }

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

    void hidden(Box& closing) {
        if (box.get() != &closing)
            return;
        if (auto* parent = box->getParentComponent())
            parent->removeChildComponent(box.get());
        retired.boxes.push_back(std::move(box));
        retired.triggerAsyncUpdate();
    }

  public:
    bool isOpen() const { return box != nullptr; }
    bool holds(const juce::Component* c) const { return box && c == box.get(); }
    // Where the box is drawn in the editor's design, or nothing while it is closed.
    juce::Rectangle<int> covers() const { return box ? box->getBounds() : juce::Rectangle<int>{}; }
    void open(juce::Component& inside, juce::Component& parent, juce::Component& from, juce::Rectangle<int> at,
              juce::Rectangle<int> within, juce::AffineTransform scale) {
        close();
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
        inside.grabKeyboardFocus();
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
    void giveBack() {
        if (opener != nullptr && opener->isShowing() && opener->isEnabled())
            opener->grabKeyboardFocus();
    }
};
} // namespace afterbar
