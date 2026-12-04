// SPDX-License-Identifier: GPL-3.0-or-later
// The stage is the truth: with the real plug-in cutting a break (the off-screen harness), the phrase the editor draws
// ahead of the playhead (the forecast, merged with what the engine has planned) is the phrase the plug-in then cuts,
// block for block and cut for cut, and the playhead sits where the host's beat is heard.
#include "harness.h"
#include "lc/ui/editor.h"
#include "phrase.h"
#include "theme.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <map>
#include <memory>
#include <string>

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
    for (const char* file : {"jungle-amen-chopper.json", "pad-bounce-climb.json", "glitch-warpcut-drill.json",
                             "jungle-squarepusher-fill.json", "pad-rush-drop.json", "pad-loop-fold.json",
                             "jungle-syncopated-reverse.json"})
        checkDrawnIsPlayed(file, false);
    checkDrawnIsPlayed("jungle-amen-chopper.json", true);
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
