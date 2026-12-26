// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cl/groove_state.h"
#include "cl/hits.h"
#include "cl/resolve.h"
#include "cl/engine.h"
#include "cl/smf.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

using namespace cl;

namespace {

struct SmfNote {
    std::uint32_t tick = 0;
    int note = 0;
    int velocity = 0;
};

struct SmfControl {
    std::uint32_t tick = 0;
    std::uint8_t status = 0;
    std::uint8_t a = 0;
    std::uint8_t b = 0;
};

struct Smf {
    int ppq = 0;
    std::uint32_t endTick = 0;
    std::vector<SmfNote> noteOns;
    std::vector<SmfControl> controls;
    int noteOffs = 0;
    int pitchBends = 0;
};

// Reads the one track that encodeSmfType0 writes: full status bytes, a tempo meta event, end of track.
Smf parse(const std::vector<std::uint8_t>& bytes) {
    Smf out;
    REQUIRE(bytes.size() > 22);
    REQUIRE(bytes[0] == 'M');
    REQUIRE(bytes[1] == 'T');
    REQUIRE(bytes[2] == 'h');
    REQUIRE(bytes[3] == 'd');
    out.ppq = (static_cast<int>(bytes[12]) << 8) | static_cast<int>(bytes[13]);
    std::size_t pos = 22;
    std::uint32_t tick = 0;
    while (pos < bytes.size()) {
        std::uint32_t delta = 0;
        while (pos < bytes.size()) {
            const std::uint8_t b = bytes[pos++];
            delta = (delta << 7u) | (b & 0x7Fu);
            if ((b & 0x80u) == 0u)
                break;
        }
        tick += delta;
        REQUIRE(pos < bytes.size());
        const std::uint8_t status = bytes[pos];
        if (status == 0xFFu) {
            const std::uint8_t type = bytes[pos + 1];
            const std::uint8_t length = bytes[pos + 2];
            if (type == 0x2Fu) {
                out.endTick = tick;
                break;
            }
            pos += 3u + length;
            continue;
        }
        const std::uint8_t hi = status & 0xF0u;
        if (hi == 0x90u && bytes[pos + 2] > 0)
            out.noteOns.push_back({tick, bytes[pos + 1], bytes[pos + 2]});
        else if (hi == 0x80u || hi == 0x90u)
            ++out.noteOffs;
        else if (hi == 0xB0u || hi == 0xD0u || hi == 0xE0u) {
            out.controls.push_back({tick, hi, bytes[pos + 1], hi == 0xD0u ? std::uint8_t{0} : bytes[pos + 2]});
            if (hi == 0xE0u)
                ++out.pitchBends;
        }
        pos += (hi == 0xC0u || hi == 0xD0u) ? 2u : 3u;
    }
    return out;
}

int count(const Smf& smf, int note, std::uint32_t fromTick, std::uint32_t toTick) {
    int n = 0;
    for (const auto& on : smf.noteOns)
        n += (on.note == note && on.tick >= fromTick && on.tick < toTick) ? 1 : 0;
    return n;
}

// Two bars. Kick on 1 and 3, hat on the 8ths, one Detail ghost, and a two-beat snare fill.
GrooveBank exportBank() {
    GrooveBank bank;
    Pattern& p = bank.scenes[0];
    setPatternBars(p, 2);
    p.lanes[2].steps[7].velocity = 56;
    p.lanes[2].steps[7].layer = Layer::detail;
    p.lanes[4].steps[22].ratchet = 2;
    p.fill.beats = 2;
    p.fill.steps[1][8].velocity = 96;
    p.fill.steps[1][10].velocity = 96;
    p.fill.steps[1][12].velocity = 118;
    return bank;
}

} // namespace

TEST_CASE("BFD3 sends closed tip, open tip and crash hits and keeps explicit overrides", "[smf][drum-map]") {
    GrooveBank bank;
    auto& lanes = bank.scenes[0].lanes;
    lanes[5].steps[3].velocity = 110;
    lanes[7].steps[2].velocity = 110;
    Params p;
    p[ParamId::noteMap] = static_cast<float>(NoteMap::bfd3);
    auto render = [&] { return parse(exportSmf(p, ModRoutes{}, defaultMotionCurves(), HeldNotes{}, 120., 0, bank)); };
    auto smf = render();
    for (auto note : {30, 34, 72}) {
        CAPTURE(note);
        CHECK(count(smf, note, 0, smf.endTick) > 0);
    }
    lanes[4].midiNote = 42;
    smf = render();
    CHECK(count(smf, 42, 0, smf.endTick) > 0);
    CHECK(count(smf, 30, 0, smf.endTick) == 0);
}

