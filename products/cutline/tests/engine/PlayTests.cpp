// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// PLAY as heard: every zone of every pad program changes what the onboard kit plays, each axis has at least three
// outcomes of its own, and every Keys mode plays the kit the way cl/keys.h says, each hit on its own sample.
#include "cl/engine.h"
#include "cl/groove_state.h"
#include "cl/keys.h"
#include "cl/pad_programs.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace cl;

namespace {

constexpr double kSr = 48000.0;
constexpr int kBlock = 128;
constexpr double kBpm = 128.0;
constexpr int kFrame = 960; // 20 ms

// Every layer, varied velocities, ghosts, an open hat and a drawn two-beat fill: something for each zone to change.
GrooveState richBeat() {
    GrooveBank bank;
    Pattern& p = bank.scenes[0];
    const auto put = [&p](int lane, int step, int velocity, Layer layer) {
        Step& s = p.lanes[static_cast<std::size_t>(lane)].steps[static_cast<std::size_t>(step)];
        s.velocity = static_cast<std::uint8_t>(velocity);
        s.layer = layer;
    };
    for (const int step : {0, 10})
        put(0, step, 118, Layer::core);
    for (const int step : {4, 12})
        put(1, step, 110, Layer::core);
    for (const int step : {3, 7, 9, 15})
        put(2, step, 52, Layer::groove);
    for (int step = 0; step < kStepsPerBar; step += 2)
        put(4, step, step % 4 == 0 ? 100 : 70, Layer::core);
    for (int step = 1; step < kStepsPerBar; step += 2)
        put(4, step, 45, Layer::detail);
    put(5, 14, 90, Layer::groove);
    put(6, 6, 80, Layer::detail);
    p.fill.beats = 2;
    for (const int step : {8, 10, 11, 13, 14, 15})
        p.fill.steps[1][static_cast<std::size_t>(step)].velocity = 100;
    p.fill.steps[0][8].velocity = 110;
    return GrooveState(bank);
}

using Shape = std::function<void(Params&)>;

// Two bars of the onboard kit at 128 BPM, the pad as `shape` sets it held from the first block.
std::vector<float> render(const Shape& shape) {
    Engine eng;
    eng.prepare(kSr, kBlock);
    eng.setGroove(richBeat());
    Params p;
    p[ParamId::audition] = 1.0f;
    p[ParamId::sceneQuantize] = static_cast<float>(Quantize::instant);
    shape(p);
    MidiEventBuffer midi;
    const double bps = kBpm / 60.0 / kSr;
    const int samples = static_cast<int>(8.0 / bps);
    std::vector<float> out(static_cast<std::size_t>(samples)), l(kBlock), r(kBlock);
    double ppq = 0.0;
    for (int at = 0; at + kBlock <= samples; at += kBlock) {
        eng.process(p, {kBpm, ppq, true}, midi, l.data(), r.data(), kBlock);
        for (int i = 0; i < kBlock; ++i)
            out[static_cast<std::size_t>(at + i)] =
                0.5f * (l[static_cast<std::size_t>(i)] + r[static_cast<std::size_t>(i)]);
        ppq += bps * kBlock;
    }
    return out;
}

Shape pad(PadProgram program, float x, float y) {
    return [=](Params& p) {
        p[ParamId::padProgram] = static_cast<float>(program);
        p[ParamId::padTouch] = 1.0f;
        p[ParamId::padX] = x;
        p[ParamId::padY] = y;
    };
}

// Each 20 ms frame's level in three bands (below ~200 Hz, all, and the first difference: the top), in dB.
std::vector<std::array<double, 3>> frames(const std::vector<float>& x) {
    std::vector<std::array<double, 3>> out;
    const double a = std::exp(-2.0 * 3.14159265358979 * 200.0 / kSr);
    double low1 = 0.0, low2 = 0.0, last = 0.0;
    for (std::size_t at = 0; at + kFrame <= x.size(); at += kFrame) {
        std::array<double, 3> e{};
        for (std::size_t i = at; i < at + kFrame; ++i) {
            const double v = static_cast<double>(x[i]);
            low1 = v + (low1 - v) * a;
            low2 = low1 + (low2 - low1) * a;
            e[0] += low2 * low2;
            e[1] += v * v;
            e[2] += (v - last) * (v - last);
            last = v;
        }
        for (auto& b : e)
            b = 10.0 * std::log10(b / kFrame + 1.0e-12);
        out.push_back(e);
    }
    return out;
}

// The share of the frames where either plays (above -70 dB) in which some band moves by more than 1.5 dB.
double difference(const std::vector<float>& a, const std::vector<float>& b) {
    const auto fa = frames(a), fb = frames(b);
    int active = 0, moved = 0;
    for (std::size_t i = 0; i < std::min(fa.size(), fb.size()); ++i) {
        if (std::max(fa[i][1], fb[i][1]) < -70.0)
            continue;
        ++active;
        bool m = false;
        for (std::size_t band = 0; band < 3; ++band)
            m = m || std::abs(std::max(fa[i][band], -90.0) - std::max(fb[i][band], -90.0)) > 1.5;
        moved += m ? 1 : 0;
    }
    return active > 0 ? static_cast<double>(moved) / active : 0.0;
}

constexpr double kHeard = 0.03; // a zone is heard to act when 3% of the frames that play move

// How many of `renders` sound different from each other: each joins the first earlier one it is not heard apart from.
int distinct(const std::vector<std::vector<float>>& renders) {
    std::vector<std::size_t> heads;
    for (std::size_t i = 0; i < renders.size(); ++i) {
        bool same = false;
        for (const auto h : heads)
            same = same || difference(renders[i], renders[h]) < kHeard;
        if (!same)
            heads.push_back(i);
    }
    return static_cast<int>(heads.size());
}

const char* programName(PadProgram p) { return spec(ParamId::padProgram).choices[static_cast<std::size_t>(p)].data(); }

// The first sample that is not silence at or after `from`. A hit starts on a zero crossing, so it shows on the
// sample it starts or the next.
int onset(const std::vector<float>& x, int from = 0) {
    for (int i = std::max(0, from); i < static_cast<int>(x.size()); ++i)
        if (std::abs(x[static_cast<std::size_t>(i)]) > 1.0e-7f)
            return i;
    return -1;
}

bool startsAt(int heard, int at) { return heard == at || heard == at + 1; }

// Plays notes into a stopped engine in Drums mode and returns `blocks` blocks of the kit. `notes` are (block, offset,
// note, velocity) with velocity 0 a note-off.
struct KeyNote {
    int block = 0;
    int offset = 0;
    int note = 60;
    int velocity = 100;
};

std::vector<float> keysRender(KeysMode mode, int lane, const std::vector<KeyNote>& notes, int blocks,
                              bool playing = false, bool padMidi = false, int padMidiFrom = 0) {
    Engine eng;
    eng.prepare(kSr, kBlock);
    Params p;
    p[ParamId::audition] = 1.0f;
    p[ParamId::keysMode] = static_cast<float>(mode);
    p[ParamId::keysLane] = static_cast<float>(lane);
    GrooveBank silent;
    silent.scenes[0] = Pattern{};
    eng.setGroove(GrooveState(silent));
    MidiEventBuffer midi;
    std::vector<float> out, l(kBlock), r(kBlock);
    const double bps = kBpm / 60.0 / kSr;
    double ppq = 0.0;
    for (int b = 0; b < blocks; ++b) {
        p[ParamId::padMidi] = padMidi && b >= padMidiFrom ? 1.0f : 0.0f;
        for (const auto& n : notes)
            if (n.block == b) {
                if (n.velocity > 0)
                    eng.inputNoteOn(n.note, n.velocity, ppq, n.offset);
                else
                    eng.inputNoteOff(n.note, ppq, n.offset);
            }
        eng.process(p, {kBpm, ppq, playing}, midi, l.data(), r.data(), kBlock);
        for (int i = 0; i < kBlock; ++i)
            out.push_back(l[static_cast<std::size_t>(i)] + r[static_cast<std::size_t>(i)]);
        ppq += bps * kBlock;
    }
    return out;
}

// Onsets, to the millisecond: the 1 ms windows whose level rises 9 dB above the quietest of the three before, above
// -45 dB. One onset per hit: a rise within 4 ms of the last is the same hit.
std::vector<int> onsets(const std::vector<float>& x) {
    constexpr int kWindow = 48;
    std::vector<double> db;
    for (std::size_t at = 0; at + kWindow <= x.size(); at += kWindow) {
        double e = 0.0;
        for (std::size_t i = at; i < at + kWindow; ++i)
            e += static_cast<double>(x[i]) * x[i];
        db.push_back(10.0 * std::log10(e / kWindow + 1.0e-14));
    }
    std::vector<int> out;
    for (std::size_t k = 0; k < db.size(); ++k) {
        double before = -140.0;
        if (k > 0) {
            before = db[k - 1];
            for (std::size_t j = (k >= 3 ? k - 3 : 0); j < k; ++j)
                before = std::min(before, db[j]);
        }
        if (db[k] > -45.0 && db[k] - before > 9.0) {
            const int at = static_cast<int>(k) * kWindow;
            if (out.empty() || at - out.back() > 4 * kWindow)
                out.push_back(at);
        }
    }
    return out;
}

} // namespace

