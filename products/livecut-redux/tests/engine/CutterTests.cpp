// SPDX-License-Identifier: GPL-3.0-or-later

#include "AllocationCounter.h"
#include "engine/Cutter.h"

#include <lc/telemetry.h>

#include <hba/core/test/sweep.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

using namespace livecut::engine;
using livecut::engine::testing::AllocationCounter;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr double sampleRate = 48000.0;

// A host transport playing at a steady tempo.
struct Host
{
    double bpm = 120.0;
    double beatsPerBar = 4.0;
    double beats = 0.0; // quarter notes since bar 0

    Timing timing() const { return { bpm, beatsPerBar }; }

    Position position() const
    {
        const auto bar = std::floor (beats / beatsPerBar);
        return { static_cast<std::int64_t> (bar), beats - bar * beatsPerBar };
    }

    void advance (int samples) { beats += samples * bpm / 60.0 / sampleRate; }
};

struct Buffer
{
    explicit Buffer (int samples) : left (static_cast<std::size_t> (samples)), right (static_cast<std::size_t> (samples))
    {
        for (std::size_t i = 0; i < left.size(); ++i)
        {
            left[i] = std::sin (0.01f * static_cast<float> (i));
            right[i] = std::cos (0.013f * static_cast<float> (i));
        }
    }

    bool operator== (const Buffer& other) const
    {
        return std::memcmp (left.data(), other.left.data(), left.size() * sizeof (float)) == 0
            && std::memcmp (right.data(), other.right.data(), right.size() * sizeof (float)) == 0;
    }

    std::vector<float> left, right;
};

void run (Cutter& cutter, Host& host, Buffer& buffer)
{
    cutter.process (buffer.left.data(), buffer.right.data(), static_cast<int> (buffer.left.size()), host.timing(), host.position());
    host.advance (static_cast<int> (buffer.left.size()));
}

void runSamples (Cutter& cutter, Host& host, int samples, int bufferSize = 32)
{
    for (int done = 0; done < samples; done += bufferSize)
    {
        Buffer buffer (std::min (bufferSize, samples - done));
        run (cutter, host, buffer);
    }
}

int samplesPerBar (const Host& host)
{
    return static_cast<int> (std::lround (host.beatsPerBar * 60.0 / host.bpm * sampleRate));
}
} // namespace

TEST_CASE ("Cutting starts on the first sample when playback starts on a bar line", "[cutter]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;

    runSamples (cutter, host, 1);

    CHECK (cutter.isCutting());
    CHECK (cutter.phraseStartBar() == 0);
    CHECK_THAT (cutter.blockStartUnits(), WithinAbs (0.0, 1.0e-9));
}

TEST_CASE ("Starting between units plays the input live until the next unit", "[cutter]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    host.beats = 0.1; // 0.4 beats before the second unit at 8 units per bar

    Buffer buffer (9600);
    const auto untouched = buffer;
    run (cutter, host, buffer);

    CHECK (buffer == untouched);
    CHECK_FALSE (cutter.isCutting());

    runSamples (cutter, host, 1);
    CHECK (cutter.isCutting());
    CHECK_THAT (cutter.blockStartUnits(), WithinAbs (1.0, 1.0e-9));
}

TEST_CASE ("Blocks run back to back and every phrase ends on a bar line", "[cutter]")
{
    const auto procedure = GENERATE (Procedure::cutProc11, Procedure::warpCut, Procedure::sqPusher, Procedure::bounce);
    const auto unitsPerBar = HBA_SWEEP(6, 8, 16, 32);
    Cutter cutter;
    cutter.prepare (sampleRate);
    cutter.setProcedure (procedure);
    cutter.setUnitsPerBar (unitsPerBar);
    Host host;

    std::int64_t lastPhrase = -1;
    int blocks = 0;

    for (int buffer = 0; buffer < 16 * 96000 / 32; ++buffer)
    {
        const auto previousStart = cutter.blockStartUnits();
        const auto previousCuts = std::vector<Cut> (cutter.currentCuts().begin(), cutter.currentCuts().end());
        runSamples (cutter, host, 32);
        REQUIRE (cutter.isCutting());

        if (cutter.phraseStartBar() != lastPhrase)
        {
            // The previous phrase's last block must end exactly where the new phrase begins.
            if (lastPhrase >= 0)
            {
                const auto previousPhraseUnits = static_cast<double> ((cutter.phraseStartBar() - lastPhrase) * unitsPerBar);
                REQUIRE_THAT (previousStart + totalUnits (previousCuts), WithinAbs (previousPhraseUnits, 1.0e-6));
            }

            REQUIRE_THAT (cutter.blockStartUnits(), WithinAbs (0.0, 1.0e-9));
            lastPhrase = cutter.phraseStartBar();
            ++blocks;
        }
        else if (std::abs (cutter.blockStartUnits() - previousStart) > 1.0e-9)
        {
            REQUIRE_THAT (cutter.blockStartUnits(), WithinAbs (previousStart + totalUnits (previousCuts), 1.0e-6));
            ++blocks;
        }
    }

    CHECK (blocks > 16);
}

TEST_CASE ("The time signature sets the length of a bar", "[cutter]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    cutter.setUnitsPerBar (6);
    Host host;
    host.beatsPerBar = 3.0; // 3/4: two units per beat, 12000 samples per unit at 120 BPM

    runSamples (cutter, host, 1);
    REQUIRE (cutter.isCutting());

    int samples = 0;

    for (const auto& cut : cutter.player().cuts())
        samples += cut.size;

    CHECK (samples == std::lround (totalUnits (cutter.currentCuts()) * 12000.0));
}

TEST_CASE ("A jump in the host position restarts phrasing in the new bar", "[cutter]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    runSamples (cutter, host, 2 * samplesPerBar (host));
    REQUIRE (cutter.isCutting());

    host.beats = 10 * 4.0 + 0.3; // bar 10, 0.2 beats before its second unit
    runSamples (cutter, host, 32);
    CHECK_FALSE (cutter.isCutting());

    runSamples (cutter, host, 9600);
    CHECK (cutter.isCutting());
    CHECK (cutter.phraseStartBar() == 10);
}

