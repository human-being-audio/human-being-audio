// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cd/engine.h"
#include "cd/preset.h"

#include <hba/core/preset_canon.h>
#include <hba/core/test/sweep.h>
#include <hba/dsp/limiter.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <limits>
#include <set>
#include <string>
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

// A steady stereo tone through a control that changes at every segment, as a host would change it between blocks,
// against the same tone with the control left alone.
struct Switching {
    float largestStep = 0.0f, steadyStep = 0.0f; // the largest jump from one sample to the next, in either channel
    float settledError = 0.0f; // from what the control plays when left alone, over the last quarter of each segment
};

Switching playSwitching(const cd::Params& base, cd::ParamId control, const std::vector<int>& sequence, double hz) {
    constexpr double sr = 48000.0;
    constexpr int block = 64, segment = 131 * block; // not a whole number of cycles, so each change meets a new phase
    const int total = segment * static_cast<int>(sequence.size());
    std::vector<float> inL, inR;
    for (int i = 0; i < total; ++i) {
        const double turn = 2.0 * hba::dsp::kPi * hz * static_cast<double>(i) / sr;
        inL.push_back(static_cast<float>(0.25 * std::sin(turn)));
        inR.push_back(static_cast<float>(-0.15 * std::sin(turn)));
    }
    const auto play = [&](const auto& choiceAt) {
        auto p = base;
        p[control] = static_cast<float>(choiceAt(0));
        cd::Engine eng;
        eng.setParams(p);
        eng.setRoutes(cd::ModRoutes{});
        eng.prepare(sr, block);
        std::array<std::vector<float>, 2> out{std::vector<float>(inL.size()), std::vector<float>(inL.size())};
        for (int at = 0; at < total; at += block) {
            p[control] = static_cast<float>(choiceAt(at / segment));
            eng.setParams(p);
            eng.process(inL.data() + at, inR.data() + at, out[0].data() + at, out[1].data() + at, block, {}, {});
        }
        return out;
    };
    // Past the latency, where the tone comes in from silence.
    const auto largest = [&](const auto& out) {
        float step = 0.0f;
        for (const auto& channel : out)
            for (std::size_t i = segment / 2; i < channel.size(); ++i)
                step = std::max(step, std::abs(channel[i] - channel[i - 1]));
        return step;
    };

    const auto switched = play([&](int at) { return sequence[static_cast<std::size_t>(at)]; });
    Switching result{.largestStep = largest(switched)};
    for (const int choice : std::set<int>(sequence.begin(), sequence.end())) {
        const auto alone = play([choice](int) { return choice; });
        result.steadyStep = std::max(result.steadyStep, largest(alone));
        for (std::size_t s = 1; s < sequence.size(); ++s)
            for (std::size_t c = 0; c < 2 && sequence[s] == choice; ++c)
                for (std::size_t i = (s + 1) * segment - segment / 4; i < (s + 1) * segment; ++i)
                    result.settledError = std::max(result.settledError, std::abs(switched[c][i] - alone[c][i]));
    }
    return result;
}

// Every change there is between four choices, each once.
const std::vector<int> kEveryChangeOfFour{0, 1, 2, 3, 0, 2, 1, 3, 1, 0, 3, 2, 0};

// The two channels are at most 0.25 loud, so a fade between two of them, however out of step, over 8 ms adds no more.
constexpr float kFadeStep = 2.0f * 0.25f / (0.008f * 48000.0f);

} // namespace

