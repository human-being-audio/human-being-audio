// SPDX-License-Identifier: GPL-3.0-or-later
// The stage is the truth: with the real plug-in cutting a break (the off-screen harness), the phrase the editor draws
// ahead of the playhead (the forecast, merged with what the engine has planned) is the phrase the plug-in then cuts,
// block for block and cut for cut, and the playhead sits where the host's beat is heard.
#include "harness.h"
#include "lc/ui/editor.h"
#include "feel.h"
#include "phrase.h"
#include "performance.h"
#include "theme.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <utility>

namespace {

std::string presetPath(const char* file) { return std::string(LC_FACTORY_PRESETS) + "/" + file; }

// `played` as the engine reported it at the end, `drawn` as the stage first drew it. An attack-aligned cut's source is
// the engine's to find as the cut starts (in the input), so it is not part of what was drawn ahead.
bool sameCut(const lc::CutReport& played, const lc::CutReport& drawn) {
    const bool aligned = (played.flags & lc::kCutAligned) != 0;
    return played.start == drawn.start && played.units == drawn.units && played.gate == drawn.gate &&
           (aligned || played.source == drawn.source) && played.amp == drawn.amp && played.pan == drawn.pan &&
           played.cents == drawn.cents && played.rate == drawn.rate && played.repeat == drawn.repeat &&
           played.loopLevel == drawn.loopLevel;
}

void checkDrawnIsPlayed(const char* file, bool modulate) {
    INFO(file << (modulate ? ", Mod 1 on Accent and Stutter" : ""));
    {
        auto harness = std::make_unique<lc::ui::Harness>();
        REQUIRE(harness->loadFile(presetPath(file)));
        if (modulate) { // a modulator moving what each block reads at its start (the factory leaves slots 14-16 free)
            harness->beginMatrixEdit();
            harness->setModRoute(13, lc::makeRoute(lc::ModSource::mod1, lc::ParamId::accent, 0.8f));
            harness->setModRoute(14, lc::makeRoute(lc::ModSource::mod1, lc::ParamId::stutter, 0.9f));
            harness->endMatrixEdit();
        }
        lc::ui::Context ctx(*harness);
        std::map<std::int64_t, lc::PhraseReport> drawn;  // the phrase as the stage first drew it
        std::map<std::int64_t, lc::PhraseReport> played; // the phrase as the engine last reported it
        for (int frame = 0; frame < 60 * 20; ++frame) {  // 20 s: 14 bars at 172 BPM
            harness->refreshVisuals();
            const auto& v = harness->visuals();
            if (!v.cutting || v.phrase.bars == 0)
                continue;
            const auto& picture = lc::ui::forecaster(ctx).now(ctx);
            REQUIRE(picture.live);
            CHECK(picture.exact); // nothing changes during these phrases: the forecast agrees with every block planned
            if (!drawn.contains(v.phrase.bar))
                drawn[v.phrase.bar] = picture.phrase;
            played[v.phrase.bar] = v.phrase;
        }
        REQUIRE(played.size() >= 3);
        int compared = 0;
        // Every phrase but the last (still being cut when the run stops), and not the first (begun mid-run).
        for (auto it = std::next(played.begin()); std::next(it) != played.end(); ++it) {
            const auto& engine = it->second;
            const auto& stage = drawn.at(it->first);
            INFO("phrase at bar " << it->first);
            REQUIRE(stage.blockCount == engine.blockCount);
            for (int b = 0; b < engine.blockCount; ++b) {
                const auto& x = engine.blocks[static_cast<std::size_t>(b)];
                const auto& y = stage.blocks[static_cast<std::size_t>(b)];
                CHECK(x.start == y.start);
                CHECK(x.end == y.end);
                CHECK(x.kind == y.kind);
                REQUIRE(x.cutCount == y.cutCount);
                for (int c = 0; c < x.cutCount; ++c)
                    CHECK(sameCut(engine.cuts[static_cast<std::size_t>(x.firstCut + c)],
                                  stage.cuts[static_cast<std::size_t>(y.firstCut + c)]));
            }
            ++compared;
        }
        CHECK(compared >= 1);
    }
}

} // namespace

TEST_CASE("The stage's forecast of a phrase is the phrase the plug-in then cuts", "[ui][truth]") {
    for (const char* file :
         {"jungle-break-chopper.json", "pad-bounce-climb.json", "glitch-warpcut-drill.json", "jungle-fill.json",
          "pad-rush-drop.json", "pad-loop-fold.json", "jungle-syncopated-reverse.json"})
        checkDrawnIsPlayed(file, false);
    checkDrawnIsPlayed("jungle-break-chopper.json", true);
}

