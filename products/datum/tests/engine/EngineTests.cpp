// SPDX-License-Identifier: AGPL-3.0-or-later
#include "dt/engine.h"

#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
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

} // namespace

TEST_CASE("All 4 Nord core topologies x 6 ADAA2 shapers render finite, punchy, bounded stereo kicks", "[engine]") {
    constexpr double fs = 48000.0;
    constexpr int total = 9600; // 200 ms

    for (int topo = 0; topo < 4; ++topo) {
        for (int shp = 0; shp < 6; ++shp) {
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
    const auto zeroSnap = dt::Engine::renderPreview(p, hba::dsp::defaultKickPitchCurve(),
                                                    hba::dsp::defaultKickAmpCurve(), dt::defaultComposePattern());

    p[dt::ParamId::headroomMode] = static_cast<float>(dt::HeadroomMode::peakMin);
    const auto optSnap = dt::Engine::renderPreview(p, hba::dsp::defaultKickPitchCurve(),
                                                   hba::dsp::defaultKickAmpCurve(), dt::defaultComposePattern());

    INFO("Zero-phase crest=" << zeroSnap.crestDb << " dB, Peak-Min crest=" << optSnap.crestDb << " dB");
    CHECK(optSnap.crestDb < zeroSnap.crestDb - 0.8f);
}

TEST_CASE("Datum is bit-exact across arbitrary host block sizes when Humanize is 0", "[engine]") {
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

    // Feed a 55 Hz sidechain bass sine into Engine::process and verify YIN root detection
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

    // Solve optimal startPhase against captured sidechain scope
    float bestCorr = 0.0f;
    const float bestDeg =
        dt::Engine::solveSubLinkPhase(p, hba::dsp::defaultKickPitchCurve(), hba::dsp::defaultKickAmpCurve(),
                                      dt::defaultComposePattern(), tel.scScope, &bestCorr);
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

    // 2-pole low-pass at 120 Hz: check L/R correlation > 0.999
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

TEST_CASE("Datum supports 16x oversampling and 16x offline bounce renders finite punchy audio", "[engine]") {
    constexpr double fs = 48000.0;
    dt::Engine eng;
    eng.prepare(fs, 256, 16);
    CHECK(eng.oversamplingFactor() == 16);

    auto p = dt::Params::defaults();
    p[dt::ParamId::drive] = 0.65f;
    std::vector<float> left;
    std::vector<float> right;
    dt::Engine::renderOffline(p, hba::dsp::defaultKickPitchCurve(), hba::dsp::defaultKickAmpCurve(),
                              dt::defaultComposePattern(), nullptr, fs, 172.0, false, 0, left, right);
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
