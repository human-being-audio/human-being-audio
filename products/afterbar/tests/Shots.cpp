// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Shots.h"

using namespace afterbar;

TEST_CASE("Screenshots: the first screen and the example in every mode", "[.shots]") {
    test::Shots s("editor");
    s.shot("first phrase");
    s.click("Skip to editor", s.find("First phrase"));
    s.shot("empty project");
    s.click("Load example");
    s.shot("example");
    for (const char* cell : {"1 Take 1", "4 A", "4 Take 1"}) {
        s.click(cell);
        s.shot(cell);
    }
    for (const char* mode : {"Continue", "Bridge", "New part", "Transcribe", "Replace", "Split mix", "Vary"}) {
        s.click(mode);
        s.shot(juce::String("mode ") + mode);
    }
    s.click("Continue");
    dynamic_cast<juce::ComboBox&>(*s.find("Request part")).setSelectedId(2, juce::sendNotificationSync);
    s.shot("continue all parts");
}

TEST_CASE("Screenshots: every sheet", "[.shots]") {
    test::Shots s("sheets");
    s.click("Skip to editor", s.find("First phrase"));
    s.click("Load example");
    auto* sheet = s.find("Panel");
    REQUIRE(sheet);
    auto close = [&](const char* id) { s.click(id, sheet); };
    s.click("OpenAI");
    s.shot("account");
    s.click("Cancel", s.find("Account", sheet));
    s.click("Add part");
    s.shot("add part");
    close("Cancel");
    s.click("Edit part");
    s.shot("edit part");
    close("Cancel");
    s.click("Routing");
    s.shot("routing");
    close("Apply");
    s.click("1 Take 1");
    dynamic_cast<VoiceMenu&>(*s.find("Voice")).customKeys();
    s.shot("custom keys");
    close("Cancel");
}