TEST_CASE("Phase Weld engine produces strict silence on silent input", "[engine]") {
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

TEST_CASE("Phase Weld unity STFT reconstruction and Mix=0% / Mix=50% null across sample rates and quality modes",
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

TEST_CASE("Phase Weld applies each STN trim on the first active hop, including history gathered while idle",
          "[engine][stn]") {
    for (int quality : {0, 1}) {
        CAPTURE(quality);
        const auto neutral = unityParams(quality);
        const int hop = cd::stftSizeFor(neutral, 48000.0) / 4;
        const auto n = static_cast<std::size_t>(hop);
        std::vector<float> tone(n), pulse(n), silence(n), left(n), right(n);
        pulse[n / 2] = 0.5f;
        for (std::size_t i = 0; i < n; ++i)
            tone[i] = static_cast<float>(0.25 * std::sin(2.0 * cd::law::kPi * static_cast<double>(i) / 16.0));

        const auto firstGain = [&](const std::vector<float>& input, int warmHops, int period) {
            cd::Engine eng;
            eng.setRoutes({});
            eng.setParams(neutral);
            eng.prepare(48000.0, hop);
            const auto play = [&](const std::vector<float>& block) {
                eng.process(block.data(), block.data(), left.data(), right.data(), hop, {}, {});
            };
            for (int h = 0; h < warmHops; ++h)
                play(h % period == 0 ? input : silence);
            auto trimmed = neutral;
            trimmed[cd::ParamId::sineGain] = -6.0f;
            trimmed[cd::ParamId::transGain] = 6.0f;
            trimmed[cd::ParamId::noiseGain] = -3.0f;
            eng.setParams(trimmed);
            play(input);
            // The 2700–3150 Hz band contains the 3 kHz tone. Its meter moves 35% per hop.
            return eng.telemetry().barkGainDb[15] / 0.35f;
        };

        // A lone pulse has zero time median. One per FFT window repeats the same four Hann
        // weights, so the ninth frame breaks the tie and both medians agree (the noise mask).
        REQUIRE(firstGain(pulse, 0, 4) == Catch::Approx(6.0f).margin(0.001f));
        REQUIRE(firstGain(pulse, 12, 4) == Catch::Approx(-3.0f).margin(0.001f));
        REQUIRE(firstGain(tone, 12, 1) == Catch::Approx(-6.0f).margin(0.001f));
    }
}

TEST_CASE("Phase Weld engine is block-size invariant and NaN/Inf resilient", "[engine]") {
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
            tr.bpm = 87.890625; // 2^-15 of a beat a sample, so no block's position is rounded
            tr.ppq = static_cast<double>(off) * (tr.bpm / 60.0) / 48000.0;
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
    REQUIRE(maxDiff < 1.0e-6);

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

TEST_CASE("Phase Weld True-Peak Limiter enforces ceiling and paired Audition scenes render cleanly", "[engine]") {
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

namespace {

// A full-scale cosine at `hz` that stops on its peak, so the step into silence excites every ring as well.
std::vector<float> cosineBurst(double hz, double sr, double seconds) {
    const auto n = static_cast<std::size_t>(seconds * sr);
    std::vector<float> out(n);
    for (std::size_t i = 0; i < n; ++i)
        out[i] = static_cast<float>(std::cos(2.0 * 3.14159265358979323846 * hz * static_cast<double>(n - 1 - i) / sr));
    return out;
}

// Seconds from the end of `excite`, played into the main input and the sidechain key alike after a pre-roll of
// silence that lets every smoother settle, to the last output sample above -90 dBFS.
double tailAfter(cd::Engine& eng, const std::vector<float>& excite, double sr, double renderSeconds) {
    constexpr int kBlk = 256;
    const int preRoll = static_cast<int>(0.5 * sr);
    const int end = preRoll + static_cast<int>(excite.size());
    const int total = end + static_cast<int>(renderSeconds * sr);
    const float threshold = static_cast<float>(std::pow(10.0, -90.0 / 20.0));
    std::vector<float> in(kBlk), outL(kBlk), outR(kBlk);
    cd::TransportState tr{};
    cd::MidiState midi{};
    int lastLoud = end - 1;
    for (int off = 0; off < total; off += kBlk) {
        for (int i = 0; i < kBlk; ++i) {
            const int n = off + i - preRoll;
            in[static_cast<std::size_t>(i)] =
                n >= 0 && n < static_cast<int>(excite.size()) ? excite[static_cast<std::size_t>(n)] : 0.0f;
        }
        eng.process(in.data(), in.data(), outL.data(), outR.data(), kBlk, tr, midi, in.data(), in.data());
        for (int i = 0; i < kBlk; ++i) {
            const auto iu = static_cast<std::size_t>(i);
            if (std::max(std::abs(outL[iu]), std::abs(outR[iu])) > threshold)
                lastLoud = std::max(lastLoud, off + i);
        }
    }
    return static_cast<double>(lastLoud - end + 1) / sr;
}

} // namespace

TEST_CASE("Phase Weld's reported tail covers what rings to -90 dBFS once the input and key fall silent",
          "[engine][tail]") {
    constexpr double kSr = 44100.0; // the lowest rate makes the latency longest
    const cd::ModRoutes noRoutes{};
    struct Case {
        const char* name;
        double burstHz; // 0: a full-scale impulse
        cd::FilterMode filter;
        float filterHz;
        float filterRes;
        float subLock;
        float subPhaseDeg;
        float subGain;
    };
    for (const Case c :
         {Case{"an impulse with the filter open", 0.0, cd::FilterMode::lowpass, 18000.0f, 0.08f, 0.65f, 0.0f, 0.0f},
          Case{"25 Hz into the lowpass at its floor, fully resonant", 25.0, cd::FilterMode::lowpass, 25.0f, 0.90f,
               0.65f, 0.0f, 0.0f},
          Case{"25 Hz into the bandpass at its floor, fully resonant", 25.0, cd::FilterMode::bandpass, 25.0f, 0.90f,
               0.65f, 0.0f, 0.0f},
          Case{"the servo's lowest all-pass pole, locked, trimmed 90 degrees, sub +12 dB", 5.5492,
               cd::FilterMode::lowpass, 18000.0f, 0.08f, 1.0f, 90.0f, 12.0f}}) {
        auto p = cd::Params::defaults();
        p[cd::ParamId::filterMode] = static_cast<float>(c.filter);
        p[cd::ParamId::filterHz] = c.filterHz;
        p[cd::ParamId::filterRes] = c.filterRes;
        p[cd::ParamId::subLock] = c.subLock;
        p[cd::ParamId::subPhaseDeg] = c.subPhaseDeg;
        p[cd::ParamId::subGain] = c.subGain;
        p[cd::ParamId::subFreq] = 40.0f;
        p[cd::ParamId::outputGain] = 12.0f;
        p[cd::ParamId::limit] = 0.0f;
        cd::Engine eng;
        eng.setParams(p);
        eng.setRoutes(noRoutes);
        eng.prepare(kSr, 256);
        const double reported = eng.tailSeconds(p, noRoutes);
        REQUIRE(std::isfinite(reported));
        const auto excite = c.burstHz > 0.0 ? cosineBurst(c.burstHz, kSr, 1.0) : std::vector<float>{1.0f};
        const double measured = tailAfter(eng, excite, kSr, reported + 1.0);
        INFO(c.name << ": the output rings for " << measured << " s; getTailLengthSeconds() reports " << reported
                    << " s. Engine::tailSeconds must cover every ring the chain has, at its gains");
        CHECK(measured <= reported);
    }
}

TEST_CASE("Phase Weld's tail follows the routes and is infinite where Phase Weld sounds on its own", "[engine][tail]") {
    const cd::ModRoutes noRoutes{};
    cd::Engine eng;
    eng.prepare(48000.0, 256);
    auto p = cd::Params::defaults();
    p[cd::ParamId::filterHz] = 25.0f;
    p[cd::ParamId::filterRes] = 0.0f;
    const double still = eng.tailSeconds(p, noRoutes);
    CHECK(std::isfinite(still));

    cd::ModRoutes resonance{};
    resonance[0] = cd::ModRoute{cd::ModSource::macro1, *cd::modDestFor(cd::ParamId::filterRes), 1.0f, {}};
    auto resonant = p;
    resonant[cd::ParamId::filterRes] = 0.90f;
    INFO("A route that can raise the resonance lengthens the tail as far as the resonance itself does");
    CHECK(eng.tailSeconds(p, resonance) == Catch::Approx(eng.tailSeconds(resonant, noRoutes)));
    CHECK(eng.tailSeconds(p, resonance) > still + 1.0);

    auto auditioning = p;
    auditioning[cd::ParamId::auditionScene] = static_cast<float>(cd::AuditionScene::kickSub);
    CHECK(std::isinf(eng.tailSeconds(auditioning, noRoutes)));
    auto monitoringPeer = p;
    monitoringPeer[cd::ParamId::monitorTrigger] = 1.0f;
    monitoringPeer[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::peer1);
    CHECK(std::isinf(eng.tailSeconds(monitoringPeer, noRoutes)));
    monitoringPeer[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::sidechain);
    CHECK(std::isfinite(eng.tailSeconds(monitoringPeer, noRoutes)));
}

TEST_CASE("Sync modulators advance on internalBeat when host PPQ is valid but transport is stopped", "[engine]") {
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 512;
    cd::Engine eng;
    auto p = cd::Params::defaults();
    p[cd::ParamId::motion] = 1.0f;
    p[cd::modParam(0, cd::ModField::mode)] = static_cast<float>(cd::ModMode::sync);
    p[cd::modParam(0, cd::ModField::depth)] = 1.0f;
    p[cd::modParam(0, cd::ModField::rate)] = 2.0f; // 1 bar
    eng.setParams(p);
    eng.prepare(kSr, kBlock);

    std::array<float, kBlock> zeros{}, outL{}, outR{};
    cd::TransportState stopped{};
    stopped.bpm = 120.0;
    stopped.ppq = 4.0;
    stopped.hasPpq = true;
    stopped.playing = false;

    eng.process(zeros.data(), zeros.data(), outL.data(), outR.data(), kBlock, stopped, {});
    const double clock0 = eng.telemetry().modClocks[0];
    const float phase0 = eng.telemetry().modPhases[0];

    for (int b = 0; b < 16; ++b)
        eng.process(zeros.data(), zeros.data(), outL.data(), outR.data(), kBlock, stopped, {});

    const double clock1 = eng.telemetry().modClocks[0];
    const float phase1 = eng.telemetry().modPhases[0];
    CHECK(clock1 > clock0 + 0.3);
    CHECK(phase1 != Catch::Approx(phase0).margin(0.01f));
}

TEST_CASE("Filter Mode changes without a click, whichever filters it changes between", "[engine][switch]") {
    auto p = unityParams(0);
    p[cd::ParamId::filterHz] = 300.0f;
    p[cd::ParamId::filterRes] = 0.3f;
    for (const double hz : {55.0, 110.0, 440.0}) {
        const auto heard = playSwitching(p, cd::ParamId::filterMode, kEveryChangeOfFour, hz);
        INFO(hz << " Hz: largest step " << heard.largestStep << ", steady " << heard.steadyStep << ", settles within "
                << heard.settledError);
        CHECK(heard.largestStep < heard.steadyStep + 1.5f * kFadeStep);
        CHECK(heard.settledError < 1.0e-4f);
    }
}

TEST_CASE("Toggling Monitor Key off -> on -> off gates HIIR key path cleanly without clicks", "[engine]") {
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 256;
    cd::Engine eng;
    auto p = cd::Params::defaults();
    p[cd::ParamId::quality] = 2.0f; // 4x oversampling
    p[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::sidechain);
    p[cd::ParamId::monitorTrigger] = 0.0f;
    p[cd::ParamId::limit] = 0.0f;
    p[cd::ParamId::outputGain] = 0.0f;
    p[cd::ParamId::filterHz] = 20000.0f;
    eng.setParams(p);
    eng.prepare(kSr, kBlock);

    std::array<float, kBlock> zeros{}, scL{}, scR{}, outL{}, outR{};
    const auto fillKey = [&](int startSample) {
        for (int i = 0; i < kBlock; ++i) {
            const float s = static_cast<float>(
                0.5 * std::sin(2.0 * 3.14159265358979323846 * 200.0 * static_cast<double>(startSample + i) / kSr));
            scL[static_cast<std::size_t>(i)] = s;
            scR[static_cast<std::size_t>(i)] = s;
        }
    };

    // Prime STFT/delay lines with Monitor Key OFF: output must stay silent.
    int samplePos = 0;
    float offPeak = 0.0f;
    for (int b = 0; b < 20; ++b) {
        fillKey(samplePos);
        eng.process(zeros.data(), zeros.data(), outL.data(), outR.data(), kBlock, {}, {}, scL.data(), scR.data());
        samplePos += kBlock;
        for (float v : outL)
            offPeak = std::max(offPeak, std::abs(v));
    }
    CHECK(offPeak < 1.0e-5f);

    // Toggle Monitor Key ON: output must fade in without a step discontinuity and reach ~0.65 * 0.5.
    p[cd::ParamId::monitorTrigger] = 1.0f;
    eng.setParams(p);
    float prev = 0.0f;
    float maxDeltaOn = 0.0f;
    float onPeak = 0.0f;
    for (int b = 0; b < 16; ++b) {
        fillKey(samplePos);
        eng.process(zeros.data(), zeros.data(), outL.data(), outR.data(), kBlock, {}, {}, scL.data(), scR.data());
        samplePos += kBlock;
        for (float v : outL) {
            REQUIRE(std::isfinite(v));
            maxDeltaOn = std::max(maxDeltaOn, std::abs(v - prev));
            prev = v;
            if (b >= 12)
                onPeak = std::max(onPeak, std::abs(v));
        }
    }
    // A 200 Hz sine at amplitude 0.325 has max sample delta ~0.0085; an unsmoothed jump would be ~0.325.
    CHECK(maxDeltaOn < 0.05f);
    CHECK(onPeak == Catch::Approx(0.65f * 0.5f).margin(0.05f));

    // Toggle Monitor Key back OFF: fades smoothly back to silence.
    p[cd::ParamId::monitorTrigger] = 0.0f;
    eng.setParams(p);
    float maxDeltaOff = 0.0f;
    float settledOffPeak = 0.0f;
    for (int b = 0; b < 32; ++b) {
        fillKey(samplePos);
        eng.process(zeros.data(), zeros.data(), outL.data(), outR.data(), kBlock, {}, {}, scL.data(), scR.data());
        samplePos += kBlock;
        for (float v : outL) {
            REQUIRE(std::isfinite(v));
            maxDeltaOff = std::max(maxDeltaOff, std::abs(v - prev));
            prev = v;
            if (b >= 28)
                settledOffPeak = std::max(settledOffPeak, std::abs(v));
        }
    }
    CHECK(maxDeltaOff < 0.05f);
    CHECK(settledOffPeak < 1.0e-5f);
}

namespace {

constexpr int kPeerBlock = 512;

// One Phase Weld sends a track on Peer 1 and another takes it as its Key and passes that through.
struct PeerPair {
    PeerPair() {
        cd::FieldBusRegistry::instance().resetAll();
        auto sends = unityParams();
        sends[cd::ParamId::peerSendBus] = static_cast<float>(cd::PeerSendBus::peer1);
        sender.setParams(sends);
        sender.prepare(48000.0, kPeerBlock);
        receives[cd::ParamId::triggerSource] = static_cast<float>(cd::TriggerSource::peer1);
        receives[cd::ParamId::monitorTrigger] = 1.0f;
        receiver.setParams(receives);
        receiver.prepare(48000.0, kPeerBlock);
    }
    ~PeerPair() { cd::FieldBusRegistry::instance().resetAll(); }

    void set(cd::ParamId id, int choice) {
        receives[id] = static_cast<float>(choice);
        receiver.setParams(receives);
    }

    void play(int blocks, bool receiving = true) {
        for (int b = 0; b < blocks; ++b)
            block(0.0f, receiving);
    }

    // How late, in ms, the receiver plays a click the sender has just sent, its own latency taken off.
    double lateMs() {
        float peak = 0.0f;
        int at = -1;
        for (int b = 0; b < 60; ++b) {
            block(b == 0 ? 1.0f : 0.0f, true);
            for (int i = 0; i < kPeerBlock; ++i)
                if (const float x = std::abs(left[static_cast<std::size_t>(i)]); x > peak) {
                    peak = x;
                    at = b * kPeerBlock + i;
                }
        }
        CHECK(peak > 0.1f);
        return (at - receiver.latencySamples()) / 48.0;
    }

    cd::Engine sender, receiver;

  private:
    void block(float click, bool receiving) {
        std::vector<float> in(kPeerBlock, 0.0f);
        const std::vector<float> silence(kPeerBlock, 0.0f);
        in[0] = click;
        sender.process(in.data(), in.data(), left.data(), right.data(), kPeerBlock, {}, {});
        if (receiving)
            receiver.process(silence.data(), silence.data(), left.data(), right.data(), kPeerBlock, {}, {});
    }

    cd::Params receives = unityParams();
    std::vector<float> left = std::vector<float>(kPeerBlock), right = std::vector<float>(kPeerBlock);
};

} // namespace

TEST_CASE("A Peer Key is on time again after its reader stops for a while", "[engine][peer]") {
    PeerPair pair;
    pair.play(100);
    // A sender's own bus shows as live to it too, which the editor's Link button has to pass over.
    CHECK(pair.sender.telemetry().peerActive[0]);
    CHECK(pair.lateMs() < 0.1);
    for (const int blocks : {1, 5, 10, 15, 40}) {
        INFO(blocks << " blocks not read");
        // The plug-in's bypass plays no engine and clears its audio on the way back.
        pair.play(blocks, false);
        pair.receiver.clearAudio();
        pair.play(100);
        CHECK(pair.lateMs() < 0.1);

        pair.set(cd::ParamId::triggerSource, static_cast<int>(cd::TriggerSource::sidechain));
        pair.play(blocks);
        pair.set(cd::ParamId::triggerSource, static_cast<int>(cd::TriggerSource::peer1));
        pair.play(100);
        CHECK(pair.lateMs() < 0.1);

        pair.set(cd::ParamId::triggerSource, static_cast<int>(cd::TriggerSource::peer2));
        pair.play(blocks);
        pair.set(cd::ParamId::triggerSource, static_cast<int>(cd::TriggerSource::peer1));
        pair.play(100);
        CHECK(pair.lateMs() < 0.1);

        // The Demo plays in the Key's place.
        pair.set(cd::ParamId::auditionScene, static_cast<int>(cd::AuditionScene::kickSub));
        pair.play(blocks);
        pair.set(cd::ParamId::auditionScene, static_cast<int>(cd::AuditionScene::off));
        pair.play(400);
        CHECK(pair.lateMs() < 0.1);
    }
}

TEST_CASE("A Peer Key is on time again after a host plays its reader nothing for a moment", "[engine][peer]") {
    PeerPair pair;
    pair.play(100);
    for (const int blocks : {2, 5, 10, 15, 40}) {
        INFO(blocks << " blocks not read");
        pair.play(blocks, false);
        pair.play(100);
        CHECK(pair.lateMs() < 0.1);
    }
}

TEST_CASE("A Peer Key plays nothing of a sender that has gone, however its reader starts", "[engine][peer]") {
    constexpr int kFrames = 512;
    std::vector<float> loud(kFrames), left(kFrames), right(kFrames);
    const std::vector<float> silence(kFrames, 0.0f);
    for (int i = 0; i < kFrames; ++i)
        loud[static_cast<std::size_t>(i)] = static_cast<float>(0.8 * std::sin(hba::dsp::kTwoPi * i / 64.0));

    enum class Start { reset, prepared, bypassed, bypassedAsItWent, tookUpTheBus };
    for (const auto start :
         {Start::reset, Start::prepared, Start::bypassed, Start::bypassedAsItWent, Start::tookUpTheBus}) {
        PeerPair pair;
        const auto play = [&](bool sends, bool receives) {
            if (sends)
                pair.sender.process(loud.data(), loud.data(), left.data(), right.data(), kFrames, {}, {});
            float peak = 0.0f;
            if (receives) {
                pair.receiver.process(silence.data(), silence.data(), left.data(), right.data(), kFrames, {}, {});
                for (const float x : left)
                    peak = std::max(peak, std::abs(x));
            }
            return peak;
        };
        if (start == Start::tookUpTheBus)
            pair.set(cd::ParamId::triggerSource, static_cast<int>(cd::TriggerSource::peer2));
        for (int b = 0; b < 100; ++b)
            play(true, start != Start::bypassedAsItWent);
        for (int b = 0; b < 300; ++b)
            play(false, start != Start::bypassedAsItWent);
        if (start == Start::reset)
            pair.receiver.reset();
        else if (start == Start::prepared)
            pair.receiver.prepare(48000.0, kFrames);
        else if (start == Start::bypassed || start == Start::bypassedAsItWent)
            pair.receiver.clearAudio();
        else
            pair.set(cd::ParamId::triggerSource, static_cast<int>(cd::TriggerSource::peer1));

        float peak = 0.0f;
        bool shown = false;
        for (int b = 0; b < 40; ++b) {
            peak = std::max(peak, play(false, true));
            shown = shown || pair.receiver.telemetry().peerActive[0];
        }
        INFO("start " << static_cast<int>(start));
        CHECK(peak < 1.0e-5f);
        CHECK_FALSE(shown);

        // It hears the sender again as soon as that plays.
        peak = 0.0f;
        for (int b = 0; b < 40; ++b)
            peak = std::max(peak, play(true, true));
        CHECK(peak > 0.1f);
        CHECK(pair.receiver.telemetry().peerActive[0]);
    }
}

TEST_CASE("A reader that has just started leaves a sender its bus until it has been quiet for half a second",
          "[engine][peer]") {
    constexpr int kFrames = 512;
    const std::vector<float> in(kFrames, 0.25f), silence(kFrames, 0.0f);
    std::vector<float> left(kFrames), right(kFrames);
    PeerPair pair;
    const auto& bus = cd::FieldBusRegistry::instance().bus(0);
    const auto wroteOnto = [&](cd::Engine& sender) {
        const auto before = bus.written();
        sender.process(in.data(), in.data(), left.data(), right.data(), kFrames, {}, {});
        return bus.written() > before;
    };
    auto sends = unityParams();
    sends[cd::ParamId::peerSendBus] = static_cast<float>(cd::PeerSendBus::peer1);
    cd::Engine other;
    other.setParams(sends);
    other.prepare(48000.0, kFrames);

    const auto read = [&](int blocks) {
        for (int b = 0; b < blocks; ++b)
            pair.receiver.process(silence.data(), silence.data(), left.data(), right.data(), kFrames, {}, {});
    };
    CHECK(wroteOnto(pair.sender));
    pair.receiver.reset();
    read(1);
    CHECK_FALSE(wroteOnto(other));
    CHECK(wroteOnto(pair.sender));

    // A sender that stopped before the reader started gives its bus up in the end.
    pair.receiver.reset();
    read(120);
    CHECK(wroteOnto(other));
}

TEST_CASE("A bounce rendered between two blocks of a track leaves the track its Peer Bus", "[engine][peer]") {
    constexpr int kFrames = 512;
    const std::vector<float> in(kFrames, 0.25f);
    std::vector<float> left(kFrames), right(kFrames);
    PeerPair pair;
    const auto& bus = cd::FieldBusRegistry::instance().bus(0);
    const auto wroteOnto = [&](cd::Engine& sender) {
        const auto before = bus.written();
        sender.process(in.data(), in.data(), left.data(), right.data(), kFrames, {}, {});
        return bus.written() > before;
    };
    auto sends = unityParams();
    sends[cd::ParamId::peerSendBus] = static_cast<float>(cd::PeerSendBus::peer1);
    cd::Engine other;
    other.setParams(sends);
    other.prepare(48000.0, kFrames);
    REQUIRE(wroteOnto(pair.sender));

    const auto written = bus.written();
    const auto bounce = cd::renderAudition(sends, cd::defaultRoutes(), cd::defaultModCurves(),
                                           cd::AuditionScene::kickSub, 48000.0, 172.0, 1);
    REQUIRE_FALSE(bounce.left.empty());
    cd::Engine offline(cd::EngineUse::offline);
    offline.setParams(sends);
    offline.prepare(48000.0, kFrames);
    for (int b = 0; b < 100; ++b)
        offline.process(in.data(), in.data(), left.data(), right.data(), kFrames, {}, {});
    CHECK_FALSE(offline.telemetry().peerActive[0]);
    CHECK(bus.written() == written);
    CHECK_FALSE(wroteOnto(other));
    CHECK(wroteOnto(pair.sender));
}

TEST_CASE("A Peer Key loses nothing of a sender that plays ahead in bursts or takes turns with its reader",
          "[engine][peer]") {
    constexpr int kFrames = 256;
    constexpr int kPeriod = 64;
    // Of a steady tone, how many periods of the last 400 blocks are missing where the sender plays `ahead` blocks at a
    // time and, every `turn`th time, only after its reader.
    const auto missing = [](int ahead, int turn) {
        PeerPair pair;
        std::vector<float> tone(kFrames), left(kFrames), right(kFrames);
        const std::vector<float> silence(kFrames, 0.0f);
        for (int i = 0; i < kFrames; ++i)
            tone[static_cast<std::size_t>(i)] = static_cast<float>(0.5 * std::sin(hba::dsp::kTwoPi * i / kPeriod));
        const auto send = [&] {
            for (int b = 0; b < ahead; ++b)
                pair.sender.process(tone.data(), tone.data(), left.data(), right.data(), kFrames, {}, {});
        };
        int holes = 0;
        for (int block = 0; block < 500; ++block) {
            const bool due = block % ahead == 0;
            const bool after = turn > 0 && (block / ahead) % turn == turn - 1;
            if (due && !after)
                send();
            pair.receiver.process(silence.data(), silence.data(), left.data(), right.data(), kFrames, {}, {});
            for (auto at = left.begin(); block >= 100 && at != left.end(); at += kPeriod)
                holes += std::all_of(at, at + kPeriod, [](float x) { return std::abs(x) < 0.1f; });
            if (due && after)
                send();
        }
        return holes;
    };
    CHECK(missing(1, 0) == 0);
    CHECK(missing(8, 0) == 0);
    CHECK(missing(24, 0) == 0);
    CHECK(missing(1, 40) == 0);
}

TEST_CASE("A note already let go in the block it starts in plays its envelope on from Sustain", "[engine][motion]") {
    auto p = cd::Params::defaults();
    p[cd::ParamId::mod1On] = 1.0f;
    p[cd::ParamId::mod1Mode] = static_cast<float>(cd::ModMode::oneShot);
    p[cd::ParamId::mod1Rate] = 7.0f; // a quarter note
    p[cd::ParamId::mod1Sustain] = 0.5f;
    cd::Engine engine;
    engine.setParams(p);
    engine.prepare(48000.0, 480);
    std::vector<float> in(480), left(480), right(480);
    // 10 ms a block at 120 BPM: 0.02 of the quarter note.
    const auto play = [&](bool noteOn, bool gate, int blocks = 1) {
        for (int b = 0; b < blocks; ++b)
            engine.process(in.data(), in.data(), left.data(), right.data(), 480, {.bpm = 120.0},
                           {.gate = gate, .noteOn = noteOn});
        return static_cast<double>(engine.telemetry().modPhases[0]);
    };
    CHECK(play(true, false) == Catch::Approx(0.52).margin(0.002));
    CHECK(play(false, false, 10) == Catch::Approx(0.72).margin(0.002));
    CHECK(play(false, false, 40) > 0.99);
    // Held, it stops at Sustain until it is let go.
    CHECK(play(true, true) == Catch::Approx(0.02).margin(0.002));
    CHECK(play(false, true, 60) == Catch::Approx(0.5).margin(0.002));
    CHECK(play(false, false, 40) > 0.99);
}

TEST_CASE("Phase Weld keeps a host's tempo from 20 to 400 BPM", "[engine][tempo]") {
    std::vector<float> in(480), left(480), right(480);
    for (const double bpm : {20.0, 30.0, 120.0, 260.0, 320.0, 360.0, 400.0}) {
        INFO(bpm << " BPM");
        auto p = cd::Params::defaults();
        p[cd::ParamId::mod1On] = 1.0f;
        p[cd::ParamId::mod1Mode] = static_cast<float>(cd::ModMode::sync);
        cd::Engine engine;
        engine.setParams(p);
        engine.prepare(48000.0, 480);
        // The clock a stopped host leaves running: 100 blocks of 10 ms, read on the sample after them.
        for (int b = 0; b <= 100; ++b)
            engine.process(in.data(), in.data(), left.data(), right.data(), b < 100 ? 480 : 1, {.bpm = bpm}, {});
        CHECK(engine.telemetry().modClocks[0] == Catch::Approx(bpm / 60.0).margin(1.0e-6));

        // Two bars are as long as two bars of the host's.
        const auto wav =
            cd::renderAudition(p, {}, cd::defaultModCurves(), cd::AuditionScene::kickSub, 8000.0, bpm, 2, 0);
        CHECK(static_cast<double>(wav.left.size()) == Catch::Approx(8.0 * 60.0 / bpm * 8000.0).margin(1.0));
    }
}

TEST_CASE("The force field plays the same bits at any block size", "[engine]") {
    for (const double sr : {48000.0, 192000.0}) {
        for (const auto mode : {cd::PartMode::centerOut, cd::PartMode::keyPan}) {
            auto p = unityParams();
            p[cd::ParamId::force] = 0.8f;
            p[cd::ParamId::parting] = 0.6f;
            p[cd::ParamId::magnetHarm] = 0.7f;
            p[cd::ParamId::sineWeight] = 0.6f;
            p[cd::ParamId::partMode] = static_cast<float>(mode);
            const int total = static_cast<int>(sr * 0.25);
            std::vector<float> inL, inR, keyL, keyR;
            for (int i = 0; i < total; ++i) {
                const double t = static_cast<double>(i) / sr;
                inL.push_back(static_cast<float>(0.3 * std::sin(1382.3 * t) + 0.1 * std::sin(7540.0 * t)));
                inR.push_back(static_cast<float>(0.3 * std::sin(1394.9 * t)));
                const double hit = std::exp(-std::fmod(t, 0.0625) / 0.02);
                keyL.push_back(static_cast<float>(0.5 * hit * std::sin(1370.0 * t)));
                keyR.push_back(static_cast<float>(0.2 * hit * std::sin(1370.0 * t)));
            }
            const auto play = [&](int blockSize) {
                cd::Engine eng;
                eng.setParams(p);
                eng.setRoutes(cd::ModRoutes{});
                eng.prepare(sr, 512);
                std::array<std::vector<float>, 2> out{std::vector<float>(inL.size()), std::vector<float>(inL.size())};
                for (int at = 0; at < total; at += blockSize) {
                    const auto from = static_cast<std::size_t>(at);
                    eng.process(&inL[from], &inR[from], &out[0][from], &out[1][from], std::min(blockSize, total - at),
                                {}, {}, &keyL[from], &keyR[from]);
                }
                return out;
            };
            const auto whole = play(512);
            REQUIRE(rmsDb(whole[0], total / 2, total) > -40.0);
            REQUIRE(whole[0] != inL);
            for (const int blockSize : {16, 48, 128, 400}) {
                CAPTURE(sr, blockSize);
                CHECK(play(blockSize) == whole);
            }
        }
    }
}

TEST_CASE("Phase Weld plays every factory preset the same whatever the host's block size", "[engine]") {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(CD_PRESETS_DIR))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    REQUIRE(!files.empty());
    constexpr double kSr = 48000.0;
    constexpr double kBpm = 87.890625; // 2^-15 of a beat a sample, so no block's position is rounded
    constexpr int kFrames = 12000;
    constexpr int kNoteAt = 3000; // a plug-in ends a block where a note starts

    // A bass, a sine a side and a hit every eighth, with a kick on the key.
    std::vector<float> inL, inR, key;
    for (int i = 0; i < kFrames; ++i) {
        const double t = i / kSr;
        const double hit = std::fmod(t, 30.0 / kBpm);
        const double bass = 0.4 * std::fmod(55.0 * t, 1.0) - 0.2;
        const double snare = 0.2 * std::exp(-hit / 0.03) * std::sin(hba::dsp::kTwoPi * 1900.0 * hit);
        inL.push_back(static_cast<float>(bass + snare + 0.15 * std::sin(hba::dsp::kTwoPi * 220.0 * t)));
        inR.push_back(static_cast<float>(bass + snare + 0.15 * std::sin(hba::dsp::kTwoPi * 331.0 * t)));
        key.push_back(static_cast<float>(0.6 * std::exp(-hit / 0.09) * std::sin(hba::dsp::kTwoPi * 55.0 * hit)));
    }
    const auto render = [&](const cd::Preset& preset, int block) {
        cd::Engine engine;
        engine.setParams(preset.params);
        engine.setRoutes(preset.routes);
        engine.setModCurves(preset.curves);
        engine.prepare(kSr, 512);
        std::vector<float> left(kFrames), right(kFrames);
        for (int at = 0; at < kFrames;) {
            const int count = std::min(block, (at < kNoteAt ? kNoteAt : kFrames) - at);
            engine.process(inL.data() + at, inR.data() + at, left.data() + at, right.data() + at, count,
                           {.bpm = kBpm, .ppq = at * (kBpm / 60.0) / kSr, .playing = true, .hasPpq = true},
                           {.gate = at >= kNoteAt, .noteOn = at == kNoteAt}, key.data() + at, key.data() + at);
            at += count;
        }
        left.insert(left.end(), right.begin(), right.end());
        return left;
    };
    for (std::size_t f = 0; f < files.size(); f += static_cast<std::size_t>(hba::core::test::sweepStep(10))) {
        std::string error;
        const auto preset = cd::parsePreset(hba::core::readPresetText(files[f]), &error);
        CAPTURE(files[f].filename().string(), error);
        REQUIRE(preset.has_value());
        const auto whole = render(*preset, 64);
        double energy = 0.0;
        for (const float x : whole)
            energy += static_cast<double>(x) * static_cast<double>(x);
        REQUIRE(energy > 0.0);
        for (const int block : {1, 7, 333, 512}) {
            const auto other = render(*preset, block);
            double apart = 0.0;
            for (std::size_t i = 0; i < whole.size(); ++i) {
                const double d = static_cast<double>(other[i]) - static_cast<double>(whole[i]);
                apart += d * d;
            }
            CAPTURE(block);
            CHECK(10.0 * std::log10(apart / energy + 1.0e-30) < -100.0);
        }
    }
}
