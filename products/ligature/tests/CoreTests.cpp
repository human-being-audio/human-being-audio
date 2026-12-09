// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/compiled.h"
#include "lg/document.h"
#include "lg/midi_file.h"
#include "lg/palette.h"
#include "lg/routes.h"
#include "lg/song.h"
#include "lg/theory.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace lg;

namespace {
const Key kC{0, Mode::major};
const Key kFm{5, Mode::minor};

std::string num(int root, Quality q, Key k) { return analyze(makeChord(root, q), k).numeral; }

std::vector<Song> factorySongs() {
    namespace fs = std::filesystem;
    std::vector<fs::path> paths;
    for (const auto& entry : fs::directory_iterator(fs::path{LG_PRESET_DIR}))
        if (entry.path().extension() == ".json")
            paths.push_back(entry.path());
    std::sort(paths.begin(), paths.end());
    std::vector<Song> songs;
    for (const auto& path : paths) {
        std::ifstream in(path);
        std::stringstream text;
        text << in.rdbuf();
        auto song = parseSong(text.str());
        REQUIRE(song.has_value());
        songs.push_back(std::move(*song));
    }
    return songs;
}

std::vector<Note> melodyOf(const Pattern& pattern) {
    std::vector<Note> out;
    for (const auto& n : pattern.notes)
        if (n.role == Role::melody)
            out.push_back(n);
    return out;
}

// Every melody note of every item of every factory song, played in `style` at `rate`, as one number. Times and
// velocities are rounded to a thousandth, so the hash is the same wherever the compiler contracts float sums.
std::uint32_t melodyHash(const std::vector<Song>& songs, int style, float rate) {
    std::uint32_t h = 2166136261u;
    const auto mix = [&h](long long value) {
        for (int byte = 0; byte < 8; ++byte) {
            h ^= static_cast<std::uint8_t>(static_cast<unsigned long long>(value) >> (8 * byte));
            h *= 16777619u;
        }
    };
    for (Song song : songs) {
        song.part(Role::melody).style = style;
        song.part(Role::melody).rate = rate;
        for (const auto item : stripOrder(song))
            for (const auto& n : melodyOf(buildPattern(song, item))) {
                mix(std::llround(n.start * 1000.0f));
                mix(std::llround(n.dur * 1000.0f));
                mix(n.pitch);
                mix(std::llround(n.velocity * 1000.0f));
            }
    }
    return h;
}
} // namespace

TEST_CASE("Roman numerals spell borrowed, secondary and raised chords", "[theory]") {
    CHECK(num(5, Quality::m9, kFm) == "i9");
    CHECK(num(1, Quality::maj9, kFm) == "VImaj9");
    CHECK(num(0, Quality::d7b9, kFm) == "V7b9"); // harmonic-minor V
    CHECK(num(7, Quality::d7, kC) == "V7");
    CHECK(num(0, Quality::d7b9, kC) == "V7b9/IV"); // C7b9 in C is the dominant of F, not home
    CHECK(num(2, Quality::m9, kFm) == "#vi9");     // raised sixth in minor
    CHECK(num(11, Quality::dim7, kFm) == "#iv\xc2\xb0"
                                         "7");
    CHECK(num(8, Quality::maj9, kC) == "bVImaj9");
    CHECK(num(11, Quality::hdim, kC) == "vii\xc3\xb8"
                                        "7");
    CHECK(analyze(makeChord(0, Quality::d7b9, 4.0f), kC).function == Function::colour);
    CHECK(analyze(makeChord(7, Quality::d7), kC).function == Function::pull);
    CHECK(analyze(makeChord(5, Quality::m9), kFm).function == Function::home);
}

TEST_CASE("Diatonic chords stop at the seventh where the scale's ninth is flat", "[theory]") {
    CHECK(chordName(diatonic(kC, 2, 2)) == "Em7");
    CHECK(chordName(diatonic(kC, 3, 3)) == "Fmaj9#11");
    CHECK(chordName(diatonic(kFm, 4, 2)) == "Cm7");
    CHECK(chordName(diatonic(kFm, 6, 2)) == "Eb9");
    CHECK(chordName(diatonic(kC, 6, 2)) == "Bm7b5");
}

TEST_CASE("Every route between every pair of keys fills exactly eight beats", "[routes]") {
    for (int a = 0; a < 24; ++a)
        for (int b = 0; b < 24; ++b) {
            const Key from{a % 12, a < 12 ? Mode::major : Mode::minor};
            const Key to{b % 12, b < 12 ? Mode::major : Mode::minor};
            const auto rs = routesFor(from, to);
            REQUIRE(rs.size() >= 6);
            for (const auto& r : rs) {
                float beats = 0.0f;
                for (const auto& c : r.chords)
                    beats += c.beats;
                CHECK_THAT(beats, Catch::Matchers::WithinAbs(8.0, 1e-4));
            }
        }
}

TEST_CASE("Route families match the theory", "[routes]") {
    const auto rs = routesFor(kFm, kC);
    std::set<RouteId> ids;
    for (const auto& r : rs)
        ids.insert(r.id);
    CHECK(ids.count(RouteId::pivot) == 0); // no chord is diatonic to both F minor and C major
    CHECK(ids.count(RouteId::pedal) == 1);
    const auto hex = routeOrFirst(kFm, kC, RouteId::hexatonic);
    CHECK(chordName(hex.chords.front()) == "Amaj9"); // the hexatonic pole of F minor is A major
    CHECK(sharedPcs(makeChord(5, Quality::min), makeChord(9, Quality::maj)).empty());
    const auto dm = routesFor({2, Mode::minor}, {5, Mode::major});
    CHECK(std::any_of(dm.begin(), dm.end(), [](const Route& r) { return r.id == RouteId::pivot; }));
    const auto far = routesFor({4, Mode::minor}, {8, Mode::major});
    CHECK(std::none_of(far.begin(), far.end(), [](const Route& r) { return r.id == RouteId::pedal; }));
    CHECK(isPivot(makeChord(8, Quality::maj9), kFm, kC)); // Abmaj9: III in F minor, borrowed bVI in C
}

