// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ln/dsp_law.h"
#include "ln/engine.h"

#include <hba/dsp/crossover.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/pitch.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {
double dominantHz(const std::vector<float>& mono, double sr, double minHz, double maxHz) {
    // High-resolution Hann-windowed DFT peak finder over a narrow musical frequency search.
    const std::size_t start = mono.size() / 4;
    const std::size_t n = mono.size() - start;
    double bestHz = minHz;
    double bestMag = -1.0;
    const int steps = 400;
    for (int k = 0; k <= steps; ++k) {
        const double hz = minHz * std::pow(maxHz / minHz, static_cast<double>(k) / static_cast<double>(steps));
        const double w = 2.0 * 3.14159265358979323846 * hz / sr;
        double re = 0.0, im = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const double win =
                0.5 - 0.5 * std::cos(2.0 * 3.14159265358979323846 * static_cast<double>(i) / static_cast<double>(n));
            const double x = static_cast<double>(mono[start + i]) * win;
            re += x * std::cos(w * static_cast<double>(i));
            im -= x * std::sin(w * static_cast<double>(i));
        }
        const double mag = re * re + im * im;
        if (mag > bestMag) {
            bestMag = mag;
            bestHz = hz;
        }
    }
    return bestHz;
}

ln::PrintRecipe recipeOf(const ln::Params& params, int root = ln::kDefaultPrintRoot,
                         const ln::ModRoutes& routes = ln::defaultRoutes()) {
    ln::PrintRecipe recipe;
    recipe.params = params;
    recipe.routes = routes;
    recipe.root = root;
    return recipe;
}
} // namespace

TEST_CASE("All 8 core modes x 9 filter modes render finite, punchy, bounded stereo audio", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 4800;

    for (int core = 0; core < static_cast<int>(ln::choices::coreMode.size()); ++core) {
        for (int f1 = 0; f1 < static_cast<int>(ln::choices::filt1Mode.size()); ++f1) {
            ln::Engine eng;
            eng.prepare(fs, 256, 4);
            auto p = ln::Params::defaults();
            p[ln::ParamId::coreMode] = static_cast<float>(core);
            p[ln::ParamId::filt1Mode] = static_cast<float>(f1);
            p[ln::ParamId::drive] = 0.55f;
            p[ln::ParamId::density] = 0.50f;
            p[ln::ParamId::disperse] = 0.40f;

            eng.noteOn(29, 0.95f);
            std::vector<float> l(total, 0.0f), r(total, 0.0f);
            for (int pos = 0; pos < total; pos += 256) {
                const int n = std::min(256, total - pos);
                eng.process(p, {172.0, static_cast<double>(pos) * (172.0 / (60.0 * fs)), true}, l.data() + pos,
                            r.data() + pos, n);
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
            INFO("core=" << core << " f1=" << f1 << " peak=" << peak << " rms=" << rms);
            CHECK(peak <= 1.05f);
            CHECK(rms > 0.08);
        }
    }
}

TEST_CASE("All 14 drive types and 6 Filter 2 modes render finite bounded audio", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 2048;
    for (int dt = 0; dt < static_cast<int>(ln::choices::driveType.size()); ++dt) {
        for (int f2 = 0; f2 < static_cast<int>(ln::choices::filt2Mode.size()); ++f2) {
            ln::Engine eng;
            eng.prepare(fs, 256, 4);
            auto p = ln::Params::defaults();
            p[ln::ParamId::driveType] = static_cast<float>(dt);
            p[ln::ParamId::drive] = 0.65f;
            p[ln::ParamId::filt2Mode] = static_cast<float>(f2);
            p[ln::ParamId::filt2Res] = 0.55f;
            eng.noteOn(29, 0.95f);
            std::vector<float> l(total), r(total);
            for (int pos = 0; pos < total; pos += 256)
                eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, std::min(256, total - pos));
            float pk = 0.0f;
            for (int i = 0; i < total; ++i) {
                REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
                pk = std::max(
                    pk, std::max(std::abs(l[static_cast<std::size_t>(i)]), std::abs(r[static_cast<std::size_t>(i)])));
            }
            CHECK(pk <= 1.05f);
            CHECK(pk > 0.05f);
        }
    }
}

TEST_CASE("Strata print & stack have ZERO double-octave shift, ZERO glide smear, and true Gen 3 re-sculpt",
          "[engine]") {
    constexpr double fs = 48000.0;
    // Render a pure-pitched sine-like sub-fold core with octave = -1 oct, glide = 300ms, strataPitch = +12 st.
    auto p = ln::Params::defaults();
    p[ln::ParamId::coreMode] = static_cast<float>(ln::CoreMode::analogReese);
    p[ln::ParamId::unison] = 0.0f;
    p[ln::ParamId::detune] = 0.0f;
    p[ln::ParamId::octave] = 1.0f; // -1 oct
    p[ln::ParamId::glide] = 300.0f;
    p[ln::ParamId::attack] = 250.0f;
    p[ln::ParamId::subSplit] = 55.0f;
    p[ln::ParamId::filt1Hz] = 4500.0f;
    p[ln::ParamId::drive] = 0.25f;
    p[ln::ParamId::strataPitch] = 12.0f; // +12 st live transposition!
    p[ln::ParamId::printBars] = 0.0f;    // 1 bar
    p[ln::ParamId::mod1On] = 0.0f;
    p[ln::ParamId::mod2On] = 0.0f;

    // Keyboard plays A2 (MIDI 45) with octave = -1 -> sounding pitch is A1 (MIDI 33 = 55 Hz -> 2nd harmonic 110 Hz)
    const int soundingRoot = ln::soundingMidiFor(45, p);
    REQUIRE(soundingRoot == 33);

    const auto gen2 = ln::Engine::renderPrint(recipeOf(p, soundingRoot, ln::ModRoutes{}));
    REQUIRE(gen2.valid());
    CHECK(gen2.generation == 2);
    CHECK(gen2.rootMidiNote == 33);
    CHECK(!gen2.mipLeft[0].empty());
    CHECK(!gen2.mipLeft[2].empty());

    // Measure pitch of Gen 2 buffer itself: must sit at A1 (55 Hz, or its 2nd harmonic 110 Hz above 55 Hz HPF)!
    // Check live playback at MIDI 45 with octave = -1 and strataPitch = 0: must play at 1:1 pitch (A1 / 110 Hz)!
    auto playAt = [&](const ln::PrintBuffer& buf, int midiKey, float strataPitchSt) {
        ln::Engine e;
        e.prepare(fs, 256, 4);
        e.setRoutes(ln::ModRoutes{});
        e.publishPrint(buf);
        auto pm = p;
        pm[ln::ParamId::subLevel] = 0.0f;
        pm[ln::ParamId::genMix] = 1.0f;
        pm[ln::ParamId::strataPitch] = strataPitchSt;
        pm[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::forward);
        pm[ln::ParamId::attack] = 1.0f;
        pm[ln::ParamId::glide] = 0.0f;
        e.noteOn(midiKey, 0.95f);
        std::vector<float> l(16384), r(16384);
        for (int pos = 0; pos < 16384; pos += 256)
            e.process(pm, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);
        return l;
    };

    // With octave = -1, playing A2 (45) sounds at A1 (55 Hz; HPF at 55 Hz keeps 2nd harmonic 110 Hz very strong)
    const auto g2Play = playAt(gen2, 45, 0.0f);
    const double fG2 = dominantHz(g2Play, fs, 75.0, 260.0);
    // Must be 110 Hz (2nd harmonic of A1 = 55 Hz) or 165 Hz (3rd harmonic), NOT 55 Hz (double-octave bug!)
    const double ratioTo55 = fG2 / 55.0;
    const double nearestHarm = std::round(ratioTo55);
    CAPTURE(fG2, ratioTo55, nearestHarm);
    CHECK(nearestHarm >= 2.0);
    CHECK(std::abs(ratioTo55 - nearestHarm) < 0.06);

    // Stack Gen 2 -> Gen 3 with a dramatic Filter 1 & Drive change (proving STACK +1 actually re-sculpts!)
    // AND strataPitch = +12 st still set: Gen 3 must stay at rootMidiNote = 33 and NOT double-transpose to +24!
    auto stackParams = p;
    stackParams[ln::ParamId::filt1Mode] = static_cast<float>(ln::Filt1Mode::bp12);
    stackParams[ln::ParamId::filt1Hz] = 440.0f;
    stackParams[ln::ParamId::filt1Res] = 0.72f;
    stackParams[ln::ParamId::drive] = 0.75f;
    const auto gen3 = ln::Engine::renderPrint(recipeOf(stackParams, 33, ln::ModRoutes{}), &gen2);
    REQUIRE(gen3.valid());
    CHECK(gen3.generation == 3);
    CHECK(gen3.rootMidiNote == 33);

    // Verify Gen 3 genuinely evolved vs Gen 2 (not an identical copy!)
    double delta = 0.0;
    for (int i = 0; i < std::min(gen2.length, gen3.length); ++i)
        delta += std::abs(gen2.left[static_cast<std::size_t>(i)] - gen3.left[static_cast<std::size_t>(i)]);
    CHECK(delta / static_cast<double>(gen2.length) > 0.05);

    // Verify Gen 3 itself stayed at root A1 (MIDI 33), NOT baked up an octave despite stackParams.strataPitch=+12!
    const int gen3Detected = ln::PrintBuffer::detectPitchMidi(gen3.left.data(), gen3.right.data(), gen3.length, fs, 29);
    CAPTURE(gen3Detected);
    CHECK(gen3Detected == 33);

    // Playing Gen 3 at strataPitch = 0 vs +12 st must shift up by 1 octave (2x), proving no double-transposition!
    const auto g3Unshifted = playAt(gen3, 45, 0.0f);
    const auto g3OctaveUp = playAt(gen3, 45, 12.0f);
    const double fG3Base = dominantHz(g3Unshifted, fs, 75.0, 500.0);
    const double fG3Up = dominantHz(g3OctaveUp, fs, 150.0, 1000.0);
    CAPTURE(fG3Base, fG3Up);
    CHECK(fG3Up / fG3Base == Catch::Approx(2.0).margin(0.08));
}

TEST_CASE("A chain of recipes renders each print over the one before it, the same bytes every time",
          "[engine][strata]") {
    auto first = recipeOf(ln::Params::defaults());
    first.params[ln::ParamId::printBars] = 0.0f;
    auto second = first;
    second.params[ln::ParamId::filt1Hz] = 640.0f;
    const auto below = ln::Engine::renderPrint(first);
    const auto above = ln::Engine::renderPrint(second, &below);
    const auto chain = ln::Engine::renderPrints(std::array{first, second});
    REQUIRE(chain.valid());
    CHECK(chain.generation == 3);
    CHECK(bool(chain.left == above.left));
    CHECK(bool(chain.right == above.right));
    CHECK_FALSE(ln::Engine::renderPrints({}).valid());
    CHECK_FALSE(ln::Engine::renderPrints(std::array{first, second}, [] { return true; }).valid());
}

TEST_CASE("A print made again under a held note goes on where the note was reading, with no swell or gap",
          "[engine][strata]") {
    constexpr double fs = 48000.0;
    constexpr int kBlock = 256, kBlocks = 48, kSwapAt = 20;
    auto recipe = recipeOf(ln::Params::defaults());
    recipe.params[ln::ParamId::printBars] = 0.0f;
    const auto print = ln::Engine::renderPrint(recipe);
    REQUIRE(print.valid());
    for (const auto dir : {ln::StrataDir::forward, ln::StrataDir::pingPong, ln::StrataDir::freeze}) {
        CAPTURE(static_cast<int>(dir));
        auto params = recipe.params;
        params[ln::ParamId::genMix] = 1.0f;
        params[ln::ParamId::strataDir] = static_cast<float>(dir);
        const auto play = [&](bool swap) {
            ln::Engine engine;
            engine.prepare(fs, kBlock, 2);
            engine.setRoutes(ln::ModRoutes{});
            engine.publishPrint(print);
            engine.noteOn(29, 0.95f);
            std::vector<float> l(kBlock * kBlocks), r(kBlock * kBlocks);
            for (int b = 0; b < kBlocks; ++b) {
                if (swap && b == kSwapAt)
                    engine.publishPrint(print);
                engine.process(params, {172.0, 0.0, true}, l.data() + b * kBlock, r.data() + b * kBlock, kBlock);
            }
            return l;
        };
        const auto still = play(false), swapped = play(true);
        float worst = 0.0f, peak = 0.0f;
        for (std::size_t i = 0; i < still.size(); ++i) {
            worst = std::max(worst, std::abs(still[i] - swapped[i]));
            peak = std::max(peak, std::abs(still[i]));
        }
        CAPTURE(worst, peak);
        CHECK(peak > 0.1f);
        CHECK(worst < 1.0e-4f);
    }
}