TEST_CASE("A place that moves over a bar line though the host plays on starts that bar once", "[cutter]") {
    // Up to the line and on over it, or past it and back before it, in the middle of a phrase four bars long.
    const auto by = GENERATE(0.05, -0.05);
    CAPTURE(by);
    struct Bars final : Cutter::Observer {
        std::array<int, 4> bars{};
        int resets = 0;
        void barStarted(int, std::int64_t bar) noexcept HBA_NONBLOCKING override {
            ++bars[static_cast<std::size_t>(std::clamp<std::int64_t>(bar, 0, 3))];
        }
        void discontinuity(int) noexcept HBA_NONBLOCKING override { ++resets; }
        void phraseCompleted(int) noexcept HBA_NONBLOCKING override {}
        void phraseStarted(int, bool) noexcept HBA_NONBLOCKING override {}
        void processOutput(int, float, float, float&, float&) noexcept HBA_NONBLOCKING override {}
    } events;
    Cutter cutter;
    cutter.prepare(sampleRate);
    CutParameters params;
    params.minPhraseBars = params.maxPhraseBars = 4;
    cutter.setParameters(params);
    Host host;
    const auto play = [&](double beats, double step) {
        Buffer buffer(static_cast<int>(std::lround(beats * 60.0 / host.bpm * sampleRate)));
        const auto first = cutter.nextInputFrame();
        host.beats += step;
        cutter.beginRenderContext(host.timing(), host.position(), first, 0, &events, std::nullopt, step);
        for (std::size_t i = 0; i < buffer.left.size(); ++i) {
            const auto frame = first + static_cast<std::int64_t>(i);
            REQUIRE(cutter.ingestInputFrame(frame, {buffer.left[i], buffer.right[i]}));
            cutter.renderOne(frame, buffer.left[i], buffer.right[i], static_cast<int>(i), &events);
        }
        const auto count = static_cast<int>(buffer.left.size());
        cutter.endRenderContext(count, &events);
        host.advance(count);
    };
    play(2.0, 0.0);
    cutter.setUnitsPerBar(16); // waits for the next bar line
    play(2.0 - by / 2.0, 0.0);
    CHECK(cutter.activeUnitsPerBar() == (by < 0.0 ? 16 : 8));
    play(2.0, by);

    CHECK(events.resets == 1); // as it started
    CHECK(cutter.phraseStartBar() == 0);
    CHECK(events.bars == std::array<int, 4>{1, 1, 0, 0});
    CHECK(cutter.activeUnitsPerBar() == 16);
    CHECK_THAT(cutter.logicalPositionInPhrase(), WithinAbs((6.0 + by / 2.0) * 4.0, 1.0e-6));
}

TEST_CASE ("The same seed and position always cut the same way", "[cutter]")
{
    const auto procedure = GENERATE (Procedure::cutProc11, Procedure::warpCut, Procedure::sqPusher, Procedure::bounce);
    CutParameters params;
    params.minCents = -300.0f;
    params.maxCents = 300.0f;
    params.minAmp = 0.5f;

    auto render = [&] (std::uint32_t seed)
    {
        Cutter cutter;
        cutter.prepare (sampleRate);
        cutter.setProcedure (procedure);
        cutter.setParameters (params);
        cutter.setSeed (seed);
        Host host;
        std::vector<float> output;

        for (int i = 0; i < 8 * 96000 / 512; ++i)
        {
            Buffer buffer (512);
            run (cutter, host, buffer);
            output.insert (output.end(), buffer.left.begin(), buffer.left.end());
        }

        return output;
    };

    const auto first = render (3);
    const auto second = render (3);
    const auto other = render (4);

    CHECK (std::memcmp (first.data(), second.data(), first.size() * sizeof (float)) == 0);
    CHECK (std::memcmp (first.data(), other.data(), first.size() * sizeof (float)) != 0);
}

TEST_CASE("Mode and seed changes land on the next beat while subdivision changes land on the next bar line",
          "[cutter]") {
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    const auto bar = samplesPerBar (host);
    const auto beat = bar / 4;

    // 1.5 beats into bar 0: request a mode change, seed change, and grid change.
    runSamples(cutter, host, beat + beat / 2);
    cutter.setProcedure (Procedure::sqPusher);
    cutter.setSeed(42);
    cutter.setUnitsPerBar (16);
    runSamples(cutter, host, beat / 2 - 32);

    // Still before beat 2: none of them has landed yet.
    CHECK (cutter.activeProcedure() == Procedure::cutProc11);
    CHECK(cutter.activeSeed() == 1);
    CHECK (cutter.activeUnitsPerBar() == 8);

    // Crossing beat 2: mode and seed land immediately; grid waits for the bar line.
    runSamples (cutter, host, 64);
    CHECK(cutter.activeProcedure() == Procedure::sqPusher);
    CHECK(cutter.activeSeed() == 42);
    CHECK(cutter.activeUnitsPerBar() == 8);

    // Crossing the bar line: grid lands cleanly on the bar.
    runSamples(cutter, host, 2 * beat);
    CHECK (cutter.activeProcedure() == Procedure::sqPusher);
    CHECK(cutter.activeSeed() == 42);
    CHECK (cutter.activeUnitsPerBar() == 16);
    CHECK_THAT (std::fmod (cutter.blockStartUnits(), 16.0), WithinAbs (0.0, 1.0e-9));
}

