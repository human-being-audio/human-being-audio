// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dt/engine.h"

#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace {

struct SmfNoteOn {
    std::uint32_t tick = 0;
    int note = 0;
    int velocity = 0;
};

// Note-ons of the single-track SMF that encodePatternMidi writes (no running status, short meta events).
std::vector<SmfNoteOn> smfNoteOns(const std::vector<std::uint8_t>& smf) {
    std::vector<SmfNoteOn> out;
    std::size_t pos = 14 + 8; // MThd chunk, then the MTrk header
    std::uint32_t tick = 0;
    while (pos < smf.size()) {
        std::uint32_t delta = 0;
        std::uint8_t b = 0x80u;
        while ((b & 0x80u) != 0u && pos < smf.size()) {
            b = smf[pos++];
            delta = (delta << 7u) | (b & 0x7Fu);
        }
        tick += delta;
        if (pos + 2 >= smf.size())
            break;
        if (smf[pos] == 0xFFu) {
            pos += 3u + smf[pos + 2];
            continue;
        }
        if ((smf[pos] & 0xF0u) == 0x90u && smf[pos + 2] > 0u)
            out.push_back({tick, smf[pos + 1], smf[pos + 2]});
        pos += 3;
    }
    return out;
}

float measureCrestDb(const dt::Params& params) {
    std::vector<float> left, right;
    dt::Engine::renderOffline(dt::Engine::previewParameters(params), dt::Patch{}, nullptr, 48000.0, 172.0, false, 0,
                              left, right, {}, 0.16);
    double peak = 0.0;
    double sumSq = 0.0;
    for (std::size_t i = 0; i < left.size(); ++i) {
        const double s = 0.5 * (static_cast<double>(left[i]) + static_cast<double>(right[i]));
        peak = std::max(peak, std::abs(s));
        sumSq += s * s;
    }
    const double rms = std::sqrt(sumSq / static_cast<double>(std::max<std::size_t>(1, left.size())));
    return (peak > 1.0e-4 && rms > 1.0e-4) ? static_cast<float>(20.0 * std::log10(peak / rms)) : 0.0f;
}

} // namespace

TEST_CASE("All 4 core topologies x 12 ADAA2 shapers render finite, punchy, bounded stereo kicks", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 9600; // 200 ms

    for (int topo = 0; topo < 4; ++topo) {
        for (int shp = 0; shp < static_cast<int>(dt::choices::shaperType.size()); ++shp) {
            dt::Engine eng;
            eng.prepare(fs, 256, 4);
            auto p = dt::Params::defaults();
            p[dt::ParamId::coreTopology] = static_cast<float>(topo);
            p[dt::ParamId::shaperType] = static_cast<float>(shp);
            p[dt::ParamId::drive] = 0.55f;
            p[dt::ParamId::cavityQ] = 0.35f;

            eng.triggerMidi(36, 0.96f);
            std::vector<float> l(total, 0.0f), r(total, 0.0f);
            for (int pos = 0; pos < total; pos += 256) {
                const int n = std::min(256, total - pos);
                eng.process(p, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, n);
            }
            float peak = 0.0f;
            double energy = 0.0;
            for (int i = 0; i < total; ++i) {
                const auto ii = static_cast<std::size_t>(i);
                REQUIRE(std::isfinite(l[ii]));
                REQUIRE(std::isfinite(r[ii]));
                peak = std::max(peak, std::max(std::abs(l[ii]), std::abs(r[ii])));
                energy += 0.5 * (l[ii] * l[ii] + r[ii] * r[ii]);
            }
            const double rms = std::sqrt(energy / total);
            INFO("topo=" << topo << " shp=" << shp << " peak=" << peak << " rms=" << rms);
            CHECK(peak <= 1.05f);
            CHECK(rms > 0.10);
        }
    }
}

TEST_CASE("Zero-X tail snap and analytic asymmetric saturation maintain near-zero DC offset", "[engine]") {
    constexpr double fs = 48000.0;
    auto p = dt::Params::defaults();
    p[dt::ParamId::coreTopology] = static_cast<float>(dt::CoreTopology::sine);
    p[dt::ParamId::shaperType] = static_cast<float>(dt::ShaperType::asym);
    p[dt::ParamId::drive] = 0.85f;
    p[dt::ParamId::clickAmt] = 0.0f;
    p[dt::ParamId::zeroCross] = 1.0f;
    p[dt::ParamId::lengthMs] = 160.0f;

    dt::Engine eng;
    eng.prepare(fs, 256, 8);
    eng.triggerSlot(0, 1.0f);

    constexpr int total = 12000;
    std::vector<float> l(total, 0.0f), r(total, 0.0f);
    for (int pos = 0; pos < total; pos += 256) {
        const int n = std::min(256, total - pos);
        eng.process(p, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, n);
    }

    double dcAcc = 0.0;
    for (float s : l)
        dcAcc += static_cast<double>(s);
    const double dcMean = std::abs(dcAcc / static_cast<double>(total));
    INFO("Zero-X + 85% Asym ADAA2 DC mean = " << dcMean);
    CHECK(dcMean < 0.008); // Tight DC discipline without any phase-rotating high-pass filter!
}

TEST_CASE("Peak-Min Schroeder phase optimization reduces crest factor at matched RMS", "[engine]") {
    auto p = dt::Params::defaults();
    p[dt::ParamId::coreTopology] = static_cast<float>(dt::CoreTopology::harmonic);
    p[dt::ParamId::harm2] = 0.55f;
    p[dt::ParamId::harm3] = 0.42f;
    p[dt::ParamId::harm4] = 0.30f;
    p[dt::ParamId::harm5] = 0.22f;
    p[dt::ParamId::harm6] = 0.14f;
    p[dt::ParamId::harmTilt] = 0.10f;
    p[dt::ParamId::clickAmt] = 0.0f;
    p[dt::ParamId::drive] = 0.0f;
    p[dt::ParamId::limitOn] = 0.0f;
    p[dt::ParamId::outputDb] = -6.0f;
    p[dt::ParamId::pitchDepth] = 0.0f;

    p[dt::ParamId::headroomMode] = static_cast<float>(dt::HeadroomMode::zero);
    const float zeroCrestDb = measureCrestDb(p);

    p[dt::ParamId::headroomMode] = static_cast<float>(dt::HeadroomMode::peakMin);
    const float optCrestDb = measureCrestDb(p);

    INFO("Zero-phase crest=" << zeroCrestDb << " dB, Peak-Min crest=" << optCrestDb << " dB");
    CHECK(optCrestDb < zeroCrestDb - 0.8f);
}

TEST_CASE("Kick Stencil is bit-exact across arbitrary host block sizes when Humanize is 0", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 4096;
    auto p = dt::Params::defaults();
    p[dt::ParamId::humanize] = 0.0f;

    auto renderWithBlock = [&](int blk) {
        dt::Engine eng;
        eng.prepare(fs, blk, 4);
        eng.triggerMidi(36, 0.92f);
        std::vector<float> l(total, 0.0f), r(total, 0.0f);
        for (int pos = 0; pos < total; pos += blk) {
            const int n = std::min(blk, total - pos);
            eng.process(p, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, n);
        }
        return l;
    };

    const auto ref = renderWithBlock(256);
    const auto odd = renderWithBlock(37);
    double maxDiff = 0.0;
    for (std::size_t i = 0; i < ref.size(); ++i)
        maxDiff = std::max(maxDiff, std::abs(static_cast<double>(ref[i]) - static_cast<double>(odd[i])));
    CHECK(maxDiff < 1.0e-5);
}

