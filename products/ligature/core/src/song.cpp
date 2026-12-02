// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/song.h"

#include <hba/core/preset_json.h>
#include <hba/dsp/lane_math.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>

namespace lg {

namespace {

using json = nlohmann::json;

constexpr std::uint16_t maskOf(std::initializer_list<int> steps) noexcept {
    std::uint16_t m = 0;
    for (int s : steps)
        if (s >= 0 && s < 16)
            m = static_cast<std::uint16_t>(m | (1u << static_cast<unsigned>(s)));
    return m;
}

// clang-format off
constexpr std::array<StyleInfo, 12> kChordCatalog{{
    {"Hold",       "Sustain", false, maskOf({0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15})},
    {"Stabs",      "Groove",  true,  maskOf({2, 6, 10, 14})},
    {"2-Step",     "Groove",  true,  maskOf({0, 3, 6, 10, 13})},
    {"Push",       "Sustain", false, maskOf({0, 10, 14})},
    {"Pulse",      "Groove",  true,  maskOf({0, 2, 4, 6, 8, 10, 12, 14})},
    {"Swell",      "Sustain", false, maskOf({0, 1, 2, 8, 9})},
    {"House",      "Groove",  true,  maskOf({0, 3, 6, 11, 14})},
    {"Neo-Soul",   "Groove",  true,  maskOf({0, 7, 10, 14})},
    {"Funk",       "Groove",  true,  maskOf({0, 2, 7, 10, 12, 15})},
    {"Broken",     "Motion",  true,  maskOf({0, 4, 6, 8, 12, 14})},
    {"Strum",      "Motion",  true,  maskOf({0, 1, 6, 7, 10, 11})},
    {"Arp Comp",   "Motion",  true,  maskOf({0, 2, 4, 6, 8, 10, 12, 14})},
}};

constexpr std::array<StyleInfo, 12> kBassCatalog{{
    {"Anchor",     "Foundation", false, maskOf({0, 1, 2, 3, 12})},
    {"Garage",     "Groove",     true,  maskOf({0, 3, 6, 10, 14})},
    {"Offbeat",    "Groove",     true,  maskOf({2, 6, 10, 14})},
    {"Rolling",    "Groove",     true,  maskOf({0, 2, 3, 6, 8, 10, 11, 14})},
    {"Sub Pulse",  "Foundation", true,  maskOf({0, 4, 8, 12})},
    {"Halftime",   "Foundation", false, maskOf({0, 1, 10, 14})},
    {"Pedal",      "Foundation", true,  maskOf({0, 2, 4, 6, 8, 10, 12, 14})},
    {"Octave",     "Groove",     true,  maskOf({0, 2, 4, 6, 8, 10, 12, 14})},
    {"Funk",       "Groove",     true,  maskOf({0, 3, 7, 10, 12, 15})},
    {"Acid",       "Groove",     true,  maskOf({0, 1, 3, 6, 8, 9, 11, 14})},
    {"Walking",    "Melodic",    true,  maskOf({0, 4, 8, 12})},
    {"Bounce",     "Melodic",    true,  maskOf({0, 3, 6, 8, 11, 14})},
}};

constexpr std::array<StyleInfo, 11> kMelodyCatalog{{
    {"Motif",      "Lead",     false, maskOf({0, 3, 6, 8, 12})},
    {"Hook",       "Lead",     false, maskOf({0, 3, 6})},
    {"Answer",     "Lead",     false, maskOf({0, 2, 6, 10, 12})},
    {"Lyrical",    "Lead",     false, maskOf({0, 4, 10, 12})},
    {"Top-Line",   "Lead",     false, maskOf({0, 6, 8, 14})},
    {"Pentatonic", "Riff",     false, maskOf({0, 2, 5, 8, 10, 14})},
    {"Syncopated", "Riff",     false, maskOf({2, 5, 7, 11, 14})},
    {"Ostinato",   "Riff",     false, maskOf({0, 3, 6, 9, 12})},
    {"Cascade",    "Textural", false, maskOf({0, 2, 4, 6, 8, 10})},
    {"Echo",       "Textural", false, maskOf({0, 2, 4, 8, 10})},
    {"Off",        "Off",      false, 0},
}};

constexpr std::array<StyleInfo, 11> kArpCatalog{{
    {"Up 16ths",   "Classic",  true,  maskOf({0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15})},
    {"Pluck 8ths", "Classic",  true,  maskOf({0, 2, 4, 6, 8, 10, 12, 14})},
    {"Counter",    "Harmonic", false, maskOf({0, 8})},
    {"Pendulum",   "Classic",  true,  maskOf({0, 2, 4, 6, 8, 10, 12, 14})},
    {"Cascade",    "Classic",  true,  maskOf({0, 1, 2, 3, 8, 9, 10, 11})},
    {"Euclidean",  "Rhythmic", true,  maskOf({0, 3, 6, 10, 13})},
    {"Poly 3:4",   "Rhythmic", true,  maskOf({0, 3, 6, 9, 12, 15})},
    {"Gate",       "Rhythmic", true,  maskOf({0, 2, 3, 6, 8, 10, 11, 14})},
    {"Alberti",    "Harmonic", true,  maskOf({0, 2, 4, 6, 8, 10, 12, 14})},
    {"Harp",       "Harmonic", true,  maskOf({0, 1, 2, 3, 4, 8, 12})},
    {"Off",        "Off",      false, 0},
}};

constexpr std::array<std::string_view, 12> kChordStyles{
    "Hold", "Stabs", "2-Step", "Push", "Pulse", "Swell", "House", "Neo-Soul", "Funk", "Broken", "Strum", "Arp Comp"};
constexpr std::array<std::string_view, 12> kBassStyles{
    "Anchor", "Garage", "Offbeat", "Rolling", "Sub Pulse", "Halftime", "Pedal", "Octave", "Funk", "Acid", "Walking", "Bounce"};
constexpr std::array<std::string_view, 11> kMelodyStyles{
    "Motif", "Hook", "Answer", "Lyrical", "Top-Line", "Pentatonic", "Syncopated", "Ostinato", "Cascade", "Echo", "Off"};
constexpr std::array<std::string_view, 11> kArpStyles{
    "Up 16ths", "Pluck 8ths", "Counter", "Pendulum", "Cascade", "Euclidean", "Poly 3:4", "Gate", "Alberti", "Harp", "Off"};

constexpr std::array<std::string_view, 3> kChordCategories{"Sustain", "Groove", "Motion"};
constexpr std::array<std::string_view, 3> kBassCategories{"Foundation", "Groove", "Melodic"};
constexpr std::array<std::string_view, 3> kMelodyCategories{"Lead", "Riff", "Textural"};
constexpr std::array<std::string_view, 3> kArpCategories{"Classic", "Rhythmic", "Harmonic"};

constexpr std::array<std::string_view, kRoleCount> kRoleNames{"Chords", "Bass", "Melody", "Arp"};
constexpr std::array<std::string_view, 6> kStutterNames{"none", "r32", "r64", "gate", "accent", "fill"};
constexpr std::array<std::string_view, 6> kGrooveLabels{"Off", "Roll 1/32", "Roll 1/64", "Rest", "Accent", "Fill"};
constexpr std::array<std::string_view, 6> kVoicingNames{"close", "drop2", "spread", "shell", "quartal", "open"};
constexpr std::array<std::string_view, 7> kFamilyNames{"maj", "min", "dom", "sus", "hdim", "dim", "aug"};
constexpr std::array<std::string_view, 3> kKickModeNames{"off", "duck", "lock"};
// clang-format on

int parsePc(const json& j, int fallback) {
    if (j.is_number_integer())
        return mod12(j.get<int>());
    if (!j.is_string())
        return fallback;
    const auto s = j.get<std::string>();
    if (s.empty())
        return fallback;
    static constexpr std::array<int, 7> kLetters{9, 11, 0, 2, 4, 5, 7}; // A..G
    const char letter = static_cast<char>(s[0] & ~0x20);
    if (letter < 'A' || letter > 'G')
        return fallback;
    int pc = kLetters[static_cast<std::size_t>(letter - 'A')];
    for (std::size_t i = 1; i < s.size(); ++i) {
        if (s[i] == 'b')
            --pc;
        else if (s[i] == '#')
            ++pc;
    }
    return mod12(pc);
}

template <std::size_t N> int indexIn(const std::array<std::string_view, N>& names, std::string_view s, int fallback) {
    for (std::size_t i = 0; i < N; ++i)
        if (names[i] == s)
            return static_cast<int>(i);
    return fallback;
}

json stutterJson(const StutterCells& cells) {
    json out = json::object();
    for (const auto& [step, cell] : cells)
        if (cell != Stutter::none)
            out[std::to_string(step)] = std::string(stutterString(cell));
    return out;
}

StutterCells parseStutter(const json& j) {
    StutterCells cells;
    if (!j.is_object())
        return cells;
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (!it.value().is_string())
            continue;
        const int cell = indexIn(kStutterNames, it.value().get<std::string>(), 0);
        if (cell <= 0)
            continue;
        const auto& key = it.key();
        int step = -1;
        const auto [ptr, ec] = std::from_chars(key.data(), key.data() + key.size(), step);
        if (ec == std::errc{} && ptr == key.data() + key.size() && step >= 0)
            cells[step] = static_cast<Stutter>(cell);
    }
    return cells;
}

json keyJson(Key k) { return {{"tonic", pcName(k.tonic)}, {"mode", k.mode == Mode::major ? "major" : "minor"}}; }

Key parseKey(const json& j) {
    Key k;
    if (!j.is_object())
        return k;
    k.tonic = parsePc(j.value("tonic", json("C")), 0);
    k.mode = j.value("mode", std::string("major")) == "minor" ? Mode::minor : Mode::major;
    return k;
}

json chordJson(const Chord& c) {
    json j = {{"root", pcName(c.root)}, {"quality", std::string(qualityInfo(c.quality).id)}, {"beats", c.beats}};
    if (c.bass >= 0 && c.bass != c.root)
        j["bass"] = pcName(c.bass);
    if (c.style != VoicingStyle::close)
        j["voicing"] = std::string(kVoicingNames[static_cast<std::size_t>(c.style)]);
    if (c.inversion != 0)
        j["inversion"] = c.inversion;
    if (c.family != qualityInfo(c.quality).family)
        j["family"] = std::string(kFamilyNames[static_cast<std::size_t>(c.family)]);
    if (c.locked)
        j["locked"] = true;
    return j;
}

std::optional<Chord> parseChord(const json& j) {
    if (!j.is_object())
        return std::nullopt;
    const auto q = qualityFromId(j.value("quality", std::string("maj")));
    if (!q)
        return std::nullopt;
    Chord c = makeChord(parsePc(j.value("root", json("C")), 0), *q, j.value("beats", 4.0f),
                        j.contains("bass") ? parsePc(j["bass"], -1) : -1);
    c.style = static_cast<VoicingStyle>(indexIn(kVoicingNames, j.value("voicing", std::string("close")), 0));
    c.inversion = std::clamp(j.value("inversion", 0), -2, 2);
    if (j.contains("family") && j["family"].is_string())
        c.family =
            static_cast<Family>(indexIn(kFamilyNames, j["family"].get<std::string>(), static_cast<int>(c.family)));
    c.locked = j.value("locked", false);
    return c;
}

json itemJson(ItemRef r) { return {{"kind", r.isBridge() ? "bridge" : "section"}, {"index", r.index}}; }

ItemRef parseItem(const json& j) {
    ItemRef r;
    if (j.is_object()) {
        r.kind = j.value("kind", std::string("section")) == "bridge" ? ItemRef::Kind::bridge : ItemRef::Kind::section;
        r.index = j.value("index", 0);
    }
    return r;
}

void fitChordList(std::vector<Chord>& chords, int bars, Key fallbackKey) {
    const float total = static_cast<float>(bars * 4);
    if (chords.empty())
        chords.push_back(
            makeChord(fallbackKey.tonic, fallbackKey.mode == Mode::major ? Quality::maj9 : Quality::m9, total));
    float at = 0.0f;
    std::vector<Chord> out;
    for (auto c : chords) {
        if (at >= total - 1e-4f)
            break;
        const float rawBeats = std::isfinite(c.beats) ? c.beats : 4.0f;
        c.beats = std::max(0.25f, std::round(rawBeats * 4.0f) / 4.0f);
        c.beats = std::min(c.beats, total - at);
        at += c.beats;
        out.push_back(c);
    }
    if (at < total - 1e-4f)
        out.back().beats += total - at;
    chords = std::move(out);
}

void fitChords(Section& s) { fitChordList(s.chords, s.bars, s.key); }

} // namespace

