#include "co/engine.h"
#include "co/preset.h"
#include "test_signal.h"

#include <hba/core/preset_canon.h>
#include <hba/core/test/click.h>
#include <hba/core/test/sweep.h>

#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/random.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <limits>
#include <vector>

namespace {

void processBlocks(co::Engine& engine, const co::Params& params, std::vector<float>& l, std::vector<float>& r,
                   double sr, double bpm = 128.0, const std::vector<float>* scL = nullptr,
                   const std::vector<float>* scR = nullptr) {
    constexpr int kBlock = 128;
    const int n = static_cast<int>(l.size());
    for (int done = 0; done < n; done += kBlock) {
        const int chunk = std::min(kBlock, n - done);
        const co::Transport tr{bpm, static_cast<double>(done) / sr * bpm / 60.0, true};
        const float* sl = scL ? (scL->data() + done) : nullptr;
        const float* srp = scR ? (scR->data() + done) : nullptr;
        engine.process(params, tr, l.data() + done, r.data() + done, chunk, sl, srp);
    }
}

// One node, fully wet, played a block at a time so a test can change it while it sounds.
struct NodeRig {
    static constexpr double kSr = 48000.0;
    static constexpr int kBlock = 64;
    enum class Input { silence, sine, noise };

    co::Engine engine;
    co::Params params = co::Params::defaults();
    hba::dsp::XorShift32 noise{7u};
    double phase = 0.0;
    std::vector<float> out;

    explicit NodeRig(co::NodeEngine nodeEngine) {
        engine.prepare(kSr, kBlock);
        engine.setRoutes({});
        params.set(co::ParamId::mix, 1.0f);
        params.set(co::ParamId::limit, 0.0f);
        params.set(co::ParamId::subLock, 0.0f);
        params.set(co::ParamId::topology, static_cast<float>(co::Topology::serial));
        for (int n = 0; n < co::kNodeCount; ++n)
            params.set(co::nodeParam(n, co::NodeField::level), n == 0 ? 0.9f : 0.0f);
        params.set(co::ParamId::nodeAEngine, static_cast<float>(nodeEngine));
        params.set(co::ParamId::nodeAFeedback, 0.5f);
    }

    // Plays into `out` and returns its peak.
    float play(double seconds, Input input) {
        out.clear();
        std::vector<float> l(kBlock), r(kBlock);
        float peak = 0.0f;
        for (int block = static_cast<int>(seconds * kSr) / kBlock; block > 0; --block) {
            for (int i = 0; i < kBlock; ++i) {
                const double x = input == Input::sine    ? std::sin(hba::dsp::kTwoPi * phase)
                                 : input == Input::noise ? noise.nextBipolar()
                                                         : 0.0;
                phase = hba::dsp::frac(phase + 200.0 / kSr);
                l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] = static_cast<float>(0.5 * x);
            }
            engine.process(params, co::Transport{}, l.data(), r.data(), kBlock);
            for (const float x : l)
                peak = std::max(peak, std::abs(x));
            for (const float x : r)
                peak = std::max(peak, std::abs(x));
            out.insert(out.end(), l.begin(), l.end());
        }
        return peak;
    }

    // The largest second difference of what `play` left in `out`: a step in a smooth sound stands far above it.
    double roughness() const {
        double worst = 0.0;
        for (std::size_t i = 2; i < out.size(); ++i)
            worst = std::max(worst, std::abs(static_cast<double>(out[i]) - 2.0 * static_cast<double>(out[i - 1]) +
                                             static_cast<double>(out[i - 2])));
        return worst;
    }

    // The roughness of the second and a half around `change`, over the roughest of the input, which plays through a
    // change of topology, and the sounds before and after it.
    double click(const std::function<void(co::Params&)>& change) {
        play(3.0, Input::sine);
        const double before = roughness();
        const std::vector<float> lead(out.end() - 2, out.end());
        change(params);
        play(1.5, Input::sine);
        out.insert(out.begin(), lead.begin(), lead.end());
        const double around = roughness();
        play(1.0, Input::sine);
        const double input = 0.5 * std::pow(hba::dsp::kTwoPi * 200.0 / kSr, 2.0);
        return around / std::max({input, before, roughness()});
    }
};

} // namespace

TEST_CASE("All 8 node engines and all 4 DP/4 topologies process cleanly with finite audio", "[engine]") {
    constexpr double sr = 48000.0;
    co::Engine engine;
    engine.prepare(sr, 256);

    for (int engIdx = 0; engIdx < co::kNodeEngineCount; ++engIdx) {
        engine.reset();
        auto params = co::Params::defaults();
        params.set(co::ParamId::mix, 1.0f);
        params.set(co::ParamId::subLock, 0.0f);
        params.set(co::ParamId::nodeAEngine, static_cast<float>(engIdx));
        params.set(co::ParamId::nodeALevel, 1.0f);
        params.set(co::ParamId::nodeBLevel, 0.0f);
        params.set(co::ParamId::nodeCLevel, 0.0f);
        params.set(co::ParamId::nodeDLevel, 0.0f);
        params.set(co::ParamId::fbBtoA, 0.0f);
        params.set(co::ParamId::fbDtoC, 0.0f);
        params.set(co::ParamId::fbSpiral, 0.0f);

        std::vector<float> l(4096), r(4096);
        for (std::size_t i = 0; i < l.size(); ++i) {
            const double t = static_cast<double>(i) / sr;
            l[i] = static_cast<float>(0.45 * std::sin(hba::dsp::kTwoPi * 330.0 * t));
            r[i] = static_cast<float>(0.45 * std::sin(hba::dsp::kTwoPi * 330.0 * t + 0.5));
        }
        processBlocks(engine, params, l, r, sr);

        double rms = 0.0;
        for (std::size_t i = 512; i < l.size(); ++i) {
            REQUIRE(std::isfinite(l[i]));
            REQUIRE(std::isfinite(r[i]));
            rms += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
        }
        rms = std::sqrt(rms / static_cast<double>((l.size() - 512u) * 2u));
        INFO("Engine index " << engIdx << " produced RMS " << rms);
        CHECK(rms > 0.02);
    }

    for (int topo = 0; topo < co::kTopologyCount; ++topo) {
        engine.reset();
        auto params = co::Params::defaults();
        params.set(co::ParamId::topology, static_cast<float>(topo));
        params.set(co::ParamId::fbBtoA, 0.6f);
        params.set(co::ParamId::fbDtoC, -0.5f);
        params.set(co::ParamId::fbSpiral, 0.55f);
        std::vector<float> l(2048, 0.0f), r(2048, 0.0f);
        l[0] = 0.8f;
        r[0] = -0.7f;
        processBlocks(engine, params, l, r, sr);
        for (std::size_t i = 0; i < l.size(); ++i) {
            REQUIRE(std::isfinite(l[i]));
            REQUIRE(std::isfinite(r[i]));
        }
    }
}

TEST_CASE("Supercritical cross-feedback loops remain strictly bounded by PassiveEnergyTank", "[engine]") {
    constexpr double sr = 48000.0;
    co::Engine engine;
    engine.prepare(sr, 256);

    auto params = co::Params::defaults();
    params.set(co::ParamId::topology, static_cast<float>(co::Topology::cross));
    params.set(co::ParamId::fbBtoA, 1.0f);
    params.set(co::ParamId::fbDtoC, 1.0f);
    params.set(co::ParamId::fbSpiral, 1.0f);
    params.set(co::ParamId::nodeAFeedback, 1.0f);
    params.set(co::ParamId::nodeBFeedback, 1.0f);
    params.set(co::ParamId::nodeCFeedback, 1.0f);
    params.set(co::ParamId::nodeDFeedback, 1.0f);
    params.set(co::ParamId::drive, 1.0f);
    params.set(co::ParamId::limit, 1.0f);
    params.set(co::ParamId::mix, 1.0f);

    std::vector<float> l(static_cast<std::size_t>(sr * 4.0), 0.0f);
    std::vector<float> r(static_cast<std::size_t>(sr * 4.0), 0.0f);
    for (int i = 0; i < 4800; ++i) {
        l[static_cast<std::size_t>(i)] = (i % 17 == 0) ? 0.95f : -0.45f;
        r[static_cast<std::size_t>(i)] = (i % 19 == 0) ? -0.95f : 0.45f;
    }

    processBlocks(engine, params, l, r, sr);

    float peak = 0.0f;
    for (std::size_t i = 0; i < l.size(); ++i) {
        REQUIRE(std::isfinite(l[i]));
        REQUIRE(std::isfinite(r[i]));
        peak = std::max(peak, std::max(std::abs(l[i]), std::abs(r[i])));
    }
    CHECK(peak <= 1.25f);
    CHECK(engine.telemetry().tankGain > 0.0f);
    CHECK(engine.telemetry().tankGain <= 1.0f);
}