TEST_CASE("Sub-Link sidechain alignment detects bass root and solves constructive start phase", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr double bassHz = 55.0; // A1

    dt::Engine eng;
    eng.prepare(fs, 256, 4);
    auto p = dt::Params::defaults();
    p[dt::ParamId::tuneHz] = 55.0f;
    p[dt::ParamId::clickAmt] = 0.0f;
    p[dt::ParamId::pitchDepth] = 0.1f;

    constexpr int total = 12000;
    std::vector<float> sc(total, 0.0f), l(total, 0.0f), r(total, 0.0f);
    for (int i = 0; i < total; ++i)
        sc[static_cast<std::size_t>(i)] =
            0.65f * static_cast<float>(std::sin(hba::dsp::kTwoPi * bassHz * i / fs + 2.1));

    eng.triggerSlot(0, 0.95f);
    for (int pos = 0; pos < total; pos += 256) {
        const int n = std::min(256, total - pos);
        eng.process(p, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, n, sc.data() + pos, sc.data() + pos);
    }

    const auto& tel = eng.telemetry();
    CHECK(tel.scActive);
    CHECK(tel.scRootHz == Catch::Approx(55.0f).margin(2.5f));

    float bestCorr = 0.0f;
    const float bestDeg = dt::Engine::solveSubLinkPhase(p, dt::Patch{}, tel.scScope, tel.scopeHit, &bestCorr);
    INFO("Sub-Link bestDeg=" << bestDeg << " bestCorr=" << bestCorr);
    CHECK(bestDeg >= 0.0f);
    CHECK(bestDeg < 360.0f);
    CHECK(bestCorr > 0.60f);
}

TEST_CASE("Sub band stays strictly mono even at 100% Air Width and Context Sequencer emits valid MIDI", "[engine]") {
    constexpr double fs = 48000.0;
    auto p = dt::Params::defaults();
    p[dt::ParamId::airWidth] = 1.0f;
    p[dt::ParamId::noiseLevel] = 0.5f;

    dt::Engine eng;
    eng.prepare(fs, 256, 4);
    eng.triggerSlot(0, 0.95f);
    constexpr int total = 8192;
    std::vector<float> l(total, 0.0f), r(total, 0.0f);
    for (int pos = 0; pos < total; pos += 256) {
        const int n = std::min(256, total - pos);
        eng.process(p, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, n);
    }

    const auto lpCoefs = hba::dsp::SvfCoefs::make(120.0, 0.707, fs);
    hba::dsp::SvfState lpL, lpR;
    double dot = 0.0, eL = 0.0, eR = 0.0;
    for (int i = 0; i < total; ++i) {
        const double sl = lpL.lowpass(lpCoefs, l[static_cast<std::size_t>(i)]);
        const double sr = lpR.lowpass(lpCoefs, r[static_cast<std::size_t>(i)]);
        dot += sl * sr;
        eL += sl * sl;
        eR += sr * sr;
    }
    const double corr = dot / std::sqrt(std::max(1.0e-12, eL * eR));
    CHECK(corr > 0.999);

    const auto mid = dt::Engine::encodePatternMidi(p, dt::defaultComposePattern(), 172.0);
    REQUIRE(mid.size() > 32);
    CHECK(mid[0] == 'M');
    CHECK(mid[1] == 'T');
    CHECK(mid[2] == 'h');
    CHECK(mid[3] == 'd');
}

TEST_CASE("Context Sequencer MIDI export places swung ratchets where the live sequencer plays them", "[engine]") {
    auto p = dt::Params::defaults(); // 1/16 rate: 240 ticks per step at 960 PPQ
    p[dt::ParamId::seqSwing] = 0.5f;
    dt::ComposePattern pat;
    pat.slots = dt::defaultKitSlots();
    pat.steps[1] = {100, 0, 3}; // swung step, triplet ratchet
    pat.steps[2] = {90, 1, 2};  // straight step, double ratchet

    const auto hits = smfNoteOns(dt::Engine::encodePatternMidi(p, pat, 172.0));
    REQUIRE(hits.size() == 5u);
    // Step 1 starts 50% late (240 + 120) and squeezes its 3 hits into the remaining 120 ticks, each one softer.
    CHECK(hits[0].tick == 360u);
    CHECK(hits[1].tick == 400u);
    CHECK(hits[2].tick == 440u);
    CHECK(hits[0].velocity == 100);
    CHECK(hits[1].velocity == 74);
    CHECK(hits[2].velocity == 66);
    CHECK(hits[0].note == 36);
    // Step 2 is not swung: its 2 hits split the whole step.
    CHECK(hits[3].tick == 480u);
    CHECK(hits[4].tick == 600u);
    CHECK(hits[3].velocity == 90);
    CHECK(hits[4].velocity == 67);
    CHECK(hits[3].note == 37);
}

TEST_CASE("Host transport start fires the step the internal clock was on", "[engine]") {
    auto p = dt::Params::defaults();
    p[dt::ParamId::seqRun] = 1.0f;
    p[dt::ParamId::chokeMode] = static_cast<float>(dt::ChokeMode::poly4); // a retrigger adds a voice
    dt::ComposePattern pat;
    pat.slots = dt::defaultKitSlots();
    pat.steps[0] = {120, 0, 1};

    dt::Engine eng;
    eng.prepare(48000.0, 64, 4);
    eng.setPattern(pat);
    std::vector<float> l(64), r(64);
    // Stopped host: the internal clock fires step 0 and is still inside it after 64 samples.
    eng.process(p, {172.0, 0.0, false}, l.data(), r.data(), 64);
    REQUIRE(eng.telemetry().activeVoices == 1);
    // The host starts from beat 0, on that same step: it must fire again, not be skipped.
    eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 64);
    CHECK(eng.telemetry().activeVoices == 2);
}

TEST_CASE("The sequencer plays every step once, however the host's position moves", "[engine][transport]") {
    constexpr double fs = 48000.0;
    auto p = dt::Params::defaults();
    p[dt::ParamId::seqRun] = 1.0f;
    dt::Engine eng;
    eng.prepare(fs, 512, 4);
    const auto everyStep = [&eng](int ratchet) {
        dt::ComposePattern pattern;
        pattern.slots = dt::defaultKitSlots();
        for (auto& step : pattern.steps)
            step = {100, 0, static_cast<std::uint8_t>(ratchet)};
        eng.setPattern(pattern);
    };
    everyStep(1);
    std::vector<float> l(512), r(512);
    const auto play = [&](double bpm, double ppq, int frames) {
        eng.process(p, {bpm, ppq, true, frames / fs}, l.data(), r.data(), frames);
        return ppq + bpm / 60.0 / fs * frames;
    };
    const auto hits = [&eng] { return static_cast<int>(eng.telemetry().hit.count); };

    SECTION("the tempo falls inside a block that has just fired a step") {
        // 512 frames are 0.0306 beats at 172 BPM and 0.0267 at 150. The last block at 172 should end 0.0015 beats past
        // `step`; the host slowed inside it, and is 0.002 short of the step the block has played.
        const auto fall = [&](double step, int blocks) {
            double at = step + 0.0015 - blocks * 172.0 / 60.0 / fs * 512;
            for (int block = 0; block < blocks; ++block)
                at = play(172.0, at, 512);
            const int played = hits();
            at = play(150.0, step - 0.002, 512);
            play(150.0, at, 512);
            CHECK(hits() == played);
            return played;
        };
        SECTION("from beat 0") { CHECK(fall(0.25, 9) == 2); }
        SECTION("out of a count-in") { CHECK(fall(0.0, 2) == 1); }
        SECTION("between ratchets") {
            everyStep(2);
            CHECK(fall(0.25, 4) == 2);
        }
        SECTION("onto a swung step") {
            p[dt::ParamId::seqSwing] = 0.5f;
            CHECK(fall(0.375, 2) == 1);
        }
    }
    SECTION("a loop of one step fires it on every pass") {
        for (int pass = 0; pass < 16; ++pass)
            for (int at = 0; at < 6000; at += 512)
                play(120.0, at * 120.0 / 60.0 / fs, std::min(512, 6000 - at));
        CHECK(hits() == 16);
    }
    SECTION("a loop of one step fires it when the tempo falls with it") {
        double at = 0.5 - 17 * 174.0 / 60.0 / fs * 512;
        for (int block = 0; block < 17; ++block)
            at = play(174.0, at, 512);
        REQUIRE(hits() == 2);
        at = 0.25;
        while (at < 0.3)
            at = play(87.0, at, 512);
        CHECK(hits() == 3);
    }
    SECTION("a jump back inside a step fires it again") {
        play(120.0, 1.0, 512);
        play(120.0, 1.0 + 0.2, 512);
        play(120.0, 1.0, 512);
        CHECK(hits() == 3);
    }
    SECTION("a loop of the whole pattern the host lets a block run past fires no step twice") {
        double at = 0.0;
        for (int block = 0; block < 4 * 188; ++block) {
            at = play(120.0, at, 512);
            if (at >= 4.0)
                at -= 4.0;
        }
        const double steps = 4 * 188 * 512 / 6000.0;
        CHECK(hits() == static_cast<int>(std::ceil(steps)));
    }
    SECTION("the stopped host's own clock plays on from where the host left it") {
        const auto stopped = [&](int blocks) {
            for (int block = 0; block < blocks; ++block)
                eng.process(p, {120.0, 8.0, false}, l.data(), r.data(), 512);
            return hits();
        };
        CHECK(stopped(20) == 2); // its own first two steps
        play(120.0, 8.0, 512);
        CHECK(hits() == 3);
        CHECK(stopped(10) == 3); // still in the step the host stopped on
        CHECK(stopped(1) == 4);
    }
}

