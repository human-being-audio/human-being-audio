// SPDX-License-Identifier: GPL-3.0-or-later
// Groove and Humanise through the Cutter: where its cuts open and what they hold.
#include "engine/AllocationCounter.h"
#include "engine/Cutter.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <vector>

using namespace livecut::engine;

namespace {
constexpr double kRate = 48000, kBpm = 172, kBeat = kRate * 60 / kBpm;
constexpr double kRest = std::numeric_limits<double>::quiet_NaN();

// A break that plays its sixteenths off the grid by these many milliseconds.
constexpr std::array<double, 16> kDrummer{0, 9, 14, 6, 11, kRest, 16, -5, -6, 8, 13, kRest, 9, 4, 15, 12};
constexpr std::array<double, 16> kStraight{};

struct Break {
    std::vector<std::int64_t> hits;
    std::vector<float> samples;
    Break(const std::array<double, 16>& late, int bars)
        : samples(static_cast<std::size_t>(std::ceil(bars * 4 * kBeat))) {
        for (int step = 0; step < bars * 16; ++step) {
            const double ms = late[static_cast<std::size_t>(step % 16)];
            if (std::isnan(ms))
                continue;
            hits.push_back(std::llround(step * kBeat / 4 + ms * kRate / 1000));
            for (int i = 0; i < 2400 && hits.back() + i < std::ssize(samples); ++i)
                samples[static_cast<std::size_t>(hits.back() + i)] +=
                    static_cast<float>(.5 * std::exp(-i / 420.) * std::cos((step % 3 == 0 ? .02 : .7) * i));
        }
    }
    std::int64_t nearest(std::int64_t frame) const {
        const auto after = std::ranges::lower_bound(hits, frame);
        if (after == hits.end())
            return hits.back();
        return after != hits.begin() && frame - *(after - 1) < *after - frame ? *(after - 1) : *after;
    }
};

struct Settings {
    Procedure procedure = Procedure::sqPusher;
    double groove = 0, humanise = 0, swing = 50;
    std::uint32_t seed = 5;
    std::size_t block = 64;
    bool routed = false; // by the matrix, which answers for each bar and block, and not by the setters
};
struct Routed final : Cutter::BlockSettingsSource {
    Cutter::CutSideSettings side;
    Cutter::CutSideSettings at(const Cutter::BlockPlanPoint&) noexcept HBA_NONBLOCKING override { return side; }
};
struct Played {
    std::vector<Cutter::PlayedCut> cuts;
    std::vector<float> out;
    std::size_t allocations = 0, queued = 0;
};
Played play(const Break& drums, const Settings& s) {
    auto cutter = std::make_unique<Cutter>();
    cutter->prepare(kRate);
    cutter->setProcedure(s.procedure);
    cutter->setUnitsPerBar(16);
    cutter->setSeed(s.seed);
    cutter->setSwing(s.swing);
    CutParameters cut;
    cut.minPhraseBars = cut.maxPhraseBars = 2;
    cutter->setParameters(cut);
    Routed matrix;
    if (s.routed) {
        matrix.side.cut = cut;
        matrix.side.swing = s.swing;
        matrix.side.groove = s.groove;
        matrix.side.humanise = s.humanise;
        cutter->setBlockSettingsSource(&matrix);
    } else {
        cutter->setGroove(s.groove);
        cutter->setHumanise(s.humanise);
    }
    Played played;
    played.out = drums.samples;
    auto right = played.out;
    played.cuts.reserve(4096);
    std::uint64_t taken = 0;
    for (std::size_t from = 0; from < played.out.size(); from += s.block) {
        const auto n = std::min(s.block, played.out.size() - from);
        const double beats = static_cast<double>(from) / kBeat, bar = std::floor(beats / 4 + 1e-9);
        {
            const testing::AllocationCounter counter;
            cutter->process(played.out.data() + from, right.data() + from, static_cast<int>(n), {kBpm, 4},
                            {static_cast<std::int64_t>(bar), std::max(0., beats - 4 * bar)});
            played.allocations += counter.count();
        }
        for (; taken < cutter->playedCutCount(); ++taken)
            played.cuts.push_back(*cutter->playedCut(taken));
    }
    CHECK(cutter->error() == Cutter::Error::none);
    played.queued = cutter->maximumQueuedPlans();
    return played;
}
double ms(std::int64_t frames) { return static_cast<double>(frames) * 1000 / kRate; }
constexpr std::int64_t kLearned = static_cast<std::int64_t>(2 * 4 * kBeat);
// Where a cut that opens on a sixteenth is due, in sixteenths from the start of the song.
double due(const Cutter::PlayedCut& cut) { return static_cast<double>(cut.phraseBar) * 16 + cut.start; }
bool whole(double x) { return std::abs(x - std::round(x)) < 1e-6; }
} // namespace