TEST_CASE("Export writes the pattern once through at the current Rate", "[smf]") {
    const GrooveBank bank; // default beat, one bar, 12 note-ons
    for (int rate = 0; rate < 3; ++rate) {
        Params p;
        p[ParamId::seqRate] = static_cast<float>(rate);
        const Smf smf = parse(exportSmf(p, ModRoutes{}, defaultMotionCurves(), HeldNotes{}, 172.0, 0, bank));
        INFO("rate " << rate);
        CHECK(smf.ppq == 960);
        CHECK(smf.endTick == (rate == 0 ? 7680u : (rate == 1 ? 3840u : 1920u)));
        CHECK(smf.noteOns.size() == 12);
        CHECK(smf.noteOffs == 12);
        CHECK(smf.pitchBends == 0);
        for (const auto& on : smf.noteOns)
            CHECK(on.tick < smf.endTick);
    }
}

TEST_CASE("Export plays what resolveBar reports, with Density and Dynamics applied", "[smf]") {
    const GrooveBank bank = exportBank();
    const GrooveState groove(bank);
    for (const float density : {0.0f, 0.5f, 1.0f}) {
        Params p;
        p[ParamId::density] = density;
        p[ParamId::dynamics] = 0.8f;
        p[ParamId::noteMap] = static_cast<float>(NoteMap::chromatic);
        const Smf smf = parse(exportSmf(p, ModRoutes{}, defaultMotionCurves(), HeldNotes{}, 140.0, 0, bank));

        int expected = 0;
        for (int bar = 0; bar < 2; ++bar) {
            ResolvedBar resolved;
            resolveBar(groove.bank.scenes[0], bar, {density, 0.8f, false}, resolved);
            for (const auto& lane : resolved.lanes)
                for (const auto& s : lane)
                    expected += s.velocity > 0 ? static_cast<int>(s.ratchet) + (s.flam ? 1 : 0) : 0;
        }
        INFO("density " << density);
        CHECK(static_cast<int>(smf.noteOns.size()) == expected);
        CHECK(count(smf, 38, 0, smf.endTick) == (density >= 1.0f ? 1 : 0)); // the Detail ghost, chromatic lane 2
        for (const auto& on : smf.noteOns) {
            if (on.note == 36)
                CHECK(on.velocity == applyDynamics(96, 0.8f));
        }
    }
}

TEST_CASE("An export fills the bars the engine fills, over the fill's cycle", "[smf]") {
    const GrooveBank bank = exportBank();
    Params p;
    p[ParamId::noteMap] = static_cast<float>(NoteMap::chromatic); // snare is note 37
    Smf smf = parse(exportSmf(p, ModRoutes{}, defaultMotionCurves(), HeldNotes{}, 140.0, 0, bank));
    CHECK(smf.endTick == 7680u);
    CHECK(count(smf, 37, 3840u, 7680u) == 2); // the main pattern's backbeats in bar 2

    p[ParamId::fillEvery] = 1.0f; // every 2 bars: the engine fills bar 2
    smf = parse(exportSmf(p, ModRoutes{}, defaultMotionCurves(), HeldNotes{}, 140.0, 0, bank));
    CHECK(smf.endTick == 7680u);
    CHECK(count(smf, 37, 0u, 3840u) == 2);            // bar 1 is untouched
    CHECK(count(smf, 37, 3840u, 3840u + 1920u) == 1); // beat 2 of bar 2, before the fill window
    CHECK(count(smf, 37, 3840u + 1920u, 7680u) == 3); // the drawn fill replaces the snare lane's last two beats
    CHECK(count(smf, 36, 3840u + 1920u, 7680u) == 1); // the kick draws nothing in the fill and plays through

    // Every 4 bars on a 2-bar pattern: the clip is the fill's four bars, and only bar 4 fills, as the engine plays it.
    p[ParamId::fillEvery] = 2.0f;
    smf = parse(exportSmf(p, ModRoutes{}, defaultMotionCurves(), HeldNotes{}, 140.0, 0, bank));
    CHECK(smf.endTick == 15360u);
    CHECK(count(smf, 37, 3840u + 1920u, 7680u) == 1);   // bar 2 plays the pattern
    CHECK(count(smf, 37, 11520u + 1920u, 15360u) == 3); // bar 4 plays the fill
}