TEST_CASE("Turning Straight on mid-phrase evens the next blocks without restarting the phrase", "[cutter]") {
    constexpr int unitsPerBar = 16;
    constexpr std::int64_t phraseBars = 4;

    // Glitch for a bar, then four more bars with Straight switched on or left off.
    // Returns every block that started after the switch.
    auto play = [](bool straight) {
        Cutter cutter;
        cutter.prepare(sampleRate);
        cutter.setProcedure(Procedure::sqPusher);
        cutter.setUnitsPerBar(unitsPerBar);
        CutParameters params;
        params.activity = 0.95;
        params.minPhraseBars = params.maxPhraseBars = static_cast<int>(phraseBars);
        cutter.setParameters(params);
        Host host;
        const auto bar = samplesPerBar(host);
        runSamples(cutter, host, bar);
        REQUIRE(cutter.isCutting());
        REQUIRE(cutter.phraseStartBar() == 0);
        const auto phrase = cutter.phraseNumber();

        params.straight = straight;
        cutter.setParameters(params);
        std::vector<std::vector<Cut>> blocks;
        auto lastStart = cutter.blockStartUnits();

        const auto finite = [](float sample) { return std::isfinite(sample); };

        for (int done = bar; done < 5 * bar; done += 32) {
            const auto nextPhrase = done >= phraseBars * bar;
            Buffer buffer(32);
            run(cutter, host, buffer);
            REQUIRE(cutter.isCutting());
            REQUIRE(cutter.error() == Cutter::Error::none);
            REQUIRE(cutter.phraseStartBar() == (nextPhrase ? phraseBars : 0));
            REQUIRE(cutter.phraseNumber() == phrase + (nextPhrase ? 1u : 0u));
            REQUIRE(std::all_of(buffer.left.begin(), buffer.left.end(), finite));
            REQUIRE(std::all_of(buffer.right.begin(), buffer.right.end(), finite));

            const auto start = static_cast<double>(cutter.phraseStartBar() * unitsPerBar) + cutter.blockStartUnits();

            if (std::abs(start - lastStart) > 1.0e-9) {
                blocks.emplace_back(cutter.currentCuts().begin(), cutter.currentCuts().end());
                lastStart = start;
            }
        }

        return blocks;
    };

    // 1/64 of a beat is the finest even division the pad's grids reach.
    const auto evenCuts = [](const std::vector<std::vector<Cut>>& blocks) {
        for (const auto& cuts : blocks)
            for (const auto& cut : cuts) {
                const auto sixtyFourths = cut.units * 4.0 / unitsPerBar * 64.0;

                if (std::abs(sixtyFourths - std::round(sixtyFourths)) > 1.0e-9)
                    return false;
            }

        return true;
    };

    const auto straight = play(true);
    REQUIRE(straight.size() > 8);
    CHECK(evenCuts(straight));
    // Left off, the phrase's last bar plays a tuplet fill, so the evenness above is Straight's.
    CHECK_FALSE(evenCuts(play(false)));
}

TEST_CASE ("Cutting never allocates memory", "[cutter]")
{
    const auto procedure = GENERATE (Procedure::cutProc11, Procedure::warpCut, Procedure::sqPusher, Procedure::bounce);
    Cutter cutter;
    cutter.prepare (sampleRate);
    cutter.setProcedure (procedure);
    cutter.setUnitsPerBar (32);
    CutParameters params;
    params.ratchetChance = 1.0;
    params.stutterChance = 1.0;
    params.stutterArea = 1.0;
    params.maxPhraseBars = 8;
    params.minCents = -1200.0f;
    params.maxCents = 2400.0f;
    cutter.setParameters (params);
    CrusherParameters crusher;
    crusher.enabled = true;
    crusher.minBits = 2.0f;
    crusher.minHz = 2000.0;
    cutter.setCrusher (crusher);
    CombParameters comb;
    comb.enabled = true;
    comb.type = CombParameters::Type::feedBack;
    comb.minDelayMs = 1.0f;
    comb.maxDelayMs = 50.0f;
    cutter.setComb (comb);
    Host host;
    Buffer buffer (256);

    AllocationCounter allocations;
    std::size_t largestBlock = 0;
    constexpr int buffers = 32 * 96000 / 256;

    for (int i = 0; i < buffers; ++i)
    {
        // Exercise the transitions too: a subdivision change, a jump and a tempo change.
        if (i == buffers / 4)
            cutter.setUnitsPerBar (16);

        if (i == buffers / 2)
            host.beats += 7.3;

        if (i == 3 * buffers / 4)
            host.bpm = 90.0;

        cutter.process (buffer.left.data(), buffer.right.data(), 256, host.timing(), host.position());
        host.advance (256);
        largestBlock = std::max (largestBlock, cutter.currentCuts().size());
    }

    CHECK (allocations.count() == 0);
    CHECK (cutter.isCutting());

    // Make sure stutters and rolls, not just short blocks, were exercised. At 32
    // units per bar every WarpCut block is under a beat, so its rolls top out at 16.
    const auto expectedLargest = procedure == Procedure::cutProc11 ? 5u
                               : procedure == Procedure::warpCut  ? 16u
                               : procedure == Procedure::bounce   ? 12u
                                                                  : 4u;
    CHECK (largestBlock >= expectedLargest);
}

TEST_CASE("Rush, Loops and Tape's stops never allocate memory", "[cutter]") {
    const auto program = GENERATE(0, 1, 2);
    Cutter cutter;
    cutter.prepare(sampleRate);
    cutter.setUnitsPerBar(16);
    CutParameters params;
    params.maxPhraseBars = 4;
    params.rollBeats = 3.0;
    params.loopBars = 0.25;
    params.loopDepth = 3;
    cutter.setParameters(params);
    if (program == 0)
        cutter.setProcedure(Procedure::rush);
    if (program == 1)
        cutter.setProcedure(Procedure::loops);
    if (program == 2) {
        FractureParameters fracture;
        fracture.procedure = FractureProcedure::tapeCut;
        fracture.tape.layout = FractureParameters::Tape::Layout::stops;
        fracture.tape.stopDensity = 4.0f;
        cutter.setFracture(fracture);
    }
    Host host;
    Buffer buffer(256);

    AllocationCounter allocations;
    bool sawUnfaded = false, sawReplay = false, sawStop = false;
    constexpr int buffers = 32 * 96000 / 256;

    for (int i = 0; i < buffers; ++i) {
        if (i == buffers / 2)
            host.beats += 7.3;

        if (i == 3 * buffers / 4)
            host.bpm = 90.0;

        cutter.process(buffer.left.data(), buffer.right.data(), 256, host.timing(), host.position());
        host.advance(256);
        for (const auto& cut : cutter.currentCuts()) {
            sawUnfaded = sawUnfaded || !cut.fade;
            sawReplay = sawReplay || cut.loopLevel > 0;
            sawStop = sawStop || cut.tape == TapeMotion::stop;
        }
    }

    CHECK(allocations.count() == 0);
    CHECK(cutter.isCutting());
    // Each program's own machinery ran: Rush's unfaded rolls, Loops' replays of its capture, Tape's brakes.
    CHECK((program == 0 ? sawUnfaded : program == 1 ? sawReplay : sawStop));
}

