// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/preset_order.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {
struct Preset {
    std::string name;
    std::string category;
};

constexpr std::array<std::string_view, 2> kCategories{"Pads", "Bass"};
using Order = hba::core::CategoryOrder<kCategories, hba::core::PresetOrder::byFile>;
} // namespace

TEST_CASE("A factory bank ranks categories before file names and moves only its opening preset", "[preset-order]") {
    std::vector<hba::core::FactoryItem<Preset>> items{{"01.json", {"A", "Bass"}},
                                                      {"03.json", {"B", "Pads"}},
                                                      {"02.json", {"C", "Pads"}},
                                                      {"00.json", {"D", "Other"}}};
    hba::core::orderFactoryPresets(items, Order::categoryRank, true, {});
    CHECK(items[0].preset.name == "C");
    CHECK(items[1].preset.name == "B");
    CHECK(items[2].preset.name == "A");
    CHECK(items[3].preset.name == "D");
    hba::core::orderFactoryPresets(items, Order::categoryRank, true, "A");
    const auto bank = hba::core::factoryValues(std::move(items));
    CHECK(bank[0].name == "A");
    CHECK(bank[1].name == "C");
    CHECK(bank[2].name == "B");
    CHECK(bank[3].name == "D");
}

TEST_CASE("Preset stepping wraps both ways and starts at the first row without a selection", "[preset-order]") {
    const std::vector<Preset> bank{{"A", "Pads"}, {"C", "Pads"}, {"B", "Bass"}};
    CHECK(hba::core::stepPresetIndex(bank, "A", -1) == 2);
    CHECK(hba::core::stepPresetIndex(bank, "B", 1) == 0);
    CHECK(hba::core::stepPresetIndex(bank, "C", -8) == 2);
    CHECK(hba::core::stepPresetIndex(bank, "B", std::numeric_limits<int>::max()) == 0);
    CHECK(hba::core::stepPresetIndex(bank, "unsaved", 1) == 0);
    CHECK(hba::core::stepPresetIndex(std::vector<Preset>{}, "missing", 1) == -1);
}
