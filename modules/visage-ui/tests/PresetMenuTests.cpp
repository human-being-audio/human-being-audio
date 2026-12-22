// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/ui/preset_menu.h>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

namespace {
struct Preset {
    std::string name;
    std::string category;
};

// Each submenu as "category: rows", a row being the preset's place in the bank, which its item's id is made from.
using Submenus = std::vector<std::string>;

Submenus submenusOf(const std::vector<Preset>& bank) {
    Submenus out;
    hba::ui::forEachPresetGroup(bank, [&](const auto& category, const auto& indices) {
        auto text = category + ":";
        for (const auto i : indices)
            text += " " + std::to_string(i);
        out.push_back(text);
    });
    return out;
}
} // namespace

TEST_CASE("A bank that interleaves its categories gets one submenu for each, in the order it first names them",
          "[preset-menu]") {
    const std::vector<Preset> bank{{"First Response", "Manual"}, {"Cut Breaks", "Breaks"},
                                   {"Phrase Player", "Locked"},  {"Ghost Roll", "Manual"},
                                   {"Drum Exchange", "Breaks"},  {"Answer", "Manual"}};
    CHECK(submenusOf(bank) == Submenus{"Manual: 0 3 5", "Breaks: 1 4", "Locked: 2"});
}

TEST_CASE("A bank sorted by category keeps its submenus and their rows as they stand", "[preset-menu]") {
    const std::vector<Preset> bank{{"Init", "Init"}, {"Warm", "Pads"}, {"Airy", "Pads"}, {"Growl", "Bass"}};
    CHECK(submenusOf(bank) == Submenus{"Init: 0", "Pads: 1 2", "Bass: 3"});
    CHECK(submenusOf({}).empty());
}

TEST_CASE("The player's presets keep their categories, joining the factory's where the names match", "[preset-menu]") {
    const std::vector<Preset> bank{
        {"Factory Reese", "Bass"}, {"Factory Pad", "Pads"}, {"Mine", "User"}, {"My Reese", "Bass"}, {"Take 1", "Live"}};
    CHECK(submenusOf(bank) == Submenus{"Bass: 0 3", "Pads: 1", "User: 2", "Live: 4"});
}
