// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Empirical DSP truth tests for Phase Weld.
#include "cd/dsp_law.h"
#include "cd/engine.h"
#include "cd/field_bus.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

cd::Params cleanBase(int quality = 0) {
    auto p = cd::Params::defaults();
    p[cd::ParamId::force] = 0.0f;
    p[cd::ParamId::parting] = 0.0f;
    p[cd::ParamId::subLock] = 0.0f;
    p[cd::ParamId::subDuck] = 0.0f;
    p[cd::ParamId::subShield] = 0.0f;
    p[cd::ParamId::drive] = 0.0f;
    p[cd::ParamId::bodyGlue] = 0.0f;
    p[cd::ParamId::transPunch] = 0.0f;
    p[cd::ParamId::autoGain] = 0.0f;
    p[cd::ParamId::filterHz] = 20000.0f;
    p[cd::ParamId::filterRes] = 0.0f;
    p[cd::ParamId::toneTilt] = 0.0f;
    p[cd::ParamId::width] = 1.0f;
    p[cd::ParamId::limit] = 0.0f;
    p[cd::ParamId::quality] = static_cast<float>(quality);
    return p;
}

double toneRms(const std::vector<float>& sig, double hz, double sr, int start, int end) {
    double cSum = 0.0, sSum = 0.0;
    const int n = std::max(1, end - start);
    for (int i = start; i < end; ++i) {
        const double ph = cd::law::kTwoPi * hz * static_cast<double>(i) / sr;
        const double v = static_cast<double>(sig[static_cast<std::size_t>(i)]);
        cSum += v * std::cos(ph);
        sSum += v * std::sin(ph);
    }
    const double amp = 2.0 * std::hypot(cSum, sSum) / static_cast<double>(n);
    return amp / std::sqrt(2.0);
}

double toDb(double lin) { return 20.0 * std::log10(std::max(lin, 1.0e-12)); }

} // namespace

