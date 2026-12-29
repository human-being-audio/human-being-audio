// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tl/engine.h"

#include <hba/core/test/allocations.h>
#include <hba/core/test/sweep.h>
#include <hba/dsp/control.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace {

// Estimate dominant frequency in [fMin, fMax] via DFT peak (test utility).
double dominantHz(const std::vector<float>& x, int start, int count, double sr, double fMin, double fMax) {
    double bestHz = fMin;
    double bestMag = -1.0;
    const int steps = 200;
    for (int s = 0; s <= steps; ++s) {
        const double hz = fMin + (fMax - fMin) * static_cast<double>(s) / static_cast<double>(steps);
        const double w = 2.0 * std::numbers::pi * hz / sr;
        double re = 0.0, im = 0.0;
        for (int i = 0; i < count; ++i) {
            const double win = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / count);
            const double v = static_cast<double>(x[static_cast<std::size_t>(start + i)]) * win;
            re += v * std::cos(w * i);
            im -= v * std::sin(w * i);
        }
        const double mag = re * re + im * im;
        if (mag > bestMag) {
            bestMag = mag;
            bestHz = hz;
        }
    }
    return bestHz;
}

double rms(const std::vector<float>& x, int start, int count) {
    REQUIRE(start >= 0);
    REQUIRE(count >= 0);
    REQUIRE(static_cast<std::size_t>(start + count) <= x.size());
    double sum = 0.0;
    for (int i = 0; i < count; ++i) {
        const double v = static_cast<double>(x[static_cast<std::size_t>(start + i)]);
        sum += v * v;
    }
    return std::sqrt(sum / static_cast<double>(std::max(1, count)));
}

} // namespace

TEST_CASE("Timeslip audio thread performs zero heap allocations across all read modes", "[engine][rt]") {
    tl::Engine engine;
    engine.prepare(48000.0, 4);
    tl::Params p = tl::Params::defaults();
    p.set(tl::ParamId::multiband, 1.0f);
    p.set(tl::ParamId::filterOn, 1.0f);
    p.set(tl::ParamId::drive, 0.5f);
    p.set(tl::ParamId::gateDepth, 0.7f);
    p.set(tl::ParamId::stereoSlip, 0.5f);

    std::vector<float> L(256, 0.1f), R(256, -0.1f);
    // Warm up once before measuring.
    engine.process(p, {128.0, 0.0, true}, L.data(), R.data(), 256);

    hba::core::test::Allocations probe;
    for (int mode = 0; mode < 4; ++mode) {
        p.set(tl::ParamId::readMode, static_cast<float>(mode));
        for (int blk = 0; blk < 16; ++blk) {
            p.set(tl::ParamId::spliceWidth, 1.0f);
            p.set(tl::ParamId::spliceAmount, static_cast<float>(blk) / 15.0f);
            p.set(tl::ParamId::spliceGate, static_cast<float>(blk) / 15.0f);
            p.set(tl::ParamId::padScan, static_cast<float>(blk) * 0.8f);
            p.set(tl::ParamId::bodyShift, static_cast<float>(blk) - 6.0f);
            p.set(tl::ParamId::filterModel, static_cast<float>(blk));
            p.set(tl::ParamId::airReturn, static_cast<float>(blk) / 15.0f);
            p.set(tl::ParamId::airEdge, 16000.0f - static_cast<float>(blk) * 1000.0f);
            const double ppq = static_cast<double>(blk) * 256.0 * (128.0 / 60.0 / 48000.0);
            engine.process(p, {128.0, ppq, true}, L.data(), R.data(), 256);
        }
    }
    CHECK(probe.allocated() == 0);
}

TEST_CASE("Tape Half-Time drops 440 Hz to 220 Hz while Sync Pitch holds 440 Hz and shifts +12 st to 880 Hz",
          "[engine]") {
    constexpr double sr = 48000.0;
    constexpr double bpm = 120.0;
    constexpr int total = 48000; // 2 beats = half of 1-bar cycle

    const auto run = [&](tl::ReadMode mode, float pitchSt) {
        tl::Engine engine;
        engine.prepare(sr, 4);
        tl::Params p = tl::Params::defaults();
        p.set(tl::ParamId::readMode, static_cast<float>(mode));
        p.set(tl::ParamId::pitchShift, pitchSt);
        p.set(tl::ParamId::platterInertia, 0.0f);
        p.set(tl::ParamId::limit, 0.0f);
        p.set(tl::ParamId::timeDepth, 1.0f);
        auto bank = tl::defaultSlotBank();
        bank[0] = tl::makeSlot("Half", tl::TimeMove::halfTime, tl::GateMove::open);
        engine.setSlots(bank);

        std::vector<float> L(total), R(total);
        for (int i = 0; i < total; ++i)
            L[static_cast<std::size_t>(i)] = R[static_cast<std::size_t>(i)] =
                0.35f *
                std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * static_cast<float>(i) / static_cast<float>(sr));
        const double qps = bpm / (60.0 * sr);
        for (int off = 0; off < total; off += 256) {
            const int n = std::min(256, total - off);
            engine.process(p, {bpm, qps * off, true}, L.data() + off, R.data() + off, n);
        }
        return L;
    };

    const auto tapeOut = run(tl::ReadMode::tape, 0.0f);
    CHECK(dominantHz(tapeOut, 16000, 16384, sr, 150.0, 600.0) == Catch::Approx(220.0).margin(8.0));

    const auto syncOut = run(tl::ReadMode::syncPitch, 0.0f);
    CHECK(dominantHz(syncOut, 16000, 16384, sr, 200.0, 700.0) == Catch::Approx(440.0).margin(12.0));

    const auto angelOut = run(tl::ReadMode::syncPitch, 12.0f);
    CHECK(dominantHz(angelOut, 16000, 16384, sr, 600.0, 1100.0) == Catch::Approx(880.0).margin(20.0));
}