std::string_view roleName(Role r) noexcept { return kRoleNames[static_cast<std::size_t>(r)]; }

std::span<const StyleInfo> styleCatalog(Role r) noexcept {
    switch (r) {
    case Role::chords:
        return kChordCatalog;
    case Role::bass:
        return kBassCatalog;
    case Role::melody:
        return kMelodyCatalog;
    case Role::arp:
        return kArpCatalog;
    default:
        return {};
    }
}

std::span<const std::string_view> styleNames(Role r) noexcept {
    switch (r) {
    case Role::chords:
        return kChordStyles;
    case Role::bass:
        return kBassStyles;
    case Role::melody:
        return kMelodyStyles;
    case Role::arp:
        return kArpStyles;
    default:
        return {};
    }
}

std::span<const std::string_view> styleCategories(Role r) noexcept {
    switch (r) {
    case Role::chords:
        return kChordCategories;
    case Role::bass:
        return kBassCategories;
    case Role::melody:
        return kMelodyCategories;
    case Role::arp:
        return kArpCategories;
    default:
        return {};
    }
}

bool styleIsOff(Role r, int style) noexcept {
    const auto names = styleNames(r);
    return style >= 0 && static_cast<std::size_t>(style) < names.size() &&
           names[static_cast<std::size_t>(style)] == "Off";
}