TEST_CASE("Strata Forward/Reverse loop wrap has zero hard discontinuity click and Freeze/Re-Sculpt work", "[engine]") {
    constexpr double fs = 48000.0;
    // Build a smooth constant-amplitude 220 Hz sine PrintBuffer to expose any wrap jump ruthlessly!
    ln::PrintBuffer sineBuf;
    sineBuf.length = 4800; // 100 ms
    sineBuf.sampleRate = fs;
    sineBuf.rootMidiNote = 57; // A3 = 220 Hz
    sineBuf.generation = 2;
    sineBuf.left.resize(static_cast<std::size_t>(sineBuf.length));
    sineBuf.right.resize(static_cast<std::size_t>(sineBuf.length));
    for (int i = 0; i < sineBuf.length; ++i) {
        // Deliberately pick a non-integer cycle count (22.37 cycles) so naive wrap would jump wildly!
        const float v = 0.7f * std::sin(2.0f * 3.1415926535f * 223.7f * static_cast<float>(i) / static_cast<float>(fs));
        sineBuf.left[static_cast<std::size_t>(i)] = v;
        sineBuf.right[static_cast<std::size_t>(i)] = v;
    }
    sineBuf.finalize();

    for (const auto dir : {ln::StrataDir::forward, ln::StrataDir::reverse, ln::StrataDir::freeze}) {
        ln::Engine eng;
        eng.prepare(fs, 256, 4);
        eng.setRoutes(ln::ModRoutes{});
        eng.publishPrint(sineBuf);
        auto p = ln::Params::defaults();
        p[ln::ParamId::subLevel] = 0.0f;
        p[ln::ParamId::genMix] = 1.0f;
        p[ln::ParamId::strataDir] = static_cast<float>(dir);
        p[ln::ParamId::strataFade] = 18.0f;
        p[ln::ParamId::postDrive] = 0.0f;
        p[ln::ParamId::attack] = 1.0f;
        p[ln::ParamId::mod1On] = 0.0f;
        p[ln::ParamId::mod2On] = 0.0f;
        eng.noteOn(57, 0.95f);

        // Render 0.4s (4 full loop wraps!) and verify max sample-to-sample derivative stays smooth (no click!)
        std::vector<float> l(19200), r(19200);
        for (int pos = 0; pos < 19200; pos += 256)
            eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);

        float maxStep = 0.0f;
        double rmsAcc = 0.0;
        for (int i = 2048; i < 19200; ++i) {
            const float diff = std::abs(l[static_cast<std::size_t>(i)] - l[static_cast<std::size_t>(i - 1)]);
            maxStep = std::max(maxStep, diff);
            rmsAcc += l[static_cast<std::size_t>(i)] * l[static_cast<std::size_t>(i)];
        }
        // A 223.7 Hz sine of amplitude 0.7 has max sample step = 0.7 * 2*pi*223.7/48000 = 0.0205;
        // a wrap discontinuity would spike to 0.5..1.4! Allow generous headroom for equal-power blend: < 0.08!
        CAPTURE(static_cast<int>(dir), maxStep);
        CHECK(maxStep < 0.08f);
        CHECK(std::sqrt(rmsAcc / (19200.0 - 2048.0)) > 0.12);
    }
}

TEST_CASE("PrintBuffer YIN pitch detector accurately detects bass & mid fundamentals", "[engine]") {
    constexpr double fs = 48000.0;
    for (int midi : {28, 29, 33, 36, 41, 45}) {
        const double hz = 440.0 * std::exp2((static_cast<double>(midi) - 69.0) / 12.0);
        std::vector<float> l(12000), r(12000);
        for (int i = 0; i < 12000; ++i) {
            const double t = static_cast<double>(i) / fs;
            const double sig = 0.65 * std::sin(2.0 * 3.1415926535 * hz * t) +
                               0.25 * std::sin(4.0 * 3.1415926535 * hz * t) +
                               0.10 * std::sin(6.0 * 3.1415926535 * hz * t);
            l[static_cast<std::size_t>(i)] = static_cast<float>(sig);
            r[static_cast<std::size_t>(i)] = static_cast<float>(sig);
        }
        const int detected = ln::PrintBuffer::detectPitchMidi(l.data(), r.data(), 12000, fs, 29);
        CAPTURE(midi, hz, detected);
        CHECK(detected == midi);
    }
}

TEST_CASE("Strata Poly 4 plays true polyphonic chromatic chords with lowest-note mono sub anchor", "[engine]") {
    constexpr double fs = 48000.0;
    ln::PrintBuffer sineBuf;
    sineBuf.length = 9600;
    sineBuf.sampleRate = fs;
    sineBuf.rootMidiNote = 48; // C3 = 130.81 Hz
    sineBuf.generation = 2;
    sineBuf.left.resize(static_cast<std::size_t>(sineBuf.length));
    sineBuf.right.resize(static_cast<std::size_t>(sineBuf.length));
    for (int i = 0; i < sineBuf.length; ++i) {
        const float v =
            0.6f * std::sin(2.0f * 3.1415926535f * 130.8128f * static_cast<float>(i) / static_cast<float>(fs));
        sineBuf.left[static_cast<std::size_t>(i)] = v;
        sineBuf.right[static_cast<std::size_t>(i)] = v;
    }
    sineBuf.finalize();

    // Render single note C3 vs chord (C3 + G3 + C4) in Poly 4 at genMix = 1.0, subLevel = 0:
    // the chord MUST have energy at G3 (196 Hz) and C4 (261.6 Hz) that the single note does not!
    auto renderChord = [&](bool chord) {
        ln::Engine eng;
        eng.prepare(fs, 256, 4);
        eng.setRoutes(ln::ModRoutes{});
        eng.publishPrint(sineBuf);
        auto p = ln::Params::defaults();
        p[ln::ParamId::playMode] = static_cast<float>(ln::PlayMode::poly4);
        p[ln::ParamId::genMix] = 1.0f;
        p[ln::ParamId::subLevel] = 0.0f;
        p[ln::ParamId::postDrive] = 0.0f;
        p[ln::ParamId::mod1On] = 0.0f;
        p[ln::ParamId::mod2On] = 0.0f;
        eng.noteOn(48, 0.9f);
        if (chord) {
            eng.noteOn(55, 0.9f); // G3 = 196 Hz
            eng.noteOn(60, 0.9f); // C4 = 261.6 Hz
        }
        std::vector<float> l(8192), r(8192);
        for (int pos = 0; pos < 8192; pos += 256)
            eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);
        return l;
    };

    const auto single = renderChord(false);
    const auto triad = renderChord(true);
    const auto binEnergy = [&](const std::vector<float>& x, double hz) {
        double re = 0.0, im = 0.0;
        const double w = 2.0 * 3.1415926535 * hz / fs;
        for (std::size_t i = 2048; i < x.size(); ++i) {
            re += x[i] * std::cos(w * static_cast<double>(i));
            im -= x[i] * std::sin(w * static_cast<double>(i));
        }
        return std::hypot(re, im);
    };
    CHECK(binEnergy(triad, 196.0) > binEnergy(single, 196.0) * 5.0);
    CHECK(binEnergy(triad, 261.63) > binEnergy(single, 261.63) * 5.0);

    // With sub enabled and a chord (E1=28 + B1=35 + E2=40), the mono sub MUST anchor to lowest held note (E1 = 41.2
    // Hz).
    ln::Engine subEng;
    subEng.prepare(fs, 256, 4);
    subEng.setRoutes(ln::ModRoutes{});
    auto sp = ln::Params::defaults();
    sp[ln::ParamId::playMode] = static_cast<float>(ln::PlayMode::poly4);
    sp[ln::ParamId::subLevel] = 0.95f;
    sp[ln::ParamId::subWarmth] = 0.0f;
    sp[ln::ParamId::subSplit] = 110.0f;
    sp[ln::ParamId::filt1Hz] = 80.0f; // push top synth way down so sub dominates clearly
    sp[ln::ParamId::drive] = 0.0f;
    sp[ln::ParamId::genMix] = 0.0f;
    sp[ln::ParamId::attack] = 1.0f;
    subEng.noteOn(35, 0.9f); // B1 = 61.7 Hz
    subEng.noteOn(40, 0.9f); // E2 = 82.4 Hz
    subEng.noteOn(28, 0.9f); // E1 = 41.2 Hz (lowest!)
    std::vector<float> subL(16384), subR(16384);
    for (int pos = 0; pos < 16384; pos += 256)
        subEng.process(sp, {172.0, 0.0, true}, subL.data() + pos, subR.data() + pos, 256);
    CHECK(binEnergy(subL, 41.203) > binEnergy(subL, 61.735) * 4.0);
    CHECK(binEnergy(subL, 41.203) > binEnergy(subL, 82.407) * 4.0);
}

TEST_CASE("Subprint 2.0 is bit-exact across block sizes and BPM-independent in Free Hz mode", "[engine]") {
    constexpr double fs = 48000.0;
    auto p = ln::Params::defaults();
    p[ln::ParamId::mod1Mode] = static_cast<float>(ln::ModMode::freeRun);
    p[ln::ParamId::mod1Hz] = 1.75f;
    p[ln::ParamId::mod2Follow] = 1.0f;
    p[ln::ParamId::mod2Ratio] = 4.0f; // x2

    auto renderWith = [&](int chunkSize) {
        ln::Engine eng;
        eng.prepare(fs, 512, 4);
        eng.noteOn(29, 0.9f);
        std::vector<float> l(1024), r(1024);
        for (int pos = 0; pos < 1024; pos += chunkSize) {
            const int n = std::min(chunkSize, 1024 - pos);
            eng.process(p, {172.0, static_cast<double>(pos) * (172.0 / (60.0 * fs)), true}, l.data() + pos,
                        r.data() + pos, n);
        }
        return std::pair{l, r};
    };
    const auto [refL, refR] = renderWith(512);
    for (int bs : {1, 7, 64, 257}) {
        const auto [curL, curR] = renderWith(bs);
        for (std::size_t i = 0; i < refL.size(); ++i) {
            REQUIRE(curL[i] == refL[i]);
            REQUIRE(curR[i] == refR[i]);
        }
    }

    ln::Engine engA, engB;
    engA.prepare(fs, 256, 4);
    engB.prepare(fs, 256, 4);
    engA.noteOn(29, 0.9f);
    engB.noteOn(29, 0.9f);
    std::vector<float> aL(2048), aR(2048), bL(2048), bR(2048);
    engA.process(p, {88.0, 0.5, true}, aL.data(), aR.data(), 2048);
    engB.process(p, {176.0, 8.25, true}, bL.data(), bR.data(), 2048);
    for (std::size_t i = 0; i < aL.size(); ++i) {
        REQUIRE(aL[i] == bL[i]);
        REQUIRE(aR[i] == bR[i]);
    }
}

TEST_CASE("Mono sub band below subSplit maintains >0.99 correlation even at 100% Width and pitched-down Strata",
          "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 9600;
    auto p = ln::Params::defaults();
    p[ln::ParamId::width] = 1.0f;
    p[ln::ParamId::unison] = 1.0f;
    p[ln::ParamId::detune] = 45.0f;
    p[ln::ParamId::subLevel] = 0.9f;
    p[ln::ParamId::subSplit] = 110.0f;
    p[ln::ParamId::printBars] = 0.0f;

    const auto gen2 = ln::Engine::renderPrint(recipeOf(p));
    REQUIRE(gen2.valid());

    ln::Engine eng;
    eng.prepare(fs, 256, 4);
    eng.publishPrint(gen2);
    p[ln::ParamId::genMix] = 0.85f;
    p[ln::ParamId::strataPitch] = -12.0f;
    eng.noteOn(29, 0.95f);

    std::vector<float> l(total), r(total);
    for (int pos = 0; pos < total; pos += 256)
        eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, std::min(256, total - pos));

    double lp1L = 0.0, lp1R = 0.0, lp2L = 0.0, lp2R = 0.0, dot = 0.0, eL = 0.0, eR = 0.0;
    const double c = 1.0 - std::exp(-2.0 * 3.141592653589793 * 70.0 / fs);
    for (int i = 0; i < total; ++i) {
        lp1L += c * (l[static_cast<std::size_t>(i)] - lp1L);
        lp1R += c * (r[static_cast<std::size_t>(i)] - lp1R);
        lp2L += c * (lp1L - lp2L);
        lp2R += c * (lp1R - lp2R);
        if (i >= total / 3) {
            dot += lp2L * lp2R;
            eL += lp2L * lp2L;
            eR += lp2R * lp2R;
        }
    }
    CHECK((dot / std::sqrt(std::max(1e-12, eL * eR))) > 0.995);
}

