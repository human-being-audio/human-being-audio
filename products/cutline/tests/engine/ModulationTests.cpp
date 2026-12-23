// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The macros, the Motion modulators and the matrix as the engine plays them; Swing that moves; the audition strikes;
// and the files the drag-out corner hands over, against what the engine plays.
#include "cl/engine.h"
#include "cl/groove_state.h"
#include "cl/modulation.h"
#include "cl/render.h"
#include "cl/resolve.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <tuple>
#include <vector>

using namespace cl;
using Catch::Approx;

namespace {

constexpr double kSr = 48000.0;
constexpr int kBlock = 256;

struct NoteOn {
    std::int64_t sample = 0; // from the start of the timeline
    int note = 0;
    int velocity = 0;
    bool operator<(const NoteOn& o) const {
        return std::tie(sample, note, velocity) < std::tie(o.sample, o.note, o.velocity);
    }
};

// Plays `bars` bars from beat 0 in blocks of `block`, calling `each(blockIndex, params)` before each block so a test
// can move a parameter as automation would.
template <typename Each>
std::vector<NoteOn> play(Engine& engine, const Params& base, double bpm, int bars, int block, Each&& each) {
    std::vector<NoteOn> out;
    const double beatsPerSample = bpm / 60.0 / kSr;
    const auto total = static_cast<std::int64_t>(std::llround(static_cast<double>(bars) * 4.0 / beatsPerSample));
    MidiEventBuffer midi;
    std::vector<float> l(static_cast<std::size_t>(block)), r(static_cast<std::size_t>(block));
    Params params = base;
    int index = 0;
    for (std::int64_t done = 0; done < total; done += block, ++index) {
        const int n = static_cast<int>(std::min<std::int64_t>(block, total - done));
        each(index, params);
        engine.process(params, {bpm, static_cast<double>(done) * beatsPerSample, true}, midi, l.data(), r.data(), n);
        for (int i = 0; i < midi.count; ++i) {
            const auto& ev = midi.events[static_cast<std::size_t>(i)];
            if (ev.isNoteOn())
                out.push_back({done + ev.sampleOffset, ev.data[1], ev.data[2]});
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<NoteOn> play(Engine& engine, const Params& base, double bpm, int bars, int block = kBlock) {
    return play(engine, base, bpm, bars, block, [](int, Params&) {});
}

// A busy two-bar groove with every layer, odd steps to swing, ratchets and a flam.
GrooveBank busyBank() {
    GrooveBank bank;
    Pattern& p = bank.scenes[0];
    p = Pattern{};
    p.bars = 2;
    const auto put = [&p](int lane, int step, int velocity, Layer layer) {
        Step& s = p.lanes[static_cast<std::size_t>(lane)].steps[static_cast<std::size_t>(step)];
        s.velocity = static_cast<std::uint8_t>(velocity);
        s.layer = layer;
    };
    for (int step = 0; step < 32; ++step)
        put(4, step, step % 2 == 0 ? 96 : 56, step % 2 == 0 ? Layer::core : Layer::detail); // hats, odd ones swing
    for (const int step : {0, 10, 16, 26})
        put(0, step, 118, Layer::core);
    put(0, 7, 96, Layer::groove);
    for (const int step : {4, 12, 20, 28})
        put(1, step, 118, Layer::core);
    put(2, 15, 56, Layer::groove);
    p.lanes[4].steps[14].ratchet = 3;
    p.lanes[1].steps[28].flam = true;
    sanitise(bank);
    return bank;
}

} // namespace

TEST_CASE("A macro's route plays: Density, Dynamics and Velocity as routed, bit-identical at rest", "[engine][mod]") {
    const GrooveBank bank = busyBank();
    Params base;
    base[ParamId::density] = 0.25f;
    ModRoutes routes{};
    routes[0] = {macroSource(0), destOf(ParamId::density), 0.75f, {}};
    routes[1] = {macroSource(1), destOf(ParamId::velocity), -0.5f, {}};

    // At rest the routes change nothing, bit for bit.
    Engine plain, routed;
    for (Engine* e : {&plain, &routed}) {
        e->prepare(kSr, kBlock);
        e->setGroove(GrooveState(bank));
    }
    routed.setRoutes(routes);
    const auto a = play(plain, base, 172.0, 4);
    const auto b = play(routed, base, 172.0, 4);
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK(a[i].sample == b[i].sample);
        CHECK(a[i].velocity == b[i].velocity);
    }

    // Macro 1 at full takes Density to 100%; Macro 2 at full halves every velocity: the same notes as setting those.
    Params moved = base;
    moved[macroParam(0)] = 1.0f;
    moved[macroParam(1)] = 1.0f;
    Params set = base;
    set[ParamId::density] = 1.0f;
    set[ParamId::velocity] = 0.5f;
    Engine viaRoutes, viaSet;
    for (Engine* e : {&viaRoutes, &viaSet}) {
        e->prepare(kSr, kBlock);
        e->setGroove(GrooveState(bank));
    }
    viaRoutes.setRoutes(routes);
    const auto c = play(viaRoutes, moved, 172.0, 4);
    const auto d = play(viaSet, set, 172.0, 4);
    REQUIRE(c.size() == d.size());
    REQUIRE(c.size() > a.size());
    for (std::size_t i = 0; i < c.size(); ++i) {
        CHECK(c[i].sample == d[i].sample);
        CHECK(c[i].velocity == d[i].velocity);
    }
    // ... and the engine reports what it played.
    CHECK(viaRoutes.modulation().played[ParamId::density] == Approx(1.0f));
    CHECK(viaRoutes.modulation().played[ParamId::velocity] == Approx(0.5f));
    CHECK(viaRoutes.position().velocity == Approx(0.5f));
}

TEST_CASE("Velocity scales every velocity after Dynamics, exactly the contrast alone at 100%", "[engine][mod]") {
    for (int v = 1; v <= 127; ++v) {
        CHECK(applyDynamics(v, 0.5f, 1.0f) == applyDynamics(v, 0.5f));
        CHECK(applyDynamics(v, 0.8f, 1.0f) == applyDynamics(v, 0.8f));
        const int half = static_cast<int>(std::lround((64.0f + (static_cast<float>(v) - 64.0f) * 1.3f) * 0.5f));
        CHECK(static_cast<int>(applyDynamics(v, 0.8f, 0.5f)) == std::clamp(half, 1, 127));
    }
}

TEST_CASE("Swing that moves every block neither doubles nor drops a hit: each bar keeps the Swing it began with",
          "[engine][mod]") {
    const GrooveBank bank = busyBank();
    Params base;
    base[ParamId::density] = 1.0f;
    for (const int block : {64, 256, 1024}) {
        INFO("block " << block);
        Engine steady, moving;
        for (Engine* e : {&steady, &moving}) {
            e->prepare(kSr, block);
            e->setGroove(GrooveState(bank));
        }
        // Swing swept up and down across every block, as a fast route or automation would.
        const auto sweep = [](int index, Params& p) {
            p[ParamId::swing] = 0.5f + 0.5f * static_cast<float>(std::sin(static_cast<double>(index) * 0.7));
        };
        const auto withSweep = play(moving, base, 172.0, 8, block, sweep);
        const auto still = play(steady, base, 172.0, 8, block);
        // The same hits, one each: only their times may differ.
        CHECK(withSweep.size() == still.size());
        std::vector<int> notesA, notesB;
        for (const auto& n : withSweep)
            notesA.push_back(n.note);
        for (const auto& n : still)
            notesB.push_back(n.note);
        std::sort(notesA.begin(), notesA.end());
        std::sort(notesB.begin(), notesB.end());
        CHECK(notesA == notesB);
    }
}

TEST_CASE("The engine reports the Swing the playing bar plays with, not the Swing set since", "[engine][mod]") {
    Engine engine;
    engine.prepare(kSr, kBlock);
    engine.setGroove(GrooveState(busyBank()));
    Params p;
    p[ParamId::swing] = 0.6f;
    // At 120 BPM a block of 256 is 1/93.75 of a beat: a bar is 375 blocks. Swing drops to 0.2 a beat into bar 1.
    float midBar1 = -1.0f, inBar2 = -1.0f;
    play(engine, p, 120.0, 2, kBlock, [&](int index, Params& params) {
        if (index == 100)
            params[ParamId::swing] = 0.2f;
        if (index == 300)
            midBar1 = engine.position().swing; // bar 1 keeps the Swing it began with
        if (index == 600)
            inBar2 = engine.position().swing; // bar 2 began with the new one
    });
    CHECK(midBar1 == Approx(0.6f));
    CHECK(inBar2 == Approx(0.2f));
}

TEST_CASE("A Motion modulator plays on the host's bars and reports its time and what it sends", "[engine][mod]") {
    Engine engine;
    engine.prepare(kSr, kBlock);
    Params p;
    p[motionParam(0, MotionField::shape)] = 2.0f;  // Ramp up
    p[motionParam(0, MotionField::length)] = 4.0f; // 2 bars
    p[motionParam(0, MotionField::depth)] = 0.8f;
    MidiEventBuffer midi;
    const MotionCurves curves = defaultMotionCurves();
    for (const double ppq : {0.0, 1.5, 3.0, 6.25, 9.0}) {
        engine.process(p, {120.0, ppq, true}, midi, nullptr, nullptr, kBlock);
        const ModReading& mod = engine.modulation();
        INFO("ppq " << ppq);
        CHECK(mod.time[0].quarters == Approx(8.0));
        const double expected = motionShapeValue(p, curves, 0, motionPhase(mod.time[0], ppq)) * 0.8;
        CHECK(mod.motion[0] == Approx(expected).margin(1e-9));
        CHECK(engine.hostPpq() == Approx(ppq));
    }
}

TEST_CASE("An automated phase edit slews Motion on the matrix and the MIDI grid", "[engine][mod]") {
    Engine engine;
    engine.prepare(kSr, kBlock);
    Params p;
    p[motionParam(0, MotionField::send)] = static_cast<float>(MotionSend::cc74);
    p[motionParam(0, MotionField::shape)] = static_cast<float>(hba::dsp::LaneWaveform::sine);
    p[motionParam(0, MotionField::depth)] = 1.0f;
    p[motionParam(0, MotionField::phase)] = 90.0f;
    p[ParamId::ccThinMs] = 0;
    MidiEventBuffer midi;
    const auto playTick = [&](int n) { engine.process(p, {120.0, n * 0.002, true}, midi, nullptr, nullptr, 48); };
    playTick(0);
    CHECK(engine.modulation().motion[0] == Approx(1.0));
    p[motionParam(0, MotionField::phase)] = 270.0f;
    playTick(1);
    CHECK(engine.modulation().motion[0] == Approx(0.5).margin(0.001));
    bool between = false;
    for (int i = 0; i < midi.count; ++i) {
        const auto& event = midi.events[static_cast<std::size_t>(i)];
        if ((event.data[0] & 0xf0u) == 0xb0u && event.data[1] == 74)
            between = event.data[2] > 64 && event.data[2] < 127;
    }
    CHECK(between);
    for (int n = 2; n <= 5; ++n)
        playTick(n);
    CHECK(engine.modulation().motion[0] == Approx(-1.0).margin(0.001));
}

TEST_CASE("A Motion modulator routed to Density moves it per block, as reported", "[engine][mod]") {
    Engine engine;
    engine.prepare(kSr, kBlock);
    engine.setGroove(GrooveState(busyBank()));
    ModRoutes routes{};
    routes[0] = {ModSource::motion1, destOf(ParamId::density), 0.5f, {}};
    engine.setRoutes(routes);
    Params p;
    p[ParamId::density] = 0.5f;
    p[motionParam(0, MotionField::shape)] = 2.0f; // Ramp up over a bar: -1 .. 1
    MidiEventBuffer midi;
    engine.process(p, {120.0, 1.0, true}, midi, nullptr, nullptr, kBlock); // a quarter in: the ramp at -0.5
    const double send = engine.modulation().motion[0];
    CHECK(engine.modulation().played[ParamId::density] == Approx(std::clamp(0.5 + 0.5 * send, 0.0, 1.0)).margin(1e-6));
    CHECK(engine.position().density == Approx(engine.modulation().played[ParamId::density]));
}

TEST_CASE("A Motion modulator sends a CC only when it is told to, and it ends at depth 0", "[engine][mod]") {
    Engine engine;
    engine.prepare(kSr, kBlock);
    Params p;
    MidiEventBuffer midi;
    double ppq = 0.0;
    // The CC values of the next `beats` beats, on one transport that keeps rolling.
    const auto next = [&](const Params& params, double beats) {
        std::vector<int> values;
        for (const double end = ppq + beats; ppq < end; ppq += 120.0 / 60.0 / kSr * kBlock) {
            engine.process(params, {120.0, ppq, true}, midi, nullptr, nullptr, kBlock);
            for (int i = 0; i < midi.count; ++i) {
                const auto& ev = midi.events[static_cast<std::size_t>(i)];
                if ((ev.data[0] & 0xF0u) != 0xB0u)
                    continue;
                CHECK(ev.data[1] == 74);
                values.push_back(ev.data[2]);
            }
        }
        return values;
    };
    CHECK(next(p, 4.0).empty()); // Send: Off
    p[motionParam(0, MotionField::send)] = static_cast<float>(MotionSend::cc74);
    p[motionParam(0, MotionField::shape)] = 2.0f; // Ramp up over a bar: at 95 on beat 3
    p[motionParam(0, MotionField::depth)] = 1.0f;
    const auto moving = next(p, 3.0);
    REQUIRE(moving.size() > 32);
    REQUIRE(moving.back() > 90);
    // Depth 0 is the middle of the CC: one message takes the instrument there, then the modulator is silent.
    p[motionParam(0, MotionField::depth)] = 0.0f;
    CHECK(next(p, 4.0) == std::vector<int>{64});
    CHECK(next(p, 4.0).empty());
}

TEST_CASE("The pitch bend a Motion modulator sent goes back to centre, once, when it stops", "[engine][mod]") {
    Engine engine;
    engine.prepare(kSr, kBlock);
    MidiEventBuffer midi;
    const auto bends = [&midi] {
        std::vector<int> values;
        for (int i = 0; i < midi.count; ++i) {
            const auto& ev = midi.events[static_cast<std::size_t>(i)];
            if ((ev.data[0] & 0xF0u) == 0xE0u)
                values.push_back(ev.data[1] | (ev.data[2] << 7));
        }
        return values;
    };
    const auto run = [&](const Params& params, double from, bool playing) {
        std::vector<int> all;
        for (int block = 0; block < 16; ++block) {
            const double ppq = playing ? from + static_cast<double>(block) * 120.0 / 60.0 / kSr * kBlock : from;
            engine.process(params, {120.0, ppq, playing}, midi, nullptr, nullptr, kBlock);
            const auto now = bends();
            all.insert(all.end(), now.begin(), now.end());
        }
        return all;
    };
    Params bent;
    bent[motionParam(0, MotionField::send)] = static_cast<float>(MotionSend::pitchBend);
    bent[motionParam(0, MotionField::shape)] = 2.0f; // Ramp up over a bar: at rest on beat 2, up from there
    bent[motionParam(0, MotionField::depth)] = 1.0f;
    const std::vector<int> centredOnce{8192};

    // Nothing bent: nothing to bring back.
    CHECK(run(Params{}, 0.0, true).empty());
    CHECK(run(Params{}, 0.2, false).empty());
    engine.releaseAll(midi);
    CHECK(bends().empty());

    const auto bending = run(bent, 3.0, true);
    REQUIRE_FALSE(bending.empty());
    REQUIRE(bending.back() > 8192 + 600);
    const double next = 3.0 + 16.0 * 120.0 / 60.0 / kSr * kBlock;

    SECTION("The transport stops") {
        CHECK(run(bent, next, false) == centredOnce);
        CHECK(run(bent, next, true).front() > 8192 + 600); // and bends again when it plays
    }
    SECTION("Send goes off") {
        Params off = bent;
        off[motionParam(0, MotionField::send)] = static_cast<float>(MotionSend::off);
        CHECK(run(off, next, true) == centredOnce);
        CHECK(run(off, next, false).empty());
    }
    SECTION("Cutline is bypassed") {
        engine.releaseAll(midi);
        CHECK(bends() == centredOnce);
        engine.releaseAll(midi);
        CHECK(bends().empty());
    }
    SECTION("The transport goes back before beat 0") { CHECK(run(bent, -2.0, true) == centredOnce); }
    SECTION("The transport jumps to where the modulator is at rest") {
        const auto after = run(bent, 2.0, true);
        REQUIRE_FALSE(after.empty());
        CHECK(std::abs(after.front() - 8192) < 16);
    }
    SECTION("The engine is reset") {
        engine.reset();
        CHECK(run(bent, 0.0, false) == centredOnce);
    }
}

TEST_CASE("A struck lane sends its note at once and lets go 120 ms later, transport stopped", "[engine][mod]") {
    Engine engine;
    engine.prepare(kSr, kBlock);
    Params p;
    p[ParamId::noteMap] = static_cast<float>(NoteMap::liveRack);
    engine.strikeLane(1, 100); // snare: 38 in the Live Rack / GM map
    MidiEventBuffer midi;
    std::vector<float> l(kBlock), r(kBlock);
    engine.process(p, {120.0, 0.0, false}, midi, l.data(), r.data(), kBlock);
    REQUIRE(midi.count >= 1);
    CHECK(midi.events[0].isNoteOn());
    CHECK(midi.events[0].sampleOffset == 0);
    CHECK(midi.events[0].data[1] == 38);
    CHECK(midi.events[0].data[2] == 100);
    float peak = 0.0f;
    for (const float s : l)
        peak = std::max(peak, std::abs(s));
    CHECK(peak > 0.0f); // the audition kit sounds it (Audition is on by default)
    std::int64_t offAt = -1;
    for (int block = 1; block < 100 && offAt < 0; ++block) {
        engine.process(p, {120.0, 0.0, false}, midi, nullptr, nullptr, kBlock);
        for (int i = 0; i < midi.count; ++i)
            if (!midi.events[static_cast<std::size_t>(i)].isNoteOn() &&
                (midi.events[static_cast<std::size_t>(i)].data[0] & 0xF0u) == 0x80u)
                offAt =
                    static_cast<std::int64_t>(block) * kBlock + midi.events[static_cast<std::size_t>(i)].sampleOffset;
    }
    CHECK(offAt == std::llround(0.12 * kSr));
}

TEST_CASE("The WAV drag-out is the clip exactly, as a loop", "[engine][render]") {
    RenderRequest request;
    request.bank = busyBank();
    request.bpm = 172.0;
    const auto loop = renderLoop(request);
    const double beats = clipBeats(request.params, request.bank);
    CHECK(beats == Approx(8.0));
    CHECK(loop.size() == static_cast<std::size_t>(std::llround(beats * 60.0 / 172.0 * 48000.0)) * 2u);
    float peak = 0.0f;
    for (const float s : loop)
        peak = std::max(peak, std::abs(s));
    CHECK(peak > 0.01f);
}

TEST_CASE("A rendered clip is what the kit plays with the mod wheel and the pitch bend where they are",
          "[engine][render]") {
    RenderRequest request;
    request.bank = busyBank();
    request.bpm = 120.0;
    request.routes[0] = {ModSource::modWheel, destOf(voiceParam(0, kit::Field::pitch)), 0.5f, {}};
    request.routes[1] = {ModSource::pitchBend, destOf(voiceParam(4, kit::Field::level)), 0.5f, {}};
    const auto rest = renderAudio(request, 4.0);
    request.controls = {.modWheel = 1.0, .pitchBend = -1.0};
    const auto clip = renderAudio(request, 4.0);
    REQUIRE(clip.size() == rest.size());
    CHECK_FALSE(std::equal(clip.begin(), clip.end(), rest.begin()));

    Engine engine;
    engine.prepare(kSr, 64);
    engine.setGroove(GrooveState(request.bank));
    engine.setRoutes(request.routes);
    engine.inputModWheel(127);
    engine.inputPitchBend(0);
    MidiEventBuffer midi;
    std::array<float, 64> l{}, r{};
    double worst = 0.0;
    for (std::size_t done = 0; done < clip.size() / 2; done += 64) {
        engine.process(request.params, {120.0, static_cast<double>(done) * 2.0 / kSr, true}, midi, l.data(), r.data(),
                       64);
        for (std::size_t i = 0; i < 64 && done + i < clip.size() / 2; ++i)
            worst = std::max({worst, std::abs(static_cast<double>(clip[(done + i) * 2] - l[i])),
                              std::abs(static_cast<double>(clip[(done + i) * 2 + 1] - r[i]))});
    }
    CHECK(worst == 0.0);
}

TEST_CASE("The clip loops over the fill's cycle: the pattern and the fill schedule both come round",
          "[engine][render]") {
    GrooveBank bank = busyBank(); // two bars
    Params p;
    CHECK(clipBars(p, bank) == 2);
    p[ParamId::fillEvery] = 2.0f; // every 4 bars
    CHECK(clipBars(p, bank) == 4);
    p[ParamId::seqRate] = 2.0f; // 2x: the same bars in half the beats
    CHECK(clipBeats(p, bank) == Approx(8.0));
    bank.scenes[0].bars = 4;
    p[ParamId::fillEvery] = 1.0f; // every 2 bars inside 4: the pattern's own
    CHECK(clipBars(p, bank) == 4);
    p[ParamId::fillEvery] = 3.0f; // every 8
    CHECK(clipBars(p, bank) == 8);
    p[ParamId::engineMode] = static_cast<float>(EngineMode::slicer); // the slicer has no fills
    CHECK(clipBars(p, bank) == 4);
}

TEST_CASE("Scrubbing: after any jump, every note sent is one the pattern has at that beat, and none hangs",
          "[engine][host]") {
    const GrooveBank bank = busyBank();
    Params p;
    p[ParamId::density] = 1.0f;
    p[ParamId::swing] = 0.35f;
    const double bpm = 140.0;
    const double beatsPerSample = bpm / 60.0 / kSr;
    // The pattern's note-ons over 16 bars, played straight through: what each beat should hold.
    Engine steady;
    steady.prepare(kSr, kBlock);
    steady.setGroove(GrooveState(bank));
    const auto reference = play(steady, p, bpm, 16);
    std::vector<std::pair<std::int64_t, int>> expected;
    for (const auto& n : reference)
        expected.emplace_back(n.sample, n.note);
    std::sort(expected.begin(), expected.end());

    Engine engine;
    engine.prepare(kSr, kBlock);
    engine.setGroove(GrooveState(bank));
    MidiEventBuffer midi;
    std::array<int, 128> sounding{};
    std::uint32_t seed = 12345u;
    const auto next = [&seed] {
        seed = seed * 1664525u + 1013904223u;
        return seed;
    };
    std::int64_t at = 0;
    for (int block = 0; block < 4000; ++block) {
        // Mostly play on; now and then jump anywhere in the 16 bars, forwards or back.
        if (next() % 23u == 0u)
            at =
                static_cast<std::int64_t>(next() % static_cast<std::uint32_t>(60.0 / beatsPerSample)) / kBlock * kBlock;
        engine.process(p, {bpm, static_cast<double>(at) * beatsPerSample, true}, midi, nullptr, nullptr, kBlock);
        for (int i = 0; i < midi.count; ++i) {
            const auto& ev = midi.events[static_cast<std::size_t>(i)];
            const int note = ev.data[1];
            if (ev.isNoteOn()) {
                ++sounding[static_cast<std::size_t>(note)];
                const std::int64_t sample = at + ev.sampleOffset;
                const auto found = std::lower_bound(expected.begin(), expected.end(), std::make_pair(sample - 1, note));
                const bool ok = std::any_of(found, std::min(found + 8, expected.end()), [&](const auto& e) {
                    return e.second == note && std::abs(e.first - sample) <= 1;
                });
                INFO("note " << note << " at sample " << sample);
                CHECK(ok);
            } else if ((ev.data[0] & 0xF0u) == 0x80u) {
                sounding[static_cast<std::size_t>(note)] = std::max(0, sounding[static_cast<std::size_t>(note)] - 1);
            }
        }
        at += kBlock;
        if (at >= static_cast<std::int64_t>(60.0 / beatsPerSample))
            at = 0;
    }
    // Stop: everything sounding ends.
    engine.process(p, {bpm, static_cast<double>(at) * beatsPerSample, false}, midi, nullptr, nullptr, kBlock);
    for (int i = 0; i < midi.count; ++i) {
        const auto& ev = midi.events[static_cast<std::size_t>(i)];
        if ((ev.data[0] & 0xF0u) == 0x80u)
            sounding[static_cast<std::size_t>(ev.data[1])] =
                std::max(0, sounding[static_cast<std::size_t>(ev.data[1])] - 1);
    }
    for (int n = 0; n < 128; ++n)
        CHECK(sounding[static_cast<std::size_t>(n)] == 0);
}