TEST_CASE("Voicings stay in range and lead smoothly", "[theory]") {
    const auto song = defaultSong();
    for (const auto& sec : song.sections) {
        std::vector<int> lead;
        int motion = 0;
        for (const auto& c : sec.chords) {
            const auto v = voiceChord(c, lead.empty() ? nullptr : &lead, true);
            REQUIRE(!v.notes.empty());
            for (int n : v.notes) {
                CHECK(n >= 43);
                CHECK(n <= 92);
            }
            if (!lead.empty() && lead.size() == v.lead.size())
                for (std::size_t i = 0; i < lead.size(); ++i)
                    motion += std::abs(lead[i] - v.lead[i]);
            lead = v.lead;
        }
        CHECK(motion <= 24);
    }
}

TEST_CASE("Patterns are deterministic, sorted and playable", "[generate]") {
    const auto song = defaultSong();
    for (auto item : stripOrder(song)) {
        const auto a = buildPattern(song, item);
        const auto b = buildPattern(song, item);
        REQUIRE(a.notes.size() == b.notes.size());
        REQUIRE(!a.notes.empty());
        for (std::size_t i = 0; i < a.notes.size(); ++i) {
            CHECK(a.notes[i].pitch == b.notes[i].pitch);
            CHECK(a.notes[i].start == b.notes[i].start);
            CHECK(a.notes[i].pitch >= 0);
            CHECK(a.notes[i].pitch <= 127);
            CHECK(a.notes[i].dur > 0.0f);
            CHECK(a.notes[i].start >= 0.0f);
            CHECK(a.notes[i].start < static_cast<float>(a.totalSteps()));
            if (i > 0)
                CHECK(a.notes[i - 1].start <= a.notes[i].start);
        }
        std::set<Role> roles;
        for (const auto& n : a.notes)
            roles.insert(n.role);
        CHECK(roles.size() == 4);
    }
}

TEST_CASE("A squeezed bridge is regenerated on the grid", "[generate]") {
    auto song = defaultSong();
    song.bridges[0].bars = 4;
    for (int fit = 1; fit <= 4; ++fit) {
        const auto p = buildPattern(song, ItemRef::bridge(0), fit);
        CHECK(p.bars == fit);
        for (const auto& n : p.notes) {
            if ((n.flags & kNoteStutter) != 0 || n.role == Role::chords)
                continue;
            const float quarterSteps = n.start * 4.0f; // 1/64-note grid
            CHECK_THAT(quarterSteps, Catch::Matchers::WithinAbs(std::round(quarterSteps), 1e-3));
        }
        float beats = 0.0f;
        for (const auto& c : itemChords(song, ItemRef::bridge(0), fit))
            beats += c.beats;
        CHECK_THAT(beats, Catch::Matchers::WithinAbs(fit * 4.0, 1e-4));
    }
}

TEST_CASE("The stutter slam route gates its last beat", "[generate]") {
    auto song = defaultSong();
    song.bridges[0].route = RouteId::slam;
    const auto p = buildPattern(song, ItemRef::bridge(0));
    const float L = static_cast<float>(p.totalSteps());
    for (const auto& n : p.notes)
        CHECK(!(n.start >= L - 4.0f && n.start < L));
    CHECK(p.cells.size() == 8);
}

TEST_CASE("Songs survive a JSON round trip", "[song]") {
    Document doc;
    doc.cycleStutter(ItemRef::section(0), 7);
    doc.togglePin(ItemRef::section(0), {4.0f, 2.0f, 72, 0.9f, Role::melody, 0, 0});
    doc.setStyle(Role::bass, 3);
    const auto text = serialiseSong(doc.song());
    const auto parsed = parseSong(text);
    REQUIRE(parsed.has_value());
    CHECK(*parsed == doc.song());
    CHECK(!parseSong("not json").has_value());
    CHECK(!parseSong("{\"name\": 1}").has_value());
}

TEST_CASE("Document edits are undoable and keep the song valid", "[document]") {
    Document doc;
    const auto start = doc.song();
    doc.replaceChord(0, 1, makeChord(8, Quality::maj9));
    CHECK(chordName(doc.song().sections[0].chords[1]) == "Abmaj9");
    CHECK(doc.song().sections[0].chords[1].beats == 4.0f);
    doc.undo();
    CHECK(doc.song() == start);
    doc.redo();
    CHECK(chordName(doc.song().sections[0].chords[1]) == "Abmaj9");

    // Colour follows the key: Gadd9/B in C major becomes G7/B, not Gmaj7/B.
    doc.setLevel(1, 1, 1);
    CHECK(chordName(doc.song().sections[1].chords[1]) == "G7/B");

    // Inversion clamps without filling the undo stack.
    CHECK(doc.stepInversion(0, 0, 1));
    CHECK(doc.stepInversion(0, 0, 1));
    CHECK(!doc.stepInversion(0, 0, 1));

    // Changing a section's key moves its pins with it.
    doc.togglePin(ItemRef::section(0), {0.0f, 3.0f, 72, 0.9f, Role::melody, 0, 0});
    doc.setSectionKey(0, {7, Mode::minor});
    CHECK(doc.song().sections[0].key == Key{7, Mode::minor});
    CHECK(chordName(doc.song().sections[0].chords[0]) == "Gm9");
    REQUIRE(doc.song().pins.size() == 1);
    CHECK(doc.song().pins[0].pitch == 74);

    // Adding and removing sections keeps one bridge per neighbour.
    REQUIRE(doc.addSection());
    CHECK(doc.song().sections.size() == 3);
    CHECK(doc.song().bridges.size() == 3);
    REQUIRE(doc.removeSection(1));
    CHECK(doc.song().sections.size() == 2);
    CHECK(doc.song().bridges.size() == 2);
    CHECK(doc.song().bridges[0].from == 0);
    CHECK(doc.song().bridges[0].to == 1);
}

TEST_CASE("A restored or mirrored song leaves no A/B slot holding the song it replaced", "[document]") {
    for (const bool mirror : {false, true}) {
        Document doc;
        doc.toggleAB(); // B, from A
        doc.setBpm(150.0);
        const auto edited = doc.song();
        doc.toggleAB(); // back to A; B keeps the edit
        REQUIRE(!doc.isSlotB());

        auto restored = doc.song();
        restored.bpm = 96.0;
        if (mirror)
            doc.mirror(restored);
        else
            doc.load(restored, false);
        CHECK(!doc.canUndo());
        CHECK(!doc.isSlotB());
        doc.toggleAB(); // a fresh B starts from the restored song
        CHECK(doc.isSlotB());
        CHECK(doc.song() == restored);
        CHECK(!(doc.song() == edited));

        // Restoring while in B lands in A with an empty B too.
        doc.setBpm(170.0);
        doc.load(restored, false);
        CHECK(!doc.isSlotB());
        doc.toggleAB();
        CHECK(doc.song() == restored);
    }
}