TEST_CASE("Freeze Grain sustains audible sound during 0x pause where pure Tape goes silent", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr double bpm = 120.0;
    constexpr int total = 48000;

    const auto runFreeze = [&](tl::ReadMode mode) {
        tl::Engine engine;
        engine.prepare(sr, 4);
        tl::Params p = tl::Params::defaults();
        p.set(tl::ParamId::readMode, static_cast<float>(mode));
        p.set(tl::ParamId::platterInertia, 0.0f);
        p.set(tl::ParamId::limit, 0.0f);
        auto bank = tl::defaultSlotBank();
        bank[0] = tl::makeSlot("Freeze", tl::TimeMove::slowMoFreeze, tl::GateMove::open);
        engine.setSlots(bank);

        std::vector<float> L(total), R(total);
        for (int i = 0; i < total; ++i)
            L[static_cast<std::size_t>(i)] = R[static_cast<std::size_t>(i)] =
                0.35f *
                std::sin(2.0f * std::numbers::pi_v<float> * 330.0f * static_cast<float>(i) / static_cast<float>(sr));
        const double qps = bpm / (60.0 * sr);
        for (int off = 0; off < total; off += 256) {
            const int n = std::min(256, total - off);
            engine.process(p, {bpm, qps * off, true}, L.data() + off, R.data() + off, n);
        }
        return L;
    };

    // Beat 2 (samples 26000..42000 at 120 BPM) is the 0x freeze segment of Slow Freeze.
    const auto frozen = runFreeze(tl::ReadMode::freezeGrain);
    // Compute AC RMS (subtract DC mean) during the frozen window.
    double mean = 0.0;
    for (int i = 28000; i < 42000; ++i)
        mean += frozen[static_cast<std::size_t>(i)];
    mean /= 14000.0;
    double ac = 0.0;
    for (int i = 28000; i < 42000; ++i) {
        const double d = frozen[static_cast<std::size_t>(i)] - mean;
        ac += d * d;
    }
    const double acRms = std::sqrt(ac / 14000.0);
    CHECK(acRms > 0.12);
}

TEST_CASE("Sub Mono locks bass correlation above 0.995 even at maximum Stereo Slip", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr double bpm = 128.0;
    constexpr int total = 48000;

    tl::Engine engine;
    engine.prepare(sr, 4);
    tl::Params p = tl::Params::defaults();
    p.set(tl::ParamId::multiband, 1.0f);
    p.set(tl::ParamId::lowSplit, 180.0f);
    p.set(tl::ParamId::subMono, 1.0f);
    p.set(tl::ParamId::stereoSlip, 1.0f);
    p.set(tl::ParamId::limit, 0.0f);

    std::vector<float> L(total), R(total);
    for (int i = 0; i < total; ++i) {
        // Pure 65 Hz sub bass with stereo difference.
        L[static_cast<std::size_t>(i)] =
            0.4f * std::sin(2.0f * std::numbers::pi_v<float> * 65.0f * static_cast<float>(i) / static_cast<float>(sr));
        R[static_cast<std::size_t>(i)] =
            0.4f * std::cos(2.0f * std::numbers::pi_v<float> * 65.0f * static_cast<float>(i) / static_cast<float>(sr));
    }
    const double qps = bpm / (60.0 * sr);
    for (int off = 0; off < total; off += 256) {
        const int n = std::min(256, total - off);
        engine.process(p, {bpm, qps * off, true}, L.data() + off, R.data() + off, n);
    }

    double dot = 0.0, eL = 0.0, eR = 0.0;
    for (int i = 12000; i < total; ++i) {
        const double l = L[static_cast<std::size_t>(i)];
        const double r = R[static_cast<std::size_t>(i)];
        dot += l * r;
        eL += l * l;
        eR += r * r;
    }
    const double corr = dot / std::sqrt(std::max(1e-12, eL * eR));
    CHECK(corr >= 0.995);
}

TEST_CASE("Hold mode passes dry until pad is pressed and ignores MIDI notes unless midiNotes is On", "[engine]") {
    constexpr double sr = 48000.0;
    tl::Engine engine;
    engine.prepare(sr, 4);
    tl::Params p = tl::Params::defaults();
    p.set(tl::ParamId::playMode, static_cast<float>(tl::PlayMode::hold));
    p.set(tl::ParamId::launchQuant, 0.0f);  // Instant
    p.set(tl::ParamId::releaseQuant, 0.0f); // Instant
    p.set(tl::ParamId::midiNotes, 0.0f);    // Off by default!

    std::vector<float> L(512, 0.25f), R(512, 0.25f);
    // Incoming synth MIDI note C3 must NOT hijack Timeslip when midiNotes is off.
    engine.noteOn(48, 1);
    engine.process(p, {120.0, 0.0, true}, L.data(), R.data(), 512);
    CHECK_FALSE(engine.telemetry().slotEngaged);
    engine.noteOff(48, 1);

    // Stage pad engages immediately even with midiNotes off.
    engine.setStagePad(2, true);
    engine.process(p, {120.0, 0.05, true}, L.data(), R.data(), 512);
    CHECK(engine.telemetry().slotEngaged);
    CHECK(engine.telemetry().activeSlot == 2);

    engine.setStagePad(2, false);
    engine.process(p, {120.0, 0.1, true}, L.data(), R.data(), 512);
    CHECK_FALSE(engine.telemetry().slotEngaged);

    // With midiNotes enabled, MIDI note D3 (50 = Slot 3, index 2) engages Slot 3.
    p.set(tl::ParamId::midiNotes, 1.0f);
    engine.process(p, {120.0, 0.15, true}, L.data(), R.data(), 512);
    engine.noteOn(50, 1);
    engine.process(p, {120.0, 0.2, true}, L.data(), R.data(), 512);
    CHECK(engine.telemetry().slotEngaged);
    CHECK(engine.telemetry().activeSlot == 2);
}

TEST_CASE("Timeslip scrubs non-finite input samples and reports finite vs infinite tail accurately", "[engine]") {
    tl::Engine engine;
    engine.prepare(48000.0, 4);
    tl::Params p = tl::Params::defaults();
    CHECK(std::isfinite(engine.tailSeconds(p, {})));

    p.set(tl::ParamId::filterOn, 1.0f);
    p.set(tl::ParamId::filterModel, static_cast<float>(hba::dsp::FilterModel::ladder24));
    p.set(tl::ParamId::filterRes, 0.98f);
    CHECK(std::isinf(engine.tailSeconds(p, {})));

    p.set(tl::ParamId::filterRes, 0.25f);
    CHECK(std::isfinite(engine.tailSeconds(p, {})));

    std::vector<float> L(256, 0.0f), R(256, 0.0f);
    L[10] = std::numeric_limits<float>::quiet_NaN();
    R[20] = std::numeric_limits<float>::infinity();
    engine.process(p, {120.0, 0.0, true}, L.data(), R.data(), 256);
    for (int i = 0; i < 256; ++i) {
        CHECK(std::isfinite(L[static_cast<std::size_t>(i)]));
        CHECK(std::isfinite(R[static_cast<std::size_t>(i)]));
    }
    CHECK(rms(L, 0, 256) < 1.0);
}