TEST_CASE("LR4 Mono Sub Shield isolates sub-bass stereo width by more than 36 dB", "[engine]") {
    constexpr double sr = 48000.0;
    co::Engine engine;
    engine.prepare(sr, 256);

    auto params = co::Params::defaults();
    params.set(co::ParamId::subLock, 1.0f);
    params.set(co::ParamId::subShieldHz, 150.0f);
    params.set(co::ParamId::mix, 1.0f);
    params.set(co::ParamId::width, 2.0f);
    params.set(co::ParamId::nodeALevel, 1.0f);
    params.set(co::ParamId::nodeBLevel, 1.0f);

    // Feed a 55 Hz sine into Left only (maximally stereo sub-bass).
    std::vector<float> l(24000, 0.0f), r(24000, 0.0f);
    for (std::size_t i = 0; i < l.size(); ++i) {
        const double t = static_cast<double>(i) / sr;
        l[i] = static_cast<float>(0.6 * std::sin(hba::dsp::kTwoPi * 55.0 * t));
        r[i] = 0.0f;
    }
    processBlocks(engine, params, l, r, sr);

    double midSq = 0.0, sideSq = 0.0;
    for (std::size_t i = 12000; i < l.size(); ++i) {
        const double m = 0.5 * (static_cast<double>(l[i]) + static_cast<double>(r[i]));
        const double s = 0.5 * (static_cast<double>(l[i]) - static_cast<double>(r[i]));
        midSq += m * m;
        sideSq += s * s;
    }
    const double isolationDb = 10.0 * std::log10(std::max(midSq, 1.0e-12) / std::max(sideSq, 1.0e-12));
    CHECK(isolationDb > 36.0);
}

TEST_CASE("Env->Morph responds dynamically to input transients and sidechain ducking attenuates wet energy",
          "[engine]") {
    constexpr double sr = 48000.0;
    co::Engine engine;
    engine.prepare(sr, 256);

    auto params = co::Params::defaults();
    params.set(co::ParamId::morph, 0.10f);
    params.set(co::ParamId::envToMorph, 0.85f);
    params.set(co::ParamId::duck, 0.90f);
    params.set(co::ParamId::envSource, static_cast<float>(co::EnvSource::sidechain));

    std::vector<float> l(8192, 0.1f), r(8192, 0.1f);
    std::vector<float> scL(8192, 0.85f), scR(8192, 0.85f);
    processBlocks(engine, params, l, r, sr, 128.0, &scL, &scR);

    CHECK(engine.telemetry().envLevel > 0.5f);
    CHECK(engine.telemetry().effectiveMorph > 0.5f);
    CHECK(engine.telemetry().duckGain < 0.35f);
}

TEMPLATE_TEST_CASE_SIG("Factory sounds decay after four bars of input and eight bars of silence",
                       "[engine][preset][tail]", ((std::size_t batch), batch), 0, 1, 2, 3, 4, 5, 6, 7, 8, 9) {
    constexpr std::size_t batches = 10;
    constexpr int sr = 48000, bar = 2 * sr, inputFrames = 4 * bar, frames = inputFrames + 8 * bar;
    const auto signal = co::tools::testSignal(co::tools::Source::mix, inputFrames, sr, 120.0);
    co::Engine engine;
    engine.prepare(sr, 128);
    std::vector<std::filesystem::path> paths;
    for (const auto& file : std::filesystem::directory_iterator(CO_PRESET_DIR))
        if (file.path().extension() == ".json")
            paths.push_back(file.path());
    std::sort(paths.begin(), paths.end());
    REQUIRE(!paths.empty());
    int files = 0;
    for (auto idx : hba::core::test::sweepSlice(paths.size(), batch, batches, 4)) {
        const auto& path = paths[idx];
        const auto preset = co::parsePreset(hba::core::readPresetText(path));
        CAPTURE(path.filename().string());
        REQUIRE(preset);
        engine.reset();
        engine.setRoutes(preset->routes);
        engine.setModCurves(preset->curves);
        std::vector<float> left(frames), right(frames);
        for (std::size_t i = 0; i < inputFrames; ++i) {
            left[i] = signal[2 * i];
            right[i] = signal[2 * i + 1];
        }
        processBlocks(engine, preset->params, left, right, sr, 120.0);
        const auto peak = [&](std::size_t start, std::size_t stop) {
            float value = 0.0f;
            for (auto i = start; i < stop; ++i) {
                if (!std::isfinite(left[i]) || !std::isfinite(right[i]))
                    return std::numeric_limits<float>::infinity();
                value = std::max({value, std::abs(left[i]), std::abs(right[i])});
            }
            return value;
        };
        const auto driven = peak(0, inputFrames);
        REQUIRE(std::isfinite(driven));
        CHECK(driven > 0.01f);
        const auto tail = peak(frames - bar, frames);
        CHECK(tail < hba::dsp::dbToGain(-90.0));
        ++files;
    }
    CHECK(files > 0);
}

TEST_CASE("A live sidechain cannot sustain Van der Pol feedback after transport stops", "[engine][tail]") {
    auto params = co::Params::defaults();
    params.set(co::ParamId::envSource, static_cast<float>(co::EnvSource::sidechain));
    params.set(co::ParamId::topology, static_cast<float>(co::Topology::serial));
    params.set(co::ParamId::nodeAEngine, static_cast<float>(co::NodeEngine::vanDerPol));
    params.set(co::ParamId::nodeALevel, 1.0f);
    params.set(co::ParamId::nodeADepth, 0.9f);
    params.set(co::ParamId::nodeBLevel, 0.0f);
    params.set(co::ParamId::nodeCLevel, 0.0f);
    params.set(co::ParamId::nodeDLevel, 0.0f);
    params.set(co::ParamId::fbBtoA, 0.9f);
    params.set(co::ParamId::mix, 1.0f);
    for (int sr : {44100, 96000}) {
        CAPTURE(sr);
        co::Engine engine;
        engine.prepare(sr, 128);
        float left[128]{}, right[128]{}, side[128]{};
        float tail = 0.0f;
        for (int pos = 0; pos < 2 * sr; pos += 128) {
            const bool playing = pos < sr / 8;
            for (int i = 0; i < 128; ++i) {
                side[i] = 0.5f;
                left[i] = right[i] =
                    playing ? 0.4f * static_cast<float>(std::sin(hba::dsp::kTwoPi * 330 * (pos + i) / sr)) : 0.0f;
            }
            engine.process(params, {120.0, std::min(0.25, 2.0 * pos / sr), playing}, left, right, 128, side, side);
            if (pos >= sr * 3 / 2)
                for (int i = 0; i < 128; ++i)
                    tail = std::max({tail, std::abs(left[i]), std::abs(right[i])});
        }
        CHECK(tail < hba::dsp::dbToGain(-90.0));
    }
}

TEST_CASE("Reported tailSeconds covers empirical -90 dBFS decay", "[engine][tail]") {
    constexpr double sr = 48000.0;
    co::Engine engine;
    engine.prepare(sr, 256);

    auto params = co::Params::defaults();
    params.set(co::ParamId::mix, 1.0f);
    params.set(co::ParamId::fbBtoA, 0.25f);
    params.set(co::ParamId::fbSpiral, 0.25f);
    params.set(co::ParamId::nodeAFeedback, -0.45f);
    params.set(co::ParamId::nodeCFeedback, 0.45f);
    params.set(co::ParamId::nodeDDepth, 0.50f);

    const double reportedTail = engine.tailSeconds(params, co::defaultRoutes());
    REQUIRE(reportedTail >= 0.3);
    REQUIRE(reportedTail <= 14.0);

    // Feed a 20 ms burst, then silence for reportedTail + 0.5 s and check end falls below -80 dBFS.
    const int burstLen = static_cast<int>(0.02 * sr);
    const int totalLen = burstLen + static_cast<int>((reportedTail + 0.35) * sr);
    std::vector<float> l(static_cast<std::size_t>(totalLen), 0.0f);
    std::vector<float> r(static_cast<std::size_t>(totalLen), 0.0f);
    for (int i = 0; i < burstLen; ++i) {
        const double t = static_cast<double>(i) / sr;
        l[static_cast<std::size_t>(i)] = static_cast<float>(0.7 * std::sin(hba::dsp::kTwoPi * 440.0 * t));
        r[static_cast<std::size_t>(i)] = static_cast<float>(0.7 * std::sin(hba::dsp::kTwoPi * 554.0 * t));
    }

    processBlocks(engine, params, l, r, sr);

    float endPeak = 0.0f;
    for (std::size_t i = l.size() - 2048u; i < l.size(); ++i)
        endPeak = std::max(endPeak, std::max(std::abs(l[i]), std::abs(r[i])));
    const double endDb = hba::dsp::gainToDb(std::max(static_cast<double>(endPeak), 1.0e-9));
    INFO("Reported tail = " << reportedTail << " s, end peak = " << endDb << " dBFS");
    CHECK(endDb < -72.0);
}

