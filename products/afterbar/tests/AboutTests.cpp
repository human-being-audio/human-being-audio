// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Shots.h"
#include <studio/Product.h>

#include <algorithm>

using namespace afterbar;

namespace {
void settle() { juce::MessageManager::getInstance()->runDispatchLoopUntil(80); }

void click(juce::Component* c) {
    auto* button = dynamic_cast<juce::Button*>(c);
    REQUIRE(button);
    REQUIRE(button->isEnabled());
    button->triggerClick();
    settle();
}

int depth(juce::Component& parent, juce::Component* child) { return parent.getIndexOfChildComponent(child); }

void escape(juce::Component& editor) { editor.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)); }
} // namespace

TEST_CASE("The wordmark opens the studio's About page over the editor, and Escape and Close return to it") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    p.skipWelcome = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    click(editor->findChildWithID("Load example"));

    auto* wordmark = dynamic_cast<juce::Button*>(editor->findChildWithID("About"));
    REQUIRE(wordmark);
    CHECK(wordmark->getTitle() == "About Afterbar");
    CHECK(wordmark->isAccessible());
    CHECK(wordmark->getWantsKeyboardFocus());
    CHECK(wordmark->getMouseCursor() == juce::MouseCursor(juce::MouseCursor::PointingHandCursor));
    const auto order = editor->createKeyboardFocusTraverser()->getAllComponents(editor.get());
    CHECK(std::find(order.begin(), order.end(), wordmark) != order.end());

    auto* about = editor->findChildWithID("aboutSheet");
    REQUIRE(about);
    CHECK_FALSE(about->isVisible());
    const auto description = about->getDescription();
    for (const char* fact : {hba::product::publisher, hba::product::name, hba::product::version, hba::product::license})
        CHECK(description.contains(fact));

    auto* example = editor->findChildWithID("Load example");
    for (int round = 0; round < 2; ++round) {
        click(wordmark);
        REQUIRE(about->isVisible());
        // Above it only what stays above everything: the tooltip and the resize corner, which still works.
        for (int i = depth(*editor, about) + 1; i < editor->getNumChildComponents(); ++i) {
            CHECK(editor->getChildComponent(i)->isAlwaysOnTop());
            CHECK(editor->getChildComponent(i)->isEnabled());
        }
        CHECK_FALSE(example->isEnabled());
        CHECK_FALSE(wordmark->isEnabled());
        // The page fills the editor at every size it can be dragged to, drawn at the screen's own pixels.
        for (auto [w, h] : {std::pair{834, 574}, std::pair{1192, 820}, std::pair{2384, 1640}}) {
            editor->setSize(w, h);
            CHECK(about->getBounds() == editor->getLocalBounds());
            CHECK(about->getTransform().isIdentity());
        }
        if (round == 0)
            escape(*editor);
        else
            click(about->findChildWithID("closeAbout"));
        CHECK_FALSE(about->isVisible());
        CHECK(example->isEnabled());
        CHECK(wordmark->isEnabled());
    }
}

TEST_CASE("About opens above an open sheet, and closing it returns to the sheet") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    p.skipWelcome = true;
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    click(editor->findChildWithID("Load example"));
    click(editor->findChildWithID("Add part"));
    auto* sheet = editor->findChildWithID("Panel");
    REQUIRE(sheet->isVisible());
    auto* cancel = sheet->findChildWithID("Cancel");
    REQUIRE(cancel);

    auto* wordmark = editor->findChildWithID("About");
    auto* about = editor->findChildWithID("aboutSheet");
    CHECK(depth(*editor, wordmark) > depth(*editor, sheet));
    click(wordmark);
    REQUIRE(about->isVisible());
    CHECK(depth(*editor, about) > depth(*editor, sheet));
    CHECK_FALSE(sheet->isEnabled());

    escape(*editor);
    CHECK_FALSE(about->isVisible());
    CHECK(sheet->isVisible());
    CHECK(cancel->isEnabled());
    CHECK(sheet->isEnabled());
    CHECK_FALSE(editor->findChildWithID("Load example")->isEnabled());
    // Escape now belongs to the sheet again.
    escape(*editor);
    CHECK_FALSE(sheet->isVisible());
}

TEST_CASE("The first screen's wordmark opens About and closing it returns to the first screen") {
    juce::ScopedJuceInitialiser_GUI gui;
    Processor p;
    p.prepareToPlay(48000, 256);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto* start = editor->findChildWithID("First phrase");
    REQUIRE(start->isVisible());
    auto* wordmark = dynamic_cast<juce::Button*>(start->findChildWithID("About"));
    REQUIRE(wordmark);
    CHECK(wordmark->getTitle() == "About Afterbar");
    CHECK_FALSE(editor->findChildWithID("About")->isVisible());

    auto* about = editor->findChildWithID("aboutSheet");
    click(wordmark);
    REQUIRE(about->isVisible());
    CHECK(depth(*editor, about) > depth(*editor, start));
    click(about->findChildWithID("closeAbout"));
    CHECK_FALSE(about->isVisible());
    CHECK(start->isVisible());
    CHECK(start->isEnabled());
    CHECK(wordmark->isEnabled());
}

TEST_CASE("Screenshots: About over the editor, a sheet and the first screen", "[.shots]") {
    test::Shots s("about");
    s.click("About", s.find("First phrase"));
    s.shot("about over the first screen");
    s.click("closeAbout", s.find("aboutSheet"));
    s.click("Skip to editor", s.find("First phrase"));
    s.click("Load example");
    s.click("About");
    s.shot("about over the editor");
    s.editor->setSize(834, 574);
    s.shot("about at the smallest size");
    s.editor->setSize(1192, 820);
    s.click("closeAbout", s.find("aboutSheet"));
    s.click("Routing");
    s.shot("routing sheet");
    s.click("About");
    s.shot("about over a sheet");
}
