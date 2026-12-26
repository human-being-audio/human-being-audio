// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "bn/engine.h"
#include "bn/lut_adaa.h"
#include "bn/preset.h"

#include <hba/core/preset_canon.h>
#include <hba/core/test/sweep.h>
#include <hba/dsp/limiter.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using Catch::Approx;

namespace {

bn::Params bypassAllSlots(bn::SplitMode mode, bn::QualityMode quality = bn::QualityMode::fast1x) {
    bn::Params p = bn::Params::defaults();
    p[bn::ParamId::splitMode] = static_cast<float>(mode);
    p[bn::ParamId::quality] = static_cast<float>(quality);
    p[bn::ParamId::mix] = 1.0f;
    p[bn::ParamId::subShield] = 0.0f;
    p[bn::ParamId::limit] = 0.0f;
    p[bn::ParamId::busFeedback] = 0.0f;
    p[bn::ParamId::laneAWidth] = 1.0f;
    p[bn::ParamId::laneBWidth] = 1.0f;
    p[bn::ParamId::laneCWidth] = 1.0f;
    p[bn::ParamId::width] = 1.0f;
    p[bn::ParamId::filterHz] = 18000.0f;
    p[bn::ParamId::filterRes] = 0.0f;
    p[bn::ParamId::toneTilt] = 0.0f;
    for (int lane = 0; lane < bn::kLaneCount; ++lane) {
        p[bn::laneModParam(lane, 0)] = static_cast<float>(bn::ModuleKind::bypass);
        p[bn::laneModParam(lane, 1)] = static_cast<float>(bn::ModuleKind::bypass);
    }
    return p;
}

void runBlock(bn::Engine& eng, const std::vector<float>& inL, const std::vector<float>& inR, std::vector<float>& outL,
              std::vector<float>& outR, int blockSize = 128, bn::MidiState midi = {}) {
    const int n = static_cast<int>(inL.size());
    outL.assign(static_cast<std::size_t>(n), 0.0f);
    outR.assign(static_cast<std::size_t>(n), 0.0f);
    double ppq = 0.0;
    const double beatsPerSample = (128.0 / 60.0) / eng.sampleRate();
    for (int pos = 0; pos < n; pos += blockSize) {
        const int len = std::min(blockSize, n - pos);
        bn::TransportState tr{128.0, ppq, true, true};
        bn::MidiState m = midi;
        m.noteOn = (pos == 0) && midi.noteOn;
        eng.process(inL.data() + pos, inR.data() + pos, outL.data() + pos, outR.data() + pos, len, tr, m);
        ppq += static_cast<double>(len) * beatsPerSample;
    }
}

double rmsSlice(const std::vector<float>& buf, int start, int count) {
    double acc = 0.0;
    for (int i = start; i < start + count; ++i) {
        const double v = static_cast<double>(buf[static_cast<std::size_t>(i)]);
        acc += v * v;
    }
    return std::sqrt(acc / static_cast<double>(std::max(1, count)));
}

// What one lane of the STN split plays of a mono sound, no module on it.
std::vector<float> soloStnLane(const std::vector<float>& in, int lane, double sampleRate) {
    bn::Params p = bypassAllSlots(bn::SplitMode::stn, bn::QualityMode::studio2x);
    p[bn::ParamId::splitFocus] = 0.65f;
    p[bn::laneSoloParam(lane)] = 1.0f;
    bn::Engine eng;
    eng.setParams(p);
    eng.setRoutes(bn::ModRoutes{});
    eng.prepare(sampleRate, 256);
    std::vector<float> outL, outR;
    runBlock(eng, in, in, outL, outR, 256);
    return outL;
}

// A steady stereo tone through a control that changes at every segment, as a host would change it between blocks,
// against the same tone with the control left alone.
struct Switching {
    float largestStep = 0.0f, steadyStep = 0.0f; // the largest jump from one sample to the next, in either channel
    float settledError = 0.0f; // from what the control plays when left alone, over the last quarter of each segment
};

Switching playSwitching(const bn::Params& base, bn::ParamId control, const std::vector<int>& sequence, double hz) {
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
        bn::Engine eng;
        eng.setParams(p);
        eng.setRoutes(bn::ModRoutes{});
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

TEST_CASE("A wheel route wraps the envelope start on the first sample of the note", "[engine][motion]") {
    auto p = bn::Params::defaults();
    p[bn::ParamId::mod1Mode] = static_cast<float>(hba::dsp::LaneMode::oneShot);
    p[bn::ParamId::mod1Shape] = static_cast<float>(hba::dsp::LaneWaveform::rampUp);
    p[bn::ParamId::mod1Sustain] = 1;
    p[bn::ParamId::mod1Follow] = 0;
    p[bn::ParamId::mod1On] = 1;
    p[bn::ParamId::mod1Depth] = 1;
    p[bn::ParamId::motion] = 1;
    const auto dest = bn::modDestFor(bn::ParamId::mod1Phase);
    REQUIRE(dest);
    const auto play = [&](float base, float amount, double phase) {
        p[bn::ParamId::mod1Phase] = base;
        bn::ModRoutes routes{};
        routes[0] = bn::ModRoute{bn::ModSource::wheel, *dest, amount, {}};
        bn::Engine engine;
        engine.prepare(48000.);
        engine.setParams(p);
        engine.setRoutes(routes);
        bn::MidiState midi{};
        midi.gate = midi.noteOn = true;
        midi.wheel = 1;
        float in = 0, left = 0, right = 0;
        engine.process(&in, &in, &left, &right, 1, {}, midi);
        CAPTURE(base, amount);
        CHECK(engine.telemetry().modPhases[0] == Approx(phase).margin(1.e-6));
        CHECK(engine.telemetry().modOutputs[0] == Approx(2. * phase - 1.).margin(1.e-6));
    };
    play(90, 0.5f, 0.5);
    play(300, 0.5f, 1. / 12.);
    play(0, -0.5f, 0.75);
}

TEST_CASE("A note already let go in the block it starts in plays its envelope on from Sustain", "[engine][motion]") {
    auto p = bn::Params::defaults();
    p[bn::ParamId::mod1On] = 1;
    p[bn::ParamId::mod1Mode] = static_cast<float>(hba::dsp::LaneMode::oneShot);
    p[bn::ParamId::mod1Rate] = 7; // a quarter note
    p[bn::ParamId::mod1Sustain] = 0.5f;
    bn::Engine engine;
    engine.prepare(48000.);
    engine.setParams(p);
    std::vector<float> in(480), left(480), right(480);
    // 10 ms a block at 120 BPM: 0.02 of the quarter note.
    const auto play = [&](bool noteOn, bool gate) {
        bn::MidiState midi{};
        midi.noteOn = noteOn;
        midi.gate = gate;
        engine.process(in.data(), in.data(), left.data(), right.data(), 480, {.bpm = 120.0}, midi);
        return static_cast<double>(engine.telemetry().modPhases[0]);
    };
    const auto after = [&](int blocks) {
        double phase = 0.0;
        for (int i = 0; i < blocks; ++i)
            phase = play(false, false);
        return phase;
    };
    CHECK(play(true, false) == Approx(0.52).margin(0.002));
    CHECK(after(10) == Approx(0.72).margin(0.002));
    CHECK(after(40) > 0.99);
}

TEST_CASE("Backplane follows the tempo from 20 to 400 BPM", "[engine][tempo]") {
    auto p = bn::Params::defaults();
    p[bn::ParamId::motion] = 0;
    p[bn::ParamId::splitMode] = static_cast<float>(bn::SplitMode::parallel);
    const auto audition = [&](double bpm) {
        return bn::renderAudition(p, bn::ModRoutes{}, bn::defaultModCurves(), bn::defaultLutCurve(),
                                  bn::AuditionLoop::drumBreak, 24000.0, bpm, 1, 0)
            .left;
    };
    // The drums decay in seconds, so what comes before the second hit is the same.
    const auto slow = audition(20.0), middle = audition(60.0), fast = audition(400.0);
    CHECK(slow.size() == 12u * 24000u);
    CHECK(middle.size() == 4u * 24000u);
    CHECK(fast.size() == 14400u);
    const auto firstDifference = [&](const std::vector<float>& take, std::size_t frames) {
        float apart = 0.0f;
        for (std::size_t i = 0; i < frames; ++i)
            apart = std::max(apart, std::abs(take[i] - middle[i]));
        return apart;
    };
    CHECK(firstDifference(slow, 5000) < 1.0e-4f);
    CHECK(firstDifference(fast, 400) < 1.0e-4f);

    p[bn::ParamId::motion] = 1;
    p[bn::ParamId::mod1On] = 1;
    p[bn::ParamId::mod1Mode] = static_cast<float>(hba::dsp::LaneMode::oneShot);
    p[bn::ParamId::mod1Rate] = 7; // a quarter note
    p[bn::ParamId::mod1Sustain] = 1;
    for (const double bpm : {20.0, 30.0, 300.0, 400.0}) {
        bn::Engine engine;
        engine.prepare(48000.);
        engine.setParams(p);
        std::vector<float> in(481), left(481), right(481);
        bn::MidiState midi{};
        midi.gate = midi.noteOn = true;
        engine.process(in.data(), in.data(), left.data(), right.data(), 481, {.bpm = bpm}, midi);
        CAPTURE(bpm);
        CHECK(static_cast<double>(engine.telemetry().modPhases[0]) == Approx(bpm / 60.0 * 0.01).epsilon(1.0e-3));
    }
}

TEST_CASE("3-Way Fuzzy STN reconstructs broadband sines + impulses + noise to < -105 dB", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int total = 24576;
    std::vector<float> inL(total, 0.0f), inR(total, 0.0f);
    std::uint32_t rng = 0x51a7beefu;
    for (int i = 0; i < total; ++i) {
        rng = rng * 1664525u + 1013904223u;
        const double noise = static_cast<double>(static_cast<std::int32_t>(rng)) * (1.0 / 2147483648.0);
        const double sine = std::sin(2.0 * hba::dsp::kPi * 440.0 * static_cast<double>(i) / sr);
        const double imp = (i % 4096 == 1024) ? 0.85 : 0.0;
        inL[static_cast<std::size_t>(i)] = static_cast<float>(0.30 * sine + 0.18 * noise + imp);
        inR[static_cast<std::size_t>(i)] =
            static_cast<float>(0.30 * std::cos(2.0 * hba::dsp::kPi * 660.0 * i / sr) + 0.16 * noise + 0.7 * imp);
    }

    bn::ModRoutes noRoutes{};
    bn::Engine stnEng, parEng;
    stnEng.setParams(bypassAllSlots(bn::SplitMode::stn, bn::QualityMode::studio2x));
    stnEng.setRoutes(noRoutes);
    stnEng.prepare(sr, 256);

    parEng.setParams(bypassAllSlots(bn::SplitMode::parallel, bn::QualityMode::studio2x));
    parEng.setRoutes(noRoutes);
    parEng.prepare(sr, 256);

    REQUIRE(stnEng.latencySamples() == parEng.latencySamples());

    std::vector<float> sL, sR, pL, pR;
    runBlock(stnEng, inL, inR, sL, sR, 256);
    runBlock(parEng, inL, inR, pL, pR, 256);

    const int start = stnEng.latencySamples() + 4096;
    const int count = total - start - 512;
    double errSq = 0.0;
    double refSq = 0.0;
    for (int i = start; i < start + count; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        const double eL = static_cast<double>(sL[idx] - pL[idx]);
        const double eR = static_cast<double>(sR[idx] - pR[idx]);
        errSq += eL * eL + eR * eR;
        refSq += static_cast<double>(pL[idx]) * pL[idx] + static_cast<double>(pR[idx]) * pR[idx];
    }
    const double errDb = 10.0 * std::log10(std::max(errSq, 1.0e-30) / std::max(refSq, 1.0e-30));
    INFO("STN vs Parallel reconstruction error = " << errDb << " dB");
    REQUIRE(errDb < -105.0);
}

TEST_CASE("STN extends the DC and Nyquist bins across the median window", "[engine]") {
    // With repeated edge bins the time and frequency medians agree once the history fills.
    // Both edges belong to lane C. Zero padding would move them to lane A.
    auto p = bypassAllSlots(bn::SplitMode::stn, bn::QualityMode::fast1x);
    p[bn::ParamId::laneCSolo] = 1.0f;
    p[bn::ParamId::filterMode] = static_cast<float>(bn::FilterMode::notch);
    bn::Engine engine;
    engine.setParams(p);
    engine.setRoutes({});
    engine.prepare(48000.0, 73);

    constexpr int count = 8192;
    std::vector<float> dc(count, 0.5f), nyquist(count, 0.25f), left, right;
    for (std::size_t i = 1; i < nyquist.size(); i += 2)
        nyquist[i] = -nyquist[i];
    runBlock(engine, dc, nyquist, left, right, 73);
    REQUIRE(rmsSlice(left, count - 1024, 1024) == Approx(0.5).margin(1.0e-5));
    REQUIRE(rmsSlice(right, count - 1024, 1024) == Approx(0.25).margin(1.0e-5));
}

TEST_CASE("3-Way Fuzzy STN separates pure sine -> Lane A, sharp impulse -> Lane B, white noise -> Lane C", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int total = 32768;
    const auto measureSoloLaneRms = [&](const std::vector<float>& sig, int soloLane) {
        return rmsSlice(soloStnLane(sig, soloLane, sr), 12000, total - 14000);
    };

    // 1. Pure sustained 440 Hz sine -> overwhelmingly Lane A (Sines)
    std::vector<float> sine(total, 0.0f);
    for (int i = 0; i < total; ++i)
        sine[static_cast<std::size_t>(i)] = static_cast<float>(0.5 * std::sin(2.0 * hba::dsp::kPi * 440.0 * i / sr));
    const double sineA = measureSoloLaneRms(sine, 0);
    const double sineB = measureSoloLaneRms(sine, 1);
    const double sineC = measureSoloLaneRms(sine, 2);
    INFO("Sine RMS A=" << sineA << " B=" << sineB << " C=" << sineC);
    REQUIRE(sineA > sineB * 8.0);
    REQUIRE(sineA > sineC * 8.0);

    // 2. Sparse sharp broadband impulses -> overwhelmingly Lane B (Transients)
    std::vector<float> impulses(total, 0.0f);
    for (int i = 14000; i < total - 3000; i += 6144)
        impulses[static_cast<std::size_t>(i)] = 0.95f;
    const double impA = measureSoloLaneRms(impulses, 0);
    const double impB = measureSoloLaneRms(impulses, 1);
    const double impC = measureSoloLaneRms(impulses, 2);
    INFO("Impulse RMS A=" << impA << " B=" << impB << " C=" << impC);
    REQUIRE(impB > impA * 3.0);
    REQUIRE(impB > impC * 2.5);

    // 3. Stationary white noise -> predominantly Lane C (Noise)
    std::vector<float> noise(total, 0.0f);
    std::uint32_t rng = 0x91827364u;
    for (int i = 0; i < total; ++i) {
        rng = rng * 1664525u + 1013904223u;
        noise[static_cast<std::size_t>(i)] =
            static_cast<float>(static_cast<double>(static_cast<std::int32_t>(rng)) * (0.35 / 2147483648.0));
    }
    const double nA = measureSoloLaneRms(noise, 0);
    const double nB = measureSoloLaneRms(noise, 1);
    const double nC = measureSoloLaneRms(noise, 2);
    INFO("Noise RMS A=" << nA << " B=" << nB << " C=" << nC);
    REQUIRE(nC > nA * 2.5);
    REQUIRE(nC > nB * 2.5);
}

TEST_CASE("The STN split puts a sound in the same lanes at every sample rate, as late in milliseconds", "[engine]") {
    struct Sound {
        std::string_view name;
        double (*at)(double seconds);
    };
    static constexpr auto tone = [](double hz, double t) { return std::sin(2.0 * hba::dsp::kPi * hz * t); };
    const std::array<Sound, 3> sounds{{
        {"55 and 82.5 Hz bass", [](double t) { return 0.2 * (tone(55.0, t) + tone(82.5, t)); }},
        {"220, 262 and 330 Hz chord",
         [](double t) { return 0.15 * (tone(220.0, t) + tone(261.63, t) + tone(329.63, t)); }},
        {"kick", [](double t) { return 0.6 * std::exp(-std::fmod(t, 0.3) / 0.06) * tone(50.0, std::fmod(t, 0.3)); }},
    }};
    constexpr double seconds = 1.2;
    for (const double base : hba::core::test::sweep({48000.0, 44100.0})) {
        std::array<std::array<double, 3>, 3> levels{};
        double latencyMs = 0.0;
        for (const double rate : {base, 2.0 * base, 4.0 * base}) {
            bn::Engine eng;
            eng.prepare(rate, 256);
            const double ms = 1000.0 * eng.latencySamples() / rate;
            latencyMs = rate == base ? ms : latencyMs;
            INFO(rate << " Hz: latency " << ms << " ms, at " << base << " Hz " << latencyMs);
            CHECK(ms == Approx(latencyMs).margin(1.0));
            for (std::size_t s = 0; s < sounds.size(); ++s) {
                std::vector<float> in(static_cast<std::size_t>(seconds * rate));
                for (std::size_t i = 0; i < in.size(); ++i)
                    in[i] = static_cast<float>(sounds[s].at(static_cast<double>(i) / rate));
                for (std::size_t lane = 0; lane < 3; ++lane) {
                    const auto out = soloStnLane(in, static_cast<int>(lane), rate);
                    // Two of the kick's bars, once the medians have filled.
                    const double rms = rmsSlice(out, static_cast<int>(0.55 * rate), static_cast<int>(0.6 * rate));
                    const double db = 20.0 * std::log10(std::max(rms, 1.0e-3));
                    if (rate == base)
                        levels[s][lane] = db;
                    INFO(sounds[s].name << " in " << bn::laneRoleName(bn::SplitMode::stn, static_cast<int>(lane))
                                        << ": " << db << " dB, at " << base << " Hz " << levels[s][lane] << " dB");
                    CHECK(db == Approx(levels[s][lane]).margin(0.5));
                }
            }
        }
    }
}

TEST_CASE("Mix=0% exact null across sample rates and Mix=50% notch-free across LR4 crossovers", "[engine]") {
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0}) {
        bn::Params p = bn::Params::defaults();
        p[bn::ParamId::quality] = static_cast<float>(bn::QualityMode::fast1x);
        p[bn::ParamId::splitMode] = static_cast<float>(bn::SplitMode::parallel);
        p[bn::ParamId::subShield] = 0.0f;
        p[bn::ParamId::limit] = 0.0f;
        p[bn::ParamId::mix] = 0.0f;
        bn::ModRoutes noRoutes{};
        bn::Engine eng;
        eng.setParams(p);
        eng.setRoutes(noRoutes);
        eng.prepare(sr, 256);

        const int lat = eng.latencySamples();
        const int total = lat + 4096;
        std::vector<float> inL(static_cast<std::size_t>(total), 0.0f), inR(static_cast<std::size_t>(total), 0.0f);
        for (int i = 0; i < total; ++i) {
            inL[static_cast<std::size_t>(i)] = static_cast<float>(0.4 * std::sin(2.0 * hba::dsp::kPi * 523.0 * i / sr));
            inR[static_cast<std::size_t>(i)] = static_cast<float>(0.4 * std::cos(2.0 * hba::dsp::kPi * 784.0 * i / sr));
        }
        std::vector<float> outL, outR;
        runBlock(eng, inL, inR, outL, outR, 128);

        double maxErr = 0.0;
        for (int i = lat + 256; i < total; ++i) {
            maxErr = std::max(maxErr, std::abs(static_cast<double>(outL[static_cast<std::size_t>(i)]) -
                                               static_cast<double>(inL[static_cast<std::size_t>(i - lat)])));
            maxErr = std::max(maxErr, std::abs(static_cast<double>(outR[static_cast<std::size_t>(i)]) -
                                               static_cast<double>(inR[static_cast<std::size_t>(i - lat)])));
        }
        INFO("sr=" << sr << " maxErr=" << maxErr);
        REQUIRE(maxErr < 1.0e-5);
    }

