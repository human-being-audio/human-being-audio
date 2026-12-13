// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <hba/dsp/nonblocking.h>
#include <algorithm>
#include <array>
#include <cstdint>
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
};
} // namespace hba::core::drums
