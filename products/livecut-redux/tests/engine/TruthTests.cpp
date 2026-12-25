// SPDX-License-Identifier: GPL-3.0-or-later
// Truth tests: what the editor draws of a phrase is what the engine plays. The forecast (what the editor draws
// before a block is planned) equals the Cutter's own report block for block and cut for cut; the report equals the
// cuts as they started; the output is the input read where the report says, at the gain it says; phrases and
// blocks land on the host's bars and units through loops, scrubs and tempo changes; block-time modulation is the
// same in every buffer size.
#include "TruthRig.h"

#include "engine/AllocationCounter.h"
#include "engine/LivePlayer.h"
#include "engine/Performance.h"

#include <hba/core/test/sweep.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace livecut::engine;
using namespace livecut::engine::testing;
using P = lc::ParamId;

namespace {
constexpr std::array<int, 4> kGridIndexFor{1, 3, 5, 6}; // 8, 16, 24 and 32 units a bar

enum class ReaderCase { cut, flip, tapeCycle, tapeStops };

Patch patchFor(int procedure, int gridIndex, int seed, ReaderCase reader) {
    Patch patch;
    auto& p = patch.params;
    p.set(P::procedure, static_cast<float>(procedure));
    p.set(P::grid, static_cast<float>(gridIndex));
    p.set(P::seed, static_cast<float>(seed));
    p.set(P::phraseMin, 1.0f);
    p.set(P::phraseMax, 3.0f);
    p.set(P::repeatsMax, 3.0f);
    p.set(P::pitchMin, -500.0f);
    p.set(P::pitchMax, 700.0f);
    p.set(P::ampMin, 0.5f);
    p.set(P::accent, 0.5f);
    p.set(P::gate, 0.8f);
    switch (reader) {
    case ReaderCase::cut:
        break;
    case ReaderCase::flip:
        p.set(P::procedure, static_cast<float>(lc::Procedure::flip));
        p.set(P::flipChance, 0.7f);
        break;
    case ReaderCase::tapeCycle:
        p.set(P::procedure, static_cast<float>(lc::Procedure::tape));
        p.set(P::tapeLayout, static_cast<float>(lc::TapeLayout::cycle));
        p.set(P::tapeAlternate, 1.0f);
        p.set(P::tapeStart, 0.9f);
        p.set(P::tapeEnd, 0.2f);
        break;
    case ReaderCase::tapeStops:
        p.set(P::procedure, static_cast<float>(lc::Procedure::tape));
        p.set(P::tapeLayout, static_cast<float>(lc::TapeLayout::stops));
        p.set(P::tapeDensity, 2.5f);
        break;
    }
    return patch;
}

// Flip and Tape are procedures themselves, so patchFor makes one patch of every procedure asked with their reader:
// a test plays it for the first alone.
bool samePatchAgain(int procedure, ReaderCase reader) { return reader != ReaderCase::cut && procedure != 0; }

std::int64_t framesFor(double bars, double bpm, double beatsPerBar = 4.0) {
    return static_cast<std::int64_t>(std::llround(bars * beatsPerBar * 60.0 / bpm * kTruthRate));
}

// The kinds of block a set of phrases holds, as a bit set.
std::uint32_t kindsIn(const std::vector<PlannedPhrase>& phrases) {
    std::uint32_t kinds = 0;
    for (const auto& phrase : phrases)
        for (std::size_t b = 0; b < phrase.report.blockCount; ++b)
            kinds |= 1u << static_cast<unsigned>(phrase.report.blocks[b].kind);
    return kinds;
}
constexpr std::uint32_t bit(lc::BlockKind kind) { return 1u << static_cast<unsigned>(kind); }

// Plays `bars` bars at `bpm` from bar 0 and checks every phrase the engine finished against its forecast. Returns
// the kinds of block it planned.
std::uint32_t checkForecasts(const Patch& patch, int bars, double bpm, int buffer = 512) {
    TruthRig rig(patch);
    const auto frames = static_cast<std::int64_t>(std::llround(bars * 4.0 * 60.0 / bpm * kTruthRate));
    rig.play(0.0, bpm, frames, buffer);
    REQUIRE(rig.cutter->error() == Cutter::Error::none);
    const auto& phrases = rig.finishedPhrases();
    REQUIRE(phrases.size() >= 2);
    for (const auto& phrase : phrases) {
        INFO("phrase at bar " << phrase.report.bar << ", " << phrase.report.bars << " bars, "
                              << phrase.report.blockCount << " blocks, " << phrase.report.cutCount << " cuts");
        REQUIRE(phrase.report.bars > 0);
        REQUIRE(phrase.report.blockCount > 0);
        const auto forecast = forecastPhrase(phrase.input);
        CHECK(reportDifference(phrase.report, forecast) == "");
    }
    return kindsIn(phrases);
}

// Two of the engine's own reports of the same phrase agree (the second's blocks read as forecasts, for
// reportDifference).
std::string planDifference(const lc::PhraseReport& a, lc::PhraseReport b) {
    for (std::size_t i = 0; i < b.blockCount; ++i)
        b.blocks[i].planned = 0;
    return reportDifference(a, b);
}

// The phrase report a cut that started belongs to.
const PlannedPhrase* phraseOf(const std::vector<PlannedPhrase>& phrases, const Cutter::PlayedCut& cut) {
    for (const auto& phrase : phrases)
        if (phrase.report.bar == cut.phraseBar)
            return &phrase;
    return nullptr;
}
int blockOf(const lc::PhraseReport& report, double start) {
    for (std::size_t b = 0; b < report.blockCount; ++b)
        if (report.blocks[b].start == static_cast<float>(start))
            return static_cast<int>(b);
    return -1;
}

// A Classic patch whose cuts read their source as it is: no fade beyond the engine's one-sample envelope, centred,
// unpitched, at unity, sounding whole, no accent or swing, Live mode.
Patch plainPatch(int procedure, int gridIndex, int seed) {
    Patch patch;
    auto& p = patch.params;
    p.set(P::procedure, static_cast<float>(procedure));
    p.set(P::grid, static_cast<float>(gridIndex));
    p.set(P::seed, static_cast<float>(seed));
    p.set(P::phraseMin, 1.0f);
    p.set(P::phraseMax, 3.0f);
    p.set(P::repeatsMax, 3.0f);
    p.set(P::panMin, 0.0f);
    p.set(P::panMax, 0.0f);
    p.set(P::declick, 0.0f);
    p.set(P::climb, 0.0f);    // Bounce's ratchet climbs no pitch
    p.set(P::halftime, 0.0f); // and plays no halftime bar (an octave down)
    return patch;
}

// The host's quarter notes a frame lasts, and half of it.
double beatsPerFrame(double bpm) { return bpm / 60.0 / kTruthRate; }

// Every block's first cut started within half a frame of the block's place on the host's timeline, and every phrase
// starts on a bar line (or the unit it was begun on). Returns the most frames any block was off.
double checkBlocksOnHostGrid(const TruthRig& rig, const std::vector<PlannedPhrase>& phrases) {
    auto worst = 0.0;
    std::size_t blocks = 0;
    for (const auto& cut : rig.playedCuts()) {
        if (cut.cut != 0)
            continue;
        const auto* phrase = phraseOf(phrases, cut);
        REQUIRE(phrase != nullptr);
        const auto& report = phrase->report;
        CHECK(report.startPpq == static_cast<double>(report.bar) * report.beatsPerBar);
        const auto blockPpq = report.startPpq + cut.blockStart * report.beatsPerBar / report.unitsPerBar;
        const auto frame = static_cast<std::size_t>(cut.outputFrame);
        REQUIRE(frame + 1 < rig.hostPpq.size());
        // The frame's own length on the host's timeline (a tempo change between buffers changes it).
        const auto step = rig.hostPpq[frame + 1] - rig.hostPpq[frame];
        const auto off = (rig.hostPpq[frame] - blockPpq) / step;
        INFO("block at " << cut.blockStart << " units of the phrase at bar " << cut.phraseBar << ": " << off
                         << " frames off");
        CHECK(std::abs(off) <= 0.5 + 1.0e-6);
        worst = std::max(worst, std::abs(off));
        ++blocks;
    }
    CHECK(blocks > 10);
    return worst;
}
} // namespace

