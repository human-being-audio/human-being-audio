// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "capture_ring.h"
#include "rc/engine.h"
#include "transient_kit.h"

#include <hba/dsp/ballistic.h>
#include <hba/dsp/biquad.h>
#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>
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

// An engine played block by block from a parameter set and a transport, with nothing or a hit coming in.
struct Rig {
    static constexpr int kBlock = 64;

    rc::Engine engine;
    rc::Params params = rc::Params::defaults();
    rc::Transport transport{120.0, 0.0, true};
    std::vector<float> left = std::vector<float>(kBlock), right = std::vector<float>(kBlock);
    int launches = 0;
    bool wasActive = false;
    float lastProgress = 0.0f;
    float step = 0.0f, last = 0.0f; // the largest step from one output sample to the next since `step` was cleared
    std::vector<float> heard;       // the left output since it was cleared

    Rig() {
        engine.prepare(kSr, kBlock);
        engine.setRoutes({});
        params[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::perform);
        params[rc::ParamId::source] = static_cast<float>(rc::SourceMode::automatic);
        params[rc::ParamId::spaceMix] = 0.0f;
    }

    // Plays for `seconds`, fed `input` (from the time since it was called), and returns the loudest sample.
    float play(double seconds, const std::function<float(double)>& input = {}) {
        float peak = 0.0f;
        const int blocks = static_cast<int>(std::ceil(seconds * kSr / kBlock));
        for (int b = 0; b < blocks; ++b) {
            for (int i = 0; i < kBlock; ++i)
                left[static_cast<std::size_t>(i)] = right[static_cast<std::size_t>(i)] =
                    input ? input((b * kBlock + i) / kSr) : 0.0f;
            engine.process(params, transport, left.data(), right.data(), kBlock);
            transport.ppq += transport.bpm / 60.0 * kBlock / kSr;
            const auto& t = engine.telemetry();
            if (t.phraseActive && (!wasActive || t.phraseProgress < lastProgress - 0.3f))
                ++launches;
            wasActive = t.phraseActive;
            lastProgress = t.phraseProgress;
            for (int i = 0; i < kBlock; ++i) {
                peak = std::max(
                    {peak, std::abs(left[static_cast<std::size_t>(i)]), std::abs(right[static_cast<std::size_t>(i)])});
                step = std::max(step, std::abs(left[static_cast<std::size_t>(i)] - last));
                last = left[static_cast<std::size_t>(i)];
                heard.push_back(last);
            }
        }
        return peak;
    }

    // Presses Fire for one block and plays the phrase it launches.
    float fire(double seconds) {
        params[rc::ParamId::fire] = 1.0f;
        const float first = play(kBlock / kSr);
        params[rc::ParamId::fire] = 0.0f;
        return std::max(first, play(seconds));
    }

    float source(rc::ModSource s) const { return engine.telemetry().source[static_cast<std::size_t>(s)]; }
};

// A hit at `hz`, struck as the input starts.
std::function<float(double)> hitAt(double hz, double amp = 0.7) {
    return [=](double t) { return static_cast<float>(amp * std::sin(6.2831853 * hz * t) * std::exp(-t * 18.0)); };
}

// How much of `x` is at `hz`: its power there over a Hann window.
double powerAt(const std::vector<float>& x, double hz) {
    double re = 0.0, im = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double window =
            0.5 - 0.5 * std::cos(6.2831853 * static_cast<double>(i) / static_cast<double>(x.size() - 1));
        const double angle = 6.2831853 * hz * static_cast<double>(i) / kSr;
        re += window * static_cast<double>(x[i]) * std::cos(angle);
        im += window * static_cast<double>(x[i]) * std::sin(angle);
    }
    return re * re + im * im;
}

// What a captured hit measures from its first `frames` frames alone.
struct Measured {
    double rms = 0.0;
    std::array<float, 8> imprint{};

    Measured(const rc::UserSample& hit, int frames, double sr) {
        const int n = std::min(frames, static_cast<int>(0.060 * sr));
        double sum = 0.0;
        for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i)
            sum += 0.5 *
                   (static_cast<double>(hit.left[i]) * hit.left[i] + static_cast<double>(hit.right[i]) * hit.right[i]);
        rms = std::clamp(std::sqrt(sum / n), 0.02, 0.70);
        rc::computeSpectralImprint(hit.left.data(), hit.right.data(), frames, rc::ImprintCoefs::make(sr), sr, imprint);
    }
};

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