    // Parallel Mix = 50% at 3-Band LR4 crossovers (180 Hz & 2400 Hz) + Sub Shield (95 Hz) MUST NOT notch!
    constexpr double sr = 48000.0;
    for (double testHz : {95.0, 180.0, 800.0, 2400.0, 6000.0}) {
        bn::Params p = bypassAllSlots(bn::SplitMode::threeBand, bn::QualityMode::studio2x);
        p[bn::ParamId::subShield] = 1.0f;
        p[bn::ParamId::subSplit] = 95.0f;
        p[bn::ParamId::splitLowHz] = 180.0f;
        p[bn::ParamId::splitHighHz] = 2400.0f;
        p[bn::ParamId::mix] = 0.50f;
        p[bn::ParamId::filterHz] = 18000.0f;
        bn::ModRoutes noRoutes{};
        bn::Engine eng;
        eng.setParams(p);
        eng.setRoutes(noRoutes);
        eng.prepare(sr, 256);

        const int total = 24000;
        std::vector<float> in(total, 0.0f), outL, outR;
        for (int i = 0; i < total; ++i)
            in[static_cast<std::size_t>(i)] = static_cast<float>(0.4 * std::sin(2.0 * hba::dsp::kPi * testHz * i / sr));
        runBlock(eng, in, in, outL, outR, 256);
        const double inRms = rmsSlice(in, 12000, 8000);
        const double outRms = rmsSlice(outL, 12000, 8000);
        const double db = 20.0 * std::log10(outRms / std::max(inRms, 1.0e-9));
        INFO("Mix=50% testHz=" << testHz << " gainDb=" << db);
        REQUIRE(std::abs(db) < 0.35);
    }
}

