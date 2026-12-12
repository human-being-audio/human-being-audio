// SPDX-License-Identifier: GPL-3.0-or-later
// The editor and the snapshot harness walk the same factory bank, whether read from resources or files.
// Host program numbers have their own order in programs.txt.
#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hba::core {

enum class PresetOrder { byName, byFile };

struct InitFirst {
    static constexpr std::string_view opening = "Init";
    static constexpr auto order = PresetOrder::byName;
    static auto categoryRank(std::string_view category) { return std::pair{category != "Init", category}; }
};

template <const auto& Categories, PresetOrder Within> struct CategoryOrder {
    static constexpr std::string_view opening = "";
    static constexpr auto order = Within;
    static auto categoryRank(std::string_view category) {
        return std::find(Categories.begin(), Categories.end(), category) - Categories.begin();
    }
};

template <class Traits> constexpr std::string_view firstPreset() {
    if constexpr (requires { requires !Traits::loadsOpening; })
        return {};
    return Traits::opening;
}

template <class Preset> struct FactoryItem {
    std::string file;
    Preset preset;
};

template <class Preset, class Rank>
void orderFactoryPresets(std::vector<FactoryItem<Preset>>& items, Rank rank, bool byFile, std::string_view opening) {
    const auto key = [&](const auto& item) {
        return std::pair{rank(item.preset.category), std::string_view(byFile ? item.file : item.preset.name)};
    };
    std::stable_sort(items.begin(), items.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
    if (opening.empty())
        return;
    const auto first =
        std::find_if(items.begin(), items.end(), [&](const auto& p) { return p.preset.name == opening; });
    if (first != items.end())
        std::rotate(items.begin(), first, std::next(first));
}

template <class Preset> std::vector<Preset> factoryValues(std::vector<FactoryItem<Preset>> items) {
    std::vector<Preset> bank;
    bank.reserve(items.size());
    for (auto& item : items)
        bank.push_back(std::move(item.preset));
    return bank;
}

template <class Order, class Preset>
auto snapshotFiles(const std::filesystem::path& presetPath,
                   std::optional<Preset> (*parse)(std::string_view, std::string*)) {
    std::vector<FactoryItem<Preset>> items;
    const auto dir = presetPath.has_parent_path() ? presetPath.parent_path() : std::filesystem::path{"."};
    if (!std::filesystem::is_directory(dir))
        return items;
    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.path().extension() != ".json" || !entry.is_regular_file())
            continue;
        std::ifstream file(entry.path());
        std::ostringstream text;
        text << file.rdbuf();
        if (auto preset = parse(text.str(), nullptr)) {
            const auto path = presetPath.has_parent_path() ? entry.path() : entry.path().filename();
            items.push_back({path.string(), std::move(*preset)});
        }
    }
    orderFactoryPresets(items, Order::categoryRank, Order::order == PresetOrder::byFile, firstPreset<Order>());
    return items;
}

template <class Order, class Parse> auto snapshotBank(const std::string& presetPath, Parse parse) {
    return factoryValues(snapshotFiles<Order>(presetPath, parse));
}

inline int wrappedStepIndex(int current, int delta, int count) noexcept {
    if (count <= 0)
        return -1;
    if (current < 0)
        return 0;
    const auto step = (static_cast<std::int64_t>(current) + delta) % count;
    return static_cast<int>(step < 0 ? step + count : step);
}

template <class Preset> int stepPresetIndex(const std::vector<Preset>& bank, std::string_view name, int delta) {
    const auto found = std::find_if(bank.begin(), bank.end(), [&](const auto& p) { return p.name == name; });
    const int current = found == bank.end() ? -1 : static_cast<int>(found - bank.begin());
    return wrappedStepIndex(current, delta, static_cast<int>(bank.size()));
}

} // namespace hba::core
