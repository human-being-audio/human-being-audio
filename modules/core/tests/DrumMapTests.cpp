// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/drum_map.h>
#include <catch2/catch_test_macros.hpp>

using namespace hba::core::drums;

TEST_CASE("Each named kit sends the eight GM layout keys to its pad notes", "[drum-map]") {
    CHECK(names.size() == 10);
    for (int i = 0; i < count; ++i) {
        Map map{static_cast<Kit>(i)};
        CHECK_FALSE(names[static_cast<std::size_t>(i)].empty());
        for (int pad = 0; pad < padCount; ++pad) {
            auto key = effectiveLaneMidiNote(map.kit, pad, 0);
            CHECK(key >= 1);
            auto source = layout(Kit::liveRack).keys[padIndex(pad)];
            if (source == 37 && map.kit == Kit::bfd3)
                CHECK(map.output(source) == 25);
            else if (source == 37 && map.kit == Kit::addictiveDrums)
                CHECK(map.output(source) == 42);
            else
                CHECK(map.output(source) == key);
            CHECK_FALSE(kitLaneName(map.kit, pad).empty());
            CHECK(effectiveLaneMidiNote(map.kit, pad, 51) == 51);
        }
    }
    for (int i = 0; i < 128; ++i)
        CHECK(Map{}.output(i) == i);
    for (int i = 35; i <= 81; ++i)
        CHECK_FALSE(gmName(i).empty());
}
TEST_CASE("Extended hits need a defined destination or an explicit assignment", "[drum-map]") {
    Map m{Kit::bfd3};
    CHECK(m.output(44) == 32);
    CHECK(m.output(51) == 60);
    CHECK(m.output(53) == 71);
    CHECK(m.output(57) == 74);
    CHECK(m.output(81) == -1);
    m.custom[81] = 0;
    CHECK(m.output(81) == 0);
    m = Map{Kit::addictiveDrums};
    CHECK(m.output(36) == 36);
    CHECK(m.output(42) == 49);
    CHECK(m.output(44) == 48);
    CHECK(m.output(46) == 55);
    CHECK(m.output(51) == 60);
    CHECK(m.output(53) == 61);
    CHECK(m.output(57) == 79);
    CHECK(m.output(81) == -1);
}
