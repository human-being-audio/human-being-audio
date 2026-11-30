// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ln/engine.h"

#include <hba/dsp/limiter.h>
#include <hba/dsp/oversampling.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

TEST_CASE("All 6 core modes x 5 filter modes render finite, punchy, bounded stereo audio", "[engine]") {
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

            eng.noteOn(29, 0.95f); // F1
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

TEST_CASE("Gen-2 live non-destructive print & stack generation produce clean key-tracked audio", "[engine]") {
    constexpr double fs = 48000.0;
    auto p = ln::Params::defaults();
    p[ln::ParamId::coreMode] = static_cast<float>(ln::CoreMode::analogReese);
    p[ln::ParamId::drive] = 0.50f;
    p[ln::ParamId::printBars] = 0.0f; // 1 bar

    const auto gen2 = ln::Engine::renderPrint(p, ln::defaultLaneCurves(), fs, 172.0, 29);
    REQUIRE(gen2.valid());
    CHECK(gen2.generation == 2);

    // Stack Gen 2 -> Gen 3
    p[ln::ParamId::filt2Mode] = static_cast<float>(ln::Filt2Mode::phaser);
    const auto gen3 = ln::Engine::renderPrint(p, ln::defaultLaneCurves(), fs, 172.0, 29, &gen2, true);
    REQUIRE(gen3.valid());
    CHECK(gen3.generation == 3);

    ln::Engine eng;
    eng.prepare(fs, 256, 4);
    eng.publishPrint(gen3);
    p[ln::ParamId::genMix] = 1.0f;
    p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::pingPong);
    eng.noteOn(36, 0.95f); // C2 (+7 st above F1 print root!)

    std::vector<float> l(4800), r(4800);
    for (int pos = 0; pos < 4800; pos += 256) {
        const int n = std::min(256, 4800 - pos);
        eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, n);
    }
    double energy = 0.0;
    for (std::size_t i = 0; i < l.size(); ++i) {
        REQUIRE(std::isfinite(l[i]));
        REQUIRE(std::isfinite(r[i]));
        energy += 0.5 * (l[i] * l[i] + r[i] * r[i]);
    }
    CHECK(std::sqrt(energy / static_cast<double>(l.size())) > 0.08);
    CHECK(eng.telemetry().hasPrint);
    CHECK(eng.telemetry().generation == 3);
}

TEST_CASE("Lineage is bit-exact across block sizes and BPM-independent in Free Hz mode", "[engine]") {
    constexpr double fs = 48000.0;
    auto p = ln::Params::defaults();
    p[ln::ParamId::lane1Mode] = static_cast<float>(ln::LaneMode::freeRun);
    p[ln::ParamId::lane1Hz] = 1.75f;
    p[ln::ParamId::lane2Follow] = 1.0f;
    p[ln::ParamId::lane2Ratio] = 4.0f; // x2

    // 1) Block-size invariance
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

    // 2) BPM independence when all active lanes are Free / following Free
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

TEST_CASE("Mono sub band below subSplit maintains >0.99 correlation even at 100% Width", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 9600;
    ln::Engine eng;
    eng.prepare(fs, 256, 4);
    auto p = ln::Params::defaults();
    p[ln::ParamId::width] = 1.0f;
    p[ln::ParamId::unison] = 1.0f;
    p[ln::ParamId::detune] = 45.0f;
    p[ln::ParamId::subLevel] = 0.9f;
    p[ln::ParamId::subSplit] = 110.0f;

    eng.noteOn(29, 0.95f); // F1 = 43.65 Hz
    std::vector<float> l(total), r(total);
    for (int pos = 0; pos < total; pos += 256) {
        const int n = std::min(256, total - pos);
        eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, n);
    }
    // Extract the sub band with a one-pole low-pass at 70 Hz and measure L/R correlation
    double lpL = 0.0, lpR = 0.0;
    const double c = 1.0 - std::exp(-2.0 * 3.141592653589793 * 70.0 / fs);
    double dot = 0.0, eL = 0.0, eR = 0.0;
    for (int i = 0; i < total; ++i) {
        lpL += c * (l[static_cast<std::size_t>(i)] - lpL);
        lpR += c * (r[static_cast<std::size_t>(i)] - lpR);
        if (i >= total / 3) {
            dot += lpL * lpR;
            eL += lpL * lpL;
            eR += lpR * lpR;
        }
    }
    const double corr = dot / std::sqrt(std::max(1e-12, eL * eR));
    CHECK(corr > 0.99);
}