TEST_CASE("Truth 1: 0-Degree Adaptive Kick-Sub Phase Servo locks out-of-phase and 180-deg sub at default 105 Hz split",
          "[engine][truth]") {
    constexpr double sr = 48000.0;
    constexpr int N = 32768;

    auto verifyLock = [&](double fSub, float splitHz, double phaseOffsetDeg, double minSumGainDb, double maxMagDb) {
        auto p = cleanBase(0);
        p[cd::ParamId::subLock] = 1.0f;
        p[cd::ParamId::subFreq] = splitHz;
        p[cd::ParamId::phaseSpeed] = 25.0f;
        p[cd::ParamId::phaseConf] = 0.25f;
        p[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::sidechain);

        cd::Engine eng;
        eng.setParams(p);
        eng.prepare(sr, 256);
        const int lat = eng.latencySamples();

        std::vector<float> mainSig(static_cast<std::size_t>(N));
        std::vector<float> keySig(static_cast<std::size_t>(N));
        for (int i = 0; i < N; ++i) {
            const double t = static_cast<double>(i) / sr;
            keySig[static_cast<std::size_t>(i)] = static_cast<float>(0.45 * std::cos(cd::law::kTwoPi * fSub * t));
            mainSig[static_cast<std::size_t>(i)] = static_cast<float>(
                0.45 * std::cos(cd::law::kTwoPi * fSub * t + (phaseOffsetDeg * cd::law::kPi / 180.0)));
        }

        std::vector<float> outL(static_cast<std::size_t>(N)), outR(static_cast<std::size_t>(N));
        cd::TransportState tr{};
        cd::MidiState midi{};
        for (int off = 0; off < N; off += 256) {
            eng.process(mainSig.data() + off, mainSig.data() + off, outL.data() + off, outR.data() + off, 256, tr, midi,
                        keySig.data() + off, keySig.data() + off);
        }

        // Compare summed (Main + Key) before vs (Out + Latency-Aligned RAW Key) after convergence!
        double beforeSq = 0.0, afterSq = 0.0, mainSq = 0.0, outSq = 0.0;
        const int start = 20000;
        const int end = N - 512;
        for (int i = start; i < end; ++i) {
            const double kAligned = static_cast<double>(keySig[static_cast<std::size_t>(i - lat)]);
            const double mAligned = static_cast<double>(mainSig[static_cast<std::size_t>(i - lat)]);
            const double y = static_cast<double>(outL[static_cast<std::size_t>(i)]);
            beforeSq += (mAligned + kAligned) * (mAligned + kAligned);
            afterSq += (y + kAligned) * (y + kAligned);
            mainSq += mAligned * mAligned;
            outSq += y * y;
        }

        const double sumGainDb = 10.0 * std::log10(afterSq / std::max(beforeSq, 1.0e-12));
        const double magChangeDb = 10.0 * std::log10(outSq / std::max(mainSq, 1.0e-12));

        INFO("fSub=" << fSub << " splitHz=" << splitHz << " phaseOffsetDeg=" << phaseOffsetDeg
                     << " sumGainDb=" << sumGainDb << " magChangeDb=" << magChangeDb
                     << " lockedErr=" << eng.telemetry().lockedPhaseErrDeg);
        REQUIRE(sumGainDb > minSumGainDb);
        REQUIRE(std::abs(magChangeDb) < maxMagDb);
        REQUIRE(eng.telemetry().subCoherence > 0.85f);
        REQUIRE(std::abs(eng.telemetry().lockedPhaseErrDeg) < 12.0f);
    };

    // +135 deg at 55 Hz & 80 Hz with default 105 Hz split (proves LR4 phase lag is compensated to 0 deg vs raw
    // Key!)
    verifyLock(55.0, 105.0f, 135.0, 6.5, 0.85);
    verifyLock(80.0, 105.0f, 135.0, 6.5, 0.85);

    // Exact 180 deg inverted polarity (proves antipodal symmetry breaking eliminates 180 deg deadlock!)
    // At 105 Hz split, |H_LP(55)| = 0.93 and |H_HP(55)| = 0.07 so vector sum stays within +-0.85 dB;
    // at 180 Hz split (deep inside passband), Hilbert 4+4 itself holds unity within < 0.15 dB!
    verifyLock(55.0, 105.0f, 180.0, 18.0, 0.85);
    verifyLock(55.0, 180.0f, 180.0, 18.0, 0.15);

    // Partial subLock = 0.65 crossing +-180 deg branch cut must slew smoothly without clicks!
    {
        auto p = cleanBase(0);
        p[cd::ParamId::subLock] = 0.65f;
        p[cd::ParamId::subFreq] = 105.0f;
        p[cd::ParamId::phaseSpeed] = 25.0f;
        p[cd::ParamId::phaseConf] = 0.25f;
        p[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::sidechain);

        cd::Engine eng;
        eng.setParams(p);
        eng.prepare(sr, 256);

        std::vector<float> mainSig(static_cast<std::size_t>(N)), keySig(static_cast<std::size_t>(N));
        for (int i = 0; i < N; ++i) {
            const double t = static_cast<double>(i) / sr;
            const double sweepRad =
                (150.0 + 60.0 * (static_cast<double>(i) / static_cast<double>(N))) * (cd::law::kPi / 180.0);
            keySig[static_cast<std::size_t>(i)] = static_cast<float>(0.40 * std::cos(cd::law::kTwoPi * 60.0 * t));
            mainSig[static_cast<std::size_t>(i)] =
                static_cast<float>(0.40 * std::cos(cd::law::kTwoPi * 60.0 * t + sweepRad));
        }

        std::vector<float> outL(static_cast<std::size_t>(N)), outR(static_cast<std::size_t>(N));
        cd::TransportState tr{};
        cd::MidiState midi{};
        for (int off = 0; off < N; off += 256) {
            eng.process(mainSig.data() + off, mainSig.data() + off, outL.data() + off, outR.data() + off, 256, tr, midi,
                        keySig.data() + off, keySig.data() + off);
        }

        float maxStep = 0.0f;
        for (int i = 6000; i < N; ++i)
            maxStep =
                std::max(maxStep, std::abs(outL[static_cast<std::size_t>(i)] - outL[static_cast<std::size_t>(i - 1)]));
        REQUIRE(maxStep < 0.08f);
    }
}

