// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <kd/patterns.h>
#include <catch2/catch_test_macros.hpp>
#include <cctype>
#include <set>
#include <string>

TEST_CASE("Every factory groove has sixteen valid steps per pad, a playable tempo and a plain name") {
    std::set<std::string_view> names;
    for (const auto& g : kd::kGrooves) {
        CAPTURE(std::string(g.name));
        CHECK(names.insert(g.name).second);
        for (const char c : g.name)
            CHECK((std::isalpha(static_cast<unsigned char>(c)) || c == ' ' || c == '-'));
        CHECK(g.tempo >= 40);
        CHECK(g.tempo <= 240);
        CHECK(g.swing >= 0);
        CHECK(g.swing <= 1);
        CHECK(g.chain <= 3);
        std::size_t hits = 0;
        for (const auto* rows : {&g.a, &g.b}) {
            for (const auto row : *rows) {
                CAPTURE(std::string(row));
                CHECK(kd::validRow(row));
            }
            const auto steps = kd::grooveSteps(*rows);
            for (const auto& row : steps)
                for (const auto v : row)
                    hits += v > 0;
        }
        CHECK(hits > 0);
        // The kick opens every groove's A variation.
        CHECK(kd::grooveSteps(g.a)[0][0] > 0);
    }
    CHECK(kd::kGrooves.size() == 10);
}

TEST_CASE("A groove step's digit maps evenly from velocity 15 to 127") {
    CHECK(kd::stepVelocity('.') == 0);
    CHECK(kd::stepVelocity('1') == 15);
    CHECK(kd::stepVelocity('5') == 71);
    CHECK(kd::stepVelocity('9') == 127);
    CHECK(kd::stepVelocity('x') == 0);
    CHECK_FALSE(kd::validRow("9..."));
    CHECK_FALSE(kd::validRow("9..............x"));
}