TEST_CASE("Strata sub-split protection, Hi/Lo band-split crossover, Loop Xfade, and Keytrack behave cleanly",
          "[engine]") {
    constexpr double fs = 48000.0;
    auto p = ln::Params::defaults();
    p[ln::ParamId::width] = 1.0f;
    p[ln::ParamId::unison] = 0.9f;
    p[ln::ParamId::detune] = 35.0f;
    p[ln::ParamId::printBars] = 0.0f; // 1 bar
    const auto gen2 = ln::Engine::renderPrint(p, ln::defaultLaneCurves(), fs, 172.0, 29);
    REQUIRE(gen2.valid());
    CHECK(gen2.label.find("F1") != std::string::npos);

    // 1) Pitched-down Strata (-12 st) must NEVER break sub-band mono correlation!
    ln::Engine eng;
    eng.prepare(fs, 256, 4);
    eng.publishPrint(gen2);
    p[ln::ParamId::genMix] = 1.0f;
    p[ln::ParamId::strataPitch] = -12.0f;
    p[ln::ParamId::subLevel] = 0.9f;
    p[ln::ParamId::subSplit] = 110.0f;
    eng.noteOn(29, 0.95f);

    constexpr int total = 9600;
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

    // 2) Hi-Strata & Lo-Strata crossover modes + Scrub inertia + Keytrack Off all produce finite distinct audio
    auto renderMode = [&](ln::StrataBlend blend, ln::StrataDir dir, float fadeMs, bool keytrack) {
        ln::Engine e;
        e.prepare(fs, 256, 4);
        e.publishPrint(gen2);
        auto pm = p;
        pm[ln::ParamId::strataPitch] = 12.0f;
        pm[ln::ParamId::strataBlend] = static_cast<float>(blend);
        pm[ln::ParamId::strataDir] = static_cast<float>(dir);
        pm[ln::ParamId::strataFade] = fadeMs;
        pm[ln::ParamId::strataKeytrack] = keytrack ? 1.0f : 0.0f;
        e.noteOn(36, 0.95f);
        std::vector<float> ol(2048), or_(2048);
        e.process(pm, {172.0, 0.0, true}, ol.data(), or_.data(), 2048);
        double energy = 0.0;
        for (std::size_t i = 0; i < ol.size(); ++i) {
            REQUIRE(std::isfinite(ol[i]));
            REQUIRE(std::isfinite(or_[i]));
            energy += ol[i] * ol[i] + or_[i] * or_[i];
        }
        CHECK(std::sqrt(energy / (2.0 * static_cast<double>(ol.size()))) > 0.05);
        return ol;
    };

    const auto hi = renderMode(ln::StrataBlend::hiStrata, ln::StrataDir::forward, 24.0f, true);
    const auto lo = renderMode(ln::StrataBlend::loStrata, ln::StrataDir::scrub, 35.0f, false);
    double diff = 0.0;
    for (std::size_t i = 0; i < hi.size(); ++i)
        diff += std::abs(hi[i] - lo[i]);
    CHECK(diff > 1.0);
}

TEST_CASE("Lineage Poly 4 voices a three-note chord within headroom and releases notes independently", "[engine]") {
    constexpr double fs = 48000.0;
    ln::Engine eng;
    eng.prepare(fs, 256, 4);
    auto p = ln::Params::defaults();
    p[ln::ParamId::playMode] = static_cast<float>(ln::PlayMode::poly4);
    p[ln::ParamId::glideMode] = static_cast<float>(ln::GlideMode::legato);
    p[ln::ParamId::release] = 15.0f;
    p[ln::ParamId::width] = 1.0f;
    p[ln::ParamId::subLevel] = 0.85f;

    // Play an F minor triad (F1=29, G#1=32, C2=36)
    eng.noteOn(29, 0.9f);
    eng.noteOn(32, 0.85f);
    eng.noteOn(36, 0.85f);

    std::vector<float> l(4096), r(4096);
    for (int pos = 0; pos < 4096; pos += 256)
        eng.process(p, {172.0, 0.0, true}, l.data() + pos, r.data() + pos, 256);

    CHECK(eng.telemetry().activeVoices == 3);
    float pk = 0.0f;
    double energy = 0.0;
    for (std::size_t i = 0; i < l.size(); ++i) {
        REQUIRE(std::isfinite(l[i]));
        REQUIRE(std::isfinite(r[i]));
        pk = std::max(pk, std::max(std::abs(l[i]), std::abs(r[i])));
        energy += 0.5 * (l[i] * l[i] + r[i] * r[i]);
    }
    CHECK(pk <= 1.05f);
    CHECK(std::sqrt(energy / static_cast<double>(l.size())) > 0.08);

    // Release 2 notes -> 1 voice remains active
    eng.noteOff(32);
    eng.noteOff(36);
    for (int blk = 0; blk < 30; ++blk)
        eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 256);
    CHECK(eng.telemetry().activeVoices == 1);
}

