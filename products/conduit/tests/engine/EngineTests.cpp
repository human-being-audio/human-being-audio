// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cd/engine.h"

#include <hba/dsp/limiter.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace {

cd::Params unityParams(int quality = 1) {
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

double rmsDb(const std::vector<float>& a, int start, int end) {
    double acc = 0.0;
    const int n = std::max(1, end - start);
    for (int i = start; i < end; ++i) {
        const double v = static_cast<double>(a[static_cast<std::size_t>(i)]);
        acc += v * v;
    }
    return 20.0 * std::log10(std::max(std::sqrt(acc / static_cast<double>(n)), 1.0e-12));
}

} // namespace

TEST_CASE("Conduit engine produces strict silence on silent input", "[engine]") {
    cd::Engine eng;
    eng.setParams(cd::Params::defaults());
    eng.prepare(48000.0, 512);

    std::vector<float> zero(512, 0.0f), outL(512, 1.0f), outR(512, 1.0f);
    cd::TransportState tr{};
    cd::MidiState midi{};
    for (int b = 0; b < 16; ++b) {
        eng.process(zero.data(), zero.data(), outL.data(), outR.data(), 512, tr, midi, zero.data(), zero.data());
        for (int i = 0; i < 512; ++i) {
            REQUIRE(std::isfinite(outL[static_cast<std::size_t>(i)]));
            REQUIRE(std::abs(outL[static_cast<std::size_t>(i)]) < 1.0e-6f);
            REQUIRE(std::abs(outR[static_cast<std::size_t>(i)]) < 1.0e-6f);
        }
    }
    REQUIRE(eng.telemetry().gainReductionDb >= 0.0f);
}

TEST_CASE("Conduit unity STFT reconstruction and Mix=0% / Mix=50% null across sample rates and quality modes",
          "[engine]") {
    for (double sr : {44100.0, 48000.0, 96000.0}) {
        for (int q : {0, 1, 2}) {
            auto p = unityParams(q);
            cd::Engine engWet, engDry, engHalf;
            engWet.setParams(p);
            engWet.prepare(sr, 256);

            auto pDry = p;
            pDry[cd::ParamId::mix] = 0.0f;
            engDry.setParams(pDry);
            engDry.prepare(sr, 256);

            auto pHalf = p;
            pHalf[cd::ParamId::mix] = 0.5f;
            engHalf.setParams(pHalf);
            engHalf.prepare(sr, 256);

            const int N = 16384;
            std::vector<float> inL(static_cast<std::size_t>(N)), inR(static_cast<std::size_t>(N));
            for (int i = 0; i < N; ++i) {
                const double t = static_cast<double>(i) / sr;
                inL[static_cast<std::size_t>(i)] = static_cast<float>(0.35 * std::sin(2.0 * cd::law::kPi * 105.0 * t) +
                                                                      0.25 * std::sin(2.0 * cd::law::kPi * 880.0 * t) +
                                                                      0.15 * std::sin(2.0 * cd::law::kPi * 4200.0 * t));
                inR[static_cast<std::size_t>(i)] =
                    static_cast<float>(0.35 * std::sin(2.0 * cd::law::kPi * 105.0 * t + 0.4) +
                                       0.25 * std::sin(2.0 * cd::law::kPi * 1320.0 * t) +
                                       0.15 * std::sin(2.0 * cd::law::kPi * 5100.0 * t));
            }

            std::vector<float> wetL(static_cast<std::size_t>(N)), wetR(static_cast<std::size_t>(N));
            std::vector<float> dryL(static_cast<std::size_t>(N)), dryR(static_cast<std::size_t>(N));
            std::vector<float> halfL(static_cast<std::size_t>(N)), halfR(static_cast<std::size_t>(N));

            cd::TransportState tr{};
            cd::MidiState midi{};
            for (int off = 0; off < N; off += 256) {
                engWet.process(inL.data() + off, inR.data() + off, wetL.data() + off, wetR.data() + off, 256, tr, midi);
                engDry.process(inL.data() + off, inR.data() + off, dryL.data() + off, dryR.data() + off, 256, tr, midi);
                engHalf.process(inL.data() + off, inR.data() + off, halfL.data() + off, halfR.data() + off, 256, tr,
                                midi);
            }

            // Wet vs Dry (both pass exact stftSize + Lr4Allpass + HIIR OS) must null < -95 dB!
            std::vector<float> diffWetDry(static_cast<std::size_t>(N));
            std::vector<float> diffHalfDry(static_cast<std::size_t>(N));
            for (int i = 0; i < N; ++i) {
                diffWetDry[static_cast<std::size_t>(i)] =
                    wetL[static_cast<std::size_t>(i)] - dryL[static_cast<std::size_t>(i)];
                diffHalfDry[static_cast<std::size_t>(i)] =
                    halfL[static_cast<std::size_t>(i)] - dryL[static_cast<std::size_t>(i)];
            }
            const double nullWetDb = rmsDb(diffWetDry, 6144, N) - rmsDb(dryL, 6144, N);
            const double nullHalfDb = rmsDb(diffHalfDry, 6144, N) - rmsDb(dryL, 6144, N);
            REQUIRE(nullWetDb < -95.0);
            REQUIRE(nullHalfDb < -95.0);
        }
    }
}

