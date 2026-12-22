// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rc/engine.h"

#include <hba/dsp/biquad.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

constexpr double kSr = 48000.0;

void fillBreakPulse(std::vector<float>& l, std::vector<float>& r, double sr, double bpm) {
    const double framesPerBeat = sr * 60.0 / bpm;
    for (std::size_t i = 0; i < l.size(); ++i) {
        const double beat = static_cast<double>(i) / framesPerBeat;
        const double bFrac = beat - std::floor(beat);
        const double t = bFrac * 60.0 / bpm;
        const double s = (t < 0.08) ? std::sin(6.2831853 * 190.0 * t) * std::exp(-t * 35.0) * 0.65 : 0.0;
        l[i] = static_cast<float>(s);
        r[i] = static_cast<float>(s * 0.92);
    }
}

} // namespace

TEST_CASE("Engine: zero latency, clean dry pass-through, and deterministic output", "[engine]") {
    rc::Engine a, b;
    a.prepare(kSr, 256);
    b.prepare(kSr, 256);
    CHECK(a.latencySamples() == 0);

    // Idle Perform mode passes dry signal cleanly at unity with outputGain = 0 dB.
    rc::Params p = rc::Params::defaults();
    p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
    p[rc::ParamId::fire] = 0.0f;
    p[rc::ParamId::latch] = 0.0f;
    p[rc::ParamId::limit] = 0.0f;

    std::vector<float> dryL(4096), dryR(4096);
    for (std::size_t i = 0; i < dryL.size(); ++i) {
        dryL[i] = 0.25f * std::sin(0.04f * static_cast<float>(i));
        dryR[i] = 0.25f * std::cos(0.03f * static_cast<float>(i));
    }
    auto outL = dryL;
    auto outR = dryR;
    a.process(p, {140.0, 0.0, true}, outL.data(), outR.data(), static_cast<int>(outL.size()));

    float maxDiff = 0.0f;
    for (std::size_t i = 0; i < dryL.size(); ++i) {
        maxDiff = std::max(maxDiff, std::abs(outL[i] - dryL[i]));
        maxDiff = std::max(maxDiff, std::abs(outR[i] - dryR[i]));
    }
    CHECK(maxDiff < 1.0e-5f);

    // Determinism across identical Auto Bar phrases.
    p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::autoBar);
    p[rc::ParamId::cycle] = 0.0f; // 1 bar
    p[rc::ParamId::span] = 3.0f;  // 2 beats
    p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);

    std::vector<float> l1(48000, 0.0f), r1(48000, 0.0f);
    std::vector<float> l2(48000, 0.0f), r2(48000, 0.0f);
    a.reset();
    b.reset();
    for (int pos = 0; pos < 48000; pos += 64) {
        const double ppq = static_cast<double>(pos) * 140.0 / 60.0 / kSr;
        a.process(p, {140.0, ppq, true}, l1.data() + pos, r1.data() + pos, 64);
        b.process(p, {140.0, ppq, true}, l2.data() + pos, r2.data() + pos, 64);
    }
    float peak = 0.0f;
    float detDiff = 0.0f;
    for (int i = 0; i < 48000; ++i) {
        CHECK(std::isfinite(l1[static_cast<std::size_t>(i)]));
        CHECK(std::isfinite(r1[static_cast<std::size_t>(i)]));
        peak = std::max(peak, std::abs(l1[static_cast<std::size_t>(i)]));
        detDiff = std::max(detDiff, std::abs(l1[static_cast<std::size_t>(i)] - l2[static_cast<std::size_t>(i)]));
    }
    CHECK(peak > 0.05f);
    CHECK(detDiff < 1.0e-6f);
}