TEST_CASE("Groove opens each cut on the hit the break plays there, attack and all", "[groove]") {
    const auto procedure = GENERATE(Procedure::cutProc11, Procedure::warpCut, Procedure::sqPusher, Procedure::bounce);
    const double swing = GENERATE(50., 66.);
    const Break drums(kDrummer, 24);
    const auto measure = [&](double groove) {
        int cuts = 0, onHit = 0, inTime = 0;
        for (const auto& cut : play(drums, {.procedure = procedure, .groove = groove, .swing = swing}).cuts) {
            const double block = static_cast<double>(cut.phraseBar) * 16 + cut.blockStart;
            const auto isRest = [](double at) {
                return !whole(at) || std::isnan(kDrummer[static_cast<std::size_t>(std::llround(at)) % 16]);
            };
            if (cut.outputFrame < kLearned || isRest(block) || isRest(due(cut)))
                continue;
            ++cuts;
            // Its block's own hit comes 1 ms in, give or take the detector's half a millisecond.
            const auto source = std::llround(
                block * kBeat / 4 + kDrummer[static_cast<std::size_t>(std::llround(block)) % 16] * kRate / 1000);
            onHit += ms(source - cut.sourceFrame) >= 0 && ms(source - cut.sourceFrame) < 2;
            const auto place = std::llround(
                due(cut) * kBeat / 4 + kDrummer[static_cast<std::size_t>(std::llround(due(cut))) % 16] * kRate / 1000);
            inTime += std::abs(ms(place - cut.outputFrame)) < 2;
        }
        return std::tuple{cuts, onHit, inTime};
    };
    const auto [cuts, onHit, inTime] = measure(1);
    CAPTURE(static_cast<int>(procedure), swing, cuts);
    REQUIRE(cuts > 40);
    CHECK(onHit == cuts);
    CHECK(inTime == cuts);
    const auto [gridCuts, gridOnHit, gridInTime] = measure(0);
    CHECK(gridOnHit < gridCuts / 2);
    CHECK(gridInTime < gridCuts / 2);
}

TEST_CASE("Groove part way lies between Swing's place and the break's", "[groove]") {
    const Break drums(kDrummer, 16);
    std::map<std::pair<std::int64_t, double>, std::array<std::int64_t, 3>> places;
    const std::array<double, 3> amounts{0, .5, 1};
    for (std::size_t i = 0; i < amounts.size(); ++i)
        for (const auto& cut : play(drums, {.groove = amounts[i], .swing = 62}).cuts)
            if (cut.outputFrame > kLearned)
                places[{cut.phraseBar, cut.start}][i] = cut.outputFrame;
    int checked = 0;
    for (const auto& [where, at] : places) {
        if (at[0] == 0 || at[1] == 0 || at[2] == 0)
            continue;
        ++checked;
        CHECK(std::abs(ms(2 * at[1] - at[0] - at[2])) < .1);
    }
    CHECK(checked > 60);
}

TEST_CASE("On a break that is already straight, Groove moves nothing by more than its lead", "[groove]") {
    const Break drums(kStraight, 12);
    const auto off = play(drums, {}).cuts, on = play(drums, {.groove = 1}).cuts;
    REQUIRE(off.size() == on.size());
    for (std::size_t i = 0; i < off.size(); ++i) {
        CHECK(ms(off[i].outputFrame - on[i].outputFrame) >= -.1);
        CHECK(ms(off[i].outputFrame - on[i].outputFrame) <= 1.1);
        CHECK(off[i].start == on[i].start);
    }
}

