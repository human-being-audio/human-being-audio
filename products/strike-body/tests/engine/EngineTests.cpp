// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sb/engine.h"
#include "sb/export.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

using Catch::Approx;

namespace {
std::vector<float> renderHit(const sb::Params& p, sb::Articulation art = sb::Articulation::main, double sr = 48000.0,
                             int totalFrames = 24000) {
    constexpr int kBlock = 128;
    sb::Engine eng;
    eng.prepare(sr, kBlock, 4);
    eng.process(p, nullptr, nullptr, 0);
    eng.trigger(art, 1.0f, 1.0f);

    std::vector<float> out(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::vector<float> l(kBlock), r(kBlock);
    int pos = 0;
    while (pos < totalFrames) {
        const int n = std::min(kBlock, totalFrames - pos);
        eng.process(p, l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) {
            out[static_cast<std::size_t>(pos + i) * 2u] = l[static_cast<std::size_t>(i)];
            out[static_cast<std::size_t>(pos + i) * 2u + 1u] = r[static_cast<std::size_t>(i)];
        }
        pos += n;
    }
    return out;
}
} // namespace

TEST_CASE("Strike Body engine is bit-exact deterministic when humanize is 0", "[engine]") {
    sb::Params p = sb::Params::defaults();
    p.set(sb::ParamId::humanize, 0.0f);
    const auto a = renderHit(p);
    const auto b = renderHit(p);
    REQUIRE(a.size() == b.size());
    float peak = 0.0f;
    for (std::size_t i = 0; i < a.size(); ++i) {
        REQUIRE(std::isfinite(a[i]));
        REQUIRE(a[i] == b[i]);
        peak = std::max(peak, std::abs(a[i]));
    }
    REQUIRE(peak > 0.15f);
}

TEST_CASE("Strike Body has near-zero DC offset across all 6 modal models and 6 mallet types", "[engine]") {
    for (int m = 0; m < 6; ++m) {
        sb::Params p = sb::Params::defaults();
        p.set(sb::ParamId::shellModel, static_cast<float>(m));
        p.set(sb::ParamId::malletType, static_cast<float>(m));
        p.set(sb::ParamId::bodyWave, static_cast<float>(m % 4));
        p.set(sb::ParamId::bodyDecay, 830.0f);
        p.set(sb::ParamId::shellDecay, 970.0f);
        p.set(sb::ParamId::wireDecay, 830.0f);
        p.set(sb::ParamId::drive, 0.55f);
        p.set(sb::ParamId::roomAmt, 0.28f);
        // Measure over the hit itself (first 200 ms), not the silence after it: |mean| relative to RMS.
        constexpr int kHit = 9600;
        const auto audio = renderHit(p, sb::Articulation::main, 48000.0, kHit);
        for (std::size_t ch = 0; ch < 2; ++ch) {
            double sum = 0.0, sumSq = 0.0;
            for (std::size_t i = 0; i < static_cast<std::size_t>(kHit); ++i) {
                const double x = static_cast<double>(audio[i * 2u + ch]);
                sum += x;
                sumSq += x * x;
            }
            const double mean = sum / kHit;
            const double rms = std::sqrt(sumSq / kHit);
            INFO("model/mallet " << m << " ch " << ch << ": |mean| / RMS = " << std::abs(mean) / rms
                                 << ", RMS = " << rms);
            REQUIRE(rms > 0.02);
            CHECK(std::abs(mean) / rms < 0.02);
        }
    }
}

TEST_CASE("Auto Phase-Align solver stays grid-locked (>= 0 ms) and increases constructive lock %", "[engine]") {
    sb::Params p = sb::Params::defaults();
    p.set(sb::ParamId::bodyHz, 185.0f);
    p.set(sb::ParamId::bodyPhase, 270.0f);
    p.set(sb::ParamId::shellOffsetMs, 2.2f);
    p.set(sb::ParamId::shellInvert, 1.0f);

    const auto res = sb::solveAutoAlign(p, sb::defaultRoutes(), sb::defaultModCurves(), 0.0f);
    REQUIRE(std::isfinite(res.afterLockPct));
    REQUIRE(res.shellOffsetMs >= 0.0f);
    REQUIRE(res.wireOffsetMs >= 0.0f);
    REQUIRE(res.afterLockPct > res.beforeLockPct);
    REQUIRE(res.afterLockPct > 60.0f);
}

namespace {
sb::Params aligned(sb::Params p, const sb::AlignResult& res) {
    p.set(sb::ParamId::bodyPhase, res.bodyPhaseDeg);
    p.set(sb::ParamId::shellOffsetMs, res.shellOffsetMs);
    p.set(sb::ParamId::shellInvert, res.shellInvert ? 1.0f : 0.0f);
    p.set(sb::ParamId::wireOffsetMs, res.wireOffsetMs);
    p.set(sb::ParamId::wireInvert, res.wireInvert ? 1.0f : 0.0f);
    return p;
}

float lockOf(const sb::Params& p, const sb::ModRoutes& routes, float wheel, double sr) {
    auto eng = std::make_unique<sb::Engine>();
    eng->prepare(sr, 64, 2);
    eng->setRoutes(routes);
    eng->setModWheel(wheel);
    eng->process(p, nullptr, nullptr, 0);
    eng->trigger(sb::Articulation::main, 1.0f, 1.0f);
    std::array<float, 64> l{}, r{};
    for (int done = 0; done < static_cast<int>(0.02 * sr); done += 64)
        eng->process(p, l.data(), r.data(), 64);
    return eng->telemetry().phaseLockPct;
}
} // namespace

TEST_CASE("Auto Phase-Align lines up what the routes play, from what they add to the alignment itself", "[engine]") {
    const double sr = GENERATE(44100.0, 96000.0);
    auto p = sb::Params::defaults();
    p.set(sb::ParamId::humanize, 0.0f);
    p.set(sb::ParamId::macro1, 1.0f);
    auto routes = sb::defaultRoutes();
    routes[1] = {sb::ModSource::macro1, sb::destOf(sb::ParamId::shellTune), 0.5f};
    routes[2] = {sb::ModSource::macro1, sb::destOf(sb::ParamId::bodyPhase), 0.35f};
    routes[3] = {sb::ModSource::macro1, sb::destOf(sb::ParamId::shellOffsetMs), -0.2f};
    routes[4] = {sb::ModSource::wheel, sb::destOf(sb::ParamId::wireOffsetMs), 0.1f};
    const auto res = sb::solveAutoAlign(p, routes, sb::defaultModCurves(), 1.0f, sr);
    const float before = lockOf(p, routes, 1.0f, sr), after = lockOf(aligned(p, res), routes, 1.0f, sr);
    INFO("Lock " << before << " -> " << after << ", shell " << res.shellOffsetMs << " ms, wire " << res.wireOffsetMs);
    CHECK(res.beforeLockPct == Approx(before).margin(0.01));
    CHECK(res.afterLockPct == Approx(after).margin(0.01));
    CHECK(after > before + 3.0f);
    // Both layers play at or behind the body.
    const auto played = sb::modulated(aligned(p, res), routes, [&] {
        auto s = sb::restingSources(p);
        s[static_cast<std::size_t>(sb::ModSource::wheel)] = 1.0;
        return s;
    }());
    CHECK(played.real(sb::ParamId::shellOffsetMs) >= -0.001f);
    CHECK(played.real(sb::ParamId::wireOffsetMs) >= -0.001f);
}

TEST_CASE("Auto Phase-Align leaves a muted layer's alignment alone, and a hit with nothing to line up", "[engine]") {
    auto p = sb::Params::defaults();
    p.set(sb::ParamId::shellOffsetMs, -1.5f);
    p.set(sb::ParamId::shellInvert, 1.0f);
    p.set(sb::ParamId::shellMute, 1.0f);
    const auto noShell = sb::solveAutoAlign(p, sb::defaultRoutes(), sb::defaultModCurves(), 0.0f);
    CHECK(noShell.shellOffsetMs == -1.5f);
    CHECK(noShell.shellInvert);
    p.set(sb::ParamId::wireMute, 1.0f);
    p.set(sb::ParamId::bodyPhase, 100.0f);
    CHECK(sb::solveAutoAlign(p, sb::defaultRoutes(), sb::defaultModCurves(), 0.0f).bodyPhaseDeg == 100.0f);
    // Solo is how the player listens, not the sound: the layers line up under it.
    p.set(sb::ParamId::shellMute, 0.0f);
    p.set(sb::ParamId::wireMute, 0.0f);
    const auto open = sb::solveAutoAlign(p, sb::defaultRoutes(), sb::defaultModCurves(), 0.0f);
    p.set(sb::ParamId::layerSolo, static_cast<float>(sb::LayerSolo::shell));
    const auto soloed = sb::solveAutoAlign(p, sb::defaultRoutes(), sb::defaultModCurves(), 0.0f);
    CHECK(soloed.afterLockPct == open.afterLockPct);
    CHECK(soloed.shellOffsetMs == open.shellOffsetMs);
}

TEST_CASE("16-stage series Disperser preserves total energy (no parallel comb-filter cancellation)", "[engine]") {
    sb::Params dry = sb::Params::defaults();
    dry.set(sb::ParamId::disperserAmt, 0.0f);
    dry.set(sb::ParamId::drive, 0.0f);
    dry.set(sb::ParamId::limiter, 0.0f);
    dry.set(sb::ParamId::roomAmt, 0.0f);
    dry.set(sb::ParamId::scoopAmt, 0.0f);
    dry.set(sb::ParamId::outputDb, -6.0f);

    sb::Params wet = dry;
    wet.set(sb::ParamId::disperserAmt, 0.65f);
    wet.set(sb::ParamId::disperserHz, 260.0f);

    const auto a = renderHit(dry, sb::Articulation::main, 48000.0, 24000);
    const auto b = renderHit(wet, sb::Articulation::main, 48000.0, 24000);
    double eA = 0.0, eB = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        eA += static_cast<double>(a[i]) * a[i];
        eB += static_cast<double>(b[i]) * b[i];
    }
    const double ratioDb = 10.0 * std::log10(eB / std::max(1e-12, eA));
    // Allpass Parseval energy preservation.
    REQUIRE(std::abs(ratioDb) < 0.5);
}