bool rateApplies(Role r, int style) noexcept {
    const auto cat = styleCatalog(r);
    return style >= 0 && static_cast<std::size_t>(style) < cat.size() && cat[static_cast<std::size_t>(style)].usesRate;
}

std::string_view stutterString(Stutter s) noexcept { return kStutterNames[static_cast<std::size_t>(s)]; }

std::string_view grooveLabel(Stutter s) noexcept { return kGrooveLabels[static_cast<std::size_t>(s)]; }

std::string_view kickModeString(KickMode m) noexcept { return kKickModeNames[static_cast<std::size_t>(m)]; }

BridgeChoreo effectiveBridgeChoreo(const Song& song, int bridge) {
    if (bridge < 0 || bridge >= static_cast<int>(song.bridges.size()))
        return {};
    const auto& b = song.bridges[static_cast<std::size_t>(bridge)];
    if (b.customChoreo)
        return b.choreo;
    const auto& from =
        song.sections[static_cast<std::size_t>(std::clamp(b.from, 0, static_cast<int>(song.sections.size()) - 1))];
    const auto& to =
        song.sections[static_cast<std::size_t>(std::clamp(b.to, 0, static_cast<int>(song.sections.size()) - 1))];
    return routeOrFirst(from.key, to.key, b.route).defaultChoreo;
}

bool effectiveDropBreath(const Song& song, int bridge) {
    if (bridge < 0 || bridge >= static_cast<int>(song.bridges.size()))
        return false;
    const auto& b = song.bridges[static_cast<std::size_t>(bridge)];
    if (b.dropBreath >= 0)
        return b.dropBreath > 0;
    const auto& from =
        song.sections[static_cast<std::size_t>(std::clamp(b.from, 0, static_cast<int>(song.sections.size()) - 1))];
    const auto& to =
        song.sections[static_cast<std::size_t>(std::clamp(b.to, 0, static_cast<int>(song.sections.size()) - 1))];
    return routeOrFirst(from.key, to.key, b.route).defaultDropBreath;
}

std::string sectionLetter(int index) { return std::string(1, static_cast<char>('A' + std::clamp(index, 0, 25))); }

void normaliseBridges(Song& song) {
    const int n = static_cast<int>(song.sections.size());
    std::vector<Bridge> out;
    std::vector<int> newIndex(song.bridges.size(), -1); // old bridge index -> its index in the rebuilt ring
    if (n >= 2) {
        for (int i = 0; i < n; ++i) {
            const int to = (i + 1) % n;
            auto it = std::find_if(song.bridges.begin(), song.bridges.end(),
                                   [&](const Bridge& b) { return b.from == i && b.to == to; });
            if (it != song.bridges.end()) {
                newIndex[static_cast<std::size_t>(it - song.bridges.begin())] = i;
                out.push_back(*it);
            } else {
                Bridge b;
                b.from = i;
                b.to = to;
                const bool closing = to == 0;
                const bool sameKey =
                    song.sections[static_cast<std::size_t>(i)].key == song.sections[static_cast<std::size_t>(to)].key;
                b.bars = closing ? 1 : 2;
                b.route = sameKey ? (closing ? RouteId::strip : RouteId::lift)
                                  : (closing ? RouteId::dominant : RouteId::backdoor);
                out.push_back(b);
            }
        }
    }
    song.bridges = std::move(out);
    // A pin belongs to the bridge between two sections, not to a slot in the ring: it moves with its bridge, and goes
    // when its bridge does (adding a section splits the closing bridge).
    std::erase_if(song.pins, [&](const Pin& p) {
        return p.item.isBridge() && (p.item.index < 0 || static_cast<std::size_t>(p.item.index) >= newIndex.size() ||
                                     newIndex[static_cast<std::size_t>(p.item.index)] < 0);
    });
    for (auto& p : song.pins)
        if (p.item.isBridge())
            p.item.index = newIndex[static_cast<std::size_t>(p.item.index)];
    std::erase_if(song.barSeeds, [&](const BarSeed& bs) {
        return bs.item.isBridge() && (bs.item.index < 0 || static_cast<std::size_t>(bs.item.index) >= newIndex.size() ||
                                      newIndex[static_cast<std::size_t>(bs.item.index)] < 0);
    });
    for (auto& bs : song.barSeeds)
        if (bs.item.isBridge())
            bs.item.index = newIndex[static_cast<std::size_t>(bs.item.index)];
}

