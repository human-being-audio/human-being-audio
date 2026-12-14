// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <hba/dsp/nonblocking.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace hba::core::drums {
// Order and names are Cutline's host parameter and preset contract.
inline constexpr int padCount = 8;
enum class Kit : std::uint8_t {
    liveRack = 0,
    strikeBody = 1,
    chromatic = 2,
    addictiveDrums = 3,
    toontrack = 4,
    bfd3 = 5,
    ggd = 6,
    ssd5 = 7,
    kontakt = 8,
    xlnXo = 9,
};
struct Layout {
    std::string_view title;
    std::array<std::int8_t, padCount> keys;
    std::array<std::string_view, padCount> roles;
};
inline constexpr Layout layouts[] = {
    {"Live Rack / GM",
     {36, 38, 37, 39, 42, 46, 43, 49},
     {"KICK", "SNARE", "GHOST", "CLAP", "CL HAT", "OP HAT", "PERC A", "PERC B"}},
    {"Strike Body",
     {36, 36, 37, 38, 37, 38, 39, 40},
     {"MAIN K", "MAIN S", "GHOST", "RIM", "GHOST2", "RIM 2", "ROLL A", "ROLL B"}},
    {"Chromatic",
     {36, 37, 38, 39, 40, 41, 42, 43},
     {"PAD 1", "PAD 2", "PAD 3", "PAD 4", "PAD 5", "PAD 6", "PAD 7", "PAD 8"}},
    {"Addictive Drums 2",
     {36, 38, 43, 37, 49, 55, 67, 77},
     {"KICK", "SNARE", "SHALLOW", "RIMSHOT", "HH TIP", "HH OPEN", "TOM", "CRASH"}},
    {"Toontrack (SD3/EZD)",
     {36, 38, 38, 40, 42, 46, 43, 49},
     {"KICK", "SNARE", "GHOST", "RIMSHOT", "HH TIP", "HH OPEN", "FL TOM", "CRASH"}},
    {"BFD3",
     {24, 26, 28, 29, 30, 34, 31, 72},
     {"KICK", "SNARE", "HALF EDGE", "RIMSHOT", "HH TIP", "HH OPEN", "FL TOM", "CRASH"}},
    {"GetGood Drums",
     {24, 26, 26, 30, 43, 46, 35, 52},
     {"KICK", "SNARE", "GHOST", "X-STICK", "HH TIP", "HH OPEN", "FL TOM", "CRASH"}},
    {"Slate SSD5",
     {36, 38, 38, 40, 42, 46, 45, 49},
     {"KICK", "SNARE", "GHOST", "RIMSHOT", "HH CLSD", "HH OPEN", "MID TOM", "CRASH"}},
    {"NI Studio / Abbey",
     {36, 38, 38, 40, 42, 46, 48, 51},
     {"KICK", "SNARE", "GHOST", "RIMSHOT", "HH CLSD", "HH OPEN", "HI TOM", "RIDE"}},
    {"XLN XO",
     {36, 38, 38, 39, 40, 41, 42, 43},
     {"KICK", "SNARE", "GHOST", "CLAP", "CL HAT", "OP HAT", "FLEX 1", "FLEX 2"}},
};
inline constexpr int count = static_cast<int>(std::size(layouts));
inline constexpr auto names = [] {
    std::array<std::string_view, count> result{};
    for (std::size_t i = 0; i < result.size(); ++i)
        result[i] = layouts[i].title;
    return result;
}();

constexpr const Layout& layout(Kit kit) noexcept HBA_NONBLOCKING {
    return layouts[std::min(static_cast<std::size_t>(kit), std::size(layouts) - 1)];
}
constexpr std::size_t padIndex(int lane) noexcept HBA_NONBLOCKING {
    return static_cast<std::size_t>(std::clamp(lane, 0, padCount - 1));
}
constexpr std::string_view kitLaneName(Kit kit, int lane) noexcept { return layout(kit).roles[padIndex(lane)]; }
constexpr std::int8_t effectiveLaneMidiNote(Kit kit, int lane, int own) noexcept HBA_NONBLOCKING {
    return own > 0 && own <= 127 ? static_cast<std::int8_t>(own) : layout(kit).keys[padIndex(lane)];
}