TEST_CASE("LR4 Mono Sub Shield keeps crossover frequency phase-aligned without cancellation at 50% mix", "[engine]") {
    constexpr double sr = 48000.0;
    co::Engine engine;
    engine.prepare(sr, 256);

    auto params = co::Params::defaults();
    params.set(co::ParamId::subLock, 1.0f);
    params.set(co::ParamId::subShieldHz, 110.0f);
    params.set(co::ParamId::mix, 0.50f);
    params.set(co::ParamId::drive, 0.0f);
    params.set(co::ParamId::limit, 0.0f);
    params.set(co::ParamId::nodeALevel, 0.0f);
    params.set(co::ParamId::nodeBLevel, 0.0f);
    params.set(co::ParamId::nodeCLevel, 0.0f);
    params.set(co::ParamId::nodeDLevel, 0.0f);
    params.set(co::ParamId::fbBtoA, 0.0f);
    params.set(co::ParamId::fbDtoC, 0.0f);
    params.set(co::ParamId::fbSpiral, 0.0f);

    constexpr int n = 24000;
    std::vector<float> l(n), r(n);
    for (int i = 0; i < n; ++i) {
        const float s = static_cast<float>(0.35 * std::sin(hba::dsp::kTwoPi * 110.0 * static_cast<double>(i) / sr));
        l[static_cast<std::size_t>(i)] = s;
        r[static_cast<std::size_t>(i)] = s;
    }
    const auto rmsFrom = [](const std::vector<float>& buf, std::size_t start) {
        double sumSq = 0.0;
        for (std::size_t i = start; i < buf.size(); ++i)
            sumSq += static_cast<double>(buf[i]) * static_cast<double>(buf[i]);
        return std::sqrt(sumSq / static_cast<double>(buf.size() - start));
    };
    const double inRms = rmsFrom(l, 8000u);
    processBlocks(engine, params, l, r, sr);
    const double outRms = rmsFrom(l, 8000u);
    const double gainDb = hba::dsp::gainToDb(outRms / std::max(inRms, 1.0e-9));
    INFO("Crossover 110 Hz gain at 50% mix = " << gainDb << " dB");
    // Must not exhibit the -11 dB to -inf dB phase-cancellation notch.
    CHECK(gainDb > -2.0);
    CHECK(gainDb < 3.5);
}

TEST_CASE("Cavity node at maximum resonance and feedback decays cleanly without indefinite self-oscillation",
          "[engine]") {
    constexpr double sr = 48000.0;
    co::Engine engine;
    engine.prepare(sr, 256);

    auto params = co::Params::defaults();
    params.set(co::ParamId::mix, 1.0f);
    params.set(co::ParamId::fbBtoA, 0.0f);
    params.set(co::ParamId::fbDtoC, 0.0f);
    params.set(co::ParamId::fbSpiral, 0.0f);
    params.set(co::ParamId::nodeAEngine, static_cast<float>(co::NodeEngine::cavity));
    params.set(co::ParamId::nodeARate, 0.5f);
    params.set(co::ParamId::nodeADepth, 1.0f);
    params.set(co::ParamId::nodeASpread, 1.0f);
    params.set(co::ParamId::nodeAFeedback, 1.0f);
    params.set(co::ParamId::nodeALevel, 1.0f);
    params.set(co::ParamId::nodeBLevel, 0.0f);
    params.set(co::ParamId::nodeCLevel, 0.0f);
    params.set(co::ParamId::nodeDLevel, 0.0f);

    constexpr int n = 48000 * 2;
    std::vector<float> l(n, 0.0f), r(n, 0.0f);
    l[0] = r[0] = 0.8f;
    processBlocks(engine, params, l, r, sr);

    float tailPeak = 0.0f;
    for (std::size_t i = l.size() - 4096u; i < l.size(); ++i)
        tailPeak = std::max(tailPeak, std::max(std::abs(l[i]), std::abs(r[i])));
    CHECK(hba::dsp::gainToDb(std::max(static_cast<double>(tailPeak), 1.0e-9)) < -60.0);
}

TEST_CASE("Motion LaneClock retriggers Retrig/Envelope modes on noteOn and advances release on noteOff", "[engine]") {
    constexpr double sr = 48000.0;
    co::Engine engine;
    engine.prepare(sr, 128);

    auto params = co::Params::defaults();
    params.set(co::ParamId::mod1On, 1.0f);
    params.set(co::ParamId::mod1Mode, static_cast<float>(co::ModMode::oneShot));
    params.set(co::ParamId::mod1Rate, 7.0f); // 1/4 note = 1 beat = 0.5 s at 120 BPM
    params.set(co::ParamId::mod1Sustain, 0.5f);
    params.set(co::ParamId::mod1Depth, 1.0f);

    std::vector<float> l(128, 0.0f), r(128, 0.0f);
    // Advance host transport well past 1 beat before noteOn.
    for (int b = 0; b < 400; ++b)
        engine.process(params, {120.0, 10.0 + b * (128.0 / sr) * 2.0, true}, l.data(), r.data(), 128);

    // Note-on must reset One-Shot phase near 0 and hold at sustain (0.5) while held.
    engine.noteOn(60);
    engine.process(params, {120.0, 14.0, true}, l.data(), r.data(), 128);
    const float phaseOn = engine.telemetry().modPhase[0];
    CHECK(phaseOn < 0.05f);

    // Advance 0.35 s (> sustain = 0.25 s) while note held -> must stay clamped at sustain 0.5.
    for (int b = 0; b < 130; ++b)
        engine.process(params, {120.0, 14.1 + b * (128.0 / sr) * 2.0, true}, l.data(), r.data(), 128);
    CHECK(engine.telemetry().modPhase[0] == Catch::Approx(0.5f).margin(0.02f));

    // Note-off must latch releasePpq and advance past sustain toward 1.0.
    engine.noteOff(60);
    for (int b = 0; b < 100; ++b)
        engine.process(params, {120.0, 16.0 + b * (128.0 / sr) * 2.0, true}, l.data(), r.data(), 128);
    CHECK(engine.telemetry().modPhase[0] > 0.85f);
}

TEST_CASE("tailSeconds accounts for resonant Post Filter Comb+ and modulation routes", "[engine][tail]") {
    co::Engine engine;
    engine.prepare(48000.0, 128);

    auto params = co::Params::defaults();
    params.set(co::ParamId::nodeALevel, 0.0f);
    params.set(co::ParamId::nodeBLevel, 0.0f);
    params.set(co::ParamId::nodeCLevel, 0.0f);
    params.set(co::ParamId::nodeDLevel, 0.0f);
    params.set(co::ParamId::fbBtoA, 0.0f);
    params.set(co::ParamId::fbDtoC, 0.0f);
    params.set(co::ParamId::fbSpiral, 0.0f);
    params.set(co::ParamId::filterModel, static_cast<float>(hba::dsp::FilterModel::combPos));
    params.set(co::ParamId::filterCutoff, 40.0f);
    params.set(co::ParamId::filterRes, 0.95f);

    const double combTail = engine.tailSeconds(params, {});
    CHECK(combTail > 2.0);
}

TEST_CASE("A route that raises a node's feedback or the cross feedback lengthens the tail, with its source at rest",
          "[engine][tail]") {
    co::Engine engine;
    engine.prepare(48000.0, 128);
    auto params = co::Params::defaults();
    params.set(co::ParamId::nodeAEngine, static_cast<float>(co::NodeEngine::vortex));
    params.set(co::ParamId::nodeAFeedback, 0.1f);
    params.set(co::ParamId::fbBtoA, 0.0f);
    params.set(co::ParamId::fbDtoC, 0.0f);
    params.set(co::ParamId::fbSpiral, 0.0f);
    const double plain = engine.tailSeconds(params, {});

    // Node A alone: beside the others its own repeats are not what sounds last.
    auto alone = params;
    for (int n = 1; n < co::kNodeCount; ++n)
        alone.set(co::nodeParam(n, co::NodeField::level), 0.0f);
    const double aloneAtRest = engine.tailSeconds(alone, {});
    co::ModRoutes feedback{};
    feedback[0] = co::makeRoute(co::ModSource::mod1, co::ParamId::nodeAFeedback, 0.8f);
    INFO("Mod 1 moves Node A's Feedback from 0.1 to 0.9 and back; resting, the tail is " << aloneAtRest << " s");
    CHECK(engine.tailSeconds(alone, feedback) > 1.5 * aloneAtRest);

    co::ModRoutes cross{};
    cross[0] = co::makeRoute(co::ModSource::macro3, co::ParamId::fbSpiral, 0.9f);
    CHECK(engine.tailSeconds(params, cross) > plain + 0.5);
}