TEST_CASE ("Bars too long for the recording buffer pass through untouched", "[cutter]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    host.bpm = 20.0; // a 12 second bar of 4/4

    Buffer buffer (512);
    const auto untouched = buffer;
    run (cutter, host, buffer);

    CHECK_FALSE (cutter.isTimingSupported());
    CHECK_FALSE (cutter.isCutting());
    CHECK (buffer == untouched);
}

TEST_CASE ("Changes made while stopped are in place before cutting resumes mid-bar", "[cutter]")
{
    const auto procedure = GENERATE (Procedure::cutProc11, Procedure::warpCut, Procedure::sqPusher, Procedure::bounce);
    Cutter cutter;
    cutter.prepare (sampleRate);
    cutter.setProcedure (procedure);
    CutParameters params;
    params.minPhraseBars = 1;
    params.maxPhraseBars = 1;
    cutter.setParameters (params);
    cutter.setUnitsPerBar (16);
    Host host;
    runSamples (cutter, host, samplesPerBar (host));
    REQUIRE (cutter.activeUnitsPerBar() == 16);

    cutter.reset();
    cutter.setUnitsPerBar (8);
    host.beats = 5 * 4.0 + 3.0; // bar 5, beat 4: unit 6 at 8 units per bar

    REQUIRE_NOTHROW (runSamples (cutter, host, 1));
    CHECK (cutter.isCutting());
    CHECK (cutter.activeUnitsPerBar() == 8);
    CHECK (cutter.phraseStartBar() == 5);
    CHECK_THAT (cutter.blockStartUnits(), WithinAbs (6.0, 1.0e-9));
    REQUIRE_NOTHROW (runSamples (cutter, host, 2 * samplesPerBar (host)));
}

// A host whose bar start lags behind its position, or a count-in before bar 0, reports beats outside the bar.
TEST_CASE ("Host positions outside the bar are counted into the right bar", "[cutter]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    const Host host;
    float left[1] {};
    float right[1] {};

    cutter.process (left, right, 1, host.timing(), Position { 3, 9.0 }); // really bar 5, beat 2
    CHECK (cutter.isCutting());
    CHECK (cutter.phraseStartBar() == 5);
    CHECK_THAT (cutter.blockStartUnits(), WithinAbs (2.0, 1.0e-9));

    cutter.reset();
    cutter.process (left, right, 1, host.timing(), Position { 2, -1.0 }); // really bar 1, beat 4
    CHECK (cutter.isCutting());
    CHECK (cutter.phraseStartBar() == 1);
    CHECK_THAT (cutter.blockStartUnits(), WithinAbs (6.0, 1.0e-9));
}

TEST_CASE ("A tempo drop part way through a block doesn't leave it silent", "[cutter]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    cutter.setFadeMilliseconds (0.0);
    Host host;
    std::vector<float> left (512, 0.5f);
    std::vector<float> right (512, 0.5f);

    cutter.process (left.data(), right.data(), 512, host.timing(), host.position());
    host.advance (512);
    host.bpm = 60.0;

    int longestSilence = 0;
    int silence = 0;

    for (int i = 0; i < 2 * 4 * 48000 / 512; ++i)
    {
        std::fill (left.begin(), left.end(), 0.5f);
        std::fill (right.begin(), right.end(), 0.5f);
        cutter.process (left.data(), right.data(), 512, host.timing(), host.position());
        host.advance (512);
        REQUIRE (cutter.isCutting());

        for (const auto sample : left)
        {
            silence = std::abs (sample) > 0.0f ? 0 : silence + 1;
            longestSilence = std::max (longestSilence, silence);
        }
    }

    // With the gate fully open, the only silent samples are the single first sample of each cut's fade-in.
    CHECK (longestSilence <= 1);
}

TEST_CASE ("Effects receive a block's settings before its first cut", "[cutter][effects]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    CrusherParameters crusher;
    crusher.enabled = true;
    crusher.minBits = 4.0f;
    crusher.maxBits = 4.0f;
    cutter.setCrusher (crusher);
    Host host;

    runSamples (cutter, host, 1);

    REQUIRE (cutter.isCutting());
    CHECK_THAT (cutter.crusher().bits(), WithinAbs (4.0, 1.0e-12));
}

TEST_CASE ("Effect settings step evenly from cut to cut through a block", "[cutter][effects]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    cutter.setProcedure (Procedure::warpCut);
    CutParameters params;
    params.straightChance = 0.0; // every block is a roll of at least 4 cuts
    cutter.setParameters (params);
    CombParameters comb;
    comb.minDelayMs = 5.0f;
    comb.maxDelayMs = 45.0f;
    cutter.setComb (comb);
    Host host;

    runSamples (cutter, host, 1);
    REQUIRE (cutter.player().cuts().size() >= 4);

    std::vector<double> delays;
    std::size_t lastCut = cutter.player().currentCut();
    delays.push_back (cutter.comb().delaySamples());

    while (delays.size() < 4)
    {
        runSamples (cutter, host, 1, 1);

        if (cutter.player().currentCut() != lastCut)
        {
            lastCut = cutter.player().currentCut();
            delays.push_back (cutter.comb().delaySamples());
        }
    }

    REQUIRE (std::abs (delays[1] - delays[0]) > 1.0e-6);
    CHECK_THAT (delays[2] - delays[1], WithinAbs (delays[1] - delays[0], 1.0e-6));
    CHECK_THAT (delays[3] - delays[2], WithinAbs (delays[1] - delays[0], 1.0e-6));
}