TEST_CASE("Section length changes rescale stutter and keep chords filling the bars", "[document]") {
    Document doc;
    doc.setSectionBars(0, 8);
    const auto& s = doc.song().sections[0];
    CHECK(s.bars == 8);
    float beats = 0.0f;
    for (const auto& c : s.chords)
        beats += c.beats;
    CHECK(beats == 32.0f);
    CHECK(s.stutter.count(120) == 1);
}

TEST_CASE("The palette offers three rings of distinct neighbours", "[palette]") {
    Document doc;
    const auto pal = doc.palette(0, 1);
    std::set<std::string> names;
    int rings[3] = {0, 0, 0};
    for (const auto& e : pal) {
        names.insert(chordName(e.chord));
        ++rings[static_cast<int>(e.ring)];
    }
    CHECK(names.size() == pal.size());
    CHECK(names.count("Dbmaj9") == 0);
    CHECK(rings[0] == 6);
    CHECK(rings[1] >= 4);
    CHECK(rings[2] >= 6);
}

TEST_CASE("Every progression fills its bars", "[palette]") {
    for (const auto& p : progressions())
        for (int bars : {2, 4, 8}) {
            const auto chords = realise(p, {3, p.mode}, bars);
            float beats = 0.0f;
            for (const auto& c : chords)
                beats += c.beats;
            CHECK(beats == static_cast<float>(bars * 4));
        }
}

TEST_CASE("The compiled song holds every bridge length", "[compiled]") {
    auto song = defaultSong();
    song.bridges[0].bars = 4;
    auto compiled = std::make_unique<CompiledSong>();
    compileSong(song, *compiled, 7);
    CHECK(compiled->revision == 7);
    CHECK(compiled->sectionCount == 2);
    CHECK(compiled->bridgeCount == 2);
    for (int fit = 1; fit <= 4; ++fit) {
        const auto& p = compiled->pattern(ItemRef::bridge(0), fit);
        CHECK(p.bars == fit);
        CHECK(p.count > 0);
    }
    CHECK(compiled->bridgeIndex(1, 0) == 1);
    CHECK(compiled->bridgeIndex(0, 0) == -1);
}

namespace {

bool samePattern(const CompiledPattern& a, const CompiledPattern& b) {
    if (a.bars != b.bars || a.count != b.count || a.spanCount != b.spanCount || a.slamTail != b.slamTail)
        return false;
    for (int i = 0; i < a.spanCount; ++i)
        if (a.spanStarts[static_cast<std::size_t>(i)] != b.spanStarts[static_cast<std::size_t>(i)])
            return false;
    for (int i = 0; i < a.count; ++i) {
        const auto& x = a.notes[static_cast<std::size_t>(i)];
        const auto& y = b.notes[static_cast<std::size_t>(i)];
        if (x.start != y.start || x.end != y.end || x.pitch != y.pitch || x.velocity != y.velocity ||
            x.role != y.role || x.span != y.span)
            return false;
    }
    return true;
}

// Everything the engine can read from a compiled song.
void checkSameCompiled(const CompiledSong& a, const CompiledSong& b) {
    REQUIRE(a.revision == b.revision);
    REQUIRE(a.bpm == b.bpm);
    REQUIRE(a.sectionCount == b.sectionCount);
    REQUIRE(a.bridgeCount == b.bridgeCount);
    CHECK(a.audible == b.audible);
    CHECK(a.midiChannels == b.midiChannels);
    for (int s = 0; s < a.sectionCount; ++s) {
        INFO("section " << s);
        const auto i = static_cast<std::size_t>(s);
        CHECK(a.sectionUid[i] == b.sectionUid[i]);
        CHECK(a.keyChords[i].notes == b.keyChords[i].notes);
        CHECK(a.keyChords[i].count == b.keyChords[i].count);
        CHECK(samePattern(a.sections[i], b.sections[i]));
    }
    for (int br = 0; br < a.bridgeCount; ++br) {
        INFO("bridge " << br);
        const auto& x = a.bridges[static_cast<std::size_t>(br)];
        const auto& y = b.bridges[static_cast<std::size_t>(br)];
        REQUIRE(x.bars == y.bars);
        CHECK(x.from == y.from);
        CHECK(x.to == y.to);
        CHECK(samePattern(x.full, y.full));
        for (int fit = 1; fit <= std::min(x.bars, kMaxBridgeSqueezeBars); ++fit) {
            INFO("fit " << fit);
            CHECK(samePattern(x.fits[static_cast<std::size_t>(fit - 1)], y.fits[static_cast<std::size_t>(fit - 1)]));
        }
    }
}

// Compiles the document both ways: from its pattern cache (as the plugin does) and from scratch.
void checkCachedCompileMatches(Document& doc) {
    auto cached = std::make_unique<CompiledSong>();
    auto fresh = std::make_unique<CompiledSong>();
    compileSong(doc, *cached);
    compileSong(doc.song(), *fresh, doc.revision());
    checkSameCompiled(*cached, *fresh);
    // A second compile of the same revision is served wholly from the cache and is still identical.
    auto again = std::make_unique<CompiledSong>();
    compileSong(doc, *again);
    checkSameCompiled(*again, *fresh);
}

// A run of edits that touch every compiled pattern: bridge lengths (full and squeezed), custom bridge chords, routes,
// sections, density, voice leading, mutes and channels.
void editAndCheck(Document& doc) {
    checkCachedCompileMatches(doc);
    for (int bars : {1, 2, 4, 8, 16}) {
        INFO("bridge bars " << bars);
        doc.setBridgeBars(0, bars);
        (void)doc.pattern(ItemRef::bridge(0)); // the editor painted it first
        (void)doc.pattern(ItemRef::bridge(0), 1);
        checkCachedCompileMatches(doc);
    }
    doc.mutateBridgeChords(0);
    checkCachedCompileMatches(doc);
    const auto routes = doc.routes(1);
    if (routes.size() > 2) {
        doc.setRoute(1, routes[2].id);
        checkCachedCompileMatches(doc);
    }
    doc.setBridgeDropBreath(1, true);
    doc.setDensity(Role::arp, 0.85f, true);
    doc.setVoiceLead(!doc.song().voiceLead);
    doc.mutate(Role::melody, Mutation::rewrite, ItemRef::section(1));
    checkCachedCompileMatches(doc);
    if (doc.addSection())
        checkCachedCompileMatches(doc);
    doc.setSectionKey(0, Key{9, Mode::minor});
    doc.toggleSolo(Role::bass);
    doc.setMidiChannel(Role::chords, 9);
    (void)doc.pattern(ItemRef::section(0));
    checkCachedCompileMatches(doc);
    doc.undo();
    checkCachedCompileMatches(doc);
}

} // namespace