TEST_CASE("Round a host's loop the sequencer plays the steps it holds, once a pass", "[engine][transport][loop]") {
    constexpr double fs = 48000.0, bpm = 120.0, perSample = bpm / 60.0 / fs;
    dt::ComposePattern pattern;
    pattern.slots = dt::defaultKitSlots();
    for (std::size_t step = 0; step < pattern.steps.size(); ++step)
        pattern.steps[step] = {100, static_cast<std::uint8_t>(step % dt::kKitSlots), 1};
    struct Case {
        const char* name;
        hba::dsp::SongLoop loop;
        std::vector<double> places; // of the steps it holds, in beats from its start
    };
    for (const auto& [name, loop, places] :
         {Case{"shorter than the pattern", {1.0, 2.0}, {0.0, 0.375, 0.5, 0.875}},
          Case{"ending in the middle of a step", {0.5, 1.125}, {0.0, 0.375, 0.5}},
          Case{"ending before a step's swung start", {0.5, 0.85}, {0.0}}, Case{"one step long", {1.0, 1.25}, {0.0}},
          Case{"the pattern's own length",
               {0.0, 4.0},
               {0.0, 0.375, 0.5, 0.875, 1.0, 1.375, 1.5, 1.875, 2.0, 2.375, 2.5, 2.875, 3.0, 3.375, 3.5, 3.875}}}) {
        for (const int block : {1, 7, 64, 333, 1024}) {
            for (const bool splits : {false, true}) { // whether the host ends a block where the loop does
                CAPTURE(name, block, splits);
                dt::Engine eng;
                eng.prepare(fs, 1024, 1);
                eng.setPattern(pattern);
                auto p = dt::Params::defaults();
                p[dt::ParamId::seqRun] = 1.0f;
                p[dt::ParamId::seqSwing] = 0.5f;
                std::vector<float> l(1024), r(1024);
                const auto samples = static_cast<int>(std::lround(3.0 * loop.length() / perSample));
                std::vector<std::pair<int, int>> heard; // the block each hit was in, and its slot
                std::uint32_t hits = 0;
                for (int at = 0; at < samples;) {
                    const double ppq = loop.place(loop.start + at * perSample);
                    int count = std::min(block, samples - at);
                    if (splits)
                        count =
                            std::clamp(static_cast<int>(std::ceil((loop.end - ppq) / perSample - 1.0e-6)), 1, count);
                    dt::Transport transport{bpm, ppq, true, count / fs};
                    transport.loop = loop;
                    eng.process(p, transport, l.data(), r.data(), count);
                    const auto now = eng.telemetry().hit.count;
                    if (now != hits)
                        heard.emplace_back(at, eng.telemetry().hit.slot);
                    CHECK(now - hits <= 1);
                    hits = now;
                    at += count;
                }
                REQUIRE(heard.size() == 3 * places.size());
                for (std::size_t i = 0; i < heard.size(); ++i) {
                    const double place = places[i % places.size()];
                    const double due = (static_cast<double>(i / places.size()) * loop.length() + place) / perSample;
                    const int step = static_cast<int>(std::floor((loop.start + place) * 4.0 + 1.0e-6));
                    CAPTURE(i, due, heard[i].first);
                    CHECK(heard[i].second == step % 16 % dt::kKitSlots);
                    CHECK(due >= heard[i].first - 1.0);
                    CHECK(due < heard[i].first + block + 1.0);
                }
            }
        }
    }
}

TEST_CASE("RUN pressed on a stopped host plays the pattern from its first step", "[engine][transport]") {
    constexpr double fs = 48000.0;
    constexpr int kBlock = 64;
    dt::ComposePattern pattern;
    pattern.slots = dt::defaultKitSlots();
    for (std::size_t beat = 0; beat < 4; ++beat)
        pattern.steps[4 * beat] = {100, static_cast<std::uint8_t>(beat), 1};
    dt::Engine eng;
    eng.prepare(fs, kBlock, 4);
    eng.setPattern(pattern);
    auto p = dt::Params::defaults();
    std::vector<float> l(kBlock), r(kBlock);
    const auto play = [&](double seconds) {
        std::vector<std::pair<int, double>> hits; // the slot of each and when its block began
        for (int at = 0; at < static_cast<int>(seconds * fs); at += kBlock) {
            const auto before = eng.telemetry().hit.count;
            eng.process(p, {120.0, 0.0, false}, l.data(), r.data(), kBlock);
            if (eng.telemetry().hit.count != before)
                hits.emplace_back(eng.telemetry().hit.slot, at / fs);
        }
        return hits;
    };
    for (const double idle : {0.0, 0.7, 1.3, 2.05}) {
        p[dt::ParamId::seqRun] = 0.0f;
        play(idle);
        p[dt::ParamId::seqRun] = 1.0f;
        const auto hits = play(0.6);
        INFO("stopped for " << idle << " s");
        REQUIRE(hits.size() == 2);
        CHECK(hits[0].first == 0);
        CHECK(hits[0].second == 0.0);
        CHECK(hits[1].first == 1);
        CHECK(hits[1].second == Catch::Approx(0.5).margin(kBlock / fs));
    }
}

TEST_CASE("The pattern goes on from the step the host stops on", "[engine][transport]") {
    constexpr double fs = 48000.0, bpm = 120.0, stepBeats = 0.25;
    dt::ComposePattern pattern;
    pattern.slots = dt::defaultKitSlots();
    for (auto& step : pattern.steps)
        step = {100, 0, 1};
    for (const int block : {1, 64, 1024}) {
        for (const double idle : {0.0, 0.7}) {          // seconds with RUN on before the host starts
            for (const double stop : {2.6, 3.9, 9.3}) { // beats: in steps 10, 15 and 5 of 16
                CAPTURE(block, idle, stop);
                dt::Engine eng;
                eng.prepare(fs, 1024, 1);
                eng.setPattern(pattern);
                auto p = dt::Params::defaults();
                p[dt::ParamId::seqRun] = 1.0f;
                std::vector<float> l(1024), r(1024);
                for (int at = 0; at < static_cast<int>(idle * fs); at += 64)
                    eng.process(p, {bpm, 0.0, false}, l.data(), r.data(), 64);
                double ppq = 0.0;
                for (; ppq < stop; ppq += block * bpm / 60.0 / fs)
                    eng.process(p, {bpm, ppq, true}, l.data(), r.data(), block);
                const int playing = eng.telemetry().currentSeqStep;
                REQUIRE(playing == static_cast<int>(ppq / stepBeats) % 16);
                // The next step comes where it would have, and no other before it.
                const double due = (std::floor(ppq / stepBeats) + 1.0) * stepBeats - ppq;
                double waited = 0.0;
                const auto hits = eng.telemetry().hit.count;
                while (eng.telemetry().hit.count == hits && waited < 1.0) {
                    eng.process(p, {bpm, ppq, false}, l.data(), r.data(), 16);
                    waited += 16 * bpm / 60.0 / fs;
                }
                CHECK(eng.telemetry().currentSeqStep == (playing + 1) % 16);
                CHECK(waited == Catch::Approx(due).margin(17 * bpm / 60.0 / fs));
            }
        }
    }
}