TEST_CASE("The forecast is the phrase the Cutter plans, for every procedure, grid, seed and reader", "[truth]") {
    const auto procedure = GENERATE(0, 1, 2, 3, 4, 5);
    const auto grid = HBA_SWEEP(0, 1, 2, 3);
    const auto seed = HBA_SWEEP(1, 77);
    const auto reader = GENERATE(ReaderCase::cut, ReaderCase::flip, ReaderCase::tapeCycle, ReaderCase::tapeStops);
    if (samePatchAgain(procedure, reader))
        return;
    CAPTURE(procedure, kGridIndexFor[static_cast<std::size_t>(grid)], seed, static_cast<int>(reader));
    checkForecasts(patchFor(procedure, kGridIndexFor[static_cast<std::size_t>(grid)], seed, reader), 10, 150.0);
}

TEST_CASE("The forecast plans the blocks each procedure and reader names", "[truth]") {
    using K = lc::BlockKind;
    const auto kinds = [](int procedure, ReaderCase reader) {
        return checkForecasts(patchFor(procedure, 3, 5, reader), 12, 150.0);
    };
    CHECK((kinds(0, ReaderCase::cut) & bit(K::stutter)) != 0);
    CHECK((kinds(0, ReaderCase::cut) & (bit(K::repeat) | bit(K::plain))) != 0);
    CHECK((kinds(1, ReaderCase::cut) & (bit(K::roll) | bit(K::accel) | bit(K::ritard))) != 0);
    CHECK((kinds(1, ReaderCase::cut) & bit(K::slice)) != 0);
    CHECK((kinds(2, ReaderCase::cut) & bit(K::fill)) != 0);
    CHECK((kinds(2, ReaderCase::cut) & (bit(K::quaver) | bit(K::semiquaver))) != 0);
    CHECK((kinds(3, ReaderCase::cut) & (bit(K::bounce) | bit(K::straight))) != 0);
    CHECK((kinds(4, ReaderCase::cut) & bit(K::rush)) != 0);
    CHECK((kinds(4, ReaderCase::cut) & bit(K::track)) != 0);
    CHECK((kinds(5, ReaderCase::cut) & bit(K::loop)) != 0);
    CHECK(kinds(0, ReaderCase::flip) == (bit(K::track) | bit(K::plain)));
    CHECK(kinds(3, ReaderCase::tapeCycle) == bit(K::tape));
    CHECK(kinds(5, ReaderCase::tapeStops) == bit(K::tape));
}

TEST_CASE("An automated Free rate keeps the phase shared by playback and planned cuts", "[truth][motion]") {
    Patch patch;
    patch.params.set(P::mod1Mode, static_cast<float>(lc::ModMode::freeRun));
    patch.params.set(P::mod1On, 1);
    patch.params.set(P::mod1Depth, 1);
    patch.params.set(P::mod1Hz, 1);
    patch.params.set(P::mod1Shape, static_cast<float>(hba::dsp::LaneWaveform::sine));
    patch.routes = {};
    patch.routes[0] = lc::makeRoute(lc::ModSource::mod1, P::stutter, 0.9f);
    TruthRig rig(patch);
    auto& runtime = *rig.runtime;
    const auto tick = [&] { runtime.beginBlock({0.5, {0, 0.5}, {120, 4}, 12000}, *rig.cutter); };
    tick();
    const auto planned = [&](const ForecastInput& f) {
        const BlockSources in{f.params, f.routes, f.curves, f.live, f.origins};
        lc::BlockPoint point;
        point.clock.freeSec = 0.25;
        return blockParamsAt(in, point)[P::stutter];
    };
    const auto before = planned(runtime.forecastInput({}, {}));
    patch.params.set(P::mod1Hz, 2);
    runtime.setParams(patch.params);
    tick();
    CHECK(lc::modPhase(runtime.mods(), 0, runtime.clock()) == 0.25);
    CHECK(planned(runtime.forecastInput({}, {})) == before);
}

