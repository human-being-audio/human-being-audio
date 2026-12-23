// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Find.h"
#include "Processor.h"
#include <catch2/catch_test_macros.hpp>
#include <hba/core/test/environment.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace afterbar::test {
// The editor off screen, driven by component ID, with each screen written as a PNG for a person or an agent to
// look at:
//   AB_SHOTS=/tmp/shots build/dev/tests/afterbar-tests "[shots]"
// A case tagged [.shots] makes one Shots, clicks its way to a screen and calls shot(name).
class Shots {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::File folder;
    int count = 0;

  public:
    Processor processor;
    std::unique_ptr<juce::AudioProcessorEditor> editor;

    explicit Shots(juce::String group) {
        const auto root = hba::core::test::environment("AB_SHOTS");
        if (!root)
            SKIP("Set AB_SHOTS to the folder the screenshots go in.");
        folder = juce::File(*root).getChildFile(group);
        REQUIRE(folder.createDirectory().wasOk());
        processor.prepareToPlay(48000, 256);
        editor.reset(processor.createEditor());
    }
    juce::Component* find(const juce::String& id, juce::Component* in = nullptr) const {
        return test::byId(*(in ? in : editor.get()), id);
    }
    void settle(int ms = 80) const { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }
    // The editor has no window here, so isShowing() is false for everything in it.
    bool shown(const juce::Component* c) const {
        for (; c && c != editor.get(); c = c->getParentComponent())
            if (!c->isVisible())
                return false;
        return c != nullptr;
    }
    // A control that is hidden or disabled cannot be clicked by a player, so it is not clicked here.
    void click(const juce::String& id, juce::Component* in = nullptr) {
        auto* button = dynamic_cast<juce::Button*>(find(id, in));
        INFO("Button " << id);
        REQUIRE(button);
        REQUIRE(shown(button));
        REQUIRE(button->isEnabled());
        button->triggerClick();
        settle();
    }
    void shot(const juce::String& name, float scale = 1.f) {
        settle();
        juce::MemoryOutputStream png;
        REQUIRE(juce::PNGImageFormat().writeImageToStream(
            editor->createComponentSnapshot(editor->getLocalBounds(), true, scale), png));
        const auto file = folder.getChildFile(juce::String(++count).paddedLeft('0', 2) + " " + name + ".png");
        REQUIRE(file.replaceWithData(png.getData(), png.getDataSize()));
    }
};
} // namespace afterbar::test