TEST_CASE("Engine: the kit's snare keeps its wires' share of the hit at every sample rate", "[engine]") {
    // The wires around 2650 Hz over the shell below 400 Hz, in the hit as the engine reports its picture.
    const auto share = [](double sr) {
        rc::TransientKit kit;
        kit.prepare(sr);
        const auto wires = hba::dsp::SvfCoefs::make(2650.0, 1.0, sr),
                   shell = hba::dsp::SvfCoefs::make(400.0, 0.7071, sr);
        std::array<hba::dsp::SvfState, 4> state{};
        double high = 0.0, low = 0.0;
        for (int i = 0; i < kit.length(); ++i) {
            double l = 0.0, r = 0.0;
            kit.readHermite(static_cast<int>(rc::KitHit::snare), i, l, r);
            const double w = state[1].bandpass(wires, state[0].bandpass(wires, 0.5 * (l - r)));
            const double s = state[3].lowpass(shell, state[2].lowpass(shell, 0.5 * (l + r)));
            high += w * w;
            low += s * s;
        }
        return 10.0 * std::log10(high / low);
    };
    const double reference = share(48000.0);
    for (const double sr : {44100.0, 96000.0, 192000.0}) {
        const double here = share(sr);
        INFO(reference << " dB at 48 kHz, " << here << " at " << sr);
        CHECK(std::abs(here - reference) < 1.5);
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

TEST_CASE("Env falls 90% in its Release however loud the input", "[engine]") {
    constexpr int kBlock = 48;
    for (const float sens : {6.0f, 18.0f}) {
        CAPTURE(sens);
        rc::Engine engine;
        engine.prepare(kSr, kBlock);
        auto params = rc::Params::defaults();
        params[rc::ParamId::envSens] = sens;
        params[rc::ParamId::envRelease] = 260.0f;
        const auto env = [&engine] { return engine.telemetry().source[static_cast<std::size_t>(rc::ModSource::env)]; };
        const auto playMs = [&](int count, float level) {
            for (int i = 0; i < count; ++i) {
                std::vector<float> left(kBlock, level), right(kBlock, level);
                engine.process(params, {}, left.data(), right.data(), kBlock);
            }
        };
        playMs(1000, 1.0f);
        CHECK(env() > 0.999f);
        CHECK(engine.telemetry().envLevel > 0.999f);
        int fell = 0;
        while (env() > 0.1f) {
            REQUIRE(fell < 2000);
            playMs(1, 0.0f);
            ++fell;
        }
        CHECK(std::abs(fell - 260) < 4);
        CHECK(engine.telemetry().envLevel < 0.11f);
    }
}

TEST_CASE("A sample that is not a number plays as silence, from the input or the sidechain", "[engine]") {
    constexpr int kBlock = 64;
    constexpr int kFrames = 48000;
    struct Take {
        std::vector<float> heard;
        float envelope = 0.0f;
        bool captured = false;
    };
    // Broken beats into both, with `x` in place of one sample of the input or the sidechain, on a hit.
    const auto playWith = [](float x, bool sidechain) {
        rc::Engine engine;
        engine.prepare(kSr, kBlock);
        auto params = rc::Params::defaults();
        params[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::audio);
        params[rc::ParamId::source] = static_cast<float>(rc::SourceMode::live);
        params[rc::ParamId::envSource] =
            static_cast<float>(sidechain ? rc::EnvSource::sidechain : rc::EnvSource::input);
        engine.setRoutes({{{rc::ModSource::env, *rc::modDestFor(rc::ParamId::filterCutoff), 0.5f}}});
        std::vector<float> left(kFrames), right(kFrames);
        fillBreakPulse(left, right, kSr, 140.0);
        auto scLeft = left, scRight = right;
        (sidechain ? scLeft : left)[20800] = x;
        for (int at = 0; at < kFrames; at += kBlock)
            engine.process(params, {140.0, at * 140.0 / 60.0 / kSr, true}, left.data() + at, right.data() + at, kBlock,
                           scLeft.data() + at, scRight.data() + at);
        return Take{std::move(left), engine.telemetry().envLevel, engine.telemetry().capturedLive};
    };
    for (const bool sidechain : {false, true}) {
        const Take silent = playWith(0.0f, sidechain);
        REQUIRE(silent.captured);
        REQUIRE(silent.envelope > 0.0f);
        for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
            const Take take = playWith(bad, sidechain);
            INFO(bad << " in the " << (sidechain ? "sidechain" : "input"));
            CHECK(take.envelope == silent.envelope);
            std::size_t apart = 0;
            for (std::size_t i = 0; i < take.heard.size(); ++i)
                apart += take.heard[i] == silent.heard[i] ? 0u : 1u;
            CHECK(apart == 0);
        }
    }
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

TEST_CASE("A new engine and a reset one start on the target note, and glide to the next", "[engine][glide]") {
    const auto note = [](const Rig& rig) { return 69.0 + 12.0 * std::log2(rig.engine.telemetry().targetHz / 440.0); };
    Rig rig;
    rig.params[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
    rig.params[rc::ParamId::targetNote] = 60.0f;
    rig.params[rc::ParamId::glideMs] = 200.0f;
    rig.params[rc::ParamId::fire] = 1.0f;
    rig.play(Rig::kBlock / kSr);
    CHECK(note(rig) == Catch::Approx(60.0).margin(1e-3));

    rig.params[rc::ParamId::targetNote] = 48.0f;
    rig.play(Rig::kBlock / kSr);
    CHECK(note(rig) > 55.0);
    rig.play(2.0);
    CHECK(note(rig) == Catch::Approx(48.0).margin(0.01));

    // A played key's note is let go with the reset, so nothing glides from it.
    rig.params[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::midi);
    rig.engine.noteOn(72);
    rig.play(2.0);
    REQUIRE(note(rig) == Catch::Approx(72.0).margin(0.01));
    rig.engine.reset();
    rig.play(Rig::kBlock / kSr);
    CHECK(note(rig) == Catch::Approx(48.0).margin(1e-3));
}

TEST_CASE("MIDI notes do not trigger phrases or hijack Target Pitch outside MIDI trigger mode", "[engine][midi]") {
    using P = rc::ParamId;
    for (const auto mode : {rc::TriggerMode::perform, rc::TriggerMode::autoBar, rc::TriggerMode::audio}) {
        CAPTURE(static_cast<int>(mode));
        Rig rig;
        rig.params[P::trigger] = static_cast<float>(mode);
        rig.params[P::source] = static_cast<float>(rc::SourceMode::internal);
        rig.params[P::targetNote] = 48.0f;
        rig.params[P::glideMs] = 0.0f;
        rig.params[P::fire] = 0.0f;
        rig.params[P::latch] = 0.0f;
        rig.transport.playing = false;
        rig.play(0.05);

        rig.engine.noteOn(72);
        const float peak = rig.play(0.25);
        CHECK(peak < 1.0e-5f);
        CHECK_FALSE(rig.engine.telemetry().phraseActive);
        const double playedNote = 69.0 + 12.0 * std::log2(rig.engine.telemetry().targetHz / 440.0);
        CHECK(playedNote == Catch::Approx(48.0).margin(0.01));
    }
}

TEST_CASE("The engine reports each hit of a phrase where the solver places it", "[engine][telemetry]") {
    using P = rc::ParamId;
    rc::Params params = rc::Params::defaults();
    params[P::source] = static_cast<float>(rc::SourceMode::internal);
    params[P::trigger] = static_cast<float>(rc::TriggerMode::midi);
    params[P::releaseMode] = static_cast<float>(rc::ReleaseMode::snap); // Beat 1's own hit is not the phrase's
    params[P::dynamics] = 0.6f;
    params[P::fire] = 1.0f;
    const double bpm = 140.0, spanBeats = rc::resolvedSpanBeats(params.choice(P::span));
    const auto frames = static_cast<std::int64_t>(std::llround(spanBeats * 60.0 / bpm * kSr));
    std::vector<std::pair<double, double>> expected;
    hba::dsp::BallisticSolver solver;
    solver.prepare(kSr);
    const auto bp = params.ballisticParams(bpm);
    solver.launch(frames, bp);
    for (std::int64_t f = 0; f < frames && solver.active(); ++f)
        if (const auto st = solver.step(bp); st.triggered)
            expected.emplace_back(static_cast<double>(f) + st.triggerFrac,
                                  rc::ballisticDynamicsGain(static_cast<double>(f) / static_cast<double>(frames), 0.6));

    rc::Engine engine;
    constexpr int kBlock = rc::Engine::kControlInterval;
    engine.prepare(kSr, kBlock);
    engine.setRoutes({});
    std::vector<rc::PhraseHit> hits;
    std::array<float, kBlock> l{}, r{};
    for (std::int64_t at = 0; at < frames + 4800; at += kBlock) {
        const int before = engine.telemetry().phraseHit.count;
        engine.process(params, {bpm, static_cast<double>(at) * bpm / 60.0 / kSr, true}, l.data(), r.data(), kBlock);
        auto hit = engine.telemetry().phraseHit;
        REQUIRE(hit.count - before <= 1);
        if (hit.count == before)
            continue;
        hit.offset += static_cast<double>(at);
        hits.push_back(hit);
    }
    REQUIRE(hits.size() == expected.size());
    for (std::size_t i = 0; i < hits.size(); ++i) {
        CAPTURE(i);
        CHECK(hits[i].offset == Catch::Approx(expected[i].first).margin(1e-3));
        CHECK(hits[i].gain == Catch::Approx(expected[i].second).epsilon(0.01));
        CHECK(hits[i].note == Catch::Approx(params[P::targetNote]).margin(1e-3));
    }
    engine.reset();
    CHECK(engine.telemetry().phraseHit.count == 0);
}

TEST_CASE("Auto Bar launches a phrase in every cycle, one as long as the cycle too", "[engine][trigger]") {
    struct Case {
        float span, cycle;
        double beatsEach;
    };
    // 2 beats, 1 bar and 2 bars, in cycles of 1, 2 and 4 bars.
    for (const Case c : {Case{3, 0, 4}, Case{4, 0, 4}, Case{4, 1, 8}, Case{5, 0, 8}, Case{5, 1, 8}, Case{5, 2, 16}}) {
        CAPTURE(c.span, c.cycle);
        Rig rig;
        rig.params[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::autoBar);
        rig.params[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
        rig.params[rc::ParamId::span] = c.span;
        rig.params[rc::ParamId::cycle] = c.cycle;
        rig.play(32.0 * 60.0 / rig.transport.bpm - 0.01);
        CHECK(rig.launches == static_cast<int>(32.0 / c.beatsEach));
    }

    SECTION("and on every lap of a host's one-bar loop") {
        // A bar of a one-bar cycle, and the last bar of a two-bar one.
        for (const float cycle : {0.0f, 1.0f}) {
            CAPTURE(cycle);
            Rig rig;
            rig.params[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::autoBar);
            rig.params[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
            rig.params[rc::ParamId::span] = 4.0f;
            rig.params[rc::ParamId::cycle] = cycle;
            for (int lap = 0; lap < 4; ++lap) {
                rig.transport.ppq = 12.0;
                rig.play(1.99);
            }
            CHECK(rig.launches == 4);
        }
    }
}

TEST_CASE("A host's reset keeps the hit Freeze holds, and forgets one it does not", "[engine][capture]") {
    for (const bool frozen : {true, false}) {
        CAPTURE(frozen);
        Rig rig;
        rig.play(0.5, hitAt(180.0));
        rig.params[rc::ParamId::freeze] = frozen ? 1.0f : 0.0f;
        rig.play(0.1);
        rc::UserSample before, after;
        REQUIRE(rig.engine.copyActiveLiveSample(before));

        rig.engine.reset();
        CHECK(rig.engine.copyActiveLiveSample(after) == frozen);
        rig.play(0.1);
        CHECK(rig.engine.telemetry().capturedLive == frozen);
        if (frozen) {
            CHECK(after.left == before.left);
            // Another hit passing does not take its place.
            rig.play(0.5, hitAt(2400.0));
            REQUIRE(rig.engine.copyActiveLiveSample(after));
            CHECK(after.left == before.left);
        }
    }
}

TEST_CASE("A captured hit plays however long the track has been silent since", "[engine][capture]") {
    const auto after = [](double silence) {
        Rig rig;
        rig.params[rc::ParamId::fusionDrive] = 0.0f;
        rig.params[rc::ParamId::subLevel] = 0.0f;
        rig.play(0.4, hitAt(180.0));
        rig.play(silence);
        return rig.fire(0.6);
    };
    const float soon = after(0.5);
    REQUIRE(soon > 0.1f);
    for (const double silence : {2.0, 2.6, 5.0}) {
        CAPTURE(silence);
        CHECK(after(silence) > 0.7f * soon);
    }
}

TEST_CASE("One hit takes one place in the history, however many phrases play it", "[engine][capture]") {
    Rig rig;
    rig.params[rc::ParamId::span] = 0.0f;
    rig.play(0.3, hitAt(180.0));
    REQUIRE(rig.engine.telemetry().hitSlotCount == 1);
    for (int phrase = 0; phrase < 4; ++phrase)
        REQUIRE(rig.fire(0.4) > 0.05f);
    CHECK(rig.engine.telemetry().hitSlotCount == 1);
    rig.play(0.4, hitAt(400.0));
    CHECK(rig.engine.telemetry().hitSlotCount == 2);
}

TEST_CASE("A hit still coming in is read at its own level and imprint, never at a former hit's", "[engine][capture]") {
    struct Hit {
        double amp, hz;
    };
    constexpr Hit loud{0.7, 180.0}, quiet{0.07, 3000.0};
    for (const double sr : {44100.0, 48000.0, 96000.0}) {
        for (const auto& [former, next] : {std::pair{loud, quiet}, std::pair{quiet, loud}}) {
            CAPTURE(sr, former.amp, next.amp);
            rc::CaptureRing ring;
            ring.prepare(sr);
            const auto push = [&](const Hit& hit, int i) {
                const float x = hitAt(hit.hz, hit.amp)(i / sr);
                ring.push(x, x, 1.0, false);
            };
            for (int h = 0; h < rc::CaptureRing::kHistorySlots; ++h)
                for (int i = 0; i < static_cast<int>(0.5 * sr); ++i)
                    push(former, i);

            rc::UserSample sample;
            sample.left.resize(static_cast<std::size_t>(ring.hitLength()));
            sample.right.resize(sample.left.size());
            const auto soFar = [&] {
                REQUIRE(ring.copyActiveTo(sample));
                int frames = ring.hitLength();
                while (frames > 0 && sample.left[static_cast<std::size_t>(frames - 1)] == 0.0f)
                    --frames;
                return Measured(sample, frames, sr);
            };
            double lastRms = ring.latchedRms(), jump = 0.0;
            int at = 0;
            const auto playTo = [&](double seconds) {
                for (; at <= static_cast<int>(seconds * sr); ++at) {
                    push(next, at);
                    jump = std::max(jump, std::abs(ring.latchedRms() - lastRms));
                    lastRms = ring.latchedRms();
                }
            };
            for (const double seconds : {0.020, 0.050, 0.100}) {
                playTo(seconds);
                const auto own = soFar();
                CAPTURE(seconds, own.rms, ring.latchedRms());
                CHECK(std::abs(hba::dsp::gainToDb(ring.latchedRms() / own.rms)) < 0.25);
                for (std::size_t b = 0; b < own.imprint.size() && seconds >= 0.050; ++b)
                    CHECK(ring.imprint()[b] == Catch::Approx(own.imprint[b]).margin(1.0e-4));
            }
            CHECK(jump < 0.02); // of 0.29 between the two hits: a few milliseconds' glide

            // The whole hit measures what it did 60 ms in.
            jump = 0.0;
            const auto before = ring.imprint();
            playTo(0.4);
            const auto whole = soFar();
            CHECK(jump < 1.0e-9);
            CHECK(ring.imprint() == before);
            CHECK(ring.latchedRms() == Catch::Approx(whole.rms).epsilon(1.0e-12));
            CHECK(ring.imprint() == whole.imprint);
        }
    }
}

TEST_CASE("A hit that comes in under a phrase makes no larger step than its own", "[engine][capture]") {
    for (const float tone : {static_cast<float>(rc::CarrierTone::pure), static_cast<float>(rc::CarrierTone::matched)}) {
        for (const float span : {3.0f, 4.0f}) {
            for (const double at : {0.15, 0.55, 0.90}) {
                for (const auto& [former, next] : {std::pair{0.7, 0.07}, std::pair{0.07, 0.7}}) {
                    CAPTURE(tone, span, at, former, next);
                    // The largest step of the phrase over the first milliseconds of what comes in under it.
                    const auto stepUnder = [&](const std::function<float(double)>& input) {
                        Rig rig;
                        rig.transport.playing = false;
                        rig.params[rc::ParamId::carrierTone] = tone;
                        rig.params[rc::ParamId::span] = span;
                        rig.params[rc::ParamId::mix] = 1.0f;
                        rig.params[rc::ParamId::dryDuck] = 1.0f;
                        rig.play(0.4, hitAt(180.0, former));
                        rig.fire(at * (span == 3.0f ? 2.0 : 4.0) * 60.0 / rig.transport.bpm);
                        rig.step = 0.0f;
                        rig.play(0.008, input);
                        return rig.step;
                    };
                    const auto own = static_cast<float>(next * 6.2831853 * 180.0 / kSr);
                    CHECK(stepUnder(hitAt(180.0, next)) <= std::max(stepUnder({}), own));
                }
            }
        }
    }
}

TEST_CASE("A phrase launched on a hit plays that hit, not what came before it", "[engine][capture]") {
    // A burst at 600 Hz, and 0.2 s later the hit at 200 Hz, over silence or over a tone at 600 Hz.
    constexpr double kHitAt = 0.2;
    const auto track = [](double t, float bed) {
        const double burst = bed > 0.0f ? bed : t < 0.06 ? 0.7 * std::sin(3.1415927 * t / 0.06) : 0.0;
        return static_cast<float>(burst * std::sin(6.2831853 * 600.0 * t)) +
               (t < kHitAt ? 0.0f : hitAt(200.0)(t - kHitAt));
    };
    const auto hitOverRest = [](const std::vector<float>& x) {
        return 10.0 * std::log10(powerAt(x, 200.0) / powerAt(x, 600.0));
    };
    const auto played = [&](rc::TriggerMode trigger, double launchAfter, float bed) {
        Rig rig;
        rig.transport.playing = false;
        rig.params[rc::ParamId::source] = static_cast<float>(rc::SourceMode::live);
        rig.params[rc::ParamId::span] = 3.0f;
        rig.params[rc::ParamId::fusionDrive] = 0.0f;
        rig.params[rc::ParamId::subLevel] = 0.0f;
        rig.params[rc::ParamId::dryDuck] = 1.0f;
        rig.play(kHitAt, [&](double t) { return track(t, bed); });
        rig.params[rc::ParamId::trigger] = static_cast<float>(trigger);
        const std::function<float(double)> rest = [&, n = 0](double) mutable { return track(kHitAt + n++ / kSr, bed); };
        if (trigger != rc::TriggerMode::audio) {
            rig.play(launchAfter, rest);
            rig.params[rc::ParamId::fire] = 1.0f;
        }
        rig.heard.clear();
        rig.play(0.4, rest);
        CHECK(rig.launches == 1);
        return hitOverRest(rig.heard);
    };
    CHECK(played(rc::TriggerMode::audio, 0.0, 0.0f) > 20.0);
    for (const double after : {0.004, 0.012, 0.032, 0.060}) {
        CAPTURE(after);
        CHECK(played(rc::TriggerMode::perform, after, 0.0f) > 20.0);
    }

    // Over a loud tone the hit launches the phrase without rising far enough to be an onset. The phrase plays the hit
    // and the tone as the track has them.
    for (const float bed : {0.05f, 0.3f}) {
        std::vector<float> hit;
        for (int i = 0; i < static_cast<int>(rc::CaptureRing::kHitSeconds * kSr); ++i)
            hit.push_back(track(kHitAt + i / kSr, bed));
        CAPTURE(bed, hitOverRest(hit));
        CHECK(played(rc::TriggerMode::audio, 0.0, bed) > hitOverRest(hit) - 3.0);
    }
}

TEST_CASE("A phrase launched while a hit comes in leaves the hit whole", "[engine][capture]") {
    const auto captured = [](double launchAfter, double freezeAfter) {
        Rig rig;
        const std::function<float(double)> track = [hit = hitAt(180.0), n = 0](double) mutable {
            return hit(n++ / kSr);
        };
        if (launchAfter > 0.0) {
            rig.play(launchAfter, track);
            rig.params[rc::ParamId::fire] = 1.0f;
        }
        rig.play(freezeAfter, track);
        rig.params[rc::ParamId::freeze] = 1.0f;
        rig.play(0.1, track);
        rc::UserSample hit;
        REQUIRE(rig.engine.copyActiveLiveSample(hit));
        CHECK(rig.engine.telemetry().hitSlotCount == 1);
        return hit;
    };
    const auto whole = captured(0.0, 0.4);
    for (const double after : {0.004, 0.012, 0.040, 0.152}) {
        CAPTURE(after);
        CHECK(captured(after, 0.4).left == whole.left);
    }

    // Freeze holds what has come in, with its level and its picture.
    const auto part = captured(0.012, 0.040);
    CHECK(std::equal(part.left.begin(), part.left.begin() + 2400, whole.left.begin()));
    CHECK(part.left.back() == 0.0f);
    CHECK(*std::max_element(part.wave.begin(), part.wave.end()) > 0.99f);
}

TEST_CASE("A phrase that catches up with the hit it plays makes no larger step than the hit's own",
          "[engine][capture]") {
    struct Case {
        const char* name;
        float pitch, offset, reverse;
    };
    for (const Case c :
         {Case{"as captured", 0, 0, 0}, Case{"an octave down", -12, 0, 0}, Case{"an octave up", 12, 0, 0},
          Case{"two octaves up", 24, 0, 0}, Case{"offset", 0, 150, 0}, Case{"reversed", 0, 0, 1},
          Case{"up and reversed", 24, 0, 1}, Case{"down and reversed", -12, 40, 1}}) {
        // The phrase over the hit as it comes in, and over the same hit once it is whole.
        const auto largestStep = [&](bool whole) {
            Rig rig;
            rig.transport.playing = false;
            rig.params[rc::ParamId::span] = 3.0f;
            rig.params[rc::ParamId::dryDuck] = 1.0f;
            rig.params[rc::ParamId::fusionDrive] = 0.0f;
            rig.params[rc::ParamId::subLevel] = 0.0f;
            rig.params[rc::ParamId::grainPitch] = c.pitch;
            rig.params[rc::ParamId::captureStart] = c.offset;
            rig.params[rc::ParamId::reverse] = c.reverse;
            const std::function<float(double)> track = [hit = hitAt(60.0), n = 0](double) mutable {
                return hit(n++ / kSr);
            };
            rig.play(whole ? 0.5 : 0.012, track);
            rig.step = 0.0f;
            rig.params[rc::ParamId::fire] = 1.0f;
            rig.play(0.5, track);
            return rig.step;
        };
        CAPTURE(c.name);
        const auto own = static_cast<float>(0.7 * 6.2831853 * 60.0 / kSr * std::exp2(std::max(0.0f, c.pitch) / 12.0));
        CHECK(largestStep(false) <= std::max(largestStep(true), own) * 1.001f);
    }
}

TEST_CASE("The reported tail covers the phrase the last note launched", "[engine][tail]") {
    for (const float span : {2.0f, 4.0f, 5.0f}) {
        for (const double bpm : {25.0, 80.0, 140.0}) {
            CAPTURE(span, bpm);
            Rig rig;
            rig.params[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::midi);
            rig.params[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
            rig.params[rc::ParamId::span] = span;
            rig.transport.bpm = bpm;
            rig.play(0.01);
            rig.engine.noteOn(41);
            rig.play(0.01);
            rig.engine.noteOff(41);
            // A faster song from here on leaves the phrase playing as long as it was launched.
            rig.transport.bpm = 200.0;
            rig.play(0.01);
            const double tail = rig.engine.tailSeconds(rig.params, {});
            REQUIRE(std::isfinite(tail));
            rig.play(tail - 0.4);
            CHECK(rig.play(0.4) > 1.0e-3f);
            CHECK(rig.play(1.0) < 1.0e-3f);
        }
    }
}

TEST_CASE("Slide rests in its middle, and a reset puts every wheel back to rest", "[engine][midi]") {
    Rig rig;
    rig.play(0.01);
    CHECK(rig.source(rc::ModSource::slide) == 0.0f);

    rig.engine.setModWheel(1.0f);
    rig.engine.setTimbre(1.0f);
    rig.engine.setAftertouch(1.0f);
    rig.engine.pitchBend(12.0f);
    rig.play(0.01);
    CHECK(rig.source(rc::ModSource::slide) == 1.0f);
    CHECK(rig.source(rc::ModSource::wheel) == 1.0f);

    rig.engine.reset();
    rig.play(0.01);
    for (const auto s : {rc::ModSource::slide, rc::ModSource::wheel, rc::ModSource::pressure, rc::ModSource::bend}) {
        CAPTURE(static_cast<int>(s));
        CHECK(rig.source(s) == 0.0f);
    }
}

TEST_CASE("Phrases keep the song's tempo from 20 to 400 BPM", "[engine][trigger]") {
    for (const double bpm : {20.0, 25.0, 140.0, 350.0, 400.0}) {
        CAPTURE(bpm);
        Rig rig;
        rig.params[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::autoBar);
        rig.params[rc::ParamId::source] = static_cast<float>(rc::SourceMode::internal);
        rig.params[rc::ParamId::span] = 3.0f;
        rig.transport.bpm = bpm;
        rig.transport.ppq = 1.99;
        const double halfBar = 2.0 * 60.0 / bpm;
        rig.play(0.01 * 60.0 / bpm + 0.5 * halfBar);
        CHECK(rig.launches == 1);
        CHECK(rig.engine.telemetry().phraseProgress == Catch::Approx(0.5f).margin(0.02f));
        CHECK(rig.engine.telemetry().bpm == Catch::Approx(static_cast<float>(bpm)));
    }
}

TEST_CASE("A new hit, a chosen one and a forgotten one each change the live hit's version", "[engine][capture]") {
    Rig rig;
    rig.params[rc::ParamId::span] = 0.0f;
    auto version = rig.engine.liveHitVersion();
    const auto changed = [&] {
        const auto was = std::exchange(version, rig.engine.liveHitVersion());
        return version != was;
    };
    rig.play(0.4, hitAt(180.0));
    CHECK(changed());
    rig.fire(0.4);
    CHECK_FALSE(changed()); // the hit it plays is the one it had
    rig.play(0.4, hitAt(400.0));
    CHECK(changed());
    rc::UserSample newest, first;
    REQUIRE(rig.engine.copyActiveLiveSample(newest));

    rig.engine.selectHitSlot(0);
    rig.play(0.01);
    CHECK(changed());
    REQUIRE(rig.engine.copyActiveLiveSample(first));
    CHECK(first.left != newest.left);
    rig.engine.selectHitSlot(-1);
    rig.play(0.01);
    CHECK(changed());
    REQUIRE(rig.engine.copyActiveLiveSample(first));
    CHECK(first.left == newest.left);

    rig.engine.reset();
    CHECK(changed());
}

TEST_CASE("A hit plays its whole phrase in every shape, and letting go of Fire still stops a Stutter", "[engine]") {
    for (int shape = 0; shape < static_cast<int>(rc::choices::shape.size()); ++shape) {
        INFO("Shape " << rc::choices::shape[static_cast<std::size_t>(shape)]);
        rc::Engine eng;
        eng.prepare(kSr, 256);
        rc::Params p = rc::Params::defaults();
        p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::audio);
        p[rc::ParamId::shape] = static_cast<float>(shape);
        double ppq = 0.0;
        const auto hits = [&](double seconds, bool struck) { // the phrase's hits heard meanwhile
            const auto before = eng.telemetry().phraseHit.count;
            std::vector<float> l(256), r(256);
            for (int block = 0; block < static_cast<int>(seconds * kSr) / 256; ++block) {
                for (std::size_t i = 0; i < l.size(); ++i)
                    l[i] = r[i] = struck && block == 0 ? 0.8f * std::exp(-0.02f * static_cast<float>(i)) *
                                                             std::sin(0.3f * static_cast<float>(i))
                                                       : 0.0f;
                eng.process(p, {120.0, ppq, true}, l.data(), r.data(), 256);
                ppq += 256.0 * 2.0 / kSr;
            }
            return static_cast<int>(eng.telemetry().phraseHit.count - before);
        };
        CHECK(hits(0.5, false) == 0);
        CHECK(hits(4.0, true) > 4);
        CHECK(hits(1.0, false) == 0); // one phrase a hit

        p[rc::ParamId::fire] = 1.0f;
        CHECK(hits(0.25, false) > 0);
        p[rc::ParamId::fire] = 0.0f;
        hits(0.02, false);
        if (shape == static_cast<int>(rc::Shape::stutter))
            CHECK(hits(4.0, false) == 0);
    }
}

TEST_CASE("An Auto Bar Stutter rolls in its own part of the cycle and nowhere else", "[engine]") {
    rc::Engine eng;
    eng.prepare(kSr, 240);
    rc::Params p = rc::Params::defaults();
    p[rc::ParamId::trigger] = static_cast<float>(rc::TriggerMode::autoBar);
    p[rc::ParamId::shape] = static_cast<float>(rc::Shape::stutter);
    p[rc::ParamId::cycle] = 0.0f; // 1 bar
    p[rc::ParamId::span] = 3.0f;  // its last 2 beats
    std::array<int, 4> hits{};    // of each beat of the bar, over four bars
    std::vector<float> l(240), r(240);
    for (int block = 0; block < 4 * 400; ++block) { // 100 blocks a beat at 120 BPM
        std::fill(l.begin(), l.end(), 0.0f);
        std::fill(r.begin(), r.end(), 0.0f);
        const auto before = eng.telemetry().phraseHit.count;
        eng.process(p, {120.0, block / 100.0, true}, l.data(), r.data(), 240);
        hits[static_cast<std::size_t>(block / 100 % 4)] += static_cast<int>(eng.telemetry().phraseHit.count - before);
    }
    INFO(hits[0] << ", " << hits[1] << ", " << hits[2] << ", " << hits[3]);
    CHECK(hits[0] == 0);
    CHECK(hits[1] == 0);
    CHECK(hits[2] > 8);
    CHECK(hits[3] > 8);
}