TEST_CASE("Latch mode toggles cleanly with instant or quantized launch/release and param+pad sync", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr double bpm = 120.0;
    constexpr double qps = bpm / (60.0 * sr);
    tl::Engine engine;
    engine.prepare(sr, 4);
    tl::Params p = tl::Params::defaults();
    p.set(tl::ParamId::playMode, static_cast<float>(tl::PlayMode::latch));
    p.set(tl::ParamId::launchQuant, 0.0f);  // Instant
    p.set(tl::ParamId::releaseQuant, 2.0f); // 1/8 = 0.5 Q

    std::vector<float> L(256, 0.1f), R(256, 0.1f);
    engine.process(p, {bpm, 0.0, true}, L.data(), R.data(), 256);
    CHECK_FALSE(engine.telemetry().slotEngaged);

    // Clicking pad 2 (sets ParamId::slot=1 AND fast press+release in same block) must latch Slot 2 ON.
    p.set(tl::ParamId::slot, 1.0f);
    engine.setStagePad(1, true);
    engine.setStagePad(1, false);
    engine.process(p, {bpm, 0.1, true}, L.data(), R.data(), 256);
    CHECK(engine.telemetry().slotEngaged);
    CHECK(engine.telemetry().activeSlot == 1);

    // Clicking pad 3 while pad 2 is latched must switch to Slot 3 and stay engaged.
    p.set(tl::ParamId::slot, 2.0f);
    engine.setStagePad(2, true);
    engine.setStagePad(2, false);
    engine.process(p, {bpm, 0.2, true}, L.data(), R.data(), 256);
    CHECK(engine.telemetry().slotEngaged);
    CHECK(engine.telemetry().activeSlot == 2);

    // Clicking pad 3 again must respect releaseQuant (1/8 = 0.5 Q -> stays engaged until 0.5 Q boundary).
    engine.setStagePad(2, true);
    engine.setStagePad(2, false);
    engine.process(p, {bpm, 0.25, true}, L.data(), R.data(), 256);
    CHECK(engine.telemetry().slotEngaged);
    CHECK(engine.telemetry().queuedSlot == 2);

    // Advance past the 0.25 Q remaining to boundary -> must disengage cleanly.
    double ppq = 0.25 + qps * 256.0;
    for (int b = 0; b < 30; ++b) {
        engine.process(p, {bpm, ppq, true}, L.data(), R.data(), 256);
        ppq += qps * 256.0;
    }
    CHECK_FALSE(engine.telemetry().slotEngaged);
}

TEST_CASE("Hold cancels pending release on re-press and One-Shot completes across DAW loop wrap", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr double bpm = 120.0;
    constexpr double qps = bpm / (60.0 * sr);
    tl::Engine engine;
    engine.prepare(sr, 4);
    tl::Params p = tl::Params::defaults();
    p.set(tl::ParamId::playMode, static_cast<float>(tl::PlayMode::hold));
    p.set(tl::ParamId::launchQuant, 0.0f);  // Instant
    p.set(tl::ParamId::releaseQuant, 3.0f); // 1/4 = 1.0 Q

    std::vector<float> L(256, 0.1f), R(256, 0.1f);
    engine.setStagePad(0, true);
    engine.process(p, {bpm, 0.1, true}, L.data(), R.data(), 256);
    CHECK(engine.telemetry().slotEngaged);

    // Release queues quantized release, then re-pressing same pad must cancel that pending release.
    engine.setStagePad(0, false);
    engine.process(p, {bpm, 0.2, true}, L.data(), R.data(), 256);
    CHECK(engine.telemetry().queuedSlot == 0);
    engine.setStagePad(0, true);
    engine.process(p, {bpm, 0.3, true}, L.data(), R.data(), 256);
    CHECK(engine.telemetry().queuedSlot == -1);
    CHECK(engine.telemetry().slotEngaged);

    // Switch to One-Shot (disengages immediately), trigger near end of a 1-bar loop that wraps 4.0 -> 0.0.
    engine.setStagePad(0, false);
    p.set(tl::ParamId::playMode, static_cast<float>(tl::PlayMode::oneShot));
    p.set(tl::ParamId::cycleLen, 2.0f); // 1/2 bar = 2.0 Q
    engine.process(p, {bpm, 3.5, true}, L.data(), R.data(), 256);
    CHECK_FALSE(engine.telemetry().slotEngaged);

    engine.setStagePad(0, true);
    engine.setStagePad(0, false);
    double ppq = 3.5;
    engine.process(p, {bpm, ppq, true}, L.data(), R.data(), 256);
    CHECK(engine.telemetry().slotEngaged);

    // Advance 2.2 Q while wrapping DAW transport ppq modulo 4.0 (must still be ON at 1.5 Q, OFF past 2.0 Q).
    const int midBlocks = static_cast<int>(std::floor(1.5 / (qps * 256.0)));
    for (int b = 0; b < midBlocks; ++b) {
        ppq = std::fmod(ppq + qps * 256.0, 4.0);
        engine.process(p, {bpm, ppq, true}, L.data(), R.data(), 256);
    }
    CHECK(engine.telemetry().slotEngaged);
    const int remBlocks = static_cast<int>(std::ceil(0.8 / (qps * 256.0)));
    for (int b = 0; b < remBlocks; ++b) {
        ppq = std::fmod(ppq + qps * 256.0, 4.0);
        engine.process(p, {bpm, ppq, true}, L.data(), R.data(), 256);
    }
    CHECK_FALSE(engine.telemetry().slotEngaged);
}