constexpr std::string_view gmName(int key) noexcept {
    constexpr std::array<std::string_view, 47> labels{
        "Acoustic kick",  "Kick",         "Side stick",     "Snare",           "Hand clap",       "Electric snare",
        "Low floor tom",  "Closed hat",   "High floor tom", "Pedal hat",       "Low tom",         "Open hat",
        "Low mid tom",    "High mid tom", "Crash 1",        "High tom",        "Ride 1",          "Chinese cymbal",
        "Ride bell",      "Tambourine",   "Splash",         "Cowbell",         "Crash 2",         "Vibraslap",
        "Ride 2",         "High bongo",   "Low bongo",      "Mute high conga", "Open high conga", "Low conga",
        "High timbale",   "Low timbale",  "High agogo",     "Low agogo",       "Cabasa",          "Maracas",
        "Short whistle",  "Long whistle", "Short guiro",    "Long guiro",      "Claves",          "High wood block",
        "Low wood block", "Mute cuica",   "Open cuica",     "Mute triangle",   "Open triangle"};
    return key >= 35 && key <= 81 ? labels[static_cast<std::size_t>(key - 35)] : std::string_view{};
}

constexpr int padFor(int key) noexcept {
    for (int i = 0; i < padCount; ++i)
        if (layout(Kit::liveRack).keys[padIndex(i)] == key)
            return i;
    return -1;
}

// Only bind additional articulations with documented destinations. A missing assignment must be reviewed.
// https://internal.bfddrums.com/manuals/BFD30/bfd3_key_map_reference.htm
// https://support.xlnaudio.com/hc/en-us/articles/16925247222045
constexpr int destination(Kit kit, int source) noexcept {
    if (kit == Kit::liveRack)
        return source;
    // Cutline's third pad is a ghost. An incoming GM 37 is a side stick.
    if (source == 37 && kit == Kit::bfd3)
        return 25;
    if (source == 37 && kit == Kit::addictiveDrums)
        return 42;
    if (auto pad = padFor(source); pad >= 0)
        return effectiveLaneMidiNote(kit, pad, 0);
    struct Extra {
        int key, bfd, ad;
    };
    constexpr Extra extra[] = {{35, 24, 36}, {40, 26, 40}, {41, 31, 65}, {44, 32, 48}, {45, 33, 67}, {47, 35, 69},
                               {48, 36, 69}, {50, 38, 71}, {51, 60, 60}, {53, 71, 61}, {57, 74, 79}, {59, -1, 84}};
    for (auto hit : extra)
        if (hit.key == source) {
            if (kit == Kit::bfd3)
                return hit.bfd;
            if (kit == Kit::addictiveDrums)
                return hit.ad;
        }
    return -1;
}