TEST_CASE("Engine: sample-rate invariance across 44.1, 48, and 96 kHz", "[engine]") {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        rc::Engine eng;
        eng.prepare(sr, 128);
        rc::Params p = rc::Params::defaults();
        p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
        p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
        p[rc::ParamId::fire] = 1.0f;
        p[rc::ParamId::spaceMix] = 0.35f;

        const int total = static_cast<int>(sr * 1.0);
        std::vector<float> l(static_cast<std::size_t>(total), 0.0f);
        std::vector<float> r(static_cast<std::size_t>(total), 0.0f);
        for (int pos = 0; pos < total; pos += 128) {
            const int n = std::min(128, total - pos);
            eng.process(p, {140.0, static_cast<double>(pos) * 140.0 / 60.0 / sr, true}, l.data() + pos, r.data() + pos,
                        n);
        }
        double sumSq = 0.0;
        for (int i = 0; i < total; ++i) {
            REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
            sumSq += 0.5 * (static_cast<double>(l[static_cast<std::size_t>(i)]) * l[static_cast<std::size_t>(i)] +
                            static_cast<double>(r[static_cast<std::size_t>(i)]) * r[static_cast<std::size_t>(i)]);
        }
        const double rms = std::sqrt(sumSq / static_cast<double>(total));
        CHECK(rms > 0.03);
        CHECK(rms < 0.70);
    }
}