TEST_CASE ("Switching an effect on or off leaves the cuts unchanged", "[cutter][effects]")
{
    auto cutSequence = [] (bool effectsOn)
    {
        Cutter cutter;
        cutter.prepare (sampleRate);
        CrusherParameters crusher;
        crusher.enabled = effectsOn;
        crusher.minBits = 3.0f;
        cutter.setCrusher (crusher);
        CombParameters comb;
        comb.enabled = effectsOn;
        cutter.setComb (comb);
        Host host;
        std::vector<double> starts;

        for (int i = 0; i < 8 * 96000 / 64; ++i)
        {
            runSamples (cutter, host, 64);
            starts.push_back (cutter.blockStartUnits() + 1000.0 * static_cast<double> (cutter.phraseStartBar()));
        }

        return starts;
    };

    CHECK (cutSequence (false) == cutSequence (true));
}

TEST_CASE ("An enabled crusher quantises the cut audio", "[cutter][effects]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    CrusherParameters crusher;
    crusher.enabled = true;
    crusher.minBits = 2.0f;
    crusher.maxBits = 2.0f;
    cutter.setCrusher (crusher);
    Host host;

    Buffer buffer (4800);
    run (cutter, host, buffer);

    REQUIRE (cutter.isCutting());

    for (const auto sample : buffer.left)
        REQUIRE_THAT (std::fmod (std::abs (sample) + 1.0e-6, 0.5), WithinAbs (0.0, 1.0e-4));
}

TEST_CASE ("The cutter reports where it is in the phrase", "[cutter]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;

    runSamples (cutter, host, 18000); // 1.5 units at 8 units per bar and 120 BPM

    REQUIRE (cutter.isCutting());
    CHECK (cutter.phraseBarCount() >= 1);
    CHECK_THAT (cutter.positionInPhrase(), WithinAbs (1.5, 1.0e-3));
    CHECK (cutter.blockEndUnits() > cutter.blockStartUnits());
}

TEST_CASE ("A halftime bar near the longest supported bar stays in the buffer and sounds", "[cutter]")
{
    CHECK (static_cast<int> (Procedure::bounce) == 3);
    Cutter cutter;
    cutter.prepare (sampleRate);
    cutter.setProcedure (Procedure::bounce);
    cutter.setFadeMilliseconds (0.0);
    CutParameters params;
    params.halftimeChance = 1.0;
    params.ratchetChance = 0.0;
    params.minPhraseBars = params.maxPhraseBars = 2;
    cutter.setParameters (params);
    Host host;
    host.bpm = 31.0;
    const auto barSamples = samplesPerBar (host);
    REQUIRE (barSamples / sampleRate < Cutter::maxBarSeconds);

    for (int done = 0; done < barSamples; done += 256)
    {
        Buffer buffer (std::min (256, barSamples - done));
        std::fill (buffer.left.begin(), buffer.left.end(), 0.5f);
        std::fill (buffer.right.begin(), buffer.right.end(), 0.5f);
        run (cutter, host, buffer);

        REQUIRE (cutter.isTimingSupported());
        REQUIRE (cutter.isCutting());
        REQUIRE (cutter.activeProcedure() == Procedure::bounce);
        REQUIRE (cutter.currentCuts().size() == 1);
        REQUIRE_THAT (cutter.blockStartUnits(), WithinAbs (0.0, 1.0e-9));
        REQUIRE_THAT (cutter.currentCuts()[0].units, WithinAbs (8.0, 1.0e-9));
        REQUIRE_THAT (cutter.currentCuts()[0].cents, WithinAbs (-1200.0, 1.0e-6));

        for (std::size_t i = 0; i < buffer.left.size(); ++i)
        {
            if (done + static_cast<int> (i) < barSamples / 2)
                continue;

            REQUIRE (std::abs (buffer.left[i]) > 0.1f);
            REQUIRE (std::abs (buffer.right[i]) > 0.1f);
        }
    }
}

TEST_CASE ("Phrase events report every in-buffer boundary before its output sample", "[cutter][capture]")
{
    struct Events final : Cutter::Observer
    {
        void discontinuity(int offset) noexcept HBA_NONBLOCKING override {
            if (resetCount < resets.size())
                resets[resetCount] = offset;
            ++resetCount;
        }
        void phraseCompleted(int) noexcept HBA_NONBLOCKING override {}
        void phraseStarted(int offset, bool full) noexcept HBA_NONBLOCKING override {
            if (startCount < starts.size())
                starts[startCount] = {offset, full};
            ++startCount;
        }
        void processOutput(int, float, float, float&, float&) noexcept HBA_NONBLOCKING override { ++samples; }
        std::array<int, 8> resets{};
        std::size_t resetCount = 0;
        int samples = 0;
        std::array<std::pair<int, bool>, 8> starts{};
        std::size_t startCount = 0;
    } events;
    Cutter cutter;
    cutter.prepare (8000.0); // 16000 samples per 4/4 bar at 120 BPM
    CutParameters params;
    params.minPhraseBars = params.maxPhraseBars = 1;
    cutter.setParameters(params);
    Buffer buffer (49001);
    cutter.process (buffer.left.data(), buffer.right.data(), 49001, { 120.0, 4.0 }, { 0, 0.0 }, &events);
    REQUIRE(events.startCount == 4);
    for (int phrase = 0; phrase < 4; ++phrase)
    {
        CHECK (events.starts[static_cast<std::size_t> (phrase)].first == phrase * 16000);
        CHECK (events.starts[static_cast<std::size_t> (phrase)].second);
    }
    CHECK(events.samples == 49001);
    REQUIRE(events.resetCount == 1);
    CHECK (events.resets[0] == 0);

    events.startCount = 0;
    events.resetCount = 0;
    cutter.process (buffer.left.data(), buffer.right.data(), 17000, { 120.0, 4.0 }, { 20, 1.0 }, &events);
    REQUIRE(events.resetCount == 1);
    REQUIRE(events.startCount == 2);
    CHECK (events.starts[0].first == 0);
    CHECK_FALSE (events.starts[0].second); // unit 2 is a partial phrase
    CHECK (events.starts[1].first == 12000);
    CHECK (events.starts[1].second);
}

