// SPDX-License-Identifier: AGPL-3.0-or-later
// The Ligature song: up to four looping sections in a ring, a bridge between each neighbour, and four parts.
#pragma once

#include "lg/perform.h"
#include "lg/routes.h"
#include "lg/theory.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lg {

inline constexpr int kMaxSections = 4;
inline constexpr int kMaxBridges = kMaxSections;
inline constexpr int kMaxSectionBars = 16;
inline constexpr int kMaxBridgeBars = 16;
inline constexpr int kStepsPerBar = 16;

// Parts in MIDI-channel order: chords on channel 1, bass 2, melody 3, arp 4.
enum class Role : std::uint8_t { chords, bass, melody, arp, count };
inline constexpr int kRoleCount = static_cast<int>(Role::count);
constexpr int midiChannel(Role r) noexcept { return static_cast<int>(r) + 1; }
std::string_view roleName(Role r) noexcept;

// Style catalog per role; a part stores its style as an index into this list. The last melody and arp styles are Off.
struct StyleInfo {
    std::string_view name;
    std::string_view category;
    bool usesRate = false;
    std::uint16_t glyphMask = 0; // 16-step 1-bar visual silhouette (bit 0 = step 0)
};

std::span<const StyleInfo> styleCatalog(Role r) noexcept;
std::span<const std::string_view> styleNames(Role r) noexcept;
std::span<const std::string_view> styleCategories(Role r) noexcept;
bool styleIsOff(Role r, int style) noexcept;
bool rateApplies(Role r, int style) noexcept;

struct PartSettings {
    int style = 0;
    float density = 0.6f;
    int reg = 0;             // octave offset -1..1
    float rate = 1.0f;       // 0.5, 1 or 2
    std::uint32_t seedR = 1; // rhythm seed: Twist and Rewrite change it
    std::uint32_t seedP = 1; // pitch seed: Nudge and Rewrite change it
    bool mute = false;
    bool solo = false;
    bool locked = false; // protects this part during Global Mutate; unlocked parts interlock around it
    int midiChannel = 0; // 0 = role default (CH 1..4), or explicit 1..16
    bool operator==(const PartSettings&) const = default;
};

// Groove & Expression cell: Accent (>), Rest/Drop (gate), Fill/Pickup (fill), and 1/32 or 1/64 Rolls (r32/r64).
enum class Stutter : std::uint8_t { none, r32, r64, gate, accent, fill };
std::string_view stutterString(Stutter s) noexcept;
std::string_view grooveLabel(Stutter s) noexcept;
using StutterCells = std::map<int, Stutter>; // step -> cell

struct ItemRef {
    enum class Kind : std::uint8_t { section, bridge };
    Kind kind = Kind::section;
    int index = 0;
    bool isBridge() const noexcept { return kind == Kind::bridge; }
    static ItemRef section(int i) noexcept { return {Kind::section, i}; }
    static ItemRef bridge(int i) noexcept { return {Kind::bridge, i}; }
    auto operator<=>(const ItemRef&) const = default;
};

struct Section {
    std::string name;
    Key key;
    int bars = 4;
    std::vector<Chord> chords; // beats sum to bars * 4
    StutterCells stutter;
    bool deriveFromA = false; // Song DNA: derive Melody contour/rhythm from Section A with Chorus lift
    // Who this section is while the plugin runs, so playback stays on it when another section is added or removed.
    // normalise() gives new sections the next free number; it is not saved and not part of equality.
    std::uint32_t uid = 0;
    bool operator==(const Section& o) const {
        return name == o.name && key == o.key && bars == o.bars && chords == o.chords && stutter == o.stutter &&
               deriveFromA == o.deriveFromA;
    }
};

struct Bridge {
    int from = 0;
    int to = 1;
    int bars = 2;
    RouteId route = RouteId::backdoor;
    StutterCells stutter;
    BridgeChoreo choreo{};
    bool customChoreo = false; // false -> use route's curated default choreography
    int dropBreath = -1;       // -1 = route default, 0 = off, 1 = pre-drop breath (Bass & Chords cut before beat 1)
    std::vector<Chord> customChords; // empty -> route's default chords; non-empty -> user-edited bridge chords
    bool operator==(const Bridge&) const = default;
};