void normalise(Song& song) {
    if (song.sections.empty()) {
        Section s;
        s.name = "Loop";
        s.key = {9, Mode::minor};
        song.sections.push_back(s);
    }
    if (song.sections.size() > static_cast<std::size_t>(kMaxSections))
        song.sections.resize(static_cast<std::size_t>(kMaxSections));
    for (std::size_t si = 0; si < song.sections.size(); ++si) {
        auto& s = song.sections[si];
        s.bars = std::clamp(s.bars, 1, kMaxSectionBars);
        s.key.tonic = mod12(s.key.tonic);
        if (si == 0)
            s.deriveFromA = false;
        fitChords(s);
        std::erase_if(s.stutter, [&](const auto& kv) { return kv.first < 0 || kv.first >= s.bars * kStepsPerBar; });
    }
    std::uint32_t nextUid = 1;
    for (const auto& sec : song.sections)
        nextUid = std::max(nextUid, sec.uid + 1);
    for (auto& sec : song.sections)
        if (sec.uid == 0 || std::count_if(song.sections.begin(), song.sections.end(),
                                          [&](const Section& o) { return o.uid == sec.uid; }) > 1)
            sec.uid = nextUid++;
    normaliseBridges(song);
    for (auto& b : song.bridges) {
        b.bars = std::clamp(b.bars, 1, kMaxBridgeBars);
        b.dropBreath = std::clamp(b.dropBreath, -1, 1);
        if (!b.customChords.empty()) {
            const Key toKey =
                song.sections[static_cast<std::size_t>(std::clamp(b.to, 0, static_cast<int>(song.sections.size()) - 1))]
                    .key;
            fitChordList(b.customChords, b.bars, toKey);
        }
        std::erase_if(b.stutter, [&](const auto& kv) { return kv.first < 0 || kv.first >= b.bars * kStepsPerBar; });
    }
    for (int r = 0; r < kRoleCount; ++r) {
        auto& p = song.parts[static_cast<std::size_t>(r)];
        p.style = std::clamp(p.style, 0, static_cast<int>(styleNames(static_cast<Role>(r)).size()) - 1);
        p.density = std::clamp(std::isfinite(p.density) ? p.density : 0.5f, 0.0f, 1.0f);
        p.reg = std::clamp(p.reg, -1, 1);
        const float rate = std::isfinite(p.rate) ? p.rate : 1.0f;
        p.rate = rate < 0.75f ? 0.5f : (rate > 1.5f ? 2.0f : 1.0f);
        p.midiChannel = std::clamp(p.midiChannel, 0, 16);
    }
    song.bpm = std::clamp(std::isfinite(song.bpm) ? song.bpm : 122.0, 40.0, 220.0);
    song.grooveMask &= 0x0Fu;
    song.humanize = std::clamp(std::isfinite(song.humanize) ? song.humanize : 0.0f, 0.0f, 1.0f);
    song.modalBrightness = std::clamp(std::isfinite(song.modalBrightness) ? song.modalBrightness : 0.5f, 0.0f, 1.0f);
    song.energy = std::clamp(std::isfinite(song.energy) ? song.energy : 0.55f, 0.0f, 1.0f);
    const auto validItem = [&](ItemRef r) {
        const auto count = r.isBridge() ? song.bridges.size() : song.sections.size();
        return r.index >= 0 && static_cast<std::size_t>(r.index) < count;
    };
    std::erase_if(song.pins, [&](const Pin& p) {
        return !validItem(p.item) || p.pitch < 0 || p.pitch > 127 || !std::isfinite(p.start) || !std::isfinite(p.dur);
    });
    std::erase_if(song.barSeeds, [&](const BarSeed& bs) {
        return !validItem(bs.item) || bs.bar < 0 || bs.bar >= itemBars(song, bs.item);
    });
    for (int i = static_cast<int>(ParamId::chordsVelocity); i <= static_cast<int>(ParamId::motion2Feel); ++i)
        setPlayValue(song.play, static_cast<ParamId>(i), playValue(song.play, static_cast<ParamId>(i)));
    for (auto& r : song.play.matrix) {
        const int source = static_cast<int>(r.source);
        const int dest = static_cast<int>(r.dest);
        r.amount = std::isfinite(r.amount) ? std::clamp(r.amount, -1.0f, 1.0f) : 0.0f;
        if (source < 0 || source >= kModSourceCount || dest < 0 || dest >= kParamCount || !isDestination(r.dest)) {
            r.source = ModSource::off;
            r.dest = ParamId::chordsVelocity;
        }
    }
    for (auto& m : song.macros)
        m = std::isfinite(m) ? std::clamp(m, 0.0f, 1.0f) : 0.0f;
}

namespace {

// Which of a part's song settings a parameter is, or -1.
int partFieldOf(ParamId id, int& part) {
    for (int p = 0; p < kPartCount; ++p)
        for (const auto f : {PartField::style, PartField::density, PartField::reg, PartField::rate})
            if (partParam(p, f) == id) {
                part = p;
                return static_cast<int>(f);
            }
    return -1;
}

} // namespace