TEST_CASE("The sidechain is still read after a sample that is not a number", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int kBlock = 480;
    for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
        dt::Engine eng;
        eng.prepare(fs, kBlock, 4);
        const auto p = dt::Params::defaults();
        std::vector<float> sc(kBlock), l(kBlock), r(kBlock);
        double phase = 0.0;
        for (int block = 0; block < 50; ++block) {
            for (auto& x : sc) {
                phase += 55.0 / fs;
                x = 0.6f * static_cast<float>(std::sin(hba::dsp::kTwoPi * phase));
            }
            if (block == 5) {
                sc[100] = bad;
                eng.triggerSlot(0, 1.0f);
            }
            eng.process(p, {172.0, 0.0, false}, l.data(), r.data(), kBlock, sc.data(), sc.data());
            CHECK(eng.telemetry().scActive);
        }
        INFO("one sample of " << bad);
        CHECK(eng.telemetry().scRootHz == Catch::Approx(55.0f).margin(2.5f));
        CHECK(std::all_of(eng.telemetry().scScope.begin(), eng.telemetry().scScope.end(),
                          [](float x) { return std::abs(x) <= 0.61f; }));
    }
}

TEST_CASE("Sub-Link root estimate keeps tracking the sidechain at tiny host blocks", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int kBlock = 16;
    constexpr int total = 24000; // 0.25 s at 55 Hz, then 0.25 s at 82.41 Hz (E2)
    dt::Engine eng;
    eng.prepare(fs, kBlock, 4);
    const auto p = dt::Params::defaults();

    std::vector<float> sc(total, 0.0f), l(kBlock, 0.0f), r(kBlock, 0.0f);
    double phase = 0.0;
    for (int i = 0; i < total; ++i) {
        phase += (i < total / 2 ? 55.0 : 82.41) / fs;
        sc[static_cast<std::size_t>(i)] = 0.6f * static_cast<float>(std::sin(hba::dsp::kTwoPi * phase));
    }
    for (int pos = 0; pos < total; pos += kBlock) {
        eng.process(p, {172.0, 0.0, false}, l.data(), r.data(), kBlock, sc.data() + pos, sc.data() + pos);
        if (pos + kBlock == total / 2)
            CHECK(eng.telemetry().scRootHz == Catch::Approx(55.0f).margin(2.5f));
    }
    CHECK(eng.telemetry().scActive);
    CHECK(eng.telemetry().scRootHz == Catch::Approx(82.41f).margin(3.0f));
}

TEST_CASE("Kick Stencil supports 16x oversampling and 16x offline bounce renders finite punchy audio", "[engine]") {
    constexpr double fs = 48000.0;
    dt::Engine eng;
    eng.prepare(fs, 256, 16);
    CHECK(eng.oversamplingFactor() == 16);

    auto p = dt::Params::defaults();
    p[dt::ParamId::drive] = 0.65f;
    std::vector<float> left;
    std::vector<float> right;
    dt::Engine::renderOffline(p, dt::Patch{}, nullptr, fs, 172.0, false, 0, left, right);
    REQUIRE(left.size() >= 2048u);
    REQUIRE(left.size() == right.size());
    float peak = 0.0f;
    for (std::size_t i = 0; i < left.size(); ++i) {
        REQUIRE(std::isfinite(left[i]));
        REQUIRE(std::isfinite(right[i]));
        peak = std::max(peak, std::max(std::abs(left[i]), std::abs(right[i])));
    }
    CHECK(peak > 0.25f);
    CHECK(peak <= 1.05f);
}

namespace {

struct Hit {
    int at = 0;
    int slot = 0;
    float velocity = 0.95f;
};

// Renders a mono (left) channel with the given hits, each triggered at the start of the block that begins on it.
std::vector<float> renderHits(const dt::Params& p, const std::vector<Hit>& hits, int total, int factor = 4,
                              double fs = 48000.0) {
    dt::Engine eng;
    eng.prepare(fs, 64, factor);
    std::vector<float> l(static_cast<std::size_t>(total), 0.0f), r(static_cast<std::size_t>(total), 0.0f);
    for (int pos = 0; pos < total;) {
        int next = total;
        for (const auto& h : hits) {
            if (h.at == pos)
                eng.triggerSlot(h.slot, h.velocity);
            if (h.at > pos)
                next = std::min(next, h.at);
        }
        const int n = std::min(64, next - pos);
        eng.process(p, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, n);
        pos += n;
    }
    return l;
}

// A linear patch: no drive (identity shaper), no click, no limiter or rotator, levels well below the soft clip.
dt::Params linearPatch(dt::CoreTopology topology) {
    auto p = dt::Params::defaults();
    p[dt::ParamId::coreTopology] = static_cast<float>(topology);
    p[dt::ParamId::drive] = 0.0f;
    p[dt::ParamId::clickAmt] = 0.0f;
    p[dt::ParamId::shaperGlue] = 0.0f;
    p[dt::ParamId::boxCutDb] = 0.0f;
    p[dt::ParamId::tight] = 0.0f;
    p[dt::ParamId::cavityQ] = 0.0f;
    p[dt::ParamId::disperseAmt] = 0.0f;
    p[dt::ParamId::phaseRotate] = 0.0f;
    p[dt::ParamId::limitOn] = 0.0f;
    p[dt::ParamId::outputDb] = -12.0f;
    p[dt::ParamId::humanize] = 0.0f;
    p[dt::ParamId::zeroCross] = 0.0f;
    return p;
}

double maxAbsDiff(const std::vector<float>& a, const std::vector<float>& b, std::size_t from = 0,
                  std::size_t to = ~std::size_t{0}) {
    double m = 0.0;
    for (std::size_t i = from; i < std::min({a.size(), b.size(), to}); ++i)
        m = std::max(m, std::abs(static_cast<double>(a[i]) - static_cast<double>(b[i])));
    return m;
}

double peakOf(const std::vector<float>& a) {
    double m = 0.0;
    for (float v : a)
        m = std::max(m, std::abs(static_cast<double>(v)));
    return m;
}

double maxStep(const std::vector<double>& a, std::size_t from, std::size_t to) {
    double m = 0.0;
    for (std::size_t i = std::max<std::size_t>(1, from); i < std::min(a.size(), to); ++i)
        m = std::max(m, std::abs(a[i] - a[i - 1]));
    return m;
}

} // namespace