TEST_CASE("Every zone of every PLAY program changes what the kit plays, with three outcomes along each axis",
          "[engine][pads][play]") {
    const auto reference = render([](Params&) {});
    constexpr std::array<float, 4> xs{0.125f, 0.375f, 0.625f, 0.875f};
    constexpr std::array<float, 5> ys{0.1f, 0.3f, 0.5f, 0.7f, 0.9f};
    for (int prog = 0; prog < kPerfPadCount; ++prog) {
        const auto program = static_cast<PadProgram>(prog);
        std::vector<std::vector<float>> grid;
        for (const float y : ys)
            for (const float x : xs) {
                grid.push_back(render(pad(program, x, y)));
                const double d = difference(grid.back(), reference);
                INFO(programName(program) << " at X " << x << ", Y " << y << ": " << d * 100.0
                                          << "% of frames move against the pattern without the pad");
                CHECK(d >= kHeard);
            }
        // Along X at the middle row, and along Y in the column where the program's Y is not silenced (Drop's
        // second quarter keeps the kick, which the DJ filter then shapes).
        std::vector<std::vector<float>> row, column;
        for (std::size_t xi = 0; xi < xs.size(); ++xi)
            row.push_back(grid[2 * xs.size() + xi]);
        for (std::size_t yi = 0; yi < ys.size(); ++yi)
            column.push_back(grid[yi * xs.size() + 1]);
        INFO(programName(program));
        CHECK(distinct(row) >= 3);
        CHECK(distinct(column) >= 3);
    }
}

