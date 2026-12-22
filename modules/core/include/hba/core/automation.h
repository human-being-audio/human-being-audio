// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <initializer_list>
#include <string_view>

namespace hba::core {

// A control can live outside the suggested controller banks and still record directly.
// Only settings with a non-musical or non-realtime effect belong in the exclusion list.
template <class Table> consteval Table hostTable(Table table, std::initializer_list<std::string_view> settings = {}) {
    for (auto key : settings) {
        bool found = false;
        for (auto& row : table) {
            if (row.key != key)
                continue;
            if (found || !row.automatable)
                throw "duplicate automation exclusion";
            row.automatable = false;
            found = true;
        }
        if (!found)
            throw "automation exclusion does not name a parameter";
    }
    return table;
}

template <class Table> consteval int automationCount(const Table& table) {
    int count = 0;
    for (const auto& row : table)
        count += row.automatable ? 1 : 0;
    return count;
}

} // namespace hba::core