TEST_CASE("Kit Map triggers exact C2=MAIN, C#2=GHOST, D2=RIM, D#2=ROLL (C4 = MIDI 60)", "[engine]") {
    sb::Engine eng;
    eng.prepare(48000.0, 128, 2);
    sb::Params p = sb::Params::defaults();
    p.set(sb::ParamId::keyTrack, 0.0f);
    std::array<float, 128> l{}, r{};

    eng.noteOn(36, 0.95f, p);
    eng.process(p, l.data(), r.data(), 128);
    REQUIRE(eng.telemetry().lastArticulation == static_cast<int>(sb::Articulation::main));

    eng.noteOn(37, 0.95f, p);
    eng.process(p, l.data(), r.data(), 128);
    REQUIRE(eng.telemetry().lastArticulation == static_cast<int>(sb::Articulation::ghost));

    eng.noteOn(38, 0.95f, p);
    eng.process(p, l.data(), r.data(), 128);
    REQUIRE(eng.telemetry().lastArticulation == static_cast<int>(sb::Articulation::rim));

    eng.noteOn(39, 0.95f, p);
    eng.process(p, l.data(), r.data(), 128);
    REQUIRE(eng.telemetry().lastArticulation == static_cast<int>(sb::Articulation::roll));
}

TEST_CASE("All 4 articulations and sample rates produce finite bounded audio and scope telemetry", "[engine]") {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        sb::Engine eng;
        eng.prepare(sr, 256, 4);
        sb::Params p = sb::Params::defaults();
        p.set(sb::ParamId::disperserAmt, 0.65f);
        p.set(sb::ParamId::drive, 0.6f);
        p.set(sb::ParamId::driveModel, 2.0f);
        p.set(sb::ParamId::roomAmt, 0.24f);
        p.set(sb::ParamId::punch, 0.35f);
        p.set(sb::ParamId::smack, 0.4f);

        std::vector<float> l(256), r(256);
        for (int a = 0; a < 4; ++a) {
            eng.process(p, l.data(), r.data(), 256);
            eng.trigger(static_cast<sb::Articulation>(a), 0.9f, 1.0f);
            float peak = 0.0f;
            for (int blk = 0; blk < 24; ++blk) {
                eng.process(p, l.data(), r.data(), 256);
                for (int i = 0; i < 256; ++i) {
                    REQUIRE(std::isfinite(l[static_cast<std::size_t>(i)]));
                    REQUIRE(std::isfinite(r[static_cast<std::size_t>(i)]));
                    peak = std::max(peak, std::max(std::abs(l[static_cast<std::size_t>(i)]),
                                                   std::abs(r[static_cast<std::size_t>(i)])));
                }
            }
            REQUIRE(peak > 0.05f);
            REQUIRE(peak <= 1.5f);
        }
        REQUIRE(eng.telemetry().triggerCount == 4u);
        REQUIRE(eng.telemetry().phaseLockPct >= 0.0f);
        REQUIRE(eng.telemetry().phaseLockPct <= 100.0f);
    }
}