TEST_CASE("All 12 modular FX slots produce bounded musical audio and strict silence on zero input", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int total = 16384;
    std::vector<float> sigL(total, 0.0f), sigR(total, 0.0f), zero(total, 0.0f);
    for (int i = 0; i < total; ++i) {
        const double t = static_cast<double>(i) / sr;
        const double s =
            0.35 * std::sin(2.0 * hba::dsp::kPi * 110.0 * t) + 0.20 * std::sin(2.0 * hba::dsp::kPi * 330.0 * t);
        sigL[static_cast<std::size_t>(i)] = static_cast<float>(s);
        sigR[static_cast<std::size_t>(i)] = static_cast<float>(s * 0.9);
    }

    for (int m = 0; m < static_cast<int>(bn::ModuleKind::count); ++m) {
        bn::Params p = bypassAllSlots(bn::SplitMode::parallel, bn::QualityMode::studio2x);
        p[bn::ParamId::laneAMod1] = static_cast<float>(m);
        p[bn::ParamId::laneAAmt1] = 0.65f;
        p[bn::ParamId::laneATone1] = 0.55f;
        p[bn::ParamId::laneAChar1] = 0.60f;
        p[bn::ParamId::laneASolo] = 1.0f;

        bn::ModRoutes noRoutes{};
        bn::Engine eng;
        eng.setParams(p);
        eng.setRoutes(noRoutes);
        eng.prepare(sr, 256);

        std::vector<float> outL, outR;
        runBlock(eng, sigL, sigR, outL, outR, 256);

        bool allFinite = true;
        float peak = 0.0f;
        for (float v : outL) {
            if (!std::isfinite(v))
                allFinite = false;
            peak = std::max(peak, std::abs(v));
        }
        INFO("Module " << m << " (" << bn::kModuleChoices[static_cast<std::size_t>(m)] << ") peak=" << peak);
        REQUIRE(allFinite);
        REQUIRE(peak > 0.01f);
        REQUIRE(peak < 4.0f);

        // Silence input must produce strict silence (< -120 dBFS) across both Amt=0.0 and Amt=0.95!
        for (float testAmt : {0.0f, 0.95f}) {
            p[bn::ParamId::laneAAmt1] = testAmt;
            eng.setParams(p);
            eng.reset();
            runBlock(eng, zero, zero, outL, outR, 256);
            const double silentRms = rmsSlice(outL, 8000, 4000);
            INFO("Module " << m << " amt=" << testAmt << " silentRms=" << silentRms);
            REQUIRE(silentRms < 1.0e-6);
        }
    }

    // Verify Rattle SAV excites real modal resonance & collision energy on impulsive snare hits (no -40 dB drop!).
    {
        bn::Params p = bypassAllSlots(bn::SplitMode::parallel, bn::QualityMode::studio2x);
        p[bn::ParamId::laneAMod1] = static_cast<float>(bn::ModuleKind::rattleSav);
        p[bn::ParamId::laneAAmt1] = 1.0f;
        p[bn::ParamId::laneATone1] = 0.62f;
        p[bn::ParamId::laneAChar1] = 0.72f;
        p[bn::ParamId::laneASolo] = 1.0f;
        p[bn::ParamId::laneAGain] = static_cast<float>(20.0 * std::log10(3.0));
        bn::Engine eng;
        eng.setParams(p);
        eng.setRoutes(bn::ModRoutes{});
        eng.prepare(sr, 256);
        std::vector<float> hit(total, 0.0f), outL, outR;
        for (int i = 0; i < 4096; ++i)
            hit[static_cast<std::size_t>(i)] = static_cast<float>(0.8 * std::exp(-static_cast<double>(i) / 900.0) *
                                                                  std::sin(2.0 * hba::dsp::kPi * 395.0 * i / sr));
        runBlock(eng, hit, hit, outL, outR, 256);
        const double rRms = rmsSlice(outL, 2200, 3000);
        INFO("Rattle SAV modal resonance RMS = " << rRms);
        REQUIRE(rRms > 0.04);
    }

    // Verify Schumann PLL fractional harmonic ratio (ratio = 1.02) has zero phase-wrap click spikes!
    {
        bn::Params p = bypassAllSlots(bn::SplitMode::parallel, bn::QualityMode::fast1x);
        p[bn::ParamId::laneAMod1] = static_cast<float>(bn::ModuleKind::schumannPll);
        p[bn::ParamId::laneAAmt1] = 1.0f;
        p[bn::ParamId::laneATone1] = 0.26f; // ratio = 1.02 (fractional!)
        p[bn::ParamId::laneAChar1] = 0.35f;
        p[bn::ParamId::laneASolo] = 1.0f;
        bn::Engine eng;
        eng.setParams(p);
        eng.setRoutes(bn::ModRoutes{});
        eng.prepare(sr, 256);
        std::vector<float> outL, outR;
        runBlock(eng, sigL, sigR, outL, outR, 256);
        float maxStep = 0.0f;
        for (int i = 6000; i < total - 1; ++i)
            maxStep =
                std::max(maxStep, std::abs(outL[static_cast<std::size_t>(i + 1)] - outL[static_cast<std::size_t>(i)]));
        INFO("Schumann PLL fractional ratio max sample-to-sample step = " << maxStep);
        REQUIRE(maxStep < 0.25f);
    }
}