TEST_CASE("Subprint reports the decimator's group delay, not an up/down oversampler round trip", "[engine]") {
    constexpr double fs = 48000.0;
    hba::dsp::Limiter limiter;
    limiter.prepare(fs);
    for (const int factor : {2, 4, 8}) {
        hba::dsp::Decimator decimator;
        decimator.prepare(factor);
        std::array<float, hba::dsp::kMaxOversampling> buf{};
        double moment = 0.0, sum = 0.0;
        for (int n = 0; n < 4096; ++n) {
            buf.fill(0.0f);
            buf[0] = n == 0 ? 1.0f : 0.0f;
            const double y = decimator.process(buf.data());
            moment += n * y;
            sum += y;
        }
        const double measured = moment / sum;
        ln::Engine eng;
        eng.prepare(fs, 256, factor);
        CHECK(eng.latencySamples() == limiter.latency() + static_cast<int>(std::lround(measured)));
    }
}

TEST_CASE("A sound changed in silence is the one the next note starts with", "[engine]") {
    constexpr double fs = 48000.0;
    const auto tone = [](double hz) {
        ln::PrintBuffer print;
        print.length = 96000;
        print.sampleRate = fs;
        for (int i = 0; i < print.length; ++i)
            print.left.push_back(static_cast<float>(0.8 * std::sin(2.0 * hba::dsp::kPi * hz * i / fs)));
        print.right = print.left;
        print.finalize();
        return print;
    };
    // The second of two notes, three seconds after the first, whose sound changes to `now` in the silence between.
    const auto second = [](const ln::Params& before, const ln::PrintBuffer* printBefore, const ln::Params& now,
                           const ln::PrintBuffer* printNow) {
        ln::Engine eng;
        eng.prepare(fs, 256, 4);
        eng.setRoutes({});
        if (printBefore != nullptr)
            eng.publishPrint(*printBefore);
        std::vector<float> l, r;
        const auto play = [&](const ln::Params& p, int blocks) {
            l.assign(static_cast<std::size_t>(blocks) * 256u, 0.0f);
            r = l;
            for (int b = 0; b < blocks; ++b)
                eng.process(p, {172.0, 0.0, false}, l.data() + b * 256, r.data() + b * 256, 256);
        };
        eng.noteOn(29, 1.0f);
        play(before, 100);
        eng.noteOff(29);
        play(before, 560);
        if (printNow != nullptr)
            eng.publishPrint(*printNow);
        play(now, 4);
        eng.noteOn(29, 1.0f);
        play(now, 20);
        return l;
    };
    // From 5 ms on: before that the filters still ring with the last note, whatever it was.
    const auto differ = [](const std::vector<float>& a, const std::vector<float>& b) {
        float most = 0.0f, peak = 0.0f;
        for (std::size_t i = 256; i < a.size(); ++i) {
            most = std::max(most, std::abs(a[i] - b[i]));
            peak = std::max(peak, std::abs(b[i]));
        }
        REQUIRE(peak > 0.02f);
        return most / peak;
    };

    auto bright = ln::Params::defaults();
    bright[ln::ParamId::motion] = 0.0f;
    bright[ln::ParamId::limit] = 0.0f;
    bright[ln::ParamId::density] = 0.0f;
    bright[ln::ParamId::disperse] = 0.0f;
    bright[ln::ParamId::attack] = 0.5f;
    bright[ln::ParamId::filt1Hz] = 12000.0f;
    bright[ln::ParamId::filt2Hz] = 15000.0f;
    bright[ln::ParamId::outputGain] = 2.0f;
    auto dark = bright;
    dark[ln::ParamId::filt1Hz] = 90.0f;
    dark[ln::ParamId::filt2Hz] = 200.0f;
    dark[ln::ParamId::outputGain] = 0.25f;
    CHECK(differ(second(bright, nullptr, dark, nullptr), second(dark, nullptr, dark, nullptr)) < 0.1f);

    auto folded = bright;
    folded[ln::ParamId::drive] = 0.8f;
    folded[ln::ParamId::driveType] = static_cast<float>(ln::DriveType::fold);
    CHECK(differ(second(bright, nullptr, folded, nullptr), second(folded, nullptr, folded, nullptr)) < 0.1f);

    auto printed = bright;
    printed[ln::ParamId::genMix] = 1.0f;
    printed[ln::ParamId::subLevel] = 0.0f;
    const auto high = tone(3000.0), low = tone(400.0);
    CHECK(differ(second(printed, &high, printed, &low), second(printed, &low, printed, &low)) < 0.1f);
}

TEST_CASE("A note over a held one eases to its own velocity in Mono and Legato", "[engine]") {
    constexpr double fs = 48000.0;
    auto p = ln::Params::defaults();
    p[ln::ParamId::unison] = 0.0f;
    p[ln::ParamId::genMix] = 0.0f;
    p[ln::ParamId::limit] = 0.0f;
    p[ln::ParamId::subLevel] = 1.0f;
    p[ln::ParamId::filt1Hz] = 80.0f;
    p[ln::ParamId::filt1Res] = 0.0f;
    p[ln::ParamId::drive] = 0.0f;
    p[ln::ParamId::glide] = 0.0f;
    p[ln::ParamId::sustain] = 1.0f;
    p[ln::ParamId::motion] = 0.0f;
    for (const auto mode : {ln::PlayMode::mono, ln::PlayMode::legato}) {
        p[ln::ParamId::playMode] = static_cast<float>(mode);
        ln::Engine eng;
        eng.prepare(fs, 256, 4);
        eng.setRoutes({});
        float last = 0.0f;
        // The largest step between two samples, and the peak.
        const auto play = [&](int blocks) {
            float step = 0.0f, peak = 0.0f;
            std::array<float, 256> l{}, r{};
            for (int b = 0; b < blocks; ++b) {
                eng.process(p, {172.0, 0.0, false}, l.data(), r.data(), 256);
                for (const float x : l) {
                    step = std::max(step, std::abs(x - last));
                    peak = std::max(peak, std::abs(x));
                    last = x;
                }
            }
            return std::array{step, peak};
        };
        eng.noteOn(29, 1.0f);
        play(60);
        const auto loud = play(40);
        eng.noteOn(29, 0.2f);
        const auto over = play(20);
        const auto soft = play(40);
        eng.noteOff(29);
        CAPTURE(static_cast<int>(mode), loud[0], loud[1], over[0], soft[0], soft[1]);
        CHECK(soft[1] < 0.7f * loud[1]);
        CHECK(over[0] < 1.5f * loud[0]);
    }
}

TEST_CASE("The bounce starts on its note, as long as its bars, at any tempo a host sends", "[engine][export]") {
    constexpr double fs = 48000.0;
    const auto p = ln::Params::defaults();
    const auto routes = ln::defaultRoutes();
    const auto curves = ln::defaultModCurves();
    for (const double bpm : {20.0, 172.0, 400.0}) {
        std::vector<float> left, right;
        REQUIRE(ln::Engine::renderOffline(p, routes, curves, fs, bpm, 29, 1, nullptr, left, right, 2));
        CHECK(left.size() == static_cast<std::size_t>(std::lround(240.0 / bpm * fs)));

        // The live track: the same note played by a host, which lines it up by the latency the engine reports.
        ln::Engine eng;
        eng.prepare(fs, 512, 2);
        eng.setModCurves(curves);
        eng.setRoutes(routes);
        eng.noteOn(29, 0.95f);
        std::vector<float> l(16 * 512), r(16 * 512);
        for (int pos = 0; pos < static_cast<int>(l.size()); pos += 512)
            eng.process(p, {bpm, pos * bpm / (60.0 * fs), true}, l.data() + pos, r.data() + pos, 512);
        const auto latency = static_cast<std::size_t>(eng.latencySamples());
        REQUIRE(latency > 0);
        float off = 0.0f;
        for (std::size_t i = 0; i + latency < l.size(); ++i)
            off = std::max(off, std::abs(left[i] - l[i + latency]));
        CAPTURE(bpm);
        CHECK(off < 1.0e-6f);
    }
}

TEST_CASE("Strata Start Pos at 100% stays at end of buffer instead of wrapping to 0%", "[engine][strata]") {
    ln::PrintBuffer buf;
    buf.sampleRate = 48000.0;
    buf.length = 4800;
    buf.rootMidiNote = 29;
    buf.generation = 2;
    buf.left.assign(static_cast<std::size_t>(buf.length), 0.0f);
    buf.right.assign(static_cast<std::size_t>(buf.length), 0.0f);
    // First half strictly silent; second half full-scale 220 Hz sine so wrap to 0% is immediately detectable.
    for (int i = buf.length / 2; i < buf.length; ++i) {
        const float v =
            static_cast<float>(0.8 * std::sin(2.0 * hba::dsp::kPi * 220.0 * static_cast<double>(i) / 48000.0));
        buf.left[static_cast<std::size_t>(i)] = v;
        buf.right[static_cast<std::size_t>(i)] = v;
    }
    buf.finalize();

    ln::Engine eng;
    eng.prepare(48000.0, 256, 4);
    eng.publishPrint(buf);
    auto p = ln::Params::defaults();
    p[ln::ParamId::subLevel] = 0.0f;
    p[ln::ParamId::genMix] = 1.0f;
    p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::forward);
    p[ln::ParamId::strataPos] = 1.0f;
    p[ln::ParamId::strataSpan] = 0.25f;
    p[ln::ParamId::strataRoute] = static_cast<float>(ln::StrataRoute::parallel);
    p[ln::ParamId::attack] = 1.0f;

    eng.noteOn(29, 0.95f);
    std::vector<float> l(1024), r(1024);
    eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 1024);
    double rms = 0.0;
    for (int i = 256; i < 1024; ++i)
        rms += static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)];
    rms = std::sqrt(rms / 768.0);
    CHECK(rms > 0.12);
}

TEST_CASE("FreqShift matches target shift at 96 kHz x 8x oversampling (osRate > 384 kHz)", "[engine][freqshift]") {
    constexpr double sr = 96000.0;
    ln::Engine eng;
    eng.prepare(sr, 512, 8); // osRate = 768 kHz (> HilbertCoefs 384 kHz clamp!)
    auto p = ln::Params::defaults();
    p[ln::ParamId::subLevel] = 0.0f;
    p[ln::ParamId::subSplit] = 55.0f;
    p[ln::ParamId::unison] = 0.0f;
    p[ln::ParamId::detune] = 0.0f;
    p[ln::ParamId::width] = 0.0f;
    p[ln::ParamId::coreMode] = static_cast<float>(ln::CoreMode::subFold);
    p[ln::ParamId::tone] = 0.0f; // nearly pure sine fundamental
    p[ln::ParamId::filt1Mode] = static_cast<float>(ln::Filt1Mode::freqShift);
    p[ln::ParamId::filt1Hz] = 4000.0f; // positive shift
    p[ln::ParamId::filt1Res] = 0.0f;
    p[ln::ParamId::drive] = 0.0f;
    p[ln::ParamId::filt2Mode] = static_cast<float>(ln::Filt2Mode::lp12);
    p[ln::ParamId::filt2Hz] = 14000.0f;
    p[ln::ParamId::filt2Res] = 0.0f;
    p[ln::ParamId::disperse] = 0.0f;
    p[ln::ParamId::density] = 0.0f;
    p[ln::ParamId::octave] = 2.0f; // 0 oct
    p[ln::ParamId::attack] = 1.0f;

    const double baseHz = hba::dsp::midiToHz(57.0); // A3 = 220 Hz
    const double shiftHz = ln::law::freqShiftHz(4000.0);
    const double expectedHz = baseHz + shiftHz;
    const double wrong2xHz = baseHz + 2.0 * shiftHz;

    eng.noteOn(57, 0.95f);
    std::vector<float> warmL(4096), warmR(4096);
    eng.process(p, {172.0, 0.0, true}, warmL.data(), warmR.data(), 4096);

    constexpr int kN = 16384;
    std::vector<float> l(kN), r(kN);
    eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), kN);

    const auto toneMag = [&](double hz) {
        double re = 0.0, im = 0.0;
        for (int n = 0; n < kN; ++n) {
            const double w = 0.5 - 0.5 * std::cos(2.0 * hba::dsp::kPi * n / static_cast<double>(kN - 1));
            const double th = 2.0 * hba::dsp::kPi * hz * static_cast<double>(n) / sr;
            re += w * static_cast<double>(l[static_cast<std::size_t>(n)]) * std::cos(th);
            im -= w * static_cast<double>(l[static_cast<std::size_t>(n)]) * std::sin(th);
        }
        return std::hypot(re, im);
    };
    const double magExpected = toneMag(expectedHz);
    const double magWrong2x = toneMag(wrong2xHz);
    CAPTURE(expectedHz, wrong2xHz, magExpected, magWrong2x);
    CHECK(magExpected > magWrong2x * 6.0);
}