TEST_CASE("Tail length covers the hit's ring-down, up to the longest Shell Decay", "[engine]") {
    // After the reported tail the hit is at least 60 dB below its peak, also when full Drive lifts a long tail.
    const auto checkRingDown = [](const sb::Params& p) {
        const double tail = sb::Engine::tailSeconds(p);
        const auto tailFrame = static_cast<int>(std::ceil(tail * 48000.0));
        const auto out = renderHit(p, sb::Articulation::main, 48000.0, tailFrame + 4800);
        float peak = 0.0f;
        float afterTail = 0.0f;
        for (std::size_t i = 0; i < out.size(); ++i) {
            const float a = std::abs(out[i]);
            peak = std::max(peak, a);
            if (i >= static_cast<std::size_t>(tailFrame) * 2u)
                afterTail = std::max(afterTail, a);
        }
        INFO("tail " << tail << " s, peak " << peak << ", after the tail " << afterTail);
        CHECK(afterTail < peak * 1.0e-3f);
    };
    sb::Params p = sb::Params::defaults();
    checkRingDown(p);
    sb::Params driven = p;
    driven.set(sb::ParamId::bodyDecay, 8000.0f);
    driven.set(sb::ParamId::drive, 1.0f);
    checkRingDown(driven);

    // Longest Shell Decay (10 s to -60 dB), Tight fully loose (x2.45) and full Metal (x1.35).
    p.set(sb::ParamId::shellDecay, 10000.0f);
    p.set(sb::ParamId::tight, -1.0f);
    p.set(sb::ParamId::metal, 1.0f);
    CHECK(sb::Engine::tailSeconds(p) > 10.0 * 2.45 * 1.35);
}