TEST_CASE("A hit before bar 1 or after the last bar wraps to the other end of the clip", "[smf]") {
    GrooveBank bank;
    bank.scenes[0] = Pattern{};
    bank.scenes[0].lanes[0].steps[0].velocity = 96;
    bank.scenes[0].lanes[0].steps[0].layer = Layer::core;
    bank.scenes[0].lanes[0].steps[0].flam = true; // grace hit 20 ms before beat 0
    bank.scenes[0].lanes[1].steps[15].velocity = 96;
    bank.scenes[0].lanes[1].steps[15].layer = Layer::core;
    bank.scenes[0].lanes[1].steps[15].nudge = 24; // lands on the next bar's downbeat
    Params p;
    const Smf smf = parse(exportSmf(p, ModRoutes{}, defaultMotionCurves(), HeldNotes{}, 120.0, 0, bank));
    REQUIRE(smf.noteOns.size() == 3);
    CHECK(count(smf, 36, 0u, 1u) == 1);       // the kick itself
    CHECK(count(smf, 36, 3780u, 3840u) == 1); // its grace hit: 0.04 beats before the loop point
    CHECK(count(smf, 38, 0u, 20u) == 1);      // the late snare, wrapped to the start
    CHECK(smf.noteOffs == 3);
}

TEST_CASE("Two lanes that share a note on the same step export one note, the louder one", "[smf]") {
    GrooveBank bank;
    bank.scenes[0] = Pattern{};
    bank.scenes[0].lanes[0].steps[0].velocity = 96; // kick
    bank.scenes[0].lanes[0].steps[0].layer = Layer::core;
    bank.scenes[0].lanes[1].steps[0].velocity = 118; // snare: the Strike Body map plays both as note 36
    bank.scenes[0].lanes[1].steps[0].layer = Layer::core;
    Params p;
    p[ParamId::noteMap] = static_cast<float>(NoteMap::strikeBody);
    const Smf smf = parse(exportSmf(p, ModRoutes{}, defaultMotionCurves(), HeldNotes{}, 120.0, 0, bank));
    REQUIRE(smf.noteOns.size() == 1);
    CHECK(smf.noteOns[0].note == 36);
    CHECK(smf.noteOns[0].velocity == 118);
    CHECK(smf.noteOffs == 1);
}

TEST_CASE("Slicer export writes the compiled phrase, and Clip Slice writes nothing", "[smf]") {
    const GrooveBank bank;
    HeldNotes held;
    held.push(48, 100);
    held.push(55, 100);
    Params p;
    p[ParamId::engineMode] = static_cast<float>(EngineMode::slicer);
    Smf smf = parse(exportSmf(p, ModRoutes{}, defaultMotionCurves(), held, 120.0, 0, bank));
    CHECK(smf.endTick == 3840u);
    CHECK(smf.noteOns.size() == 10); // five lit gate steps, two notes each
    for (const auto& on : smf.noteOns)
        CHECK((on.note == 48 || on.note == 55));

    p[ParamId::slicerStyle] = static_cast<float>(SlicerStyle::clipSlice);
    CHECK(exportSmf(p, ModRoutes{}, defaultMotionCurves(), held, 120.0, 0, bank).empty());
}