TEST_CASE("A slot changing module crossfades the old one into the new, Bypass included, without a click", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int segment = 4096;
    const std::array<bn::ModuleKind, 9> sequence{
        bn::ModuleKind::bypass,         bn::ModuleKind::lutAdaa,   bn::ModuleKind::bodeShift,
        bn::ModuleKind::phaser12,       bn::ModuleKind::bypass,    bn::ModuleKind::zPlane,
        bn::ModuleKind::transientChirp, bn::ModuleKind::bodeShift, bn::ModuleKind::bypass};
    constexpr int total = segment * static_cast<int>(sequence.size());
    std::vector<float> sine(total, 0.0f);
    for (int i = 0; i < total; ++i)
        sine[static_cast<std::size_t>(i)] =
            static_cast<float>(0.5 * std::sin(2.0 * hba::dsp::kPi * 220.0 * static_cast<double>(i) / sr));

    const auto paramsFor = [](bn::ModuleKind kind) {
        bn::Params p = bypassAllSlots(bn::SplitMode::parallel);
        p[bn::ParamId::laneAMod1] = static_cast<float>(kind);
        p[bn::ParamId::laneAAmt1] = 0.8f;
        p[bn::ParamId::laneATone1] = 0.85f;
        p[bn::ParamId::laneAChar1] = 0.5f;
        p[bn::ParamId::laneASolo] = 1.0f;
        return p;
    };
    // Plays the sine through lane A with kindOf(segment) in its first slot, changed between blocks as a host
    // would, and returns the largest sample-to-sample step of the output.
    const auto render = [&](const auto& kindOf) {
        bn::Engine eng;
        eng.setParams(paramsFor(kindOf(0)));
        eng.setRoutes(bn::ModRoutes{});
        eng.prepare(sr, 128);
        std::vector<float> outL(static_cast<std::size_t>(total), 0.0f), outR(static_cast<std::size_t>(total), 0.0f);
        for (int pos = 0; pos < total; pos += 128) {
            eng.setParams(paramsFor(kindOf(pos / segment)));
            const bn::TransportState tr{128.0, 0.0, false, true};
            eng.process(sine.data() + pos, sine.data() + pos, outL.data() + pos, outR.data() + pos, 128, tr, {});
        }
        float step = 0.0f;
        for (int i = 1; i < total; ++i)
            step = std::max(step, std::abs(outL[static_cast<std::size_t>(i)] - outL[static_cast<std::size_t>(i - 1)]));
        return step;
    };

    // Each module alone, never switched: the largest step a steady sine through it makes.
    float steady = 0.0f;
    for (const auto kind : sequence) {
        const float step = render([kind](int) { return kind; });
        UNSCOPED_INFO(bn::kModuleChoices[static_cast<std::size_t>(kind)] << " alone: largest step " << step);
        steady = std::max(steady, step);
    }
    const float switched = render([&](int seg) { return sequence[static_cast<std::size_t>(seg)]; });
    INFO("steady " << steady << ", switched " << switched);
    REQUIRE(switched < 1.2f * steady);
}

TEST_CASE("Split Mode changes without a click, whichever splits it changes between", "[engine][switch]") {
    auto p = bypassAllSlots(bn::SplitMode::stn);
    p[bn::ParamId::laneASolo] = 1.0f;
    for (const double hz : {55.0, 110.0, 440.0}) {
        const auto heard = playSwitching(p, bn::ParamId::splitMode, kEveryChangeOfFour, hz);
        INFO(hz << " Hz: largest step " << heard.largestStep << ", steady " << heard.steadyStep << ", settles within "
                << heard.settledError);
        CHECK(heard.largestStep < heard.steadyStep + 1.5f * kFadeStep);
        CHECK(heard.settledError < 1.0e-4f);
    }
}

TEST_CASE("Filter Mode changes without a click, whichever filters it changes between", "[engine][switch]") {
    auto p = bypassAllSlots(bn::SplitMode::parallel);
    p[bn::ParamId::filterHz] = 300.0f;
    p[bn::ParamId::filterRes] = 0.3f;
    for (const double hz : {55.0, 110.0, 440.0}) {
        const auto heard = playSwitching(p, bn::ParamId::filterMode, kEveryChangeOfFour, hz);
        INFO(hz << " Hz: largest step " << heard.largestStep << ", steady " << heard.steadyStep << ", settles within "
                << heard.settledError);
        CHECK(heard.largestStep < heard.steadyStep + 1.5f * kFadeStep);
        CHECK(heard.settledError < 1.0e-4f);
    }
}

