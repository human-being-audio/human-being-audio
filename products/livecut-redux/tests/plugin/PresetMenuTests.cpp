// SPDX-License-Identifier: GPL-3.0-or-later
// The preset menu a right-click on the preset's name opens (hba/host/plugin_editor.h), read and picked from as a
// screen reader does. The bank interleaves the three ways to play, so its categories are not in runs.
#include <hba/host/desktop_test.h>
#include <hba/host/message_thread.h>
#include <hba/host/plugin_editor.h>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using Action = juce::AccessibilityActionType;

struct Row {
    std::string title;
    bool marked = false;
    juce::AccessibilityHandler* handler = nullptr;

    bool opensSubmenu() const { return handler->getActions().contains(Action::showMenu); }
    void press() const { REQUIRE(handler->getActions().invoke(Action::press)); }
};

// The rows of the menu window in front.
std::vector<Row> openRows() {
    auto* menu = juce::Component::getCurrentlyModalComponent();
    REQUIRE(menu != nullptr);
    std::vector<Row> rows;
    for (auto* child : menu->getChildren())
        if (auto* handler = child->getAccessibilityHandler();
            handler != nullptr && handler->getRole() == juce::AccessibilityRole::menuItem)
            rows.push_back({handler->getTitle().toStdString(), handler->getCurrentState().isChecked(), handler});
    return rows;
}

std::vector<Row> openCategories(hba::kit::Model& model, visage::Frame& anchor) {
    model.openHostPresetMenu(anchor);
    auto rows = openRows();
    std::erase_if(rows, [](const Row& row) { return !row.opensSubmenu(); });
    return rows;
}

// Closes the menu and runs the message thread, where JUCE ends it.
void dismissMenu() {
    juce::PopupMenu::dismissAllActiveMenus();
    hba::host::runMessageThread(0.01);
    REQUIRE(juce::Component::getCurrentlyModalComponent() == nullptr);
}

} // namespace

TEST_CASE("The preset menu lists each category once, and every row loads the preset it names", "[plugin][presets]") {
    const hba::host::DesktopTest desktop;
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    processor->prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(processor->createEditorAndMakeActive());
    auto* host = dynamic_cast<hba::host::KitModelHost*>(editor.get());
    REQUIRE(host != nullptr);
    auto* model = host->kitModel();
    REQUIRE(model != nullptr);

    std::vector<std::pair<std::string, std::vector<int>>> expected;
    const auto bank = model->presets();
    for (std::size_t i = 0; i < bank.size(); ++i) {
        auto at = std::ranges::find(expected, bank[i].category, [](const auto& group) { return group.first; });
        if (at == expected.end())
            at = expected.insert(at, {bank[i].category, {}});
        at->second.push_back(static_cast<int>(i));
    }

    visage::Frame anchor;
    anchor.setBounds(40.0f, 10.0f, 120.0f, 24.0f);
    std::vector<std::string> wanted, listed;
    for (const auto& group : expected)
        wanted.push_back(group.first);
    for (const auto& row : openCategories(*model, anchor))
        listed.push_back(row.title);
    dismissMenu();
    CHECK(listed == wanted);
    REQUIRE(listed.size() == wanted.size());

    // Not the preset the first pick loads, so that every wait below ends on the pick it follows.
    model->loadPreset(static_cast<int>(bank.size()) - 1);
    for (std::size_t c = 0; c < expected.size(); ++c) {
        INFO("the category " << expected[c].first);
        const auto& presets = expected[c].second;
        for (std::size_t r = 0; r < presets.size(); ++r) {
            const auto& name = bank[static_cast<std::size_t>(presets[r])].name;
            INFO("the preset " << name);
            openCategories(*model, anchor)[c].press();
            const auto rows = openRows();
            REQUIRE(rows.size() == presets.size());
            CHECK(rows[r].title == name);
            rows[r].press();
            // The menu hands the pick over on the message thread's next turn.
            CHECK(hba::host::runMessageThreadUntil([&] { return model->selectedPresetIndex() == presets[r]; }));
            CHECK(model->presetName() == name);
        }

        const auto categories = openCategories(*model, anchor);
        for (std::size_t other = 0; other < categories.size(); ++other)
            CHECK(categories[other].marked == (other == c));
        categories[c].press();
        const auto rows = openRows();
        for (std::size_t r = 0; r < rows.size(); ++r)
            CHECK(rows[r].marked == (r + 1 == rows.size()));
        dismissMenu();
    }
}
