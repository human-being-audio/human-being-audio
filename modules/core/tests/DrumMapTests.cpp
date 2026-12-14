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

static_assert(origin(Kit::addictiveDrums, 51) == 42 && Map{Kit::addictiveDrums}.input(49) == 42);
static_assert(origin(Kit::bfd3, 37) == 42 && Map{Kit::bfd3}.input(30) == 42 && origin(Kit::bfd3, 96) == -1);
static_assert(origin(Kit::liveRack, 49) == 49 && origin(Kit::toontrack, 44) == -1);

// The GM hit a kit key must come back as: the first pad that plays it, else the lowest GM key the player assigned
// to it, else the lowest GM key that plays it.
static int firstHit(const Map& map, int key) {
    for (int gm : layout(Kit::liveRack).keys)
        if (map.output(gm) == key)
            return gm;
    for (int gm = 0; gm < 128; ++gm)
        if (map.custom[static_cast<std::size_t>(gm)] == key)
            return gm;
    for (int gm = 0; gm < 128; ++gm)
        if (map.output(gm) == key)
            return gm;
    return -1;
}

TEST_CASE("Every key a kit plays comes back as the GM hit that plays it", "[drum-map]") {
    for (int i = 0; i < count; ++i) {
        const Map map{static_cast<Kit>(i)};
        INFO(names[static_cast<std::size_t>(i)]);
        for (int gm = 0; gm < 128; ++gm) {
            const int key = map.output(gm);
            if (key < 0)
                continue;
            INFO("GM " << gm << " plays key " << key);
            CHECK(map.input(key) == firstHit(map, key));
            CHECK(origin(map.kit, key) == firstHit(map, key));
            CHECK(map.output(map.input(key)) == key);
        }
        for (int key = 0; key < 128; ++key) {
            INFO("Key " << key);
            CHECK(map.input(key) == origin(map.kit, key));
            CHECK(origin(map.kit, key) >= -1);
            CHECK(origin(map.kit, key) <= 127);
        }
        CHECK(map.input(-1) == -1);
        CHECK(map.input(128) == -1);
    }
    for (int key = 0; key < 128; ++key)
        CHECK(Map{}.input(key) == key);
}

struct Stroke {
    int key, gm;
    const char* name;
};

TEST_CASE("Addictive Drums 2 strokes read as the GM hits of their kit pieces", "[drum-map]") {
    // Addictive Drums 2 Keymap, XLN Audio, 2 June 2021.
    constexpr Stroke strokes[] = {
        {36, 36, "Kick"},
        {38, 38, "Snare Open Hit"},
        {40, 40, "Snare Open Hit (dbl)"},
        {43, 38, "Snare Shallow Hit"},
        {6, 38, "Snare CCpos (Open<>Shallow)"},
        {30, 38, "Snare (brushes only) Sweep: Fast Bright Accent"},
        {35, 38, "Snare (brushes only) Closed Soft Tap"},
        {37, 39, "Snare Rimshot"},
        {39, 39, "Snare Rimshot (dbl)"},
        {41, 39, "Snare Shallow Rimshot"},
        {42, 37, "Snare SideStick"},
        {44, 37, "Snare RimClick"},
        {48, 44, "HiHat Pedal Closed"},
        {59, 44, "HiHat Pedal Open"},
        {49, 42, "HiHat Closed 1 Tip"},
        {50, 42, "HiHat Closed 1 Shaft"},
        {51, 42, "HiHat Closed 2 Tip"},
        {52, 42, "HiHat Closed 2 Shaft"},
        {53, 42, "HiHat Closed Bell"},
        {8, 42, "HiHat CC Hihat Tip"},
        {54, 46, "HiHat Open A"},
        {57, 46, "HiHat Open D"},
        {58, 46, "HiHat Open Bell"},
        {65, 41, "Tom 4 Open Hit"},
        {66, 41, "Tom 4 Rimshot"},
        {67, 43, "Tom 3 Open Hit"},
        {69, 47, "Tom 2 Open Hit"},
        {71, 50, "Tom 1 Open Hit"},
        {72, 50, "Tom 1 Rimshot"},
        {60, 51, "Ride 1 Tip"},
        {62, 51, "Ride 1 Shaft"},
        {45, 51, "Ride 1 Tip (dbl)"},
        {61, 53, "Ride 1 Bell"},
        {84, 59, "Ride 2 Tip"},
        {86, 59, "Ride 2 Shaft"},
        {85, 53, "Ride 2 Bell"},
        {77, 49, "Cymbal 1 Hit"},
        {78, 49, "Cymbal 1 Choke"},
        {46, 49, "Cymbal 1 Hit (dbl)"},
        {79, 57, "Cymbal 2 Hit"},
        {81, 57, "Cymbal 3 Hit"},
        {94, 57, "Cymbal 6 Choke"},
        {47, -1, "Flexi 1 Hit A"},
        {76, -1, "Flexi 1 Hit D"},
        {75, -1, "Snare Sticks"},
        {96, -1, "Flexi 2 Hit A"},
        {103, -1, "Flexi 3 Hit D"},
    };
    for (auto stroke : strokes) {
        INFO(stroke.name);
        CHECK(origin(Kit::addictiveDrums, stroke.key) == stroke.gm);
    }
    // The keys the keymap names, less the Flexi pieces and Snare Sticks; every other key is blank there.
    auto named = [](int key) {
        return (key >= 3 && key <= 9) || key == 26 || (key >= 28 && key <= 46) || (key >= 48 && key <= 63) ||
               (key >= 65 && key <= 72) || (key >= 77 && key <= 82) || (key >= 84 && key <= 87) ||
               (key >= 89 && key <= 94);
    };
    for (int key = 0; key < 128; ++key) {
        INFO("Key " << key);
        CHECK((origin(Kit::addictiveDrums, key) >= 0) == named(key));
    }
}