TEST_CASE("The forecast reads block-time modulation as the engine plays it: Mod 1, Phrase, Random and a macro",
          "[truth]") {
    const auto procedure = GENERATE(0, 1, 2, 3, 4, 5);
    const auto seed = HBA_SWEEP(1, 9);
    const auto grid = HBA_SWEEP(1, 3, 6);
    CAPTURE(procedure, seed, grid);
    auto patch = patchFor(procedure, grid, seed, ReaderCase::cut);
    auto& p = patch.params;
    // Mod 1: Sync, a bar's sine (the defaults). Mod 2: a four-bar rise.
    REQUIRE(p.choice(lc::modParam(0, lc::ModField::mode)) == static_cast<int>(lc::ModMode::sync));
    REQUIRE(lc::kModRateQuarters[static_cast<std::size_t>(p.choice(lc::modParam(0, lc::ModField::rate)))] == 4.0);
    p.set(P::macro2, 0.6f);
    patch.routes = {};
    patch.routes[0] = lc::makeRoute(lc::ModSource::mod1, P::stutter, 0.9f);
    patch.routes[1] = lc::makeRoute(lc::ModSource::phrase, P::warpEven, -0.8f,
                                    hba::dsp::maps::make({{0.0f, 0.0f, 0.4f, hba::dsp::Segment::line},
                                                          {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}));
    patch.routes[2] = lc::makeRoute(lc::ModSource::random, P::activity, 0.6f);
    patch.routes[3] = lc::makeRoute(lc::ModSource::macro2, P::bounce, 0.7f);
    patch.routes[4] = lc::makeRoute(lc::ModSource::mod2, P::pitchMax, 0.5f);
    patch.routes[5] = lc::makeRoute(lc::ModSource::mod1, P::rollCurve, -0.8f);
    patch.routes[6] = lc::makeRoute(lc::ModSource::random, P::phraseMax, 0.6f);
    patch.routes[7] = lc::makeRoute(lc::ModSource::mod1, P::ampMin, -0.5f);
    checkForecasts(patch, 12, 150.0);
    if (procedure == 5)
        return; // Loops draws nothing and none of these routes reach it

    // The routes move the plans: the same phrases unmodulated read otherwise.
    TruthRig rig(patch);
    rig.play(0.0, 150.0, framesFor(12, 150.0), 512);
    auto moved = false;
    for (const auto& phrase : rig.finishedPhrases()) {
        auto still = phrase.input;
        still.routes = {};
        moved = moved || reportDifference(phrase.report, forecastPhrase(still)) != "";
    }
    CHECK(moved);
}

TEST_CASE("The forecast reads moving sources into Accent, Swing and a modulator's own settings as the engine plays "
          "them",
          "[truth]") {
    const auto procedure = GENERATE(0, 1, 2, 3);
    const auto seed = HBA_SWEEP(3, 11);
    CAPTURE(procedure, seed);
    auto patch = patchFor(procedure, 3, seed, ReaderCase::cut);
    patch.routes = {};
    // Accent is read at each block's start; Swing at each phrase's; Mod 1's own phase and depth moved by Phrase,
    // Random and Mod 2 at each block's start.
    patch.routes[0] = lc::makeRoute(lc::ModSource::mod1, P::accent, 0.8f);
    patch.routes[1] = lc::makeRoute(lc::ModSource::mod2, P::swing, 0.9f);
    patch.routes[2] = lc::makeRoute(lc::ModSource::phrase, lc::modParam(0, lc::ModField::phase), 0.7f);
    patch.routes[3] = lc::makeRoute(lc::ModSource::random, lc::modParam(0, lc::ModField::phase), -0.5f);
    patch.routes[4] = lc::makeRoute(lc::ModSource::mod2, lc::modParam(0, lc::ModField::depth), -0.6f);
    patch.routes[5] = lc::makeRoute(lc::ModSource::mod1, P::stutter, 0.9f);
    patch.routes[6] = lc::makeRoute(lc::ModSource::mod1, P::warpEven, 0.8f);
    patch.routes[7] = lc::makeRoute(lc::ModSource::mod1, P::bounce, 0.7f);
    patch.routes[8] = lc::makeRoute(lc::ModSource::mod1, P::activity, 0.7f);
    checkForecasts(patch, 12, 150.0);

    // And the same in every buffer size. (Without the swing route: while a swing warp plays, the swung renderer counts
    // beats from each buffer's host position, so a fast roll's cut can start a frame either way.)
    patch.routes[1] = {};
    constexpr double bpm = 150.0;
    const auto frames = framesFor(8, bpm);
    TruthRig reference(patch);
    reference.play(0.0, bpm, frames, 2048);
    const auto expected = reference.phrases();
    REQUIRE(expected.size() >= 3);
    for (const int buffer : {64, 441}) {
        CAPTURE(buffer);
        TruthRig rig(patch);
        rig.play(0.0, bpm, frames, buffer);
        const auto phrases = rig.phrases();
        REQUIRE(phrases.size() == expected.size());
        for (std::size_t i = 0; i < phrases.size(); ++i)
            CHECK(planDifference(expected[i].report, phrases[i].report) == "");
        std::size_t firstDiff = rig.outputLeft.size();
        for (std::size_t i = 0; i < std::min(rig.outputLeft.size(), reference.outputLeft.size()); ++i)
            if (rig.outputLeft[i] != reference.outputLeft[i]) {
                firstDiff = i;
                break;
            }
        INFO("first difference at frame " << firstDiff);
        CHECK(rig.outputLeft == reference.outputLeft);
    }
}

TEST_CASE("Each cut starts where the report places it, reads its block's start, at the report's gain", "[truth]") {
    const auto procedure = GENERATE(0, 1, 2, 3, 4, 5);
    const auto grid = HBA_SWEEP(1, 3, 5, 6);
    // 125 bpm puts every unit on a whole frame; 131 bpm puts them anywhere between.
    const auto bpm = HBA_SWEEP(125.0, 131.0);
    CAPTURE(procedure, grid, bpm);
    TruthRig rig(plainPatch(procedure, grid, 7));
    rig.play(0.0, bpm, framesFor(10, bpm), 441);
    REQUIRE(rig.cutter->error() == Cutter::Error::none);
    const auto phrases = rig.phrases();
    const auto& played = rig.playedCuts();
    REQUIRE(played.size() > 20);
    const auto step = beatsPerFrame(bpm);
    std::int64_t blockFrame = -1;
    auto worstOnHost = 0.0;
    for (std::size_t i = 0; i < played.size(); ++i) {
        const auto& cut = played[i];
        const auto* phrase = phraseOf(phrases, cut);
        REQUIRE(phrase != nullptr);
        const auto& report = phrase->report;
        const auto b = blockOf(report, cut.blockStart);
        REQUIRE(b >= 0);
        const auto& block = report.blocks[static_cast<std::size_t>(b)];
        REQUIRE(cut.cut < block.cutCount);
        const auto& logged = report.cuts[block.firstCut + cut.cut];
        INFO("cut " << cut.cut << " of the block at " << cut.blockStart << " in the phrase at bar " << cut.phraseBar);
        const auto unitsToBeats = report.beatsPerBar / report.unitsPerBar;
        // The block starts on the first frame within half a frame of its place: the nearest frame, the earlier
        // one at an exact tie.
        const auto blockPpq = report.startPpq + cut.blockStart * unitsToBeats;
        if (cut.cut == 0) {
            blockFrame = static_cast<std::int64_t>(std::ceil(blockPpq / step - 0.5));
            CHECK(cut.outputFrame == blockFrame);
        }
        // Each of its cuts starts on the frame nearest its own place on the host's timeline, as a block would (the
        // report's places are floats: 0.05 frame of slack).
        const auto into = static_cast<double>(logged.start) - cut.blockStart;
        const auto onHost = std::abs(static_cast<double>(cut.outputFrame) - (blockPpq + into * unitsToBeats) / step);
        CHECK(onHost <= 0.5 + 0.05);
        worstOnHost = std::max(worstOnHost, onHost);
        // Its gain is the report's: centred, its amp (Rush's swell included; a Loops replay's level hold, measured
        // from the loop as it plays, is the engine's alone: Cutter::loopDiagnostics().gains).
        CHECK(logged.pan == 0.0f);
        if (logged.loopLevel == 0) {
            CHECK(cut.ll == logged.amp);
            CHECK(cut.rr == logged.amp);
        }
        CHECK(cut.lr == 0.0f);
        CHECK(cut.rl == 0.0f);
        CHECK(static_cast<float>(cut.rate) == logged.rate);
        CHECK(!cut.reversed);
        // It reads from its block's start (Live, no transforms); a Loops replay reads the phrase's loop.
        if (logged.loopLevel == 0) {
            CHECK(cut.sourceFrame == blockFrame);
            CHECK(logged.source == block.start);
        }
        if (procedure < 4) {
            // Gate 1: the whole cut sounds.
            CHECK(cut.gateFrames == cut.frames);
        }
    }
    CHECK(worstOnHost <= 0.5 + 0.05);

    // The phrase playing now flags exactly the cuts that have started.
    lc::PhraseReport now;
    rig.cutter->reportPhrase(now);
    REQUIRE(now.cutCount > 0);
    std::size_t flagged = 0;
    for (std::size_t c = 0; c < now.cutCount; ++c) {
        const auto& logged = now.cuts[c];
        const auto& block = now.blocks[logged.block];
        auto started = false;
        for (const auto& cut : played)
            started = started || (cut.phraseBar == now.bar && static_cast<float>(cut.blockStart) == block.start &&
                                  cut.cut == logged.repeat);
        CHECK(((logged.flags & lc::kCutStarted) != 0) == started);
        flagged += started ? 1 : 0;
    }
    CHECK(flagged > 0);
}

TEST_CASE("The output is the input read where the report says, times the cut's envelope and gain, exactly", "[truth]") {
    const auto procedure = GENERATE(0, 1, 2, 3);
    const auto grid = HBA_SWEEP(1, 3, 6);
    const auto bpm = HBA_SWEEP(125.0, 131.0);
    CAPTURE(procedure, grid, bpm);
    TruthRig rig(plainPatch(procedure, grid, 11));
    rig.play(0.0, bpm, framesFor(8, bpm), 512);
    REQUIRE(rig.cutter->error() == Cutter::Error::none);
    const auto& played = rig.playedCuts();
    REQUIRE(played.size() > 20);
    std::size_t frames = 0;
    auto worst = 0.0f;
    for (std::size_t i = 0; i + 1 < played.size(); ++i) {
        const auto& cut = played[i];
        // A block's last cut ends where the next block starts (a frame either side of its own rounding).
        const auto end = std::min(cut.outputFrame + cut.frames, played[i + 1].outputFrame);
        for (auto frame = cut.outputFrame; frame < end; ++frame) {
            const auto t = static_cast<int>(frame - cut.outputFrame);
            // De-click 0 with Attack/Release 0 plays unity with no 1-sample zero notch.
            const auto envelope = t < cut.gateFrames ? 1.0f : 0.0f;
            const auto source = cut.sourceFrame + t;
            const auto left = rig.inputLeft(source), right = rig.inputRight(source);
            const auto expectedLeft = envelope * (cut.ll * left + cut.rl * right);
            const auto expectedRight = envelope * (cut.lr * left + cut.rr * right);
            const auto at = static_cast<std::size_t>(frame);
            worst = std::max(
                {worst, std::abs(rig.outputLeft[at] - expectedLeft), std::abs(rig.outputRight[at] - expectedRight)});
            ++frames;
        }
    }
    CHECK(frames > static_cast<std::size_t>(framesFor(6, bpm)));
    CHECK(worst == 0.0f);
}

TEST_CASE("Phrases and blocks stay on the host's bars and units through a loop, and replay the same cuts", "[truth]") {
    const auto procedure = GENERATE(0, 1, 2, 3, 4, 5);
    CAPTURE(procedure);
    auto patch = patchFor(procedure, 3, 3, ReaderCase::cut);
    patch.routes[0] = lc::makeRoute(lc::ModSource::mod1, P::stutter, 0.9f);
    TruthRig rig(patch);
    constexpr double bpm = 128.0;
    rig.play(0.0, bpm, framesFor(9, bpm), 512);
    const auto firstPass = rig.finishedPhrases();
    REQUIRE(firstPass.size() >= 2);
    // Loop back to where the second phrase began: the host's position jumps back.
    const auto loopBar = firstPass[1].report.bar;
    const auto passes = rig.phrases().size();
    rig.play(static_cast<double>(loopBar) * 4.0, bpm, framesFor(9.0 - static_cast<double>(loopBar), bpm), 512);
    const auto all = rig.phrases();
    REQUIRE(all.size() > passes + 1);
    const auto& again = all[passes];
    CHECK(again.report.bar == loopBar);
    CHECK(again.report.startUnits == 0.0f);
    // The same (seed, bar), the same cuts.
    CHECK(planDifference(firstPass[1].report, again.report) == "");
    // And every block on the host's units, before and after the jump; the phrase the jump cut short planned the
    // forecast's first blocks.
    checkBlocksOnHostGrid(rig, all);
    for (std::size_t i = 0; i + 1 < all.size(); ++i)
        CHECK(reportDifference(all[i].report, forecastPhrase(all[i].input), i + 1 == passes) == "");
}

TEST_CASE("A scrub forward mid-bar starts the phrase on the next unit, on the host's grid", "[truth]") {
    const auto procedure = GENERATE(0, 1, 2, 3, 4, 5);
    CAPTURE(procedure);
    TruthRig rig(patchFor(procedure, 3, 4, ReaderCase::cut));
    constexpr double bpm = 140.0;
    rig.play(0.0, bpm, framesFor(3.3, bpm), 256);
    const auto before = rig.phrases().size();
    // To bar 9, 1.3 beats in: on the 16-unit grid, 5.2 units in, so the phrase starts at unit 6.
    rig.play(9.0 * 4.0 + 1.3, bpm, framesFor(6.0, bpm), 256);
    const auto all = rig.phrases();
    REQUIRE(all.size() > before);
    const auto& scrubbed = all[before];
    CHECK(scrubbed.report.bar == 9);
    CHECK(scrubbed.report.startUnits == 6.0f);
    CHECK(scrubbed.report.blocks[0].start == 6.0f);
    CHECK(scrubbed.input.carry.loopHeard == (procedure != 5));
    checkBlocksOnHostGrid(rig, all);
    for (std::size_t i = 0; i + 1 < all.size(); ++i)
        CHECK(reportDifference(all[i].report, forecastPhrase(all[i].input), i + 1 == before) == "");
}

TEST_CASE("Blocks land on the host's units through a tempo step and a tempo ramp", "[truth]") {
    const auto procedure = GENERATE(0, 1, 2, 3, 4, 5);
    CAPTURE(procedure);
    SECTION("a step from 120 to 150 bpm mid-phrase") {
        TruthRig rig(patchFor(procedure, 3, 6, ReaderCase::cut));
        rig.play(0.0, 120.0, framesFor(3.3, 120.0), 512);
        rig.play(3.3 * 4.0, 150.0, framesFor(5.0, 150.0), 512);
        REQUIRE(rig.cutter->error() == Cutter::Error::none);
        checkBlocksOnHostGrid(rig, rig.phrases());
    }
    SECTION("a ramp from 100 to 170 bpm, a new tempo every buffer") {
        TruthRig rig(patchFor(procedure, 3, 6, ReaderCase::cut));
        auto ppq = 0.0;
        constexpr int buffer = 480;
        constexpr int buffers = 900;
        for (int i = 0; i < buffers; ++i) {
            const auto bpm = 100.0 + 70.0 * i / buffers;
            rig.block(ppq, bpm, buffer);
            ppq += buffer * beatsPerFrame(bpm);
        }
        REQUIRE(rig.cutter->error() == Cutter::Error::none);
        checkBlocksOnHostGrid(rig, rig.phrases());
    }
}

TEST_CASE("A Grid change inside a phrase moves neither its modulation nor its picture", "[truth]") {
    // Eighths to sixteenths, sixteenths to eighths and eighths to triplets, for a phrase begun on its bar line and one
    // begun a beat into it.
    const auto [before, after] = GENERATE(table<int, int>({{1, 3}, {3, 1}, {1, 2}}));
    const auto from = GENERATE(0.0, 1.0);
    CAPTURE(lc::kGridUnits[static_cast<std::size_t>(before)], lc::kGridUnits[static_cast<std::size_t>(after)], from);
    constexpr double bpm = 120.0;
    constexpr int kBlock = 64;
    auto patch = plainPatch(0, before, 5);
    patch.params.set(P::phraseMin, 4.0f);
    patch.params.set(P::phraseMax, 4.0f);
    patch.params.set(P::mod1Rate, 3.0f); // four bars a cycle
    patch.routes = {};
    patch.routes[0] = lc::makeRoute(lc::ModSource::phrase, P::rollCurve, 1.0f);
    patch.routes[1] = lc::makeRoute(lc::ModSource::mod1, P::ampMin, -1.0f);
    auto changed = patch;
    changed.params.set(P::grid, static_cast<float>(after));

    // The phrase counted in beats, which no Grid changes.
    PhraseOrigin inBeats;
    inBeats.startUnits = from;
    inBeats.unitsPerBar = 4;
    inBeats.beatsPerBar = 4.0;
    inBeats.bpm = bpm;
    inBeats.bars = 4;

    TruthRig rig(patch);
    const auto& cutter = *rig.cutter;
    std::uint32_t serial = 0;
    int planned = 0;
    const auto frames = static_cast<std::int64_t>((16.0 - from) / beatsPerFrame(bpm)) - kBlock;
    for (std::int64_t done = 0; done < frames; done += kBlock) {
        const auto beat = from + static_cast<double>(done) * beatsPerFrame(bpm);
        if (beat >= 2.0)
            rig.runtime->setParams(changed.params);
        rig.block(beat, bpm, kBlock);
        const auto units = static_cast<double>(cutter.activeUnitsPerBar());
        if (cutter.reportSerial() == serial || cutter.blockStartUnits() < units)
            continue;
        serial = cutter.reportSerial();
        ++planned;
        const auto starts = cutter.blockStartUnits() * 4.0 / units;
        INFO("the block on beat " << starts);
        const BlockSources sources{rig.runtime->params(), rig.runtime->routes(), rig.runtime->curves(),
                                   rig.runtime->sources()};
        const auto expected = blockParamsAt(sources, blockPoint(inBeats, starts));
        const auto read = rig.runtime->played();
        CHECK(read[P::rollCurve] == Catch::Approx(expected[P::rollCurve]).margin(1.0e-5));
        CHECK(read[P::ampMin] == Catch::Approx(expected[P::ampMin]).margin(1.0e-5));
        CHECK(rig.runtime->sources()[static_cast<std::size_t>(lc::ModSource::phrase)] ==
              Catch::Approx((beat - from) / (16.0 - from)).margin(1.0e-4));

        lc::PhraseReport report;
        cutter.reportPhrase(report);
        CHECK(report.unitsPerBar == units);
        CHECK(report.startUnits == Catch::Approx(from / 4.0 * units));
        CHECK(report.cuts[0].source == Catch::Approx(from / 4.0 * units));
        auto at = from / 4.0 * units;
        for (std::size_t b = 0; b < report.blockCount; ++b) {
            const auto& block = report.blocks[b];
            CHECK(block.start == Catch::Approx(at));
            for (int c = 0; c < block.cutCount; ++c) {
                const auto& cut = report.cuts[static_cast<std::size_t>(block.firstCut + c)];
                CHECK(cut.start == Catch::Approx(at));
                at += static_cast<double>(cut.units);
            }
            CHECK(block.end == Catch::Approx(at));
        }
        CHECK(cutter.blockEndUnits() == Catch::Approx(at));
    }
    CHECK(planned >= 3);
}

TEST_CASE("Every cut lands within half a frame of its host position through a tempo ramp", "[truth]") {
    // Each block re-times its cuts exactly as the tempo moves (LivePlayer::setExactRetime), so a cut inside a block
    // starts where the report places it on the host's timeline, not where the block's tempo at its start put it.
    const auto procedure = GENERATE(0, 1, 2, 3, 4, 5);
    CAPTURE(procedure);
    auto patch = plainPatch(procedure, 3, 6);
    patch.params.set(P::phraseMax, 2.0f);
    TruthRig rig(patch);
    auto ppq = 0.0;
    constexpr int buffer = 480;
    constexpr int buffers = 900;
    for (int i = 0; i < buffers; ++i) {
        const auto bpm = 100.0 + 70.0 * i / buffers;
        rig.block(ppq, bpm, buffer);
        ppq += buffer * beatsPerFrame(bpm);
    }
    REQUIRE(rig.cutter->error() == Cutter::Error::none);
    const auto phrases = rig.phrases();
    std::size_t cuts = 0;
    auto worst = 0.0;
    for (const auto& cut : rig.playedCuts()) {
        const auto* phrase = phraseOf(phrases, cut);
        REQUIRE(phrase != nullptr);
        const auto& report = phrase->report;
        const auto b = blockOf(report, cut.blockStart);
        REQUIRE(b >= 0);
        const auto& block = report.blocks[static_cast<std::size_t>(b)];
        REQUIRE(cut.cut < block.cutCount);
        const auto& logged = report.cuts[block.firstCut + cut.cut];
        const auto cutPpq =
            report.startPpq + static_cast<double>(logged.start) * report.beatsPerBar / report.unitsPerBar;
        const auto frame = static_cast<std::size_t>(cut.outputFrame);
        REQUIRE(frame + 1 < rig.hostPpq.size());
        const auto step = rig.hostPpq[frame + 1] - rig.hostPpq[frame];
        const auto off = (rig.hostPpq[frame] - cutPpq) / step;
        INFO("cut " << cut.cut << " of the block at " << cut.blockStart << " in the phrase at bar " << cut.phraseBar
                    << ": " << off << " frames off");
        CHECK(std::abs(off) <= 0.5 + 0.05);
        worst = std::max(worst, std::abs(off));
        ++cuts;
    }
    CHECK(cuts > 15); // Loops plays few: a pass is a cut
    CHECK(worst <= 0.5 + 0.05);
}

TEST_CASE("Block-time modulation plans and plays the same in every buffer size", "[truth]") {
    const auto procedure = GENERATE(0, 1, 3, 4);
    CAPTURE(procedure);
    auto patch = plainPatch(procedure, 3, 13);
    patch.params.set(P::pitchMax, 300.0f);
    patch.params.set(P::panMin, -0.5f);
    patch.params.set(P::panMax, 0.5f);
    patch.params.set(P::declick, 2.0f);
    patch.routes[0] = lc::makeRoute(lc::ModSource::mod1, P::stutter, 0.9f);
    patch.routes[1] = lc::makeRoute(lc::ModSource::mod1, P::warpSlices, -0.6f);
    patch.routes[2] = lc::makeRoute(lc::ModSource::mod1, P::bounce, 0.6f);
    patch.routes[3] = lc::makeRoute(lc::ModSource::mod1, P::rollCurve, 0.9f);
    constexpr double bpm = 128.0;
    const auto frames = framesFor(7, bpm);
    TruthRig reference(patch);
    reference.play(0.0, bpm, frames, 4096);
    const auto expected = reference.phrases();
    REQUIRE(expected.size() >= 3);
    for (const int buffer : {1, 64, 441}) {
        CAPTURE(buffer);
        TruthRig rig(patch);
        rig.play(0.0, bpm, frames, buffer);
        const auto phrases = rig.phrases();
        REQUIRE(phrases.size() == expected.size());
        for (std::size_t i = 0; i < phrases.size(); ++i)
            CHECK(planDifference(expected[i].report, phrases[i].report) == "");
        CHECK(rig.outputLeft == reference.outputLeft);
        CHECK(rig.outputRight == reference.outputRight);
    }
}

TEST_CASE("An empty route map sends exactly its source times its amount, and no route is no modulation", "[truth]") {
    // Every source, across its range: an empty map is the source as it is.
    for (int s = 1; s < lc::kModSourceCount; ++s) {
        const auto source = static_cast<lc::ModSource>(s);
        const auto bipolar = lc::modSourceInfo(source).bipolar;
        const auto route = lc::makeRoute(source, P::stutter, -0.37f);
        REQUIRE(route.map.empty());
        for (int k = 0; k <= 200; ++k) {
            lc::ModSourceValues values{};
            const auto v = bipolar ? -1.0 + k / 100.0 : k / 200.0;
            values[static_cast<std::size_t>(s)] = v;
            CHECK(lc::routeSend(route, values) == v * static_cast<double>(-0.37f));
        }
    }
    // The runtime with no routes (and with routes that do nothing) plays exactly what the setters play.
    const auto procedure = GENERATE(0, 1, 2, 3, 4, 5);
    const auto reader = GENERATE(ReaderCase::cut, ReaderCase::flip, ReaderCase::tapeStops);
    if (samePatchAgain(procedure, reader))
        return;
    CAPTURE(procedure, static_cast<int>(reader));
    auto patch = patchFor(procedure, 5, 21, reader);
    patch.params.set(P::declick, 3.0f);
    patch.params.set(P::crusher, 1.0f);
    patch.params.set(P::bitsMin, 8.0f);
    patch.params.set(P::bitsMax, 12.0f);
    TruthRig setters(patch, false);
    setters.play(0.0, 133.0, framesFor(6, 133.0), 512);
    auto idle = patch;
    idle.routes[0] = lc::makeRoute(lc::ModSource::mod1, P::stutter, 0.0f);
    idle.routes[1].source = lc::ModSource::off;
    idle.routes[1].dest = *lc::modDestFor(P::warpEven);
    idle.routes[1].amount = 1.0f;
    for (const auto* routed : {&patch, &idle}) {
        TruthRig rig(*routed);
        rig.play(0.0, 133.0, framesFor(6, 133.0), 512);
        CHECK(rig.outputLeft == setters.outputLeft);
        CHECK(rig.outputRight == setters.outputRight);
        const auto a = setters.phrases();
        const auto b = rig.phrases();
        REQUIRE(a.size() == b.size());
        for (std::size_t i = 0; i < a.size(); ++i)
            CHECK(planDifference(a[i].report, b[i].report) == "");
    }
}

TEST_CASE("Every parameter is reported as played: a hit-timed one as the last block took it", "[truth]") {
    auto patch = patchFor(0, 3, 2, ReaderCase::cut);
    patch.params.set(P::macro1, 0.8f);
    patch.routes[0] = lc::makeRoute(lc::ModSource::mod1, P::stutter, 0.9f);
    patch.routes[1] = lc::makeRoute(lc::ModSource::macro1, P::mix, -0.5f); // block-timed
    TruthRig rig(patch);
    constexpr double bpm = 120.0;
    std::int64_t done = 0;
    std::size_t checkedBlocks = 0;
    std::uint32_t serial = 0;
    while (done < framesFor(6, bpm)) {
        rig.block(static_cast<double>(done) * beatsPerFrame(bpm), bpm, 300);
        done += 300;
        const auto played = rig.runtime->played();
        // The block-timed mix as this processing block plays it.
        CHECK(played[P::mix] == static_cast<float>(hba::core::applyModulation(lc::modDestInfo(*lc::modDestFor(P::mix)),
                                                                              1.0, 0.8 * static_cast<double>(-0.5f))));
        CHECK(rig.runtime->settings().wet == played[P::mix]);
        if (rig.cutter->reportSerial() == serial || !rig.cutter->isCutting())
            continue;
        serial = rig.cutter->reportSerial();
        // The stutter the last planned block took, read as the forecast reads it.
        lc::PhraseReport report;
        rig.cutter->reportPhrase(report);
        const auto& last = report.blocks[report.blockCount - 1u];
        const auto& origin = rig.runtime->phrase();
        const BlockSources sources{rig.runtime->params(), rig.runtime->routes(), rig.runtime->curves(),
                                   rig.runtime->sources()};
        const auto expected = blockParamsAt(sources, blockPoint(origin, static_cast<double>(last.start)));
        CHECK(played[P::stutter] == expected[P::stutter]);
        ++checkedBlocks;
    }
    CHECK(checkedBlocks > 5);

    // The telemetry carries it all.
    auto telemetry = std::make_unique<lc::Telemetry>();
    HostFacts facts;
    facts.playing = true;
    fillTelemetry(*telemetry, *rig.cutter, *rig.runtime, facts);
    CHECK(telemetry->status == lc::CutStatus::cutting);
    CHECK(telemetry->phrase.bars > 0);
    CHECK(telemetry->phrase.startPpq == rig.runtime->phrase().startPpq);
    CHECK(telemetry->played[static_cast<std::size_t>(P::stutter)] == rig.runtime->played()[P::stutter]);
    CHECK(telemetry->modSend[0] == telemetry->sources[static_cast<std::size_t>(lc::ModSource::mod1)]);
    CHECK(telemetry->modClock[0] == rig.runtime->clock().hostPpq);
    CHECK(telemetry->position == rig.cutter->logicalPositionInPhrase());
    for (int k = 0; k < lc::kMacroCount; ++k)
        CHECK(telemetry->sources[static_cast<std::size_t>(lc::macroSource(k))] == patch.params[lc::macroParam(k)]);
}

TEST_CASE("The waves hold each bin's peak over the phrase, and start afresh with the next", "[truth]") {
    CHECK(PhraseWaves::binOf(0.0, 16) == 0);
    CHECK(PhraseWaves::binOf(16.0, 16) == lc::kWaveBinsPerBar);
    CHECK(PhraseWaves::binOf(-0.1, 16) == -1);
    CHECK(PhraseWaves::binOf(16.0 * lc::kMaxPhraseBars, 16) == -1);
    TruthRig rig(plainPatch(0, 3, 1));
    auto waves = std::make_unique<PhraseWaves>();
    auto telemetry = std::make_unique<lc::Telemetry>();
    const auto bar = framesFor(1, 120.0);
    std::uint32_t phrase = 0;
    for (std::int64_t i = 0; i < 6 * bar; ++i) {
        rig.block(static_cast<double>(i) * beatsPerFrame(120.0), 120.0, 1);
        const auto at = static_cast<std::size_t>(i);
        if (rig.cutter->phraseNumber() != phrase) {
            phrase = rig.cutter->phraseNumber();
            waves->copyTo(*telemetry);
        }
        waves->add(*rig.cutter, 1.0f, 0.0f, rig.outputLeft[at], rig.outputRight[at]);
    }
    // The input bins of the phrase that ended are full up to its length, and none past it.
    waves->copyTo(*telemetry);
    lc::PhraseReport report;
    rig.cutter->reportPhrase(report);
    REQUIRE(report.bars > 0);
    CHECK(telemetry->inputWave[0] == 1.0f);
    CHECK(telemetry->inputWave[static_cast<std::size_t>(lc::kWaveBins - 1)] == 0.0f);
}

TEST_CASE("Phrase performance keeps the downbeat and repeats a four-bar answer", "[performance]") {
    const auto gesture = lc::findParam("gesture");
    REQUIRE(gesture);
    auto p = lc::Params::defaults();
    p.set(*gesture, 1.0f);
    p.set(P::macro1, .5f);
    p.set(P::macro2, .72f);
    p.set(P::macro3, .59f);
    p.set(P::macro4, .79f);
    const auto plan = performanceFrom(p);
    for (int i = 0; i < 16; ++i) {
        INFO(i);
        const auto m = plan.move(i, 360);
        REQUIRE(m.active == (i == 3 || i == 7 || i == 9 || i == 15));
        if (m.active)
            CHECK(m.mode == (i == 3 || i == 9 ? Gesture::stretch : Gesture::reply));
        if (i % 4 == 0) {
            CHECK_FALSE(plan.move(i, 360, true).active);
            continue;
        }
        p.set(pinId(i), static_cast<float>(encodePin(m)));
    }
    p.set(P::macro1, 1);
    p.set(P::gesture, 11);
    const auto locked = performanceFrom(p);
    for (int i = 0; i < 16; ++i) {
        const auto a = plan.move(i, 360), b = locked.move(i, 1);
        CHECK(a.active == b.active);
        CHECK(a.mode == b.mode);
        CHECK(a.variant == b.variant);
        CHECK(a == b);
    }
}

TEST_CASE("Pinning a Reply at a note count boundary keeps the exact same figure", "[performance]") {
    Performance plan{true, Gesture::reply, 1, .5f, .249f, .18f};
    const auto played = plan.move(1, 360);
    plan.pins[0] = encodePin(played);
    CHECK(plan.move(1, 19) == played);
    CHECK(encodePin({true, Gesture::tape, 1, 1, 2, false}) == lc::kLastPin);
    for (int i = 0; i <= static_cast<int>(Gesture::tape); ++i) {
        plan.mode = static_cast<Gesture>(i);
        CHECK(lc::choices::captureName(captureProcedure(Procedure::cutProc11, FractureProcedure::classic, plan)) ==
              lc::choices::gestures[static_cast<std::size_t>(i + 1)]);
    }
}

TEST_CASE("Slice shows only the heard output of the last cut in the block", "[truth][slice-wave]") {
    SlicePeaks peaks;
    lc::SliceWave wave;
    lc::SliceCursor cursor{31, 3, 1024, 800, true, 5, 40, 60, true, 2};
    const float left[] = {1.f, 1.f, -.2f, .3f, .4f, .1f};
    const float right[] = {1.f, 1.f, .1f, -.8f, .5f, .3f};
    peaks.add(cursor, left, right, 6);
    peaks.copyTo(wave);
    CHECK(wave.cursor.serial == 31);
    CHECK(wave.cursor.age == 3);
    CHECK(wave.cursor.frames == 1024);
    CHECK(wave.cursor.gateFrames == 800);
    CHECK(wave.cursor.shaped);
    CHECK(wave.cursor.gesture == 5);
    CHECK(wave.cursor.performance);
    CHECK(wave.cursor.repeat == 2);
    CHECK(wave.cursor.attackFrames == 40);
    CHECK(wave.cursor.releaseFrames == 60);
    CHECK(wave.peaks[0] == .8f);
    CHECK(std::count(wave.peaks.begin(), wave.peaks.end(), 0.f) == 255);
    cursor.age = 9;
    peaks.add(cursor, left, nullptr, 6);
    peaks.copyTo(wave);
    CHECK(wave.peaks[0] == .8f);
    CHECK(wave.peaks[1] == 1.f);
    CHECK(wave.peaks[2] == .4f);
    CHECK(wave.peaks[3] == 0.f);
    cursor.serial++;
    cursor.age = 1;
    peaks.add(cursor, left, right, 6);
    peaks.copyTo(wave);
    CHECK(wave.peaks[0] == .5f);
    CHECK(std::count(wave.peaks.begin(), wave.peaks.end(), 0.f) == 255);
    peaks.add({}, left, right, 6);
    peaks.copyTo(wave);
    CHECK(wave.cursor.frames == 0);
    CHECK(std::count(wave.peaks.begin(), wave.peaks.end(), 0.f) == 256);
}

TEST_CASE("Slice moves observed peaks by sample age when a tempo edit changes the duration", "[truth][slice-wave]") {
    SlicePeaks peaks;
    lc::SliceWave wave;
    lc::SliceCursor cursor{2, 7, 1024, 512};
    const float body[] = {.1f, .2f, .3f, .6f, .1f, .5f, .1f, .2f};
    peaks.add(cursor, body, nullptr, 8);
    cursor.age = 8;
    cursor.frames = 512;
    peaks.add(cursor, body, nullptr, 1);
    peaks.copyTo(wave);
    CHECK(wave.peaks[1] == .6f);
    CHECK(wave.peaks[2] == .5f);
    CHECK(wave.peaks[4] == .1f);
    cursor.age = 9;
    cursor.frames = 2048;
    peaks.add(cursor, body, nullptr, 1);
    peaks.copyTo(wave);
    CHECK(wave.peaks[0] == .6f);
    CHECK(wave.peaks[1] == .1f);
    CHECK(std::count(wave.peaks.begin(), wave.peaks.end(), 0.f) == 254);
}

TEST_CASE("Each visible slice bin matches the louder channel through every partial buffer without allocation",
          "[truth][slice-wave][allocation]") {
    constexpr int length = 16743;
    std::vector<float> left(length), right(length);
    for (std::size_t i = 0; i < left.size(); ++i) {
        const double clock = static_cast<double>(i);
        left[i] = static_cast<float>(std::sin(clock * .82) * std::cos(clock * .009));
        right[i] = static_cast<float>(-.8 * std::sin(clock * .088));
    }
    for (int block : {1, 137, 1024}) {
        CAPTURE(block);
        SlicePeaks peaks;
        lc::SliceCursor cursor{41, 0, length, length / 2};
        lc::SliceWave actual;
        std::array<float, 256> expected{};
        bool exact = true;
        std::size_t allocations = 0;
        {
            AllocationCounter counter;
            for (int first = 0; first < length; first += block) {
                const int end = std::min(first + block, length);
                cursor.age = end - 1;
                peaks.add(cursor, left.data() + first, right.data() + first, end - first);
                peaks.copyTo(actual);
                for (int i = first; i < end; ++i) {
                    const auto at = static_cast<std::size_t>(i);
                    auto& bin = expected[at * 256 / length];
                    bin = std::max({bin, std::abs(left[at]), std::abs(right[at])});
                }
                exact = exact && actual.cursor.age == end - 1 && actual.peaks == expected;
            }
            allocations = counter.count();
        }
        CHECK(exact);
        CHECK(allocations == 0);
    }
}
