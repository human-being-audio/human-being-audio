// SPDX-License-Identifier: GPL-3.0-or-later
// The two menus a desktop editor opens in windows of their own, its presets and its size (hba/host/plugin_editor.h),
// built by hba_product_tests against each product's plug-in: drawn in that product's colours, as the kit's menus are.
#include <hba/host/component_shot.h>
#include <hba/host/desktop_test.h>
#include <hba/host/message_thread.h>
#include <hba/host/plugin_editor.h>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>

using hba::host::pixelsOf;

TEST_CASE("The preset and size menus open in the product's own colours", "[menu]") {
    const hba::host::DesktopTest desktop;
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
            hba::host::keepShot(shot,
                                juce::String(presets ? "presets" : "size") + "@" + juce::String(int(scale)) + "x");
        }

        menu->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        CHECK(
            hba::host::runMessageThreadUntil([] { return juce::Component::getCurrentlyModalComponent() == nullptr; }));
    }
}

TEST_CASE("A preset menu still open when its editor closes keeps its look until it closes too", "[menu]") {
    const hba::host::DesktopTest desktop;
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

TEST_CASE("A host menu belongs to the selected parameter and the editor that requested it", "[host][menu]") {
    struct Menu final : juce::HostProvidedContextMenu {
        Menu(int& calls, bool empty) : shown(calls), hasItems(!empty) {}
        juce::PopupMenu getEquivalentPopupMenu() const override {
            juce::PopupMenu menu;
            if (hasItems)
                menu.addItem(1, "Show automation");
            return menu;
        }
        void showNativeMenu(juce::Point<int>) const override { ++shown; }
        int& shown;
        bool hasItems;
    };
    struct Host final : juce::AudioProcessorEditorHostContext {
        std::unique_ptr<juce::HostProvidedContextMenu>
        getContextMenuForParameter(const juce::AudioProcessorParameter* p) const override {
            requested = p;
            return std::make_unique<Menu>(shown, empty);
        }
        mutable const juce::AudioProcessorParameter* requested = nullptr;
        mutable int shown = 0;
        bool empty = true;
    } host;
    const hba::host::DesktopTest desktop;
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    REQUIRE(processor != nullptr);
    processor->prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditorAndMakeActive());
    auto* model = dynamic_cast<hba::host::KitModelHost&>(*editor).kitModel();
    REQUIRE(model != nullptr);
    REQUIRE(model->paramCount() > 0);
    const auto key = model->param(0).key;
    const auto& menu = model->hostParameterMenu;
    REQUIRE(menu);
    CHECK_FALSE(menu(key));
    editor->setHostContext(&host);
    CHECK_FALSE(menu("missing parameter"));
    CHECK(host.requested == nullptr);
    CHECK_FALSE(menu(key));
    host.empty = false;
    auto open = menu(key);
    REQUIRE(open);
    const auto* requested = dynamic_cast<const juce::RangedAudioParameter*>(host.requested);
    REQUIRE(requested != nullptr);
    CHECK(requested->paramID.toStdString() == key);
    open();
    REQUIRE(hba::host::runMessageThreadUntil([&] { return host.shown == 1; }));
    open();
    editor.reset();
    hba::host::runMessageThread(0.02);
    CHECK(host.shown == 1);
}