TEST_CASE("One-shot WAV bounce strips leading latency so transient starts grid-locked at sample 0", "[engine]") {
    sb::OneShotRequest req;
    req.params = sb::Params::defaults();
    const auto wav = sb::renderOneShot(req);
    REQUIRE(wav.size() > 8000u);
    float peak = 0.0f;
    for (float s : wav) {
        REQUIRE(std::isfinite(s));
        peak = std::max(peak, std::abs(s));
    }
    REQUIRE(peak == Catch::Approx(0.944f).margin(0.03f));

    // Verify transient energy begins within the first 1.5 ms (72 frames at 48 kHz), NOT 4-6 ms late!
    float earlyPeak = 0.0f;
    for (std::size_t i = 0; i < std::min<std::size_t>(wav.size(), 144u); ++i)
        earlyPeak = std::max(earlyPeak, std::abs(wav[i]));
    REQUIRE(earlyPeak > 0.15f);
    REQUIRE(sb::keyTaggedStem("Neuro Crack", 185.0f) == "Neuro_Crack_F#3_185Hz");
}

TEST_CASE("Strike Body engine process loop is realtime-safe", "[engine][realtime]") {
    sb::Engine eng;
    eng.prepare(48000.0, 256, 4);
    sb::Params p = sb::Params::defaults();
    p.set(sb::ParamId::disperserAmt, 0.55f);
    p.set(sb::ParamId::drive, 0.45f);
    p.set(sb::ParamId::roomAmt, 0.3f);
    p.set(sb::ParamId::scoopAmt, 0.25f);
    p.set(sb::ParamId::punch, 0.3f);
    p.set(sb::ParamId::smack, 0.35f);

    std::array<float, 256> l{};
    std::array<float, 256> r{};
    eng.noteOn(36, 0.95f, p);
    for (int b = 0; b < 32; ++b) {
        if (b == 8)
            eng.noteOn(37, 0.65f, p);
        if (b == 16)
            eng.noteOn(38, 0.90f, p);
        if (b == 24)
            eng.noteOn(39, 0.85f, p);
        eng.process(p, l.data(), r.data(), 256);
    }
    REQUIRE(std::isfinite(l[0]));
    REQUIRE(std::isfinite(r[0]));
}