TEST_CASE("BFD3 articulations read as the GM hits of their kit pieces", "[drum-map]") {
    // BFD3 Key Map Reference, the default key map.
    constexpr Stroke strokes[] = {
        {24, 36, "Kick: Hit"},
        {84, 36, "Kick: No Snare"},
        {25, 37, "Snare: Side Stick"},
        {88, 37, "Snare: Rim Click"},
        {26, 38, "Snare: Hit"},
        {27, 38, "Snare: Drag"},
        {28, 38, "Snare: Half Edge"},
        {86, 38, "Snare: Flam"},
        {29, 39, "Snare: Rim Shot"},
        {30, 42, "Hihat: Closed Tip"},
        {37, 42, "Hihat: Closed Shank"},
        {42, 42, "Hihat: 1/4 Tip"},
        {44, 42, "Hihat: 1/4 Shank"},
        {58, 42, "Hihat: Bell Tip"},
        {32, 44, "Hihat: Pedal"},
        {56, 44, "Hihat: Splash"},
        {34, 46, "Hihat: Open Tip"},
        {39, 46, "Hihat: Open Shank"},
        {46, 46, "Hihat: Half Tip"},
        {54, 46, "Hihat: 3/4 Shank"},
        {31, 43, "Floor Tom: Hit"},
        {61, 43, "Floor Tom: Rim Shot"},
        {89, 43, "Floor Tom: Rim Click"},
        {33, 45, "Floor Tom 2: Hit"},
        {35, 47, "Mid Tom: Hit"},
        {36, 48, "Mid Tom 2: Hit"},
        {38, 50, "High Tom: Hit"},
        {40, 50, "High Tom 2: Hit"},
        {94, 50, "High Tom 2: Rim Click"},
        {41, 49, "Crash 1: Edge"},
        {72, 49, "Crash 1: Hit"},
        {75, 49, "Crash 1: Choke"},
        {74, 57, "Crash 2: Hit"},
        {64, 57, "Crash 2: Bell"},
        {45, 57, "Cymbal 1: Edge"},
        {77, 57, "Cymbal 2: Hit"},
        {85, 57, "Cymbal 3: Choke"},
        {60, 51, "Ride 1: Bow"},
        {50, 51, "Ride 1: Edge"},
        {81, 51, "Ride 1: Hit"},
        {87, 51, "Ride 1: Choke"},
        {71, 53, "Ride 1: Bell"},
        {83, -1, "Perc: Hit"},
        {95, -1, "Perc 2: Hit"},
        {96, -1, "Grooves 1"},
        {127, -1, "Grooves 32"},
    };
    for (auto stroke : strokes) {
        INFO(stroke.name);
        CHECK(origin(Kit::bfd3, stroke.key) == stroke.gm);
    }
    for (int key = 0; key < 128; ++key) {
        INFO("Key " << key);
        CHECK((origin(Kit::bfd3, key) >= 0) == (key >= 24 && key <= 94 && key != 83));
    }
}

TEST_CASE("A part's own assignments come back as the GM hits they were made from", "[drum-map]") {
    Map map{Kit::addictiveDrums};
    map.custom[42] = 51;
    map.custom[36] = 24;
    map.custom[81] = 75;
    map.custom[40] = 38;
    CHECK(map.input(51) == 42);
    CHECK(map.input(49) == 42);
    CHECK(map.input(75) == 81);
    CHECK(map.input(24) == 36);
    CHECK(map.input(36) == 35);
    CHECK(map.input(38) == 38);
    for (int gm = 0; gm < 128; ++gm) {
        const int key = map.output(gm);
        if (key < 0)
            continue;
        INFO("GM " << gm << " plays key " << key);
        CHECK(map.input(key) == firstHit(map, key));
        CHECK(map.output(map.input(key)) == key);
    }
    Map gm;
    gm.custom[81] = 36;
    gm.custom[44] = 30;
    CHECK(gm.input(36) == 36);
    CHECK(gm.input(30) == 44);
    CHECK(gm.input(44) == 44);
    CHECK(gm.input(81) == 81);
}