TEST_CASE("Humanise loosens each cut's timing and level, never its pattern, the same way for a seed", "[groove]") {
    const auto procedure = GENERATE(Procedure::cutProc11, Procedure::warpCut, Procedure::sqPusher, Procedure::bounce);
    const Break drums(kStraight, 16);
    const auto tight = play(drums, {.procedure = procedure});
    const auto loose = play(drums, {.procedure = procedure, .humanise = 1});
    const auto again = play(drums, {.procedure = procedure, .humanise = 1, .block = 333});
    CAPTURE(static_cast<int>(procedure));
    REQUIRE(tight.cuts.size() == loose.cuts.size());
    REQUIRE(tight.cuts.size() == again.cuts.size());
    int late = 0, softer = 0, offBar = 0, moved = 0;
    double latest = 0, quietest = 1;
    for (std::size_t i = 0; i < tight.cuts.size(); ++i) {
        const auto &a = tight.cuts[i], &b = loose.cuts[i], &c = again.cuts[i];
        CHECK(a.start == b.start);
        CHECK(a.sourceFrame == b.sourceFrame);
        CHECK(std::abs(b.outputFrame - c.outputFrame) <= 1);
        CHECK(b.ll == c.ll);
        const double delay = ms(b.outputFrame - a.outputFrame), gain = a.ll > 0 ? b.ll / a.ll : 1;
        CHECK(delay >= 0);
        latest = std::max(latest, delay);
        quietest = std::min(quietest, gain);
        softer += gain < .97;
        if (whole(due(a) / 16))
            offBar += delay > .03;
        else {
            ++moved;
            late += delay > 1;
        }
    }
    CHECK(offBar == 0);
    CHECK(late > moved / 2);
    CHECK(latest <= ms(std::llround(Humanise::kDelayBeats * kBeat)) + .1);
    CHECK(latest > 10);
    CHECK(softer > std::ssize(tight.cuts) / 2);
    CHECK(quietest >= 1 - Humanise::kLevel - 1e-6);
}

TEST_CASE("Groove and Humanise moved by the matrix play as they do set there", "[groove]") {
    const Break drums(kDrummer, 12);
    const Settings set{.groove = .7, .humanise = 1, .swing = 60};
    auto routed = set;
    routed.routed = true;
    const auto expected = play(drums, set), heard = play(drums, routed);
    CHECK(heard.out == expected.out);
    CHECK(heard.out != play(drums, {.groove = .7, .swing = 60}).out);
}

TEST_CASE("Groove and Humanise need no allocation and keep the plan queue short", "[groove][allocations]") {
    const Break drums(kDrummer, 12);
    const auto played = play(drums, {.groove = .7, .humanise = 1, .swing = 75});
    CHECK(played.allocations == 0);
    CHECK(played.queued <= 6);
}

TEST_CASE("Turning Groove or Humanise on and off never moves the phrase", "[groove]") {
    const Break drums(kDrummer, 24);
    const bool groove = GENERATE(true, false);
    Cutter cutter;
    cutter.prepare(kRate);
    cutter.setProcedure(Procedure::cutProc11);
    cutter.setUnitsPerBar(16);
    CutParameters cut;
    cut.minPhraseBars = cut.maxPhraseBars = 8;
    cutter.setParameters(cut);
    double before = 0;
    int turns = 0;
    bool bad = false;
    for (std::size_t i = 0; i < drums.samples.size(); ++i) {
        // Thrown mid-bar and taken at the next line, three bars apart, inside one phrase.
        const double beats = static_cast<double>(i) / kBeat, bar = std::floor(beats / 4 + 1e-9);
        const bool on = static_cast<int>((beats + 1.3) / 12) % 2 == 1;
        if (groove)
            cutter.setGroove(on ? 1 : 0);
        else
            cutter.setHumanise(on ? 1 : 0);
        float left = drums.samples[i], right = left;
        cutter.process(&left, &right, 1, {kBpm, 4}, {static_cast<std::int64_t>(bar), std::max(0., beats - 4 * bar)});
        const double position = cutter.logicalPositionInPhrase();
        const double step = position - before;
        // Two neighbouring steps can lie no closer than a tenth of a sixteenth, so no frame counts for more than ten.
        bad |= position > 1 && before > 0 && (step < -1e-9 || step > 10 * 4 / kBeat);
        turns += on;
        before = position < 127 ? position : 0;
        if (cutter.error() != Cutter::Error::none)
            FAIL("source or queue error");
    }
    CHECK_FALSE(bad);
    CHECK(turns > 100000);
}