TEST_CASE("Truth 2: Stereo-Azimuth Spectral Parting carves colliding Mid into quadrature Side while preserving "
          "non-colliding band",
          "[engine][truth]") {
    constexpr double sr = 48000.0;
    constexpr int N = 24576;

    auto p = cleanBase(0);
    p[cd::ParamId::parting] = 1.0f;
    p[cd::ParamId::partWidth] = 1.4f;
    p[cd::ParamId::partMode] = static_cast<float>(cd::PartMode::centerOut);
    p[cd::ParamId::partFreqHz] = 200.0f;
    p[cd::ParamId::focusLowHz] = 80.0f;
    p[cd::ParamId::focusHighHz] = 16000.0f;
    p[cd::ParamId::spread] = 0.0f;
    p[cd::ParamId::sensitivity] = 6.0f;
    p[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::sidechain);

    cd::Engine eng;
    eng.setParams(p);
    eng.prepare(sr, 256);

    // Mono Main containing BOTH 1000 Hz (collides with Key) and 280 Hz (no Key energy -> must stay mono & untouched!).
    std::vector<float> mainL(static_cast<std::size_t>(N)), keyL(static_cast<std::size_t>(N));
    for (int i = 0; i < N; ++i) {
        const double t = static_cast<double>(i) / sr;
        mainL[static_cast<std::size_t>(i)] = static_cast<float>(0.30 * std::sin(cd::law::kTwoPi * 280.0 * t) +
                                                                0.30 * std::sin(cd::law::kTwoPi * 1000.0 * t));
        keyL[static_cast<std::size_t>(i)] = static_cast<float>(0.45 * std::sin(cd::law::kTwoPi * 1000.0 * t));
    }

    std::vector<float> outL(static_cast<std::size_t>(N)), outR(static_cast<std::size_t>(N));
    cd::TransportState tr{};
    cd::MidiState midi{};
    for (int off = 0; off < N; off += 256) {
        eng.process(mainL.data() + off, mainL.data() + off, outL.data() + off, outR.data() + off, 256, tr, midi,
                    keyL.data() + off, keyL.data() + off);
    }

    std::vector<float> mid(static_cast<std::size_t>(N)), side(static_cast<std::size_t>(N));
    for (int i = 0; i < N; ++i) {
        mid[static_cast<std::size_t>(i)] =
            0.5f * (outL[static_cast<std::size_t>(i)] + outR[static_cast<std::size_t>(i)]);
        side[static_cast<std::size_t>(i)] =
            0.5f * (outL[static_cast<std::size_t>(i)] - outR[static_cast<std::size_t>(i)]);
    }

    const double in1k = toneRms(mainL, 1000.0, sr, 10000, N - 1024);
    const double mid1k = toneRms(mid, 1000.0, sr, 10000, N - 1024);
    const double side1k = toneRms(side, 1000.0, sr, 10000, N - 1024);
    const double in280 = toneRms(mainL, 280.0, sr, 10000, N - 1024);
    const double mid280 = toneRms(mid, 280.0, sr, 10000, N - 1024);
    const double side280 = toneRms(side, 280.0, sr, 10000, N - 1024);

    // Colliding 1 kHz Mid drops > 6 dB while Side blooms strongly from pure mono!
    REQUIRE(toDb(mid1k / in1k) < -6.0);
    REQUIRE(toDb(side1k / in1k) > -3.0);
    // Non-colliding 280 Hz stays untouched (< 0.5 dB change, zero Side leakage)!
    REQUIRE(std::abs(toDb(mid280 / in280)) < 0.5);
    REQUIRE(toDb(side280 / in280) < -30.0);
}