TEST_CASE("Conduit engine is block-size invariant and NaN/Inf resilient", "[engine]") {
    auto p = cd::Params::defaults();
    p[cd::ParamId::auditionScene] = static_cast<float>(cd::AuditionScene::kickSub);
    p[cd::ParamId::quality] = 0.0f;

    auto runWithBlock = [&](int blk) {
        cd::Engine eng;
        eng.setParams(p);
        eng.prepare(48000.0, blk);
        const int total = 8192;
        std::vector<float> zero(static_cast<std::size_t>(total), 0.0f);
        std::vector<float> outL(static_cast<std::size_t>(total), 0.0f);
        std::vector<float> outR(static_cast<std::size_t>(total), 0.0f);
        for (int off = 0; off < total; off += blk) {
            const int n = std::min(blk, total - off);
            cd::TransportState tr{};
            tr.bpm = 128.0;
            tr.ppq = static_cast<double>(off) * (128.0 / 60.0) / 48000.0;
            tr.playing = true;
            tr.hasPpq = true;
            cd::MidiState midi{};
            eng.process(zero.data() + off, zero.data() + off, outL.data() + off, outR.data() + off, n, tr, midi);
        }
        return outL;
    };

    const auto a = runWithBlock(64);
    const auto b = runWithBlock(512);
    double maxDiff = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
        maxDiff = std::max(maxDiff, std::abs(static_cast<double>(a[i] - b[i])));
    REQUIRE(maxDiff < 1.0e-2);

    // NaN/Inf poison resilience.
    cd::Engine eng;
    eng.setParams(cd::Params::defaults());
    eng.prepare(48000.0, 256);
    std::vector<float> bad(256, 0.0f), outL(256, 0.0f), outR(256, 0.0f);
    bad[10] = std::numeric_limits<float>::quiet_NaN();
    bad[20] = std::numeric_limits<float>::infinity();
    bad[30] = -std::numeric_limits<float>::infinity();
    cd::TransportState tr{};
    cd::MidiState midi{};
    eng.process(bad.data(), bad.data(), outL.data(), outR.data(), 256, tr, midi, bad.data(), bad.data());
    for (float v : outL)
        REQUIRE(std::isfinite(v));
    for (float v : outR)
        REQUIRE(std::isfinite(v));
}

TEST_CASE("Conduit True-Peak Limiter enforces ceiling and paired Audition scenes render cleanly", "[engine]") {
    for (auto scene : {cd::AuditionScene::kickSub, cd::AuditionScene::vocalPad, cd::AuditionScene::snareSynth,
                       cd::AuditionScene::breakReese}) {
        auto p = cd::Params::defaults();
        p[cd::ParamId::outputGain] = 8.0f;
        p[cd::ParamId::limit] = 1.0f;
        p[cd::ParamId::ceiling] = -1.0f;

        const auto res =
            cd::renderAudition(p, cd::defaultRoutes(), cd::defaultModCurves(), scene, 48000.0, 136.0, 1, 0, true);
        REQUIRE(!res.left.empty());
        REQUIRE(res.left.size() == res.right.size());
        std::vector<float> interleaved(res.left.size() * 2);
        for (std::size_t i = 0; i < res.left.size(); ++i) {
            REQUIRE(std::isfinite(res.left[i]));
            REQUIRE(std::isfinite(res.right[i]));
            interleaved[2 * i] = res.left[i];
            interleaved[2 * i + 1] = res.right[i];
        }
        const double tp = hba::dsp::stereoTruePeak(interleaved);
        const double tpDb = 20.0 * std::log10(std::max(tp, 1.0e-9));
        REQUIRE(tpDb < -0.6);
        REQUIRE(rmsDb(res.left, 0, static_cast<int>(res.left.size())) > -32.0);
    }

    // Cancellation callback aborts cleanly.
    const auto cancelled =
        cd::renderAudition(cd::Params::defaults(), cd::defaultRoutes(), cd::defaultModCurves(),
                           cd::AuditionScene::kickSub, 48000.0, 128.0, 2, 0, false, [] { return true; });
    REQUIRE(cancelled.left.empty());
}
