// SPDX-License-Identifier: GPL-3.0-or-later
// The two menus a desktop editor opens in windows of their own, its presets and its size (hba/host/plugin_editor.h),
// built by hba_product_tests against each product's plug-in: drawn in that product's colours, as the kit's menus are.
#include <hba/host/message_thread.h>
#include <hba/host/plugin_editor.h>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <cstdlib>
#include <functional>
#include <memory>

namespace {

int pixelsOf(const juce::Image& shot, unsigned argb) {
    const juce::Image::BitmapData pixels(shot, juce::Image::BitmapData::readOnly);
    const juce::Colour wanted(argb);
    const auto alike = [](juce::uint8 a, juce::uint8 b) { return std::abs(int(a) - int(b)) <= 3; };
    int found = 0;
    for (int y = 0; y < pixels.height; ++y)
        for (int x = 0; x < pixels.width; ++x) {
            const auto p = pixels.getPixelColour(x, y);
            found += p.getAlpha() == 255 && alike(p.getRed(), wanted.getRed()) &&
                             alike(p.getGreen(), wanted.getGreen()) && alike(p.getBlue(), wanted.getBlue())
                         ? 1
                         : 0;
        }
    return found;
}

} // namespace

TEST_CASE("The preset and size menus open in the product's own colours", "[menu]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    REQUIRE(processor != nullptr);
    processor->prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditorAndMakeActive());
    auto* host = dynamic_cast<hba::host::KitModelHost*>(editor.get());
    REQUIRE(host != nullptr);
    auto* model = host->kitModel();
    REQUIRE(model != nullptr);
    REQUIRE(model->openHostPresetMenu);
    REQUIRE(model->openEditorSizeMenu);
    const auto look = host->menuLook();
    auto* const processWide = &juce::LookAndFeel::getDefaultLookAndFeel();

    visage::Frame anchor;
    anchor.setBounds(40.0f, 10.0f, 120.0f, 24.0f);
    for (const bool presets : {true, false}) {
        INFO((presets ? "the preset menu" : "the size menu"));
        (presets ? model->openHostPresetMenu : model->openEditorSizeMenu)(anchor);
        auto* menu = juce::Component::getCurrentlyModalComponent();
        REQUIRE(menu != nullptr);
        CHECK(&juce::LookAndFeel::getDefaultLookAndFeel() == processWide);
        // The arrow keys light a row, as the pointer does.
        REQUIRE(menu->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));

        for (const float scale : {1.0f, 2.0f}) {
            INFO("at a display's scale of " << scale);
            const auto shot = menu->createComponentSnapshot(menu->getLocalBounds(), false, scale);
            // The first row's own size: a bank with many categories opens in columns.
            const auto lit = menu->getChildComponent(0)->getBounds().toFloat() * scale;
            const int row = static_cast<int>(lit.getWidth() * lit.getHeight());
            CHECK(pixelsOf(shot, look.accent) > row / 2);
            CHECK(pixelsOf(shot, look.ground) > row);
            // Set HBA_MENU_PNG to a folder to look at them.
            if (const auto folder = juce::SystemStats::getEnvironmentVariable("HBA_MENU_PNG", {});
                folder.isNotEmpty()) {
                const auto name = juce::String(presets ? "presets" : "size") + "@" + juce::String(int(scale)) + "x.png";
                juce::FileOutputStream out{juce::File(folder).getChildFile(name)};
                out.setPosition(0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream(shot, out);
            }
        }

        menu->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        CHECK(
            hba::host::runMessageThreadUntil([] { return juce::Component::getCurrentlyModalComponent() == nullptr; }));
    }
}

TEST_CASE("A preset menu still open when its editor closes keeps its look until it closes too", "[menu]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    REQUIRE(processor != nullptr);
    processor->prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditorAndMakeActive());
    auto& host = dynamic_cast<hba::host::KitModelHost&>(*editor);
    auto* model = host.kitModel();
    const auto look = host.menuLook();
    REQUIRE(model != nullptr);
    visage::Frame anchor;
    anchor.setBounds(40.0f, 10.0f, 120.0f, 24.0f);
    model->openHostPresetMenu(anchor);
    juce::Component::SafePointer<juce::Component> menu(juce::Component::getCurrentlyModalComponent());
    REQUIRE(menu != nullptr);

    REQUIRE(menu->keyPressed(juce::KeyPress(juce::KeyPress::downKey)));

    editor.reset();
    REQUIRE(menu != nullptr);
    CHECK(pixelsOf(menu->createComponentSnapshot(menu->getLocalBounds()), look.accent) > 0);
    juce::PopupMenu::dismissAllActiveMenus();
    CHECK(hba::host::runMessageThreadUntil([&] { return menu == nullptr; }));
}