TEST_CASE("Muted wire layer decays silently without hanging zombie voices or bursting on unmute", "[engine]") {
    sb::Engine eng;
    eng.prepare(48000.0, 256, 2);
    sb::Params muted = sb::Params::defaults();
    muted.set(sb::ParamId::wireMute, 1.0f);
    muted.set(sb::ParamId::bodyDecay, 345.0f);
    muted.set(sb::ParamId::shellDecay, 415.0f);
    muted.set(sb::ParamId::wireDecay, 415.0f);
    muted.set(sb::ParamId::roomAmt, 0.0f);

    std::array<float, 256> l{};
    std::array<float, 256> r{};
    eng.process(muted, l.data(), r.data(), 0);
    eng.trigger(sb::Articulation::main, 1.0f, 1.0f);
    // Run 1.5 seconds (282 blocks) so all layers finish decaying cleanly.
    for (int b = 0; b < 282; ++b)
        eng.process(muted, l.data(), r.data(), 256);

    // Unmute wire now: no stale noise/click burst should occur!
    sb::Params unmuted = muted;
    unmuted.set(sb::ParamId::wireMute, 0.0f);
    float burstPeak = 0.0f;
    for (int b = 0; b < 8; ++b) {
        eng.process(unmuted, l.data(), r.data(), 256);
        for (float s : l)
            burstPeak = std::max(burstPeak, std::abs(s));
        for (float s : r)
            burstPeak = std::max(burstPeak, std::abs(s));
    }
    REQUIRE(burstPeak < 1e-4f);
}

namespace {

// Linear patch (no drive, room, scoop, limiter, macros, humanize; quiet output) so voices superpose exactly.
sb::Params linearPatch() {
    sb::Params p = sb::Params::defaults();
    for (const auto id : {sb::ParamId::drive, sb::ParamId::roomAmt, sb::ParamId::scoopAmt, sb::ParamId::disperserAmt,
                          sb::ParamId::punch, sb::ParamId::tight, sb::ParamId::metal, sb::ParamId::smack,
                          sb::ParamId::humanize, sb::ParamId::limiter})
        p.set(id, 0.0f);
    p.set(sb::ParamId::outputDb, -18.0f);
    p.set(sb::ParamId::chokeMode, static_cast<float>(sb::ChokeMode::poly4));
    return p;
}

// Left channel of hits (trigger sample offsets, each a multiple of `block`) with per-block parameters.
std::vector<double> renderHits(const std::vector<int>& hits, int total,
                               const std::function<sb::Params(int block)>& paramsAt, int block = 64) {
    sb::Engine eng;
    eng.prepare(48000.0, block, 4);
    std::vector<double> out;
    std::vector<float> l(static_cast<std::size_t>(block)), r(static_cast<std::size_t>(block));
    for (int pos = 0, b = 0; pos < total; pos += block, ++b) {
        const auto p = paramsAt(b);
        eng.process(p, nullptr, nullptr, 0);
        for (int h : hits)
            if (h == pos)
                eng.trigger(sb::Articulation::main, 1.0f, 1.0f);
        eng.process(p, l.data(), r.data(), block);
        out.insert(out.end(), l.begin(), l.end());
    }
    return out;
}

double maxStep(const std::vector<double>& a, std::size_t from, std::size_t to) {
    double m = 0.0;
    for (std::size_t i = std::max<std::size_t>(1, from); i < std::min(a.size(), to); ++i)
        m = std::max(m, std::abs(a[i] - a[i - 1]));
    return m;
}

} // namespace

