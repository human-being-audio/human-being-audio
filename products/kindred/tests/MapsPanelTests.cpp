// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Editor.h"
#include "MapsPanel.h"
#include <hba/core/wav.h>
#include "Browser.h"
#include <hba/host/message_thread.h>
#include <catch2/catch_test_macros.hpp>

namespace {
juce::Component* control(juce::Component& root, const juce::String& id) {
    if (root.getComponentID() == id)
        return &root;
    for (auto* item : root.getChildren())
        if (auto* match = control(*item, id))
            return match;
    return nullptr;
}
} // namespace
TEST_CASE("The folder control opens Maps and Escape closes it without changing the session", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
    kd::Processor player(temp);
    auto& browser = player.browser();
    auto editor = std::unique_ptr<juce::AudioProcessorEditor>(player.createEditorAndMakeActive());
    auto* maps = control(*editor, "mapsPanel");
    REQUIRE(maps);
    auto* button = dynamic_cast<juce::Button*>(control(*editor, "folder"));
    REQUIRE(button);
    const auto prior = browser.session();
    button->onClick();
    REQUIRE(maps->isVisible());
    REQUIRE(hba::host::runMessageThreadUntil([&] {
        auto* name = control(*maps, "mapName");
        return name && name->isVisible();
    }));
    REQUIRE(maps->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    CHECK_FALSE(maps->isVisible());
    CHECK(browser.session() == prior);
}

TEST_CASE("Two processors reuse the same immutable map while a refresh creates a new revision", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
    struct Cleanup {
        juce::File root;
        ~Cleanup() { root.deleteRecursively(); }
    } cleanup{root};
    auto dir = root.getChildFile("one");
    REQUIRE(dir.createDirectory().wasOk());
    std::vector<float> audio(4800);
    for (std::size_t i = 0; i < audio.size(); ++i)
        audio[i] = .7f * std::sin(static_cast<float>(i) * .021f);
    REQUIRE(hba::core::writeWavFloat(dir.getChildFile("hit.wav").getFullPathName().toStdString(), audio, 1, 48000));
    kd::Processor a(root), b(root);
    auto& first = a.browser();
    auto& second = b.browser();
    const auto id = first.maps().build({{}, "Two", {dir}}, {}, {})->mapId;
    first.openMap(id);
    second.openMap(id);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !first.scanning() && !second.scanning(); }));
    REQUIRE(first.library() != nullptr);
    CHECK(first.library() == second.library());
    audio[120] = .5f;
    REQUIRE(hba::core::writeWavFloat(dir.getChildFile("hit2.wav").getFullPathName().toStdString(), audio, 1, 48000));
    first.rescan();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !first.scanning(); }));
    CHECK(first.count() == 2);
    CHECK(second.count() == 1);
    second.openMap(id);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !second.scanning(); }));
    CHECK(second.count() == 2);
    CHECK(first.library() == second.library());
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !second.ranking(); }));
    CHECK(second.group()[1] != kd::none);
    second.filter("no such recording");
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !second.ranking(); }));
    CHECK(second.group()[1] == kd::none);
    second.filter({});
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !second.ranking(); }));
    CHECK(second.group()[1] != kd::none);
    const auto initial = second.selected();
    second.pin(second.group()[1], false);
    REQUIRE(hba::host::runMessageThreadUntil([&] { return !second.ranking(); }));
    CHECK(second.group()[1] == initial);
}

TEST_CASE("An independently replayed nearby sound can use decoded audio while a share is offline", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
    struct Cleanup {
        juce::File root;
        ~Cleanup() { root.deleteRecursively(); }
    } cleanup{root};
    const auto dir = root.getChildFile("hits");
    REQUIRE(dir.createDirectory().wasOk());
    std::vector<float> audio(4800);
    for (std::size_t i = 0; i < audio.size(); ++i)
        audio[i] = .7f * std::sin(static_cast<float>(i) * .021f);
    REQUIRE(hba::core::writeWavFloat(dir.getChildFile("hit.wav").getFullPathName().toStdString(), audio, 1, 48000));
    kd::Processor p(root);
    p.prepareToPlay(48000, 64);
    auto& b = p.browser();
    b.createMap("One", {dir});
    REQUIRE(hba::host::runMessageThreadUntil([&] { return p.engine.bankGeneration() != 0; }));
    REQUIRE(dir.moveFileTo(root.getChildFile("away")));
    juce::AudioBuffer<float> block(2, 64);
    juce::MidiBuffer midi;
    b.listen(b.selected(), true);
    REQUIRE(hba::host::runMessageThreadUntil([&] {
        p.processBlock(block, midi);
        return b.notice().isNotEmpty() || block.getMagnitude(0, 64) > .01f;
    }));
    CHECK(b.notice().isEmpty());
    CHECK(block.getMagnitude(0, 64) > .01f);
}