float songParam(const Song& song, ParamId id) {
    if (isPlayParam(id))
        return playValue(song.play, id);
    const int i = static_cast<int>(id);
    if (i >= static_cast<int>(ParamId::macro1) && i < static_cast<int>(ParamId::macro1) + kMacroCount)
        return song.macros[static_cast<std::size_t>(i - static_cast<int>(ParamId::macro1))];
    int part = 0;
    const int field = partFieldOf(id, part);
    if (field >= 0) {
        const auto& p = song.parts[static_cast<std::size_t>(part)];
        switch (static_cast<PartField>(field)) {
        case PartField::style:
            return static_cast<float>(p.style);
        case PartField::density:
            return p.density;
        case PartField::reg:
            return static_cast<float>(registerChoice(p.reg));
        case PartField::rate:
            return static_cast<float>(rateChoice(p.rate));
        default:
            break;
        }
    }
    switch (id) {
    case ParamId::humanize:
        return song.humanize;
    case ParamId::energy:
        return song.energy;
    case ParamId::mood:
        return song.modalBrightness;
    case ParamId::tempo:
        return std::clamp(static_cast<float>(song.bpm), spec(id).min, spec(id).max);
    case ParamId::voiceLead:
        return song.voiceLead ? 1.0f : 0.0f;
    default:
        break;
    }
    return spec(id).def;
}

void setSongParam(Song& song, ParamId id, float value) {
    if (isPlayParam(id)) {
        setPlayValue(song.play, id, value);
        return;
    }
    const auto& s = spec(id);
    const float v = std::isfinite(value) ? std::clamp(value, s.min, s.max) : s.def;
    const int choice = static_cast<int>(std::lround(v));
    const int i = static_cast<int>(id);
    if (i >= static_cast<int>(ParamId::macro1) && i < static_cast<int>(ParamId::macro1) + kMacroCount) {
        song.macros[static_cast<std::size_t>(i - static_cast<int>(ParamId::macro1))] = v;
        return;
    }
    int part = 0;
    const int field = partFieldOf(id, part);
    if (field >= 0) {
        auto& p = song.parts[static_cast<std::size_t>(part)];
        switch (static_cast<PartField>(field)) {
        case PartField::style:
            p.style = choice;
            return;
        case PartField::density:
            p.density = v;
            return;
        case PartField::reg:
            p.reg = choice - 1;
            return;
        case PartField::rate:
            p.rate = rateOfChoice(choice);
            return;
        default:
            return;
        }
    }
    switch (id) {
    case ParamId::humanize:
        song.humanize = v;
        return;
    case ParamId::energy:
        song.energy = v;
        return;
    case ParamId::mood:
        song.modalBrightness = v;
        return;
    case ParamId::tempo:
        song.bpm = static_cast<double>(v);
        return;
    case ParamId::voiceLead:
        song.voiceLead = v >= 0.5f;
        return;
    default:
        return;
    }
}

std::vector<ItemRef> stripOrder(const Song& song) {
    std::vector<ItemRef> out;
    for (int i = 0; i < static_cast<int>(song.sections.size()); ++i) {
        out.push_back(ItemRef::section(i));
        if (i < static_cast<int>(song.bridges.size()))
            out.push_back(ItemRef::bridge(i));
    }
    return out;
}

std::string itemKey(const Song& song, ItemRef item) {
    if (!item.isBridge())
        return sectionLetter(item.index);
    const auto& b = song.bridges[static_cast<std::size_t>(item.index)];
    return sectionLetter(b.from) + sectionLetter(b.to);
}

int itemBars(const Song& song, ItemRef item) {
    return item.isBridge() ? song.bridges[static_cast<std::size_t>(item.index)].bars
                           : song.sections[static_cast<std::size_t>(item.index)].bars;
}

const StutterCells& itemStutter(const Song& song, ItemRef item) {
    return item.isBridge() ? song.bridges[static_cast<std::size_t>(item.index)].stutter
                           : song.sections[static_cast<std::size_t>(item.index)].stutter;
}

StutterCells& itemStutter(Song& song, ItemRef item) {
    return item.isBridge() ? song.bridges[static_cast<std::size_t>(item.index)].stutter
                           : song.sections[static_cast<std::size_t>(item.index)].stutter;
}