enum class KickMode : std::uint8_t { off, duck, lock };
std::string_view kickModeString(KickMode m) noexcept;

struct Pin {
    ItemRef item;
    Role role = Role::melody;
    float start = 0.0f; // steps
    float dur = 1.0f;
    int pitch = 60;
    bool operator==(const Pin&) const = default;
};

struct BarSeed {
    ItemRef item;
    Role role = Role::melody;
    int bar = 0;
    std::uint32_t seed = 1;
    bool operator==(const BarSeed&) const = default;
};

struct Song {
    std::string name = "Untitled";
    std::string category = "User";
    double bpm = 122.0; // preview tempo; the host's tempo wins while it plays
    bool voiceLead = true;
    bool harmonyLocked = false;
    std::uint32_t harmonySeed = 1;
    std::uint8_t grooveMask = 0x0Fu; // bits 0..3: which roles Groove cells affect (default: all 4)
    float humanize = 0.0f;           // 0..1.0 (deterministic micro-timing + velocity feel)
    float modalBrightness = 0.5f;    // 0..1 (Phrygian dark <-> natural <-> Dorian/Lydian bright)
    float energy = 0.55f;            // 0..1 (Whisper/Shell <-> neutral <-> Anthem/Open)
    bool hocketArp = false;          // Arp yields cleanly during Melody activity and blooms in rests
    bool contraryMotion = false;     // Melody biases toward contrary motion against Bass changes
    KickMode kickMode = KickMode::off;
    std::uint16_t kickMask = 0x1111u; // 16-step kick pattern (bit 0 = step 0, synced from sidechain or preset)
    std::vector<Section> sections;
    std::vector<Bridge> bridges; // bridges[i] joins sections[i] to sections[(i + 1) % n]
    std::array<PartSettings, kRoleCount> parts{};
    std::vector<Pin> pins;
    std::vector<BarSeed> barSeeds;
    // How the notes play live (velocity, length, octave, strum, swing, the Motion modulators and the mod matrix),
    // applied as each note is sent: none of it changes the written notes.
    Play play;
    std::array<std::string, kMacroCount> macroNames{}; // empty: "Macro N"
    std::array<float, kMacroCount> macros{};           // the preset's macro values, 0..1
    bool operator==(const Song&) const = default;

    const PartSettings& part(Role r) const noexcept { return parts[static_cast<std::size_t>(r)]; }
    PartSettings& part(Role r) noexcept { return parts[static_cast<std::size_t>(r)]; }
    int channelFor(Role r) const noexcept {
        const int ch = part(r).midiChannel;
        return ch >= 1 && ch <= 16 ? ch : lg::midiChannel(r);
    }
    bool grooveAffects(Role r) const noexcept { return (grooveMask & (1u << static_cast<unsigned>(r))) != 0u; }
};

BridgeChoreo effectiveBridgeChoreo(const Song& song, int bridge);
bool effectiveDropBreath(const Song& song, int bridge);

// One bridge per neighbour in the ring (none for a single section), keeping each pair's existing settings.
void normaliseBridges(Song& song);
// Makes every section's chords fill exactly its bars, clamps sizes and settings to their ranges.
void normalise(Song& song);

std::vector<ItemRef> stripOrder(const Song& song);   // A, A->B, B, B->A ...
std::string itemKey(const Song& song, ItemRef item); // "A", "AB": stable seeds and labels
std::string sectionLetter(int index);
int itemBars(const Song& song, ItemRef item);
const StutterCells& itemStutter(const Song& song, ItemRef item);
StutterCells& itemStutter(Song& song, ItemRef item);

// A song parameter (every parameter in the table from chordsVelocity on, and the macros) as the song holds it, and
// back: Play values, the parts' style, density, register and rate (as their choices index them), humanize, energy,
// mood (modal brightness), tempo (bpm) and voice leading. Set values are clamped; nothing else is normalised.
float songParam(const Song& song, ParamId id);
void setSongParam(Song& song, ParamId id, float value);

std::string serialiseSong(const Song& song);
std::optional<Song> parseSong(std::string_view json);

Song defaultSong(); // the Neon Pivot demo: F minor garage verse, backdoor bridge, C major chorus

} // namespace lg