TEST_CASE("Multiband LR4 mix 50% stays phase-coherent without crossover notches", "[engine]") {
    constexpr double sr = 48000.0;
    tl::Engine engine;
    engine.prepare(sr, 4);
    tl::Params p = tl::Params::defaults();
    p.set(tl::ParamId::multiband, 1.0f);
    p.set(tl::ParamId::lowSplit, 160.0f);
    p.set(tl::ParamId::highSplit, 2400.0f);
    p.set(tl::ParamId::timeDepth, 0.0f);
    p.set(tl::ParamId::mix, 0.5f);
    p.set(tl::ParamId::limit, 0.0f);

    for (const double hz : {160.0, 2400.0}) {
        engine.clearAudio();
        constexpr int total = 12000;
        std::vector<float> L(total), R(total);
        for (int i = 0; i < total; ++i) {
            const float s = 0.25f * static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * i / sr));
            L[static_cast<std::size_t>(i)] = s;
            R[static_cast<std::size_t>(i)] = s;
        }
        for (int off = 0; off < total; off += 256) {
            const int n = std::min(256, total - off);
            engine.process(p, {120.0, 0.0, true}, L.data() + off, R.data() + off, n);
        }
        const double outRms = rms(L, 6000, 5000);
        const double inRms = 0.25 / std::sqrt(2.0);
        const double errDb = std::abs(20.0 * std::log10(std::max(1e-9, outRms / inRms)));
        CHECK(errDb < 0.35);
    }
}

TEST_CASE("Stereo Slip evaluates Right channel Freeze Grain at Right phase and modulated Input Gain applies",
          "[engine]") {
    constexpr double sr = 48000.0;
    constexpr double bpm = 120.0;
    constexpr double qps = bpm / (60.0 * sr);
    tl::Engine engine;
    engine.prepare(sr, 4);

    // 1. Freeze Grain with Stereo Slip = 1.0 (+90 deg = +0.25 cycle on R):
    // slowMoFreeze freezes during [0.25..0.5] and [0.75..1.0], so when L is at [0.0..0.25] (+1x), R is at [0.25..0.5]
    // (0x freeze). R must sustain AC energy during [0.0..0.25] rather than dropping silent!
    tl::SlotBank slots = tl::defaultSlotBank();
    slots[0] = tl::makeSlot("Freeze", tl::TimeMove::slowMoFreeze, tl::GateMove::open);
    engine.setSlots(slots);

    tl::Params p = tl::Params::defaults();
    p.set(tl::ParamId::readMode, static_cast<float>(tl::ReadMode::freezeGrain));
    p.set(tl::ParamId::stereoSlip, 1.0f);
    p.set(tl::ParamId::cycleLen, 6.0f); // 1 bar = 4 Q = 2.0 s
    p.set(tl::ParamId::limit, 0.0f);

    constexpr int total = 144000; // 3.0 s (1.5 bars)
    std::vector<float> L(total), R(total);
    for (int i = 0; i < total; ++i) {
        const float s = 0.35f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 330.0 * i / sr));
        L[static_cast<std::size_t>(i)] = s;
        R[static_cast<std::size_t>(i)] = s;
    }
    for (int off = 0; off < total; off += 256) {
        const int n = std::min(256, total - off);
        engine.process(p, {bpm, qps * off, true}, L.data() + off, R.data() + off, n);
    }
    // At bar 2 beat 1 (t = 2.05..2.45 s => samples 98400..117600), L is +1x and R is at phase 0.275..0.475 (0x
    // freeze!).
    double meanR = 0.0;
    for (int i = 100000; i < 116000; ++i)
        meanR += R[static_cast<std::size_t>(i)];
    meanR /= 16000.0;
    double acR = 0.0;
    for (int i = 100000; i < 116000; ++i) {
        const double d = R[static_cast<std::size_t>(i)] - meanR;
        acR += d * d;
    }
    CHECK(std::sqrt(acR / 16000.0) > 0.12);

    // 2. Modulated Input Gain via Macro 1 must genuinely boost wet output.
    tl::Engine mEng;
    mEng.prepare(sr, 4);
    tl::Params mp = tl::Params::defaults();
    mp.set(tl::ParamId::timeDepth, 0.0f);
    mp.set(tl::ParamId::mix, 1.0f);
    mp.set(tl::ParamId::limit, 0.0f);
    tl::ModRoutes routes{};
    routes[0] = tl::makeRoute(tl::ModSource::macro1, tl::ParamId::inputGain, 0.5f); // +12 dB
    mEng.setRoutes(routes);

    const auto runGain = [&](float m1) {
        mEng.clearAudio();
        mp.set(tl::ParamId::macro1, m1);
        std::vector<float> aL(4096), aR(4096);
        for (int i = 0; i < 4096; ++i)
            aL[static_cast<std::size_t>(i)] = aR[static_cast<std::size_t>(i)] =
                0.05f * static_cast<float>(std::sin(2.0 * std::numbers::pi * 440.0 * i / sr));
        for (int off = 0; off < 4096; off += 256)
            mEng.process(mp, {bpm, qps * off, true}, aL.data() + off, aR.data() + off, 256);
        return rms(aL, 1024, 2816);
    };
    const double baseRms = runGain(0.0f);
    const double boostedRms = runGain(1.0f);
    // ModScale::automatic half-span for inputGain (-12..+12 dB) is 12 dB, so amount 0.5 => +6.0 dB.
    CHECK(20.0 * std::log10(boostedRms / baseRms) == Catch::Approx(6.0).margin(0.15));
}

TEST_CASE("Splice moves the read head at the blended speed only inside each stereo window", "[engine][splice]") {
    using namespace tl;
    using P = ParamId;
    constexpr int samples = 24000;
    constexpr double rate = 48000.0;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[0] = makeSlot("Live", TimeMove::clean);
    slots[3] = makeSlot("Borrow", TimeMove::halfTime, GateMove::open, 12.0f, 8);
    engine.setSlots(slots);
    ModRoutes routes{};
    routes[0] = makeRoute(ModSource::macro1, P::spliceAmount, 1.0f);
    engine.setRoutes(routes);
    auto p = Params::defaults();
    p.set(P::cycleLen, 1.0f);
    p.set(P::platterInertia, 0.0f);
    p.set(P::spliceCenter, 0.5f);
    p.set(P::spliceWidth, 0.5f);
    p.set(P::stereoSlip, 1.0f);
    for (const float amount : {0.0f, 0.5f, 1.0f}) {
        CAPTURE(amount);
        engine.reset();
        p.set(P::macro1, amount);
        std::vector<float> left(2 * samples), right(2 * samples);
        for (std::size_t i = 0; i < left.size(); ++i)
            left[i] = right[i] =
                static_cast<float>(0.3 * std::sin(2.0 * std::numbers::pi * 440.0 * static_cast<double>(i) / rate));
        for (int pos = 0; pos < 2 * samples; pos += 64)
            engine.process(p, {120.0, static_cast<double>(pos) / samples, true}, left.data() + pos, right.data() + pos,
                           std::min(64, 2 * samples - pos));
        const double frequency = 440.0 * (1.0 - 0.5 * amount);
        CHECK(dominantHz(left, samples + 1200, 4096, rate, 180.0, 480.0) == Catch::Approx(440.0).margin(2.0));
        CHECK(dominantHz(right, samples + 1200, 4096, rate, 180.0, 480.0) == Catch::Approx(frequency).margin(2.0));
        CHECK(dominantHz(left, samples + 9200, 4096, rate, 180.0, 480.0) == Catch::Approx(frequency).margin(2.0));
        CHECK(dominantHz(right, samples + 15300, 4096, rate, 180.0, 480.0) == Catch::Approx(440.0).margin(2.0));
        CHECK(engine.telemetry().cycleQuarters == Catch::Approx(1.0));
        CHECK(engine.telemetry().activeSlot == 0);
    }
}