TEST_CASE("A voice stolen when all four are busy fades out over ~2 ms instead of cutting", "[engine]") {
    auto p = linearPatch();
    p.set(sb::ParamId::layerSolo, static_cast<float>(sb::LayerSolo::body)); // a smooth sine shows any step
    p.set(sb::ParamId::bodyDecay, 6200.0f);
    const auto fixed = [&](int) { return p; };
    constexpr int total = 4800;
    constexpr int steal = 2048; // the 5th hit, ~10 ms after the 4th, steals the first (hits sit on 64-sample blocks)

    const auto all = renderHits({0, 512, 1024, 1536, steal}, total, fixed);
    const auto others = renderHits({512, 1024, 1536, steal}, total, fixed);
    const auto first = renderHits({0}, total, fixed);
    std::vector<double> stolen(all.size());
    for (std::size_t i = 0; i < all.size(); ++i)
        stolen[i] = all[i] - others[i]; // the first hit, as the steal leaves it

    sb::Engine eng;
    eng.prepare(48000.0, 64, 4);
    const auto at = static_cast<std::size_t>(steal + eng.latencySamples());
    double level = 0.0;
    for (std::size_t i = at - 400; i < at; ++i)
        level = std::max(level, std::abs(first[i]));
    const double stepAtSteal = maxStep(stolen, at - 8, at + 200);
    const double natural = maxStep(first, at - 8, at + 200);
    // Once faded, only the Sub-Mono crossover's and DC blocker's settling (under 2% of the level, decaying) is left.
    double after = 0.0;
    for (std::size_t i = at + 600; i < at + 1200; ++i)
        after = std::max(after, std::abs(stolen[i]));
    INFO("level " << level << ", max step at the steal " << stepAtSteal << ", unstolen " << natural << ", left after "
                  << after);
    REQUIRE(level > 0.02);
    CHECK(stepAtSteal < 2.0 * natural);
    CHECK(after < 0.02 * level);
}

TEST_CASE("Automating the Disperser in and out of pairs is continuous", "[engine]") {
    auto p = linearPatch();
    p.set(sb::ParamId::layerSolo, static_cast<float>(sb::LayerSolo::body));
    p.set(sb::ParamId::bodyHz, 60.0f);
    p.set(sb::ParamId::bodyDecay, 8000.0f);
    p.set(sb::ParamId::disperserHz, 600.0f);
    constexpr int total = 64 * 90;
    // 0 -> 100% -> 0 -> 100% (re-adding pairs that were dropped) -> 37% (a pair part-way in), block-stepped.
    const auto automated = renderHits({0}, total, [&](int b) {
        auto q = p;
        const float amt = b < 20 ? 0.0f : b < 40 ? 1.0f : b < 55 ? 0.0f : b < 75 ? 1.0f : 0.37f;
        q.set(sb::ParamId::disperserAmt, amt);
        return q;
    });
    const auto still = renderHits({0}, total, [&](int) { return p; });
    const double natural = maxStep(still, 64 * 15, total);
    const double automatedStep = maxStep(automated, 64 * 15, total);
    INFO("max step with automation " << automatedStep << ", without " << natural);
    CHECK(automatedStep < 2.5 * natural);
}

TEST_CASE("One-shot bounce rings down fully with Metal's longer shell and ignores Bypass", "[engine]") {
    sb::OneShotRequest req;
    req.params.set(sb::ParamId::shellDecay, 6200.0f);
    req.params.set(sb::ParamId::metal, 1.0f);
    req.params.set(sb::ParamId::bypass, 1.0f);
    req.oversampling = 2;
    const auto out = sb::renderOneShot(req);
    REQUIRE(out.size() > 2000u);
    float peak = 0.0f;
    for (float s : out)
        peak = std::max(peak, std::abs(s));
    REQUIRE(peak > 0.1f);
    // The end was trimmed as silence (12 ms pad + 6 ms fade), not cut off while still ringing.
    const std::size_t frames = out.size() / 2u;
    const std::size_t beforeFade = frames - static_cast<std::size_t>(0.006 * 48000.0) - 1u;
    float tail = 0.0f;
    for (std::size_t i = beforeFade - 480; i < beforeFade; ++i)
        tail = std::max(tail, std::max(std::abs(out[i * 2u]), std::abs(out[i * 2u + 1u])));
    INFO("bounce " << static_cast<double>(frames) / 48000.0 << " s, tail/peak " << tail / peak);
    CHECK(tail < 1.0e-3f * peak);

    // Cancelling stops the render.
    CHECK(sb::renderOneShot(req, [] { return true; }).empty());
}

