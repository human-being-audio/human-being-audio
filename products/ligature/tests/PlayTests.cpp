// SPDX-License-Identifier: AGPL-3.0-or-later
// The parameter table, playNote() and its routes, and how the song and the document keep Play.
#include "lg/compiled.h"
#include "lg/document.h"
#include "lg/params.h"
#include "lg/perform.h"
#include "lg/song.h"

#include <catch2/catch_test_macros.hpp>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>
#include <vector>

using namespace lg;

namespace {

constexpr std::size_t at(ParamId id) { return static_cast<std::size_t>(id); }
constexpr std::size_t at(ModSource s) { return static_cast<std::size_t>(s); }
constexpr int part(Role r) { return static_cast<int>(r); }

PlayContext contextAt(double passStart, double passBeats = 16.0, bool bridge = false, double bpm = 120.0) {
    PlayContext c;
    c.passStart = passStart;
    c.passBeats = passBeats;
    c.bridge = bridge;
    c.bpm = bpm;
    return c;
}

WrittenNote note(Role role, double onset, double end, int pitch = 60, int velocity = 100) {
    WrittenNote w;
    w.part = part(role);
    w.onset = onset;
    w.end = end;
    w.pitch = pitch;
    w.velocity = velocity;
    return w;
}

ModRoute route(ModSource source, ParamId dest, float amount, hba::dsp::MapCurve map = {}) {
    ModRoute r;
    r.source = source;
    r.dest = dest;
    r.amount = amount;
    r.map = map;
    return r;
}

std::vector<std::filesystem::path> presetFiles() {
    std::vector<std::filesystem::path> out;
    for (const auto& entry : std::filesystem::directory_iterator(LG_PRESET_DIR))
        if (entry.path().extension() == ".json")
            out.push_back(entry.path());
    std::sort(out.begin(), out.end());
    return out;
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

} // namespace

TEST_CASE("Every parameter formats and parses back to the same text, from a default inside its range", "[params]") {
    std::set<std::string_view> keys;
    int destinations = 0;
    REQUIRE(paramTable().size() == static_cast<std::size_t>(kParamCount));
    for (int i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        const auto& s = spec(id);
        INFO(s.key);
        CHECK(!s.key.empty());
        CHECK(!s.name.empty());
        CHECK(keys.insert(s.key).second);
        CHECK(paramFromKey(s.key) == id);
        CHECK(s.min < s.max);
        CHECK(s.def >= s.min);
        CHECK(s.def <= s.max);
        if (s.kind == ParamKind::choice) {
            CHECK(!s.choices.empty());
            CHECK(s.max == static_cast<float>(s.choices.size() - 1));
        }
        if (isDestination(id)) {
            ++destinations;
            CHECK(isPlayParam(id));
            CHECK(s.reach > 0.0f);
            CHECK(!s.group.empty());
        }
        CHECK(isHostParam(id) == (i < kHostParamCount));

        std::vector<float> values{s.min, s.max, s.def};
        if (s.kind == ParamKind::real)
            for (int k = 0; k <= 64; ++k)
                values.push_back(s.min + (s.max - s.min) * static_cast<float>(k) / 64.0f +
                                 (k % 3 == 1 ? 0.0137f : 0.0f));
        else
            for (int k = 0; k <= static_cast<int>(s.max); ++k)
                values.push_back(static_cast<float>(k));
        for (const float v : values) {
            const auto text = formatValue(id, v);
            INFO(v << " -> " << text);
            const auto parsed = parseValueText(id, text);
            REQUIRE(parsed.has_value());
            CHECK(formatValue(id, *parsed) == text);
            if (s.kind != ParamKind::real)
                CHECK(*parsed == std::clamp(std::round(v), s.min, s.max));
        }
        CHECK(formatValue(id, s.def) == formatValue(id, *parseValueText(id, formatValue(id, s.def))));
    }
    CHECK(destinations == 22); // velocity, length and octave of four parts, strum, swing, and four values per Motion

    // The forms a player types and reads.
    CHECK(formatValue(ParamId::bassOctave, 1.0f) == "+1 oct");
    CHECK(formatValue(ParamId::bassOctave, 0.0f) == "0 oct");
    CHECK(formatValue(ParamId::bassOctave, -2.0f) == "-2 oct");
    CHECK(formatValue(ParamId::bassOctave, 0.4f) == "+0.4 oct");
    CHECK(formatValue(ParamId::bassOctave, 0.46f) == "+0.46 oct"); // "+0.5" would read as the octave it does not play
    CHECK(parseValueText(ParamId::bassOctave, "+1 oct") == 1.0f);
    CHECK(parseValueText(ParamId::bassOctave, "-2") == -2.0f);
    CHECK(parseValueText(ParamId::bassOctave, "1") == 1.0f);
    CHECK(formatValue(ParamId::motion1Speed, 1.0f) == "×1");
    CHECK(formatValue(ParamId::motion1Speed, 1.3f) == "×1.5"); // the step it plays
    CHECK(parseValueText(ParamId::motion1Speed, "x2") == 2.0f);
    CHECK(parseValueText(ParamId::motion1Speed, "÷2") == 0.5f);
    CHECK(parseValueText(ParamId::motion1Speed, "2") == 2.0f);
    CHECK(parseValueText(ParamId::motion1Speed, "0.5") == 0.5f);
    CHECK(formatValue(ParamId::tempo, 122.0f) == "122 BPM");
    CHECK(parseValueText(ParamId::tempo, "122 BPM") == 122.0f);
    CHECK(parseValueText(ParamId::tempo, "128") == 128.0f);
    CHECK(formatValue(ParamId::chordsVelocity, 1.2f) == "120%");
    CHECK(formatValue(ParamId::swing, 0.62f) == "62%");
    CHECK(formatValue(ParamId::strum, 40.0f) == "40 ms");
    CHECK(formatValue(ParamId::strum, 0.0f) == "0 ms");
    CHECK(formatValue(ParamId::strum, 2.5f) == "2.50 ms");
    CHECK(formatValue(ParamId::motion1Length, 3.0f) == "4 bars");
    CHECK(formatValue(ParamId::melodyStyle, 0.0f) == styleNames(Role::melody)[0]);
    CHECK(parseValueText(ParamId::chordsStyle, "stabs") == 1.0f);

    // The table's runs and their helpers agree.
    for (int p = 0; p < kPartCount; ++p)
        for (const auto f : {PartField::velocity, PartField::length, PartField::octave, PartField::style,
                             PartField::density, PartField::reg, PartField::rate}) {
            CHECK(partOf(partParam(p, f)) == p);
            CHECK(spec(partParam(p, f)).group == roleName(static_cast<Role>(p)));
        }
    for (int m = 0; m < kMotionCount; ++m)
        for (int f = 0; f < 8; ++f)
            CHECK(motionOf(motionParam(m, static_cast<MotionField>(f))) == m);
    CHECK(spec(ParamId::chordsStyle).choices.size() == styleNames(Role::chords).size());
    CHECK(spec(ParamId::level).unit == hba::core::Unit::percent);
    CHECK(!spec(ParamId::role).automatable);
    CHECK(!spec(ParamId::linkGroup).automatable);
}

TEST_CASE("A default Play plays every note of every factory preset exactly as written", "[play]") {
    const Play play{};
    auto compiled = std::make_unique<CompiledSong>();
    int notes = 0;
    for (const auto& path : presetFiles()) {
        INFO(path.filename().string());
        const auto song = parseSong(readFile(path));
        REQUIRE(song.has_value());
        compileSong(*song, *compiled, 1);
        for (const auto item : stripOrder(*song)) {
            const auto& pattern = compiled->pattern(item);
            const double base = 37.5; // any beat: the pass starts there
            const auto context = contextAt(base, pattern.bars * 4.0, item.isBridge());
            for (int i = 0; i < pattern.count; ++i) {
                const auto w = writtenNote(pattern, i, base);
                const auto p = playNote(play, w, context);
                ++notes;
                if (p.on != w.onset || p.off != w.end || p.pitch != w.pitch || p.velocity != w.velocity) {
                    INFO(itemKey(*song, item) << " note " << i << " part " << w.part);
                    CHECK(p.on == w.onset);
                    CHECK(p.off == w.end);
                    CHECK(p.pitch == w.pitch);
                    CHECK(p.velocity == w.velocity);
                }
            }
        }
    }
    CHECK(notes > 1000);
}

TEST_CASE("Velocity, length and octave play what they say", "[play]") {
    const auto c = contextAt(0.0);
    Play play;
    play.velocity[at(ParamId::chordsVelocity) - at(ParamId::chordsVelocity) + 1] = 1.5f; // bass
    CHECK(playNote(play, note(Role::bass, 0, 1, 40, 80), c).velocity == 120);
    CHECK(playNote(play, note(Role::bass, 0, 1, 40, 100), c).velocity == 127); // clamped
    play.velocity[1] = 0.0f;
    CHECK(playNote(play, note(Role::bass, 0, 1, 40, 100), c).velocity == 0); // 0%: not played
    play.velocity[1] = 0.004f;
    CHECK(playNote(play, note(Role::bass, 0, 1, 40, 100), c).velocity == 0); // rounds below 1: not played

    play = {};
    play.length[part(Role::melody)] = 0.5f;
    auto p = playNote(play, note(Role::melody, 2.0, 3.0), c);
    CHECK(p.on == 2.0);
    CHECK(p.off == 2.5);
    play.length[part(Role::melody)] = 3.0f;
    CHECK(playNote(play, note(Role::melody, 2.0, 2.5), c).off == 3.5);

    play = {};
    const auto octave = [&](float value, int pitch) {
        play.octave[part(Role::arp)] = value;
        return playNote(play, note(Role::arp, 0, 1, pitch), c).pitch;
    };
    CHECK(octave(0.4f, 60) == 60);
    CHECK(octave(0.6f, 60) == 72);        // the nearest whole octave
    CHECK(octave(-1.5f, 60) == 36);       // half away from zero
    CHECK(octave(2.0f, 120) == 132 - 12); // folded back into 0..127 by octaves
    CHECK(octave(-2.0f, 5) == 5);         // -19 folds up to 5
    play.octave[part(Role::arp)] = 0.0f;

    // A held bridge lifts the arp an octave and plays harder.
    auto held = c;
    held.holdPass = 1;
    p = playNote(play, note(Role::arp, 0, 1, 70, 100), held);
    CHECK(p.pitch == 82);
    CHECK(p.velocity == 112);
    held.holdPass = 2;
    CHECK(playNote(play, note(Role::arp, 0, 1, 90, 100), held).pitch == 90); // not above C7
    CHECK(playNote(play, note(Role::chords, 0, 1, 60, 100), held).velocity == 124);
}

TEST_CASE("Strum spreads a chord over its milliseconds; swing moves the off-sixteenths", "[play]") {
    Play play;
    play.strum = 40.0f;
    const double bpm = 120.0;
    const auto c = contextAt(0.0, 16.0, false, bpm);
    std::vector<double> ons;
    for (int v = 0; v < 4; ++v) {
        auto w = note(Role::chords, 4.0, 5.0, 60 + v * 4);
        w.chordVoice = v;
        w.chordVoices = 4;
        const auto p = playNote(play, w, c);
        ons.push_back(p.on);
        CHECK(p.off - p.on == 1.0); // the whole length, from where it starts
    }
    CHECK(ons[0] == 4.0);
    CHECK(std::abs((ons[3] - ons[0]) * 60.0 / bpm * 1000.0 - 40.0) < 1e-9); // lowest to highest: 40 ms
    CHECK(std::abs((ons[1] - ons[0]) - (ons[3] - ons[0]) / 3.0) < 1e-12);   // evenly
    auto single = note(Role::bass, 4.0, 5.0);
    single.chordVoice = 3;
    single.chordVoices = 4;
    CHECK(playNote(play, single, c).on == 4.0); // only chords strum

    play = {};
    play.swing = 0.62f;
    const double s = static_cast<double>(0.62f);
    // Of each pair of sixteenths the first takes `swing`: the off-sixteenth lands at 62% of its pair.
    auto p = playNote(play, note(Role::arp, 8.25, 8.5), c);
    CHECK(std::abs(p.on - (8.0 + s * 0.5)) < 1e-12);
    CHECK(p.off == 8.5);
    p = playNote(play, note(Role::arp, 8.5, 8.75), c); // on the eighth: stays
    CHECK(p.on == 8.5);
    CHECK(std::abs(p.off - (8.5 + s * 0.5)) < 1e-12);
}

TEST_CASE("Bass and melody never ring past the next note as it plays", "[play]") {
    const auto c = contextAt(0.0);
    Play play;
    auto w = note(Role::bass, 0.0, 1.0);
    w.nextOnset = 0.75; // written overlapping
    w.nextPitch = 43;
    CHECK(playNote(play, w, c).off == 0.75);
    w.nextOnset = 2.0;
    CHECK(playNote(play, w, c).off == 1.0); // a gap stays a gap
    play.length[part(Role::bass)] = 3.0f;
    CHECK(playNote(play, w, c).off == 2.0); // longer, up to the next note
    play.swing = 0.75f;
    w.nextOnset = 2.25; // the next note is swung late: the cap moves with it
    CHECK(std::abs(playNote(play, w, c).off - 2.375) < 1e-12);
    auto chord = note(Role::chords, 0.0, 1.0);
    chord.nextOnset = 0.5;
    play.length[part(Role::chords)] = 2.0f;
    CHECK(playNote(play, chord, c).off == 2.0); // chords are not capped
}

TEST_CASE("Routes: an empty map is the plain product, maps bend, and each source reads what it says", "[play]") {
    Play play;
    play.motion[0].shape = 4;  // square: exactly +-1
    play.motion[0].length = 5; // a bar
    play.motion[1].shape = 4;
    play.motion[1].length = 5;
    auto c = contextAt(0.0, 16.0, true);
    c.macros = {0.25f, 0.5f, 0.75f, 1.0f, 0.125f, 0.375f, 0.625f, 0.875f};
    const double beat = 4.5; // Motion: the first half of a bar; Phrase and Bridge: 0.28125
    const float amount = 0.37f;
    for (int s = 1; s < kModSourceCount; ++s) {
        const auto source = static_cast<ModSource>(s);
        INFO(modSourceInfo(source).name);
        play.matrix = {};
        play.matrix[3] = route(source, ParamId::bassVelocity, amount);
        const auto r = readAt(play, c, beat, 12345u);
        CHECK(r.route[3] ==
              static_cast<float>(static_cast<double>(r.source[at(source)]) * static_cast<double>(amount)));
        CHECK(r.played[at(ParamId::bassVelocity)] ==
              static_cast<float>(1.0 + static_cast<double>(r.route[3]) * 1.0)); // reach 1
        CHECK(modSourceFromName(modSourceInfo(source).name) == source);
        // A straight map drawn as points sends (almost) the same.
        play.matrix[3].map = hba::dsp::straightMap(modSourceInfo(source).bipolar);
        CHECK(std::abs(readAt(play, c, beat, 12345u).route[3] - r.route[3]) < 1e-6f);
    }
    CHECK(readAt(play, c, beat, 1u).source[at(ModSource::phrase)] == 0.28125f);
    CHECK(readAt(play, c, beat, 1u).source[at(ModSource::bridge)] == 0.28125f);

    // A bent map: Macro 1 at 25% reads 50%.
    play.matrix = {};
    play.matrix[0] = route(ModSource::macro1, ParamId::strum, 0.5f, hba::dsp::maps::make({{0, 0}, {0.5f, 1}, {1, 1}}));
    auto r = readAt(play, c, beat, 1u);
    CHECK(r.route[0] == 0.25f);
    CHECK(r.played[at(ParamId::strum)] == 37.5f); // reach 150 ms

    // Scales: octaves for speed, round the circle for phase, clamped otherwise.
    play.matrix = {};
    play.matrix[0] = route(ModSource::macro4, ParamId::motion1Speed, 0.5f); // 1 octave up
    play.matrix[1] = route(ModSource::macro4, ParamId::motion1Phase, 0.75f);
    play.motion[0].phase = 180.0f;
    play.matrix[2] = route(ModSource::macro4, ParamId::bassLength, 1.0f);
    play.length[1] = 2.5f;
    r = readAt(play, c, beat, 1u);
    CHECK(r.played[at(ParamId::motion1Speed)] == 2.0f);
    CHECK(r.played[at(ParamId::motion1Phase)] == 90.0f); // 180 + 270, wrapped
    CHECK(r.played[at(ParamId::bassLength)] == 3.0f);    // 3.5, clamped

    // Phrase rises over the pass; Bridge only on a bridge.
    for (const double b : {8.0, 12.0, 16.0, 24.0, 30.0}) {
        const auto ramp = readAt(play, contextAt(8.0, 16.0, false), b, 1u);
        CHECK(ramp.source[at(ModSource::phrase)] == static_cast<float>(std::clamp((b - 8.0) / 16.0, 0.0, 1.0)));
        CHECK(ramp.source[at(ModSource::bridge)] == 0.0f);
        CHECK(readAt(play, contextAt(8.0, 16.0, true), b, 1u).source[at(ModSource::bridge)] ==
              ramp.source[at(ModSource::phrase)]);
    }
}

TEST_CASE("Random is fixed by the note and bounded; Motion reads its clock in two passes", "[play]") {
    Play play;
    const auto c = contextAt(0.0);
    CHECK(noteSeed(4.25, 60, 1) == noteSeed(4.25 + 1e-12, 60, 1)); // the same note, however it was placed
    CHECK(noteSeed(4.25, 60, 1) != noteSeed(4.25, 61, 1));
    CHECK(noteSeed(4.25, 60, 1) != noteSeed(4.25, 60, 2));
    CHECK(noteSeed(4.25, 60, 1) != noteSeed(4.5, 60, 1));
    double sum = 0.0, lo = 1.0, hi = -1.0;
    for (std::uint32_t seed = 0; seed < 20000; ++seed) {
        const float v = readAt(play, c, 0.0, seed).source[at(ModSource::random)];
        REQUIRE(v >= -1.0f);
        REQUIRE(v < 1.0f);
        CHECK(v == readAt(play, c, 3.0, seed).source[at(ModSource::random)]);
        sum += v;
        lo = std::min(lo, static_cast<double>(v));
        hi = std::max(hi, static_cast<double>(v));
    }
    CHECK(std::abs(sum / 20000.0) < 0.02);
    CHECK(lo < -0.99);
    CHECK(hi > 0.99);

    // Sync reads the host's beat; Retrig the pass's own, from its first beat.
    play.motion[0].shape = 0;  // sine
    play.motion[0].length = 5; // a bar
    CHECK(std::abs(readAt(play, c, 1.0, 0).source[at(ModSource::motion1)] - 1.0f) < 1e-6f);
    play.motion[0].mode = 1;
    CHECK(std::abs(readAt(play, contextAt(1.0), 1.0, 0).source[at(ModSource::motion1)]) < 1e-6f);
    CHECK(motionClock(play, 0, contextAt(1.0), 3.0) == 2.0);
    play.motion[0].mode = 0;
    CHECK(motionClock(play, 0, contextAt(1.0), 3.0) == 3.0);
    CHECK(motionTime(play, 0).quarters == 4.0);
    play.motion[0].depth = 0.5f;
    CHECK(std::abs(readAt(play, c, 1.0, 0).source[at(ModSource::motion1)] - 0.5f) < 1e-6f);
    play.motion[0].depth = 1.0f;

    // Two passes: Motion 1 moves Motion 2's depth; everything else reads Motion 2's final value.
    play.motion[0].shape = 4; // square: +1 in the first half of its bar
    play.motion[1].shape = 4;
    play.motion[1].length = 5;
    play.motion[1].depth = 0.5f;
    play.matrix[0] = route(ModSource::motion1, ParamId::motion2Depth, 0.5f);
    play.matrix[1] = route(ModSource::motion2, ParamId::melodyVelocity, 0.5f);
    auto r = readAt(play, c, 0.5, 0);
    CHECK(r.played[at(ParamId::motion2Depth)] == 1.0f);
    CHECK(r.source[at(ModSource::motion2)] == 1.0f); // not the first pass's 0.5
    CHECK(r.played[at(ParamId::melodyVelocity)] == 1.5f);
    r = readAt(play, c, 2.5, 0); // the second half: both -1
    CHECK(r.played[at(ParamId::motion2Depth)] == 0.0f);
    CHECK(r.source[at(ModSource::motion2)] == 0.0f);
    // Speed moved by a route reads the modulator faster: its time says so.
    play.matrix[2] = route(ModSource::macro1, ParamId::motion1Speed, 0.5f);
    auto fast = c;
    fast.macros[0] = 1.0f;
    r = readAt(play, fast, 0.0, 0);
    CHECK(motionTime(play, 0, &r).speed == 2.0);
    CHECK(motionTime(play, 0, &r).quarters == 2.0);
    CHECK(motionTime(play, 0).quarters == 4.0);
    // Drift and Custom read through the shared lane formula.
    play.motion[0].shape = 7;
    CHECK(motionShapeValue(play, 0, 2.25) == hba::dsp::laneDrift(2.25, 0, 0));
    play.motion[0].shape = 6;
    play.motion[0].curve = hba::dsp::curves::triangle();
    CHECK(motionShapeValue(play, 0, 3.25) == hba::dsp::evaluate(play.motion[0].curve, 0.25));
}

TEST_CASE("Play values are clamped to their ranges and read back by parameter", "[play]") {
    Play play;
    for (int i = static_cast<int>(ParamId::chordsVelocity); i <= static_cast<int>(ParamId::motion2Feel); ++i) {
        const auto id = static_cast<ParamId>(i);
        REQUIRE(isPlayParam(id));
        CHECK(playValue(play, id) == spec(id).def);
        setPlayValue(play, id, 1.0e6f);
        CHECK(playValue(play, id) == spec(id).max);
        setPlayValue(play, id, -1.0e6f);
        CHECK(playValue(play, id) == spec(id).min);
    }
    CHECK(!isPlayParam(ParamId::macro1));
    CHECK(!isPlayParam(ParamId::chordsStyle));
    setPlayValue(play, ParamId::motion2Length, 4.4f);
    CHECK(play.motion[1].length == 4);
    setPlayValue(play, ParamId::melodyOctave, 0.7f);
    CHECK(play.octave[2] == 0.7f);
}

TEST_CASE("Compiled notes know their chord and the note after them", "[compiled]") {
    const Song song = defaultSong();
    auto compiled = std::make_unique<CompiledSong>();
    compileSong(song, *compiled, 1);
    for (const auto item : {ItemRef::section(0), ItemRef::bridge(0)}) {
        const auto& p = compiled->pattern(item);
        const float total = static_cast<float>(p.bars * kStepsPerBar);
        int chords = 0;
        for (int i = 0; i < p.count; ++i) {
            const auto& n = p.notes[static_cast<std::size_t>(i)];
            if (n.role == static_cast<std::uint8_t>(Role::chords)) {
                int together = 0, below = 0;
                for (int j = 0; j < p.count; ++j) {
                    const auto& o = p.notes[static_cast<std::size_t>(j)];
                    if (o.role == n.role && std::abs(o.start - n.start) < 1e-4f) {
                        ++together;
                        below += o.pitch < n.pitch ? 1 : 0;
                    }
                }
                CHECK(n.chordVoices == together);
                CHECK(n.chordVoice == below);
                chords += n.chordVoices > 1 ? 1 : 0;
            } else {
                CHECK(n.chordVoices == 1);
            }
            if (n.role != static_cast<std::uint8_t>(Role::bass) && n.role != static_cast<std::uint8_t>(Role::melody)) {
                CHECK(n.nextStart == -1.0f);
                continue;
            }
            int next = -1, first = -1;
            for (int j = 0; j < p.count; ++j)
                if (p.notes[static_cast<std::size_t>(j)].role == n.role) {
                    if (first < 0)
                        first = j;
                    if (j > i && next < 0)
                        next = j;
                }
            if (next >= 0) {
                CHECK(n.nextStart == p.notes[static_cast<std::size_t>(next)].start);
                CHECK(n.nextPitch == p.notes[static_cast<std::size_t>(next)].pitch);
            } else if (item.isBridge()) {
                CHECK(n.nextStart == -1.0f);
            } else {
                CHECK(n.nextStart == p.notes[static_cast<std::size_t>(first)].start + total);
            }
            const auto w = writtenNote(p, i, 10.0);
            CHECK(w.nextOnset == (n.nextStart >= 0.0f ? 10.0 + n.nextStart / 4.0 : -1.0));
            CHECK(w.onset == 10.0 + n.start / 4.0);
            CHECK(w.end == 10.0 + n.end / 4.0);
        }
        if (!item.isBridge())
            CHECK(chords > 0);
    }
}

TEST_CASE("Humanize keeps simultaneous chord voices grouped across chords 2..N", "[compiled][humanize]") {
    Song dry = defaultSong();
    dry.humanize = 0.0f;
    Song hum = defaultSong();
    hum.humanize = 0.65f;

    auto compiledDry = std::make_unique<CompiledSong>();
    auto compiledHum = std::make_unique<CompiledSong>();
    compileSong(dry, *compiledDry, 1);
    compileSong(hum, *compiledHum, 1);

    const auto& pd = compiledDry->pattern(ItemRef::section(0));
    const auto& ph = compiledHum->pattern(ItemRef::section(0));
    REQUIRE(ph.spanCount >= 4);

    bool anyShiftedChord = false;
    bool anyVelocityDiff = false;
    for (int span = 1; span < ph.spanCount; ++span) {
        int dryVoices = 0, humVoices = 0;
        float dryFirst = -1.0f, humFirst = -1.0f;
        for (int i = 0; i < pd.count; ++i) {
            const auto& n = pd.notes[static_cast<std::size_t>(i)];
            if (n.span == span && n.role == static_cast<std::uint8_t>(Role::chords)) {
                if (dryFirst < 0.0f)
                    dryFirst = n.start;
                if (std::abs(n.start - dryFirst) < 1e-4f)
                    ++dryVoices;
            }
        }
        std::vector<int> velocities;
        for (int i = 0; i < ph.count; ++i) {
            const auto& n = ph.notes[static_cast<std::size_t>(i)];
            if (n.span == span && n.role == static_cast<std::uint8_t>(Role::chords)) {
                if (humFirst < 0.0f)
                    humFirst = n.start;
                if (std::abs(n.start - humFirst) < 1e-4f) {
                    ++humVoices;
                    CHECK(n.chordVoices == dryVoices);
                    CHECK(n.chordVoices > 1);
                    velocities.push_back(n.velocity);
                }
            }
        }
        CAPTURE(span, dryVoices, humVoices, dryFirst, humFirst);
        CHECK(humVoices == dryVoices);
        if (dryFirst >= 0.0f && humFirst >= 0.0f && std::abs(humFirst - dryFirst) > 1e-4f)
            anyShiftedChord = true;
        if (velocities.size() >= 2 &&
            std::any_of(velocities.begin(), velocities.end(), [&](int v) { return v != velocities.front(); }))
            anyVelocityDiff = true;
    }
    CHECK(anyShiftedChord);
    CHECK(anyVelocityDiff);
}

TEST_CASE("Play, routes with their maps, macro names and macros survive JSON; old swing converts", "[song]") {
    Song song = defaultSong();
    song.play.velocity = {1.25f, 0.5f, 1.0f, 0.0f};
    song.play.length = {0.5f, 2.0f, 1.0f, 3.0f};
    song.play.octave = {-1.0f, 0.4f, 0.0f, 2.0f};
    song.play.strum = 35.0f;
    song.play.swing = 0.6f;
    song.play.motion[0] = {6, 1, 7, 2, 2.0f, 90.0f, 0.55f, 0.75f, hba::dsp::curves::triangle()};
    song.play.motion[1] = {7, 0, 0, 1, 0.5f, 45.0f, 0.5f, 0.25f, {}};
    song.play.matrix[0] = route(ModSource::macro1, ParamId::chordsVelocity, 0.5f);
    song.play.matrix[1] = route(ModSource::motion2, ParamId::arpOctave, -0.25f,
                                hba::dsp::maps::make({{0, -1}, {0.4f, 0.2f, 0.5f}, {1, 1}}));
    song.play.matrix[2] = route(ModSource::random, ParamId::motion1Phase, 1.0f);
    song.macroNames = {"Lift", "", "Air", "", "", "", "", "Drive"};
    song.macros[2] = 0.4f;
    normalise(song);
    const auto text = serialiseSong(song);
    const auto back = parseSong(text);
    REQUIRE(back.has_value());
    CHECK(back->play == song.play);
    CHECK(back->macroNames == song.macroNames);
    CHECK(back->macros == song.macros);
    CHECK(*back == song);
    CHECK(serialiseSong(*back) == text); // the leader's canonical form for its followers

    auto json = nlohmann::json::parse(text);
    CHECK(json.contains("macro3"));
    CHECK(!json.contains("macro1")); // only the ones that are not 0
    CHECK(json["modMatrix"].size() == 3);
    CHECK(json["modMatrix"][1].contains("map"));
    CHECK(!json["modMatrix"][0].contains("map"));
    CHECK(json["play"]["motion"][0]["shape"] == "Custom");
    CHECK(json["play"]["motion"][0]["length"] == "1/4");
    CHECK(json["play"]["motion"][0]["mode"] == "Retrig");
    CHECK(json["play"]["velocity"]["Chords"] == 1.25);

    // A route into something that is not a destination is dropped; inactive slots are not written.
    json["modMatrix"].push_back({{"source", "Macro 2"}, {"dest", "chordsStyle"}, {"amount", 0.5}});
    json["modMatrix"].push_back({{"source", "Macro 2"}, {"dest", "nothing"}, {"amount", 0.5}});
    auto dropped = parseSong(json.dump());
    REQUIRE(dropped.has_value());
    CHECK(dropped->play.matrix == song.play.matrix);

    // A song from before swing played live: 0..0.65 of a sixteenth's delay is the first sixteenth's share.
    json = nlohmann::json::parse(serialiseSong(defaultSong()));
    json.erase("play");
    json["swing"] = 0.3;
    auto old = parseSong(json.dump());
    REQUIRE(old.has_value());
    CHECK(old->play.swing == 0.5f + 0.25f * 0.3f);
    json["swing"] = 0.0;
    CHECK(parseSong(json.dump())->play.swing == 0.5f);
    // Play's own swing wins over an old one.
    json = nlohmann::json::parse(text);
    json["swing"] = 0.3;
    CHECK(parseSong(json.dump())->play.swing == 0.6f);
    // Nothing written: everything at its default.
    json = nlohmann::json::parse(serialiseSong(defaultSong()));
    json.erase("play");
    CHECK(parseSong(json.dump())->play == Play{});
}

TEST_CASE("Every factory preset's swing moved to Play, and Play never changes a written note", "[presets]") {
    for (const auto& path : presetFiles()) {
        INFO(path.filename().string());
        const auto text = readFile(path);
        const auto json = nlohmann::json::parse(text);
        const auto song = parseSong(text);
        REQUIRE(song.has_value());
        const double old = json.contains("swing") ? json["swing"].get<double>() : 0.0;
        CHECK(std::abs(static_cast<double>(song->play.swing) - (0.5 + 0.25 * old)) < 1e-6);
        CHECK(song->macros == std::array<float, kMacroCount>{});
        // Nothing Play holds changes a written note.
        Song played = *song;
        played.play.swing = 0.75f;
        played.play.strum = 150.0f;
        played.play.velocity = {2.0f, 0.0f, 0.5f, 1.5f};
        played.play.octave = {1.0f, -1.0f, 2.0f, -2.0f};
        played.play.matrix[0] = route(ModSource::random, ParamId::arpLength, 1.0f);
        for (const auto item : stripOrder(*song)) {
            const auto a = buildPattern(*song, item).notes;
            const auto b = buildPattern(played, item).notes;
            REQUIRE(a.size() == b.size());
            for (std::size_t i = 0; i < a.size(); ++i) {
                CHECK(a[i].start == b[i].start);
                CHECK(a[i].dur == b[i].dur);
                CHECK(a[i].pitch == b[i].pitch);
                CHECK(a[i].velocity == b[i].velocity);
            }
        }
    }
}

TEST_CASE("Every factory preset ships eight named macros that play the song as written at rest", "[presets]") {
    // tools/assign_macros.py writes them; this holds the bank to what a player is promised: eight macros named in one
    // word, each moving something, three matrix slots left free, and every note as written until a macro moves.
    auto compiled = std::make_unique<CompiledSong>();
    for (const auto& path : presetFiles()) {
        INFO(path.filename().string());
        const auto song = parseSong(readFile(path));
        REQUIRE(song.has_value());
        CHECK(song->macros == std::array<float, kMacroCount>{});
        const auto& matrix = song->play.matrix;
        CHECK(std::count_if(matrix.begin(), matrix.end(), [](const ModRoute& r) { return r.active(); }) <=
              kModSlotCount - 3);
        for (int k = 0; k < kMacroCount; ++k) {
            const auto& name = song->macroNames[static_cast<std::size_t>(k)];
            INFO("macro " << k + 1 << " " << name);
            CHECK(!name.empty());
            CHECK(name.size() <= 9);
            CHECK(std::all_of(name.begin(), name.end(),
                              [](char c) { return std::isalpha(static_cast<unsigned char>(c)); }));
            CHECK((!name.empty() && std::isupper(static_cast<unsigned char>(name[0]))));
            CHECK(std::any_of(matrix.begin(), matrix.end(),
                              [k](const ModRoute& r) { return r.active() && r.source == macroSource(k); }));
        }

        // At rest the routes move no note; at full travel each macro moves at least one.
        Play bare = song->play;
        bare.matrix = {};
        std::array<int, kMacroCount> moved{};
        compileSong(*song, *compiled, 1);
        for (const auto item : stripOrder(*song)) {
            const auto& pattern = compiled->pattern(item);
            const double base = 37.5;
            const auto rest = contextAt(base, pattern.bars * 4.0, item.isBridge(), song->bpm);
            for (int i = 0; i < pattern.count; ++i) {
                const auto w = writtenNote(pattern, i, base);
                const auto a = playNote(bare, w, rest);
                const auto b = playNote(song->play, w, rest);
                if (a.on != b.on || a.off != b.off || a.pitch != b.pitch || a.velocity != b.velocity) {
                    INFO(itemKey(*song, item) << " note " << i << " part " << w.part);
                    CHECK(a.on == b.on);
                    CHECK(a.off == b.off);
                    CHECK(a.pitch == b.pitch);
                    CHECK(a.velocity == b.velocity);
                }
                for (int k = 0; k < kMacroCount; ++k) {
                    auto full = rest;
                    full.macros[static_cast<std::size_t>(k)] = 1.0f;
                    const auto c = playNote(song->play, w, full);
                    moved[static_cast<std::size_t>(k)] +=
                        c.on != b.on || c.off != b.off || c.pitch != b.pitch || c.velocity != b.velocity ? 1 : 0;
                }
            }
        }
        for (int k = 0; k < kMacroCount; ++k) {
            INFO("macro " << k + 1 << " " << song->macroNames[static_cast<std::size_t>(k)]);
            CHECK(moved[static_cast<std::size_t>(k)] > 0);
        }
    }
}

TEST_CASE("Song parameters map onto the song", "[song]") {
    Song song = defaultSong();
    setSongParam(song, ParamId::bassStyle, 2.0f);
    CHECK(song.part(Role::bass).style == 2);
    setSongParam(song, ParamId::melodyRegister, 0.0f);
    CHECK(song.part(Role::melody).reg == -1);
    setSongParam(song, ParamId::arpRate, 2.0f);
    CHECK(song.part(Role::arp).rate == 2.0f);
    setSongParam(song, ParamId::chordsDensity, 0.3f);
    CHECK(song.part(Role::chords).density == 0.3f);
    setSongParam(song, ParamId::tempo, 140.0f);
    CHECK(song.bpm == 140.0);
    setSongParam(song, ParamId::mood, 0.8f);
    CHECK(song.modalBrightness == 0.8f);
    setSongParam(song, ParamId::voiceLead, 0.0f);
    CHECK(!song.voiceLead);
    setSongParam(song, ParamId::macro5, 0.25f);
    CHECK(song.macros[4] == 0.25f);
    setSongParam(song, ParamId::strum, 500.0f);
    CHECK(song.play.strum == 150.0f);
    for (int i = kHostParamCount; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        INFO(spec(id).key);
        Song copy = song;
        setSongParam(copy, id, songParam(song, id));
        CHECK(copy == song);
    }
}

TEST_CASE("A Play edit keeps the patterns; a drag is one undo step; an edit that changes nothing leaves none",
          "[document]") {
    Document doc;
    const Pattern* cached = &doc.pattern(ItemRef::section(0));
    const auto patterns = doc.patternRevision();
    auto revision = doc.revision();

    doc.setParam(ParamId::bassVelocity, 1.3f, true);
    CHECK(doc.song().play.velocity[1] == 1.3f);
    CHECK(doc.revision() > revision);
    CHECK(doc.patternRevision() == patterns);
    CHECK(&doc.pattern(ItemRef::section(0)) == cached); // the cache is kept
    revision = doc.revision();
    doc.setParam(ParamId::swing, 0.55f, true);
    doc.setParam(ParamId::swing, 0.6f, false);
    doc.setParam(ParamId::swing, 0.7f, false);
    CHECK(doc.patternRevision() == patterns);
    doc.undo(); // the whole drag
    CHECK(doc.song().play.swing == 0.5f);
    CHECK(doc.song().play.velocity[1] == 1.3f);
    CHECK(doc.patternRevision() > patterns); // undo, redo, A/B and load write the song again
    doc.undo();
    CHECK(doc.song().play.velocity[1] == 1.0f);
    CHECK(!doc.canUndo());

    // A click that changes nothing leaves no step; the gesture's first change takes it.
    doc.setParam(ParamId::swing, 0.5f, true);
    CHECK(!doc.canUndo());
    doc.setParam(ParamId::swing, 0.65f, false);
    CHECK(doc.canUndo());
    doc.undo();
    CHECK(doc.song().play.swing == 0.5f);
    CHECK(!doc.canUndo());

    // Settings the notes are written from write them again.
    const auto before = doc.patternRevision();
    doc.setParam(ParamId::chordsDensity, 0.2f, true);
    CHECK(doc.song().part(Role::chords).density == 0.2f);
    CHECK(doc.patternRevision() > before);
    doc.setParam(ParamId::energy, 0.9f, true);
    CHECK(doc.song().energy == 0.9f);
    doc.setParam(ParamId::mood, 0.1f, true);
    CHECK(doc.song().modalBrightness == 0.1f);
    doc.setParam(ParamId::bassRegister, 2.0f, true);
    CHECK(doc.song().part(Role::bass).reg == 1);
    doc.setParam(ParamId::melodyStyle, 1.0f, true);
    CHECK(doc.song().part(Role::melody).style == 1);
    doc.setParam(ParamId::tempo, 128.0f, true);
    CHECK(doc.song().bpm == 128.0);
    doc.setParam(ParamId::voiceLead, 0.0f, true);
    CHECK(!doc.song().voiceLead);
    for (int k = 0; k < 7; ++k)
        doc.undo();
    CHECK(doc.song() == Document().song());
    CHECK(!doc.canUndo());

    // Host parameters are not the song's.
    revision = doc.revision();
    doc.setParam(ParamId::macro1, 0.5f, true);
    doc.setParam(ParamId::land, 0.0f, true);
    CHECK(doc.revision() == revision);
}

TEST_CASE("A mod matrix edit is one undo step, and none when nothing changed", "[document]") {
    Document doc;
    const auto patterns = doc.patternRevision();
    doc.beginModEdit();
    doc.setModRoute(0, doc.song().play.matrix[0]);
    doc.endModEdit();
    CHECK(!doc.canUndo());

    const auto r1 = route(ModSource::macro2, ParamId::bassLength, 0.5f);
    const auto r2 = route(ModSource::macro2, ParamId::bassLength, 0.8f);
    const auto r3 = route(ModSource::phrase, ParamId::strum, 1.0f, hba::dsp::maps::make({{0, 0}, {1, 1, 0.5f}}));
    doc.beginModEdit();
    doc.setModRoute(0, r1);
    doc.setModRoute(0, r2);
    doc.setModRoute(5, r3);
    doc.endModEdit();
    CHECK(doc.song().play.matrix[0] == r2);
    CHECK(doc.song().play.matrix[5] == r3);
    CHECK(doc.patternRevision() == patterns);
    doc.undo();
    CHECK(doc.song().play.matrix == Play{}.matrix);
    CHECK(!doc.canUndo());

    // Outside an edit each change is its own step; a route into a non-destination is switched off.
    doc.setModRoute(1, r1);
    doc.setModRoute(1, route(ModSource::macro1, ParamId::chordsStyle, 1.0f));
    CHECK(!doc.song().play.matrix[1].active());
    doc.undo();
    CHECK(doc.song().play.matrix[1] == r1);

    // Motion curves: one step per drag. Macro names: one step each, and no new patterns.
    const auto before = doc.patternRevision();
    doc.setMotionCurve(1, hba::dsp::curves::sine(), true);
    auto curve = hba::dsp::curves::sine();
    hba::dsp::movePoint(curve, 1, 0.3f, 0.9f);
    doc.setMotionCurve(1, curve, false);
    CHECK(doc.song().play.motion[1].curve == curve);
    doc.setMacroName(3, "Shimmer");
    CHECK(doc.song().macroNames[3] == "Shimmer");
    doc.setMacroName(3, "Shimmer");
    CHECK(doc.patternRevision() == before);
    doc.undo();
    CHECK(doc.song().macroNames[3].empty());
    doc.undo();
    CHECK(doc.song().play.motion[1].curve == hba::dsp::Curve{});
    doc.undo();
    CHECK(!doc.canUndo());
}

TEST_CASE("Matrix routes come back in their slots, a route at zero depth included", "[play][json]") {
    Song song = defaultSong();
    song.play.matrix[5] = {ModSource::macro3, ParamId::arpLength, -0.4f, {}};
    song.play.matrix[1] = {ModSource::motion1, ParamId::swing, 0.0f, {}}; // routed, its depth not set yet
    const auto json = serialiseSong(song);
    const auto back = parseSong(json);
    REQUIRE(back.has_value());
    CHECK(back->play.matrix == song.play.matrix);
    CHECK(serialiseSong(*back) == json); // the exact form a leader publishes reads back to the same bytes
}