TEST_CASE("The phrase is forecast again when a route's second source changes", "[ui]") {
    auto harness = std::make_unique<lc::ui::Harness>();
    REQUIRE(harness->loadFile(presetPath("jungle-break-chopper.json")));
    harness->refreshVisuals();
    lc::ui::Context ctx(*harness);
    auto& forecaster = lc::ui::forecaster(ctx);
    const auto before = forecaster.key(ctx);
    REQUIRE(forecaster.key(ctx) == before);
    auto route = harness->modRoute(0);
    route.via = lc::ModSource::macro2;
    harness->beginMatrixEdit();
    harness->setModRoute(0, route);
    harness->endMatrixEdit();
    CHECK(forecaster.key(ctx) != before);
}

TEST_CASE("The stage's playhead is the host's beat at the sample heard", "[ui][truth]") {
    auto harness = std::make_unique<lc::ui::Harness>();
    REQUIRE(harness->loadFile(presetPath("jungle-steppers-tight.json")));
    int checked = 0;
    for (int frame = 0; frame < 60 * 8; ++frame) {
        harness->refreshVisuals();
        const auto& v = harness->visuals();
        if (!v.cutting || v.phrase.bars == 0)
            continue;
        // Live mode, no latency, swing as the preset has it: the playhead is in the phrase's units, before swing.
        const double beats = v.hostPpq - v.phrase.startPpq;
        const double units = beats / static_cast<double>(v.phrase.beatsPerBar) * v.phrase.unitsPerBar;
        const double oneSample = v.bpm / 60.0 / v.sampleRate / v.phrase.beatsPerBar * v.phrase.unitsPerBar;
        CHECK(std::abs(v.position - units) <= oneSample);
        ++checked;
    }
    CHECK(checked > 100);
}

TEST_CASE("The Feel picture places each sixteenth where the plug-in plays it", "[ui][truth]") {
    auto harness = std::make_unique<lc::ui::Harness>();
    REQUIRE(harness->loadFile(presetPath("jungle-steppers-tight.json")));
    harness->setParamLive(lc::ParamId::swing, .7f);
    harness->setParamLive(lc::ParamId::cutGroove, .8f);
    harness->setParamLive(lc::ParamId::humanise, 1.f);
    harness->setParamLive(lc::ParamId::gesture, GENERATE(0.f, 1.f));
    lc::ui::Context ctx(*harness);
    int checked = 0;
    double furthest = 0;
    for (int frame = 0; frame < 60 * 16; ++frame) {
        harness->refreshVisuals();
        const auto& v = harness->visuals();
        // Three bars for it to hear the break and lay the grid from it.
        if (!v.cutting || v.phrase.bars == 0 || v.hostPpq < 12)
            continue;
        const double beats = v.hostPpq - v.phrase.startPpq, perBar = v.phrase.beatsPerBar;
        const double bar = std::floor(beats / perBar), into = beats - bar * perBar;
        const double drawn =
            (bar * perBar + lc::ui::feelGrid(ctx).placeAt(into, v.phrase.bar + static_cast<int>(bar))) / perBar *
            v.phrase.unitsPerBar;
        // The cut opens a millisecond ahead of the hit it plays, and a hit measured this bar moves the next one.
        const double units = .003 * v.bpm / 60 / perBar * v.phrase.unitsPerBar;
        CHECK(std::abs(v.position - drawn) < units);
        furthest = std::max(furthest, std::abs(into - lc::ui::feelGrid(ctx).placeAt(into, v.phrase.bar)));
        ++checked;
    }
    CHECK(checked > 400);
    CHECK(furthest > .03);
}

TEST_CASE("Pointing at a cut says what it is and what it plays", "[ui][truth]") {
    lc::PhraseReport r;
    r.bar = 4;
    r.bars = 1;
    r.unitsPerBar = 16;
    r.blockCount = 1;
    r.cutCount = 3;
    r.blocks[0].end = 6.0f;
    r.blocks[0].cutCount = 3;
    r.blocks[0].kind = lc::BlockKind::repeat;
    for (std::uint8_t i = 0; i < 3; ++i) {
        auto& c = r.cuts[i];
        c.start = 2.0f * static_cast<float>(i);
        c.units = 2.0f;
        c.source = 4.0f;
        c.repeat = i;
    }
    r.cuts[0].flags = lc::kCutLive;
    r.cuts[1].pan = -0.2f;
    r.cuts[1].cents = 700.0f;
    REQUIRE(lc::ui::cutAt(r, 3.0) == 1);
    CHECK(!lc::ui::cutAt(r, 6.5));
    CHECK(lc::ui::describeCut(r, 0) == "Repeat \xc3\x97"
                                       "3, 1 of 3: plays bar 5 beat 2.00, 100%, C");
    CHECK(lc::ui::describeCut(r, 1) == "Repeat \xc3\x97"
                                       "3, 2 of 3: replays bar 5 beat 2.00, 100%, 20L, +7.0 st");
}

