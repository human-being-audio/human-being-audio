// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor's pictures are what plays. Each test computes what a picture draws, with the editor's own functions and
// the values the editor resolves with (Model::playedParams: the routes applied as the engine reads them), and plays
// the same preset through the engine, then compares them.
#include "fake_model.h"
#include "grid_edit.h"

#include "cl/engine.h"
#include "cl/groove_state.h"
#include "cl/hits.h"
#include "cl/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

using namespace cl;
namespace grid = cl::ui::grid;
using Catch::Approx;

namespace {

constexpr double kSr = 48000.0;
constexpr int kBlock = 128;

std::vector<std::string> drumPresets() {
    std::vector<std::string> out;
    for (const auto& entry : std::filesystem::directory_iterator(CL_PRESETS_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        std::ostringstream ss;
        ss << in.rdbuf();
        const auto preset = parsePreset(ss.str());
        if (preset && preset->params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::drum))
            out.push_back(entry.path().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

struct Note {
    double beat = 0.0;
    int note = 0;
    int velocity = 0;
};

// The engine's note-ons from half a beat before the timeline (so bar 1's own early hits, a flam's grace or an early
// nudge on its first step, play as they do when the host starts in pre-roll) to the end of `bars` bars, in beats.
constexpr double kFrom = -0.5;
std::vector<Note> enginePlays(const Params& params, const ModRoutes& routes, const MotionCurves& curves,
                              const GrooveBank& bank, double bpm, double beats) {
    Engine engine;
    engine.prepare(kSr, kBlock);
    engine.setGroove(GrooveState(bank));
    engine.setRoutes(routes);
    engine.setMotionCurves(curves);
    MidiEventBuffer midi;
    std::vector<Note> out;
    const double beatsPerSample = bpm / 60.0 / kSr;
    const auto start = static_cast<std::int64_t>(std::llround(kFrom / beatsPerSample));
    // Up to the sample before `beats`: a hit on the window's end, which the engine plays on the sample under it, is
    // the next window's.
    const auto total = static_cast<std::int64_t>(std::floor(beats / beatsPerSample));
    for (std::int64_t done = start; done < total; done += kBlock) {
        const int n = static_cast<int>(std::min<std::int64_t>(kBlock, total - done));
        engine.process(params, {bpm, static_cast<double>(done) * beatsPerSample, true}, midi, nullptr, nullptr, n);
        for (int i = 0; i < midi.count; ++i) {
            const auto& ev = midi.events[static_cast<std::size_t>(i)];
            if (ev.isNoteOn())
                out.push_back({static_cast<double>(done + ev.sampleOffset) * beatsPerSample, ev.data[1], ev.data[2]});
        }
    }
    return out;
}

} // namespace

TEST_CASE("Every hit the grid draws is a note the engine plays, at its time and its velocity", "[ui][truth]") {
    const auto files = drumPresets();
    REQUIRE(files.size() >= 10);
    // Each preset as built; with a macro of the test's own moved part way (routed to Density, Velocity, Swing and
    // Shift); and at Rate 2x and 0.5x with a fill every 2 bars.
    enum class Variant { rest, macro, fast, slow };
    for (const auto& file : files) {
        for (const Variant variant : {Variant::rest, Variant::macro, Variant::fast, Variant::slow}) {
            INFO(file << " variant " << static_cast<int>(variant));
            ui::FakeModel model;
            REQUIRE(model.loadFile(file));
            // At rest the preset's own routes stay (they change nothing).
            if (variant == Variant::macro) {
                for (int slot = 0; slot < kModSlotCount; ++slot)
                    model.setModRoute(slot, ModRoute{});
                model.setModRoute(15, {macroSource(7), destOf(ParamId::density), 0.4f, {}});
                model.setModRoute(14, {macroSource(7), destOf(ParamId::velocity), -0.3f, {}});
                model.setModRoute(13, {macroSource(7), destOf(ParamId::swing), 0.5f, {}});
                model.setModRoute(12, {macroSource(7), destOf(ParamId::shiftMs), 0.4f, {}});
                model.set(macroParam(7), 0.6f);
            }
            if (variant == Variant::fast || variant == Variant::slow) {
                model.set(ParamId::seqRate, variant == Variant::fast ? 2.0f : 0.0f);
                model.set(ParamId::fillEvery, 1.0f); // every 2 bars
            }
            model.refreshVisuals();
            const Params played = model.playedParams();
            const int scene = played.choice(ParamId::scene);
            const GrooveState& groove = model.groove();
            const Pattern& pattern = groove.bank.scenes[static_cast<std::size_t>(scene)];
            const double bpm = model.visuals().bpm;
            const double rate = kSeqRateMultipliers[static_cast<std::size_t>(played.choice(ParamId::seqRate))];
            const int every = kFillEveryBars[static_cast<std::size_t>(played.choice(ParamId::fillEvery))];
            const NoteMap map = static_cast<NoteMap>(played.choice(ParamId::noteMap));

            // What the grid draws: every bar of the scene, resolved and timed as the stage does it (and its fill on
            // the bars the schedule fills, as the fill view does), over the pattern or the fill's cycle.
            const grid::View view = grid::resolveView(groove, scene, played[ParamId::density],
                                                      played[ParamId::dynamics], -1, played[ParamId::velocity]);
            const int bars = every > 0 ? std::max(view.bars, every) : view.bars;
            REQUIRE(bars % view.bars == 0);
            const HitTiming timing = grid::tickTimingAtRate(played[ParamId::swing], bpm, rate);
            const double from = kFrom * rate; // the pre-roll, in pattern beats
            // The engine merges two hits of one note on one sample into the louder: so does this.
            std::map<std::pair<std::int64_t, int>, int> drawn;
            const double samplesPerBeat = kSr * 60.0 / bpm / rate; // per pattern beat
            // Bar `bars` is the loop's next bar 1: its early hits play before the window ends.
            for (int bar = 0; bar <= bars; ++bar) {
                const int inPattern = bar % view.bars;
                const grid::View filled =
                    fillScheduled(bar, every)
                        ? grid::resolveView(groove, scene, played[ParamId::density], played[ParamId::dynamics],
                                            inPattern, played[ParamId::velocity])
                        : view;
                const ResolvedBar& resolved = filled.bar[static_cast<std::size_t>(inPattern)];
                grid::BarTicks ticks{};
                grid::barTicks(pattern, resolved, timing, ticks, grid::shiftBeatsOf(played[ParamId::shiftMs], timing));
                for (int lane = 0; lane < kDrumLaneCount; ++lane) {
                    const int note =
                        effectiveLaneMidiNote(map, lane, pattern.lanes[static_cast<std::size_t>(lane)].midiNote);
                    for (int step = 0; step < kStepsPerBar; ++step) {
                        const auto& cell = ticks[static_cast<std::size_t>(lane)][static_cast<std::size_t>(step)];
                        const auto& r = resolved.lanes[static_cast<std::size_t>(lane)][static_cast<std::size_t>(step)];
                        for (int i = 0; i < cell.count; ++i) {
                            const auto& tick = cell.ticks[static_cast<std::size_t>(i)];
                            const double beat =
                                static_cast<double>(bar) * 4.0 + static_cast<double>(step) * 0.25 + tick.beats;
                            const int velocity =
                                tick.grace ? std::max(1, static_cast<int>(r.velocity) - kFlamVelocityDrop) : r.velocity;
                            // Bar 1's early hits play in pre-roll; the next loop's, before the window ends.
                            if (beat < from || beat >= static_cast<double>(bars) * 4.0)
                                continue;
                            const auto key = std::make_pair(std::llround(beat * samplesPerBeat), note);
                            drawn[key] = std::max(drawn[key], velocity);
                        }
                    }
                }
            }
            const auto plays = enginePlays(model.setParams(), model.routes(), model.motionCurves(), groove.bank, bpm,
                                           static_cast<double>(bars) * 4.0 / rate);
            REQUIRE(plays.size() == drawn.size());
            std::vector<std::tuple<std::int64_t, int, int>> a, b;
            for (const auto& [key, velocity] : drawn)
                a.emplace_back(key.first, key.second, velocity);
            for (const auto& n : plays)
                b.emplace_back(std::llround(n.beat * kSr * 60.0 / bpm), n.note, n.velocity);
            std::sort(a.begin(), a.end());
            std::sort(b.begin(), b.end());
            for (std::size_t i = 0; i < a.size(); ++i) {
                INFO("hit " << i);
                CHECK(std::abs(std::get<0>(a[i]) - std::get<0>(b[i])) <= 1); // within one sample
                CHECK(std::get<1>(a[i]) == std::get<1>(b[i]));
                CHECK(std::get<2>(a[i]) == std::get<2>(b[i]));
            }
        }
    }
}

TEST_CASE("The Density picture counts the notes the engine plays at every Density", "[ui][truth]") {
    for (const auto& file : drumPresets()) {
        INFO(file);
        ui::FakeModel model;
        REQUIRE(model.loadFile(file));
        const Params set = model.setParams();
        const GrooveState& groove = model.groove();
        const int scene = set.choice(ParamId::scene);
        const Pattern& pattern = groove.bank.scenes[static_cast<std::size_t>(scene)];
        const grid::Ladder ladder = grid::densityLadder(pattern, groove.maps[static_cast<std::size_t>(scene)],
                                                        set[ParamId::dynamics], set[ParamId::velocity]);
        for (const float d : {0.0f, 0.2f, 0.5f, 0.77f, 1.0f}) {
            Params p = set;
            p[ParamId::density] = d;
            p[ParamId::swing] = 0.0f; // counting, not timing: no hit may leave the bars the count covers
            GrooveBank bank = groove.bank;
            for (auto& lane : bank.scenes[static_cast<std::size_t>(scene)].lanes)
                lane.offsetMs = 0;
            for (auto& lane : bank.scenes[static_cast<std::size_t>(scene)].lanes)
                for (auto& s : lane.steps)
                    s.nudge = 0;
            const int bars = patternBars(pattern);
            // Distinct notes: lanes that share a MIDI note (Strike Body's map) merge in the engine, so count steps on
            // the Live Rack map, where every lane has its own note.
            p[ParamId::noteMap] = static_cast<float>(NoteMap::liveRack);
            for (auto& lane : bank.scenes[static_cast<std::size_t>(scene)].lanes)
                lane.midiNote = 0;
            const auto plays =
                enginePlays(p, ModRoutes{}, defaultMotionCurves(), bank, 120.0, static_cast<double>(bars) * 4.0);
            INFO("density " << d);
            CHECK(static_cast<float>(plays.size()) / static_cast<float>(bars) ==
                  Approx(grid::ladderHitsAt(ladder, d)).margin(1e-4));
        }
    }
}

TEST_CASE("While the transport runs, the editor resolves with the values the engine reports", "[ui][truth]") {
    ui::FakeModel model;
    model.setModRoute(0, {macroSource(0), destOf(ParamId::density), 0.5f, {}});
    model.setModRoute(1, {ModSource::motion1, destOf(ParamId::swing), 0.4f, {}});
    model.set(macroParam(0), 0.8f);
    model.set(ParamId::density, 0.3f);
    model.note(true);
    for (int i = 0; i < 40; ++i)
        model.refreshVisuals();
    const auto& v = model.visuals();
    REQUIRE(v.playing);
    CHECK(v.position.density == Approx(0.7f).margin(1e-5));
    CHECK(model.playedParams()[ParamId::density] == Approx(0.7f).margin(1e-5));
    CHECK(model.played(static_cast<int>(ParamId::density)) == Approx(0.7f).margin(1e-5));
}

TEST_CASE("While Motion moves Swing every block, the editor draws each bar with the Swing the bar plays",
          "[ui][truth]") {
    ui::FakeModel model;
    model.setModRoute(0, {ModSource::motion1, destOf(ParamId::swing), 0.4f, {}});
    model.set(ParamId::swing, 0.5f);
    model.note(true);
    // Bar 2 (quarters 4 to 8) with its edges left out: the Swing it reports never moves, the one routed does.
    float lo = 2.0f, hi = -1.0f, playedLo = 2.0f, playedHi = -1.0f;
    int frames = 0;
    for (int i = 0; i < 400 && model.visuals().ppq < 7.5; ++i) {
        model.refreshVisuals();
        const auto& v = model.visuals();
        if (v.ppq < 4.5)
            continue;
        ++frames;
        lo = std::min(lo, v.position.swing);
        hi = std::max(hi, v.position.swing);
        const float played = v.played[static_cast<std::size_t>(ParamId::swing)];
        playedLo = std::min(playedLo, played);
        playedHi = std::max(playedHi, played);
    }
    REQUIRE(frames > 20);
    CHECK(hi - lo < 1.0e-6f);
    CHECK(playedHi - playedLo > 0.05f);
    // The values the grid resolves with are the reported ones.
    CHECK(model.playedParams()[ParamId::swing] ==
          Approx(model.visuals().played[static_cast<std::size_t>(ParamId::swing)]));
}