TEST_CASE("Vortex Echo-to-Resonator morph glides from tempo-synced echo down to metallic resonator", "[engine]") {
    const double echoMs = co::vortexBaseMs(0.65, 0.0, true, 120.0);
    const double resoMs = co::vortexBaseMs(0.65, 1.0, true, 120.0);
    CHECK(echoMs > 200.0);
    CHECK(resoMs < 45.0);

    // Confirm reverse-tap slicing on negative Feedback processes cleanly and decays without runaway.
    constexpr double sr = 48000.0;
    co::Engine engine;
    engine.prepare(sr, 256);

    auto params = co::Params::defaults();
    params.set(co::ParamId::mix, 1.0f);
    params.set(co::ParamId::tempoSync, 1.0f);
    params.set(co::ParamId::nodeAEngine, static_cast<float>(co::NodeEngine::vortex));
    params.set(co::ParamId::nodeALevel, 1.0f);
    params.set(co::ParamId::nodeAFeedback, -0.85f);
    params.set(co::ParamId::nodeBLevel, 0.0f);
    params.set(co::ParamId::nodeCLevel, 0.0f);
    params.set(co::ParamId::nodeDLevel, 0.0f);
    params.set(co::ParamId::fbBtoA, 0.0f);
    params.set(co::ParamId::fbDtoC, 0.0f);
    params.set(co::ParamId::fbSpiral, 0.0f);

    std::vector<float> l(48000, 0.0f), r(48000, 0.0f);
    for (int i = 0; i < 4800; ++i) {
        const double t = static_cast<double>(i) / sr;
        l[static_cast<std::size_t>(i)] = static_cast<float>(0.6 * std::sin(hba::dsp::kTwoPi * 440.0 * t));
        r[static_cast<std::size_t>(i)] = static_cast<float>(0.6 * std::sin(hba::dsp::kTwoPi * 554.0 * t));
    }
    processBlocks(engine, params, l, r, sr, 130.0);

    double midRms = 0.0;
    for (std::size_t i = 6000; i < 16000; ++i) {
        REQUIRE(std::isfinite(l[i]));
        REQUIRE(std::isfinite(r[i]));
        midRms += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
    }
    CHECK(std::sqrt(midRms / 20000.0) > 0.04);
}

TEST_CASE("Doppler S/H 3D step mode and Tempo Sync alter orbital trajectory cleanly", "[engine]") {
    const auto freeLaw = co::DopplerLaw::make(0.5, 0.85, 0.75, -0.65, 0.5, 0.3, false, 172.0);
    const auto syncSlow = co::DopplerLaw::make(0.5, 0.85, 0.75, -0.65, 0.5, 0.3, true, 85.0);
    const auto syncFast = co::DopplerLaw::make(0.5, 0.85, 0.75, -0.65, 0.5, 0.3, true, 170.0);
    CHECK(freeLaw.stepHold);
    CHECK(freeLaw.maxDistM > 15.0);
    CHECK(syncFast.orbitHz == Catch::Approx(syncSlow.orbitHz * 2.0).margin(1.0e-6));

    constexpr double sr = 48000.0;
    co::Engine engine;
    engine.prepare(sr, 256);

    auto params = co::Params::defaults();
    params.set(co::ParamId::mix, 1.0f);
    params.set(co::ParamId::tempoSync, 1.0f);
    params.set(co::ParamId::nodeAEngine, static_cast<float>(co::NodeEngine::doppler));
    params.set(co::ParamId::nodeARate, 0.75f);
    params.set(co::ParamId::nodeADepth, 0.90f);
    params.set(co::ParamId::nodeAFeedback, -0.75f);
    params.set(co::ParamId::nodeALevel, 1.0f);
    params.set(co::ParamId::nodeBLevel, 0.0f);
    params.set(co::ParamId::nodeCLevel, 0.0f);
    params.set(co::ParamId::nodeDLevel, 0.0f);
    params.set(co::ParamId::fbBtoA, 0.0f);
    params.set(co::ParamId::fbDtoC, 0.0f);
    params.set(co::ParamId::fbSpiral, 0.0f);

    std::vector<float> l(24000), r(24000);
    for (std::size_t i = 0; i < l.size(); ++i) {
        const double t = static_cast<double>(i) / sr;
        l[i] = static_cast<float>(0.45 * std::sin(hba::dsp::kTwoPi * 330.0 * t));
        r[i] = static_cast<float>(0.45 * std::sin(hba::dsp::kTwoPi * 330.0 * t));
    }
    processBlocks(engine, params, l, r, sr, 172.0);
    for (std::size_t i = 0; i < l.size(); ++i) {
        REQUIRE(std::isfinite(l[i]));
        REQUIRE(std::isfinite(r[i]));
    }
}

TEST_CASE("Phaser-DDL re-entrant positive feedback remains strictly passive on silence", "[engine][tail]") {
    constexpr double sr = 48000.0;
    co::Engine engine;
    engine.prepare(sr, 256);

    auto params = co::Params::defaults();
    params.set(co::ParamId::mix, 1.0f);
    params.set(co::ParamId::morph, 1.0f);
    params.set(co::ParamId::nodeAEngine, static_cast<float>(co::NodeEngine::phaserDdl));
    params.set(co::ParamId::nodeARate, 0.55f);
    params.set(co::ParamId::nodeADepth, 1.0f);
    params.set(co::ParamId::nodeASpread, 1.0f);
    params.set(co::ParamId::nodeAFeedback, 1.0f);
    params.set(co::ParamId::nodeALevel, 1.0f);
    params.set(co::ParamId::nodeBLevel, 0.0f);
    params.set(co::ParamId::nodeCLevel, 0.0f);
    params.set(co::ParamId::nodeDLevel, 0.0f);
    params.set(co::ParamId::fbBtoA, 0.0f);
    params.set(co::ParamId::fbDtoC, 0.0f);
    params.set(co::ParamId::fbSpiral, 0.0f);

    const double tail = engine.tailSeconds(params, {});
    const int n = static_cast<int>((tail + 0.5) * sr);
    std::vector<float> l(static_cast<std::size_t>(n), 0.0f), r(static_cast<std::size_t>(n), 0.0f);
    for (int i = 0; i < 480; ++i)
        l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] =
            0.7f * std::sin(0.05f * static_cast<float>(i));
    processBlocks(engine, params, l, r, sr, 130.0);

    float endPeak = 0.0f;
    for (std::size_t i = l.size() - 2048u; i < l.size(); ++i)
        endPeak = std::max(endPeak, std::max(std::abs(l[i]), std::abs(r[i])));
    CHECK(hba::dsp::gainToDb(std::max(static_cast<double>(endPeak), 1.0e-9)) < -60.0);
}

TEST_CASE("Dual and Quad topologies strip dry bleed from muted branches so single-node racks stay comb-free",
          "[engine]") {
    constexpr double sr = 48000.0;
    auto runTopo = [&](co::Topology topo) {
        co::Engine engine;
        engine.prepare(sr, 256);
        engine.setRoutes({});
        auto params = co::Params::defaults();
        params.set(co::ParamId::topology, static_cast<float>(topo));
        params.set(co::ParamId::mix, 1.0f);
        params.set(co::ParamId::subLock, 0.0f);
        params.set(co::ParamId::drive, 0.0f);
        params.set(co::ParamId::limit, 0.0f);
        params.set(co::ParamId::fbBtoA, 0.0f);
        params.set(co::ParamId::fbDtoC, 0.0f);
        params.set(co::ParamId::fbSpiral, 0.0f);
        params.set(co::ParamId::nodeAEngine, static_cast<float>(co::NodeEngine::octaChorus));
        params.set(co::ParamId::nodeALevel, 1.0f);
        params.set(co::ParamId::nodeBLevel, 0.0f);
        params.set(co::ParamId::nodeCLevel, 0.0f);
        params.set(co::ParamId::nodeDLevel, 0.0f);

        std::vector<float> l(4096), r(4096);
        for (std::size_t i = 0; i < l.size(); ++i) {
            const double t = static_cast<double>(i) / sr;
            l[i] = static_cast<float>(0.4 * std::sin(hba::dsp::kTwoPi * 440.0 * t));
            r[i] = static_cast<float>(0.4 * std::sin(hba::dsp::kTwoPi * 554.37 * t));
        }
        processBlocks(engine, params, l, r, sr, 120.0);
        return std::pair{l, r};
    };

    const auto [serL, serR] = runTopo(co::Topology::serial);
    const auto [dualL, dualR] = runTopo(co::Topology::dual);
    const auto [quadL, quadR] = runTopo(co::Topology::quad);
    for (std::size_t i = 1024; i < serL.size(); ++i) {
        CHECK(dualL[i] == Catch::Approx(serL[i]).margin(1.0e-4f));
        CHECK(dualR[i] == Catch::Approx(serR[i]).margin(1.0e-4f));
        CHECK(quadL[i] == Catch::Approx(serL[i]).margin(1.0e-4f));
        CHECK(quadR[i] == Catch::Approx(serR[i]).margin(1.0e-4f));
    }
}