TEST_CASE("Truth 3: Bipolar Repel carves colliding band, Attract lifts shared band, and Delta isolates change",
          "[engine][truth]") {
    constexpr double sr = 48000.0;
    constexpr int N = 20480;

    std::vector<float> mainSig(static_cast<std::size_t>(N)), keySig(static_cast<std::size_t>(N));
    for (int i = 0; i < N; ++i) {
        const double t = static_cast<double>(i) / sr;
        mainSig[static_cast<std::size_t>(i)] = static_cast<float>(0.25 * std::sin(cd::law::kTwoPi * 1200.0 * t));
        keySig[static_cast<std::size_t>(i)] = static_cast<float>(0.45 * std::sin(cd::law::kTwoPi * 1200.0 * t));
    }

    auto measureGainDb = [&](float forceVal, bool delta) {
        auto p = cleanBase(0);
        p[cd::ParamId::force] = forceVal;
        p[cd::ParamId::duckFloorDb] = -24.0f;
        p[cd::ParamId::attractCeilDb] = 8.0f;
        p[cd::ParamId::sensitivity] = 6.0f;
        p[cd::ParamId::focusLowHz] = 80.0f;
        p[cd::ParamId::focusHighHz] = 16000.0f;
        p[cd::ParamId::deltaListen] = delta ? 1.0f : 0.0f;
        p[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::sidechain);

        cd::Engine eng;
        eng.setParams(p);
        eng.prepare(sr, 256);
        std::vector<float> outL(static_cast<std::size_t>(N)), outR(static_cast<std::size_t>(N));
        cd::TransportState tr{};
        cd::MidiState midi{};
        for (int off = 0; off < N; off += 256) {
            eng.process(mainSig.data() + off, mainSig.data() + off, outL.data() + off, outR.data() + off, 256, tr, midi,
                        keySig.data() + off, keySig.data() + off);
        }
        const double inR = toneRms(mainSig, 1200.0, sr, 10000, N - 1024);
        const double outRms = toneRms(outL, 1200.0, sr, 10000, N - 1024);
        return toDb(outRms / inR);
    };

    const double repelDb = measureGainDb(-1.0f, false);
    const double attractDb = measureGainDb(+1.0f, false);
    const double deltaDb = measureGainDb(-1.0f, true);
    const double deltaZeroDb = measureGainDb(0.0f, true);

    REQUIRE(repelDb < -12.0);
    REQUIRE(attractDb > 4.0);
    REQUIRE(deltaDb > -3.0);
    REQUIRE(deltaZeroDb < -90.0);
}

TEST_CASE("Truth 4: Lock-Free Peer Field Bus transfers audio between two independent Phase Weld instances",
          "[engine][truth]") {
    cd::FieldBusRegistry::instance().resetAll();
    constexpr double sr = 48000.0;
    constexpr int N = 16384;

    auto pSender = cleanBase(0);
    pSender[cd::ParamId::peerRole] = static_cast<float>(cd::PeerRole::vocal);
    pSender[cd::ParamId::peerSendBus] = static_cast<float>(cd::PeerSendBus::peer1);

    auto pReceiver = cleanBase(0);
    pReceiver[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::peer1);
    pReceiver[cd::ParamId::force] = -1.0f;
    pReceiver[cd::ParamId::duckFloorDb] = -24.0f;
    pReceiver[cd::ParamId::sensitivity] = 6.0f;

    cd::Engine sender, receiver;
    sender.setParams(pSender);
    sender.prepare(sr, 256);
    receiver.setParams(pReceiver);
    receiver.prepare(sr, 256);

    std::vector<float> vocal(static_cast<std::size_t>(N)), pad(static_cast<std::size_t>(N));
    for (int i = 0; i < N; ++i) {
        const double t = static_cast<double>(i) / sr;
        vocal[static_cast<std::size_t>(i)] = static_cast<float>(0.45 * std::sin(cd::law::kTwoPi * 1500.0 * t));
        pad[static_cast<std::size_t>(i)] = static_cast<float>(0.30 * std::sin(cd::law::kTwoPi * 1500.0 * t));
    }
    std::vector<float> sOutL(static_cast<std::size_t>(N)), sOutR(static_cast<std::size_t>(N));
    std::vector<float> rOutL(static_cast<std::size_t>(N)), rOutR(static_cast<std::size_t>(N));

    cd::TransportState tr{};
    cd::MidiState midi{};
    for (int off = 0; off < N; off += 256) {
        sender.process(vocal.data() + off, vocal.data() + off, sOutL.data() + off, sOutR.data() + off, 256, tr, midi);
        receiver.process(pad.data() + off, pad.data() + off, rOutL.data() + off, rOutR.data() + off, 256, tr, midi);
    }

    const double inR = toneRms(pad, 1500.0, sr, 8000, N - 1024);
    const double outR = toneRms(rOutL, 1500.0, sr, 8000, N - 1024);
    REQUIRE(toDb(outR / inR) < -10.0);
    REQUIRE(receiver.telemetry().peerActive[0]);
    REQUIRE(receiver.telemetry().peerRole[0] == static_cast<int>(cd::PeerRole::vocal));
    cd::FieldBusRegistry::instance().resetAll();
}