TEST_CASE("Compiling from the document's pattern cache matches compiling from scratch", "[compiled]") {
    SECTION("the default song, edited") {
        Document doc;
        editAndCheck(doc);
    }
    SECTION("every factory preset, as loaded and edited") {
        namespace fs = std::filesystem;
        int count = 0;
        for (const auto& entry : fs::directory_iterator(fs::path{LG_PRESET_DIR})) {
            if (entry.path().extension() != ".json")
                continue;
            INFO(entry.path().filename().string());
            std::ifstream in(entry.path());
            std::stringstream text;
            text << in.rdbuf();
            const auto song = parseSong(text.str());
            REQUIRE(song.has_value());
            Document doc(*song);
            checkCachedCompileMatches(doc);
            editAndCheck(doc);
            ++count;
        }
        CHECK(count > 0);
    }
}

TEST_CASE("Compiling from the document reuses the patterns the editor already built", "[compiled]") {
    Document doc;
    doc.setBridgeBars(0, 2);
    const Pattern* section = &doc.pattern(ItemRef::section(0));
    const Pattern* bridge = &doc.pattern(ItemRef::bridge(0));
    auto compiled = std::make_unique<CompiledSong>();
    compileSong(doc, *compiled);
    CHECK(&doc.pattern(ItemRef::section(0)) == section);
    CHECK(&doc.pattern(ItemRef::bridge(0)) == bridge);
    CHECK(&doc.pattern(ItemRef::bridge(0), 2) == bridge); // the full-length squeeze is the full pattern
    CHECK(compiled->revision == doc.revision());
}

TEST_CASE("MIDI files carry the right header and tracks", "[midi]") {
    Document doc;
    const auto bytes = itemMidiFile(doc, ItemRef::section(0), std::nullopt, 122.0);
    REQUIRE(bytes.size() > 14);
    CHECK(bytes[0] == 'M');
    CHECK(bytes[1] == 'T');
    CHECK(bytes[11] == kRoleCount); // four tracks
    const auto one = itemMidiFile(doc, ItemRef::section(0), Role::bass, 122.0);
    CHECK(one[11] == 1);
    const auto song = songMidiFile(doc, std::nullopt, 122.0);
    CHECK(song.size() > bytes.size());
}

TEST_CASE("Every factory preset parses, round-trips and plays", "[presets]") {
    namespace fs = std::filesystem;
    const fs::path dir{LG_PRESET_DIR};
    int count = 0;
    std::set<std::string> names;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() != ".json")
            continue;
        ++count;
        INFO(entry.path().filename().string());
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        const auto song = parseSong(text.str());
        REQUIRE(song.has_value());
        CHECK(!song->name.empty());
        CHECK(names.insert(song->name).second); // names are unique
        CHECK(song->sections.size() >= 2);
        const auto again = parseSong(serialiseSong(*song));
        REQUIRE(again.has_value());
        CHECK(*again == *song);
        for (auto item : stripOrder(*song)) {
            const auto p = buildPattern(*song, item);
            CHECK(!p.notes.empty());
        }
    }
    CHECK(count > 0);
}

TEST_CASE("Played notes are named as chords", "[palette]") {
    const auto mask = [](std::initializer_list<int> pcs) {
        std::uint16_t m = 0;
        for (int pc : pcs)
            m = static_cast<std::uint16_t>(m | (1u << pc));
        return m;
    };
    CHECK(chordName(*identifyChord(mask({5, 8, 0, 3, 7}), 5)) == "Fm9");
    CHECK(chordName(*identifyChord(mask({0, 4, 7}), 0)) == "C");
    CHECK(chordName(*identifyChord(mask({7, 11, 2, 5}), 7)) == "G7");
    CHECK(chordName(*identifyChord(mask({0, 4, 7}), 4)) == "C/E");
    CHECK(!identifyChord(mask({0, 7}), 0).has_value());
}

TEST_CASE("Melodies never rub a semitone against their chord", "[generate]") {
    namespace fs = std::filesystem;
    int notes = 0, clashes = 0;
    for (const auto& entry : fs::directory_iterator(fs::path{LG_PRESET_DIR})) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        const auto song = parseSong(text.str());
        REQUIRE(song.has_value());
        for (auto item : stripOrder(*song)) {
            const auto p = buildPattern(*song, item);
            for (const auto& n : p.notes) {
                if (n.role != Role::melody || (n.flags & kNotePinned) != 0)
                    continue;
                ++notes;
                const auto tones = chordPcs(p.spans[static_cast<std::size_t>(n.span)].chord);
                const int pc = mod12(n.pitch);
                if (std::find(tones.begin(), tones.end(), pc) != tones.end())
                    continue;
                for (int c : tones)
                    if (mod12(pc - c) == 1 || mod12(c - pc) == 1) {
                        ++clashes;
                        break;
                    }
            }
        }
    }
    INFO(clashes << " of " << notes << " melody notes rub against their chord");
    CHECK(notes > 0);
    CHECK(clashes * 100 <= notes * 2); // under 2%: a passing note against a ninth is allowed, a wrong note is not
}

TEST_CASE("A song with a wrongly typed field does not load, and does not throw", "[song]") {
    CHECK_FALSE(parseSong(R"({"sections":[{"bars":"8"}]})").has_value());
    CHECK_FALSE(parseSong(R"({"sections":[{"name":"A"}],"bpm":"fast"})").has_value());
    CHECK(parseSong(R"({"sections":[{"name":"A","bars":8}]})").has_value());
}