TEST_CASE("Poly 4 releases out-of-range MIDI notes, drains resonant tails cleanly, and reports sounding telemetry",
          "[engine][poly]") {
    constexpr double sr = 48000.0;
    ln::Engine eng;
    eng.prepare(sr, 256, 4);
    auto p = ln::Params::defaults();
    p[ln::ParamId::playMode] = static_cast<float>(ln::PlayMode::poly4);
    p[ln::ParamId::octave] = 1.0f; // -1 oct
    p[ln::ParamId::attack] = 1.0f;
    p[ln::ParamId::release] = 15.0f;
    p[ln::ParamId::filt1Mode] = static_cast<float>(ln::Filt1Mode::comb);
    p[ln::ParamId::filt1Res] = 0.80f;

    // Out-of-range MIDI (< 12 and > 96) must release properly via noteOff.
    eng.noteOn(6, 0.9f);
    eng.noteOn(108, 0.9f);
    std::vector<float> l(512), r(512);
    eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 512);
    CHECK(eng.telemetry().activeVoices == 2);

    eng.noteOff(6);
    eng.noteOff(108);
    for (int b = 0; b < 60; ++b)
        eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 512);
    CHECK(eng.telemetry().activeVoices == 0);
    float tailPk = 0.0f;
    for (float s : l)
        tailPk = std::max(tailPk, std::abs(s));
    CHECK(tailPk < 1.0e-3f);

    // Telemetry activeNote must agree with currentHz across Octave and Poly 4 lowest-note tracking.
    eng.noteOn(48, 0.9f); // C3 -> -1 oct = C2 (MIDI 36)
    eng.noteOn(55, 0.9f); // G3 -> -1 oct = G2 (MIDI 43)
    eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 512);
    const auto& tel = eng.telemetry();
    CHECK(tel.activeNote == 36);
    CHECK(static_cast<double>(tel.currentHz) == Catch::Approx(hba::dsp::midiToHz(36.0)).margin(0.5));
}

TEST_CASE("In Poly 4 a note over others glides from the last one played, on a stolen voice too", "[engine][poly]") {
    // Keys held until each has reached its pitch, then one more. The note reported is the lowest sounding.
    const auto lowest = [](ln::GlideMode glide, std::initializer_list<int> held, int note) {
        auto p = ln::Params::defaults();
        p[ln::ParamId::playMode] = static_cast<float>(ln::PlayMode::poly4);
        p[ln::ParamId::glideMode] = static_cast<float>(glide);
        p[ln::ParamId::glide] = 100.0f;
        p[ln::ParamId::octave] = 2.0f;
        p[ln::ParamId::attack] = 1.0f;
        ln::Engine engine;
        engine.prepare(48000.0, 480, 4);
        std::array<float, 480> l{}, r{};
        const auto run = [&](int samples) { engine.process(p, {172.0, 0.0, true}, l.data(), r.data(), samples); };
        run(1);
        for (const int key : held) {
            engine.noteOn(key, 0.9f);
            for (int b = 0; b < 100; ++b)
                run(480);
        }
        engine.noteOn(note, 0.9f);
        run(1);
        return engine.telemetry().activeNote;
    };
    using enum ln::GlideMode;
    CHECK(lowest(always, {40, 64}, 30) == 40);         // a free voice, from 64
    CHECK(lowest(always, {40, 55, 58, 64}, 72) == 55); // the voice that played 40, from 64
    CHECK(lowest(always, {}, 67) == 67);               // out of silence, on its pitch
    CHECK(lowest(legato, {40, 55, 58, 64}, 30) == 30);
}

TEST_CASE("Strata Re-Sculpt routes printed audio through Filter 1 live and differs sharply from Parallel",
          "[engine][strata]") {
    constexpr double fs = 48000.0;
    // Build a bright harmonic PrintBuffer (220 Hz + 2200 Hz) so LP 24 at 260 Hz clearly distinguishes Re-Sculpt!
    ln::PrintBuffer bright;
    bright.length = 9600;
    bright.sampleRate = fs;
    bright.rootMidiNote = 57;
    bright.generation = 2;
    bright.left.resize(static_cast<std::size_t>(bright.length));
    bright.right.resize(static_cast<std::size_t>(bright.length));
    for (int i = 0; i < bright.length; ++i) {
        const double t = static_cast<double>(i) / fs;
        const float v = static_cast<float>(0.35 * std::sin(2.0 * hba::dsp::kPi * 220.0 * t) +
                                           0.45 * std::sin(2.0 * hba::dsp::kPi * 2200.0 * t));
        bright.left[static_cast<std::size_t>(i)] = v;
        bright.right[static_cast<std::size_t>(i)] = v;
    }
    bright.finalize();

    auto highBandEnergy = [&](ln::StrataRoute route) {
        ln::Engine eng;
        eng.prepare(fs, 256, 4);
        eng.setRoutes(ln::ModRoutes{});
        eng.publishPrint(bright);
        auto p = ln::Params::defaults();
        p[ln::ParamId::subLevel] = 0.0f;
        p[ln::ParamId::genMix] = 1.0f;
        p[ln::ParamId::strataRoute] = static_cast<float>(route);
        p[ln::ParamId::filt1Mode] = static_cast<float>(ln::Filt1Mode::lp24);
        p[ln::ParamId::filt1Hz] = 260.0f;
        p[ln::ParamId::filt1Res] = 0.0f;
        p[ln::ParamId::drive] = 0.0f;
        p[ln::ParamId::filt2Mode] = static_cast<float>(ln::Filt2Mode::lp12);
        p[ln::ParamId::filt2Hz] = 14000.0f;
        p[ln::ParamId::filt2Res] = 0.0f;
        p[ln::ParamId::disperse] = 0.0f;
        p[ln::ParamId::density] = 0.0f;
        p[ln::ParamId::postDrive] = 0.0f;
        p[ln::ParamId::attack] = 1.0f;
        eng.noteOn(57, 0.95f);
        std::vector<float> l(8192), r(8192);
        for (int pos = 0; pos < 8192; pos += 256)
            eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);
        double re = 0.0, im = 0.0;
        const double w = 2.0 * hba::dsp::kPi * 2200.0 / fs;
        for (std::size_t i = 2048; i < l.size(); ++i) {
            re += l[i] * std::cos(w * static_cast<double>(i));
            im -= l[i] * std::sin(w * static_cast<double>(i));
        }
        return std::hypot(re, im);
    };

    const double eParallel = highBandEnergy(ln::StrataRoute::parallel);
    const double eResculpt = highBandEnergy(ln::StrataRoute::resculpt);
    CAPTURE(eParallel, eResculpt);
    CHECK(eParallel > eResculpt * 10.0);
}

TEST_CASE("Poly 4 Post-P1 drains cleanly to silence, Mod->Mod affects audio, and 192 kHz offline render succeeds",
          "[engine]") {
    // 1. Poly 4 + Post-P1 thermal noise must not keep tail awake for 4 seconds after note release
    {
        ln::Engine eng;
        eng.prepare(48000.0, 256, 4);
        auto p = ln::Params::defaults();
        p[ln::ParamId::playMode] = static_cast<float>(ln::PlayMode::poly4);
        p[ln::ParamId::filt1Mode] = static_cast<float>(ln::Filt1Mode::postPole1);
        p[ln::ParamId::filt1Res] = 0.85f;
        p[ln::ParamId::attack] = 1.0f;
        p[ln::ParamId::release] = 15.0f;
        eng.noteOn(36, 0.9f);
        std::vector<float> l(256), r(256);
        for (int b = 0; b < 8; ++b)
            eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 256);
        eng.noteOff(36);
        // 120 blocks * 256 = 30720 samples (~0.64 s): must have smoothly entered silent sleep!
        for (int b = 0; b < 120; ++b)
            eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 256);
        float pk = 0.0f;
        for (float s : l)
            pk = std::max(pk, std::abs(s));
        CHECK(pk < 1.0e-5f);
        CHECK_FALSE(eng.telemetry().sounding);
    }

    // 2. Mod 1 -> mod2Depth (Mod -> Mod feedback) audibly changes rendered audio vs unrouted
    {
        auto renderModMod = [](float mod1ToMod2Depth) {
            ln::Engine eng;
            eng.prepare(48000.0, 256, 2);
            auto p = ln::Params::defaults();
            p[ln::ParamId::mod1On] = 1.0f;
            p[ln::ParamId::mod1Depth] = 0.9f;
            p[ln::ParamId::mod1Rate] = 8.0f; // 1/4
            p[ln::ParamId::mod2On] = 1.0f;
            p[ln::ParamId::mod2Depth] = 0.1f;
            p[ln::ParamId::mod2Rate] = 9.0f; // 1/8
            p[ln::ParamId::motion] = 1.0f;
            ln::ModRoutes routes{};
            routes[0] = {ln::ModSource::mod2, *ln::modDestFor(ln::ParamId::filt1Hz), 0.85f};
            if (mod1ToMod2Depth != 0.0f)
                routes[1] = {ln::ModSource::mod1, *ln::modDestFor(ln::ParamId::mod2Depth), mod1ToMod2Depth};
            eng.setRoutes(routes);
            eng.noteOn(29, 0.95f);
            std::vector<float> l(4096), r(4096);
            for (int pos = 0; pos < 4096; pos += 256)
                eng.process(p, {172.0, static_cast<double>(pos) * 172.0 / (60.0 * 48000.0), true}, l.data() + pos,
                            r.data() + pos, 256);
            return l;
        };
        const auto dry = renderModMod(0.0f);
        const auto wet = renderModMod(0.9f);
        double diff = 0.0;
        for (std::size_t i = 0; i < dry.size(); ++i)
            diff += std::abs(dry[i] - wet[i]);
        CHECK(diff / static_cast<double>(dry.size()) > 0.01);
    }

    // 3. Offline render at 192 kHz succeeds with finite bounded audio
    {
        std::vector<float> l, r;
        const bool ok = ln::Engine::renderOffline(ln::Params::defaults(), ln::defaultRoutes(), ln::defaultModCurves(),
                                                  192000.0, 172.0, 29, 1, nullptr, l, r, 2);
        REQUIRE(ok);
        REQUIRE(!l.empty());
        float pk = 0.0f;
        for (std::size_t i = 0; i < l.size(); ++i) {
            REQUIRE(std::isfinite(l[i]));
            REQUIRE(std::isfinite(r[i]));
            pk = std::max(pk, std::max(std::abs(l[i]), std::abs(r[i])));
        }
        CHECK(pk > 0.05f);
        CHECK(pk <= 1.05f);
    }
}