TEST_CASE("A kit hit starts on its own sample, not at the top of its block", "[engine][kit][keys]") {
    for (const int offset : {0, 37, 101}) {
        const auto out = keysRender(KeysMode::lanes, 0, {{2, offset, 36, 120}}, 6);
        INFO("note at sample " << offset << " of block 2");
        CHECK(startsAt(onset(out), 2 * kBlock + offset));
    }
}

TEST_CASE("Lanes plays the lane whose note is played; Off plays nothing; Pad MIDI keeps C4 to F4", "[engine][keys]") {
    const auto snare = keysRender(KeysMode::lanes, 0, {{0, 0, 38, 110}}, 40);
    const auto off = keysRender(KeysMode::off, 0, {{0, 0, 38, 110}}, 40);
    const auto stranger = keysRender(KeysMode::lanes, 0, {{0, 0, 90, 110}}, 40);
    CHECK(startsAt(onset(snare), 0));
    CHECK(onset(off) == -1);
    CHECK(onset(stranger) == -1);
    CHECK(startsAt(onset(keysRender(KeysMode::pitch, 0, {{0, 0, 61, 110}}, 8)), 0));
    CHECK(onset(keysRender(KeysMode::pitch, 0, {{0, 0, 61, 110}}, 8, false, true)) == -1);
}