TEST_CASE("Splice can move only the gate, Low first and High last, leaving the middle of the phrase intact",
          "[engine][splice]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[0] = makeSlot("Live", TimeMove::clean);
    slots[3] = makeSlot("Mute", TimeMove::halfTime);
    slots[3].gateCurve.points[0].y = -1.0f;
    engine.setSlots(slots);
    auto p = Params::defaults();
    p.set(P::cycleLen, 2.0f);
    p.set(P::gateDepth, 1.0f);
    p.set(P::multiband, 1.0f);
    p.set(P::lowSplit, 400.0f);
    p.set(P::midGate, 0.0f);
    p.set(P::spliceCenter, 0.5f);
    p.set(P::spliceWidth, 0.2f);
    p.set(P::spliceSpread, 0.8f);
    p.set(P::spliceGate, 1.0f);
    constexpr int samples = 48000;
    std::vector<float> low(samples), high(samples);
    for (std::size_t i = 0; i < low.size(); ++i) {
        const double phase = 2.0 * std::numbers::pi * static_cast<double>(i) / samples;
        low[i] = static_cast<float>(0.3 * std::sin(60.0 * phase));
        high[i] = static_cast<float>(0.3 * std::sin(11000.0 * phase));
    }
    for (int pos = 0; pos < samples; pos += 64)
        engine.process(p, {120.0, 2.0 * pos / samples, true}, low.data() + pos, high.data() + pos, 64);
    CHECK(rms(low, 12800, 3200) < 0.003);
    CHECK(rms(high, 12800, 3200) > 0.2);
    CHECK(rms(low, 22400, 3200) > 0.2);
    CHECK(rms(high, 22400, 3200) > 0.2);
    CHECK(rms(low, 32000, 3200) > 0.2);
    CHECK(rms(high, 32000, 3200) < 0.003);
}

TEST_CASE("Splice automation ramps across uneven block boundaries and reset snaps to the new sound",
          "[engine][splice]") {
    using namespace tl;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[0] = makeSlot("Live", TimeMove::clean);
    slots[3] = makeSlot("Behind", TimeMove::clean);
    slots[3].timeCurve.points[0].y = 0.0f;
    engine.setSlots(slots);
    auto p = Params::defaults();
    p.set(ParamId::spliceWidth, 1.0f);
    std::array<float, 256> left{}, right{};
    engine.process(p, {120.0, 0.0, true}, left.data(), right.data(), 64);
    p.set(ParamId::spliceAmount, 1.0f);
    engine.process(p, {120.0, 0.0, true}, left.data(), right.data(), 1);
    const double start = engine.telemetry().readDelayNorm;
    CHECK(start > 0.0);
    CHECK(start < 0.01);
    engine.process(p, {120.0, 0.0, true}, left.data(), right.data(), 7);
    CHECK(engine.telemetry().readDelayNorm == Catch::Approx(8.0 * start).margin(1e-6));
    engine.process(p, {120.0, 0.0, true}, left.data(), right.data(), 256);
    CHECK(engine.telemetry().readDelayNorm == Catch::Approx(0.5));
    p.set(ParamId::spliceAmount, 0.0f);
    engine.reset();
    engine.process(p, {120.0, 0.0, true}, left.data(), right.data(), 1);
    CHECK(engine.telemetry().readDelayNorm == 0.0f);
}

TEST_CASE("The host tail covers slow playback even before a long slot reaches the audio thread", "[engine][tail]") {
    tl::Engine engine;
    const auto p = tl::Params::defaults();
    const double before = engine.tailSeconds(p, {});
    auto slots = tl::defaultSlotBank();
    slots[0].cycleOverride = 9;
    engine.setSlots(slots);
    CHECK(before >= 8.0);
    CHECK(engine.tailSeconds(p, {}) == before);
}

TEST_CASE("A fast Splice edit keeps the outgoing tape head coasting through consecutive jumps", "[engine][splice]") {
    using namespace tl;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[0] = makeSlot("Live", TimeMove::clean);
    slots[3] = makeSlot("Behind", TimeMove::clean);
    slots[3].timeCurve.points[0].y = 0.0f;
    engine.setSlots(slots);
    auto p = Params::defaults();
    p.set(ParamId::spliceWidth, 1.0f);
    constexpr int edit = 49152;
    std::vector<float> left(edit + 1024), right(left.size());
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = right[i] =
            static_cast<float>(0.3 * std::sin(2.0 * std::numbers::pi * 223.0 * static_cast<double>(i) / 48000.0));
    for (int pos = 0; pos < static_cast<int>(left.size()); pos += 64) {
        if (pos == edit)
            p.set(ParamId::spliceAmount, 1.0f);
        engine.process(p, {120.0, static_cast<double>(pos) / 24000.0, true}, left.data() + pos, right.data() + pos, 64);
    }
    double largest = 0.0;
    for (std::size_t i = edit; i < left.size(); ++i)
        largest = std::max(largest, std::abs(static_cast<double>(left[i] - left[i - 1])));
    CHECK(largest < 0.02);
}

