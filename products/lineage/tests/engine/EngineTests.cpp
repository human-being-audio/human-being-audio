// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ln/dsp_law.h"
#include "ln/engine.h"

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

    const auto gen2 = ln::Engine::renderPrint(p, ln::ModRoutes{}, ln::defaultModCurves(), fs, 172.0, soundingRoot);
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
    const auto gen3 =
        ln::Engine::renderPrint(stackParams, ln::ModRoutes{}, ln::defaultModCurves(), fs, 172.0, 33, &gen2, true);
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

TEST_CASE("Lineage 2.0 is bit-exact across block sizes and BPM-independent in Free Hz mode", "[engine]") {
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

    const auto gen2 = ln::Engine::renderPrint(p, ln::defaultRoutes(), ln::defaultModCurves(), fs, 172.0, 29);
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

TEST_CASE("Lineage reports the decimator's group delay, not an up/down oversampler round trip", "[engine]") {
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