TEST_CASE("Pitch plays the Keys lane a semitone a key from middle C", "[engine][keys]") {
    // The kick's body, its sweep settled: zero crossings from 100 to 300 ms.
    const auto crossings = [](const std::vector<float>& x) {
        int n = 0;
        for (std::size_t i = 4800; i < 14400; ++i)
            n += (x[i - 1] < 0.0f) != (x[i] < 0.0f) ? 1 : 0;
        return n;
    };
    const int c = crossings(keysRender(KeysMode::pitch, 0, {{0, 0, 60, 110}}, 120));
    const int octave = crossings(keysRender(KeysMode::pitch, 0, {{0, 0, 72, 110}}, 120));
    INFO("C4 " << c << " crossings, C5 " << octave);
    CHECK(static_cast<double>(octave) / c == Catch::Approx(2.0).margin(0.25));
}

TEST_CASE("RND: each key its own variation, the same every time; middle C as set", "[engine][keys]") {
    const auto asSet = keysRender(KeysMode::pitch, 1, {{0, 0, 60, 110}}, 60);
    const auto middle = keysRender(KeysMode::rnd, 1, {{0, 0, 60, 110}}, 60);
    const auto d4 = keysRender(KeysMode::rnd, 1, {{0, 0, 62, 110}}, 60);
    const auto again = keysRender(KeysMode::rnd, 1, {{0, 0, 62, 110}}, 60);
    const auto e4 = keysRender(KeysMode::rnd, 1, {{0, 0, 64, 110}}, 60);
    CHECK(difference(middle, asSet) < kHeard);
    CHECK(difference(d4, again) < kHeard);
    CHECK(difference(d4, middle) >= kHeard);
    CHECK(difference(e4, d4) >= kHeard);
}

TEST_CASE("Roll rolls the Keys lane at the key's rate while held, and stops on its note-off", "[engine][keys]") {
    // C rolls quarter notes, E sixteenths: at 128 BPM a sixteenth is 5625 samples.
    const int blocks = 400; // 1.07 s
    const auto e = keysRender(KeysMode::roll, 4, {{0, 0, 64, 100}}, blocks);
    const auto hits = onsets(e);
    REQUIRE(hits.size() >= 8);
    for (std::size_t i = 1; i < 8; ++i)
        CHECK(hits[i] - hits[i - 1] == Catch::Approx(5625).margin(48));
    const auto released = keysRender(KeysMode::roll, 4, {{0, 0, 64, 100}, {100, 0, 64, 0}}, blocks);
    const auto stopped = onsets(released);
    REQUIRE(!stopped.empty());
    CHECK(stopped.back() < 100 * kBlock);
    CHECK(keys::rollBeats(60) == Catch::Approx(1.0));
    CHECK(keys::rollBeats(64) == Catch::Approx(0.25));
}

TEST_CASE("Pad MIDI turned on under a held Roll key makes it a pad, and its roll ends", "[engine][keys]") {
    const auto rolled = onsets(keysRender(KeysMode::roll, 4, {{0, 0, 64, 100}}, 400));
    REQUIRE(rolled.back() > 300 * kBlock);
    const auto turned =
        onsets(keysRender(KeysMode::roll, 4, {{0, 0, 64, 100}, {200, 0, 64, 0}}, 400, false, true, 100));
    REQUIRE(!turned.empty());
    CHECK(turned.back() < 100 * kBlock);
    // Every other key still rolls, and still ends with its note-off.
    const auto other = onsets(keysRender(KeysMode::roll, 4, {{0, 0, 72, 100}, {200, 0, 72, 0}}, 400, false, true, 100));
    REQUIRE(!other.empty());
    CHECK(other.back() > 110 * kBlock);
    CHECK(other.back() < 200 * kBlock);
}

TEST_CASE("A Roll key's note-off ends its roll even when the block's notes overflow", "[engine][keys]") {
    std::vector<KeyNote> notes{{0, 0, 64, 100}};
    for (int i = 0; i < 70; ++i)
        notes.push_back({50, i, 30, 100});
    notes.push_back({50, 100, 64, 0});
    notes.push_back({60, 0, 30, 0});
    const auto hits = onsets(keysRender(KeysMode::roll, 4, notes, 200));
    REQUIRE(!hits.empty());
    CHECK(hits.back() < 62 * kBlock);
}