TEST_CASE("Sine and Twin-T sub/body split sums back to the unsplit oscillator through matched latency", "[engine]") {
    constexpr int total = 9600;
    for (const auto topology : {dt::CoreTopology::sine, dt::CoreTopology::twinT}) {
        for (const int factor : {4, 16}) {
            auto split = linearPatch(topology);
            split[dt::ParamId::shaperGlue] = 0.0f; // sub on the dry path, body through the oversampled shaper
            auto unsplit = split;
            unsplit[dt::ParamId::shaperGlue] = 1.0f; // the whole oscillator through the shaper path
            const auto a = renderHits(split, {{0, 0}}, total, factor);
            const auto b = renderHits(unsplit, {{0, 0}}, total, factor);
            const double peak = peakOf(b);
            const double diff = maxAbsDiff(a, b);
            INFO("topology=" << static_cast<int>(topology) << " factor=" << factor << " peak=" << peak
                             << " max |split - unsplit| = " << diff);
            REQUIRE(peak > 0.05);
            CHECK(diff < 1.0e-5 * peak * 10.0);
        }
    }

    // With drive on (Hard shaper kept in its linear range) the shaped body still lines up with the dry sub:
    // sub alone + body alone / shaper gain rebuilds the drive-0 kick. A body late by the oversampler delay
    // (5.45 samples) combs the sweep instead: first notch ~4.4 kHz, max error ~16% of peak.
    auto hard = linearPatch(dt::CoreTopology::sine);
    hard[dt::ParamId::shaperType] = static_cast<float>(dt::ShaperType::hard);
    hard[dt::ParamId::subLevel] = 0.3f;
    hard[dt::ParamId::bodyLevel] = 0.3f;
    hard[dt::ParamId::drive] = 0.05f;
    auto subOnly = hard;
    subOnly[dt::ParamId::bodyLevel] = 0.0f;
    auto bodyOnly = hard;
    bodyOnly[dt::ParamId::subLevel] = 0.0f;
    auto clean = hard;
    clean[dt::ParamId::drive] = 0.0f;
    const double gain = (1.0 + 6.5 * 0.05) / (1.0 + 1.45 * 0.05);
    const auto so = renderHits(subOnly, {{0, 0}}, total);
    const auto bo = renderHits(bodyOnly, {{0, 0}}, total);
    const auto ref = renderHits(clean, {{0, 0}}, total);
    std::vector<float> rebuilt(so.size());
    for (std::size_t i = 0; i < so.size(); ++i)
        rebuilt[i] = static_cast<float>(static_cast<double>(so[i]) + static_cast<double>(bo[i]) / gain);
    INFO("max |sub + body/gain - drive 0| / peak = " << maxAbsDiff(rebuilt, ref) / peakOf(ref));
    CHECK(maxAbsDiff(rebuilt, ref) < 0.03 * peakOf(ref));

    dt::Engine eng;
    eng.prepare(48000.0, 64, 4);
    CHECK(eng.latencySamples() == 5); // HIIR 4x round trip: 5.45 samples at DC
    eng.prepare(48000.0, 64, 16);
    CHECK(eng.latencySamples() == 6); // 16x: 6.02 samples at DC
}

TEST_CASE("Drive from 0 to a little is continuous (the body never jumps by the oversampler delay)", "[engine]") {
    constexpr int total = 7200;
    for (const auto topology : {dt::CoreTopology::sine, dt::CoreTopology::harmonic}) {
        auto clean = linearPatch(topology);
        auto touched = clean;
        touched[dt::ParamId::drive] = 0.002f;
        const auto a = renderHits(clean, {{0, 0}}, total);
        const auto b = renderHits(touched, {{0, 0}}, total);
        const double peak = peakOf(a);
        INFO("topology=" << static_cast<int>(topology)
                         << " max |drive 0.002 - drive 0| / peak = " << maxAbsDiff(a, b) / peak);
        CHECK(maxAbsDiff(a, b) < 0.01 * peak);
    }

    // Automating drive up from 0 mid-note leaves no step.
    auto p = linearPatch(dt::CoreTopology::sine);
    dt::Engine eng;
    eng.prepare(48000.0, 64, 4);
    eng.triggerSlot(0, 0.95f);
    std::vector<double> out;
    std::vector<float> l(64), r(64);
    for (int block = 0; block < 60; ++block) {
        p[dt::ParamId::drive] = block < 30 ? 0.0f : 0.01f * static_cast<float>(block - 29);
        eng.process(p, {172.0, 0.0, false}, l.data(), r.data(), 64);
        out.insert(out.end(), l.begin(), l.end());
    }
    const double around = maxStep(out, 30 * 64 - 8, 30 * 64 + 8);
    const double before = maxStep(out, 25 * 64, 30 * 64 - 8);
    INFO("max step at the drive change = " << around << ", just before = " << before);
    CHECK(around < 1.5 * before);
}

TEST_CASE("Split Sub fades the older voice's sub instead of cutting it", "[engine]") {
    constexpr int total = 7200;
    constexpr int t0 = 2400; // 50 ms in, the first hit's sub is ringing near full level
    auto p = linearPatch(dt::CoreTopology::sine);
    p[dt::ParamId::chokeMode] = static_cast<float>(dt::ChokeMode::splitSub);
    p[dt::ParamId::lengthMs] = 400.0f;

    // The engine is linear in this patch, so (A then B) - (B alone) isolates A as Split Sub leaves it.
    const auto both = renderHits(p, {{0, 0}, {t0, 0}}, total);
    const auto onlyB = renderHits(p, {{t0, 0}}, total);
    const auto onlyA = renderHits(p, {{0, 0}}, total);
    std::vector<double> a(total), aAlone(total);
    for (std::size_t i = 0; i < static_cast<std::size_t>(total); ++i) {
        a[i] = static_cast<double>(both[i]) - static_cast<double>(onlyB[i]);
        aAlone[i] = static_cast<double>(onlyA[i]);
    }
    const double stepAtSplit = maxStep(a, t0 - 4, t0 + 120);
    const double naturalStep = maxStep(aAlone, t0 - 4, t0 + 120);
    double level = 0.0;
    for (std::size_t i = t0 - 200; i < t0; ++i)
        level = std::max(level, std::abs(aAlone[i]));
    INFO("A's level before the split = " << level << ", max step after it = " << stepAtSplit
                                         << ", A alone = " << naturalStep);
    REQUIRE(level > 0.05);
    CHECK(stepAtSplit < 0.05 * level);
    CHECK(stepAtSplit < 4.0 * naturalStep);
    // ...and the sub is gone a few ms later (only A's body is left, which is ~0 on a settled Sine sweep).
    double tail = 0.0;
    for (std::size_t i = t0 + 240; i < t0 + 480; ++i)
        tail = std::max(tail, std::abs(a[i]));
    CHECK(tail < 0.1 * level);
}

TEST_CASE("A count-in stays silent and its first beat still plays", "[engine]") {
    auto p = dt::Params::defaults();
    p[dt::ParamId::seqRun] = 1.0f;
    dt::ComposePattern pat;
    pat.slots = dt::defaultKitSlots();
    pat.steps[0] = {120, 0, 1};
    pat.steps[4] = {120, 1, 1};

    dt::Engine eng;
    eng.prepare(48000.0, 64, 4);
    eng.setPattern(pat);
    std::vector<float> l(64), r(64);
    constexpr double beatsPerSample = 120.0 / 60.0 / 48000.0;
    std::vector<double> hits; // the song position of the block each was played in
    int stepsShown = 0;       // blocks of the count-in that report a step
    for (int pos = 0; pos < 5 * 24000; pos += 64) {
        const double ppq = -4.0 + beatsPerSample * pos;
        const auto before = eng.telemetry().hit.count;
        eng.process(p, {120.0, ppq, true}, l.data(), r.data(), 64);
        if (eng.telemetry().hit.count != before)
            hits.push_back(ppq);
        stepsShown += ppq < -0.01 && eng.telemetry().currentSeqStep != -1 ? 1 : 0;
    }
    CHECK(stepsShown == 0);
    REQUIRE(hits.size() == 1);
    CHECK(hits[0] == Catch::Approx(0.0).margin(64 * beatsPerSample));
}

TEST_CASE("The reference bass keeps its rhythm through a count-in", "[engine]") {
    const int mode = GENERATE(static_cast<int>(dt::RefBassMode::tech132), static_cast<int>(dt::RefBassMode::half140));
    auto p = dt::Params::defaults();
    p[dt::ParamId::refBassMode] = static_cast<float>(mode);
    // The level of one eighth of a beat from `ppq`, no kick playing.
    const auto level = [&](double ppq) {
        dt::Engine eng;
        eng.prepare(48000.0, 3000, 4);
        std::vector<float> l(3000), r(3000);
        eng.process(p, {120.0, ppq, true}, l.data(), r.data(), 3000);
        return peakOf(l);
    };
    for (double beat : {0.0, 0.5, 1.0, 2.5}) {
        CAPTURE(mode, beat);
        CHECK(level(beat - 4.0) == Catch::Approx(level(beat)).epsilon(1.0e-6));
    }
}