TEST_CASE("Truth 5: Master Post Bilinear SVF + 1 kHz Tilt EQ matches cd::law within 0.08 dB", "[engine][truth]") {
    constexpr double sr = 48000.0;
    constexpr int N = 16384;

    auto p = cleanBase(0);
    p[cd::ParamId::filterMode] = static_cast<float>(cd::FilterMode::lowpass);
    p[cd::ParamId::filterHz] = 2200.0f;
    p[cd::ParamId::filterRes] = 0.45f;
    p[cd::ParamId::toneTilt] = 6.0f;

    for (double testHz : {180.0, 1000.0, 2200.0, 5200.0}) {
        cd::Engine eng;
        eng.setParams(p);
        eng.prepare(sr, 256);

        std::vector<float> in(static_cast<std::size_t>(N)), outL(static_cast<std::size_t>(N)),
            outR(static_cast<std::size_t>(N));
        for (int i = 0; i < N; ++i)
            in[static_cast<std::size_t>(i)] = static_cast<float>(0.25 * std::sin(cd::law::kTwoPi * testHz * i / sr));

        cd::TransportState tr{};
        cd::MidiState midi{};
        for (int off = 0; off < N; off += 256)
            eng.process(in.data() + off, in.data() + off, outL.data() + off, outR.data() + off, 256, tr, midi);

        const double measDb = toDb(toneRms(outL, testHz, sr, 8192, N - 512) / toneRms(in, testHz, sr, 8192, N - 512));
        const double lawDb = cd::law::postChainMagDb(testHz, cd::FilterMode::lowpass, 2200.0, 0.45, 6.0, sr);
        REQUIRE(measDb == Catch::Approx(lawDb).margin(0.08));
    }
}

TEST_CASE("Truth 6: Two-pass modulator routing modulates Mod 1 Speed and Motion live", "[engine][truth]") {
    auto p = cleanBase(0);
    p[cd::ParamId::mod1On] = 1.0f;
    p[cd::ParamId::mod1Mode] = 0.0f; // Sync
    p[cd::ParamId::mod1Rate] = 5.0f; // 1 bar
    p[cd::ParamId::mod1Depth] = 1.0f;
    p[cd::ParamId::mod1Shape] = 0.0f; // Sine
    p[cd::ParamId::motion] = 0.25f;
    p[cd::ParamId::macro1] = 1.0f;
    p[cd::ParamId::macro2] = 1.0f;

    cd::ModRoutes routes{};
    routes[0] = {cd::ModSource::macro1, *cd::modDestFor(cd::ParamId::mod1Speed), 0.5f, cd::MapCurve{}};
    routes[1] = {cd::ModSource::macro2, *cd::modDestFor(cd::ParamId::motion), 0.75f, cd::MapCurve{}};

    cd::Engine eng;
    eng.setParams(p);
    eng.setRoutes(routes);
    eng.prepare(48000.0, 256);

    std::vector<float> zero(256, 0.0f), outL(256), outR(256);
    cd::TransportState tr{};
    tr.bpm = 120.0;
    tr.ppq = 0.5; // 1/8 of a bar; at 2x speed (mod1Speed doubled by macro1) phase = 0.25 -> sin(pi/2) == 1.0!
    tr.playing = true;
    tr.hasPpq = true;
    cd::MidiState midi{};

    eng.process(zero.data(), zero.data(), outL.data(), outR.data(), 256, tr, midi);
    // At speed 2x (from macro1 -> mod1Speed), 0.5 quarters out of 4 quarters = phase 0.25 -> sine == 1.0,
    // scaled by modulated motion = 0.25 + 0.75 = 1.0 -> modOutputs[0] == 1.0!
    REQUIRE(eng.telemetry().modPhases[0] == Catch::Approx(0.25f).margin(0.02f));
    REQUIRE(eng.telemetry().modOutputs[0] == Catch::Approx(1.0f).margin(0.05f));
}