TEST_CASE("Sub Shield turns on and off without a click", "[engine][switch]") {
    auto p = bypassAllSlots(bn::SplitMode::parallel);
    p[bn::ParamId::mix] = GENERATE(0.0f, 0.5f, 1.0f);
    for (const double hz : {55.0, 110.0, 440.0}) {
        const auto heard = playSwitching(p, bn::ParamId::subShield, {0, 1, 0, 1, 0}, hz);
        INFO(hz << " Hz: largest step " << heard.largestStep << ", steady " << heard.steadyStep << ", settles within "
                << heard.settledError);
        CHECK(heard.largestStep < heard.steadyStep + 1.5f * kFadeStep);
        CHECK(heard.settledError < 1.0e-4f);
    }
}

TEST_CASE("Block-size invariance, extreme NaN/Inf resilience, bus feedback stability, and true-peak ceiling",
          "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int total = 12288;
    std::vector<float> inL(total, 0.0f), inR(total, 0.0f);
    for (int i = 0; i < total; ++i) {
        const double t = static_cast<double>(i) / sr;
        inL[static_cast<std::size_t>(i)] = static_cast<float>(0.35 * std::sin(2.0 * hba::dsp::kPi * 220.0 * t));
        inR[static_cast<std::size_t>(i)] = static_cast<float>(0.35 * std::cos(2.0 * hba::dsp::kPi * 330.0 * t));
    }

    // 1. Block-size invariance (16 vs 256 samples).
    bn::Engine e16, e256;
    e16.prepare(sr, 256);
    e256.prepare(sr, 256);
    std::vector<float> o16L, o16R, o256L, o256R;
    runBlock(e16, inL, inR, o16L, o16R, 16);
    runBlock(e256, inL, inR, o256L, o256R, 256);
    double maxDiff = 0.0;
    for (int i = 0; i < total; ++i)
        maxDiff = std::max(maxDiff, std::abs(static_cast<double>(o16L[static_cast<std::size_t>(i)]) -
                                             static_cast<double>(o256L[static_cast<std::size_t>(i)])));
    REQUIRE(maxDiff < 1.0e-5);

    // 2. Extreme NaN / Inf / 1e20 resilience.
    std::vector<float> hostile = inL;
    hostile[2048] = std::numeric_limits<float>::quiet_NaN();
    hostile[2049] = std::numeric_limits<float>::infinity();
    hostile[2050] = -std::numeric_limits<float>::infinity();
    hostile[2051] = 1.0e20f;
    hostile[2052] = -1.0e20f;
    bn::Engine eHostile;
    eHostile.prepare(sr, 256);
    std::vector<float> hL, hR;
    runBlock(eHostile, hostile, hostile, hL, hR, 128);
    for (int i = 0; i < total; ++i) {
        REQUIRE(std::isfinite(hL[static_cast<std::size_t>(i)]));
        REQUIRE(std::isfinite(hR[static_cast<std::size_t>(i)]));
        REQUIRE(std::abs(hL[static_cast<std::size_t>(i)]) < 8.0f);
    }

    // 3. Cross-lane bus feedback at max (0.75) stays strictly bounded and decays cleanly when input stops.
    bn::Params fbP = bn::Params::defaults();
    fbP[bn::ParamId::busFeedback] = 0.75f;
    fbP[bn::ParamId::limit] = 0.0f;
    bn::Engine eFb;
    eFb.setParams(fbP);
    eFb.prepare(sr, 256);
    std::vector<float> burst(48000, 0.0f), fbOutL, fbOutR;
    for (int i = 0; i < 8000; ++i)
        burst[static_cast<std::size_t>(i)] = static_cast<float>(0.5 * std::sin(2.0 * hba::dsp::kPi * 200.0 * i / sr));
    runBlock(eFb, burst, burst, fbOutL, fbOutR, 256);
    for (float v : fbOutL) {
        REQUIRE(std::isfinite(v));
        REQUIRE(std::abs(v) < 6.0f);
    }
    REQUIRE(rmsSlice(fbOutL, 42000, 4000) < 0.02);

    // 4. True-peak limiter compliance under +12 dB output drive & -1.0 dB ceiling.
    bn::Params limP = bn::Params::defaults();
    limP[bn::ParamId::outputGain] = 12.0f;
    limP[bn::ParamId::limit] = 1.0f;
    limP[bn::ParamId::ceiling] = -1.0f;
    const auto res = bn::renderAudition(limP, bn::defaultRoutes(), bn::defaultModCurves(), bn::defaultLutCurve(),
                                        bn::AuditionLoop::drumBreak, sr, 172.0, 1);
    std::vector<float> interleaved;
    interleaved.reserve(res.left.size() * 2);
    for (std::size_t i = 0; i < res.left.size(); ++i) {
        interleaved.push_back(res.left[i]);
        interleaved.push_back(res.right[i]);
    }
    const double tpDb = 20.0 * std::log10(std::max(hba::dsp::stereoTruePeak(interleaved), 1.0e-9));
    INFO("Measured True Peak = " << tpDb << " dBTP");
    REQUIRE(tpDb <= -0.85);
    REQUIRE(res.lastTelemetry.gainReductionDb >= 0.0f);
}

namespace {

// Seconds from the end of a 0.5-amplitude sine burst at `hz` to the last output sample above -90 dBFS, after a
// pre-roll of silence that lets every slot finish fading in.
double burstTailSeconds(bn::Engine& eng, double sr, double hz, double renderSeconds, bn::MidiState midi) {
    const int preRoll = static_cast<int>(0.25 * sr);
    const int burst = static_cast<int>(std::ceil(0.3 * hz) * sr / hz);
    const int end = preRoll + burst;
    const int total = end + static_cast<int>(renderSeconds * sr);
    std::vector<float> in(static_cast<std::size_t>(total), 0.0f);
    for (int i = 0; i < burst; ++i)
        in[static_cast<std::size_t>(preRoll + i)] =
            static_cast<float>(0.5 * std::sin(2.0 * hba::dsp::kPi * hz * static_cast<double>(i) / sr));
    std::vector<float> outL, outR;
    runBlock(eng, in, in, outL, outR, 256, midi);
    const float threshold = static_cast<float>(std::pow(10.0, -90.0 / 20.0));
    int lastLoud = end;
    for (int i = end; i < total; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        if (std::max(std::abs(outL[idx]), std::abs(outR[idx])) > threshold)
            lastLoud = i;
    }
    return static_cast<double>(lastLoud - end) / sr;
}

} // namespace