TEST_CASE ("An exclusive-end completion is not repeated at the next phrase start", "[cutter][capture]")
{
    struct Events final : Cutter::Observer
    {
        void discontinuity(int) noexcept HBA_NONBLOCKING override {}
        void phraseStarted(int, bool) noexcept HBA_NONBLOCKING override { ++starts; }
        void phraseCompleted(int offset) noexcept HBA_NONBLOCKING override {
            ++ends;
            lastEnd = offset;
        }
        void processOutput(int, float, float, float&, float&) noexcept HBA_NONBLOCKING override {}
        int starts = 0, ends = 0, lastEnd = -1;
    } events;
    Cutter cutter;
    cutter.prepare (8000.0);
    CutParameters parameters;
    parameters.minPhraseBars = parameters.maxPhraseBars = 1;
    cutter.setParameters (parameters);
    Buffer buffer (16000);
    cutter.process (buffer.left.data(), buffer.right.data(), 16000, { 120.0, 4.0 }, { 0, 0.0 }, &events);
    CHECK (events.starts == 1);
    CHECK (events.ends == 1);
    CHECK (events.lastEnd == 16000);
    cutter.process (buffer.left.data(), buffer.right.data(), 1, { 120.0, 4.0 }, { 1, 0.0 }, &events);
    CHECK (events.starts == 2);
    CHECK (events.ends == 1);
}

namespace
{
struct PadEvents final : Cutter::Observer
{
    void discontinuity(int offset) noexcept HBA_NONBLOCKING override {
        if (resetCount < resets.size())
            resets[resetCount] = base + offset;
        ++resetCount;
    }
    void phraseStarted(int offset, bool) noexcept HBA_NONBLOCKING override {
        if (startCount < starts.size())
            starts[startCount] = base + offset;
        ++startCount;
    }
    void phraseCompleted(int) noexcept HBA_NONBLOCKING override {}
    void processOutput(int, float, float, float&, float&) noexcept HBA_NONBLOCKING override {}

    std::int64_t base = 0;
    std::array<std::int64_t, 64> starts {}, resets {};
    std::size_t startCount = 0, resetCount = 0;
};

void runPadSamples (Cutter& cutter, Host& host, PadEvents& events, int samples)
{
    Buffer buffer (samples);
    cutter.process (buffer.left.data(), buffer.right.data(), samples, host.timing(), host.position(), &events);
    host.advance (samples);
    events.base += samples;
}
} // namespace

TEST_CASE ("An idle cutter passes input through untouched", "[cutter][pad]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    PadEvents events;
    Buffer buffer (2 * samplesPerBar (host));
    const auto untouched = buffer;

    cutter.setIdle (true);
    cutter.process (buffer.left.data(), buffer.right.data(), static_cast<int> (buffer.left.size()),
                    host.timing(), host.position(), &events);

    CHECK (buffer == untouched);
    CHECK_FALSE (cutter.isCutting());
    CHECK (events.startCount == 0);
}

TEST_CASE ("Leaving idle starts the phrase on the next unit boundary", "[cutter][pad]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    PadEvents events;
    cutter.setIdle (true);
    runPadSamples (cutter, host, events, 5000);
    cutter.setIdle (false);
    runPadSamples (cutter, host, events, 7000);
    CHECK (events.startCount == 0);
    CHECK_FALSE (cutter.isCutting());
    runPadSamples (cutter, host, events, 1);

    REQUIRE (events.startCount == 1);
    CHECK (events.starts[0] == 12000);
    CHECK (cutter.isCutting());
}

TEST_CASE ("Leaving idle on a unit boundary starts cutting on that sample", "[cutter][pad]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    PadEvents events;
    cutter.setIdle (true);
    runPadSamples (cutter, host, events, 12000);
    REQUIRE (events.startCount == 0);

    cutter.setIdle (false);
    runPadSamples (cutter, host, events, 1);

    REQUIRE (events.startCount == 1);
    CHECK (events.starts[0] == 12000);
    CHECK (cutter.isCutting());
}

TEST_CASE ("Restart waits for the current grid, then starts the new subdivision there", "[cutter][pad]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    PadEvents events;
    Buffer buffer (36001);
    cutter.beginRenderContext (host.timing(), host.position(), 0, 0, &events);

    for (int sample = 0; sample <= 36000; ++sample)
    {
        if (sample == 31000)
        {
            REQUIRE (cutter.isCutting());
            cutter.setUnitsPerBar (32);
            cutter.restartAtNextUnit();
        }
        const auto index = static_cast<std::size_t> (sample);
        REQUIRE (cutter.ingestInputFrame (sample, { buffer.left[index], buffer.right[index] }));
        cutter.renderOne (sample, buffer.left[index], buffer.right[index], sample, &events);
        if (sample == 35999)
        {
            CHECK (cutter.activeUnitsPerBar() == 8);
            CHECK (events.resetCount == 1); // Initial context only.
            CHECK (events.startCount == 1);
        }
    }
    cutter.endRenderContext (36001, &events);

    REQUIRE (events.resetCount == 2);
    REQUIRE (events.startCount == 2);
    CHECK (events.resets[1] == 36000);
    CHECK (events.starts[1] == 36000);
    CHECK (cutter.activeUnitsPerBar() == 32);
    CHECK (cutter.isCutting());
}