TEST_CASE(
    "Truth 7: Precision guardrails (1x Drive HF alignment, Mix-aware Delta, C1 Glue, bounded MagnetHarm, 4096 PeerBus)",
    "[engine][truth]") {
    constexpr double sr = 48000.0;

    // Drive dry/wet exact 1-sample phase alignment: zero comb-filter dip when blending Mix=50% at 12 kHz (1x & 2x)!
    for (int q : {0, 1}) {
        constexpr int N = 16384;
        const double testHz = (q == 0) ? 10000.0 : 15000.0;
        auto runGain = [&](float mixVal) {
            auto p = cleanBase(q);
            p[cd::ParamId::drive] = 0.5f;
            p[cd::ParamId::driveTone] = 0.5f; // neutral tilt
            p[cd::ParamId::mix] = mixVal;
            cd::Engine eng;
            eng.setParams(p);
            eng.prepare(sr, 256);

            std::vector<float> in(static_cast<std::size_t>(N)), outL(static_cast<std::size_t>(N)),
                outR(static_cast<std::size_t>(N));
            for (int i = 0; i < N; ++i)
                in[static_cast<std::size_t>(i)] =
                    static_cast<float>(0.08 * std::sin(cd::law::kTwoPi * testHz * i / sr));

            cd::TransportState tr{};
            cd::MidiState midi{};
            for (int off = 0; off < N; off += 256)
                eng.process(in.data() + off, in.data() + off, outL.data() + off, outR.data() + off, 256, tr, midi);
            return toneRms(outL, testHz, sr, 8192, N - 512) / toneRms(in, testHz, sr, 8192, N - 512);
        };
        const double gDry = runGain(0.0f);
        const double gWet = runGain(1.0f);
        const double gHalf = runGain(0.5f);
        // Exact phase alignment means |0.5*dry + 0.5*wet| == 0.5*(|dry| + |wet|) with zero phase cancellation!
        const double expectedHalf = 0.5 * (gDry + gWet);
        REQUIRE(gHalf == Catch::Approx(expectedHalf).margin(0.04));
    }

    // Honest Delta Listen scales accurately with Mix and nulls when Force = 0 even with Auto Makeup enabled!
    {
        constexpr int N = 16384;
        std::vector<float> mainSig(static_cast<std::size_t>(N)), keySig(static_cast<std::size_t>(N));
        for (int i = 0; i < N; ++i) {
            const double t = static_cast<double>(i) / sr;
            mainSig[static_cast<std::size_t>(i)] = static_cast<float>(0.25 * std::sin(cd::law::kTwoPi * 1200.0 * t));
            keySig[static_cast<std::size_t>(i)] = static_cast<float>(0.45 * std::sin(cd::law::kTwoPi * 1200.0 * t));
        }

        auto runDelta = [&](float forceVal, float mixVal) {
            auto p = cleanBase(0);
            p[cd::ParamId::force] = forceVal;
            p[cd::ParamId::mix] = mixVal;
            p[cd::ParamId::autoGain] = 0.7f;
            p[cd::ParamId::deltaListen] = 1.0f;
            p[cd::ParamId::duckFloorDb] = -24.0f;
            p[cd::ParamId::sensitivity] = 6.0f;
            p[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::sidechain);

            cd::Engine eng;
            eng.setParams(p);
            eng.prepare(sr, 256);
            std::vector<float> outL(static_cast<std::size_t>(N)), outR(static_cast<std::size_t>(N));
            cd::TransportState tr{};
            cd::MidiState midi{};
            for (int off = 0; off < N; off += 256)
                eng.process(mainSig.data() + off, mainSig.data() + off, outL.data() + off, outR.data() + off, 256, tr,
                            midi, keySig.data() + off, keySig.data() + off);
            return toneRms(outL, 1200.0, sr, 8192, N - 1024);
        };

        const double dFull = runDelta(-1.0f, 1.0f);
        const double dHalf = runDelta(-1.0f, 0.5f);
        const double dNull = runDelta(0.0f, 0.5f);
        REQUIRE(toDb(dHalf / std::max(dFull, 1.0e-12)) == Catch::Approx(-6.02).margin(0.35));
        REQUIRE(toDb(dNull / std::max(dFull, 1.0e-12)) < -85.0);
    }

    // Continuous C1 Body Glue across threshold produces zero step click.
    {
        constexpr int N = 16384;
        auto p = cleanBase(0);
        p[cd::ParamId::bodyGlue] = 1.0f;
        cd::Engine eng;
        eng.setParams(p);
        eng.prepare(sr, 256);

        std::vector<float> in(static_cast<std::size_t>(N)), outL(static_cast<std::size_t>(N)),
            outR(static_cast<std::size_t>(N));
        for (int i = 0; i < N; ++i) {
            const double env = 0.05 + 0.45 * (static_cast<double>(i) / static_cast<double>(N));
            in[static_cast<std::size_t>(i)] = static_cast<float>(env * std::sin(cd::law::kTwoPi * 300.0 * i / sr));
        }

        cd::TransportState tr{};
        cd::MidiState midi{};
        for (int off = 0; off < N; off += 256)
            eng.process(in.data() + off, in.data() + off, outL.data() + off, outR.data() + off, 256, tr, midi);

        float maxStep = 0.0f;
        for (int i = 4096; i < N; ++i)
            maxStep =
                std::max(maxStep, std::abs(outL[static_cast<std::size_t>(i)] - outL[static_cast<std::size_t>(i - 1)]));
        REQUIRE(maxStep < 0.06f);
    }

    // Bounded magnetHarm on quiet Main (-70 dBFS) + loud Key (-6 dBFS): zero noise-floor explosion!
    {
        constexpr int N = 16384;
        auto p = cleanBase(0);
        p[cd::ParamId::force] = 1.0f;
        p[cd::ParamId::magnetHarm] = 1.0f;
        p[cd::ParamId::attractCeilDb] = 12.0f;
        p[cd::ParamId::sensitivity] = 12.0f;
        p[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::sidechain);

        cd::Engine eng;
        eng.setParams(p);
        eng.prepare(sr, 256);

        std::vector<float> mainSig(static_cast<std::size_t>(N)), keySig(static_cast<std::size_t>(N));
        for (int i = 0; i < N; ++i) {
            const double t = static_cast<double>(i) / sr;
            mainSig[static_cast<std::size_t>(i)] = static_cast<float>(3.16e-4 * std::sin(cd::law::kTwoPi * 1000.0 * t));
            keySig[static_cast<std::size_t>(i)] = static_cast<float>(0.50 * std::sin(cd::law::kTwoPi * 1000.0 * t));
        }

        std::vector<float> outL(static_cast<std::size_t>(N)), outR(static_cast<std::size_t>(N));
        cd::TransportState tr{};
        cd::MidiState midi{};
        for (int off = 0; off < N; off += 256)
            eng.process(mainSig.data() + off, mainSig.data() + off, outL.data() + off, outR.data() + off, 256, tr, midi,
                        keySig.data() + off, keySig.data() + off);

        float peak = 0.0f;
        for (int i = 6000; i < N; ++i)
            peak = std::max(peak, std::abs(outL[static_cast<std::size_t>(i)]));
        REQUIRE(peak < 0.005f);
    }

    // Large 4096-sample host block on Peer Field Bus transfers continuously without stale dropout!
    {
        cd::FieldBusRegistry::instance().resetAll();
        constexpr int block = 4096;
        constexpr int total = 4 * block;

        auto pSender = cleanBase(0);
        pSender[cd::ParamId::peerRole] = static_cast<float>(cd::PeerRole::kick);
        pSender[cd::ParamId::peerSendBus] = static_cast<float>(cd::PeerSendBus::peer2);

        auto pReceiver = cleanBase(0);
        pReceiver[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::peer2);
        pReceiver[cd::ParamId::force] = -1.0f;
        pReceiver[cd::ParamId::duckFloorDb] = -24.0f;
        pReceiver[cd::ParamId::sensitivity] = 6.0f;

        cd::Engine sender, receiver;
        sender.setParams(pSender);
        sender.prepare(sr, 256);
        receiver.setParams(pReceiver);
        receiver.prepare(sr, 256);

        std::vector<float> key(static_cast<std::size_t>(total)), mainSig(static_cast<std::size_t>(total));
        for (int i = 0; i < total; ++i) {
            const double t = static_cast<double>(i) / sr;
            key[static_cast<std::size_t>(i)] = static_cast<float>(0.45 * std::sin(cd::law::kTwoPi * 1200.0 * t));
            mainSig[static_cast<std::size_t>(i)] = static_cast<float>(0.30 * std::sin(cd::law::kTwoPi * 1200.0 * t));
        }

        std::vector<float> sOutL(static_cast<std::size_t>(total)), sOutR(static_cast<std::size_t>(total));
        std::vector<float> rOutL(static_cast<std::size_t>(total)), rOutR(static_cast<std::size_t>(total));
        cd::TransportState tr{};
        cd::MidiState midi{};

        for (int blk = 0; blk < total; blk += block) {
            // Simulate DAW running entire 4096-sample host buffer on Sender first, then entire 4096-sample buffer on
            // Receiver!
            for (int off = 0; off < block; off += 256)
                sender.process(key.data() + blk + off, key.data() + blk + off, sOutL.data() + blk + off,
                               sOutR.data() + blk + off, 256, tr, midi);
            for (int off = 0; off < block; off += 256)
                receiver.process(mainSig.data() + blk + off, mainSig.data() + blk + off, rOutL.data() + blk + off,
                                 rOutR.data() + blk + off, 256, tr, midi);
        }

        const double inR = toneRms(mainSig, 1200.0, sr, 8192, total - 1024);
        const double outR = toneRms(rOutL, 1200.0, sr, 8192, total - 1024);
        REQUIRE(toDb(outR / inR) < -10.0);
        REQUIRE(receiver.telemetry().peerActive[1]);
        cd::FieldBusRegistry::instance().resetAll();
    }

    // FieldBusSlot recovers immediately after bus reset (wp < readCursor) and enforces single-owner lease.
    {
        cd::FieldBusSlot slot;
        constexpr int n = 128;
        std::array<float, n> aL{}, aR{}, bL{}, bR{}, outL{}, outR{};
        aL.fill(0.75f);
        aR.fill(-0.75f);
        bL.fill(0.25f);
        bR.fill(-0.25f);

        std::uint64_t cursor = 0, hb = 0;
        int stale = 0;
        for (int i = 0; i < 10; ++i)
            slot.publishAudio(aL.data(), aR.data(), n, 1, 0.75f, 101);
        REQUIRE(slot.readAudio(outL.data(), outR.data(), n, cursor, hb, stale, 24000));
        REQUIRE(cursor > static_cast<std::uint64_t>(n));
        REQUIRE(outL[0] == Catch::Approx(0.75f));

        // Second sender cannot overwrite or double-speed the ring while sender 101 holds the lease.
        slot.publishAudio(bL.data(), bR.data(), n, 2, 0.25f, 202);
        REQUIRE_FALSE(slot.readAudio(outL.data(), outR.data(), n, cursor, hb, stale, 24000));

        // Bus reset drops writePos_ back to 0 below the reader's old cursor; reader must resync immediately.
        slot.reset();
        slot.publishAudio(bL.data(), bR.data(), n, 2, 0.25f, 202);
        REQUIRE(slot.readAudio(outL.data(), outR.data(), n, cursor, hb, stale, 24000));
        CHECK(outL[0] == Catch::Approx(0.25f));
        CHECK(outR[0] == Catch::Approx(-0.25f));

        // Explicit owner release allows another sender to take over cleanly.
        slot.releaseOwner(202);
        slot.publishAudio(aL.data(), aR.data(), n, 1, 0.75f, 101);
        REQUIRE(slot.readAudio(outL.data(), outR.data(), n, cursor, hb, stale, 24000));
        CHECK(outL[0] == Catch::Approx(0.75f));
    }
}