TEST_CASE("Returning from granular playback to Tape cannot replay a stale outgoing head", "[engine][splice]") {
    using namespace tl;
    for (const auto mode : {ReadMode::syncPitch, ReadMode::formant}) {
        CAPTURE(mode);
        Engine engine;
        auto slots = defaultSlotBank();
        slots[0] = makeSlot("Live", TimeMove::clean);
        engine.setSlots(slots);
        auto p = Params::defaults();
        p.set(ParamId::readMode, static_cast<float>(mode));
        std::array<float, 64> left{}, right{};
        float peak = 0.0f;
        // Pull back 2400 samples while silent. Only the last 1600 samples contain input,
        // so no sound from either mode should have reached the output yet.
        for (int b = 0; b < 400; ++b) {
            if (b == 32)
                p.set(ParamId::scrubOffset, -0.05f);
            if (b == 390)
                p.set(ParamId::readMode, static_cast<float>(ReadMode::tape));
            left.fill(b < 375 ? 0.0f : 0.25f);
            right = left;
            engine.process(p, {120.0, b * 64.0 / 24000.0, true}, left.data(), right.data(), 64);
            for (const float sample : left)
                peak = std::max(peak, std::abs(sample));
        }
        CHECK(peak < 1.0e-6f);
    }
}

TEST_CASE("Swing changes the speed of both the playing pad and a borrowed half-time line", "[engine][splice]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[0] = slots[3] = makeSlot("Half", TimeMove::halfTime);
    engine.setSlots(slots);
    auto p = Params::defaults();
    p.set(P::cycleLen, 1.0f);
    p.set(P::cycleSwing, 0.75f);
    p.set(P::spliceWidth, 1.0f);
    for (float amount : {0.0f, 1.0f}) {
        p.set(P::spliceAmount, amount);
        engine.reset();
        float left = 0.3f, right = 0.3f;
        engine.process(p, {120.0, 0.125, true}, &left, &right, 1);
        CHECK(engine.telemetry().platterVelocity == Catch::Approx(2.0 / 3.0).margin(0.001));
        engine.process(p, {120.0, 0.425, true}, &left, &right, 1);
        CHECK(engine.telemetry().platterVelocity == Catch::Approx(0.0).margin(0.001));
    }
}

TEST_CASE("Pad Scan crosses the twelfth pad on one stereo tape and retains the playing clock", "[engine][scan]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[1] = slots[11] = makeSlot("Live", TimeMove::clean);
    slots[0] = makeSlot("Half", TimeMove::halfTime, GateMove::open, 12.0f, 8);
    slots[0].gateCurve.points[0].y = -1.0f;
    engine.setSlots(slots);
    auto p = Params::defaults();
    p.set(P::slot, 1);
    p.set(P::spliceSlot, 10);
    p.set(P::padScan, 1.5f);
    p.set(P::spliceWidth, 1);
    p.set(P::spliceAmount, 1);
    p.set(P::spliceGate, 1);
    p.set(P::gateDepth, 1);
    p.set(P::cycleLen, 1);
    p.set(P::stereoSlip, 1);
    p.set(P::platterInertia, 0);
    std::vector<float> left(12000), right(left.size());
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = right[i] =
            static_cast<float>(0.3 * std::sin(2.0 * std::numbers::pi * 440.0 * static_cast<double>(i) / 48000.0));
    engine.process(p, {120, 0, true}, left.data(), right.data(), 12000);
    CHECK(dominantHz(left, 4000, 7000, 48000, 200, 500) == Catch::Approx(330).margin(2));
    CHECK(engine.telemetry().cycleQuarters == 1);
    CHECK(engine.telemetry().activeSlot == 1);
    CHECK(engine.telemetry().platterVelocity == Catch::Approx(0.75).margin(0.001));
    CHECK(engine.telemetry().readDelayNorm == Catch::Approx(0.125).margin(0.0001));
    CHECK(engine.telemetry().readDelayNormR == Catch::Approx(0.1875).margin(0.0001));
    CHECK(engine.telemetry().gateGain == Catch::Approx(0.5));
}

TEST_CASE("Pad Scan automation crosses the seam in both directions without visiting other pads", "[engine][scan]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    auto slots = defaultSlotBank();
    for (auto& slot : slots) {
        slot = makeSlot("Behind", TimeMove::clean);
        slot.timeCurve.points[0].y = -1.0f;
    }
    slots[2] = slots[3] = slots[4] = makeSlot("Here", TimeMove::clean);
    engine.setSlots(slots);
    auto p = Params::defaults();
    p.set(P::spliceWidth, 1);
    p.set(P::spliceAmount, 1);
    std::array<float, 64> l{}, r{};
    for (const float endpoint : {11.75f, 0.25f, 11.75f, 12.0f, 0.0f}) {
        CAPTURE(endpoint);
        p.set(P::padScan, endpoint);
        for (int i = 0; i < 4; ++i) {
            engine.process(p, {120, 0, true}, l.data(), r.data(), 48);
            const float pos = engine.telemetry().played[static_cast<std::size_t>(P::padScan)];
            CHECK(pos >= 0.0f);
            CHECK(pos <= 12.0f);
            CHECK(engine.telemetry().readDelayNorm == 0.0f);
            if (i == 0 && endpoint == 0.25f) {
                CHECK(pos > 11.75f);
                CHECK(pos < 12.0f);
            }
        }
        CHECK(engine.telemetry().played[static_cast<std::size_t>(P::padScan)] == endpoint);
    }
}

TEST_CASE("Window samples the new pad's swung left phase before the matrix, with both Splice amounts off",
          "[engine][scan]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[7].cycleOverride = 1;
    engine.setSlots(slots);
    ModRoutes routes{};
    routes[0] = makeRoute(ModSource::window, P::padScan, 0.5f);
    routes[1] = makeRoute(ModSource::macro8, P::tilt, 1.0f, {}, ModSource::window);
    routes[2] = makeRoute(ModSource::window, P::spliceCenter, 0.5f);
    engine.setRoutes(routes);
    auto p = Params::defaults();
    p.set(P::launchQuant, 0);
    p.set(P::cycleSwing, 0.75f);
    p.set(P::cyclePhase, 90);
    p.set(P::stereoSlip, 1);
    p.set(P::spliceCenter, 0.375f);
    p.set(P::spliceSpread, 1);
    p.set(P::spliceWidth, 0.0625f);
    p.set(P::macro8, 0.5f);
    std::array<float, 256> l{}, r{};
    constexpr auto source = static_cast<std::size_t>(ModSource::window);
    engine.process(p, {120, 0.1875, true}, l.data(), r.data(), 256);
    CHECK(engine.telemetry().source[source] == 0.0f);
    engine.setStagePad(7, true);
    for (int i = 0; i < 2; ++i) {
        engine.process(p, {120, 0.1875, true}, l.data(), r.data(), 256);
        const auto& t = engine.telemetry();
        CHECK(t.source[source] == 1.0f);
        CHECK(t.route[0] == 0.5f);
        CHECK(t.route[1] == 0.5f);
        CHECK(t.played[static_cast<std::size_t>(P::padScan)] == 6.0f);
        CHECK(t.played[static_cast<std::size_t>(P::tilt)] == 6.0f);
        CHECK(t.played[static_cast<std::size_t>(P::spliceCenter)] == 0.875f);
    }
}