// A Roll key released partway through a block keeps the hits due before its release: the rhythm is the same whatever
// the host's buffer size. B rolls in 1/128T, a hit every 469 samples at 128 BPM.
TEST_CASE("A Roll key released mid-block keeps the hits due before its release", "[engine][keys]") {
    const auto render = [](int block, int releaseAt) {
        Engine eng;
        eng.prepare(kSr, block);
        Params p;
        p[ParamId::audition] = 1.0f;
        p[ParamId::keysMode] = static_cast<float>(KeysMode::roll);
        p[ParamId::keysLane] = 4.0f;
        GrooveBank silent;
        silent.scenes[0] = Pattern{};
        eng.setGroove(GrooveState(silent));
        MidiEventBuffer midi;
        std::vector<float> out, l(static_cast<std::size_t>(block)), r(static_cast<std::size_t>(block));
        for (int at = 0; at < 16 * 1024; at += block) {
            if (at == 0)
                eng.inputNoteOn(71, 100, 0.0, 0);
            if (releaseAt >= at && releaseAt < at + block)
                eng.inputNoteOff(71, 0.0, releaseAt - at);
            eng.process(p, {kBpm, 0.0, false}, midi, l.data(), r.data(), block);
            for (int i = 0; i < block; ++i)
                out.push_back(l[static_cast<std::size_t>(i)] + r[static_cast<std::size_t>(i)]);
        }
        return out;
    };
    const auto late = onsets(render(1024, 4 * 1024 + 1000));
    const auto early = onsets(render(1024, 4 * 1024));
    const auto small = onsets(render(64, 4 * 1024 + 1000));
    INFO("released at the block's start: " << early.size() << " hits; 1000 samples in: " << late.size()
                                           << "; the same release in 64-sample blocks: " << small.size());
    CHECK(late.size() == early.size() + 2); // the hits at 4219 and 4688 come before a release at 5096
    REQUIRE(small.size() == late.size());
    for (std::size_t i = 0; i < late.size(); ++i)
        CHECK(std::abs(small[i] - late[i]) <= 48);
}

TEST_CASE("Notes played in while bypassed do not sound when Cutline comes back", "[engine][keys]") {
    Engine eng;
    eng.prepare(kSr, kBlock);
    Params p;
    p[ParamId::audition] = 1.0f;
    p[ParamId::keysMode] = static_cast<float>(KeysMode::roll);
    p[ParamId::keysLane] = 4.0f;
    GrooveBank silent;
    silent.scenes[0] = Pattern{};
    eng.setGroove(GrooveState(silent));
    MidiEventBuffer midi;
    eng.inputNoteOn(64, 100, 0.0, 0);
    eng.inputNoteOn(36, 100, 0.0, 10);
    eng.releaseAll(midi); // a bypassed block
    std::vector<float> l(kBlock), r(kBlock);
    double peak = 0.0;
    for (int b = 0; b < 100; ++b) {
        eng.process(p, {kBpm, 0.0, false}, midi, l.data(), r.data(), kBlock);
        for (const float x : l)
            peak = std::max(peak, static_cast<double>(std::abs(x)));
    }
    CHECK(peak == 0.0);
}

TEST_CASE("Flam plays a softer grace hit, then the hit at the key's spacing", "[engine][keys]") {
    // The grace alone is the Keys lane as set at 55% of the velocity; the flam plays exactly that until its second hit.
    const int grace = static_cast<int>(std::lround(120 * keys::kFlamGrace));
    const auto alone = keysRender(KeysMode::pitch, 0, {{0, 0, 60, grace}}, 40);
    for (const int note : {60, 66, 71}) {
        const auto out = keysRender(KeysMode::flam, 0, {{0, 0, note, 120}}, 40);
        std::vector<float> second(out.size());
        for (std::size_t i = 0; i < out.size(); ++i)
            second[i] = out[i] - alone[i];
        const int spacing = static_cast<int>(std::lround(keys::flamMs(note) * 1.0e-3 * kSr));
        INFO("key " << note << ": spacing " << spacing << " samples");
        CHECK(startsAt(onset(out), 0));
        CHECK(startsAt(onset(second), spacing));
    }
}