TEST_CASE("Lineage reports the decimator's group delay, not an up/down oversampler round trip", "[engine]") {
    constexpr double fs = 48000.0;
    hba::dsp::Limiter limiter;
    limiter.prepare(fs);
    for (const int factor : {2, 4, 8}) {
        // The Gen-1 core is synthesised at the oversampled rate and only decimated: measure the
        // decimation cascade's DC group delay (impulse-response centroid) in base-rate samples.
        hba::dsp::Decimator decimator;
        decimator.prepare(factor);
        std::array<float, hba::dsp::kMaxOversampling> buf{};
        double moment = 0.0;
        double sum = 0.0;
        for (int n = 0; n < 4096; ++n) {
            buf.fill(0.0f);
            buf[0] = n == 0 ? 1.0f : 0.0f;
            const double y = decimator.process(buf.data());
            moment += n * y;
            sum += y;
        }
        const double measured = moment / sum;
        hba::dsp::Oversampler roundTrip;
        roundTrip.prepare(factor);

        ln::Engine eng;
        eng.prepare(fs, 256, factor);
        CAPTURE(factor, measured, eng.latencySamples(), limiter.latency());
        CHECK(eng.latencySamples() == limiter.latency() + static_cast<int>(std::lround(measured)));
        CHECK(eng.latencySamples() < limiter.latency() + roundTrip.latencySamples());
    }
}

TEST_CASE("Lineage Poly 4 telemetry voice phases follow the sounding voice", "[engine]") {
    constexpr double fs = 48000.0;
    ln::Engine eng;
    eng.prepare(fs, 256, 4);
    auto p = ln::Params::defaults();
    p[ln::ParamId::playMode] = static_cast<float>(ln::PlayMode::poly4);
    eng.noteOn(29, 0.9f);
    eng.noteOn(36, 0.8f);

    std::vector<float> l(256), r(256);
    eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 256);
    const auto first = eng.telemetry().voicePhases;
    eng.process(p, {172.0, 0.0, true}, l.data(), r.data(), 256);
    const auto second = eng.telemetry().voicePhases;
    double moved = 0.0;
    for (std::size_t v = 0; v < first.size(); ++v)
        moved += std::abs(static_cast<double>(second[v] - first[v]));
    // The mono bank never advances in Poly 4, so the phases must come from the sounding pool voice.
    CHECK(moved > 0.05);
}

TEST_CASE("Lineage Filter 1 comb reaches the 24 Hz parameter minimum", "[engine]") {
    for (const double fs : {48000.0, 96000.0}) {
        const auto render = [fs](float hz) {
            ln::Engine eng;
            eng.prepare(fs, 256, 8); // 8x: the longest comb ring
            auto p = ln::Params::defaults();
            p[ln::ParamId::filt1Mode] = static_cast<float>(ln::Filt1Mode::comb);
            p[ln::ParamId::filt1Hz] = hz;
            p[ln::ParamId::filt1Res] = 0.9f;
            for (int l = 0; l < ln::kLaneCount; ++l)
                p[ln::laneParam(l, ln::LaneField::on)] = 0.0f;
            eng.noteOn(29, 0.9f);
            std::vector<float> out(9600), right(9600);
            for (int pos = 0; pos < 9600; pos += 256)
                eng.process(p, {172.0, 0.0, false}, out.data() + pos, right.data() + pos, std::min(256, 9600 - pos));
            return out;
        };
        const auto at24 = render(24.0f);
        const auto at32 = render(32.0f);
        double diff = 0.0;
        for (std::size_t i = 0; i < at24.size(); ++i) {
            REQUIRE(std::isfinite(at24[i]));
            diff = std::max(diff, static_cast<double>(std::abs(at24[i] - at32[i])));
        }
        CAPTURE(fs, diff);
        // A comb floor above 24 Hz would render the 24 Hz setting identically to 32 Hz.
        CHECK(diff > 1.0e-3);
    }
}

