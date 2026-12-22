// SPDX-License-Identifier: GPL-3.0-or-later
// The dialogs an editor opens (hba/host/studio_dialog.h), built by hba_product_tests against each product's plug-in:
// drawn in that product's colours, as its menus are, and closed with it. What a dialog does is StudioDialogTests.cpp's.
#include <hba/host/component_shot.h>
#include <hba/host/desktop_test.h>
#include <hba/host/message_thread.h>
#include <hba/host/plugin_editor.h>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

namespace {

struct OpenEditor {
    OpenEditor() {
        REQUIRE(processor != nullptr);
        processor->prepareToPlay(48000.0, 512);
        editor.reset(processor->createEditorAndMakeActive());
        host = dynamic_cast<hba::host::KitModelHost*>(editor.get());
        REQUIRE(host != nullptr);
        REQUIRE(host->kitModel() != nullptr);
    }

    const hba::host::DesktopTest desktop;
    std::unique_ptr<juce::AudioProcessor> processor{createPluginFilter()};
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    hba::host::KitModelHost* host = nullptr;
};

} // namespace

TEST_CASE("The save dialog and an error open in the product's own colours", "[dialog]") {
    const OpenEditor open;
    auto& model = *open.host->kitModel();
    REQUIRE(model.presetFiles.favouritesFailed);
    const auto look = open.host->menuLook();
    auto* const processWide = &juce::LookAndFeel::getDefaultLookAndFeel();

    for (const bool saving : {true, false}) {
        INFO((saving ? "the save dialog" : "an error"));
        if (saving)
            model.savePreset();
        else
            model.presetFiles.favouritesFailed();
        auto* dialog = dynamic_cast<hba::host::StudioDialog*>(juce::Component::getCurrentlyModalComponent());
        REQUIRE(dialog != nullptr);
        CHECK(&juce::LookAndFeel::getDefaultLookAndFeel() == processWide);
        for (const float scale : {1.0f, 2.0f}) {
            INFO("at a display's scale of " << scale);
            const auto shot = dialog->createComponentSnapshot(dialog->getLocalBounds(), false, scale);
            const int all = shot.getWidth() * shot.getHeight();
            CHECK(hba::host::pixelsOf(shot, look.ground) > all / 2);
            // The main button: a tint of the accent on the box's ground, and a stronger one around it.
            const auto tint = hba::ui::colour::lerpArgb(look.ground, look.accent, 0.16f);
            CHECK(hba::host::pixelsOf(shot, tint) > 40);
            CHECK(hba::host::pixelsOf(shot, hba::ui::colour::lerpArgb(tint, look.accent, 0.75f)) > 40);
            hba::host::keepShot(shot, juce::String(saving ? "save" : "error") + "@" + juce::String(int(scale)) + "x");
        }
        CHECK(dialog->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
        CHECK(
            hba::host::runMessageThreadUntil([] { return juce::Component::getCurrentlyModalComponent() == nullptr; }));
    }
}

TEST_CASE("A dialog closes with the editor it was opened over", "[dialog]") {
    OpenEditor open;
    open.host->kitModel()->savePreset();
    const juce::Component::SafePointer<juce::Component> dialog(juce::Component::getCurrentlyModalComponent());
    REQUIRE(dialog != nullptr);
    open.editor.reset();
    CHECK(dialog == nullptr);
    CHECK(hba::host::runMessageThreadUntil([] { return juce::Component::getCurrentlyModalComponent() == nullptr; }));
}