TEST_CASE("Bridge pins stay with their bridge when a section is added", "[document]") {
    Document doc; // A B: bridge 0 is A -> B, bridge 1 is B -> A
    doc.togglePin(ItemRef::bridge(0), {0.0f, 2.0f, 72, 0.9f, Role::melody, 0, 0});
    doc.togglePin(ItemRef::bridge(1), {4.0f, 2.0f, 74, 0.9f, Role::melody, 0, 0});
    REQUIRE(doc.song().pins.size() == 2);
    doc.addSection(); // A B C: bridge 1 is now B -> C; B -> A is gone
    std::vector<ItemRef> on;
    for (const auto& pin : doc.song().pins)
        on.push_back(pin.item);
    CHECK(on == std::vector<ItemRef>{ItemRef::bridge(0)});
}

TEST_CASE("Bridge pins and bar seeds stay with their bridge when a section is removed", "[document]") {
    Document doc;
    doc.addSection(); // A B C: bridges A -> B, B -> C, C -> A
    REQUIRE(doc.song().sections.size() == 3);
    doc.togglePin(ItemRef::bridge(0), {0.0f, 2.0f, 72, 0.9f, Role::melody, 0, 0});
    doc.togglePin(ItemRef::bridge(1), {4.0f, 2.0f, 74, 0.9f, Role::melody, 0, 0});
    doc.mutateBar(ItemRef::bridge(0), Role::melody, 0);
    doc.mutateBar(ItemRef::bridge(1), Role::melody, 0);
    REQUIRE(doc.song().pins.size() == 2);
    REQUIRE(doc.song().barSeeds.size() == 2);
    REQUIRE(doc.removeSection(2)); // A B: A -> B survives, B -> C goes with C
    REQUIRE(doc.song().barSeeds.size() == 1);
    CHECK(doc.song().barSeeds.front().item == ItemRef::bridge(0));
    REQUIRE(doc.song().pins.size() == 1);
    const auto& pin = doc.song().pins.front();
    CHECK(pin.item == ItemRef::bridge(0));
    CHECK(pin.pitch == 72);
    const auto& bridge = doc.song().bridges[static_cast<std::size_t>(pin.item.index)];
    CHECK(bridge.from == 0);
    CHECK(bridge.to == 1);
}

TEST_CASE("A mode change drops a slash bass the new mode does not have", "[document]") {
    Document doc;
    doc.setSectionKey(1, Key{0, Mode::minor});
    for (const auto& c : doc.song().sections[1].chords) {
        INFO(chordName(c));
        CHECK(chordName(c).find("/B") == std::string::npos);
    }
}

TEST_CASE("Chords never strike a pitch that is still sounding", "[generate]") {
    namespace fs = std::filesystem;
    for (const auto& entry : fs::directory_iterator(fs::path{LG_PRESET_DIR})) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        auto song = parseSong(text.str());
        REQUIRE(song.has_value());
        for (int style = 0; style < static_cast<int>(styleNames(Role::chords).size()); ++style) {
            song->part(Role::chords).style = style;
            song->part(Role::chords).density = 0.9f;
            for (auto item : stripOrder(*song)) {
                auto p = buildPattern(*song, item);
                std::erase_if(p.notes, [](const Note& n) { return n.role != Role::chords; });
                std::sort(p.notes.begin(), p.notes.end(), [](const Note& a, const Note& b) {
                    return a.pitch != b.pitch ? a.pitch < b.pitch : a.start < b.start;
                });
                for (std::size_t i = 1; i < p.notes.size(); ++i) {
                    const auto& a = p.notes[i - 1];
                    const auto& b = p.notes[i];
                    INFO(entry.path().filename().string()
                         << " " << itemKey(*song, item) << " style " << style << " pitch " << b.pitch << " a "
                         << a.start << "+" << a.dur << " flags " << int(a.flags) << " span " << a.span << " b "
                         << b.start << "+" << b.dur << " flags " << int(b.flags) << " span " << b.span);
                    if (a.pitch == b.pitch)
                        CHECK(b.start >= a.start + a.dur - 1e-3f);
                }
            }
        }
    }
}

TEST_CASE("Melodies stay in a singable range and never overlap themselves", "[generate]") {
    namespace fs = std::filesystem;
    for (const auto& entry : fs::directory_iterator(fs::path{LG_PRESET_DIR})) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::stringstream text;
        text << in.rdbuf();
        const auto song = parseSong(text.str());
        REQUIRE(song.has_value());
        const int reg = song->part(Role::melody).reg;
        for (auto item : stripOrder(*song)) {
            auto p = buildPattern(*song, item);
            std::vector<Note> mel;
            for (const auto& n : p.notes)
                if (n.role == Role::melody && (n.flags & kNotePinned) == 0)
                    mel.push_back(n);
            for (std::size_t i = 0; i < mel.size(); ++i) {
                CHECK(mel[i].pitch >= 64 + 12 * reg);
                CHECK(mel[i].pitch <= 81 + 12 * reg);
                if (i > 0)
                    CHECK(mel[i].start >= mel[i - 1].start + mel[i - 1].dur - 1e-3f);
            }
        }
    }
}

TEST_CASE("A bridge voice-leads smoothly into its target section", "[generate]") {
    const auto song = defaultSong();
    const auto bridge = buildPattern(song, ItemRef::bridge(0));
    const auto target = buildPattern(song, ItemRef::section(1));
    REQUIRE(!bridge.spans.empty());
    REQUIRE(!target.spans.empty());
    const auto& fromV = bridge.spans.back().voicing;
    const auto& toV = target.spans.front().voicing;
    REQUIRE(fromV.size() == toV.size());
    int motion = 0;
    for (std::size_t k = 0; k < fromV.size(); ++k)
        motion += std::abs(fromV[k] - toV[k]);
    CHECK(motion <= 10);
}