TEST_CASE("Backplane's reported tail covers every resonant module's ring to -90 dBFS", "[engine][tail]") {
    constexpr double kSr = 44100.0; // the allpass chains ring longest at 1x and the lowest rate
    const bn::ModRoutes noRoutes{};
    // The lowest note stretches Loopback FM's delay to its longest and pulls the PLL and Rattle SAV down.
    bn::MidiState lowNote{};
    lowNote.lastNote = 12;
    lowNote.gate = true;
    struct Case {
        const char* name;
        bn::ModuleKind kind;
        bool both;
        float amt;
        float tone;
        float character;
        double burstHz;
    };
    for (const Case c : {Case{"Post-P1, twice", bn::ModuleKind::postP1, true, 1.0f, 0.0f, 0.0f, 55.0},
                         Case{"Z-Plane", bn::ModuleKind::zPlane, false, 2.0f / 3.0f, 0.0f, 1.0f, 95.0},
                         Case{"12-Pole Phaser", bn::ModuleKind::phaser12, false, 1.0f, 0.0f, 0.0f, 50.0},
                         Case{"Schumann PLL", bn::ModuleKind::schumannPll, false, 1.0f, 0.0f, 1.0f, 110.0},
                         Case{"Bode Shift", bn::ModuleKind::bodeShift, false, 1.0f, 0.25f, 1.0f, 100.0},
                         Case{"Loopback FM", bn::ModuleKind::loopbackFm, false, 1.0f, 0.0f, 0.0f, 110.0},
                         Case{"Transient Chirp", bn::ModuleKind::transientChirp, false, 1.0f, 0.0f, 1.0f, 110.0},
                         Case{"Rattle SAV", bn::ModuleKind::rattleSav, false, 1.0f, 0.0f, 1.0f, 45.0}}) {
        // Lane A takes everything below 800 Hz at full level.
        bn::Params p = bypassAllSlots(bn::SplitMode::threeBand);
        p[bn::ParamId::splitLowHz] = 800.0f;
        for (int slot = 0; slot < (c.both ? 2 : 1); ++slot) {
            p[bn::laneModParam(0, slot)] = static_cast<float>(c.kind);
            p[bn::laneAmtParam(0, slot)] = c.amt;
            p[bn::laneToneParam(0, slot)] = c.tone;
            p[bn::laneCharParam(0, slot)] = c.character;
        }
        bn::Engine eng;
        eng.setParams(p);
        eng.prepare(kSr, 256);
        eng.setRoutes(noRoutes);
        const double reported = eng.tailSeconds(p, noRoutes);
        REQUIRE(std::isfinite(reported));
        const double measured = burstTailSeconds(eng, kSr, c.burstHz, reported + 1.0, lowNote);
        INFO(c.name << ": the burst rings for " << measured << " s; getTailLengthSeconds() reports " << reported
                    << " s. Raise its entry in kSlotTails (engine.cpp) to cover the module's ring");
        CHECK(measured <= reported);
    }

    bn::Params p = bypassAllSlots(bn::SplitMode::stn);
    p[bn::ParamId::filterMode] = static_cast<float>(bn::FilterMode::lowpass);
    p[bn::ParamId::filterHz] = 30.0f;
    p[bn::ParamId::filterRes] = 0.90f;
    bn::Engine eng;
    eng.setParams(p);
    eng.prepare(kSr, 256);
    eng.setRoutes(noRoutes);
    const double reported = eng.tailSeconds(p, noRoutes);
    REQUIRE(std::isfinite(reported));
    const double measured = burstTailSeconds(eng, kSr, 30.0, reported + 1.0, bn::MidiState{});
    INFO("The post SVF at 30 Hz, resonance 90%, behind the STN split rings for "
         << measured << " s; getTailLengthSeconds() reports " << reported
         << " s. Engine::tailSeconds must cover the SVF's ring and the STN's spread");
    CHECK(measured <= reported);
}

TEST_CASE("Backplane reports an infinite tail where it can sound on its own, and follows the routes",
          "[engine][tail]") {
    const bn::ModRoutes noRoutes{};
    bn::Params p = bn::Params::defaults();
    p[bn::ParamId::busFeedback] = 0.0f;
    bn::Engine eng;
    eng.setParams(p);
    eng.prepare(48000.0, 256);
    eng.setRoutes(noRoutes);
    const double finite = eng.tailSeconds(p, noRoutes);
    CHECK(std::isfinite(finite));

    auto fed = p;
    fed[bn::ParamId::busFeedback] = 0.2f;
    CHECK(std::isinf(eng.tailSeconds(fed, noRoutes)));
    auto auditioning = p;
    auditioning[bn::ParamId::auditionLoop] = static_cast<float>(bn::AuditionLoop::drumBreak);
    CHECK(std::isinf(eng.tailSeconds(auditioning, noRoutes)));

    // A route that can open the bus feedback counts as feedback; one that can only close it does not.
    bn::ModRoutes opening{};
    opening[0] = bn::ModMatrix::route(bn::ModSource::macro8, bn::ParamId::busFeedback, 0.65f);
    CHECK(std::isinf(eng.tailSeconds(p, opening)));
    bn::ModRoutes closing{};
    closing[0] = bn::ModMatrix::route(bn::ModSource::macro8, bn::ParamId::busFeedback, -0.65f);
    CHECK(std::isfinite(eng.tailSeconds(p, closing)));

    // A route that can pull the post filter down rings it longer.
    bn::ModRoutes lowering{};
    lowering[0] = bn::ModMatrix::route(bn::ModSource::macro7, bn::ParamId::filterHz, -1.0f);
    CHECK(eng.tailSeconds(p, lowering) > finite);
}

TEST_CASE("Pedal Drive's Tone sweeps through its six pedals without a click", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int block = 16, start = 12000, sweep = 24000, total = start + sweep + 12000;
    std::vector<float> in(total);
    for (std::size_t i = 0; i < in.size(); ++i)
        in[i] = static_cast<float>(0.5 * std::sin(2.0 * hba::dsp::kPi * 60.0 * static_cast<double>(i) / sr));

    const auto largestThirdDifference = [&](auto quality, float amt, auto toneAt) {
        bn::Params p = bypassAllSlots(bn::SplitMode::parallel, quality);
        p[bn::ParamId::laneAMod1] = static_cast<float>(bn::ModuleKind::spiceAdaa);
        p[bn::ParamId::laneAAmt1] = amt;
        p[bn::ParamId::laneAChar1] = 0.0f;
        p[bn::ParamId::laneATone1] = toneAt(0.0);
        p[bn::ParamId::laneASolo] = 1.0f;
        bn::Engine eng;
        eng.setParams(p);
        eng.setRoutes(bn::ModRoutes{});
        eng.prepare(sr, block);
        std::vector<float> left(in.size()), right(in.size());
        for (int at = 0; at < total; at += block) {
            p[bn::ParamId::laneATone1] = toneAt(std::clamp(static_cast<double>(at - start) / sweep, 0.0, 1.0));
            eng.setParams(p);
            eng.process(in.data() + at, in.data() + at, left.data() + at, right.data() + at, block, {}, {});
        }
        double largest = 0.0;
        for (std::size_t i = start; i < left.size(); ++i)
            largest =
                std::max(largest, std::abs(static_cast<double>(left[i]) - 3.0 * static_cast<double>(left[i - 1]) +
                                           3.0 * static_cast<double>(left[i - 2]) - static_cast<double>(left[i - 3])));
        return largest;
    };

    for (const auto quality : {bn::QualityMode::fast1x, bn::QualityMode::studio2x, bn::QualityMode::ultra4x})
        for (const float amt : {0.1f, 0.5f, 1.0f}) {
            double steady = 0.0;
            for (int pedal = 0; pedal < 6; ++pedal)
                steady = std::max(steady, largestThirdDifference(quality, amt, [&](double) {
                                      return (static_cast<float>(pedal) + 0.5f) / 6.0f;
                                  }));
            for (const bool up : {true, false}) {
                const double swept = largestThirdDifference(
                    quality, amt, [&](double at) { return static_cast<float>(up ? at : 1.0 - at); });
                INFO(bn::kQualityChoices[static_cast<std::size_t>(quality)]
                     << ", Amt " << amt << (up ? ", up" : ", down") << ": " << swept << ", the worst pedal held "
                     << steady);
                CHECK(swept < 1.2 * steady + 1.0e-3);
            }
        }
}