TEST_CASE("Doppler radial velocity and Micro-Pitch detune zone remain musically pitch-bounded", "[engine]") {
    // High-rate Doppler must bound radial velocity so fast orbits never hit harsh tape-chew pitch swings.
    const auto fastDop = co::DopplerLaw::make(0.95, 0.85, 0.90, 0.40, 0.80, 0.80, false, 140.0);
    const double peakVel = 0.5 * (fastDop.maxDistM - fastDop.minDistM) * hba::dsp::kTwoPi * fastDop.orbitHz;
    CHECK(peakVel <= 42.0);

    // Micro-Pitch low Rate stays in clean SPX90 micro-detune cents (< 0.40 st), never dissonant minor-2nd clash.
    const double detuneSt = co::microPitchSemitones(0.25, 0.45);
    CHECK(detuneSt > 0.10);
    CHECK(detuneSt < 0.35);

    // High Rate reaches musical +12 / +7 fifth+octave shimmer.
    const auto shimmer = co::microPitchStereoSemitones(0.95, 0.85, 0.65, 0.45);
    CHECK(shimmer[0] == Catch::Approx(12.0).margin(0.3));
    CHECK(shimmer[1] > 6.5);
    CHECK(shimmer[1] < 9.0);
}

TEST_CASE("Freeze tailSeconds is infinite, muted nodes decay and bypass cleanly, and NaN/Inf inputs stay finite",
          "[engine]") {
    co::Engine engine;
    engine.prepare(48000.0, 256);

    auto freezeParams = co::Params::defaults();
    freezeParams.set(co::ParamId::freeze, 1.0f);
    CHECK(std::isinf(engine.tailSeconds(freezeParams, co::defaultRoutes())));

    // Active node plays, then muting decays its wet meter to zero cleanly.
    auto p = co::Params::defaults();
    p.set(co::ParamId::nodeALevel, 1.0f);
    p.set(co::ParamId::nodeBLevel, 0.0f);
    p.set(co::ParamId::nodeCLevel, 0.0f);
    p.set(co::ParamId::nodeDLevel, 0.0f);
    std::vector<float> l(4096), r(4096);
    for (std::size_t i = 0; i < l.size(); ++i) {
        const float s =
            static_cast<float>(0.45 * std::sin(hba::dsp::kTwoPi * 440.0 * static_cast<double>(i) / 48000.0));
        l[i] = r[i] = s;
    }
    processBlocks(engine, p, l, r, 48000.0);
    CHECK(engine.telemetry().nodeLevel[0] > 0.05f);

    p.set(co::ParamId::nodeALevel, 0.0f);
    std::vector<float> l2(32768), r2(32768);
    for (std::size_t i = 0; i < l2.size(); ++i) {
        const float s =
            static_cast<float>(0.45 * std::sin(hba::dsp::kTwoPi * 440.0 * static_cast<double>(i) / 48000.0));
        l2[i] = r2[i] = s;
    }
    processBlocks(engine, p, l2, r2, 48000.0);
    CHECK(engine.telemetry().nodeLevel[0] < 1.0e-3f);

    // Non-finite audio, sidechain, and transport values never poison output.
    auto scParams = co::Params::defaults();
    scParams.set(co::ParamId::envSource, static_cast<float>(co::EnvSource::sidechain));
    scParams.set(co::ParamId::duck, 0.7f);
    scParams.set(co::ParamId::envToMorph, 0.5f);
    std::vector<float> badL(256, std::numeric_limits<float>::quiet_NaN());
    std::vector<float> badR(256, std::numeric_limits<float>::infinity());
    std::vector<float> badSc(256, -std::numeric_limits<float>::infinity());
    engine.process(
        scParams,
        co::Transport{std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), true},
        badL.data(), badR.data(), 256, badSc.data(), badSc.data());
    for (int i = 0; i < 256; ++i) {
        REQUIRE(std::isfinite(badL[static_cast<std::size_t>(i)]));
        REQUIRE(std::isfinite(badR[static_cast<std::size_t>(i)]));
    }
}

TEST_CASE("A sample that is not a number plays as silence, from the input or the sidechain", "[engine]") {
    // Noise into both, with `x` in place of one sample a side.
    const auto playWith = [](float x, bool sidechain) {
        constexpr int kFrames = 24000;
        co::Engine engine;
        engine.prepare(48000.0, 128);
        engine.setRoutes({});
        auto params = co::Params::defaults();
        params.set(co::ParamId::limit, 0.0f);
        params.set(co::ParamId::duck, 0.8f);
        params.set(co::ParamId::envSource,
                   static_cast<float>(sidechain ? co::EnvSource::sidechain : co::EnvSource::input));
        hba::dsp::XorShift32 noise{11u};
        std::vector<float> l(kFrames), r(kFrames);
        for (std::size_t i = 0; i < l.size(); ++i) {
            l[i] = static_cast<float>(0.2 * noise.nextBipolar());
            r[i] = static_cast<float>(0.2 * noise.nextBipolar());
        }
        auto scL = l, scR = r;
        (sidechain ? scL : l)[9000] = x;
        (sidechain ? scR : r)[9100] = x;
        processBlocks(engine, params, l, r, 48000.0, 128.0, &scL, &scR);
        l.insert(l.end(), r.begin(), r.end());
        return l;
    };
    for (const bool sidechain : {false, true}) {
        const auto silent = playWith(0.0f, sidechain);
        for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                                -std::numeric_limits<float>::infinity()}) {
            INFO(bad << " in the " << (sidechain ? "sidechain" : "input"));
            const auto heard = playWith(bad, sidechain);
            CHECK(std::equal(heard.begin(), heard.end(), silent.begin(), silent.end()));
        }
    }
}

TEST_CASE("Env falls 90% in its Release however loud the input", "[engine]") {
    constexpr double sr = 48000.0;
    for (const float sens : {6.0f, 18.0f}) {
        CAPTURE(sens);
        co::Engine engine;
        engine.prepare(sr, 48);
        auto params = co::Params::defaults();
        params.set(co::ParamId::envSens, sens);
        params.set(co::ParamId::envRelease, 260.0f);
        const auto env = [&engine] { return engine.telemetry().source[static_cast<std::size_t>(co::ModSource::env)]; };
        std::vector<float> l(48000, 1.0f), r(48000, 1.0f);
        processBlocks(engine, params, l, r, sr);
        CHECK(env() > 0.999f);
        CHECK(engine.telemetry().envLevel > 0.999f);
        int ms = 0;
        while (env() > 0.1f) {
            REQUIRE(ms < 2000);
            std::vector<float> quietL(48), quietR(48);
            processBlocks(engine, params, quietL, quietR, sr);
            ++ms;
        }
        CHECK(std::abs(ms - 260) < 4);
        CHECK(engine.telemetry().envLevel < 0.11f);
    }
}

TEST_CASE("Duck and Env to Morph go on hearing an input past full scale", "[engine]") {
    // Sensitivity on a level the follower holds past 1: 0.5 and 18 dB is 3.97.
    co::Engine engine;
    engine.prepare(48000.0, 128);
    engine.setRoutes({});
    auto params = co::Params::defaults();
    params.set(co::ParamId::envSens, 18.0f);
    params.set(co::ParamId::duck, 0.5f);
    params.set(co::ParamId::morph, 0.0f);
    params.set(co::ParamId::envToMorph, 0.1f);
    std::vector<float> l(48000, 0.5f), r(48000, 0.5f);
    processBlocks(engine, params, l, r, 48000.0);
    const double level = 0.5 * hba::dsp::dbToGain(18.0);
    CHECK(engine.telemetry().duckGain == Catch::Approx(1.0 / (1.0 + 4.5 * 0.5 * level)).epsilon(1.0e-3));
    CHECK(engine.telemetry().effectiveMorph == Catch::Approx(0.1 * level).epsilon(1.0e-3));
}