TEST_CASE("A clip is reported empty exactly when neither file has anything in it", "[smf][render]") {
    struct Case {
        const char* name;
        RenderRequest request;
        bool midiEmpty, wavEmpty;
    };
    std::vector<Case> cases;
    const auto add = [&](const char* name, bool midiEmpty, bool wavEmpty, auto&& change) {
        RenderRequest request;
        request.sampleRate = 8000.0;
        for (const int note : {48, 55})
            request.held.push(note, 100);
        change(request);
        cases.push_back({name, request, midiEmpty, wavEmpty});
    };
    const auto slicer = [](RenderRequest& r, SlicerStyle style) {
        r.params[ParamId::engineMode] = static_cast<float>(EngineMode::slicer);
        r.params[ParamId::slicerStyle] = static_cast<float>(style);
    };
    const auto noNotes = [](RenderRequest& r) {
        for (auto& lane : r.bank.scenes[0].lanes)
            lane.steps = {};
        r.bank.scenes[0].fill = {};
    };
    add("the default beat", false, false, [](RenderRequest&) {});
    add("a pattern with no steps", true, true, noNotes);
    add("a pattern with no steps, and Keys on", true, true, [&](RenderRequest& r) {
        noNotes(r);
        r.params[ParamId::keysMode] = static_cast<float>(KeysMode::roll);
    });
    add("a pattern with no steps in the scene exported", true, true, [](RenderRequest& r) {
        r.params[ParamId::scene] = 2.0f;
        for (auto& lane : r.bank.scenes[2].lanes)
            lane.steps = {};
        r.bank.scenes[2].fill = {};
    });
    add("a pattern with no steps, and Motion sent out", false, true, [&](RenderRequest& r) {
        noNotes(r);
        r.params[ParamId::motion1Send] = 1.0f;
    });
    add("a pattern with one step, its last", false, false, [&](RenderRequest& r) {
        noNotes(r);
        r.bank.scenes[0].lanes[0].steps[static_cast<std::size_t>(patternSteps(r.bank.scenes[0]) - 1)] = {
            .velocity = 100, .layer = Layer::core};
    });
    for (const auto style :
         {SlicerStyle::stabChop, SlicerStyle::strumFlam, SlicerStyle::breakArp, SlicerStyle::bassStab}) {
        add("the slicer, a chord held", false, false, [&](RenderRequest& r) { slicer(r, style); });
        add("the slicer, none held", true, true, [&](RenderRequest& r) {
            slicer(r, style);
            r.held = {};
        });
    }
    add("Clip Slice, a chord held", true, true, [&](RenderRequest& r) { slicer(r, SlicerStyle::clipSlice); });
    add("Clip Slice, none held", true, true, [&](RenderRequest& r) {
        slicer(r, SlicerStyle::clipSlice);
        r.held = {};
    });
    for (const auto& [name, request, midiEmpty, wavEmpty] : cases) {
        CAPTURE(name, request.params.choice(ParamId::slicerStyle));
        CHECK(clipIsEmpty(request, ClipFile::midi) == midiEmpty);
        CHECK(exportSmf(request.params, request.routes, request.curves, request.held, request.bpm,
                        request.params.choice(ParamId::scene), request.bank, request.controls)
                  .empty() == midiEmpty);
        CHECK(clipIsEmpty(request, ClipFile::wav) == wavEmpty);
        const auto audio = renderLoop(request);
        CHECK(audio.empty() == wavEmpty);
        const bool sounds = std::any_of(audio.begin(), audio.end(), [](float x) { return std::abs(x) > 1.0e-3f; });
        CHECK(sounds == !wavEmpty);
    }
}

