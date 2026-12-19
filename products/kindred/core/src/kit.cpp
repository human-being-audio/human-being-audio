// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "kd/kit.h"

#include <algorithm>
#include <initializer_list>

namespace kd {
Pattern defaultPattern(bool b) {
    Pattern p;
    auto set = [&](std::size_t pad, std::initializer_list<int> steps, std::uint8_t velocity) {
        for (auto t : steps)
            p.steps[pad][static_cast<std::size_t>(t)] = velocity;
    };
    set(0, {0, 6, 10}, 127);
    set(1, {4, 12}, 121);
    set(2, {12}, 76);
    set(3, {0, 4, 8, 12}, 66);
    set(3, {2, 6, 10}, 94);
    set(4, {14}, 89);
    set(5, {15}, 102);
    set(6, {3, 11}, 58);
    set(7, {7}, 50);
    set(8, {9}, 54);
    if (b) {
        set(0, {13}, 104);
        set(1, {15}, 44);
        set(5, {15}, 0);
        set(6, {15}, 66);
        set(8, {14}, 62);
    }
    return p;
}
bool validBeat(const Beat& b) {
    if (!(b.chain >= Chain::a && b.chain <= Chain::aaab))
        return false;
    for (const auto& pattern : b.patterns)
        for (const auto& row : pattern.steps)
            if (std::ranges::any_of(row, [](auto v) { return v > 127; }))
                return false;
    return true;
}
Labels defaultLabels() {
    Labels labels{};
    for (std::size_t i = 0; i < kPads; ++i)
        labels[i] = static_cast<std::uint8_t>(i < kFlex ? i : kOtherDrum);
    return labels;
}
bool validLabels(const Labels& labels) {
    for (std::size_t i = 0; i < kPads; ++i)
        if (i < kFlex ? labels[i] != i : labels[i] >= kLabels)
            return false;
    return true;
}
} // namespace kd