TEST_CASE("Neither a hit struck in a bypass nor one that was sounding is heard when it ends", "[engine]") {
    sb::Engine eng;
    eng.prepare(48000.0, 512, 2);
    auto p = sb::Params::defaults();
    p.set(sb::ParamId::humanize, 0.0f);
    std::vector<float> l(512), r(512);
    const auto play = [&](bool bypass, int blocks) {
        p.set(sb::ParamId::bypass, bypass ? 1.0f : 0.0f);
        float peak = 0.0f;
        for (int b = 0; b < blocks; ++b) {
            eng.process(p, l.data(), r.data(), 512);
            for (std::size_t i = 0; i < l.size(); ++i)
                peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
        }
        return peak;
    };
    play(true, 4);
    for (int note : {60, 61, 62}) { // struck and let go
        eng.noteOn(note, 1.0f, p);
        play(true, 10);
        eng.noteOff(note);
        play(true, 100);
    }
    CHECK(play(false, 200) == 0.0f);

    eng.setModWheel(0.75f);
    eng.noteOn(60, 1.0f, p);
    REQUIRE(play(false, 1) > 0.05f);
    CHECK(play(true, 188) == 0.0f); // 2 s
    const auto& bypassed = eng.telemetry();
    CHECK(bypassed.peakL == 0.0f);
    CHECK_FALSE(bypassed.active);
    CHECK(bypassed.sinceHit == Catch::Approx(189 * 512 / 48000.0)); // the clocks run on
    CHECK(play(false, 10) == 0.0f);                                 // 100 ms
    CHECK(eng.telemetry().source[static_cast<std::size_t>(sb::ModSource::wheel)] == 0.75f);
    eng.noteOn(60, 1.0f, p);
    CHECK(play(false, 1) > 0.05f);
}

TEST_CASE("The room and the scoop raised in silence do not play the last hit", "[engine]") {
    const auto id = GENERATE(sb::ParamId::roomAmt, sb::ParamId::scoopAmt);
    CAPTURE(sb::spec(id).key);
    auto p = sb::Params::defaults();
    for (const auto rest : {sb::ParamId::humanize, sb::ParamId::roomAmt, sb::ParamId::scoopAmt, sb::ParamId::punch,
                            sb::ParamId::smack}) // Punch and Smack scoop too
        p.set(rest, 0.0f);
    sb::Engine eng;
    eng.prepare(48000.0, 64, 4);
    std::vector<float> l(64), r(64);
    const auto play = [&](float amount, int blocks) {
        p.set(id, amount);
        float peak = 0.0f;
        for (int b = 0; b < blocks; ++b) {
            eng.process(p, l.data(), r.data(), 64);
            for (std::size_t i = 0; i < l.size(); ++i)
                peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
        }
        return peak;
    };
    play(1.0f, 1);
    eng.trigger(sb::Articulation::main, 1.0f);
    REQUIRE(play(1.0f, 20) > 0.1f); // the effect goes down in mid-hit, and the hit rings out
    play(0.0f, 6000);
    REQUIRE(play(0.0f, 20) < 1.0e-6f);
    CHECK(play(1.0f, 200) < 1.0e-6f);
}

TEST_CASE("Telemetry counts the time since the last hit in samples, whatever the blocks", "[engine]") {
    sb::Engine eng;
    eng.prepare(48000.0, 512, 2);
    const sb::Params p = sb::Params::defaults();
    std::vector<float> l(512), r(512);
    eng.process(p, l.data(), r.data(), 512);
    CHECK(eng.telemetry().sinceHit == -1.0f); // no hit yet
    eng.trigger(sb::Articulation::main, 1.0f, 1.0f);
    // 50 ms in uneven blocks.
    int done = 0;
    for (const int n : {7, 512, 100, 381, 512, 488}) {
        eng.process(p, l.data(), r.data(), n);
        done += n;
    }
    REQUIRE(done == 2000);
    CHECK(eng.telemetry().sinceHit == Catch::Approx(2000.0 / 48000.0).epsilon(1e-6));
    // Bypassed, it keeps counting; a new hit once the bypass is off starts it again.
    auto bypassed = p;
    bypassed.set(sb::ParamId::bypass, 1.0f);
    eng.process(bypassed, l.data(), r.data(), 400);
    CHECK(eng.telemetry().sinceHit == Catch::Approx(2400.0 / 48000.0).epsilon(1e-6));
    eng.process(p, nullptr, nullptr, 0);
    eng.trigger(sb::Articulation::main, 1.0f, 1.0f);
    eng.process(p, l.data(), r.data(), 240);
    CHECK(eng.telemetry().sinceHit == Catch::Approx(240.0 / 48000.0).epsilon(1e-6));
    eng.reset();
    eng.process(p, l.data(), r.data(), 64);
    CHECK(eng.telemetry().sinceHit == -1.0f);
}