TEST_CASE("Granular Freeze stretch, overlap, length, window, sync, spray, reverse, pan, and automation stay pitch-true "
          "and click-free",
          "[engine]") {
    constexpr double fs = 48000.0;

    // Helper: estimate dominant frequency via DFT energy peak in [loHz, hiHz]
    auto dftPeakHz = [&](const std::vector<float>& x, int start, int len, double loHz, double hiHz) {
        double bestHz = loHz;
        double bestMag = -1.0;
        const int steps = 80;
        for (int k = 0; k <= steps; ++k) {
            const double hz = loHz + (hiHz - loHz) * (static_cast<double>(k) / static_cast<double>(steps));
            double re = 0.0, im = 0.0;
            const double w = 2.0 * 3.14159265358979323846 * hz / fs;
            for (int i = 0; i < len; ++i) {
                const double s = static_cast<double>(x[static_cast<std::size_t>(start + i)]);
                re += s * std::cos(w * static_cast<double>(i));
                im -= s * std::sin(w * static_cast<double>(i));
            }
            const double mag = re * re + im * im;
            if (mag > bestMag) {
                bestMag = mag;
                bestHz = hz;
            }
        }
        return bestHz;
    };

    // 1. Chromatic pitch accuracy in Freeze + live grain telemetry
    {
        ln::PrintBuffer toneBuf;
        toneBuf.length = 24000; // 0.5 s
        toneBuf.sampleRate = fs;
        toneBuf.rootMidiNote = 57; // A3 = 220 Hz
        toneBuf.generation = 2;
        toneBuf.left.resize(static_cast<std::size_t>(toneBuf.length));
        toneBuf.right.resize(static_cast<std::size_t>(toneBuf.length));
        for (int i = 0; i < toneBuf.length; ++i) {
            const float v =
                0.7f * std::sin(2.0f * 3.1415926535f * 220.0f * static_cast<float>(i) / static_cast<float>(fs));
            toneBuf.left[static_cast<std::size_t>(i)] = v;
            toneBuf.right[static_cast<std::size_t>(i)] = v;
        }
        toneBuf.finalize();

        auto renderPitch = [&](int midi, float overlap, int& grainCountOut, double& rmsOut) {
            ln::Engine eng;
            eng.prepare(fs, 256, 4);
            eng.setRoutes(ln::ModRoutes{});
            eng.publishPrint(toneBuf);
            auto p = ln::Params::defaults();
            p[ln::ParamId::subLevel] = 0.0f;
            p[ln::ParamId::genMix] = 1.0f;
            p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::freeze);
            p[ln::ParamId::strataPos] = 0.35f;
            p[ln::ParamId::grainLen] = 90.0f;
            p[ln::ParamId::grainOverlap] = overlap;
            p[ln::ParamId::grainStretch] = 0.0f;
            p[ln::ParamId::grainShape] = 0.5f;
            p[ln::ParamId::postDrive] = 0.0f;
            p[ln::ParamId::attack] = 1.0f;
            p[ln::ParamId::mod1On] = 0.0f;
            p[ln::ParamId::mod2On] = 0.0f;
            eng.noteOn(midi, 0.95f);
            std::vector<float> l(16384), r(16384);
            for (int pos = 0; pos < 16384; pos += 256)
                eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);
            grainCountOut = eng.telemetry().activeGrainCount;
            double acc = 0.0;
            for (int i = 4096; i < 16384; ++i)
                acc += l[static_cast<std::size_t>(i)] * l[static_cast<std::size_t>(i)];
            rmsOut = std::sqrt(acc / 12288.0);
            return l;
        };

        int grains2x = 0, grains6x = 0, grainsSparse = 0;
        double rms2x = 0.0, rms6x = 0.0, rmsSparse = 0.0;
        const auto baseWave = renderPitch(57, 2.0f, grains2x, rms2x);
        const auto upWave = renderPitch(69, 2.0f, grains2x, rms2x);
        CHECK(grains2x >= 1);
        CHECK(dftPeakHz(baseWave, 4096, 4096, 160.0, 300.0) == Catch::Approx(220.0).margin(8.0));
        CHECK(dftPeakHz(upWave, 4096, 4096, 360.0, 520.0) == Catch::Approx(440.0).margin(14.0));

        // 2. Dense 6x cloud stays level-compensated within ~3.5 dB of 2x; sparse 0.35x creates clean quiet gaps!
        (void)renderPitch(57, 6.0f, grains6x, rms6x);
        const auto sparseWave = renderPitch(57, 0.35f, grainsSparse, rmsSparse);
        CHECK(grains6x >= 4);
        const double ovlDiffDb = std::abs(20.0 * std::log10(std::max(rms6x, 1e-6) / std::max(rms2x, 1e-6)));
        CAPTURE(rms2x, rms6x, ovlDiffDb, grains6x);
        CHECK(ovlDiffDb < 3.5);
        int quietSamples = 0;
        for (int i = 4096; i < 16384; ++i)
            if (std::abs(sparseWave[static_cast<std::size_t>(i)]) < 0.01f)
                ++quietSamples;
        CHECK(quietSamples > 3000);
    }

    // 3. Time Stretch (+1.0x ascends chirp, 0.0x holds steady, -1.0x descends chirp) + Pos=100% stays at end!
    {
        ln::PrintBuffer chirp;
        chirp.length = 48000; // 1.0 s linear chirp 180 Hz -> 900 Hz
        chirp.sampleRate = fs;
        chirp.rootMidiNote = 57;
        chirp.generation = 2;
        chirp.left.resize(static_cast<std::size_t>(chirp.length));
        chirp.right.resize(static_cast<std::size_t>(chirp.length));
        double ph = 0.0;
        for (int i = 0; i < chirp.length; ++i) {
            const double u = static_cast<double>(i) / static_cast<double>(chirp.length);
            const double hz = 180.0 + 720.0 * u;
            ph += 2.0 * 3.14159265358979323846 * hz / fs;
            const float v = static_cast<float>(0.65 * std::sin(ph));
            chirp.left[static_cast<std::size_t>(i)] = v;
            chirp.right[static_cast<std::size_t>(i)] = v;
        }
        chirp.finalize();

        auto runChirp = [&](float pos01, float stretch) {
            ln::Engine eng;
            eng.prepare(fs, 256, 4);
            eng.setRoutes(ln::ModRoutes{});
            eng.publishPrint(chirp);
            auto p = ln::Params::defaults();
            p[ln::ParamId::subLevel] = 0.0f;
            p[ln::ParamId::genMix] = 1.0f;
            p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::freeze);
            p[ln::ParamId::strataPos] = pos01;
            p[ln::ParamId::strataSpan] = 1.0f;
            p[ln::ParamId::grainLen] = 60.0f;
            p[ln::ParamId::grainOverlap] = 2.0f;
            p[ln::ParamId::grainStretch] = stretch;
            p[ln::ParamId::postDrive] = 0.0f;
            p[ln::ParamId::attack] = 1.0f;
            p[ln::ParamId::mod1On] = 0.0f;
            p[ln::ParamId::mod2On] = 0.0f;
            eng.noteOn(57, 0.95f);
            std::vector<float> l(32768), r(32768);
            for (int pos = 0; pos < 32768; pos += 256)
                eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);
            return l;
        };

        const auto held = runChirp(0.10f, 0.0f);
        const double fHoldEarly = dftPeakHz(held, 2048, 2048, 140.0, 950.0);
        const double fHoldLate = dftPeakHz(held, 24576, 2048, 140.0, 950.0);
        CHECK(std::abs(fHoldLate - fHoldEarly) < 40.0);

        const auto fwd = runChirp(0.05f, 1.0f);
        const double fFwdEarly = dftPeakHz(fwd, 2048, 2048, 140.0, 950.0);
        const double fFwdLate = dftPeakHz(fwd, 24576, 2048, 140.0, 950.0);
        CHECK(fFwdLate > fFwdEarly + 200.0);

        const auto rev = runChirp(0.90f, -1.0f);
        const double fRevEarly = dftPeakHz(rev, 2048, 2048, 140.0, 950.0);
        const double fRevLate = dftPeakHz(rev, 24576, 2048, 140.0, 950.0);
        CHECK(fRevLate < fRevEarly - 200.0);

        // Start Pos = 100% with Stretch = 0.0 stays at high-frequency tail (never wraps to 0%!)
        const auto endHold = runChirp(1.0f, 0.0f);
        const double fEnd = dftPeakHz(endHold, 4096, 2048, 140.0, 950.0);
        CHECK(fEnd > 720.0);
    }

    // 4. Extreme simultaneous automation slam across ALL 7 grain params + Re-Sculpt 8ms DC rejection + mono sub lock
    {
        ln::PrintBuffer asymBuf;
        asymBuf.length = 24000;
        asymBuf.sampleRate = fs;
        asymBuf.rootMidiNote = 29;
        asymBuf.generation = 2;
        asymBuf.left.resize(static_cast<std::size_t>(asymBuf.length));
        asymBuf.right.resize(static_cast<std::size_t>(asymBuf.length));
        for (int i = 0; i < asymBuf.length; ++i) {
            // Deliberately asymmetric bass + harmonics to test DC blocking on 8 ms grains
            const double t = static_cast<double>(i) / fs;
            const float v = static_cast<float>(0.35 + 0.45 * std::sin(2.0 * 3.1415926535 * 174.6 * t) +
                                               0.20 * std::sin(2.0 * 3.1415926535 * 523.8 * t));
            asymBuf.left[static_cast<std::size_t>(i)] = v;
            asymBuf.right[static_cast<std::size_t>(i)] = v;
        }
        asymBuf.finalize();

        ln::Engine eng;
        eng.prepare(fs, 256, 4);
        eng.publishPrint(asymBuf);
        auto p = ln::Params::defaults();
        p[ln::ParamId::genMix] = 0.90f;
        p[ln::ParamId::subLevel] = 0.90f;
        p[ln::ParamId::subSplit] = 110.0f;
        p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::freeze);
        p[ln::ParamId::strataRoute] = static_cast<float>(ln::StrataRoute::resculpt);
        p[ln::ParamId::grainLen] = 8.0f;
        p[ln::ParamId::grainOverlap] = 0.5f;
        p[ln::ParamId::grainSpread] = 1.0f;
        p[ln::ParamId::grainReverse] = 0.5f;
        p[ln::ParamId::grainSpray] = 0.8f;
        p[ln::ParamId::grainSync] = 1.0f;
        p[ln::ParamId::mod1On] = 1.0f;
        p[ln::ParamId::mod1Rate] = 9.0f; // 1/8
        p[ln::ParamId::mod1Depth] = 1.0f;
        p[ln::ParamId::mod2On] = 1.0f;
        p[ln::ParamId::mod2Rate] = 10.0f; // 1/16
        p[ln::ParamId::mod2Depth] = 1.0f;
        p[ln::ParamId::motion] = 1.0f;
        ln::ModRoutes routes{};
        routes[0] = {ln::ModSource::mod1, *ln::modDestFor(ln::ParamId::grainLen), 1.0f};
        routes[1] = {ln::ModSource::mod2, *ln::modDestFor(ln::ParamId::grainOverlap), 1.0f};
        routes[2] = {ln::ModSource::mod1, *ln::modDestFor(ln::ParamId::grainStretch), 1.0f};
        routes[3] = {ln::ModSource::mod2, *ln::modDestFor(ln::ParamId::grainShape), 1.0f};
        routes[4] = {ln::ModSource::mod1, *ln::modDestFor(ln::ParamId::grainSpray), 0.8f};
        routes[5] = {ln::ModSource::mod2, *ln::modDestFor(ln::ParamId::grainReverse), 1.0f};
        routes[6] = {ln::ModSource::mod1, *ln::modDestFor(ln::ParamId::strataPos), 0.9f};
        eng.setRoutes(routes);

        eng.noteOn(29, 0.95f);
        std::vector<float> l(24576), r(24576);
        double dcSum = 0.0;
        float maxDiff = 0.0f;
        for (int pos = 0; pos < 24576; pos += 256)
            eng.process(p, {172.0, static_cast<double>(pos) * 172.0 / (60.0 * fs), true}, l.data() + pos,
                        r.data() + pos, 256);

        hba::dsp::Lr4Split subSplitL{}, subSplitR{};
        const auto cSub = hba::dsp::butterworth(95.0, fs);
        double dotSub = 0.0, eL = 0.0, eR = 0.0;
        for (int i = 4096; i < 24576; ++i) {
            const auto ii = static_cast<std::size_t>(i);
            REQUIRE(std::isfinite(l[ii]));
            REQUIRE(std::isfinite(r[ii]));
            CHECK(std::abs(l[ii]) <= 1.05f);
            CHECK(std::abs(r[ii]) <= 1.05f);
            dcSum += 0.5 * (l[ii] + r[ii]);
            maxDiff = std::max(maxDiff, std::abs(l[ii] - l[ii - 1]));
            double loL = 0.0, hiL = 0.0, loR = 0.0, hiR = 0.0;
            subSplitL.process(cSub, l[ii], loL, hiL);
            subSplitR.process(cSub, r[ii], loR, hiR);
            if (i >= 8192) {
                dotSub += loL * loR;
                eL += loL * loL;
                eR += loR * loR;
            }
        }
        const double meanDc = std::abs(dcSum / 20480.0);
        const double subCorr = dotSub / std::sqrt(std::max(1e-12, eL * eR));
        CAPTURE(meanDc, maxDiff, subCorr);
        CHECK(meanDc < 0.02);
        CHECK(maxDiff < 0.55f);
        CHECK(subCorr > 0.99);
    }

    SECTION("Short 129-sample print, voice-steal length slam, overlap drop, spray/reverse continuity, L=-R stereo "
            "WSOLA, mode crossfade, and Freeze STACK +1") {
        ln::PrintBuffer sineBuf;
        sineBuf.length = 48000;
        sineBuf.sampleRate = fs;
        sineBuf.rootMidiNote = 57; // A3 = 220 Hz
        sineBuf.generation = 2;
        sineBuf.left.resize(48000);
        sineBuf.right.resize(48000);
        for (int i = 0; i < 48000; ++i) {
            const float s = 0.7f * std::sin(2.0f * static_cast<float>(hba::dsp::kPi) * 220.0f * static_cast<float>(i) /
                                            static_cast<float>(fs));
            sineBuf.left[static_cast<std::size_t>(i)] = s;
            sineBuf.right[static_cast<std::size_t>(i)] = s;
        }
        sineBuf.finalize();

        const auto makeCleanFreezeParams = [] {
            auto p = ln::Params::defaults();
            p[ln::ParamId::genMix] = 1.0f;
            p[ln::ParamId::subLevel] = 0.0f;
            p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::freeze);
            p[ln::ParamId::strataRoute] = static_cast<float>(ln::StrataRoute::parallel);
            p[ln::ParamId::strataBlend] = static_cast<float>(ln::StrataBlend::full);
            p[ln::ParamId::strataPos] = 0.25f;
            p[ln::ParamId::strataSpan] = 1.0f;
            p[ln::ParamId::strataKeytrack] = 1.0f;
            p[ln::ParamId::postDrive] = 0.0f;
            p[ln::ParamId::density] = 0.0f;
            p[ln::ParamId::disperse] = 0.0f;
            p[ln::ParamId::limit] = 0.0f;
            p[ln::ParamId::octave] = 2.0f;
            p[ln::ParamId::attack] = 1.0f;
            p[ln::ParamId::sustain] = 1.0f;
            p[ln::ParamId::grainLen] = 90.0f;
            p[ln::ParamId::grainOverlap] = 2.0f;
            p[ln::ParamId::grainStretch] = 0.0f;
            p[ln::ParamId::grainShape] = 0.5f;
            p[ln::ParamId::grainSpray] = 0.0f;
            p[ln::ParamId::grainReverse] = 0.0f;
            p[ln::ParamId::grainSpread] = 0.0f;
            p[ln::ParamId::grainSync] = 0.0f;
            return p;
        };

        // 1. Short 129-sample print (must never hit WSOLA std::clamp hi < lo UB)
        {
            ln::PrintBuffer shortBuf;
            shortBuf.length = 129;
            shortBuf.sampleRate = fs;
            shortBuf.rootMidiNote = 45;
            shortBuf.left.resize(129);
            shortBuf.right.resize(129);
            for (int i = 0; i < 129; ++i) {
                const float s = 0.6f * std::sin(2.0f * static_cast<float>(hba::dsp::kPi) * 110.0f *
                                                static_cast<float>(i) / static_cast<float>(fs));
                shortBuf.left[static_cast<std::size_t>(i)] = s;
                shortBuf.right[static_cast<std::size_t>(i)] = s;
            }
            shortBuf.finalize();

            ln::Engine eng;
            eng.prepare(fs, 256, 4);
            eng.publishPrint(shortBuf);
            auto p = makeCleanFreezeParams();
            p[ln::ParamId::grainLen] = 20.0f;
            p[ln::ParamId::grainOverlap] = 4.0f;
            eng.noteOn(45, 0.95f);
            std::vector<float> l(2048), r(2048);
            for (int pos = 0; pos < 2048; pos += 256)
                eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);
            for (int i = 0; i < 2048; ++i) {
                REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
            }
        }

        // 2. Rapid grainLen drop (400 ms -> 8 ms at 8x overlap): capped voice-steal must NOT murder the cloud
        {
            ln::Engine eng;
            eng.prepare(fs, 128, 4);
            eng.publishPrint(sineBuf);
            auto p = makeCleanFreezeParams();
            p[ln::ParamId::grainLen] = 400.0f;
            p[ln::ParamId::grainOverlap] = 8.0f;
            eng.noteOn(57, 0.95f);
            std::vector<float> l(128), r(128);
            for (int b = 0; b < 180; ++b)
                eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 128);
            // Slam grainLen down to 8 ms and verify every 256-sample window retains solid energy (no dropout hole)
            p[ln::ParamId::grainLen] = 8.0f;
            double minWinRms = 1e9;
            for (int b = 0; b < 120; ++b) {
                eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 128);
                double e = 0.0;
                for (int i = 0; i < 128; ++i)
                    e += 0.5 * (l[static_cast<std::size_t>(i)] * l[static_cast<std::size_t>(i)] +
                                r[static_cast<std::size_t>(i)] * r[static_cast<std::size_t>(i)]);
                minWinRms = std::min(minWinRms, std::sqrt(e / 128.0));
            }
            CAPTURE(minWinRms);
            CHECK(minWinRms > 0.12);
        }

        // 3. Rapid downward grainOverlap drop (8x -> 0.5x on 300 ms grains): active-cloud norm avoids +15 dB blast
        {
            ln::Engine eng;
            eng.prepare(fs, 128, 4);
            eng.publishPrint(sineBuf);
            auto p = makeCleanFreezeParams();
            p[ln::ParamId::grainLen] = 300.0f;
            p[ln::ParamId::grainOverlap] = 8.0f;
            eng.noteOn(57, 0.95f);
            std::vector<float> l(128), r(128);
            double steadyPeak = 0.0;
            for (int b = 0; b < 160; ++b) {
                eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 128);
                if (b >= 120) {
                    for (float s : l)
                        steadyPeak = std::max(steadyPeak, static_cast<double>(std::abs(s)));
                }
            }
            p[ln::ParamId::grainOverlap] = 0.5f;
            double dropPeak = 0.0;
            for (int b = 0; b < 160; ++b) {
                eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 128);
                for (float s : l)
                    dropPeak = std::max(dropPeak, static_cast<double>(std::abs(s)));
            }
            const double blastDb = 20.0 * std::log10(std::max(1e-6, dropPeak) / std::max(1e-6, steadyPeak));
            CAPTURE(steadyPeak, dropPeak, blastDb);
            CHECK(blastDb < 2.5);
        }

        // 4. Spray threshold continuity (0.34 vs 0.42) & 50% Reverse at 8x overlap stay loudness-balanced
        {
            const auto runSteadyRms = [&](float spray, float rev) {
                ln::Engine eng;
                eng.prepare(fs, 256, 4);
                eng.publishPrint(sineBuf);
                auto p = makeCleanFreezeParams();
                p[ln::ParamId::grainLen] = 90.0f;
                p[ln::ParamId::grainOverlap] = 8.0f;
                p[ln::ParamId::grainShape] = 1.0f;
                p[ln::ParamId::grainSpray] = spray;
                p[ln::ParamId::grainReverse] = rev;
                eng.noteOn(57, 0.95f);
                std::vector<float> l(24576), r(24576);
                for (int pos = 0; pos < 24576; pos += 256)
                    eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);
                double e = 0.0;
                for (int i = 8192; i < 24576; ++i)
                    e += 0.5 * (l[static_cast<std::size_t>(i)] * l[static_cast<std::size_t>(i)] +
                                r[static_cast<std::size_t>(i)] * r[static_cast<std::size_t>(i)]);
                return std::sqrt(e / 16384.0);
            };
            const double rClean = runSteadyRms(0.0f, 0.0f);
            const double rBelowCut = runSteadyRms(0.38f, 0.0f);
            const double rAboveCut = runSteadyRms(0.42f, 0.0f);
            const double rRevHalf = runSteadyRms(0.0f, 0.5f);
            const double cutJumpDb = std::abs(20.0 * std::log10(std::max(1e-6, rBelowCut) / std::max(1e-6, rAboveCut)));
            const double revDiffDb = std::abs(20.0 * std::log10(std::max(1e-6, rRevHalf) / std::max(1e-6, rClean)));
            CAPTURE(rClean, rBelowCut, rAboveCut, rRevHalf, cutJumpDb, revDiffDb);
            CHECK(cutJumpDb < 3.5);
            CHECK(revDiffDb < 3.0);
        }

        // 5. Out-of-phase stereo (L = -R) print: joint-stereo WSOLA aligns cleanly without comb collapse
        {
            ln::PrintBuffer antiPhase = sineBuf;
            for (float& s : antiPhase.right)
                s = -s;
            antiPhase.finalize();

            ln::Engine eng;
            eng.prepare(fs, 256, 4);
            eng.publishPrint(antiPhase);
            auto p = makeCleanFreezeParams();
            p[ln::ParamId::grainLen] = 90.0f;
            p[ln::ParamId::grainOverlap] = 6.0f;
            eng.noteOn(57, 0.95f);
            std::vector<float> l(24576), r(24576);
            for (int pos = 0; pos < 24576; pos += 256)
                eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);
            double e = 0.0;
            for (int i = 8192; i < 24576; ++i)
                e += 0.5 * (l[static_cast<std::size_t>(i)] * l[static_cast<std::size_t>(i)] +
                            r[static_cast<std::size_t>(i)] * r[static_cast<std::size_t>(i)]);
            const double rms = std::sqrt(e / 16384.0);
            CAPTURE(rms);
            CHECK(rms > 0.25);
        }

        // 6. Toggling strataDir Forward -> Freeze -> Forward mid-note crossfades smoothly (zero step click)
        {
            ln::Engine eng;
            eng.prepare(fs, 128, 4);
            eng.publishPrint(sineBuf);
            auto p = makeCleanFreezeParams();
            p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::forward);
            eng.noteOn(57, 0.95f);
            std::vector<float> l(128), r(128);
            float prevSample = 0.0f;
            for (int b = 0; b < 40; ++b) {
                eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 128);
                prevSample = l.back();
            }
            p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::freeze);
            float maxStepInto = 0.0f;
            for (int b = 0; b < 40; ++b) {
                eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 128);
                for (float s : l) {
                    maxStepInto = std::max(maxStepInto, std::abs(s - prevSample));
                    prevSample = s;
                }
            }
            p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::forward);
            float maxStepOut = 0.0f;
            for (int b = 0; b < 20; ++b) {
                eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 128);
                for (float s : l) {
                    maxStepOut = std::max(maxStepOut, std::abs(s - prevSample));
                    prevSample = s;
                }
            }
            CAPTURE(maxStepInto, maxStepOut);
            CHECK(maxStepInto < 0.08f);
            CHECK(maxStepOut < 0.08f);
        }

        // 7. STACK +1 in Freeze mode starts at steady-state loudness right from sample 0 (no 250 ms fade-in hole)
        {
            auto p = ln::Params::defaults();
            p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::freeze);
            p[ln::ParamId::grainLen] = 240.0f;
            p[ln::ParamId::grainOverlap] = 3.0f;
            p[ln::ParamId::grainShape] = 0.5f;
            p[ln::ParamId::printBars] = 0.0f; // 1 bar
            const ln::PrintBuffer stacked = ln::Engine::renderPrint(recipeOf(p, 57), &sineBuf);
            REQUIRE(stacked.valid());
            REQUIRE(stacked.generation == sineBuf.generation + 1);
            double headE = 0.0, midE = 0.0;
            const int headN = std::min(stacked.length / 4, 2400); // first 50 ms
            for (int i = 0; i < headN; ++i)
                headE += stacked.left[static_cast<std::size_t>(i)] * stacked.left[static_cast<std::size_t>(i)];
            const int midStart = stacked.length / 2;
            for (int i = midStart; i < midStart + headN; ++i)
                midE += stacked.left[static_cast<std::size_t>(i)] * stacked.left[static_cast<std::size_t>(i)];
            const double headRms = std::sqrt(headE / static_cast<double>(headN));
            const double midRms = std::sqrt(midE / static_cast<double>(headN));
            CAPTURE(headRms, midRms);
            CHECK(headRms > midRms * 0.55);
        }
    }
}