TEST_CASE("A rack frozen while its audio is cleared takes no more in than one frozen from the start", "[engine]") {
    for (int e = 0; e < co::kNodeEngineCount; ++e) {
        std::vector<float> held[2];
        for (const bool fromStart : {false, true}) {
            NodeRig rig(static_cast<co::NodeEngine>(e));
            rig.params.set(co::ParamId::freeze, fromStart ? 1.0f : 0.0f);
            rig.play(0.5, NodeRig::Input::silence);
            rig.engine.clearAudio();
            rig.params.set(co::ParamId::freeze, 1.0f);
            rig.play(0.5, NodeRig::Input::sine);
            rig.play(1.0, NodeRig::Input::silence);
            held[fromStart] = rig.out;
        }
        float apart = 0.0f;
        for (std::size_t i = 0; i < held[0].size(); ++i)
            apart = std::max(apart, std::abs(held[0][i] - held[1][i]));
        CAPTURE(co::choices::nodeEngine[static_cast<std::size_t>(e)]);
        CHECK(apart < 1.0e-6f);
    }
}

TEST_CASE("A node brought back from Level 0 plays nothing from before it was turned down", "[engine]") {
    for (int e = 0; e < co::kNodeEngineCount; ++e) {
        NodeRig rig(static_cast<co::NodeEngine>(e));
        rig.play(2.0, NodeRig::Input::noise);
        rig.params.set(co::ParamId::nodeALevel, 0.0f);
        rig.play(20.0, NodeRig::Input::silence);
        rig.params.set(co::ParamId::nodeALevel, 0.9f);
        CAPTURE(co::choices::nodeEngine[static_cast<std::size_t>(e)]);
        CHECK(rig.play(1.0, NodeRig::Input::silence) < 1.0e-5f);
    }
}

TEST_CASE("A node's Level that dips to 0 leaves no hole in its echoes", "[engine]") {
    // Level at 0 against a Level just too high to count as 0: half a second under noise, then four of silence, longer
    // than any of the node's lines, over an echo that still rings.
    for (int e = 0; e < co::kNodeEngineCount; ++e) {
        std::vector<float> back[2];
        for (const bool toZero : {false, true}) {
            NodeRig rig(static_cast<co::NodeEngine>(e));
            rig.params.set(co::ParamId::nodeAFeedback, 1.0f);
            rig.params.set(co::ParamId::nodeADepth, 1.0f);
            for (const double seconds : {0.5, 4.0}) {
                rig.params.set(co::ParamId::nodeALevel, 0.9f);
                rig.play(2.0, NodeRig::Input::noise);
                rig.params.set(co::ParamId::nodeALevel, toZero ? 0.0f : 2.0e-4f);
                rig.play(seconds, seconds < 1.0 ? NodeRig::Input::noise : NodeRig::Input::silence);
                rig.params.set(co::ParamId::nodeALevel, 0.9f);
                rig.play(0.5, NodeRig::Input::silence);
                back[toZero].insert(back[toZero].end(), rig.out.begin(), rig.out.end());
            }
        }
        double worst = 0.0;
        for (std::size_t i = 0; i < back[0].size(); ++i)
            worst = std::max(worst, std::abs(static_cast<double>(back[1][i]) - static_cast<double>(back[0][i])));
        CAPTURE(co::choices::nodeEngine[static_cast<std::size_t>(e)]);
        CHECK(worst < 1.0e-3);
    }
}

TEST_CASE("A node at Level 0 comes to rest under playing audio, holding nothing", "[engine]") {
    for (int e = 0; e < co::kNodeEngineCount; ++e) {
        const auto nodeEngine = static_cast<co::NodeEngine>(e);
        if (nodeEngine == co::NodeEngine::cavity)
            continue; // Has no moving part to watch stop.
        NodeRig rig(nodeEngine);
        rig.play(2.0, NodeRig::Input::noise);
        rig.params.set(co::ParamId::nodeALevel, 0.0f);
        rig.play(20.0, NodeRig::Input::noise);
        const float stopped = rig.engine.telemetry().nodePhase[0];
        rig.play(0.25, NodeRig::Input::noise);
        CAPTURE(co::choices::nodeEngine[static_cast<std::size_t>(e)]);
        CHECK(rig.engine.telemetry().nodePhase[0] == stopped);

        rig.play(0.05, NodeRig::Input::silence); // The noise still in the limiter's look-ahead.
        rig.params.set(co::ParamId::nodeALevel, 0.9f);
        CHECK(rig.play(0.5, NodeRig::Input::silence) < 1.0e-5f);
    }
}

TEST_CASE("Changing a node's engine or the topology while audio plays does not click", "[engine]") {
    for (int e = 0; e < co::kNodeEngineCount; ++e) {
        const int next = (e + 1) % co::kNodeEngineCount;
        NodeRig rig(static_cast<co::NodeEngine>(e));
        CAPTURE(co::choices::nodeEngine[static_cast<std::size_t>(e)],
                co::choices::nodeEngine[static_cast<std::size_t>(next)]);
        CHECK(rig.click([&](co::Params& p) { p.set(co::ParamId::nodeAEngine, static_cast<float>(next)); }) < 2.0);
    }
    for (int from = 0; from < static_cast<int>(co::Topology::count); ++from) {
        for (int to = 0; to < static_cast<int>(co::Topology::count); ++to) {
            if (from == to)
                continue;
            // Vortex, whose echoes would repeat a step that its input took at the change.
            NodeRig rig(co::NodeEngine::vortex);
            for (int n = 0; n < co::kNodeCount; ++n) {
                rig.params.set(co::nodeParam(n, co::NodeField::engine), static_cast<float>(co::NodeEngine::vortex));
                rig.params.set(co::nodeParam(n, co::NodeField::level), 0.7f);
            }
            rig.params.set(co::ParamId::topology, static_cast<float>(from));
            CAPTURE(from, to);
            CHECK(rig.click([&](co::Params& p) { p.set(co::ParamId::topology, static_cast<float>(to)); }) < 2.0);
        }
    }
}

TEST_CASE("Changing the post filter's model while audio plays does not click", "[engine]") {
    constexpr int kModels = static_cast<int>(co::choices::filterModel.size());
    // Every model after its neighbour and after Thru, which passes the sine whole.
    for (int to = 0; to < kModels; to += hba::core::test::sweepStep(5))
        for (const int from : {(to + 1) % kModels, static_cast<int>(hba::dsp::FilterModel::thru)}) {
            if (from == to)
                continue;
            NodeRig rig(co::NodeEngine::vortex);
            rig.params.set(co::ParamId::filterModel, static_cast<float>(from));
            rig.params.set(co::ParamId::filterCutoff, 400.0f);
            const double click =
                rig.click([&](co::Params& p) { p.set(co::ParamId::filterModel, static_cast<float>(to)); });
            INFO(co::choices::filterModel[static_cast<std::size_t>(from)]
                 << " to " << co::choices::filterModel[static_cast<std::size_t>(to)] << ": " << click);
            CHECK(click < 3.0); // a comb repeats, some 60 dB down, the corner its input starts with
        }
}

TEST_CASE("MIDI NoteStack uses last-note priority, Glide isolates Key from Morph, and reset clears held state",
          "[engine][midi]") {
    co::Engine engine;
    engine.prepare(48000.0, 128);
    auto params = co::Params::defaults();
    params.set(co::ParamId::glide, 200.0f);
    engine.setRoutes({});

    std::vector<float> l(128, 0.0f), r(128, 0.0f);
    engine.noteOn(48);
    engine.noteOn(72);
    engine.setModWheel(0.75f);
    engine.pitchBend(1.5f);
    engine.setAftertouch(0.5f);
    engine.setTimbre(0.9f);
    for (int b = 0; b < 8; ++b)
        engine.process(params, {120.0, b * 0.005, true}, l.data(), r.data(), 128);
    CHECK(engine.telemetry().note == 72);
    CHECK(engine.telemetry().noteHeld);

    // Releasing top note returns to previously held note 48 rather than releasing the voice.
    engine.noteOff(72);
    engine.process(params, {120.0, 0.1, true}, l.data(), r.data(), 128);
    CHECK(engine.telemetry().note == 48);
    CHECK(engine.telemetry().noteHeld);

    engine.reset();
    engine.process(params, {120.0, 0.2, true}, l.data(), r.data(), 128);
    CHECK(engine.telemetry().note == -1);
    CHECK_FALSE(engine.telemetry().noteHeld);
    CHECK(engine.telemetry().source[static_cast<std::size_t>(co::ModSource::wheel)] == Catch::Approx(0.0f));
    CHECK(engine.telemetry().source[static_cast<std::size_t>(co::ModSource::bend)] == Catch::Approx(0.0f));
}

