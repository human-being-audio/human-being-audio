// SPDX-License-Identifier: GPL-3.0-or-later
// An engine that holds its laws' last answers (hba/dsp/last_value.h) plays the bits of one that works each out
// afresh, wherever its settings go: what a key that leaves out something its law reads would break. No plug-in ships
// it.
#pragma once

#include <hba/core/test/held_laws_player.h>
#include <hba/core/test/sweep.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hba::core::test {

// Both engines go through one history, in which one thing a sound is worked out from moves at a time, and back, from
// settings at rest: a number that moves by itself, or with another, hides one its key leaves out. So `rest` stills what
// moves in the product's defaults, an envelope's amount say, and each round rests on the next option of every choice:
// `rounds` is how many options the longest that chooses a law has. A note starts at each step and rings through the
// next two, so a voice is moved, let go, stolen and used again as it sounds. What the last row left gliding hides the
// next one's number too, so every other round resets the engines before each row and starts every note at once; the
// rest play on, for what answers late.
template <class Table, class FromNormalised>
void checkHoldingChangesNothing(const Table& table, FromNormalised fromNormalised, int rounds,
                                const std::vector<std::pair<std::string_view, float>>& rest,
                                const std::vector<int>& notes) {
    for (const auto& [key, value] : rest) {
        INFO("A row at rest is named by its key: " << key << " is none of the table's.");
        REQUIRE(std::ranges::any_of(table, [&](const auto& row) { return row.key == key; }));
    }
    const auto holding = held_laws::holding();
    const auto afresh = held_laws::afresh();
    std::mt19937 random{0x5EED};
    held_laws::Step step;
    std::vector<int> held;
    int steps = 0, heard = 0;

    const auto check = [&](const std::string& moved) {
        if (step.reset) {
            step.on = notes;
            held.clear();
        } else {
            step.on = {notes[static_cast<std::size_t>(steps) % notes.size()]};
        }
        held.insert(held.end(), step.on.begin(), step.on.end());
        step.off.clear();
        if (held.size() > 3 && !step.reset) {
            step.off.push_back(held.front());
            held.erase(held.begin());
        }
        const std::vector<float> expected = afresh->play(step);
        const std::vector<float> played = holding->play(step);
        const auto bits = [](float x) { return std::bit_cast<std::uint32_t>(x); };
        const auto differs = std::ranges::mismatch(expected, played, {}, bits, bits).in1;
        INFO("Step " << steps << " moved " << moved << ", and from sample " << differs - expected.begin()
                     << " the engine plays an answer held from before. Pass what moved to the law that reads it "
                        "(hba/dsp/last_value.h), and ask it before reading its value().");
        REQUIRE(differs == expected.end());
        ++steps;
        heard += std::ranges::any_of(expected, [](float x) { return std::abs(x) > 1.0e-4f; });
    };
    constexpr int kLate = 8; // steps, for a reverb's first echo at 96 kHz
    const auto option = [](const auto& row, float value, int on) {
        const auto options = static_cast<int>(row.choices.size());
        return row.min + static_cast<float>((static_cast<int>(std::lround(value - row.min)) + on) % options);
    };
    // Away from the ends, where a stage may be off.
    const auto elsewhere = [&](const auto& row, float value) {
        return row.choices.size() > 1
                   ? option(row, value, 1)
                   : fromNormalised(row, 0.2f + 0.6f * static_cast<float>(random() % 1024) / 1023.0f);
    };
    const std::vector<std::pair<std::string, std::function<void(held_laws::Step&)>>> moves{
        {"the sample rate", [](held_laws::Step& s) { s.rate = 96000.0; }},
        {"Quality", [](held_laws::Step& s) { s.quality = s.quality == 4 ? 1 : 4; }},
        {"the velocity", [](held_laws::Step& s) { s.velocity = 0.4f; }},
        {"the tuning's A4", [](held_laws::Step& s) { s.a4 = 432.0; }},
        {"the tuning's scale", [](held_laws::Step& s) { s.stretch = 1.02; }},
        {"a matrix route", [](held_laws::Step& s) { s.route = true; }},
        {"nothing, after a reset", [](held_laws::Step& s) { s.reset = true; }},
        {"every parameter, as a preset does",
         [&](held_laws::Step& s) {
             for (std::size_t i = 0; i < s.params.size(); ++i)
                 s.params[i] = elsewhere(table[i], s.params[i]);
         }},
    };

    for (int round = 0; round < std::min(rounds, sweepLimit(2)); ++round) {
        step.params.clear();
        step.quality = 1 << (round % 3);
        for (const auto& row : table) {
            const auto still =
                std::ranges::find(rest, std::string_view{row.key}, &std::pair<std::string_view, float>::first);
            step.params.push_back(still != rest.end()      ? still->second
                                  : row.choices.size() > 1 ? option(row, row.def, round)
                                                           : row.def);
        }
        check("every choice to its next option");
        for (std::size_t i = 0; i < step.params.size(); ++i) {
            if (round % 2 == 0) {
                step.reset = true;
                check("nothing, after a reset");
                step.reset = false;
            }
            const float before = std::exchange(step.params[i], elsewhere(table[i], step.params[i]));
            check(std::string{table[i].name});
            step.params[i] = before;
            check(std::string{table[i].name} + " back");
        }
        for (const auto& [name, move] : moves) {
            const auto before = step;
            move(step);
            for (int again = 0; again < kLate; ++again)
                check(name);
            step = before;
            for (int again = 0; again < kLate; ++again)
                check(name + ", back");
        }
    }
    CHECK(heard > steps * 3 / 4);
}

} // namespace hba::core::test