TEST_CASE("A module turned up after silence plays nothing it held from before", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int block = 256, second = 188;
    for (int m = 1; m < static_cast<int>(bn::ModuleKind::count); ++m) {
        bn::Params p = bypassAllSlots(bn::SplitMode::parallel, bn::QualityMode::studio2x);
        p[bn::ParamId::laneAMod1] = static_cast<float>(m);
        p[bn::ParamId::laneAAmt1] = 0.8f;
        p[bn::ParamId::laneATone1] = 0.6f;
        p[bn::ParamId::laneAChar1] = 0.7f;
        p[bn::ParamId::laneASolo] = 1.0f;
        bn::Engine eng;
        eng.setParams(p);
        eng.setRoutes(bn::ModRoutes{});
        eng.prepare(sr, block);
        std::uint32_t seed = 1;
        std::array<float, block> in{}, left{}, right{};
        const auto play = [&](int blocks, float level) {
            float peak = 0.0f;
            for (int b = 0; b < blocks; ++b) {
                for (auto& x : in) {
                    seed = seed * 1664525u + 1013904223u;
                    x = level * (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f);
                }
                eng.process(in.data(), in.data(), left.data(), right.data(), block, {}, {});
                for (std::size_t i = 0; i < in.size(); ++i)
                    peak = std::max({peak, std::abs(left[i]), std::abs(right[i])});
            }
            return peak;
        };
        REQUIRE(play(second, 0.5f) > 0.01f);
        p[bn::ParamId::laneAAmt1] = 0.0f;
        eng.setParams(p);
        play(second, 0.5f);
        play(5 * second, 0.0f);
        p[bn::ParamId::laneAAmt1] = 0.8f;
        eng.setParams(p);
        INFO(bn::kModuleChoices[static_cast<std::size_t>(m)]);
        CHECK(play(second, 0.0f) == 0.0f);
    }
}

TEST_CASE("Every module left neutral plays what Bypass does, at any Mix, routing and quality", "[engine]") {
    struct Neutral {
        bn::ModuleKind kind;
        float amt, character;
    };
    constexpr std::array neutrals{
        Neutral{bn::ModuleKind::lutAdaa, 0.5f, 0.0f},     Neutral{bn::ModuleKind::loopbackFm, 0.0f, 0.5f},
        Neutral{bn::ModuleKind::schumannPll, 0.0f, 0.5f}, Neutral{bn::ModuleKind::rattleSav, 0.0f, 0.5f},
        Neutral{bn::ModuleKind::spiceAdaa, 0.0f, 0.5f},   Neutral{bn::ModuleKind::transientChirp, 0.0f, 0.0f},
        Neutral{bn::ModuleKind::bodeShift, 0.0f, 0.5f},   Neutral{bn::ModuleKind::rateFollow, 0.0f, 0.5f},
        Neutral{bn::ModuleKind::phaser12, 0.0f, 0.5f}};
    constexpr double sr = 48000.0;
    constexpr int total = 9000, settled = 5000;
    std::vector<float> in(total);
    for (std::size_t i = 0; i < in.size(); ++i)
        for (const double hz : {500.0, 5000.0, 10000.0, 15000.0})
            in[i] += static_cast<float>(0.05 * std::sin(2.0 * hba::dsp::kPi * hz * static_cast<double>(i) / sr));

    const auto play = [&](bn::Params p) {
        bn::Engine eng;
        eng.setParams(p);
        eng.setRoutes(bn::ModRoutes{});
        eng.prepare(sr, 256);
        std::vector<float> left, right;
        runBlock(eng, in, in, left, right, 256);
        return left;
    };
    const auto levelDb = [&](const std::vector<float>& x, double hz) {
        std::complex<double> sum{};
        for (std::size_t i = settled; i < settled + 3840; ++i)
            sum += static_cast<double>(x[i]) * std::polar(1.0, -2.0 * hba::dsp::kPi * hz * static_cast<double>(i) / sr);
        return 20.0 * std::log10(std::abs(sum) / 1920.0 / 0.05);
    };
    for (const auto quality : {bn::QualityMode::fast1x, bn::QualityMode::studio2x, bn::QualityMode::ultra4x})
        for (const auto mode :
             {bn::SplitMode::stn, bn::SplitMode::threeBand, bn::SplitMode::msSub, bn::SplitMode::parallel})
            for (const float mix : {0.5f, 1.0f}) {
                bn::Params p = bypassAllSlots(mode, quality);
                p[bn::ParamId::mix] = mix;
                const auto bypassed = play(p);
                for (std::size_t n = 0; n < neutrals.size(); ++n) {
                    // Each lane plays another module, one of them in both slots.
                    for (int slot = 0; slot < 4; ++slot) {
                        const auto& neutral = neutrals[(n + static_cast<std::size_t>(slot)) % neutrals.size()];
                        const int lane = slot % 3, place = slot / 3;
                        p[bn::laneModParam(lane, place)] = static_cast<float>(neutral.kind);
                        p[bn::laneAmtParam(lane, place)] = neutral.amt;
                        p[bn::laneCharParam(lane, place)] = neutral.character;
                    }
                    const auto out = play(p);
                    for (const double hz : {500.0, 5000.0, 10000.0, 15000.0}) {
                        INFO(bn::kQualityChoices[static_cast<std::size_t>(quality)]
                             << ", split " << static_cast<int>(mode) << ", Mix " << mix << ", first module "
                             << bn::kModuleChoices[static_cast<std::size_t>(neutrals[n].kind)] << ", " << hz << " Hz");
                        CHECK(levelDb(out, hz) == Approx(levelDb(bypassed, hz)).margin(0.1));
                    }
                }
            }
}

TEST_CASE("Dry and wet both arrive at the latency Backplane reports, at every quality", "[engine]") {
    for (const double sr : {44100.0, 48000.0, 96000.0, 192000.0})
        for (const auto quality : {bn::QualityMode::fast1x, bn::QualityMode::studio2x, bn::QualityMode::ultra4x})
            for (const float mix : {0.0f, 1.0f}) {
                bn::Params p = bypassAllSlots(bn::SplitMode::parallel, quality);
                p[bn::ParamId::mix] = mix;
                bn::Engine eng;
                eng.setParams(p);
                eng.setRoutes(bn::ModRoutes{});
                eng.prepare(sr, 256);
                // A bump far below the filters' corners, whose centre of mass is as late as they are at 0 Hz.
                const int width = static_cast<int>(0.004 * sr), latency = eng.latencySamples();
                std::vector<float> in(static_cast<std::size_t>(latency + 4 * width)), left, right;
                for (int i = 0; i < width; ++i)
                    in[static_cast<std::size_t>(i)] =
                        static_cast<float>(0.25 - 0.25 * std::cos(2.0 * hba::dsp::kPi * i / width));
                runBlock(eng, in, in, left, right, 256);
                const auto centre = [](const std::vector<float>& x) {
                    double moment = 0.0, sum = 0.0;
                    for (std::size_t i = 0; i < x.size(); ++i) {
                        moment += static_cast<double>(i) * static_cast<double>(x[i]);
                        sum += static_cast<double>(x[i]);
                    }
                    return moment / sum;
                };
                INFO(sr << " Hz, " << bn::kQualityChoices[static_cast<std::size_t>(quality)] << ", Mix " << mix);
                // Post Filter's lowpass, open at 18 kHz, is another 12.5 microseconds late.
                CHECK(centre(left) - centre(in) == Approx(latency).margin(1.0 + 13.0e-6 * sr));
            }
}