TEST_CASE("The editor opens in the family's 1280 x 800 frame", "[ui]") {
    STATIC_REQUIRE(lc::ui::kDefaultWidth == 1280);
    STATIC_REQUIRE(lc::ui::kDefaultHeight == 800);
}

TEST_CASE("Flip previews macro-routed hits without offering pins on the classic strip", "[ui][truth]") {
    auto harness = std::make_unique<lc::ui::Harness>();
    REQUIRE(harness->loadFile(presetPath("jungle-grain-octave-throw.json")));
    harness->setParamLive(lc::ParamId::macro1, 1.f);
    harness->refreshVisuals();
    lc::ui::Context ctx(*harness);
    for (int i = 1; i < 16; ++i) {
        if (i % 4 == 0)
            continue;
        const auto label = lc::ui::beatName(ctx, i);
        CAPTURE(i, label);
        CHECK(label.find("Flip") != std::string::npos);
        CHECK(label.find("pin") == std::string::npos);
    }
}

TEST_CASE("Switching players keeps the patch, the open station and the pads in one undo step", "[ui][player]") {
    using P = lc::ParamId;
    for (bool classic : {true, false}) {
        CAPTURE(classic);
        auto h = std::make_unique<lc::ui::Harness>();
        REQUIRE(h->loadFile(presetPath(classic ? "jungle-break-chopper.json" : "perform-phrase-player.json")));
        lc::ui::Context ctx(*h);
        ctx.setFocus(lc::ui::Focus::slice);
        h->setParamLive(P::samplerMix, .23f);
        h->setParamLive(P::macro3, .31f);
        h->refreshVisuals();
        const auto title = h->presetName();
        const auto mode = h->get(P::procedure);
        if (classic) {
            lc::ui::switchPlayer(ctx, true);
            CHECK(h->get(P::playerLocal) == 1.f);
            h->undo();
            CHECK(h->get(P::gesture) == 0.f);
            CHECK(h->get(P::playerLocal) == 0.f);
            h->redo();
            CHECK(h->get(P::playerLocal) == 1.f);
        }
        REQUIRE(h->get(P::gesture) == 1.f);
        lc::ui::selectGesture(ctx, 9);
        lc::ui::cycleBeat(ctx, 1);
        const float pin = h->get(P::pin1);
        CHECK(pin > 1.f);
        ctx.writing = true;
        lc::ui::switchPlayer(ctx, false);
        CHECK_FALSE(ctx.writing);
        CHECK(h->get(P::gesture) == 0.f);
        CHECK(h->get(P::procedure) == mode);
        h->undo();
        CHECK(h->get(P::gesture) == 10.f);
        CHECK(h->get(P::returnGesture) == 0.f);
        h->redo();
        lc::ui::switchPlayer(ctx, true);
        CHECK(h->get(P::gesture) == 10.f);
        CHECK(h->get(P::pin1) == pin);
        CHECK(std::abs(h->get(classic ? P::playerX : P::macro3) - .58f) < 1.e-5f);
        if (classic)
            CHECK(std::abs(h->get(P::macro3) - .31f) < 1.e-5f);
        CHECK(std::abs(h->get(P::samplerMix) - .23f) < 1.e-5f);
        CHECK(h->presetName() == title);
        CHECK(ctx.focus == lc::ui::Focus::slice);
    }
}

TEST_CASE("Slice follows different audible beats at 172 BPM and clears its cursor at stop", "[ui][slice]") {
    auto h = std::make_unique<lc::ui::Harness>();
    REQUIRE(h->loadFile(presetPath("perform-phrase-player.json")));
    h->setParamLive(lc::ParamId::gesture, 10);
    h->setParamLive(lc::ParamId::macro1, 1);
    h->play(96);
    h->refreshVisuals();
    const auto a = h->visuals().slice;
    REQUIRE(a.cursor.performance);
    CHECK(std::abs(a.cursor.frames - 16744) <= 1);
    CHECK(*std::max_element(a.peaks.begin(), a.peaks.end()) > 0.01f);
    h->play(20);
    h->refreshVisuals();
    const auto b = h->visuals().slice;
    CHECK(b.cursor.serial != a.cursor.serial);
    CHECK(b.peaks != a.peaks);
    h->setPlaying(false);
    h->refreshVisuals();
    CHECK(h->visuals().slice.cursor.frames == 0);
}