TEST_CASE(
    "The MIDI drag-out holds exactly the notes the engine plays, macros, routes, mod wheel and pitch bend included",
    "[smf][render]") {
    // Two bars with every layer and odd steps to swing; no flam or early nudge, so nothing wraps round the clip.
    GrooveBank bank;
    Pattern& pattern = bank.scenes[0];
    pattern = Pattern{};
    pattern.bars = 2;
    for (int step = 0; step < 32; ++step) {
        Step& s = pattern.lanes[4].steps[static_cast<std::size_t>(step)];
        s.velocity = step % 2 == 0 ? 96 : 56;
        s.layer = step % 2 == 0 ? Layer::core : (step % 4 == 1 ? Layer::groove : Layer::detail);
    }
    for (const int step : {0, 10, 16, 26}) {
        pattern.lanes[0].steps[static_cast<std::size_t>(step)].velocity = 118;
        pattern.lanes[0].steps[static_cast<std::size_t>(step)].layer = Layer::core;
    }
    pattern.lanes[0].steps[7].velocity = 96;
    pattern.lanes[0].steps[7].layer = Layer::groove;
    sanitise(bank);
    Params p;
    p[ParamId::density] = 0.2f;
    p[ParamId::swing] = 0.4f;
    p[ParamId::noteMap] = static_cast<float>(NoteMap::chromatic);
    p[macroParam(0)] = 0.7f;
    ModRoutes routes{};
    routes[0] = {macroSource(0), destOf(ParamId::density), 1.0f, {}};
    routes[1] = {macroSource(0), destOf(ParamId::dynamics), 0.3f, {}};
    routes[2] = {ModSource::modWheel, destOf(ParamId::density), -0.5f, {}};
    routes[3] = {ModSource::pitchBend, destOf(ParamId::velocity), 0.5f, {}};
    const double bpm = 120.0, sr = 48000.0;
    const auto clip = [&](const PlayedControls& controls) {
        return parse(exportSmf(p, routes, defaultMotionCurves(), HeldNotes{}, bpm, 0, bank, controls));
    };
    const bool moved = GENERATE(false, true);
    INFO("the wheel and the bend " << (moved ? "played in" : "at rest"));
    const Smf smf = clip(moved ? PlayedControls{1.0, -1.0} : PlayedControls{});
    if (moved) {
        const Smf rest = clip({});
        CHECK(smf.noteOns.size() < rest.noteOns.size());
        CHECK(smf.noteOns.front().velocity < rest.noteOns.front().velocity);
        CHECK(smf.controls.empty()); // Cutline sends neither on, so neither is in the clip
    }

    Engine engine;
    engine.prepare(sr, 256);
    engine.setGroove(GrooveState(bank));
    engine.setRoutes(routes);
    if (moved) {
        engine.inputModWheel(127);
        engine.inputPitchBend(0);
    }
    MidiEventBuffer midi;
    std::vector<SmfNote> played;
    const double beatsPerSample = bpm / 60.0 / sr;
    for (int done = 0; done < static_cast<int>(8.0 / beatsPerSample); done += 256) {
        engine.process(p, {bpm, static_cast<double>(done) * beatsPerSample, true}, midi, nullptr, nullptr, 256);
        for (int i = 0; i < midi.count; ++i) {
            const auto& ev = midi.events[static_cast<std::size_t>(i)];
            if (!ev.isNoteOn())
                continue;
            const double beat = static_cast<double>(done + ev.sampleOffset) * beatsPerSample;
            played.push_back({static_cast<std::uint32_t>(std::llround(beat * kSmfPpq)), ev.data[1], ev.data[2]});
        }
    }
    REQUIRE(played.size() == smf.noteOns.size());
    REQUIRE(played.size() > 20);
    const auto byTick = [](const SmfNote& a, const SmfNote& b) {
        return a.tick != b.tick ? a.tick < b.tick : a.note < b.note;
    };
    auto file = smf.noteOns;
    std::sort(file.begin(), file.end(), byTick);
    std::sort(played.begin(), played.end(), byTick);
    for (std::size_t i = 0; i < played.size(); ++i) {
        INFO("note " << i);
        CHECK(file[i].note == played[i].note);
        CHECK(file[i].velocity == played[i].velocity);
        // Within one sample at 48 kHz (0.04 ticks at 960 PPQ and 120 BPM): the same tick, or the next.
        CHECK(std::abs(static_cast<int>(file[i].tick) - static_cast<int>(played[i].tick)) <= 1);
    }
}

TEST_CASE("Export writes continuous CC, pressure and pitch-bend without stale or duplicate tick-0 events", "[smf]") {
    const GrooveBank bank;
    Params p;
    p[ParamId::motion1Send] = static_cast<float>(MotionSend::cc74);
    p[ParamId::motion2Send] = static_cast<float>(MotionSend::pitchBend);
    p[ParamId::motion1Length] = 1.0f; // 1 bar ramp
    p[ParamId::motion2Length] = 1.0f;
    p[ParamId::motion1Shape] = 1.0f; // ramp/saw so values change continuously across the loop boundary
    p[ParamId::motion2Shape] = 1.0f;
    p[ParamId::ccThinMs] = 0.0f;

    const Smf smf = parse(exportSmf(p, ModRoutes{}, defaultMotionCurves(), HeldNotes{}, 120.0, 0, bank));
    CHECK(smf.pitchBends > 0);
    int cc74AtZero = 0;
    int bendAtZero = 0;
    for (const auto& c : smf.controls) {
        CHECK(c.tick < smf.endTick);
        if (c.tick == 0) {
            if (c.status == 0xB0u && c.a == 74u)
                ++cc74AtZero;
            if (c.status == 0xE0u)
                ++bendAtZero;
        }
    }
    CHECK(cc74AtZero <= 1);
    CHECK(bendAtZero <= 1);
}