TEST_CASE("Sound overhaul invariants: zero-Doppler strata, flat Disperse, Butterworth LP 24, DC-free cores",
          "[engine][sound]") {
    constexpr double fs = 48000.0;

    SECTION("Modulating strataPos in Forward/Ping-Pong causes zero Doppler pitch shift") {
        ln::PrintBuffer sineBuf;
        sineBuf.sampleRate = fs;
        sineBuf.rootMidiNote = 57; // A3 = 220 Hz
        sineBuf.generation = 1;
        sineBuf.length = 96000;
        sineBuf.left.resize(static_cast<std::size_t>(sineBuf.length));
        sineBuf.right.resize(static_cast<std::size_t>(sineBuf.length));
        const double omega = 2.0 * hba::dsp::kPi * 220.0 / fs;
        for (int i = 0; i < sineBuf.length; ++i) {
            const float s = 0.6f * static_cast<float>(std::sin(omega * static_cast<double>(i)));
            sineBuf.left[static_cast<std::size_t>(i)] = s;
            sineBuf.right[static_cast<std::size_t>(i)] = s;
        }
        sineBuf.finalize();

        for (const auto dir : {ln::StrataDir::forward, ln::StrataDir::reverse, ln::StrataDir::pingPong}) {
            ln::Engine eng;
            eng.prepare(fs, 128, 2);
            eng.publishPrint(sineBuf);
            auto p = ln::Params::defaults();
            p[ln::ParamId::subLevel] = 0.0f;
            p[ln::ParamId::genMix] = 1.0f;
            p[ln::ParamId::strataRoute] = static_cast<float>(ln::StrataRoute::parallel);
            p[ln::ParamId::strataBlend] = static_cast<float>(ln::StrataBlend::full);
            p[ln::ParamId::strataDir] = static_cast<float>(dir);
            p[ln::ParamId::strataPos] = 0.0f;
            p[ln::ParamId::strataSpan] = 0.35f;
            p[ln::ParamId::postDrive] = 0.0f;
            p[ln::ParamId::postTone] = 0.0f;
            p[ln::ParamId::disperse] = 0.0f;
            p[ln::ParamId::density] = 0.0f;
            p[ln::ParamId::limit] = 0.0f;
            p[ln::ParamId::attack] = 1.0f;
            p[ln::ParamId::outputGain] = 0.0f;

            eng.noteOn(57, 1.0f);
            constexpr int blocks = 240; // ~0.64 s
            std::vector<float> l(static_cast<std::size_t>(blocks * 128));
            std::vector<float> r(static_cast<std::size_t>(blocks * 128));
            for (int b = 0; b < blocks; ++b) {
                // Deliberately force the moving window edge past absPos (0.0 -> 0.55 sweep with 0.35 span!)
                // to verify ZERO zipper re-triggering AND exact pitch-true 220 Hz playback!
                const double t = static_cast<double>(b) / static_cast<double>(blocks);
                p[ln::ParamId::strataPos] = static_cast<float>(0.55 * t);
                eng.process(p, {172.0, 0.0, true}, l.data() + b * 128, r.data() + b * 128, 128);
            }
            int crossings = 0;
            float maxStep = 0.0f;
            const int start = 4096;
            const int end = blocks * 128;
            for (int i = start + 1; i < end; ++i) {
                const float cur = l[static_cast<std::size_t>(i)];
                const float prev = l[static_cast<std::size_t>(i - 1)];
                maxStep = std::max(maxStep, std::abs(cur - prev));
                if (prev <= 0.0f && cur > 0.0f)
                    ++crossings;
            }
            const double estHz = static_cast<double>(crossings) * fs / static_cast<double>(end - start);
            CAPTURE(static_cast<int>(dir), estHz, maxStep);
            CHECK(std::abs(estHz - 220.0) < 4.5);
            CHECK(maxStep < 0.08f);
        }
    }

    SECTION("Disperse engage at 0 is clickless and stage frequencies are SR-independent above 0.03") {
        // Verify sample-rate independence at disperse = 0.11 across 48 kHz vs 192 kHz
        const double hz48 = ln::law::disperseStageHz(500.0, 0, false, 0.5, 0.11, 48000.0);
        const double hz192 = ln::law::disperseStageHz(500.0, 0, false, 0.5, 0.11, 192000.0);
        CAPTURE(hz48, hz192);
        CHECK(std::abs(hz48 - hz192) < 1.0e-6);

        // Verify smooth phase continuity across 0 -> 0.0005 -> 0.005 (zero hard phase jump!)
        const double ph0 = ln::law::dispersePhaseRad(10000.0, 1200.0, 0.0005, 0.5, false, 48000.0);
        const double ph1 = ln::law::dispersePhaseRad(10000.0, 1200.0, 0.005, 0.5, false, 48000.0);
        const double ph4k = ln::law::dispersePhaseRad(4000.0, 1200.0, 0.005, 0.5, false, 48000.0);
        CAPTURE(ph0, ph1, ph4k);
        CHECK(std::abs(ph0) < 0.05);
        CHECK(std::abs(ph1) < 0.36);
        CHECK(std::abs(ph4k) < 0.14);

        // Verify live engine Disperse engage from 0.0 -> 0.15 has zero click step
        ln::Engine eng;
        eng.prepare(fs, 128, 2);
        auto p = ln::Params::defaults();
        p[ln::ParamId::coreMode] = static_cast<float>(ln::CoreMode::analogReese);
        p[ln::ParamId::filt1Mode] = static_cast<float>(ln::Filt1Mode::lp24);
        p[ln::ParamId::filt1Hz] = 6000.0f;
        p[ln::ParamId::subLevel] = 0.0f;
        p[ln::ParamId::genMix] = 0.0f;
        p[ln::ParamId::disperse] = 0.0f;
        p[ln::ParamId::limit] = 0.0f;
        p[ln::ParamId::attack] = 1.0f;
        eng.noteOn(41, 0.9f);
        std::vector<float> l(128), r(128);
        for (int b = 0; b < 20; ++b)
            eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 128);
        float prev = l.back();
        p[ln::ParamId::disperse] = 0.15f;
        float maxEngageStep = 0.0f;
        for (int b = 0; b < 12; ++b) {
            eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 128);
            for (float s : l) {
                maxEngageStep = std::max(maxEngageStep, std::abs(s - prev));
                prev = s;
            }
        }
        CAPTURE(maxEngageStep);
        CHECK(maxEngageStep < 0.25f);
    }

    SECTION("Post-Drive ADAA2 blend at 0.025 has no Nyquist comb notch and Re-Sculpt has no LR4 cancellation") {
        ln::PrintBuffer toneBuf;
        toneBuf.sampleRate = fs;
        toneBuf.rootMidiNote = 69; // A4
        toneBuf.generation = 1;
        toneBuf.length = 48000;
        toneBuf.left.resize(48000);
        toneBuf.right.resize(48000);
        // 12 kHz (fs/4) + 120 Hz (near subSplit) test print!
        for (int i = 0; i < 48000; ++i) {
            const float s = static_cast<float>(0.35 * std::sin(2.0 * hba::dsp::kPi * 12000.0 * i / fs) +
                                               0.35 * std::sin(2.0 * hba::dsp::kPi * 120.0 * i / fs));
            toneBuf.left[static_cast<std::size_t>(i)] = s;
            toneBuf.right[static_cast<std::size_t>(i)] = s;
        }
        toneBuf.finalize();

        const auto runPostRms = [&](float pd, ln::StrataRoute route) {
            ln::Engine eng;
            eng.prepare(fs, 256, 2);
            eng.publishPrint(toneBuf);
            auto p = ln::Params::defaults();
            p[ln::ParamId::subLevel] = 0.0f;
            p[ln::ParamId::subSplit] = 100.0f;
            p[ln::ParamId::genMix] = 1.0f;
            p[ln::ParamId::strataRoute] = static_cast<float>(route);
            p[ln::ParamId::strataBlend] = static_cast<float>(ln::StrataBlend::full);
            p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::forward);
            p[ln::ParamId::filt1Mode] = static_cast<float>(ln::Filt1Mode::lp24);
            p[ln::ParamId::filt1Hz] = 18000.0f;
            p[ln::ParamId::filt1Res] = 0.0f;
            p[ln::ParamId::filt2Mode] = static_cast<float>(ln::Filt2Mode::lp12);
            p[ln::ParamId::filt2Hz] = 18000.0f;
            p[ln::ParamId::drive] = 0.0f;
            p[ln::ParamId::postDrive] = pd;
            p[ln::ParamId::postTone] = 0.0f;
            p[ln::ParamId::disperse] = 0.0f;
            p[ln::ParamId::density] = 0.0f;
            p[ln::ParamId::limit] = 0.0f;
            p[ln::ParamId::attack] = 1.0f;
            eng.noteOn(69, 1.0f);
            std::vector<float> l(12288), r(12288);
            for (int pos = 0; pos < 12288; pos += 256)
                eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);
            double sq = 0.0;
            for (int i = 4096; i < 12288; ++i)
                sq += static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)];
            return std::sqrt(sq / 8192.0);
        };

        // Verify midpoint pd=0.025 (pdBlend=0.5) stays monotonically between endpoints pd=0.0 and pd=0.05
        // (zero Nyquist comb-notch dip and zero -12.8 dB LR4 phase-cancellation dip below endpoints!)
        for (const auto route : {ln::StrataRoute::parallel, ln::StrataRoute::resculpt}) {
            const double rms0 = runPostRms(0.0f, route);
            const double rmsMid = runPostRms(0.025f, route);
            const double rmsFull = runPostRms(0.05f, route);
            const double minEnd = std::min(rms0, rmsFull);
            const double dipBelowEndDb = 20.0 * std::log10(std::max(1e-9, rmsMid) / std::max(1e-9, minEnd));
            CAPTURE(static_cast<int>(route), rms0, rmsMid, rmsFull, dipBelowEndDb);
            CHECK(dipBelowEndDb > -0.35);
        }
    }

    SECTION("SVF allpass Disperse is flat-magnitude with positive stereo correlation") {
        const auto renderMid = [&](float disp) {
            ln::Engine eng;
            eng.prepare(fs, 256, 2);
            auto p = ln::Params::defaults();
            p[ln::ParamId::coreMode] = static_cast<float>(ln::CoreMode::analogReese);
            p[ln::ParamId::unison] = 0.5f;
            p[ln::ParamId::detune] = 16.0f;
            p[ln::ParamId::filt1Mode] = static_cast<float>(ln::Filt1Mode::lp24);
            p[ln::ParamId::filt1Hz] = 2400.0f;
            p[ln::ParamId::filt1Res] = 0.15f;
            p[ln::ParamId::filt2Mode] = static_cast<float>(ln::Filt2Mode::lp12);
            p[ln::ParamId::filt2Hz] = 14000.0f;
            p[ln::ParamId::drive] = 0.0f;
            p[ln::ParamId::subLevel] = 0.0f;
            p[ln::ParamId::genMix] = 0.0f;
            p[ln::ParamId::density] = 0.0f;
            p[ln::ParamId::width] = 0.5f;
            p[ln::ParamId::disperse] = disp;
            p[ln::ParamId::limit] = 0.0f;
            p[ln::ParamId::attack] = 1.0f;
            eng.noteOn(41, 0.95f); // F2
            std::vector<float> l(16384), r(16384);
            for (int pos = 0; pos < 16384; pos += 256)
                eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);
            double eL = 0.0, eR = 0.0, dot = 0.0;
            for (int i = 4096; i < 16384; ++i) {
                const double a = l[static_cast<std::size_t>(i)];
                const double b = r[static_cast<std::size_t>(i)];
                eL += a * a;
                eR += b * b;
                dot += a * b;
            }
            const double rms = std::sqrt(0.5 * (eL + eR) / 12288.0);
            const double corr = dot / (std::sqrt(eL * eR) + 1e-12);
            return std::pair<double, double>{rms, corr};
        };

        const auto [rms0, corr0] = renderMid(0.0f);
        for (const float disp : {0.35f, 0.55f, 0.85f}) {
            const auto [rmsD, corrD] = renderMid(disp);
            const double diffDb = std::abs(20.0 * std::log10(std::max(1e-9, rmsD) / std::max(1e-9, rms0)));
            CAPTURE(disp, rms0, rmsD, diffDb, corr0, corrD);
            CHECK(diffDb < 0.75);
            CHECK(corrD > 0.25);
        }
    }

    SECTION("LP 24 is maximally flat Butterworth at res=0 and controlled at res=0.35") {
        constexpr double fc = 1200.0;
        const double dc0 = std::abs(ln::law::filt1Response(ln::Filt1Mode::lp24, 10.0, fc, 0.0, 0.5, fs));
        double maxBump0Db = -99.0;
        for (double f = 40.0; f <= 600.0; f *= 1.15) {
            const double m = std::abs(ln::law::filt1Response(ln::Filt1Mode::lp24, f, fc, 0.0, 0.5, fs));
            maxBump0Db = std::max(maxBump0Db, 20.0 * std::log10(m / dc0));
        }
        CAPTURE(maxBump0Db);
        CHECK(maxBump0Db < 0.05);

        const double dc35 = std::abs(ln::law::filt1Response(ln::Filt1Mode::lp24, 10.0, fc, 0.35, 0.5, fs));
        double maxPeak35Db = -99.0;
        for (double f = 600.0; f <= 1600.0; f += 15.0) {
            const double m = std::abs(ln::law::filt1Response(ln::Filt1Mode::lp24, f, fc, 0.35, 0.5, fs));
            maxPeak35Db = std::max(maxPeak35Db, 20.0 * std::log10(m / dc35));
        }
        CAPTURE(maxPeak35Db);
        CHECK(maxPeak35Db > 1.5);
        CHECK(maxPeak35Db < 6.5);
    }

    SECTION("All 8 CoreModes render finite, DC-centered, rich Reese bodies") {
        for (int m = 0; m < 8; ++m) {
            ln::Engine eng;
            eng.prepare(fs, 256, 2);
            auto p = ln::Params::defaults();
            p[ln::ParamId::coreMode] = static_cast<float>(m);
            p[ln::ParamId::tone] = 0.72f;
            p[ln::ParamId::unison] = 0.70f;
            p[ln::ParamId::detune] = 20.0f;
            p[ln::ParamId::filt1Mode] = static_cast<float>(ln::Filt1Mode::lp24);
            p[ln::ParamId::filt1Hz] = 8000.0f;
            p[ln::ParamId::filt1Res] = 0.0f;
            p[ln::ParamId::filt2Mode] = static_cast<float>(ln::Filt2Mode::lp12);
            p[ln::ParamId::filt2Hz] = 16000.0f;
            p[ln::ParamId::drive] = 0.0f;
            p[ln::ParamId::subLevel] = 0.0f;
            p[ln::ParamId::genMix] = 0.0f;
            p[ln::ParamId::disperse] = 0.0f;
            p[ln::ParamId::density] = 0.0f;
            p[ln::ParamId::limit] = 0.0f;
            p[ln::ParamId::attack] = 1.0f;
            eng.noteOn(29, 0.95f); // F1
            std::vector<float> l(16384), r(16384);
            for (int pos = 0; pos < 16384; pos += 256)
                eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);
            double sum = 0.0, sq = 0.0;
            for (int i = 4096; i < 16384; ++i) {
                const float s = l[static_cast<std::size_t>(i)];
                REQUIRE(std::isfinite(s));
                sum += s;
                sq += static_cast<double>(s) * static_cast<double>(s);
            }
            const double mean = sum / 12288.0;
            const double rms = std::sqrt(sq / 12288.0);
            CAPTURE(m, mean, rms);
            CHECK(std::abs(mean) < 0.02);
            CHECK(rms > 0.08);
        }
    }
}