TEST_CASE("A One-Shot shorter than the audio block lasts one cycle at the modulated speed", "[engine][pads]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[1] = makeSlot("Cut", TimeMove::clean, GateMove::open, 0, 0);
    slots[1].gateCurve.points[0].y = -1.0f;
    engine.setSlots(slots);
    ModRoutes routes{};
    routes[0] = makeRoute(ModSource::macro8, P::cycleSpeed, 1.0f);
    engine.setRoutes(routes);
    auto p = Params::defaults();
    p.set(P::playMode, static_cast<float>(PlayMode::oneShot));
    p.set(P::launchQuant, 0);
    p.set(P::macro8, 1);
    p.set(P::gateDepth, 1);
    engine.setStagePad(1, true);
    std::vector<float> left(6144, 0.25f), right(left);
    engine.process(p, {120, 0, true}, left.data(), right.data(), 6144);
    CHECK(engine.telemetry().cycleQuarters == 0.125f);
    CHECK_FALSE(engine.telemetry().slotEngaged);
    CHECK(rms(left, 2000, 1000) < 0.002);
    CHECK(rms(left, 4200, 1000) > 0.24);
}

TEST_CASE("A quantized launch has the same timing across a block boundary and a host loop", "[engine][pads]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[0] = slots[1] = makeSlot("Live", TimeMove::clean);
    slots[1].gateCurve.points[0].y = -1.0f;
    engine.setSlots(slots);
    auto p = Params::defaults();
    p.set(P::launchQuant, 1);
    p.set(P::gateDepth, 1);
    p.set(P::gateSmooth, 0.5f);
    constexpr int before = 512, total = 2048;
    constexpr double ppq = 4.0 - before / 24000.0;
    std::vector<float> left(total, 0.25f), right(left);
    engine.setStagePad(1, true);
    engine.process(p, {120, ppq, true}, left.data(), right.data(), total);
    CHECK(rms(left, 300, 200) > 0.24);
    CHECK(rms(left, 900, 500) < 0.002);
    engine.reset();
    engine.setStagePad(1, true);
    std::vector<float> split(total, 0.25f);
    right = split;
    engine.process(p, {120, ppq, true}, split.data(), right.data(), before);
    CHECK(engine.telemetry().activeSlot == 0);
    engine.process(p, {120, 0, true}, split.data() + before, right.data() + before, total - before);
    CHECK(engine.telemetry().activeSlot == 1);
    CHECK(split == left);
}

TEST_CASE("Pad Scan keeps the reported latency on dry and clean wet paths with Limit off or on", "[engine][scan]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[0] = slots[3] = slots[4] = makeSlot("Live", TimeMove::clean);
    engine.setSlots(slots);
    auto p = Params::defaults();
    p.set(P::spliceWidth, 1);
    p.set(P::spliceAmount, 1);
    p.set(P::padScan, 0.5f);
    for (int quality : {2, 4, 8}) {
        engine.prepare(48000.0, quality);
        for (float limit : {0.0f, 1.0f}) {
            for (float mix : {0.0f, 1.0f}) {
                CAPTURE(quality, limit, mix);
                engine.reset();
                p.set(P::mix, mix);
                p.set(P::limit, limit);
                std::array<float, 2048> left{}, right{};
                left[0] = right[0] = 0.25f;
                engine.process(p, {120, 0, true}, left.data(), right.data(), 2048);
                double sum = 0.0, moment = 0.0;
                for (std::size_t i = 0; i < left.size(); ++i) {
                    sum += left[i];
                    moment += left[i] * static_cast<double>(i);
                }
                REQUIRE(sum == Catch::Approx(0.25).margin(1.0e-5));
                CHECK(std::abs(moment / sum - engine.latencySamples()) < 0.5);
            }
        }
    }
}

TEST_CASE("Free Motion counts samples played once even when MIDI splits a host block", "[engine][pads]") {
    using namespace tl;
    Engine engine;
    auto p = Params::defaults();
    p.set(ParamId::mod1Mode, static_cast<float>(ModMode::freeRun));
    constexpr int count = 256;
    Transport transport{120, 0, true, count / 48000.0};
    std::array<float, count> left{}, right{};
    for (int offset : {0, 64, 128, 192, 256}) {
        transport.ppq = offset / 24000.0;
        engine.process(p, transport, left.data(), right.data(), 64);
    }
    CHECK(engine.telemetry().modClock[0] == Catch::Approx(count / 48000.0).margin(1.0e-7));
}

TEST_CASE("Window opens a 2 percent slice even between 1000-sample host boundaries", "[engine][scan]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[0] = makeSlot("Cut", TimeMove::clean);
    slots[0].gateCurve.points[0].y = -1.0f;
    engine.setSlots(slots);
    auto p = Params::defaults();
    p.set(P::gateDepth, 1);
    p.set(P::gateSmooth, 0.5f);
    p.set(P::cycleLen, 1);
    p.set(P::spliceCenter, 0.0625f);
    p.set(P::spliceWidth, 0.02f);
    p.set(P::macro8, 1);
    for (bool via : {false, true}) {
        CAPTURE(via);
        engine.reset();
        ModRoutes routes{};
        routes[0] = via ? makeRoute(ModSource::macro8, P::mix, -1.0f, {}, ModSource::window)
                        : makeRoute(ModSource::window, P::mix, -1.0f);
        engine.setRoutes(routes);
        std::vector<float> left(3000, 0.25f), right(left);
        for (int i = 0; i < 3000; i += 1000)
            engine.process(p, {120, i / 24000.0, true}, left.data() + i, right.data() + i, 1000);
        const int latency = engine.latencySamples();
        CHECK(rms(left, latency + 1100, 100) < 0.001);
        CHECK(rms(left, latency + 1350, 300) > 0.24);
        CHECK(rms(left, latency + 1800, 100) < 0.001);
    }
}