TEST_CASE("The strip names the drums Flip laid, once it has laid them", "[ui][truth]") {
    using P = lc::ParamId;
    auto h = std::make_unique<lc::ui::Harness>();
    REQUIRE(h->loadFile(presetPath("jungle-break-chopper.json")));
    lc::ui::Context ctx(*h);
    lc::ui::switchPlayer(ctx, true);
    lc::ui::selectGesture(ctx, 9);
    h->setParamLive(P::playerChance, 1);
    h->setParamLive(P::playerEnd, 0);
    const std::array<std::string, 3> drums{" kick", " snare", " hat"};
    for (const auto& [hits, asked] :
         {std::pair{lc::FlipHits::kicks, 0}, {lc::FlipHits::snares, 1}, {lc::FlipHits::hats, 2}}) {
        h->setParamLive(P::flipHits, static_cast<float>(hits));
        for (int frame = 0; frame < 60 * 6; ++frame) // over a phrase of four bars at 172 BPM
            h->refreshVisuals();
        int named = 0, ahead = 0;
        for (int frame = 0; frame < 60 * 6; ++frame) {
            h->refreshVisuals();
            const auto& phrase = h->visuals().phrase;
            for (int beat = 0; beat < 16; ++beat) {
                auto name = lc::ui::beatName(ctx, beat);
                const bool laid =
                    beat < phrase.blockCount && phrase.blocks[static_cast<std::size_t>(beat)].drumCount > 0;
                // A kick with a snare on it may stand in for either.
                const std::string both = " kick with a snare";
                for (auto at = name.find(both); at != std::string::npos; at = name.find(both))
                    name.replace(at, both.size(), drums[static_cast<std::size_t>(asked)]);
                CAPTURE(beat, name);
                CHECK((name.find(drums[static_cast<std::size_t>(asked)]) != std::string::npos) == laid);
                for (int other = 0; other < 3; ++other)
                    if (other != asked)
                        CHECK(name.find(drums[static_cast<std::size_t>(other)]) == std::string::npos);
                named += laid ? 1 : 0;
                ahead += !laid && name.find("Flip") != std::string::npos ? 1 : 0;
            }
        }
        CHECK(named > 0);
        CHECK(ahead > 0);
    }
}

TEST_CASE("The strip names Flip's drums in a phrase Flip joined partway", "[ui][truth]") {
    using P = lc::ParamId;
    auto h = std::make_unique<lc::ui::Harness>();
    REQUIRE(h->loadFile(presetPath("jungle-break-chopper.json")));
    for (int frame = 0; frame < 60; ++frame) // into the phrase, which is four bars at 172 BPM
        h->refreshVisuals();
    lc::ui::Context ctx(*h);
    lc::ui::switchPlayer(ctx, true);
    lc::ui::selectGesture(ctx, 9);
    h->setParamLive(P::playerChance, 1);
    h->setParamLive(P::flipHits, static_cast<float>(lc::FlipHits::snares));
    int named = 0;
    for (int frame = 0; frame < 60 * 6; ++frame) {
        h->refreshVisuals();
        const auto& phrase = h->visuals().phrase;
        if (phrase.blockCount == 0 || phrase.blocks[0].performanceBeat <= 0)
            continue;
        for (int i = 0; i < phrase.blockCount; ++i) {
            const auto& block = phrase.blocks[static_cast<std::size_t>(i)];
            const auto name = lc::ui::beatName(ctx, block.performanceBeat);
            CAPTURE(frame, i, name);
            CHECK((name.find(" snare") != std::string::npos) == (block.drumCount > 0));
            named += block.drumCount > 0 ? 1 : 0;
        }
    }
    CHECK(named > 0);
}

TEST_CASE("Independent pads forecast and pin the values played through the matrix", "[ui][player]") {
    using P = lc::ParamId;
    auto h = std::make_unique<lc::ui::Harness>();
    REQUIRE(h->loadFile(presetPath("jungle-break-chopper.json")));
    lc::ui::Context ctx(*h);
    lc::ui::switchPlayer(ctx, true);
    lc::ui::selectGesture(ctx, 9);
    h->setParamLive(P::playerChance, .5f);
    h->setParamLive(P::macro1, 1);
    h->beginMatrixEdit();
    h->setModRoute(0, lc::makeRoute(lc::ModSource::macro1, P::playerChance, 1));
    h->setModRoute(1, lc::makeRoute(lc::ModSource::macro1, P::playerX, 1));
    h->endMatrixEdit();
    h->setPlaying(false);
    h->refreshVisuals();
    const auto expected = livecut::engine::performanceFrom(h->playedParams()).move(3, 4);
    CAPTURE(h->get(P::playerLocal), h->get(P::gesture), h->get(P::macro1), h->playedParams()[P::playerChance],
            h->playedParams()[P::playerX]);
    REQUIRE(expected.active);
    REQUIRE(expected.x > .99f);
    CHECK(lc::ui::beatName(ctx, 3).find("Flip") != std::string::npos);
    lc::ui::cycleBeat(ctx, 3);
    CHECK(h->get(P::pin3) == static_cast<float>(livecut::engine::encodePin(expected)));
}