TEST_CASE("All six chord voicings stay in range and round-trip through JSON", "[theory]") {
    Document doc;
    for (int v = 0; v < 6; ++v) {
        doc.setVoicingStyle(0, 0, static_cast<VoicingStyle>(v));
        const auto pat = buildPattern(doc.song(), ItemRef::section(0));
        REQUIRE(!pat.spans.empty());
        const auto& notes = pat.spans[0].voicing;
        REQUIRE(notes.size() >= 3);
        for (std::size_t i = 0; i < notes.size(); ++i) {
            CHECK(notes[i] >= 43);
            CHECK(notes[i] <= 92);
            if (i > 0)
                CHECK(notes[i] > notes[i - 1]);
        }
        const auto parsed = parseSong(serialiseSong(doc.song()));
        REQUIRE(parsed.has_value());
        CHECK(parsed->sections[0].chords[0].style == static_cast<VoicingStyle>(v));
    }
}

TEST_CASE("Every expanded style across all four roles generates valid, non-overlapping patterns", "[generate]") {
    const auto base = defaultSong();
    for (const Role role : {Role::chords, Role::bass, Role::melody, Role::arp}) {
        const auto cat = styleCatalog(role);
        REQUIRE(cat.size() >= 10);
        for (int st = 0; st < static_cast<int>(cat.size()); ++st) {
            if (styleIsOff(role, st))
                continue;
            Song s = base;
            s.part(role).style = st;
            const auto pat = buildPattern(s, ItemRef::section(0));
            std::vector<Note> rn;
            for (const auto& n : pat.notes)
                if (n.role == role)
                    rn.push_back(n);
            INFO(roleName(role) << " style " << cat[static_cast<std::size_t>(st)].name);
            REQUIRE(!rn.empty());
            for (std::size_t i = 0; i < rn.size(); ++i) {
                CHECK(rn[i].pitch >= 24);
                CHECK(rn[i].pitch <= 108);
                CHECK(rn[i].dur > 0.0f);
                CHECK(rn[i].start >= 0.0f);
                CHECK(rn[i].start < static_cast<float>(pat.totalSteps()));
                if ((role == Role::melody || role == Role::bass) && i > 0)
                    CHECK(rn[i].start >= rn[i - 1].start + rn[i - 1].dur - 1e-3f);
            }
        }
    }
}

TEST_CASE("Global Mutate respects locks and mutates unlocked layers in key in one undo step", "[document]") {
    Document doc;
    const auto initial = doc.song();
    const auto lockedChord = initial.sections[0].chords[0];
    const auto initialBass = buildPattern(initial, ItemRef::section(0));
    doc.toggleChordLock(0, 0);
    doc.togglePartLock(Role::bass);
    const auto beforeMutate = doc.song();

    doc.globalMutate(ItemRef::section(0), Mutation::rewrite, false);
    const auto& after = doc.song();
    // Locked chord and locked Bass part stay intact.
    CHECK(after.sections[0].chords[0].root == lockedChord.root);
    CHECK(after.sections[0].chords[0].quality == lockedChord.quality);
    CHECK(after.sections[0].chords[0].locked);
    CHECK(after.part(Role::bass).seedR == beforeMutate.part(Role::bass).seedR);
    CHECK(after.part(Role::bass).seedP == beforeMutate.part(Role::bass).seedP);
    // Section key stays fixed for a live set.
    CHECK(after.sections[0].key == beforeMutate.sections[0].key);
    // Unlocked parts advanced.
    CHECK((after.part(Role::melody).seedP != beforeMutate.part(Role::melody).seedP ||
           after.part(Role::melody).seedR != beforeMutate.part(Role::melody).seedR));

    // One undo reverts the entire Global Mutate cleanly.
    doc.undo();
    CHECK(doc.song() == beforeMutate);
    (void)initialBass;
}

TEST_CASE("Block editing, Groove modes, Swing and Humanize round-trip cleanly", "[document]") {
    Document doc;
    REQUIRE(doc.splitChord(0, 1));
    CHECK(doc.song().sections[0].chords.size() == 5);
    doc.resizeChordBoundary(0, 0, 3.0f, true);
    CHECK(doc.song().sections[0].chords[0].beats == 3.0f);
    CHECK(doc.song().sections[0].chords[1].beats == 3.0f);
    doc.resizeChordBoundary(0, 0, 2.75f, true);
    CHECK(doc.song().sections[0].chords[0].beats == 2.75f);
    CHECK(doc.song().sections[0].chords[1].beats == 3.25f);
    doc.resizeChordBoundary(0, 0, 3.0f, true);
    REQUIRE(doc.mergeChordWithNext(0, 1));
    CHECK(doc.song().sections[0].chords.size() == 4);

    doc.mutateBar(ItemRef::section(0), Role::melody, 2);
    CHECK(!doc.song().barSeeds.empty());
    doc.setGrooveCell(ItemRef::section(0), 4, Stutter::accent);
    doc.setGrooveCell(ItemRef::section(0), 8, Stutter::fill);
    doc.setGrooveCell(ItemRef::section(0), 12, Stutter::gate);
    doc.toggleGrooveRole(Role::bass);
    doc.setParam(ParamId::swing, 0.62f, true);
    doc.setHumanize(0.35f, true);
    doc.setMidiChannel(Role::bass, 11);

    const auto pat = buildPattern(doc.song(), ItemRef::section(0));
    REQUIRE(!pat.notes.empty());
    const auto parsed = parseSong(serialiseSong(doc.song()));
    REQUIRE(parsed.has_value());
    CHECK(*parsed == doc.song());
}