namespace {

json playJson(const Play& play) {
    json pj = json::object();
    const auto perPart = [&](const std::array<float, kPartCount>& values) {
        json o = json::object();
        for (int r = 0; r < kPartCount; ++r)
            o[std::string(roleName(static_cast<Role>(r)))] = values[static_cast<std::size_t>(r)];
        return o;
    };
    pj["velocity"] = perPart(play.velocity);
    pj["length"] = perPart(play.length);
    pj["octave"] = perPart(play.octave);
    pj["strum"] = play.strum;
    pj["swing"] = play.swing;
    json motion = json::array();
    for (int m = 0; m < kMotionCount; ++m) {
        const auto& mo = play.motion[static_cast<std::size_t>(m)];
        const auto label = [m](MotionField f, int value) {
            return formatValue(motionParam(m, f), static_cast<float>(value));
        };
        json mj = {{"shape", label(MotionField::shape, mo.shape)},
                   {"mode", label(MotionField::mode, mo.mode)},
                   {"length", label(MotionField::length, mo.length)},
                   {"feel", label(MotionField::feel, mo.feel)},
                   {"speed", mo.speed},
                   {"phase", mo.phase},
                   {"swing", mo.swing},
                   {"depth", mo.depth}};
        if (mo.curve.count > 0)
            mj["curve"] = json(hba::core::writeCurveJson(mo.curve));
        motion.push_back(std::move(mj));
    }
    pj["motion"] = std::move(motion);
    return pj;
}

void readNumber(const json& j, std::string_view key, Play& play, ParamId id) {
    const auto it = j.find(std::string(key));
    if (it != j.end() && it->is_number())
        setPlayValue(play, id, it->get<float>());
}

void readChoice(const json& j, std::string_view key, Play& play, ParamId id) {
    const auto it = j.find(std::string(key));
    if (it == j.end() || !it->is_string())
        return;
    if (const auto v = parseValueText(id, it->get<std::string>()))
        setPlayValue(play, id, *v);
}

void readPlay(const json& pj, Play& play) {
    for (const auto& [name, field] : {std::pair{"velocity", PartField::velocity},
                                      std::pair{"length", PartField::length}, std::pair{"octave", PartField::octave}}) {
        const auto it = pj.find(name);
        if (it == pj.end() || !it->is_object())
            continue;
        for (int r = 0; r < kPartCount; ++r)
            readNumber(*it, roleName(static_cast<Role>(r)), play, partParam(r, field));
    }
    readNumber(pj, "strum", play, ParamId::strum);
    readNumber(pj, "swing", play, ParamId::swing);
    const auto motion = pj.find("motion");
    if (motion == pj.end() || !motion->is_array())
        return;
    for (std::size_t m = 0; m < motion->size() && m < static_cast<std::size_t>(kMotionCount); ++m) {
        const auto& mj = (*motion)[m];
        if (!mj.is_object())
            continue;
        const int k = static_cast<int>(m);
        readChoice(mj, "shape", play, motionParam(k, MotionField::shape));
        readChoice(mj, "mode", play, motionParam(k, MotionField::mode));
        readChoice(mj, "length", play, motionParam(k, MotionField::length));
        readChoice(mj, "feel", play, motionParam(k, MotionField::feel));
        readNumber(mj, "speed", play, motionParam(k, MotionField::speed));
        readNumber(mj, "phase", play, motionParam(k, MotionField::phase));
        readNumber(mj, "swing", play, motionParam(k, MotionField::swing));
        readNumber(mj, "depth", play, motionParam(k, MotionField::depth));
        if (mj.contains("curve"))
            if (const auto curve = hba::core::readCurveJson(hba::core::Json(mj["curve"])))
                play.motion[m].curve = *curve;
    }
}

} // namespace

std::string serialiseSong(const Song& song) {
    json j;
    j["format"] = 2;
    j["name"] = song.name;
    j["category"] = song.category;
    j["bpm"] = song.bpm;
    j["voiceLead"] = song.voiceLead;
    if (song.harmonyLocked)
        j["harmonyLocked"] = true;
    if (song.harmonySeed != 1u)
        j["harmonySeed"] = song.harmonySeed;
    if (song.grooveMask != 0x0Fu)
        j["grooveMask"] = song.grooveMask;
    if (song.humanize > 0.0f)
        j["humanize"] = song.humanize;
    if (std::abs(song.modalBrightness - 0.5f) > 1e-4f)
        j["modalBrightness"] = song.modalBrightness;
    if (std::abs(song.energy - 0.55f) > 1e-4f)
        j["energy"] = song.energy;
    if (song.hocketArp)
        j["hocketArp"] = true;
    if (song.contraryMotion)
        j["contraryMotion"] = true;
    if (song.kickMode != KickMode::off)
        j["kickMode"] = std::string(kickModeString(song.kickMode));
    if (song.kickMask != 0x1111u)
        j["kickMask"] = song.kickMask;
    json sections = json::array();
    for (const auto& s : song.sections) {
        json chords = json::array();
        for (const auto& c : s.chords)
            chords.push_back(chordJson(c));
        json sj = {{"name", s.name},
                   {"key", keyJson(s.key)},
                   {"bars", s.bars},
                   {"chords", chords},
                   {"stutter", stutterJson(s.stutter)}};
        if (s.deriveFromA)
            sj["deriveFromA"] = true;
        sections.push_back(std::move(sj));
    }
    j["sections"] = sections;
    json bridges = json::array();
    for (const auto& b : song.bridges) {
        json bj = {{"from", b.from},
                   {"to", b.to},
                   {"bars", b.bars},
                   {"route", std::string(routeIdString(b.route))},
                   {"stutter", stutterJson(b.stutter)}};
        if (b.customChoreo) {
            json cj = json::object();
            for (int r = 0; r < kRoleCount; ++r) {
                json row = json::array();
                for (int q = 0; q < 4; ++q)
                    row.push_back(std::string(
                        bridgeRoleModeString(b.choreo[static_cast<std::size_t>(r)][static_cast<std::size_t>(q)])));
                cj[std::string(roleName(static_cast<Role>(r)))] = std::move(row);
            }
            bj["choreo"] = std::move(cj);
        }
        if (b.dropBreath >= 0)
            bj["dropBreath"] = b.dropBreath > 0;
        if (!b.customChords.empty()) {
            json cc = json::array();
            for (const auto& c : b.customChords)
                cc.push_back(chordJson(c));
            bj["customChords"] = std::move(cc);
        }
        bridges.push_back(std::move(bj));
    }
    j["bridges"] = bridges;
    json parts = json::object();
    for (int r = 0; r < kRoleCount; ++r) {
        const auto& p = song.parts[static_cast<std::size_t>(r)];
        const auto role = static_cast<Role>(r);
        json pj = {{"style", std::string(styleNames(role)[static_cast<std::size_t>(p.style)])},
                   {"density", p.density},
                   {"register", p.reg},
                   {"rate", p.rate},
                   {"seedR", p.seedR},
                   {"seedP", p.seedP},
                   {"mute", p.mute},
                   {"solo", p.solo}};
        if (p.locked)
            pj["locked"] = true;
        if (p.midiChannel > 0)
            pj["channel"] = p.midiChannel;
        parts[std::string(roleName(role))] = std::move(pj);
    }
    j["parts"] = parts;
    json pins = json::array();
    for (const auto& p : song.pins)
        pins.push_back({{"item", itemJson(p.item)},
                        {"role", std::string(roleName(p.role))},
                        {"start", p.start},
                        {"dur", p.dur},
                        {"pitch", p.pitch}});
    j["pins"] = pins;
    if (!song.barSeeds.empty()) {
        json bs = json::array();
        for (const auto& e : song.barSeeds)
            bs.push_back({{"item", itemJson(e.item)},
                          {"role", std::string(roleName(e.role))},
                          {"bar", e.bar},
                          {"seed", e.seed}});
        j["barSeeds"] = bs;
    }
    j["play"] = playJson(song.play);
    // Each route in its slot, up to the last slot with a source (an empty slot between reads "Off"), so a session
    // keeps the matrix as the player laid it out, a route at zero depth included.
    int lastSlot = -1;
    for (int i = 0; i < kModSlotCount; ++i)
        if (song.play.matrix[static_cast<std::size_t>(i)].source != ModSource::off)
            lastSlot = i;
    if (lastSlot >= 0) {
        json routes = json::array();
        for (int i = 0; i <= lastSlot; ++i) {
            const ModRoute& r = song.play.matrix[static_cast<std::size_t>(i)];
            const bool used = r.source != ModSource::off;
            json entry{{"source", std::string(modSourceInfo(r.source).name)},
                       {"dest", std::string(spec(used ? r.dest : ParamId::chordsVelocity).key)},
                       {"amount", used ? r.amount : 0.0f}};
            if (used && !r.map.empty())
                entry["map"] = json(hba::core::writeMapJson(r.map));
            routes.push_back(std::move(entry));
        }
        j["modMatrix"] = std::move(routes);
    }
    if (std::any_of(song.macroNames.begin(), song.macroNames.end(), [](const std::string& n) { return !n.empty(); }))
        j["macroNames"] = song.macroNames;
    for (int k = 0; k < kMacroCount; ++k)
        if (song.macros[static_cast<std::size_t>(k)] != 0.0f)
            j[std::string(spec(macroParam(k)).key)] = song.macros[static_cast<std::size_t>(k)];
    return j.dump(2);
}