TEST_CASE("Pad Scan reports the moving tape velocity through inertia and ignores a discontinuous jump",
          "[engine][scan]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[3] = slots[4] = makeSlot("Live", TimeMove::clean);
    slots[4].timeCurve.points[0].y = 0.0f;
    engine.setSlots(slots);
    auto p = Params::defaults();
    p.set(P::spliceWidth, 1);
    p.set(P::spliceAmount, 1);
    std::array<float, 144> left{}, right{};
    for (float inertia : {0.0f, 3.0f}) {
        engine.reset();
        p.set(P::cycleLen, 1);
        p.set(P::padScan, 0);
        p.set(P::platterInertia, inertia);
        engine.process(p, {120, 0, true}, left.data(), right.data(), 144);
        p.set(P::padScan, 0.006f);
        engine.process(p, {120, 0.006, true}, left.data(), right.data(), 144);
        const double decay = inertia == 0.0f ? 0.0 : std::exp(-1.0);
        CHECK(engine.telemetry().platterVelocity == Catch::Approx(0.5 + 0.5 * decay).margin(0.001));
        engine.process(p, {120, 0.012, true}, left.data(), right.data(), 144);
        CHECK(engine.telemetry().platterVelocity == Catch::Approx(1.0 - 0.5 * decay * (1 - decay)).margin(0.001));
        p.set(P::cycleLen, 4);
        p.set(P::padScan, 1);
        engine.process(p, {120, 0.018, true}, left.data(), right.data(), 144);
        CHECK(engine.telemetry().platterVelocity == 1.0f);
    }
}

TEST_CASE("Motion sends feed next tick's lane depth via Window and reset on recall", "[engine][scan]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    ModRoutes routes{};
    routes[0] = makeRoute(ModSource::mod1, P::mod2Depth, 1.0f, {}, ModSource::window);
    routes[1] = makeRoute(ModSource::mod2, P::padScan, 0.25f);
    engine.setRoutes(routes);
    auto p = Params::defaults();
    p.set(P::motion, 1);
    p.set(P::mod1Phase, 90);
    p.set(P::mod1Depth, 1);
    p.set(P::mod2On, 1);
    p.set(P::mod2Phase, 90);
    p.set(P::mod2Depth, 0);
    p.set(P::spliceWidth, 1);
    float left = 0, right = 0;
    for (int pass = 0; pass < 2; ++pass) {
        engine.clearAudio();
        engine.process(p, {120, 0, true}, &left, &right, 1);
        const auto& t = engine.telemetry();
        CHECK(t.modValue[0] == 1.0f);
        CHECK(t.route[0] == 0.0f);
        CHECK(t.played[static_cast<std::size_t>(P::mod2Depth)] == 0.0f);
        CHECK(t.modValue[1] == 0.0f);
        engine.process(p, {120, 0, true}, &left, &right, 1);
        CHECK(t.route[0] == 1.0f);
        CHECK(t.modValue[1] == 1.0f);
        CHECK(t.played[static_cast<std::size_t>(P::padScan)] > 0.0f);
    }
}

TEST_CASE("A queued One-Shot waits silently after the previous short hit finishes", "[engine][pads]") {
    using namespace tl;
    using P = ParamId;
    Engine engine;
    auto slots = defaultSlotBank();
    slots[0] = slots[1] = makeSlot("Live", TimeMove::clean, GateMove::open, 0, 0);
    engine.setSlots(slots);
    auto p = Params::defaults();
    p.set(P::playMode, static_cast<float>(PlayMode::oneShot));
    p.set(P::cycleSpeed, 4);
    p.set(P::launchQuant, 3);
    std::array<float, 4096> left{}, right{};
    for (bool trigger : {false, true}) {
        CAPTURE(trigger);
        engine.reset();
        p.set(P::slot, 0);
        engine.setStagePad(0, true);
        engine.setStagePad(0, false);
        engine.process(p, {120, 0, true}, left.data(), right.data(), 128);
        CHECK(engine.telemetry().slotEngaged);
        if (trigger)
            engine.setStagePad(1, true);
        else
            p.set(P::slot, 1);
        engine.process(p, {120, 128.0 / 24000.0, true}, left.data(), right.data(), 4096);
        CHECK_FALSE(engine.telemetry().slotEngaged);
        CHECK(engine.telemetry().queuedSlot == 1);
        for (int pos = 4224; pos < 24100; pos += 4096)
            engine.process(p, {120, pos / 24000.0, true}, left.data(), right.data(), std::min(4096, 24100 - pos));
        CHECK(engine.telemetry().slotEngaged == trigger);
        CHECK(engine.telemetry().activeSlot == 1);
    }
}

TEST_CASE("Returning to the playing pad cancels a queued switch before the next grid line", "[engine][pads]") {
    using namespace tl;
    for (const auto mode : {PlayMode::always, PlayMode::hold}) {
        CAPTURE(mode);
        Engine engine;
        auto p = Params::defaults();
        p.set(ParamId::playMode, static_cast<float>(mode));
        p.set(ParamId::launchQuant, 1);
        p.set(ParamId::releaseQuant, 1);
        std::array<float, 8192> left{}, right{};
        engine.setStagePad(0, true);
        engine.process(p, {120, 0, true}, left.data(), right.data(), 128);
        engine.setStagePad(1, true);
        engine.process(p, {120, 128.0 / 24000.0, true}, left.data(), right.data(), 128);
        CHECK(engine.telemetry().queuedSlot == 1);
        engine.setStagePad(0, true);
        engine.process(p, {120, 256.0 / 24000.0, true}, left.data(), right.data(), 8192);
        CHECK(engine.telemetry().activeSlot == 0);
        CHECK(engine.telemetry().slotEngaged);
        if (mode == PlayMode::hold) {
            engine.setStagePad(0, false);
            engine.process(p, {120, 8448.0 / 24000.0, true}, left.data(), right.data(), 4096);
            CHECK_FALSE(engine.telemetry().slotEngaged);
            CHECK(engine.telemetry().queuedSlot == -1);
        }
    }
}