TEST_CASE ("Going idle mid-phrase stops cutting on that sample with a discontinuity", "[cutter][pad]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    PadEvents events;
    runPadSamples (cutter, host, events, 5000);
    REQUIRE (cutter.isCutting());
    const auto retained = cutter.rawInputFrame (4999);
    REQUIRE (retained.has_value());
    cutter.beginRenderContext (host.timing(), host.position(), 5000, 0, &events);
    float left = 0.25f, right = -0.75f;
    REQUIRE (cutter.ingestInputFrame (5000, { left, right }));

    cutter.setIdle (true);
    CHECK (cutter.isCutting()); // The request is consumed by renderOne.
    cutter.renderOne (5000, left, right, 0, &events);

    CHECK_FALSE (cutter.isCutting());
    CHECK (cutter.currentCuts().empty());
    CHECK_THAT (left, WithinAbs (0.25, 0.0));
    CHECK_THAT (right, WithinAbs (-0.75, 0.0));
    REQUIRE (events.resetCount == 2);
    CHECK (events.resets[1] == 5000);
    CHECK (events.startCount == 1);
    CHECK (cutter.error() == Cutter::Error::none);
    const auto afterDrop = cutter.rawInputFrame (4999);
    REQUIRE (afterDrop.has_value());
    CHECK_THAT (afterDrop->left, WithinAbs (retained->left, 0.0));
    CHECK_THAT (afterDrop->right, WithinAbs (retained->right, 0.0));
    cutter.endRenderContext (1, &events);
}

TEST_CASE ("Going idle resets the effect rack", "[cutter][pad]")
{
    ImpactParameters impact;
    impact.filter.enabled = true;
    impact.filter.type = ImpactParameters::Filter::Type::band;
    impact.filter.bandLowHz = 200.0f;
    impact.filter.bandHighHz = 2000.0f;
    impact.filter.q = 2.0f;
    impact.filter.envelopeOctaves = 1.5f;
    impact.decayMs = 1000.0f;
    // The default tuning: a fresh resonator would otherwise crossfade from it on its first block.
    ResonatorParameters resonator;
    resonator.enabled = true;

    // Both cutters hear the same input in the same blocks; only the first was engaged before.
    Cutter used, fresh;
    Host usedHost, freshHost;
    PadEvents usedEvents, freshEvents;
    for (auto* cutter : { &used, &fresh })
    {
        cutter->prepare (sampleRate);
        cutter->setImpact (impact);
        cutter->setResonator (resonator);
    }
    fresh.setIdle (true);
    runPadSamples (used, usedHost, usedEvents, 5000);
    runPadSamples (fresh, freshHost, freshEvents, 5000);
    REQUIRE (used.isCutting());
    REQUIRE (used.impact().diagnostics().envelope > 0.0);

    used.setIdle (true);
    runPadSamples (used, usedHost, usedEvents, 1);
    runPadSamples (fresh, freshHost, freshEvents, 1);
    CHECK_THAT (used.impact().diagnostics().envelope, WithinAbs (0.0, 0.0));

    runPadSamples (used, usedHost, usedEvents, 24000 - 5001);
    runPadSamples (fresh, freshHost, freshEvents, 24000 - 5001);
    used.setIdle (false);
    fresh.setIdle (false);
    Buffer usedOutput (24000), freshOutput (24000);
    run (used, usedHost, usedOutput);
    run (fresh, freshHost, freshOutput);

    REQUIRE (used.isCutting());
    CHECK (usedOutput == freshOutput);
}

TEST_CASE ("A seek clears a pending restart", "[cutter][pad]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    PadEvents events;
    runPadSamples (cutter, host, events, 31000);
    REQUIRE (cutter.isCutting());
    cutter.restartAtNextUnit();
    host.beats = 10 * 4.0 + 0.25;
    runPadSamples (cutter, host, events, 18001); // Cross two unit boundaries after the seek.

    REQUIRE (events.resetCount == 2);
    CHECK (events.resets[1] == 31000);
    REQUIRE (events.startCount == 2);
    CHECK (events.starts[1] == 37000);
    CHECK (cutter.isCutting());
}

TEST_CASE ("Render position is the next sample to render", "[cutter][pad]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    host.beats = 1.5;
    Buffer buffer (48000);
    cutter.beginRenderContext (host.timing(), host.position(), 0, 0, nullptr);

    auto checkPosition = [&] (int sample)
    {
        Host expected;
        expected.beats = 1.5;
        expected.advance (sample);
        const auto actual = cutter.renderPosition();
        CHECK (actual.bar == expected.position().bar);
        CHECK_THAT (actual.beatsIntoBar, WithinAbs (expected.position().beatsIntoBar, 1.0e-9));
    };
    // The first context ends before the bar line; continue through it in a second context.
    for (int sample = 0; sample <= 60001; ++sample)
    {
        if (sample == 48000)
        {
            cutter.endRenderContext (48000, nullptr);
            host.advance (48000);
            cutter.beginRenderContext (host.timing(), host.position(), 48000, 0, nullptr);
        }
        if (sample == 0 || sample == 777 || sample == 47999 || sample == 60000 || sample == 60001)
            checkPosition (sample);

        const auto index = static_cast<std::size_t> (sample % 48000);
        REQUIRE (cutter.ingestInputFrame (sample, { buffer.left[index], buffer.right[index] }));
        cutter.renderOne (sample, buffer.left[index], buffer.right[index], sample % 48000, nullptr);
    }
    cutter.endRenderContext (12002, nullptr);
}