TEST_CASE("Lineage offline renders stop once cancelled", "[engine]") {
    auto p = ln::Params::defaults();
    int polls = 0;
    const auto cancelOnThird = [&polls] { return ++polls >= 3; };

    std::vector<float> left, right;
    CHECK_FALSE(ln::Engine::renderOffline(p, ln::defaultLaneCurves(), 48000.0, 172.0, 29, 2, nullptr, left, right,
                                          cancelOnThird));
    CHECK(polls == 3);

    polls = 0;
    const auto print =
        ln::Engine::renderPrint(p, ln::defaultLaneCurves(), 48000.0, 172.0, 29, nullptr, false, cancelOnThird);
    CHECK_FALSE(print.valid());
    CHECK(polls == 3);

    CHECK(ln::Engine::renderOffline(p, ln::defaultLaneCurves(), 48000.0, 172.0, 29, 1, nullptr, left, right,
                                    [] { return false; }));
}

TEST_CASE("Lineage Scrub playback and per-block lane routing stay bit-exact across block sizes", "[engine]") {
    constexpr double fs = 48000.0;
    auto printParams = ln::Params::defaults();
    printParams[ln::ParamId::printBars] = 0.0f;
    const auto print = ln::Engine::renderPrint(printParams, ln::defaultLaneCurves(), fs, 172.0, 29);
    REQUIRE(print.valid());

    auto p = ln::Params::defaults();
    p[ln::ParamId::genMix] = 0.8f;
    p[ln::ParamId::strataDir] = static_cast<float>(ln::StrataDir::scrub);
    p[ln::ParamId::strataFade] = 12.0f;
    constexpr std::array<ln::LaneTarget, ln::kLaneCount> targets{ln::LaneTarget::filt2Hz, ln::LaneTarget::strataPos,
                                                                 ln::LaneTarget::filt2Hz, ln::LaneTarget::genMix};
    for (int l = 0; l < ln::kLaneCount; ++l) {
        p[ln::laneParam(l, ln::LaneField::on)] = 1.0f;
        p[ln::laneParam(l, ln::LaneField::target)] = static_cast<float>(targets[static_cast<std::size_t>(l)]);
        p[ln::laneParam(l, ln::LaneField::mode)] = static_cast<float>(ln::LaneMode::freeRun);
        p[ln::laneParam(l, ln::LaneField::hz)] = 0.9f + 1.7f * static_cast<float>(l);
        p[ln::laneParam(l, ln::LaneField::depth)] = 0.45f;
    }

    const auto renderWith = [&](int chunk) {
        ln::Engine eng;
        eng.prepare(fs, 512, 4);
        eng.publishPrint(print);
        eng.noteOn(29, 0.9f);
        auto params = p;
        std::vector<float> l(6144), r(6144);
        for (int pos = 0; pos < 6144; pos += chunk) {
            if (pos >= 2048) // the Loop Xfade (scrub inertia) time changes mid-render
                params[ln::ParamId::strataFade] = 60.0f;
            if (pos >= 3072 && pos - chunk < 3072) // a re-print crossfades two scrubbed reads
                eng.publishPrint(print);
            const int n = std::min(chunk, 6144 - pos);
            eng.process(params, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, n);
        }
        return std::pair{l, r};
    };
    const auto [refL, refR] = renderWith(512);
    for (const int chunk : {1, 64, 128, 256}) {
        const auto [curL, curR] = renderWith(chunk);
        CAPTURE(chunk);
        for (std::size_t i = 0; i < refL.size(); ++i) {
            REQUIRE(curL[i] == refL[i]);
            REQUIRE(curR[i] == refR[i]);
        }
    }
}