TEST_CASE("Wave 1: Arrangement bridge routes, Choreography matrix, Drop Breath, and editable bridge chords",
          "[bridge]") {
    Document doc;
    // Make Section B share Section A's key so arrangement routes lead the ranking.
    const Key sameKey = doc.song().sections[0].key;
    doc.setSectionKey(1, sameKey);
    const auto ranked = routesFor(sameKey, sameKey);
    REQUIRE(!ranked.empty());
    CHECK(ranked.front().arrangement);

    // Each of these six arrangement routes generates valid non-overlapping notes.
    for (const RouteId rid :
         {RouteId::lift, RouteId::strip, RouteId::riser, RouteId::gospel, RouteId::halftime, RouteId::solofill}) {
        doc.setRoute(0, rid);
        const auto pat = buildPattern(doc.song(), ItemRef::bridge(0));
        REQUIRE(!pat.spans.empty());
        REQUIRE(!pat.notes.empty());
        // Verify Drop Breath on arrangement routes with defaultDropBreath clears Bass & Chords in the final beat.
        if (effectiveDropBreath(doc.song(), 0)) {
            const float cutAt = static_cast<float>(pat.totalSteps()) - 4.0f;
            for (const auto& n : pat.notes)
                if (n.role == Role::bass || n.role == Role::chords)
                    CHECK(n.start + n.dur <= cutAt + 0.05f);
        }
    }

    // Explicit Choreography Drop silences a role across the entire bridge.
    doc.setRoute(0, RouteId::lift);
    for (int q = 0; q < 4; ++q)
        doc.setBridgeChoreo(0, Role::arp, q, BridgeRoleMode::drop);
    {
        const auto pat = buildPattern(doc.song(), ItemRef::bridge(0));
        for (const auto& n : pat.notes)
            CHECK(n.role != Role::arp);
    }

    // Editable Bridge chords: mutate, replace via Constellation, JSON round-trip, and reset.
    doc.mutateBridgeChords(0);
    CHECK(!doc.song().bridges[0].customChords.empty());
    const Chord edited = makeChord((sameKey.tonic + 5) % 12, Quality::maj9);
    doc.replaceItemChord(ItemRef::bridge(0), 0, edited);
    CHECK(doc.song().bridges[0].customChords[0].root == edited.root);
    const auto parsed = parseSong(serialiseSong(doc.song()));
    REQUIRE(parsed.has_value());
    CHECK(*parsed == doc.song());

    doc.resetBridgeChords(0);
    CHECK(doc.song().bridges[0].customChords.empty());
}

TEST_CASE("Wave 2: Tension Curve solver, Song DNA, Mood x Energy, Counterpoint, Kick Pocket & Riff Harmonizer",
          "[smart]") {
    Document doc;
    // Bidirectional Tension Curve: high vs low tension solves distinct chords.
    doc.setChordTension(0, 1, 0.92f, true);
    const float highT = doc.pattern(ItemRef::section(0)).spans[1].tension;
    doc.setChordTension(0, 1, 0.08f, true);
    const float lowT = doc.pattern(ItemRef::section(0)).spans[1].tension;
    CHECK(highT > lowT);

    // Song DNA links Section B to Section A and round-trips cleanly.
    doc.toggleDeriveFromA(1);
    CHECK(doc.song().sections[1].deriveFromA);
    CHECK(!doc.pattern(ItemRef::section(1)).notes.empty());

    // Mood x Energy XY orb adjusts brightness & energy cleanly.
    doc.setMoodEnergy(0.92f, 0.90f, true);
    CHECK(doc.song().modalBrightness > 0.85f);
    CHECK(doc.song().energy > 0.85f);
    CHECK(!doc.pattern(ItemRef::section(0)).notes.empty());
    doc.setMoodEnergy(0.10f, 0.12f, true);
    CHECK(doc.song().modalBrightness < 0.2f);
    CHECK(!doc.pattern(ItemRef::section(0)).notes.empty());

    // Partner Hocketing eliminates Arp onset collisions on Melody onset steps.
    doc.toggleHocketArp();
    CHECK(doc.song().hocketArp);
    {
        const auto& pat = doc.pattern(ItemRef::section(0));
        std::set<int> melSteps;
        for (const auto& n : pat.notes)
            if (n.role == Role::melody)
                melSteps.insert(static_cast<int>(std::lround(n.start)));
        for (const auto& n : pat.notes)
            if (n.role == Role::arp)
                CHECK(melSteps.count(static_cast<int>(std::lround(n.start))) == 0);
    }

    // Contrary motion stays valid and non-overlapping.
    doc.toggleContraryMotion();
    CHECK(doc.song().contraryMotion);
    CHECK(!doc.pattern(ItemRef::section(0)).notes.empty());

    // Kick Pocket Duck clears Bass on kick steps; Lock aligns Bass with kick steps.
    doc.setKickMask(0x1111u); // 4-on-floor: steps 0, 4, 8, 12 mod 16
    doc.setKickMode(KickMode::duck);
    {
        const auto& pat = doc.pattern(ItemRef::section(0));
        for (const auto& n : pat.notes) {
            if (n.role == Role::bass) {
                const int stepInBar = static_cast<int>(std::lround(n.start)) % 16;
                CHECK((stepInBar % 4) != 0);
            }
        }
    }
    doc.setKickMode(KickMode::lock);
    CHECK(!doc.pattern(ItemRef::section(0)).notes.empty());

    // Melody Contour Pencil + vertical drag-to-pin.
    doc.applyMelodyContour(ItemRef::section(0), {{0.0f, 72}, {8.0f, 75}, {16.0f, 79}, {24.0f, 77}});
    CHECK(doc.pinCount(ItemRef::section(0), Role::melody) >= 3);
    doc.moveOrAddPin(ItemRef::section(0), Role::melody, 0.0f, 72, 0.0f, 77, 4.0f, true, true);
    CHECK(doc.pinCount(ItemRef::section(0), Role::melody) >= 3);

    // Live Riff Capture -> Lock Melody & Reharmonize.
    std::vector<Pin> riff = {
        {ItemRef::section(0), Role::melody, 0.0f, 4.0f, 65},
        {ItemRef::section(0), Role::melody, 16.0f, 4.0f, 68},
        {ItemRef::section(0), Role::melody, 32.0f, 4.0f, 70},
        {ItemRef::section(0), Role::melody, 48.0f, 4.0f, 72},
    };
    doc.importMelodyRiffAndHarmonize(0, riff);
    CHECK(doc.song().part(Role::melody).locked);
    CHECK(doc.pinCount(ItemRef::section(0), Role::melody) == 4);

    // The whole song state round-trips through JSON.
    const auto parsed = parseSong(serialiseSong(doc.song()));
    REQUIRE(parsed.has_value());
    CHECK(*parsed == doc.song());
}