TEST_CASE("A press on the pad plays a note of its own only with Touch Play on", "[engine][pad]") {
    constexpr double fs = 48000.0;
    const auto peakOver = [](ln::Engine& eng, const ln::Params& p, int blocks) {
        std::array<float, 256> l{}, r{};
        float peak = 0.0f;
        for (int b = 0; b < blocks; ++b) {
            eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 256);
            for (std::size_t i = 0; i < l.size(); ++i)
                peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
        }
        return peak;
    };

    auto p = ln::Params::defaults();
    REQUIRE(p[ln::ParamId::touchPlay] == 0.0f);

    SECTION("off, a press is silent; on, it plays, and turning it off mid-press lets the note go") {
        ln::Engine eng;
        eng.prepare(fs, 256, 4);
        p[ln::ParamId::padTouch] = 1.0f;
        CHECK(peakOver(eng, p, 40) < 1.0e-4f);

        p[ln::ParamId::touchPlay] = 1.0f;
        const float playing = peakOver(eng, p, 40);
        CHECK(playing > 0.05f);

        p[ln::ParamId::touchPlay] = 0.0f;
        peakOver(eng, p, 400); // the release and the tail
        CHECK(peakOver(eng, p, 20) < playing * 0.01f);
    }

    SECTION("Drone hold plays whatever Touch Play says") {
        ln::Engine eng;
        eng.prepare(fs, 256, 4);
        p[ln::ParamId::padHold] = 1.0f;
        CHECK(peakOver(eng, p, 40) > 0.05f);
    }
}