TEST_CASE("The steps and the loop WAV keep the song's tempo from 20 to 400 BPM", "[engine]") {
    auto p = dt::Params::defaults(); // 16 steps of 1/16
    p[dt::ParamId::seqRun] = 1.0f;
    p[dt::ParamId::humanize] = 0.0f;
    // Where the hit on `step` starts in one block from beat 0.
    const auto onset = [&](std::size_t step, double bpm, int frames) {
        dt::ComposePattern pat;
        pat.slots = dt::defaultKitSlots();
        pat.steps[step] = {120, 0, 1};
        dt::Engine eng;
        eng.prepare(48000.0, frames, 4);
        eng.setPattern(pat);
        std::vector<float> l(static_cast<std::size_t>(frames)), r(l.size());
        eng.process(p, {bpm, 0.0, true}, l.data(), r.data(), frames);
        return std::ranges::find_if(l, [](float x) { return std::abs(x) > 1.0e-3f; }) - l.begin();
    };
    for (double bpm : {20.0, 25.0, 120.0, 350.0, 400.0}) {
        CAPTURE(bpm);
        const double step = 15.0 / bpm * 48000.0; // samples
        const int frames = static_cast<int>(step * 2.0) + 2400;
        CHECK(static_cast<double>(onset(2, bpm, frames) - onset(0, bpm, frames)) ==
              Catch::Approx(step * 2.0).margin(2.0));

        std::vector<float> left, right;
        dt::Engine::renderOffline(p, dt::Patch{}, nullptr, 48000.0, bpm, true, 0, left, right);
        CHECK(static_cast<double>(left.size()) == Catch::Approx(16.0 * step).margin(1.0));
    }
}

TEST_CASE("In Chromatic only a MIDI note transposes: pads, steps and exports play each slot at its own Tune",
          "[engine]") {
    auto kit = dt::Params::defaults();
    auto chromatic = kit;
    chromatic[dt::ParamId::keyTrack] = static_cast<float>(dt::KeyTrackMode::chromatic);
    const auto baseHz = [](dt::Params p, const dt::ComposePattern& pattern, const auto& strike) {
        dt::Engine eng;
        eng.prepare(48000.0, 64, 4);
        eng.setPattern(pattern);
        strike(eng, p);
        std::vector<float> l(64), r(64);
        eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 64);
        REQUIRE(eng.telemetry().hit.count == 1u);
        return static_cast<double>(eng.telemetry().hit.baseHz);
    };
    dt::Patch patch;
    for (int slot = 0; slot < dt::kKitSlots; ++slot) {
        CAPTURE(slot);
        chromatic[dt::ParamId::activeSlot] = kit[dt::ParamId::activeSlot] = static_cast<float>(slot);
        const double own =
            static_cast<double>(kit[dt::ParamId::tuneHz]) *
            std::exp2(static_cast<double>(patch.pattern.slots[static_cast<std::size_t>(slot)].tuneOffsetSt) / 12.0);
        const auto pad = [slot](dt::Engine& eng, dt::Params&) { eng.triggerSlot(slot); };
        const auto step = [](dt::Engine&, dt::Params& p) { p[dt::ParamId::seqRun] = 1.0f; };
        dt::ComposePattern first = patch.pattern; // one step, on the slot
        first.steps = {};
        first.steps[0] = {120, static_cast<std::uint8_t>(slot), 1};
        for (const auto& p : {kit, chromatic}) {
            CHECK(baseHz(p, patch.pattern, pad) == Catch::Approx(own).epsilon(1.0e-5));
            CHECK(baseHz(p, first, step) == Catch::Approx(own).epsilon(1.0e-5));
        }
        for (const int note : {26, 36, 39, 48}) {
            CAPTURE(note);
            const auto key = [note](dt::Engine& eng, dt::Params&) { eng.triggerMidi(note); };
            CHECK(baseHz(chromatic, patch.pattern, key) ==
                  Catch::Approx(own * std::exp2((note - 36) / 12.0)).epsilon(1.0e-5));
        }
        for (const bool loop : {false, true}) {
            if (loop && slot > 0)
                continue; // the pattern strikes every slot by itself
            CAPTURE(loop);
            std::vector<float> a, b, r;
            dt::Engine::renderOffline(kit, patch, nullptr, 48000.0, 172.0, loop, slot, a, r);
            dt::Engine::renderOffline(chromatic, patch, nullptr, 48000.0, 172.0, loop, slot, b, r);
            CHECK(maxAbsDiff(a, b) == 0.0);
        }
    }
}

TEST_CASE("The loop WAV carries the last hit's tail round to its start", "[engine]") {
    constexpr double fs = 48000.0;
    auto p = dt::Params::defaults();
    p[dt::ParamId::lengthMs] = 900.0f;
    p[dt::ParamId::seqRate] = 2.0f; // 1/32: the hits ring for longer than the pattern lasts
    p[dt::ParamId::chokeMode] = static_cast<float>(dt::ChokeMode::poly4);
    dt::Patch patch;
    patch.pattern.steps = {};
    patch.pattern.steps[4] = {120, 0, 1};
    patch.pattern.steps[14] = {120, 3, 1};
    // Random moves each hit's pitch: the tail at the file's start is the hit's at its end only if it drew the same.
    patch.routes[0] = dt::ModRoute{dt::ModSource::random, *dt::modDestFor(dt::ParamId::tuneHz), 0.4f, {}};
    for (const double bpm : {172.0, 400.0}) {
        CAPTURE(bpm);
        std::vector<float> left, right;
        dt::Engine::renderOffline(p, patch, nullptr, fs, bpm, true, 0, left, right);
        REQUIRE(left.size() == static_cast<std::size_t>(std::lround(120.0 / bpm * fs)));
        // Nothing is struck for the first two steps, so what the file starts with is the last pass's tail.
        const auto rest = static_cast<std::ptrdiff_t>(left.size() / 8);
        CHECK(peakOf({left.begin(), left.begin() + rest}) > 0.2);
        for (const auto& side : {left, right}) {
            const auto slope = [&side](std::size_t i) {
                return std::abs(static_cast<double>(side[(i + 1) % side.size()]) - static_cast<double>(side[i]));
            };
            // The step over the seam is no bigger than the ones around it.
            double around = 0.0;
            for (std::size_t i = side.size() - 200; i < side.size() - 1; ++i)
                around = std::max(around, slope(i));
            for (std::size_t i = 0; i < 200; ++i)
                around = std::max(around, slope(i));
            INFO("seam step " << slope(side.size() - 1) << ", the largest within 200 samples " << around);
            CHECK(slope(side.size() - 1) <= around);
        }
    }
}

TEST_CASE("A voice stolen in Poly 4 fades out over 2 ms instead of cutting", "[engine]") {
    constexpr int total = 26000;
    auto p = linearPatch(dt::CoreTopology::sine);
    p[dt::ParamId::chokeMode] = static_cast<float>(dt::ChokeMode::poly4);
    p[dt::ParamId::lengthMs] = 1400.0f;

    // The engine is linear in this patch, so all five less the last four isolates the first, which the fifth steals.
    const std::vector<Hit> lastFour{{5000, 0}, {10000, 0}, {15000, 0}, {20000, 0}};
    std::vector<Hit> five{{0, 0}};
    five.insert(five.end(), lastFour.begin(), lastFour.end());
    const auto all = renderHits(p, five, total);
    const auto rest = renderHits(p, lastFour, total);
    const auto alone = renderHits(p, {{0, 0}}, total);
    std::vector<double> stolen(all.size()), first(all.size());
    for (std::size_t i = 0; i < all.size(); ++i) {
        stolen[i] = static_cast<double>(all[i]) - static_cast<double>(rest[i]);
        first[i] = static_cast<double>(alone[i]);
    }
    double level = 0.0, tail = 0.0;
    for (std::size_t i = 19000; i < 20000; ++i)
        level = std::max(level, std::abs(first[i]));
    for (std::size_t i = 20000 + 96 + 64; i < stolen.size(); ++i)
        tail = std::max(tail, std::abs(stolen[i]));
    INFO("the first hit's level when stolen = " << level << ", steepest = " << maxStep(stolen, 19900, 20400)
                                                << ", untouched = " << maxStep(first, 19900, 20400));
    REQUIRE(level > 0.02);
    CHECK(maxStep(stolen, 19900, 20400) < 0.1 * level);
    CHECK(tail < 1.0e-4 * level);
}