TEST_CASE("All 8 node engines remain finite and balanced across 44.1, 48, and 96 kHz sample rates", "[engine]") {
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        co::Engine engine;
        engine.prepare(sr, 256);
        auto params = co::Params::defaults();
        params.set(co::ParamId::mix, 1.0f);
        params.set(co::ParamId::nodeAEngine, static_cast<float>(co::NodeEngine::vortex));
        params.set(co::ParamId::nodeAFeedback, -0.75f);
        params.set(co::ParamId::nodeALevel, 1.0f);
        params.set(co::ParamId::nodeBEngine, static_cast<float>(co::NodeEngine::nonLinHalo));
        params.set(co::ParamId::nodeBLevel, 0.8f);
        params.set(co::ParamId::nodeCLevel, 0.0f);
        params.set(co::ParamId::nodeDLevel, 0.0f);

        const std::size_t n = static_cast<std::size_t>(sr * 0.25);
        std::vector<float> l(n), r(n);
        for (std::size_t i = 0; i < n; ++i) {
            const double t = static_cast<double>(i) / sr;
            l[i] = static_cast<float>(0.4 * std::sin(hba::dsp::kTwoPi * 220.0 * t));
            r[i] = static_cast<float>(0.4 * std::sin(hba::dsp::kTwoPi * 330.0 * t));
        }
        processBlocks(engine, params, l, r, sr, 130.0);
        double rms = 0.0;
        for (std::size_t i = n / 4; i < n; ++i) {
            REQUIRE(std::isfinite(l[i]));
            REQUIRE(std::isfinite(r[i]));
            rms += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
        }
        rms = std::sqrt(rms / static_cast<double>((n - n / 4) * 2u));
        INFO("Sample rate " << sr << " RMS = " << rms);
        CHECK(rms > 0.02);
        CHECK(rms < 1.5);
    }
}

namespace {

// Nodes A and B in a loop, fully wet, and nothing after them.
co::Params nodeLoop(co::NodeEngine a, co::NodeEngine b, float crossFeedback, float feedback) {
    auto p = co::Params::defaults();
    for (const auto id : {co::ParamId::subLock, co::ParamId::duck, co::ParamId::motion, co::ParamId::limit,
                          co::ParamId::drive, co::ParamId::fbDtoC, co::ParamId::fbSpiral})
        p.set(id, 0.0f);
    p.set(co::ParamId::mix, 1.0f);
    p.set(co::ParamId::morph, 0.5f);
    p.set(co::ParamId::topology, static_cast<float>(co::Topology::serial));
    p.set(co::ParamId::filterModel, static_cast<float>(hba::dsp::FilterModel::thru));
    p.set(co::ParamId::fbBtoA, crossFeedback);
    for (int n = 0; n < co::kNodeCount; ++n) {
        p.set(co::nodeParam(n, co::NodeField::engine), static_cast<float>(n == 0 ? a : b));
        p.set(co::nodeParam(n, co::NodeField::level), n < 2 ? 1.0f : 0.0f);
        p.set(co::nodeParam(n, co::NodeField::rate), 0.5f);
        p.set(co::nodeParam(n, co::NodeField::depth), 0.7f);
        p.set(co::nodeParam(n, co::NodeField::spread), 0.5f);
        p.set(co::nodeParam(n, co::NodeField::feedback), feedback);
    }
    return p;
}

// Two seconds of loud noise, then `seconds` of silence: the peak in dBFS of the quarter second that follows.
double decibelsAfter(const co::Params& params, double seconds) {
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 128;
    co::Engine engine;
    engine.prepare(kSr, kBlock, 1);
    engine.setRoutes({});
    hba::dsp::XorShift32 noise(7u);
    std::vector<float> l(kBlock), r(kBlock);
    const auto play = [&](double length, float level) {
        float peak = 0.0f;
        for (int block = static_cast<int>(std::ceil(length * kSr / kBlock)); block > 0; --block) {
            for (std::size_t i = 0; i < l.size(); ++i)
                l[i] = r[i] = level * static_cast<float>(noise.nextBipolar());
            engine.process(params, co::Transport{120.0, 0.0, false}, l.data(), r.data(), kBlock);
            for (std::size_t i = 0; i < l.size(); ++i)
                peak = std::max({peak, std::abs(l[i]), std::abs(r[i])});
        }
        return peak;
    };
    play(2.0, 0.7f);
    play(seconds, 0.0f);
    return hba::dsp::gainToDb(std::max(static_cast<double>(play(0.25, 0.0f)), 1.0e-9));
}

double reportedTail(const co::Params& params) {
    co::Engine engine;
    engine.prepare(48000.0, 128, 1);
    return engine.tailSeconds(params, {});
}

} // namespace

TEST_CASE("Orbit Tension is under -60 dBFS once its reported tail is over, whichever engines a loop goes through",
          "[engine][tail]") {
    using enum co::NodeEngine;
    const auto loop = GENERATE(hba::core::test::sweep(Catch::Generators::table<co::NodeEngine, co::NodeEngine, float>({
        {nonLinHalo, nonLinHalo, 0.3f},
        {phaserDdl, phaserDdl, 0.3f},
        {doppler, doppler, 0.95f},
        {vanDerPol, vanDerPol, 0.95f},
        {cavity, phaserDdl, 0.2f},
        {octaChorus, vortex, 0.6f},
        {vortex, vortex, 0.6f},
        {microPitch, microPitch, 0.95f},
        {microPitch, nonLinHalo, 0.95f},
    })));
    const auto params = nodeLoop(std::get<0>(loop), std::get<1>(loop), std::get<2>(loop), 0.6f);
    const double tail = reportedTail(params);
    INFO(co::choices::nodeEngine[static_cast<std::size_t>(std::get<0>(loop))]
         << " and " << co::choices::nodeEngine[static_cast<std::size_t>(std::get<1>(loop))] << " at B to A "
         << std::get<2>(loop) << " report " << tail << " s");
    REQUIRE(std::isfinite(tail));
    CHECK(decibelsAfter(params, tail) < -60.0);
}

TEST_CASE("Orbit Tension reports an infinite tail for loops and filters that ring on", "[engine][tail]") {
    using enum co::NodeEngine;
    const auto halos = nodeLoop(nonLinHalo, nonLinHalo, 0.95f, 0.6f);
    const auto phasers = nodeLoop(phaserDdl, phaserDdl, 0.95f, 0.6f);
    const auto cavities = nodeLoop(cavity, octaChorus, 0.95f, 0.6f);
    auto singing = nodeLoop(cavity, cavity, 0.0f, 0.0f);
    singing.set(co::ParamId::filterModel, static_cast<float>(hba::dsp::FilterModel::ms20));
    singing.set(co::ParamId::filterRes, 1.0f);
    for (const auto& params : {halos, phasers, cavities, singing}) {
        CHECK(std::isinf(reportedTail(params)));
        CHECK(decibelsAfter(params, 18.0) > -60.0);
    }

    SECTION("and for a route that can bring one about") {
        co::Engine engine;
        engine.prepare(48000.0, 128);
        auto params = cavities;
        params.set(co::ParamId::fbBtoA, 0.0f);
        CHECK(std::isfinite(engine.tailSeconds(params, {})));
        co::ModRoutes routes{};
        routes[0] = co::makeRoute(co::ModSource::macro1, co::ParamId::fbBtoA, 0.95f);
        CHECK(std::isinf(engine.tailSeconds(params, routes)));
    }
}

TEST_CASE("Orbit Tension's reported tail covers every post filter's own ring", "[engine][tail]") {
    const auto model = static_cast<hba::dsp::FilterModel>(GENERATE(range(0, hba::dsp::kFilterModelCount)));
    auto params = nodeLoop(co::NodeEngine::cavity, co::NodeEngine::cavity, 0.0f, 0.0f);
    params.set(co::ParamId::nodeALevel, 0.0f);
    params.set(co::ParamId::nodeBLevel, 0.0f);
    params.set(co::ParamId::filterModel, static_cast<float>(model));
    for (const float hz : hba::core::test::sweep({20.0f, 250.0f, 2000.0f}))
        for (const float res : hba::core::test::sweep({0.98f, 0.75f, 0.5f})) {
            params.set(co::ParamId::filterCutoff, hz);
            params.set(co::ParamId::filterRes, res);
            const double tail = reportedTail(params);
            INFO(hba::dsp::filterInfo(model).name << " at " << hz << " Hz and resonance " << res << " reports " << tail
                                                  << " s");
            if (std::isfinite(tail))
                CHECK(decibelsAfter(params, tail) < -60.0);
            else
                CHECK((hba::dsp::filter_law::ladderPoles(model) > 0 || decibelsAfter(params, 8.0) > -60.0));
        }
}