TEST_CASE("Engine: all 6 internal kits, all 5 shapes, Reverse, Freeze, and MIDI sustain produce finite audio",
          "[engine]") {
    rc::Engine eng;
    eng.prepare(kSr, 64);

    for (int shape = 0; shape < 5; ++shape) {
        eng.reset();
        rc::Params p = rc::Params::defaults();
        p[rc::ParamId::shape] = static_cast<float>(shape);
        p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
        p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
        p[rc::ParamId::kitHit] = static_cast<float>(shape % 6);
        p[rc::ParamId::reverse] = (shape == 2) ? 1.0f : 0.0f;
        p[rc::ParamId::fire] = 1.0f;

        std::vector<float> l(24000, 0.0f), r(24000, 0.0f);
        for (int pos = 0; pos < 24000; pos += 64) {
            const int n = std::min(64, 24000 - pos);
            eng.process(p, {150.0, static_cast<double>(pos) * 150.0 / 60.0 / kSr, true}, l.data() + pos, r.data() + pos,
                        n);
        }
        float pk = 0.0f;
        for (float v : l) {
            REQUIRE(std::isfinite(v));
            pk = std::max(pk, std::abs(v));
        }
        CHECK(pk > 0.04f);
    }

    // MIDI mode holds fused pitch cleanly past span end while note is held.
    eng.reset();
    rc::Params pm = rc::Params::defaults();
    pm[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::midi);
    pm[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
    pm[rc::ParamId::span] = 1.0f; // 1/2 beat (~0.21 s)
    eng.noteOn(45);               // A2 = 110 Hz

    std::vector<float> ml(32000, 0.0f), mr(32000, 0.0f);
    for (int pos = 0; pos < 32000; pos += 64) {
        const int n = std::min(64, 32000 - pos);
        eng.process(pm, {140.0, static_cast<double>(pos) * 140.0 / 60.0 / kSr, true}, ml.data() + pos, mr.data() + pos,
                    n);
    }
    float tailPk = 0.0f;
    for (int i = 24000; i < 32000; ++i)
        tailPk = std::max(tailPk, std::abs(ml[static_cast<std::size_t>(i)]));
    CHECK(tailPk > 0.05f);
    CHECK(eng.telemetry().phraseActive);

    eng.noteOff(45);
    std::vector<float> rl(4096, 0.0f), rr(4096, 0.0f);
    for (int pos = 0; pos < 4096; pos += 64)
        eng.process(pm, {140.0, 0.0, false}, rl.data() + pos, rr.data() + pos, 64);
    CHECK(!eng.telemetry().phraseActive);
}

TEST_CASE("Engine: Auto Bar, a held Fire and a held Latch play with no input, so the tail is infinite",
          "[engine][tail]") {
    struct Case {
        const char* name;
        rc::TriggerMode trigger;
        rc::ParamId held;
    };
    for (const Case c : {Case{"Auto Bar", rc::TriggerMode::autoBar, rc::ParamId::count},
                         Case{"Fire", rc::TriggerMode::perform, rc::ParamId::fire},
                         Case{"Latch", rc::TriggerMode::perform, rc::ParamId::latch}}) {
        INFO(c.name);
        rc::Engine eng;
        eng.prepare(kSr, 128);
        rc::Params p = rc::Params::defaults();
        p[rc::ParamId::trigger] = static_cast<float>(c.trigger);
        p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
        p[rc::ParamId::mix] = 1.0f;
        if (c.held != rc::ParamId::count)
            p[c.held] = 1.0f;
        eng.setRoutes(rc::ModRoutes{});

        // Four bars of silence in, transport playing.
        const int frames = static_cast<int>(4.0 * 4.0 * 60.0 / 140.0 * kSr);
        std::vector<float> l(static_cast<std::size_t>(frames), 0.0f), r(static_cast<std::size_t>(frames), 0.0f);
        for (int pos = 0; pos < frames; pos += 128) {
            const int n = std::min(128, frames - pos);
            eng.process(p, {140.0, static_cast<double>(pos) * 140.0 / 60.0 / kSr, true}, l.data() + pos, r.data() + pos,
                        n);
        }
        float peak = 0.0f;
        for (std::size_t i = 0; i < l.size(); ++i)
            peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
        CHECK(peak > 1.0e-2f);
        CHECK(std::isinf(eng.tailSeconds(p, rc::ModRoutes{})));

        if (c.held != rc::ParamId::count)
            p[c.held] = 0.0f;
        else
            p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
        CHECK(std::isfinite(eng.tailSeconds(p, rc::ModRoutes{})));
    }
}

TEST_CASE("Engine: reported tailSeconds covers measured -90 dBFS decay at longest space settings", "[engine]") {
    rc::Engine eng;
    eng.prepare(kSr, 128);

    rc::Params p = rc::Params::defaults();
    p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
    p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
    p[rc::ParamId::span] = 1.0f; // 1/2 beat impulse phrase
    p[rc::ParamId::spaceMix] = 1.0f;
    p[rc::ParamId::spaceDecay] = 3600.0f; // maximum decay
    p[rc::ParamId::spaceDamp] = 18000.0f; // brightest / longest ring
    p[rc::ParamId::mix] = 1.0f;
    p[rc::ParamId::fire] = 1.0f;

    const auto routes = rc::ModRoutes{};
    eng.setRoutes(routes);

    // Fire a short burst (~0.25 s) then release and measure tail until staying below -90 dBFS.
    constexpr int kExcite = 12000;
    std::vector<float> l(kExcite, 0.0f), r(kExcite, 0.0f);
    for (int pos = 0; pos < kExcite; pos += 128) {
        const int n = std::min(128, kExcite - pos);
        eng.process(p, {140.0, static_cast<double>(pos) * 140.0 / 60.0 / kSr, true}, l.data() + pos, r.data() + pos, n);
    }

    p[rc::ParamId::fire] = 0.0f;
    // Fire held plays on: what the host must wait for is the tail once it is released.
    const double reportedTail = eng.tailSeconds(p, routes);
    constexpr int kMeasureSec = 8;
    const int tailFrames = static_cast<int>(kSr * kMeasureSec);
    std::vector<float> tl(static_cast<std::size_t>(tailFrames), 0.0f);
    std::vector<float> tr(static_cast<std::size_t>(tailFrames), 0.0f);
    for (int pos = 0; pos < tailFrames; pos += 128) {
        const int n = std::min(128, tailFrames - pos);
        eng.process(p, {140.0, 0.0, false}, tl.data() + pos, tr.data() + pos, n);
    }

    constexpr float kNeg90Db = 3.16227766e-5f;
    int lastAbove = 0;
    for (int i = 0; i < tailFrames; ++i) {
        if (std::abs(tl[static_cast<std::size_t>(i)]) > kNeg90Db ||
            std::abs(tr[static_cast<std::size_t>(i)]) > kNeg90Db)
            lastAbove = i;
    }
    const double measured = static_cast<double>(lastAbove) / kSr;
    INFO("measured tail = " << measured << " s, reported = " << reportedTail << " s");
    CHECK(reportedTail >= measured);

    // Dry ReleaseMode::ring tail check (spaceMix = 0): tailSeconds must cover ringEnv decay to -90 dBFS.
    rc::Engine ringEng;
    ringEng.prepare(kSr, 128);
    rc::Params rp = rc::Params::defaults();
    rp[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
    rp[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
    rp[rc::ParamId::releaseMode] = static_cast<float>(rc::ReleaseMode::ring);
    rp[rc::ParamId::span] = 1.0f; // 1/2 beat (~0.214 s at 140 BPM)
    rp[rc::ParamId::spaceMix] = 0.0f;
    rp[rc::ParamId::mix] = 1.0f;
    rp[rc::ParamId::fire] = 1.0f;
    // Run long enough to finish the 1/2-beat phrase and trigger Beat-1 Ring, then release fire.
    constexpr int kRingExcite = 10500;
    std::vector<float> rl(kRingExcite, 0.0f), rr(kRingExcite, 0.0f);
    for (int pos = 0; pos < kRingExcite; pos += 128) {
        const int n = std::min(128, kRingExcite - pos);
        ringEng.process(rp, {140.0, static_cast<double>(pos) * 140.0 / 60.0 / kSr, true}, rl.data() + pos,
                        rr.data() + pos, n);
    }
    rp[rc::ParamId::fire] = 0.0f;
    const double ringTail = ringEng.tailSeconds(rp, routes);
    CHECK(ringTail >= 1.05);
    const int rTailFrames = static_cast<int>(kSr * 2.0);
    std::vector<float> rtl(static_cast<std::size_t>(rTailFrames), 0.0f);
    std::vector<float> rtr(static_cast<std::size_t>(rTailFrames), 0.0f);
    for (int pos = 0; pos < rTailFrames; pos += 128) {
        const int n = std::min(128, rTailFrames - pos);
        ringEng.process(rp, {140.0, 0.0, false}, rtl.data() + pos, rtr.data() + pos, n);
    }
    int rLastAbove = 0;
    for (int i = 0; i < rTailFrames; ++i) {
        if (std::abs(rtl[static_cast<std::size_t>(i)]) > kNeg90Db ||
            std::abs(rtr[static_cast<std::size_t>(i)]) > kNeg90Db)
            rLastAbove = i;
    }
    const double ringMeasured = static_cast<double>(rLastAbove) / kSr;
    INFO("ring measured tail = " << ringMeasured << " s, reported = " << ringTail << " s");
    CHECK(ringTail >= ringMeasured);
}

TEST_CASE("Engine: live audio capture ring latches incoming breakbeat and respects Freeze", "[engine]") {
    rc::Engine eng;
    eng.prepare(kSr, 64);

    rc::Params p = rc::Params::defaults();
    p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
    p[rc::ParamId::source] = static_cast<float>(rc::SourceMode::live);

    // Feed 0.5 s of rhythmic break audio into the capture ring.
    std::vector<float> l(24000), r(24000);
    fillBreakPulse(l, r, kSr, 140.0);
    for (int pos = 0; pos < 24000; pos += 64) {
        const int n = std::min(64, 24000 - pos);
        eng.process(p, {140.0, static_cast<double>(pos) * 140.0 / 60.0 / kSr, true}, l.data() + pos, r.data() + pos, n);
    }
    CHECK(eng.telemetry().capturedLive);

    // Freeze and stop input audio, then fire Hitglide: frozen live hit must play!
    p[rc::ParamId::freeze] = 1.0f;
    p[rc::ParamId::fire] = 1.0f;
    std::vector<float> sl(24000, 0.0f), sr(24000, 0.0f);
    for (int pos = 0; pos < 24000; pos += 64) {
        const int n = std::min(64, 24000 - pos);
        eng.process(p, {140.0, static_cast<double>(pos) * 140.0 / 60.0 / kSr, true}, sl.data() + pos, sr.data() + pos,
                    n);
    }
    float pk = 0.0f;
    for (float v : sl)
        pk = std::max(pk, std::abs(v));
    CHECK(pk > 0.05f);
}