TEST_CASE("The disperser and the rotator raised in silence do not play the last kick", "[engine]") {
    const auto [id, on] = GENERATE(std::pair{dt::ParamId::disperseAmt, 1.0f}, std::pair{dt::ParamId::disperseAmt, 0.3f},
                                   std::pair{dt::ParamId::phaseRotate, 90.0f});
    auto p = dt::Params::defaults();
    p[dt::ParamId::humanize] = 0.0f;
    p[dt::ParamId::lengthMs] = 600.0f;
    p[id] = on;
    dt::Engine eng;
    eng.prepare(48000.0, 64, 4);
    std::vector<float> l(64), r(64);
    const auto play = [&](int blocks) {
        double peak = 0.0;
        for (int b = 0; b < blocks; ++b) {
            eng.process(p, {120.0, 0.0, false}, l.data(), r.data(), 64);
            peak = std::max(peak, peakOf(l));
        }
        return peak;
    };
    eng.triggerSlot(0, 1.0f);
    REQUIRE(play(75) > 0.3); // 100 ms of the kick, then the effect goes down and the kick rings out
    p[id] = 0.0f;
    play(3000);
    REQUIRE(play(10) < 1.0e-6);
    p[id] = on;
    CAPTURE(dt::spec(id).key, on);
    CHECK(play(200) < 1.0e-6);
}

TEST_CASE("One-shot bounce is the live 16x engine with its latency removed", "[engine]") {
    auto p = dt::Params::defaults();
    p[dt::ParamId::drive] = 0.5f;
    std::vector<float> left, right;
    dt::Engine::renderOffline(p, dt::Patch{}, nullptr, 48000.0, 172.0, false, 0, left, right);
    dt::Engine eng;
    eng.prepare(48000.0, 256, 16);
    const int latency = eng.latencySamples();
    auto live = renderHits(p, {{0, 0, dt::kFullVelocity}}, static_cast<int>(left.size()) + latency, 16);
    live.erase(live.begin(), live.begin() + latency);
    CHECK(maxAbsDiff(left, live) < 1.0e-6);
}

TEST_CASE("Engine::reset makes a reused engine render exactly like a fresh one", "[engine]") {
    auto p = dt::Params::defaults();
    p[dt::ParamId::phaseRotate] = 90.0f;
    p[dt::ParamId::disperseAmt] = 0.4f;
    const auto fresh = renderHits(p, {{0, 1}}, 4096);

    dt::Engine eng;
    eng.prepare(48000.0, 64, 4);
    std::vector<float> l(4096), r(4096);
    eng.triggerSlot(2, 0.7f);
    eng.process(p, {172.0, 0.0, false}, l.data(), r.data(), 4096);
    eng.reset();
    eng.triggerSlot(1, 0.95f);
    for (int pos = 0; pos < 4096; pos += 64)
        eng.process(p, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, 64);
    CHECK(maxAbsDiff(fresh, l) == 0.0);
}

TEST_CASE("Auto-align lands the click sample's peak on the core's first peak with matching polarity", "[engine]") {
    constexpr double fs = 48000.0;
    auto p = linearPatch(dt::CoreTopology::sine);
    p[dt::ParamId::clickAmt] = 0.8f;
    p[dt::ParamId::clickWavMix] = 1.0f;

    // A short negative transient peaking 30 samples in, followed by a decaying ring.
    dt::ClickSample click;
    click.sampleRate = fs;
    click.mono.assign(2000, 0.0f);
    for (std::size_t i = 0; i < click.mono.size(); ++i) {
        const double t = static_cast<double>(i) - 30.0;
        click.mono[i] =
            static_cast<float>(-std::exp(-0.5 * t * t / 9.0) + 0.2 * std::exp(-static_cast<double>(i) / 200.0) *
                                                                   std::sin(0.3 * static_cast<double>(i)));
    }
    click.trimToPlayable();
    dt::Engine::autoAlignClick(p, dt::Patch{}, click);

    const auto render = [&](const dt::Params& params, bool withClick) {
        dt::Engine eng;
        eng.prepare(fs, 64, 4);
        if (withClick)
            eng.publishClickSample(click);
        eng.triggerSlot(0, 0.96f);
        std::vector<float> l(960), r(960);
        for (int pos = 0; pos < 960; pos += 64)
            eng.process(params, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, 64);
        return l;
    };
    auto coreOnly = p;
    coreOnly[dt::ParamId::clickAmt] = 0.0f;
    const auto core = render(coreOnly, false);
    const auto withClick = render(p, true);
    const auto withoutClick = render(p, false); // beater/FM/noise only
    std::vector<double> clickOut(core.size());
    for (std::size_t i = 0; i < core.size(); ++i)
        clickOut[i] = static_cast<double>(withClick[i]) - static_cast<double>(withoutClick[i]);

    std::size_t clickPeak = 0;
    for (std::size_t i = 0; i < clickOut.size(); ++i)
        if (std::abs(clickOut[i]) > std::abs(clickOut[clickPeak]))
            clickPeak = i;
    double coreMax = 0.0;
    for (std::size_t i = 0; i < 400; ++i)
        coreMax = std::max(coreMax, std::abs(static_cast<double>(core[i])));
    std::size_t coreFirstPeak = 0;
    for (std::size_t i = 1; i + 1 < 400; ++i) {
        const double a = std::abs(static_cast<double>(core[i]));
        if (a >= 0.5 * coreMax && a >= std::abs(static_cast<double>(core[i - 1])) &&
            a >= std::abs(static_cast<double>(core[i + 1]))) {
            coreFirstPeak = i;
            break;
        }
    }
    INFO("offset=" << click.offsetSamples << " polarity=" << click.polarity << " click peak @" << clickPeak
                   << " core first peak @" << coreFirstPeak);
    CHECK(std::abs(static_cast<int>(clickPeak) - static_cast<int>(coreFirstPeak)) <= 1);
    CHECK(clickOut[clickPeak] * static_cast<double>(core[coreFirstPeak]) > 0.0);
}

TEST_CASE("Imported clicks are cut to what a voice can play and end on a fade", "[engine]") {
    dt::ClickSample click;
    click.sampleRate = 44100.0;
    click.mono.assign(44100, 0.5f);
    click.offsetSamples = -5000;
    click.trimToPlayable();
    const auto expected = static_cast<std::size_t>(std::floor(44100.0 * dt::ClickSample::kPlayableSeconds));
    REQUIRE(click.mono.size() == expected);
    CHECK(click.mono.back() == 0.0f);
    CHECK(click.mono[expected - static_cast<std::size_t>(44100.0 * 0.004) - 2] == 0.5f);
    for (std::size_t i = expected - 200; i < expected; ++i)
        CHECK(click.mono[i] <= click.mono[i - 1]);
    CHECK(click.offsetSamples == -click.maxDelaySamples());
}

TEST_CASE("A click's derived sizes stay bounded whatever rate a file or session claims", "[engine]") {
    for (const double rate : {1.0e12, -1.0, 0.0, 1.0, std::nan(""), std::numeric_limits<double>::infinity()}) {
        dt::ClickSample click;
        click.sampleRate = rate;
        click.mono.assign(dt::ClickSample::kMaxSamples, 0.5f);
        CHECK_FALSE(dt::ClickSample::supportedRate(rate));
        CHECK(click.effectiveRate() == 48000.0);
        CHECK(click.maxDelaySamples() == static_cast<int>(std::floor(48000.0 * dt::ClickSample::kMaxDelaySeconds)));
        CHECK(click.playableSamples() <= static_cast<std::size_t>(dt::ClickSample::kMaxSamples));
        click.trimToPlayable();
        CHECK(click.mono.size() == click.playableSamples());
    }
    CHECK(dt::ClickSample::supportedRate(44100.0));
    CHECK(dt::ClickSample::supportedRate(dt::ClickSample::kMaxSampleRate));
}