TEST_CASE ("Idle and restart requests never allocate", "[cutter][pad]")
{
    const auto toggleIdle = GENERATE (false, true);
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    Buffer buffer (1000);
    PadEvents events;
    std::size_t allocations = 0;
    {
        AllocationCounter counter;
        for (int sample = 0; sample < 2 * samplesPerBar (host); sample += 1000)
        {
            // Exercise repeated restarts, then idle transitions every 1,000 samples.
            cutter.setIdle (toggleIdle && sample % 2000 != 0);
            cutter.restartAtNextUnit();
            cutter.process (buffer.left.data(), buffer.right.data(), 1000, host.timing(), host.position(), &events);
            host.advance (1000);
            events.base += 1000;
        }
        allocations = counter.count();
    }
    CHECK (allocations == 0);
    CHECK (events.startCount > 4);
    CHECK (events.resetCount > 4);
}

TEST_CASE ("Idle survives a render reset and ignores restart requests", "[cutter][pad]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    PadEvents events;
    cutter.setIdle (true);
    runPadSamples (cutter, host, events, 5000);
    cutter.resetRendering();
    cutter.restartAtNextUnit();
    runPadSamples (cutter, host, events, 7000);
    CHECK_FALSE (cutter.isCutting());
    CHECK (events.startCount == 0);
    CHECK (events.resetCount == 2);

    cutter.setIdle (false);
    runPadSamples (cutter, host, events, 12001);
    CHECK (events.startCount == 1);
    CHECK (events.resetCount == 2);
    CHECK (cutter.isCutting());
}

TEST_CASE ("A restart requested on a unit boundary takes effect on that sample", "[cutter][pad]")
{
    Cutter cutter;
    cutter.prepare (sampleRate);
    Host host;
    PadEvents events;
    runPadSamples (cutter, host, events, 12000);
    cutter.restartAtNextUnit();
    runPadSamples (cutter, host, events, 1);

    REQUIRE (events.resetCount == 2);
    REQUIRE (events.startCount == 2);
    CHECK (events.resets[1] == 12000);
    CHECK (events.starts[1] == 12000);
}

TEST_CASE("Default 3 ms De-click prevents clicks on continuous low-frequency audio across repeats and switches",
          "[cutter][declick]") {
    // A continuous 60 Hz full-scale sine wave has a max natural sample step of 2*pi*60/48000 = 0.00785.
    // Un-crossfaded slice jumps or 1-sample zero notches produce spikes of 0.5..1.9; with raised-cosine
    // De-click overlap crossfade and smooth gated edges, every sample step stays strictly smooth.
    constexpr double freq = 60.0;
    const auto testProcedure = [&](Procedure proc, double duty, double bpm) {
        Cutter cutter;
        cutter.prepare(sampleRate);
        cutter.setProcedure(proc);
        cutter.setUnitsPerBar(16);
        cutter.setSeed(7);
        cutter.setSliceEnvelope({3.0, 0.0, 0.0, lc::SliceCurve::smooth});
        CutParameters params;
        params.minPhraseBars = 1;
        params.maxPhraseBars = 2;
        params.minRepeats = 1;
        params.maxRepeats = 3;
        params.stutterChance = 0.8;
        params.dutyCycle = duty;
        params.fillDutyCycle = duty;
        params.minPan = params.maxPan = 0.0f;
        cutter.setParameters(params);

        Host host;
        host.bpm = bpm;
        const auto totalSamples = static_cast<int>(std::lround(4.0 * 4.0 * 60.0 / bpm * sampleRate));
        float prevL = 0.0f;
        float maxDelta = 0.0f;
        for (int offset = 0; offset < totalSamples; offset += 256) {
            const int n = std::min(256, totalSamples - offset);
            Buffer buf(n);
            for (int i = 0; i < n; ++i) {
                const float s =
                    static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * freq * (offset + i) / sampleRate));
                buf.left[static_cast<std::size_t>(i)] = s;
                buf.right[static_cast<std::size_t>(i)] = s;
            }
            if (offset == totalSamples / 2)
                cutter.setSeed(99); // live mid-phrase beat-quantized seed switch
            run(cutter, host, buf);
            for (int i = 0; i < n; ++i) {
                const float v = buf.left[static_cast<std::size_t>(i)];
                REQUIRE(std::isfinite(v));
                if (offset + i > 0)
                    maxDelta = std::max(maxDelta, std::abs(v - prevL));
                prevL = v;
            }
        }
        return maxDelta;
    };

    for (const auto proc : {Procedure::cutProc11, Procedure::warpCut, Procedure::sqPusher, Procedure::bounce}) {
        CAPTURE(static_cast<int>(proc));
        // Full-gate repeats + fractional BPM (131 BPM) + mid-phrase seed switch.
        CHECK(testProcedure(proc, 1.0, 131.0) < 0.06f);
        // Gated cuts (duty 0.6): both gate-close and fade-in from silence must stay click-free.
        CHECK(testProcedure(proc, 0.6, 125.0) < 0.06f);
    }
}

TEST_CASE("Repeat Decay cascades repeat amplitudes cleanly in both Cutter and Forecast", "[cutter][declick]") {
    Cutter cutter;
    cutter.prepare(sampleRate);
    cutter.setProcedure(Procedure::cutProc11);
    cutter.setUnitsPerBar(16);
    cutter.setSeed(5);
    CutParameters params;
    params.minPhraseBars = 2;
    params.maxPhraseBars = 2;
    params.minRepeats = 2;
    params.maxRepeats = 3;
    params.repeatDecay = 1.0f; // -6 dB per repeat
    cutter.setParameters(params);

    Host host;
    runSamples(cutter, host, samplesPerBar(host) * 2);
    lc::PhraseReport report;
    cutter.reportPhrase(report);
    REQUIRE(report.cutCount > 0);
    bool sawDecayingRepeat = false;
    for (std::size_t b = 0; b < report.blockCount; ++b) {
        const auto& blk = report.blocks[b];
        if (blk.cutCount >= 2) {
            const auto& c0 = report.cuts[blk.firstCut];
            const auto& c1 = report.cuts[blk.firstCut + 1];
            CHECK_THAT(c1.amp / c0.amp, WithinAbs(0.5, 1.0e-5));
            sawDecayingRepeat = true;
        }
    }
    CHECK(sawDecayingRepeat);
}