TEST_CASE("The maps panel builds, renames, reuses, switches and removes views without touching sources", "[maps]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
    struct Cleanup {
        juce::File root;
        ~Cleanup() { root.deleteRecursively(); }
    } cleanup{dir};
    const auto library = dir.getChildFile("Kit");
    REQUIRE(library.createDirectory().wasOk());
    const auto hit = library.getChildFile("kick.wav");
    std::vector<float> audio(12000);
    for (std::size_t i = 0; i < audio.size(); ++i)
        audio[i] = .75f * std::sin(static_cast<float>(i) * .021f);
    REQUIRE(hba::core::writeWavFloat(hit.getFullPathName().toStdString(), audio, 1, 48000));
    for (int i = 0; i < 25; ++i)
        REQUIRE(hit.copyFileTo(library.getChildFile("take" + juce::String(i) + ".wav")));
    kd::Processor p(dir);
    auto& b = p.browser();
    auto editor = std::unique_ptr<juce::AudioProcessorEditor>(p.createEditorAndMakeActive());
    auto* maps = dynamic_cast<kd::ui::MapsPanel*>(control(*editor, "mapsPanel"));
    REQUIRE(maps);
    auto* name = dynamic_cast<juce::TextEditor*>(control(*maps, "mapName"));
    REQUIRE(name);
    auto action = [&](const char* id) {
        auto* button = dynamic_cast<juce::Button*>(control(*editor, id));
        REQUIRE(button);
        return button;
    };
    auto click = [&](const char* id) {
        auto* button = action(id);
        INFO(id);
        REQUIRE(button->isVisible());
        REQUIRE(button->isEnabled());
        button->onClick();
    };
    auto ready = [&] { return name->isEnabled() && !b.scanning(); };
    auto active = [&] { return !maps->isVisible() && !b.scanning() && !b.ranking(); };
    click("folder");
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    maps->drop({hit});
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    CHECK(maps->getDescription().contains("folders"));
    CHECK_FALSE(action("mapOpen")->isEnabled());
    maps->drop({library});
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    CHECK(name->getText() == "Kit");
    click("mapOpen");
    REQUIRE(hba::host::runMessageThreadUntil(active));
    REQUIRE(b.count() == 1);
    click("library");
    auto* report = dynamic_cast<juce::TextEditor*>(control(*editor, "report"));
    REQUIRE(report);
    CHECK_FALSE(report->getText().contains("duplicate of"));
    click("scanNotes");
    CHECK(report->getText().contains("24 of 25"));
    CHECK(report->getText().contains("duplicate of"));
    CHECK_FALSE(action("notesPrevious")->isEnabled());
    click("notesNext");
    CHECK(report->getText().contains("25 of 25"));
    CHECK_FALSE(action("notesNext")->isEnabled());
    click("notesPrevious");
    click("notesOverview");
    CHECK(report->getText().contains("25 duplicates"));
    click("dismiss");
    const auto id = b.session().mapId;
    click("folder");
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    CHECK(action("chooseMap1")->getTitle().contains("selected, active"));
    CHECK_FALSE(action("mapRemove")->isEnabled());
    name->setText("Acoustic");
    REQUIRE(hba::host::runMessageThreadUntil([&] { return control(*maps, "mapSave")->isEnabled(); }));
    click("mapSave");
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    REQUIRE(b.library());
    CHECK(b.library()->mapName == "Acoustic");
    CHECK(b.session().mapId == id);
    click("mapCopy");
    CHECK(name->getText() == "Acoustic copy");
    click("mapOpen");
    click("minimizeScan");
    REQUIRE(hba::host::runMessageThreadUntil(active));
    CHECK(b.session().mapId != id);
    REQUIRE(b.maps().list().size() == 2);
    click("folder");
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    click("chooseMap1");
    click("mapOpen");
    REQUIRE(hba::host::runMessageThreadUntil(active));
    CHECK(b.session().mapId == id);
    click("folder");
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    click("chooseMap2");
    click("mapRemove");
    CHECK(action("mapRemove")->getTitle() == "Confirm");
    click("mapRemove");
    REQUIRE(hba::host::runMessageThreadUntil(ready));
    CHECK(b.maps().list().size() == 1);
    CHECK(hit.existsAsFile());
    CHECK(b.session().mapId == id);
}