TEST_CASE("Where Rush and Loops play the track, Groove leaves it untouched", "[groove]") {
    const auto procedure = GENERATE(Procedure::rush, Procedure::loops);
    const double humanise = GENERATE(0., 1.);
    const Break drums(kDrummer, 16);
    const auto track = [&](const Settings& s) {
        const auto out = play(drums, s).out;
        std::size_t same = 0;
        for (std::size_t i = 0; i < out.size(); ++i)
            same += out[i] == drums.samples[i];
        return static_cast<double>(same) / static_cast<double>(out.size());
    };
    CAPTURE(static_cast<int>(procedure), humanise);
    const auto plain = track({.procedure = procedure});
    REQUIRE(plain > .3);
    CHECK(track({.procedure = procedure, .groove = 1, .humanise = humanise}) > plain - .05);
}

TEST_CASE("Flip lays its drums on the break's own timing, and Humanise loosens them", "[groove][performance]") {
    // Where each drum Flip laid was played: its bar, its eighth of a beat, and milliseconds from the straight one.
    struct Laid {
        std::int64_t bar;
        int eighth;
        double late;
    };
    const Break drums(kDrummer, 16);
    const auto perform = [&](double groove, double humanise) {
        auto cutter = std::make_unique<Cutter>();
        cutter->prepare(kRate);
        Performance performance;
        performance.enabled = true;
        performance.pins.fill(encodePin({true, Gesture::flip, .25f, .5f, 1}));
        cutter->setPerformance(performance);
        cutter->setGroove(groove);
        cutter->setHumanise(humanise);
        auto report = std::make_unique<lc::PhraseReport>();
        std::vector<Laid> laid;
        std::int64_t starts = 0;
        for (std::size_t i = 0; i < drums.samples.size(); ++i) {
            const double beats = static_cast<double>(i) / kBeat, bar = std::floor(beats / 4 + 1e-9);
            float left = drums.samples[i], right = left;
            cutter->process(&left, &right, 1, {kBpm, 4},
                            {static_cast<std::int64_t>(bar), std::max(0., beats - 4 * bar)});
            const auto cursor = cutter->sliceCursor();
            if (cursor.performance && cursor.age == 0)
                starts = static_cast<std::int64_t>(i);
            if (!cursor.performance || cursor.age != cursor.frames - 1)
                continue;
            cutter->reportPhrase(*report);
            const auto& block = report->blocks[static_cast<std::size_t>(report->blockCount - 1)];
            for (std::size_t n = 0; n < block.drumCount; ++n) {
                const double at = static_cast<double>(starts) + static_cast<double>(block.drums[n].at) * cursor.frames;
                const double eighth =
                    std::round(static_cast<double>(starts) * 4 / kBeat) * 2 + std::round(block.drums[n].at * 8);
                laid.push_back({static_cast<std::int64_t>(eighth) / 32, static_cast<int>(eighth) % 32,
                                ms(std::llround(at - eighth * kBeat / 8))});
            }
        }
        CHECK(cutter->error() == Cutter::Error::none);
        return laid;
    };
    const auto straight = perform(0, 0), grooved = perform(1, 0), loose = perform(0, 1);
    REQUIRE(straight.size() > 60);
    REQUIRE(straight.size() == grooved.size());
    REQUIRE(straight.size() == loose.size());
    int onBreak = 0, played = 0, moved = 0;
    for (std::size_t i = 0; i < straight.size(); ++i) {
        CHECK(std::abs(straight[i].late) < .1);
        CHECK(loose[i].late > -.1);
        CHECK(loose[i].late < ms(std::llround(Humanise::kDelayBeats * kBeat)) + .1);
        moved += loose[i].late > .5;
        const auto hit = kDrummer[static_cast<std::size_t>(grooved[i].eighth / 2)];
        if (grooved[i].bar < 3 || grooved[i].eighth % 2 != 0 || std::isnan(hit))
            continue;
        ++played;
        onBreak += std::abs(grooved[i].late - hit) < 2;
    }
    CHECK(played > 15);
    CHECK(onBreak == played);
    CHECK(moved > std::ssize(loose) / 2);
}