namespace {
std::optional<Song> parseSongJson(std::string_view text);
} // namespace

// A field of the wrong type (a hand-edited preset, say) makes nlohmann throw: that song does not load, the host lives.
std::optional<Song> parseSong(std::string_view text) {
    try {
        return parseSongJson(text);
    } catch (const json::exception&) {
        return std::nullopt;
    }
}

namespace {
std::optional<Song> parseSongJson(std::string_view text) {
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object() || !j.contains("sections") || !j["sections"].is_array())
        return std::nullopt;
    Song song;
    song.name = j.value("name", std::string("Untitled"));
    song.category = j.value("category", std::string("User"));
    song.bpm = j.value("bpm", 122.0);
    song.voiceLead = j.value("voiceLead", true);
    song.harmonyLocked = j.value("harmonyLocked", false);
    song.harmonySeed = j.value("harmonySeed", 1u);
    song.grooveMask = static_cast<std::uint8_t>(j.value("grooveMask", 15));
    // Songs from before swing played live wrote it into the notes: 0..0.65 of a sixteenth's delay.
    if (j.contains("swing") && j["swing"].is_number())
        song.play.swing = 0.5f + 0.25f * std::clamp(j["swing"].get<float>(), 0.0f, 0.65f);
    song.humanize = j.value("humanize", 0.0f);
    song.modalBrightness = j.value("modalBrightness", 0.5f);
    song.energy = j.value("energy", 0.55f);
    song.hocketArp = j.value("hocketArp", false);
    song.contraryMotion = j.value("contraryMotion", false);
    song.kickMode = static_cast<KickMode>(indexIn(kKickModeNames, j.value("kickMode", std::string("off")), 0));
    song.kickMask = static_cast<std::uint16_t>(j.value("kickMask", 0x1111));
    for (const auto& sj : j["sections"]) {
        if (!sj.is_object())
            continue;
        Section s;
        s.name = sj.value("name", std::string("Section"));
        s.key = parseKey(sj.value("key", json::object()));
        s.bars = sj.value("bars", 4);
        s.deriveFromA = sj.value("deriveFromA", false);
        if (sj.contains("chords") && sj["chords"].is_array())
            for (const auto& cj : sj["chords"])
                if (auto c = parseChord(cj))
                    s.chords.push_back(*c);
        s.stutter = parseStutter(sj.value("stutter", json::object()));
        song.sections.push_back(std::move(s));
    }
    if (j.contains("bridges") && j["bridges"].is_array())
        for (const auto& bj : j["bridges"]) {
            if (!bj.is_object())
                continue;
            Bridge b;
            b.from = bj.value("from", 0);
            b.to = bj.value("to", 1);
            b.bars = bj.value("bars", 2);
            b.route = routeFromString(bj.value("route", std::string("backdoor"))).value_or(RouteId::backdoor);
            b.stutter = parseStutter(bj.value("stutter", json::object()));
            if (bj.contains("choreo") && bj["choreo"].is_object()) {
                b.customChoreo = true;
                for (int r = 0; r < kRoleCount; ++r) {
                    const auto rName = std::string(roleName(static_cast<Role>(r)));
                    if (bj["choreo"].contains(rName) && bj["choreo"][rName].is_array()) {
                        const auto& arr = bj["choreo"][rName];
                        for (std::size_t q = 0; q < 4 && q < arr.size(); ++q)
                            if (arr[q].is_string())
                                b.choreo[static_cast<std::size_t>(r)][q] =
                                    bridgeRoleModeFromString(arr[q].get<std::string>()).value_or(BridgeRoleMode::play);
                    }
                }
            }
            if (bj.contains("dropBreath") && bj["dropBreath"].is_boolean())
                b.dropBreath = bj["dropBreath"].get<bool>() ? 1 : 0;
            if (bj.contains("customChords") && bj["customChords"].is_array())
                for (const auto& cj : bj["customChords"])
                    if (auto c = parseChord(cj))
                        b.customChords.push_back(*c);
            song.bridges.push_back(std::move(b));
        }
    if (j.contains("parts") && j["parts"].is_object())
        for (int r = 0; r < kRoleCount; ++r) {
            const auto role = static_cast<Role>(r);
            const auto name = std::string(roleName(role));
            if (!j["parts"].contains(name))
                continue;
            const auto& pj = j["parts"][name];
            auto& p = song.parts[static_cast<std::size_t>(r)];
            const auto names = styleNames(role);
            const auto style = pj.value("style", std::string(names[0]));
            p.style = 0;
            for (std::size_t i = 0; i < names.size(); ++i)
                if (names[i] == style)
                    p.style = static_cast<int>(i);
            p.density = pj.value("density", 0.6f);
            p.reg = pj.value("register", 0);
            p.rate = pj.value("rate", 1.0f);
            p.seedR = pj.value("seedR", 1u);
            p.seedP = pj.value("seedP", 1u);
            p.mute = pj.value("mute", false);
            p.solo = pj.value("solo", false);
            p.locked = pj.value("locked", false);
            p.midiChannel = pj.value("channel", 0);
        }
    if (j.contains("pins") && j["pins"].is_array())
        for (const auto& pj : j["pins"]) {
            if (!pj.is_object())
                continue;
            Pin p;
            p.item = parseItem(pj.value("item", json::object()));
            const auto role = pj.value("role", std::string("Melody"));
            for (int r = 0; r < kRoleCount; ++r)
                if (roleName(static_cast<Role>(r)) == role)
                    p.role = static_cast<Role>(r);
            p.start = pj.value("start", 0.0f);
            p.dur = pj.value("dur", 1.0f);
            p.pitch = pj.value("pitch", 60);
            song.pins.push_back(p);
        }
    if (j.contains("barSeeds") && j["barSeeds"].is_array())
        for (const auto& bj : j["barSeeds"]) {
            if (!bj.is_object())
                continue;
            BarSeed bs;
            bs.item = parseItem(bj.value("item", json::object()));
            const auto role = bj.value("role", std::string("Melody"));
            for (int r = 0; r < kRoleCount; ++r)
                if (roleName(static_cast<Role>(r)) == role)
                    bs.role = static_cast<Role>(r);
            bs.bar = bj.value("bar", 0);
            bs.seed = bj.value("seed", 1u);
            song.barSeeds.push_back(bs);
        }
    if (j.contains("play") && j["play"].is_object())
        readPlay(j["play"], song.play);
    if (j.contains("modMatrix") && j["modMatrix"].is_array()) {
        std::size_t slot = 0; // each entry is its slot: an "Off" (or unreadable) entry leaves its slot empty
        for (const auto& entry : j["modMatrix"]) {
            const std::size_t here = slot++;
            const auto route = hba::core::readRouteJson<ModRoute>(
                hba::core::Json(entry), [](const std::string& name) { return modSourceFromName(name); },
                [](const std::string& key) -> std::optional<ParamId> {
                    const auto id = paramFromKey(key);
                    return id && isDestination(*id) ? id : std::nullopt;
                },
                false);
            if (route && route->source != ModSource::off && here < song.play.matrix.size())
                song.play.matrix[here] = *route;
        }
    }
    if (j.contains("macroNames") && j["macroNames"].is_array())
        for (std::size_t k = 0; k < j["macroNames"].size() && k < song.macroNames.size(); ++k)
            if (j["macroNames"][k].is_string())
                song.macroNames[k] = j["macroNames"][k].get<std::string>();
    for (int k = 0; k < kMacroCount; ++k) {
        const std::string key(spec(macroParam(k)).key);
        if (j.contains(key) && j[key].is_number())
            song.macros[static_cast<std::size_t>(k)] = j[key].get<float>();
    }
    normalise(song);
    return song;
}
} // namespace