TEST_CASE("Schroeder headroom never peaks above zero phase on the harmonic core", "[engine]") {
    for (const float tilt : {0.0f, 0.6f}) {
        auto p = dt::Params::defaults();
        p[dt::ParamId::coreTopology] = static_cast<float>(dt::CoreTopology::harmonic);
        p[dt::ParamId::harm2] = 0.0f;
        p[dt::ParamId::harm3] = 0.9f;
        p[dt::ParamId::harm4] = 0.0f;
        p[dt::ParamId::harm5] = 0.0f;
        p[dt::ParamId::harm6] = 0.05f;
        p[dt::ParamId::harmTilt] = tilt;
        p[dt::ParamId::clickAmt] = 0.0f;
        p[dt::ParamId::drive] = 0.0f;
        p[dt::ParamId::limitOn] = 0.0f;
        p[dt::ParamId::outputDb] = -6.0f;
        p[dt::ParamId::pitchDepth] = 0.0f;
        p[dt::ParamId::headroomMode] = static_cast<float>(dt::HeadroomMode::zero);
        const float zeroCrestDb = measureCrestDb(p);
        p[dt::ParamId::headroomMode] = static_cast<float>(dt::HeadroomMode::schroeder);
        const float schrCrestDb = measureCrestDb(p);
        INFO("tilt=" << tilt << " zero crest=" << zeroCrestDb << " schroeder crest=" << schrCrestDb);
        CHECK(schrCrestDb <= zeroCrestDb + 0.05f);
    }
}

TEST_CASE("Modulated PhaseRotator snaps on reset without ducking the kick attack", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int kSamples = 512; // ~10.7 ms attack window
    auto base = dt::Params::defaults();
    base[dt::ParamId::clickAmt] = 0.0f;
    base[dt::ParamId::drive] = 0.0f;
    base[dt::ParamId::disperseAmt] = 0.0f;
    base[dt::ParamId::limitOn] = 0.0f;
    base[dt::ParamId::humanize] = 0.0f;

    // Reference: static 180 deg rotation.
    auto direct = base;
    direct[dt::ParamId::phaseRotate] = 180.0f;
    std::vector<float> directL(kSamples, 0.0f), directR(kSamples, 0.0f);
    {
        dt::Engine eng;
        eng.prepare(fs, kSamples, 4);
        eng.triggerSlot(0, 1.0f);
        eng.process(direct, {172.0, 0.0, false}, directL.data(), directR.data(), kSamples);
    }

    // Modulated: 0 deg base + Macro 1 at 100% routed +1.0 (reach = 180 deg) to Phase rotate.
    auto modP = base;
    modP[dt::ParamId::phaseRotate] = 0.0f;
    modP[dt::ParamId::macro1] = 1.0f;
    dt::Patch patch;
    patch.routes[0] = {dt::ModSource::macro1, *dt::modDestFor(dt::ParamId::phaseRotate), 1.0f};
    std::vector<float> modL(kSamples, 0.0f), modR(kSamples, 0.0f);
    {
        dt::Engine eng;
        eng.prepare(fs, kSamples, 4);
        eng.setPatch(patch);
        eng.triggerSlot(0, 1.0f);
        eng.process(modP, {172.0, 0.0, false}, modL.data(), modR.data(), kSamples);
    }

    for (int i = 0; i < kSamples; ++i)
        CHECK(modL[static_cast<std::size_t>(i)] == Catch::Approx(directL[static_cast<std::size_t>(i)]).margin(1.0e-4f));
}

TEST_CASE("Bus modulation returns Env 1 to its curve end once voices finish", "[engine]") {
    constexpr double fs = 48000.0;
    auto p = dt::Params::defaults();
    p[dt::ParamId::lengthMs] = 40.0f; // short kick ends before Env 1 (800 ms)
    p[dt::ParamId::zeroCross] = 0.0f;
    p[dt::ParamId::tight] = 0.0f;
    p[dt::ParamId::humanize] = 0.0f;
    p[dt::ParamId::env1Time] = 800.0f;
    p[dt::ParamId::env1Depth] = 1.0f;
    p[dt::ParamId::disperseAmt] = 0.6f; // leaves a ringing tail after the voice stops
    p[dt::ParamId::outputDb] = 0.0f;
    p[dt::ParamId::limitOn] = 0.0f;

    // Modulate outputDb down by -18 dB from Env 1 (default curve: 1 at t=0, 0 at t=1).
    dt::Patch patch;
    patch.routes[0] = {dt::ModSource::env1, *dt::modDestFor(dt::ParamId::outputDb), -0.75f};

    dt::Engine eng;
    eng.prepare(fs, 256, 4);
    eng.setPatch(patch);
    eng.triggerSlot(0, 1.0f);

    std::vector<float> l(256, 0.0f), r(256, 0.0f);
    // Run until voice finishes (~40 ms -> ~2000 samples).
    for (int b = 0; b < 12; ++b)
        eng.process(p, {172.0, 0.0, false}, l.data(), r.data(), 256);
    REQUIRE_FALSE(eng.telemetry().sounding);
    // report() rests Env 1 at its end (0.0 -> outputDb 0.0 dB).
    CHECK(eng.telemetry().source[static_cast<std::size_t>(dt::ModSource::env1)] == Catch::Approx(0.0f).margin(1.0e-5f));
    CHECK(eng.telemetry().played[static_cast<std::size_t>(dt::ParamId::outputDb)] ==
          Catch::Approx(0.0f).margin(1.0e-4f));

    // Also verify audio output after voice ends matches unmodulated gain (not stuck at mid-envelope -15 dB):
    // trigger a second engine with Env 1 depth = 0 only after the voice ends by checking PhaseRotator cos/sin via
    // a disperser tail vs direct output level check: test with env1 routed to outputDb on a 2nd reference where
    // env1Depth is zeroed once the voice ends; they must match closely after voice completion.
    dt::Engine ref;
    ref.prepare(fs, 256, 4);
    ref.setPatch(patch);
    ref.triggerSlot(0, 1.0f);
    std::vector<float> lA(256), rA(256), lB(256), rB(256);
    dt::Engine dut;
    dut.prepare(fs, 256, 4);
    dut.setPatch(patch);
    dut.triggerSlot(0, 1.0f);
    auto pZeroEnv = p;
    pZeroEnv[dt::ParamId::env1Depth] = 0.0f;
    // Process 10 blocks while voice runs (~53 ms -> voice ends around sample 1920, inside block 8).
    for (int b = 0; b < 8; ++b) {
        dut.process(p, {172.0, 0.0, false}, lA.data(), rA.data(), 256);
        ref.process(p, {172.0, 0.0, false}, lB.data(), rB.data(), 256);
    }
    REQUIRE_FALSE(dut.telemetry().sounding);
    // Next block: dut still has env1Depth=1 (envelope rests at end = 0), ref has env1Depth=0.
    dut.process(p, {172.0, 0.0, false}, lA.data(), rA.data(), 256);
    ref.process(pZeroEnv, {172.0, 0.0, false}, lB.data(), rB.data(), 256);
    double diff = 0.0;
    double tailEnergy = 0.0;
    for (int i = 0; i < 256; ++i) {
        const auto ii = static_cast<std::size_t>(i);
        diff = std::max(diff, std::abs(static_cast<double>(lA[ii]) - static_cast<double>(lB[ii])));
        tailEnergy += static_cast<double>(lB[ii]) * static_cast<double>(lB[ii]);
    }
    REQUIRE(tailEnergy > 1.0e-8); // disperser tail is still ringing
    CHECK(diff < 1.0e-5);
}