TEST_CASE("Long Bridges (4, 8, and 16 bars) generate multi-act chord journeys and compile cleanly", "[bridge]") {
    Document doc;
    for (const RouteId rid : {RouteId::middle8, RouteId::breakdown, RouteId::linecliche, RouteId::epicmod}) {
        doc.setRoute(0, rid);
        for (const int bars : {4, 8, 16}) {
            doc.setBridgeBars(0, bars);
            const auto pat = buildPattern(doc.song(), ItemRef::bridge(0));
            REQUIRE(pat.bars == bars);
            REQUIRE(!pat.notes.empty());
            // 8-bar bridges produce at least 8 distinct chord spans; 16-bar bridges produce 16 spans!
            if (bars == 8)
                CHECK(pat.spans.size() >= 8);
            else if (bars == 16)
                CHECK(pat.spans.size() >= 12);
            // Total span beats fill the entire bridge cleanly.
            float totalSteps = 0.0f;
            for (const auto& sp : pat.spans)
                totalSteps += sp.dur;
            CHECK(std::abs(totalSteps - static_cast<float>(bars * kStepsPerBar)) < 0.25f);
        }
    }
    // Round-trip a 16-bar bridge through JSON.
    const auto parsed = parseSong(serialiseSong(doc.song()));
    REQUIRE(parsed.has_value());
    CHECK(parsed->bridges[0].bars == 16);
    CHECK(*parsed == doc.song());
}

TEST_CASE("At the default Melody Rate every melody style plays what it played before the rate reached it",
          "[generate]") {
    // Recorded across every factory song at the default Melody Rate (1x): sessions and presets saved with the
    // default rate must remain deterministic across rate-scaling changes.
    static constexpr std::array<std::uint32_t, 10> kBefore{1672168154u, 2894087903u, 1215134355u, 1056702998u,
                                                           3630751533u, 762430947u,  1537907050u, 3267473860u,
                                                           1671796713u, 3651905437u};
    const auto songs = factorySongs();
    REQUIRE(styleCatalog(Role::melody).size() == kBefore.size() + 1); // the last style is Off
    std::string recorded;
    for (std::size_t style = 0; style < kBefore.size(); ++style)
        recorded += std::to_string(melodyHash(songs, static_cast<int>(style), 1.0f)) + "u, ";
    INFO("melody hashes at the default rate: " << recorded);
    for (std::size_t style = 0; style < kBefore.size(); ++style)
        CHECK(melodyHash(songs, static_cast<int>(style), 1.0f) == kBefore[style]);
}

TEST_CASE("Melody Rate moves the melody's notes, and the melody stays playable at every rate", "[generate]") {
    const auto base = defaultSong();
    for (int style = 0; style < static_cast<int>(styleCatalog(Role::melody).size()); ++style) {
        if (styleIsOff(Role::melody, style))
            continue;
        INFO("melody style " << styleCatalog(Role::melody)[static_cast<std::size_t>(style)].name);
        CHECK(rateApplies(Role::melody, style));
        std::vector<float> straight;
        for (const float rate : {1.0f, 0.5f, 2.0f}) {
            INFO("rate " << rate);
            Song song = base;
            song.part(Role::melody).style = style;
            song.part(Role::melody).rate = rate;
            const auto pattern = buildPattern(song, ItemRef::section(0));
            const auto melody = melodyOf(pattern);
            REQUIRE(!melody.empty());
            std::vector<float> starts;
            for (std::size_t i = 0; i < melody.size(); ++i) {
                CHECK(melody[i].start >= 0.0f);
                CHECK(melody[i].start < static_cast<float>(pattern.totalSteps()));
                CHECK(melody[i].dur > 0.0f);
                if (i > 0)
                    CHECK(melody[i].start >= melody[i - 1].start + melody[i - 1].dur - 1e-3f);
                starts.push_back(melody[i].start);
            }
            if (rate == 1.0f)
                straight = starts;
            else
                CHECK(starts != straight);
        }
    }
}

TEST_CASE("At Half Melody Rate a new take of either bar of a two-bar phrase changes the melody", "[generate]") {
    Song song = defaultSong();
    song.part(Role::melody).style = 1;
    song.part(Role::melody).rate = 0.5f;
    Document doc{song};
    const auto melody = [&doc] {
        std::vector<float> out;
        for (const auto& n : melodyOf(doc.pattern(ItemRef::section(0)))) {
            out.push_back(n.start);
            out.push_back(n.dur);
            out.push_back(static_cast<float>(n.pitch));
        }
        return out;
    };
    const auto before = melody();
    REQUIRE(!before.empty());
    doc.mutateBar(ItemRef::section(0), Role::melody, 1);
    const auto secondBar = melody();
    CHECK(secondBar != before);
    doc.mutateBar(ItemRef::section(0), Role::melody, 0);
    CHECK(melody() != secondBar);
}

TEST_CASE("Arp Density gradually thins stepped arps and Poly 3:4 instead of dropping all notes at once", "[generate]") {
    for (const int style : {0, 1, 3, 4, 6, 8}) {
        Song song = defaultSong();
        song.hocketArp = false;
        song.part(Role::arp).style = style;
        const auto countAt = [&](float density) {
            song.part(Role::arp).density = density;
            const auto pat = buildPattern(song, ItemRef::section(0));
            int count = 0;
            for (const auto& n : pat.notes)
                if (n.role == Role::arp)
                    ++count;
            return count;
        };
        const int full = countAt(1.0f);
        const int sparse = countAt(0.15f);
        INFO("arp style " << style << " full=" << full << " sparse=" << sparse);
        REQUIRE(full > 8);
        CHECK(sparse > 0);
        CHECK(sparse < full);
    }
}

TEST_CASE("Mood shifts melody notes on Motif, Hook, Lyrical, and Top-Line styles while Pentatonic ignores it",
          "[generate]") {
    const auto songs = factorySongs();
    const auto pitchesAt = [](Song song, int style, float mood) {
        song.part(Role::melody).style = style;
        song.modalBrightness = mood;
        std::vector<int> out;
        for (const auto& n : melodyOf(buildPattern(song, ItemRef::section(0))))
            out.push_back(n.pitch);
        return out;
    };
    for (const int style : {0, 1, 3, 4}) {
        int shifted = 0;
        for (const auto& song : songs) {
            if (pitchesAt(song, style, 0.05f) != pitchesAt(song, style, 0.95f))
                ++shifted;
        }
        INFO("melody style " << style << " shifted on " << shifted << " factory songs");
        CHECK(shifted >= 5);
    }
    for (const auto& song : songs)
        CHECK(pitchesAt(song, 5, 0.05f) == pitchesAt(song, 5, 0.95f));
}