Song defaultSong() {
    Song song;
    song.name = "Neon Pivot";
    song.category = "Garage";
    song.bpm = 122.0;
    Section a;
    a.name = "Verse";
    a.key = {5, Mode::minor};
    a.bars = 4;
    a.chords = {makeChord(5, Quality::m9), makeChord(1, Quality::maj9), makeChord(10, Quality::m9),
                makeChord(0, Quality::d7b9)};
    a.stutter = {
        {14, Stutter::accent}, {30, Stutter::accent}, {46, Stutter::fill}, {60, Stutter::accent}, {62, Stutter::fill}};
    Section b;
    b.name = "Chorus";
    b.key = {0, Mode::major};
    b.bars = 4;
    b.chords = {makeChord(0, Quality::maj9), makeChord(7, Quality::add9, 4.0f, 11), makeChord(9, Quality::m9),
                makeChord(5, Quality::maj9)};
    b.stutter = {{14, Stutter::accent}, {30, Stutter::gate}, {46, Stutter::accent}, {62, Stutter::fill}};
    song.sections = {a, b};
    Bridge ab;
    ab.from = 0;
    ab.to = 1;
    ab.bars = 2;
    ab.route = RouteId::backdoor;
    Bridge ba;
    ba.from = 1;
    ba.to = 0;
    ba.bars = 1;
    ba.route = RouteId::dominant;
    song.bridges = {ab, ba};
    song.part(Role::melody) = {0, 0.62f, 0, 1.0f, 3, 2, false, false};
    song.part(Role::chords) = {1, 0.55f, 0, 1.0f, 1, 1, false, false};
    song.part(Role::arp) = {2, 0.7f, 0, 1.0f, 1, 1, false, false};
    song.part(Role::bass) = {1, 0.6f, 0, 1.0f, 1, 1, false, false};
    normalise(song);
    return song;
}

} // namespace lg