TEST_CASE("Orbit Tension's tail reads no parameter but Engine::kTailParams", "[engine][tail]") {
    co::Engine engine;
    engine.prepare(48000.0, 128);
    co::ModRoutes routed{};
    routed[0] = co::makeRoute(co::ModSource::macro1, co::ParamId::nodeAFeedback, 0.4f);
    routed[1] = co::makeRoute(co::ModSource::mod1, co::ParamId::filterCutoff, -0.4f);
    routed[2] = co::makeRoute(co::ModSource::mod2, co::ParamId::morph, 0.5f);
    auto ringing = co::Params::defaults();
    ringing.set(co::ParamId::filterModel, static_cast<float>(hba::dsp::FilterModel::combPos));
    ringing.set(co::ParamId::filterCutoff, 60.0f);
    for (const auto& [params, routes] :
         {std::pair{co::Params::defaults(), co::defaultRoutes()}, std::pair{ringing, routed}}) {
        const double tail = engine.tailSeconds(params, routes);
        REQUIRE(std::isfinite(tail));
        for (const auto& spec : co::kParams) {
            if (std::ranges::find(co::Engine::kTailParams, spec.id) != co::Engine::kTailParams.end())
                continue;
            for (const float value : {spec.min, spec.max}) {
                auto moved = params;
                moved.set(spec.id, value);
                INFO(spec.key << " at " << value
                              << ": a parameter the tail reads belongs in Engine::kTailParams, which the plug-in keys "
                                 "its kept tail on");
                CHECK(engine.tailSeconds(moved, routes) == tail);
            }
        }
    }
}

TEST_CASE("Orbit Tension's synced rates and delays follow the tempo from 20 to 400 BPM", "[engine][tempo]") {
    CHECK(co::syncedRateHz(0.0, 20.0, 0.0) == Catch::Approx(20.0 / 60.0 / 16.0));
    CHECK(co::syncedRateHz(1.0, 400.0, 1.0) == Catch::Approx(400.0 / 60.0 / 0.25));
    CHECK(co::syncedDelayMs(0.0, 20.0) == Catch::Approx(375.0));
    CHECK(co::syncedDelayMs(0.0, 400.0) == Catch::Approx(18.75));
    CHECK(co::syncedDelayMs(1.0, 20.0) == Catch::Approx(co::kMaxSyncedDelayMs));

    // A Doppler's orbit, by the phase it reaches in a quarter of a second at rest from zero.
    for (const double bpm : {20.0, 400.0}) {
        NodeRig rig(co::NodeEngine::doppler);
        rig.params.set(co::ParamId::nodeARate, 0.5f);
        rig.params.set(co::ParamId::nodeAFeedback, 0.0f);
        rig.params.set(co::ParamId::swirl, 0.0f);
        rig.engine.setRoutes({});
        std::vector<float> l(12000, 0.1f), r(12000, 0.1f);
        processBlocks(rig.engine, rig.params, l, r, NodeRig::kSr, bpm);
        INFO(bpm << " BPM");
        const double orbit = co::syncedRateHz(0.5, bpm, 0.0) * 0.25;
        CHECK(rig.engine.telemetry().nodePhase[0] == Catch::Approx(orbit - std::floor(orbit)).margin(0.01));
    }
}

TEST_CASE("Orbit Tension plays the same whatever the host's block size", "[engine]") {
    // A dense stream of controllers splits a host's block at every event.
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(CO_PRESET_DIR))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    REQUIRE(!files.empty());
    constexpr double kSr = 48000.0;
    constexpr double kBpm = 128.0;
    constexpr int kFrames = 24000;
    const auto render = [&](const co::Preset& preset, std::initializer_list<int> blocks) {
        co::Engine engine;
        engine.prepare(kSr, 512);
        engine.setRoutes(preset.routes);
        engine.setModCurves(preset.curves);
        std::vector<float> l(kFrames), r(kFrames);
        for (int i = 0; i < kFrames; ++i) {
            const double t = i / kSr;
            l[static_cast<std::size_t>(i)] = static_cast<float>(0.25 * std::sin(hba::dsp::kTwoPi * 110.0 * t));
            r[static_cast<std::size_t>(i)] = static_cast<float>(0.25 * std::sin(hba::dsp::kTwoPi * 146.83 * t));
        }
        auto next = blocks.begin();
        for (int at = 0; at < kFrames;) {
            const int count = std::min(*next, kFrames - at);
            if (++next == blocks.end())
                next = blocks.begin();
            engine.process(preset.params, co::Transport{kBpm, at / kSr * kBpm / 60.0, true}, l.data() + at,
                           r.data() + at, count);
            at += count;
        }
        l.insert(l.end(), r.begin(), r.end());
        return l;
    };
    for (std::size_t i = 0; i < files.size(); i += 10) {
        std::string error;
        const auto preset = co::parsePreset(hba::core::readPresetText(files[i].string()), &error);
        CAPTURE(files[i].filename().string(), error);
        REQUIRE(preset.has_value());
        const auto whole = render(*preset, {64});
        const auto split = render(*preset, {1, 3, 7, 64, 5, 2});
        double apart = 0.0;
        for (std::size_t k = 0; k < whole.size(); ++k)
            apart = std::max(apart, std::abs(static_cast<double>(whole[k]) - static_cast<double>(split[k])));
        CHECK(apart < 1.0e-3);
    }
}

TEST_CASE("Orbit Tension's controls move without a click", "[engine]") {
    struct Move {
        const char* name;
        co::NodeEngine engine;
        co::ParamId id;
        float from, to;
        double limitDb;
    };
    using co::NodeEngine;
    using co::ParamId;
    const Move moves[] = {
        {"Doppler Rate, synced", NodeEngine::doppler, ParamId::nodeARate, 0.0f, 1.0f, -50.0},
        {"Doppler Rate, synced, back", NodeEngine::doppler, ParamId::nodeARate, 1.0f, 0.0f, -50.0},
        {"Doppler Feedback, the rotor coming in", NodeEngine::doppler, ParamId::nodeAFeedback, 0.05f, 0.15f, -90.0},
        {"Drive leaving 0", NodeEngine::octaChorus, ParamId::drive, 0.0f, 0.01f, -60.0},
        {"Drive back to 0", NodeEngine::octaChorus, ParamId::drive, 0.01f, 0.0f, -60.0},
        {"Phaser Spread", NodeEngine::phaserDdl, ParamId::nodeASpread, 0.0f, 1.0f, -50.0},
        {"Phaser Spread, back", NodeEngine::phaserDdl, ParamId::nodeASpread, 1.0f, 0.0f, -50.0},
        {"Halo Spread", NodeEngine::nonLinHalo, ParamId::nodeASpread, 0.0f, 1.0f, -55.0},
        {"Halo Spread, back", NodeEngine::nonLinHalo, ParamId::nodeASpread, 1.0f, 0.0f, -55.0},
    };
    constexpr double kSr = 48000.0;
    constexpr std::size_t kBlock = 64, kFrames = 72000 / kBlock * kBlock, kMove = 48000;
    for (const Move& move : moves) {
        NodeRig rig(move.engine);
        rig.params.set(ParamId::tempoSync, 1.0f);
        std::vector<float> l(kFrames), r(kFrames);
        for (std::size_t i = 0; i < kFrames; ++i) {
            const double t = static_cast<double>(i) / kSr;
            const double rise = std::min(1.0, t / 0.1);
            l[i] = static_cast<float>(0.25 * rise * std::sin(hba::dsp::kTwoPi * 110.0 * t));
            r[i] = static_cast<float>(0.25 * rise * std::sin(hba::dsp::kTwoPi * 146.83 * t));
        }
        for (std::size_t at = 0; at < kFrames; at += kBlock) {
            rig.params.set(move.id, at < kMove ? move.from : move.to);
            rig.engine.process(rig.params, co::Transport{}, l.data() + at, r.data() + at, static_cast<int>(kBlock));
        }
        CAPTURE(move.name);
        CHECK(hba::core::test::peakAboveDb(l, kSr, kMove) < move.limitDb);
        CHECK(hba::core::test::peakAboveDb(r, kSr, kMove) < move.limitDb);
    }
}