TEST_CASE("Sweeping LUT mix and Spice drive across 1e-5 produces no latency jump or stale-state click", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int blockSize = 64;
    constexpr int numBlocks = 96;
    constexpr int total = blockSize * numBlocks;
    // Use a 3 kHz sine so even a 1-sample latency jump creates a large step (~0.20) on a 0.5-amp wave.
    constexpr double freqHz = 3000.0;
    const double naturalMaxStep = 0.5 * 2.0 * hba::dsp::kPi * freqHz / sr; // ~0.196 -> 1-sample jump doubles it
    std::vector<float> sine(static_cast<std::size_t>(total), 0.0f);
    for (int i = 0; i < total; ++i)
        sine[static_cast<std::size_t>(i)] =
            static_cast<float>(0.5 * std::sin(2.0 * hba::dsp::kPi * freqHz * static_cast<double>(i) / sr));

    // Helper: sweeps a target parameter from 0.0 across 1e-5 up to 0.02 and back to 0.0 on a steady sine,
    // returning the worst sample-to-sample second-difference spike after warmup (latency + settle).
    const auto measureSweepMaxSecondDiff = [&](bn::ModuleKind kind, bn::ParamId sweptParam, float baseAmt,
                                               float baseTone, float baseChar) {
        bn::Params p = bypassAllSlots(bn::SplitMode::parallel, bn::QualityMode::fast1x);
        p[bn::ParamId::laneAMod1] = static_cast<float>(kind);
        p[bn::ParamId::laneAAmt1] = baseAmt;
        p[bn::ParamId::laneATone1] = baseTone;
        p[bn::ParamId::laneAChar1] = baseChar;
        p[bn::ParamId::laneASolo] = 1.0f;
        p[bn::ParamId::laneAGain] = static_cast<float>(20.0 * std::log10(3.0)); // compensate 1/3 parallel bus
        p[sweptParam] = 0.0f;

        bn::Engine eng;
        eng.setParams(p);
        eng.setRoutes(bn::ModRoutes{});
        eng.prepare(sr, blockSize);

        std::vector<float> outL(static_cast<std::size_t>(total), 0.0f), outR(static_cast<std::size_t>(total), 0.0f);
        for (int b = 0; b < numBlocks; ++b) {
            float val = 0.0f;
            if (b >= 32 && b < 48) {
                // Ramp smoothly across 0 -> 1e-5 -> 0.02
                const float t = static_cast<float>(b - 31) / 16.0f;
                val = t * t * 0.02f;
            } else if (b >= 48 && b < 64) {
                // Ramp smoothly back 0.02 -> 1e-5 -> 0
                const float t = static_cast<float>(64 - b) / 16.0f;
                val = t * t * 0.02f;
            } else if (b >= 68 && b < 76) {
                // Deliberate tiny step right across 1e-5 threshold: 0 -> 2e-5 -> 0
                val = (b % 2 == 0) ? 2.0e-5f : 0.0f;
            }
            p[sweptParam] = val;
            eng.setParams(p);
            const int pos = b * blockSize;
            const bn::TransportState tr{128.0, 0.0, false, true};
            eng.process(sine.data() + pos, sine.data() + pos, outL.data() + pos, outR.data() + pos, blockSize, tr, {});
        }

        const int start = eng.latencySamples() + 16 * blockSize;
        double maxD2 = 0.0;
        for (int i = start; i < total - 1; ++i) {
            const auto idx = static_cast<std::size_t>(i);
            const double d2 = std::abs(static_cast<double>(outL[idx + 1]) - 2.0 * static_cast<double>(outL[idx]) +
                                       static_cast<double>(outL[idx - 1]));
            maxD2 = std::max(maxD2, d2);
        }
        return maxD2;
    };

    // Pure 3 kHz 0.5-amp sine has theoretical max |x[n+1] - 2x[n] + x[n-1]| = 0.5 * (2*pi*3000/48000)^2 ~= 0.077.
    // A 1-sample latency jump causes a discontinuity spike > 0.25; a 2-3 sample jump > 0.45.
    const double lutD2 = measureSweepMaxSecondDiff(bn::ModuleKind::lutAdaa, bn::ParamId::laneAChar1, 0.75f, 0.5f, 0.0f);
    INFO("LutAdaaModule mix sweep across 1e-5 max |d2| = " << lutD2 << " (naturalMaxStep=" << naturalMaxStep << ")");
    REQUIRE(lutD2 < 0.14);

    // Spice Mint (2-sample total ADAA2 delay)
    const double spiceMintD2 =
        measureSweepMaxSecondDiff(bn::ModuleKind::spiceAdaa, bn::ParamId::laneAAmt1, 0.0f, 0.05f, 0.4f);
    INFO("SpiceAdaaModule (Mint) drive sweep across 1e-5 max |d2| = " << spiceMintD2);
    REQUIRE(spiceMintD2 < 0.14);

    // Spice Chili (3-sample total ADAA2 delay)
    const double spiceChiliD2 =
        measureSweepMaxSecondDiff(bn::ModuleKind::spiceAdaa, bn::ParamId::laneAAmt1, 0.0f, 0.95f, 0.4f);
    INFO("SpiceAdaaModule (Chili) drive sweep across 1e-5 max |d2| = " << spiceChiliD2);
    REQUIRE(spiceChiliD2 < 0.14);

    // Spice foldAmt (Char) sweep across 1e-4 at moderate drive
    const double spiceFoldD2 =
        measureSweepMaxSecondDiff(bn::ModuleKind::spiceAdaa, bn::ParamId::laneAChar1, 0.35f, 0.05f, 0.0f);
    INFO("SpiceAdaaModule foldAmt sweep across 1e-4 max |d2| = " << spiceFoldD2);
    REQUIRE(spiceFoldD2 < 0.18);
}

TEST_CASE("Backplane holds a short burst under the true-peak ceiling across block boundaries", "[engine]") {
    constexpr std::string_view burst = "+++-+++-+-+-+---+-+-+-+--+-+";
    auto p = bypassAllSlots(bn::SplitMode::parallel);
    p[bn::ParamId::mix] = 0;
    p[bn::ParamId::limit] = 1;
    p[bn::ParamId::outputGain] = 12;
    p[bn::ParamId::ceiling] = -6;
    for (double rate : {44100., 48000., 96000.}) {
        bn::Engine engine;
        engine.setParams(p);
        engine.setRoutes({});
        engine.prepare(rate, 256);
        std::vector<float> in(4096), silence(in.size()), left, right;
        for (std::size_t i = 0; i < burst.size(); ++i)
            in[240 + i] = (burst[i] == '+' ? 1.f : -1.f) * (i + 5 >= burst.size() ? 1.f : 0.125f);
        runBlock(engine, in, silence, left, right, 256);
        std::vector<float> audio;
        for (std::size_t i = 0; i < left.size(); ++i) {
            audio.push_back(left[i]);
            audio.push_back(right[i]);
        }
        const double peak = hba::dsp::gainToDb(hba::dsp::stereoTruePeak(audio));
        CAPTURE(rate, peak);
        CHECK(peak > -6.1);
        CHECK(peak <= -6.);
    }
}

TEST_CASE("The spectral split plays the same bits at any block size", "[engine]") {
    for (const double sr : {48000.0, 192000.0}) {
        auto p = bypassAllSlots(bn::SplitMode::stn, bn::QualityMode::studio2x);
        p[bn::ParamId::laneAGain] = -3.0f;
        p[bn::ParamId::laneCGain] = 4.0f;
        std::vector<float> inL, inR;
        for (int i = 0; i < static_cast<int>(sr * 0.25); ++i) {
            const double t = static_cast<double>(i) / sr;
            const double hit = std::exp(-std::fmod(t, 0.0625) / 0.004) * std::sin(9000.0 * t * t * 40.0);
            inL.push_back(static_cast<float>(0.3 * std::sin(1382.3 * t) + 0.3 * hit));
            inR.push_back(static_cast<float>(0.3 * std::sin(1394.9 * t) - 0.2 * hit));
        }
        const auto play = [&](int blockSize) {
            bn::Engine eng;
            eng.setParams(p);
            eng.setRoutes(bn::ModRoutes{});
            eng.prepare(sr, 512);
            std::array<std::vector<float>, 2> out;
            runBlock(eng, inL, inR, out[0], out[1], blockSize);
            return out;
        };
        const auto whole = play(512);
        REQUIRE(rmsSlice(whole[0], static_cast<int>(sr * 0.125), static_cast<int>(sr * 0.1)) > 0.05);
        for (const int blockSize : {16, 48, 128, 400}) {
            CAPTURE(sr, blockSize);
            CHECK(play(blockSize) == whole);
        }
    }
}

TEST_CASE("Backplane plays every factory preset the same whatever the host's block size", "[engine]") {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(BN_PRESETS_DIR))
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
    const auto render = [&](const bn::Preset& preset, int block) {
        bn::Engine engine;
        engine.setParams(preset.params);
        engine.setRoutes(preset.routes);
        engine.setModCurves(preset.curves);
        engine.setLutCurve(preset.lutCurve);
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
        const auto preset = bn::parsePreset(hba::core::readPresetText(files[f]), &error);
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