TEST_CASE("MPE: two Poly 4 notes on separate member channels bend, press, and slide independently", "[engine][mpe]") {
    constexpr double fs = 48000.0;
    const auto dftDb = [&](const std::vector<float>& x, double hz) {
        double re = 0.0, im = 0.0;
        const std::size_t n = x.size();
        for (std::size_t i = 0; i < n; ++i) {
            const double w =
                0.5 - 0.5 * std::cos(2.0 * hba::dsp::kPi * static_cast<double>(i) / static_cast<double>(n));
            const double ph = 2.0 * hba::dsp::kPi * hz * static_cast<double>(i) / fs;
            re += static_cast<double>(x[i]) * w * std::cos(ph);
            im -= static_cast<double>(x[i]) * w * std::sin(ph);
        }
        const double mag = 2.0 * std::hypot(re, im) / static_cast<double>(n);
        return 20.0 * std::log10(std::max(mag, 1.0e-12));
    };
    const auto midiHz = [](double midi) { return 440.0 * std::pow(2.0, (midi - 69.0) / 12.0); };
    const auto runBlocks = [](ln::Engine& eng, const ln::Params& p, int frames) {
        std::vector<float> l(static_cast<std::size_t>(frames)), r(static_cast<std::size_t>(frames));
        for (int pos = 0; pos < frames; pos += 256)
            eng.process(p, {128.0, 0.0, true}, l.data() + pos, r.data() + pos, std::min(256, frames - pos));
        for (std::size_t i = 0; i < l.size(); ++i)
            l[i] = 0.5f * (l[i] + r[i]);
        return l;
    };

    ln::Params p = ln::Params::defaults();
    p[ln::ParamId::playMode] = static_cast<float>(ln::PlayMode::poly4);
    p[ln::ParamId::coreMode] = static_cast<float>(ln::CoreMode::subFold);
    p[ln::ParamId::tone] = 0.0f;
    p[ln::ParamId::octave] = 2.0f; // 0 oct
    p[ln::ParamId::subLevel] = 0.0f;
    p[ln::ParamId::subSplit] = 55.0f;
    p[ln::ParamId::unison] = 0.0f;
    p[ln::ParamId::detune] = 0.0f;
    p[ln::ParamId::width] = 0.0f;
    p[ln::ParamId::drive] = 0.0f;
    p[ln::ParamId::postDrive] = 0.0f;
    p[ln::ParamId::disperse] = 0.0f;
    p[ln::ParamId::density] = 0.0f;
    p[ln::ParamId::filt1Hz] = 16000.0f;
    p[ln::ParamId::filt1Res] = 0.0f;
    p[ln::ParamId::filt2Mode] = 2.0f; // LP 12
    p[ln::ParamId::filt2Hz] = 16000.0f;
    p[ln::ParamId::filt2Res] = 0.0f;
    p[ln::ParamId::attack] = 2.0f;
    p[ln::ParamId::sustain] = 1.0f;
    p[ln::ParamId::release] = 20.0f;
    p[ln::ParamId::limit] = 0.0f;
    p[ln::ParamId::motion] = 0.0f;
    p[ln::ParamId::outputGain] = 0.0f;

    ln::ModRoutes routes{};
    routes[0] = {ln::ModSource::pressure, *ln::modDestFor(ln::ParamId::outputGain), -1.0f}; // full pressure: -6 dB
    routes[1] = {ln::ModSource::slide, *ln::modDestFor(ln::ParamId::outputGain), -1.0f};    // +1 slide: -6 dB

    ln::Engine eng;
    eng.prepare(fs, 256, 2);
    eng.setRoutes(routes);

    constexpr int kLow = 55;  // G3 = 196.00 Hz (+2 st = A3 = 220 Hz)
    constexpr int kHigh = 64; // E4 = 329.63 Hz (coprime to both 196 Hz and 220 Hz harmonics)
    eng.noteOn(kLow, 0.9f, 2);
    eng.noteOn(kHigh, 0.9f, 3);
    runBlocks(eng, p, 8192);
    const auto before = runBlocks(eng, p, 8192);
    const double lowBefore = dftDb(before, midiHz(kLow));
    const double highBefore = dftDb(before, midiHz(kHigh));
    REQUIRE(lowBefore > -35.0);
    REQUIRE(highBefore > -35.0);

    // Bend ch 2 up by +2 semitones (C3 -> D3); ch 3 (E4) stays unmoved.
    eng.setChannelBend(2, 2.0f);
    runBlocks(eng, p, 4096);
    const auto bent = runBlocks(eng, p, 8192);
    CHECK(dftDb(bent, midiHz(kLow + 2)) > dftDb(bent, midiHz(kLow)) + 12.0);
    CHECK(dftDb(bent, midiHz(kHigh)) == Catch::Approx(highBefore).margin(2.0));
    eng.setChannelBend(2, 0.0f);
    runBlocks(eng, p, 4096);

    // Press ch 2 to 1.0 (-6 dB on ch 2); ch 3 stays near its original level.
    eng.setChannelPressure(2, 1.0f);
    runBlocks(eng, p, 4096);
    const auto pressed = runBlocks(eng, p, 8192);
    CHECK(dftDb(pressed, midiHz(kLow)) < lowBefore - 4.0);
    CHECK(dftDb(pressed, midiHz(kHigh)) == Catch::Approx(highBefore).margin(1.5));
    eng.setChannelPressure(2, 0.0f);
    runBlocks(eng, p, 4096);

    // Slide ch 3 up to 1.0 (-6 dB on ch 3); ch 2 stays near its original level.
    eng.setChannelSlide(3, 1.0f);
    runBlocks(eng, p, 4096);
    const auto slid = runBlocks(eng, p, 8192);
    CHECK(dftDb(slid, midiHz(kHigh)) < highBefore - 4.0);
    CHECK(dftDb(slid, midiHz(kLow)) == Catch::Approx(lowBefore).margin(1.5));

    // Releasing member channel 2 leaves member channel 3 sounding.
    eng.releaseChannel(2);
    runBlocks(eng, p, 12000);
    const auto ch3Only = runBlocks(eng, p, 8192);
    CHECK(dftDb(ch3Only, midiHz(kLow)) < lowBefore - 20.0);
    CHECK(dftDb(ch3Only, midiHz(kHigh)) > -45.0);
}

TEST_CASE("Poly 4 keeps the older finger's filter, saturation and string spread alive", "[engine][mpe]") {
    using Id = ln::ParamId;
    for (const auto dest : {Id::filt1Hz, Id::filt1Res, Id::drive, Id::detune, Id::tone, Id::outputGain}) {
        CAPTURE(ln::spec(dest).key);
        auto run = [&](int channel) {
            auto p = ln::Params::defaults();
            p[Id::playMode] = static_cast<float>(ln::PlayMode::poly4);
            p[Id::filt1Hz] = 1200.0f;
            p[Id::filt1Mode] = static_cast<float>(ln::Filt1Mode::lp24);
            p[Id::tone] = 0.52f;
            p[Id::drive] = 0.36f;
            p[Id::detune] = 18.0f;
            p[Id::unison] = 0.9f;
            p[Id::genMix] = 0.0f;
            ln::ModRoutes routes{};
            routes[0] = {ln::ModSource::pressure, *ln::modDestFor(dest), 0.72f};
            ln::Engine eng;
            eng.prepare(48000.0, 128, 2);
            eng.setRoutes(routes);
            eng.noteOn(51, 0.8f, 2);
            eng.noteOn(62, 0.8f, 3);
            std::array<float, 128> l{}, r{};
            for (int i = 0; i < 60; ++i) {
                if (i == 20)
                    eng.setChannelPressure(channel, 0.88f);
                eng.process(p, {128.0, 0.0, true}, l.data(), r.data(), 128);
            }
            return l;
        };
        const auto rest = run(4), first = run(2), last = run(3);
        auto distance = [](const auto& a, const auto& b) {
            double sum = 0;
            for (std::size_t j = 0; j < a.size(); ++j)
                sum += std::abs(a[j] - b[j]);
            return sum;
        };
        CHECK(distance(first, rest) > 0.001);
        CHECK(distance(last, rest) > 0.001);
        CHECK(distance(first, last) > 0.001);
    }
}

TEST_CASE("MPE unison fallback restores velocity and Poly 4 keeps only the held member", "[engine][mpe]") {
    for (auto mode : {ln::PlayMode::mono, ln::PlayMode::legato}) {
        CAPTURE(mode);
        ln::Engine eng;
        eng.prepare(48000, 256, 2);
        auto params = ln::Params::defaults();
        params[ln::ParamId::playMode] = static_cast<float>(mode);
        params[ln::ParamId::attack] = 1.0f;
        params[ln::ParamId::sustain] = 1.0f;
        const auto play = [&] {
            std::array<float, 256> l{}, r{};
            eng.process(params, {128.0, 0.0, true}, l.data(), r.data(), 256);
            return eng.telemetry().mod.source[static_cast<std::size_t>(ln::ModSource::velocity)];
        };
        play();
        eng.noteOn(48, 0.35f, 2);
        CHECK(play() == 0.35f);
        eng.noteOn(48, 0.91f, 3);
        CHECK(play() == 0.91f);
        eng.releaseChannel(3);
        CHECK(play() == 0.35f);
        eng.noteOn(48, 0.67f, 4);
        CHECK(play() == 0.67f);
        eng.setChannelSustain(4, true);
        eng.noteOff(48, 4);
        CHECK(play() == 0.35f);
        params[ln::ParamId::playMode] = static_cast<float>(ln::PlayMode::poly4);
        play();
        CHECK(eng.telemetry().activeVoices == 1);
    }
}