// The way in: the GM hit a kit's key plays, or -1 where the kit gives it none. Two vendors' maps are read whole, each
// stroke as the GM hit of its kit piece, with open and closed hats and the ride's bell apart. A rimshot reads as GM 39
// because the way out plays the clap there, and a cymbal the way out never plays reads as Crash 2. The other layouts
// reverse their eight pads, the first pad winning where two share a key.
constexpr int origin(Kit kit, int key) noexcept {
    if (key < 0 || key > 127)
        return -1;
    if (kit == Kit::liveRack)
        return key;
    struct Hit {
        int key, gm;
    };
    // https://support.xlnaudio.com/hc/en-us/articles/16925247222045 links the keymap PDF of 2 June 2021, which the
    // plug-in installs. Its Flexi pieces, Snare Sticks and blank keys have no GM hit.
    constexpr Hit addictiveDrums[] = {
        {36, 36},                                                   // Kick
        {42, 37}, {44, 37},                                         // Snare SideStick, RimClick
        {38, 38}, {43, 38}, {6, 38},                                // Snare Open Hit, Shallow Hit, CCpos
        {5, 38},  {26, 38}, {28, 38}, {29, 38}, {30, 38},           // Snare brushes only: CCpos, Sweep Short, Sweep
        {31, 38}, {32, 38}, {33, 38}, {34, 38}, {35, 38},           // Snare brushes only: Sweep, Mute, Closed Soft Tap
        {37, 39}, {39, 39}, {41, 39},                               // Snare Rimshot, Rimshot (dbl), Shallow Rimshot
        {40, 40},                                                   // Snare Open Hit (dbl)
        {49, 42}, {50, 42}, {51, 42}, {52, 42}, {53, 42},           // HiHat Closed 1 and 2 Tip and Shaft, Closed Bell
        {7, 42},  {8, 42},  {9, 42},                                // HiHat CC Hihat Shaft, Tip, Bell
        {48, 44}, {59, 44},                                         // HiHat Pedal Closed, Pedal Open
        {54, 46}, {55, 46}, {56, 46}, {57, 46}, {58, 46},           // HiHat Open A to D, Open Bell
        {65, 41}, {66, 41}, {67, 43}, {68, 43},                     // Tom 4 and Tom 3 Open Hit, Rimshot
        {69, 47}, {70, 47}, {71, 50}, {72, 50},                     // Tom 2 and Tom 1 Open Hit, Rimshot
        {77, 49}, {78, 49}, {46, 49},                               // Cymbal 1 Hit, Choke, Hit (dbl)
        {79, 57}, {80, 57}, {81, 57}, {82, 57},                     // Cymbal 2 and 3 Hit, Choke
        {89, 57}, {90, 57}, {91, 57}, {92, 57}, {93, 57}, {94, 57}, // Cymbal 4 to 6 Hit, Choke
        {60, 51}, {62, 51}, {63, 51}, {45, 51}, {4, 51},            // Ride 1 Tip, Shaft, Choke, Tip (dbl), CCpos
        {61, 53}, {85, 53},                                         // Ride 1 Bell, Ride 2 Bell
        {84, 59}, {86, 59}, {87, 59}, {3, 59},                      // Ride 2 Tip, Shaft, Choke, CCpos
    };
    // https://internal.bfddrums.com/manuals/BFD30/bfd3_key_map_reference.htm. Perc, Perc 2 and Grooves 1-32 have no
    // GM hit.
    constexpr Hit bfd3[] = {
        {24, 36}, {84, 36},                                         // Kick: Hit, No Snare
        {25, 37}, {88, 37},                                         // Snare: Side Stick, Rim Click
        {26, 38}, {27, 38}, {28, 38}, {86, 38},                     // Snare: Hit, Drag, Half Edge, Flam
        {29, 39},                                                   // Snare: Rim Shot
        {30, 42}, {37, 42}, {42, 42}, {44, 42}, {58, 42},           // Hihat: Closed, 1/4 Tip and Shank, Bell Tip
        {32, 44}, {56, 44},                                         // Hihat: Pedal, Splash
        {34, 46}, {39, 46}, {46, 46}, {49, 46}, {51, 46}, {54, 46}, // Hihat: Open, Half, 3/4 Tip and Shank
        {31, 43}, {61, 43}, {89, 43},                               // Floor Tom: Hit, Rim Shot, Rim Click
        {33, 45}, {63, 45}, {90, 45},                               // Floor Tom 2
        {35, 47}, {66, 47}, {91, 47},                               // Mid Tom
        {36, 48}, {68, 48}, {92, 48},                               // Mid Tom 2
        {38, 50}, {70, 50}, {93, 50}, {40, 50}, {73, 50}, {94, 50}, // High Tom, High Tom 2
        {41, 49}, {52, 49}, {62, 49}, {72, 49}, {75, 49},           // Crash 1: Edge, Bow, Bell, Hit, Choke
        {43, 57}, {53, 57}, {64, 57}, {74, 57}, {78, 57},           // Crash 2
        {45, 57}, {55, 57}, {65, 57}, {76, 57}, {80, 57},           // Cymbal 1: Edge, Bow, Bell, Hit, Choke
        {47, 57}, {57, 57}, {67, 57}, {77, 57}, {82, 57},           // Cymbal 2
        {48, 57}, {59, 57}, {69, 57}, {79, 57}, {85, 57},           // Cymbal 3
        {50, 51}, {60, 51}, {81, 51}, {87, 51},                     // Ride 1: Edge, Bow, Hit, Choke
        {71, 53},                                                   // Ride 1: Bell
    };
    if (kit == Kit::addictiveDrums || kit == Kit::bfd3) {
        for (auto hit : kit == Kit::bfd3 ? std::span<const Hit>(bfd3) : std::span<const Hit>(addictiveDrums))
            if (hit.key == key)
                return hit.gm;
        return -1;
    }
    for (int pad = 0; pad < padCount; ++pad)
        if (effectiveLaneMidiNote(kit, pad, 0) == key)
            return layout(Kit::liveRack).keys[padIndex(pad)];
    return -1;
}

struct Map {
    Kit kit = Kit::liveRack;
    std::array<std::int8_t, 128> custom{};
    constexpr Map() : Map(Kit::liveRack) {}
    constexpr explicit Map(Kit layout) : kit(layout) { custom.fill(-1); }
    constexpr bool operator==(const Map&) const = default;
    constexpr int output(int key) const {
        const int own = custom.at(static_cast<std::size_t>(key));
        return own < 0 ? destination(kit, key) : own;
    }
    // A key that output plays comes back as the GM hit that plays it. Where hits share a key, the earliest pad wins,
    // then the player's own assignment, then the lowest key. Any other key reads as the kit alone reads it.
    constexpr int input(int key) const {
        if (key < 0 || key > 127)
            return -1;
        for (int gm : layout(Kit::liveRack).keys)
            if (output(gm) == key)
                return gm;
        for (std::size_t gm = 0; gm < custom.size(); ++gm)
            if (custom[gm] == key)
                return static_cast<int>(gm);
        for (int gm = 0; gm < 128; ++gm)
            if (output(gm) == key)
                return gm;
        return origin(kit, key);
    }
};
} // namespace hba::core::drums
