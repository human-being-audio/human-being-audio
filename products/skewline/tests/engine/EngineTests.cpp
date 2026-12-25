// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sk/engine.h"

#include <catch2/catch_test_macros.hpp>

#include <hba/core/test/allocations.h>

#include <algorithm>
#include <thread>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

TEST_CASE("Engine stays finite across extreme settings and is deterministic", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int frames = 4 * 16384;
    auto runOnce = [&]() {
        sk::Engine eng;
        eng.prepare(sr, 256, 32768);
        eng.setWorkerMode(false);
        sk::Params p = sk::Params::defaults();
        p.set(sk::ParamId::captureLen, 5.0f);
        p.set(sk::ParamId::phaseScale, 0.0f);
        p.set(sk::ParamId::shear, 0.95f);
        p.set(sk::ParamId::reorderMode, static_cast<float>(sk::ReorderMode::shuffle));
        p.set(sk::ParamId::reorder, 1.0f);
        p.set(sk::ParamId::bounce, 0.8f);
        p.set(sk::ParamId::bounceRate, 9.0f);
        p.set(sk::ParamId::stereoSpread, 0.7f);
        std::vector<float> L(frames), R(frames);
        for (int i = 0; i < frames; ++i) {
            const float env = std::fmod(i, 4000) < 300 ? 0.6f : 0.1f;
            const float fi = static_cast<float>(i);
            L[static_cast<std::size_t>(i)] = env * std::sin(2.0f * 3.14159265f * 330.0f * fi / 48000.0f);
            R[static_cast<std::size_t>(i)] = env * std::cos(2.0f * 3.14159265f * 440.0f * fi / 48000.0f);
        }
        for (int off = 0; off < frames; off += 256)
            eng.process(p, {172.0, off * 172. / (60. * sr), true}, L.data() + off, R.data() + off, 256);
        REQUIRE(eng.telemetry().transformReady);
        REQUIRE(eng.telemetry().field.outputPeak > 0.f);
        for (int i = 0; i < frames; ++i) {
            REQUIRE(std::isfinite(L[static_cast<std::size_t>(i)]));
            REQUIRE(std::isfinite(R[static_cast<std::size_t>(i)]));
            REQUIRE(std::fabs(L[static_cast<std::size_t>(i)]) <= 1.25f);
            REQUIRE(std::fabs(R[static_cast<std::size_t>(i)]) <= 1.25f);
        }
        return L;
    };

    const auto a = runOnce();
    const auto b = runOnce();
    CHECK(a == b);
}

TEST_CASE("Worker SPSC handoff completes cleanly and publishes result", "[engine]") {
    sk::Engine eng;
    eng.prepare(48000.0, 512, 16384);
    eng.setWorkerMode(true);
    sk::Params p = sk::Params::defaults();
    p.set(sk::ParamId::captureLen, 0.0f); // 1/4 bar
    p.set(sk::ParamId::phaseScale, 0.0f);
    std::vector<float> L(16384, 0.0f), R(16384, 0.0f);
    for (int i = 0; i < 16384; ++i)
        L[static_cast<std::size_t>(i)] = R[static_cast<std::size_t>(i)] =
            0.3f * std::sin(2.0f * 3.14159265f * 500.0f * static_cast<float>(i) / 48000.0f);

    eng.process(p, {172.0, 0.0, true}, L.data(), R.data(), 4186);
    sk::TransformJob job;
    job.inL.assign(16384, 0.0f);
    job.inR.assign(16384, 0.0f);
    job.outL.assign(16384, 0.0f);
    job.outR.assign(16384, 0.0f);
    REQUIRE(eng.fetchTransformJob(job));
    sk::GroupDelayTransformer tr;
    tr.prepare(16384);
    sk::executeTransformJob(tr, job);
    eng.publishTransformResult(job);

    std::vector<float> pL(512, 0.0f), pR(512, 0.0f);
    for (int off = 0; off <= eng.latencySamples(); off += 512)
        eng.process(p, {172.0, (4186 + off) * 172. / (60. * 48000.), true}, pL.data(), pR.data(), 512);
    CHECK(eng.telemetry().transformReady);
}

TEST_CASE("Live gate fades stale captured audio when input stops unless frozen", "[engine]") {
    constexpr double sr = 48000.0;
    constexpr int block = 512;
    sk::Engine eng;
    eng.prepare(sr, block, 16384);
    eng.setWorkerMode(false);
    sk::Params p = sk::Params::defaults();
    p.set(sk::ParamId::captureLen, 0.0f);
    p.set(sk::ParamId::phaseScale, 0.0f);

    std::vector<float> L(block), R(block);
    for (int off = 0; off < 16384; off += block) {
        for (int i = 0; i < block; ++i)
            L[static_cast<std::size_t>(i)] = R[static_cast<std::size_t>(i)] =
                0.35f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(off + i) / static_cast<float>(sr));
        eng.process(p, {172.0, off * 172. / (60. * sr), true}, L.data(), R.data(), block);
    }
    REQUIRE(eng.telemetry().transformReady);

    // Stop feeding audio for ~0.6 s with Freeze OFF: output must fade to near-silence.
    for (int b = 0; b < 60; ++b) {
        std::fill(L.begin(), L.end(), 0.0f);
        std::fill(R.begin(), R.end(), 0.0f);
        eng.process(p, {172.0, 0.0, false}, L.data(), R.data(), block);
    }
    CHECK(eng.telemetry().outPeakL < 1.0e-4f);

    // With Freeze ON, feeding audio then silence keeps outputting the frozen buffer.
    p.set(sk::ParamId::freeze, 1.0f);
    for (int i = 0; i < block; ++i)
        L[static_cast<std::size_t>(i)] = R[static_cast<std::size_t>(i)] =
            0.35f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / static_cast<float>(sr));
    eng.process(p, {172.0, 0.0, false}, L.data(), R.data(), block);
    for (int b = 0; b < 60; ++b) {
        std::fill(L.begin(), L.end(), 0.0f);
        std::fill(R.begin(), R.end(), 0.0f);
        eng.process(p, {172.0, 0.0, false}, L.data(), R.data(), block);
    }
    CHECK(eng.telemetry().outPeakL > 0.01f);
}

TEST_CASE("Dense multi-harmonic signal (>256 segments) stays safe and finite", "[engine]") {
    constexpr int L = 16384;
    constexpr double sr = 48000.0;
    std::vector<float> in(L, 0.0f), outL(L), outR(L);
    for (int h = 1; h <= 360; ++h) {
        const double hz = 55.0 * static_cast<double>(h);
        if (hz >= 20000.0)
            break;
        const double amp = 0.012 / std::sqrt(static_cast<double>(h));
        for (int i = 0; i < L; ++i)
            in[static_cast<std::size_t>(i)] +=
                static_cast<float>(amp * std::sin(2.0 * 3.14159265 * hz * static_cast<double>(i) / sr));
    }
    sk::GroupDelayTransformer tr;
    tr.prepare(32768);
    sk::TransformSettings s{};
    s.focus = 0.0f; // maximum peak sensitivity to trigger >256 segments
    s.cohesion = 0.05f;
    s.reorderMode = static_cast<int>(sk::ReorderMode::pitchUp);
    s.reorder = 1.0f;
    sk::FieldReport rep{};
    tr.process(in.data(), in.data(), outL.data(), outR.data(), L, s, rep, true);
    CHECK(rep.clusterCount > 0);
    for (int i = 0; i < L; ++i)
        REQUIRE(std::isfinite(outL[static_cast<std::size_t>(i)]));
}

namespace {
using P = sk::ParamId;

sk::TransformJob preparedJob(std::size_t frames) {
    sk::TransformJob job;
    job.inL.resize(frames);
    job.inR.resize(frames);
    job.outL.resize(frames);
    job.outR.resize(frames);
    return job;
}

struct Session {
    sk::Engine engine;
    sk::Params params = sk::Params::defaults();
    std::vector<float> left, right;
    static constexpr int block = 64;
    static constexpr int length = 24000;

    Session() : left(length * 4), right(length * 4) {
        engine.prepare(48000., block, 65536);
        params[P::captureLen] = 5.f;
        params[P::taper] = 0.f;
        params[P::subPivot] = 20.f;
        engine.setRoutes({});
    }
    void run(int first, int end, int step = block) {
        for (int pos = first; pos < end; pos += step) {
            auto n = std::min(step, end - pos);
            engine.process(params, {120., pos / 24000., true}, left.data() + pos, right.data() + pos, n);
        }
    }

    float peak(int first, int end) const {
        float max = 0.f;
        for (int i = first; i < end; ++i)
            max = std::max(max, std::abs(left[static_cast<std::size_t>(i)]));
        return max;
    }
};
} // namespace

TEST_CASE("Zero Mix keeps every dry sample at the advertised latency with either limiter setting", "[engine]") {
    Session s;
    s.params[P::mix] = 0.f;
    for (int i : {0, 1500, 23999, 24000, 28000, 53000, 71999})
        s.left[static_cast<std::size_t>(i)] = 0.25f;
    const auto input = s.left;
    s.run(0, 26000);
    const int latency = s.engine.latencySamples();
    s.params[P::limit] = 0.f;
    s.run(26000, 52000);
    s.params[P::limit] = 1.f;
    s.run(52000, 90000);
    REQUIRE(s.engine.telemetry().transformReady);
    CHECK(s.engine.latencySamples() == latency);
    CHECK(s.peak(0, latency) == 0.f);
    CHECK(std::equal(input.begin(), input.begin() + 90000 - latency, s.left.begin() + latency));

    // A one-beat loop, then 120 BPM stepping to 150 inside a block.
    Session moved;
    moved.params[P::mix] = 0.f;
    for (std::size_t i = 0; i < moved.left.size(); ++i)
        moved.left[i] = moved.right[i] = .25f * static_cast<float>(std::sin(static_cast<double>(i) * .05));
    const auto played = moved.left;
    constexpr int loop = Session::length, step = 2 * loop + 40, end = 90000;
    for (int pos = 0; pos < end; pos += Session::block) {
        const int n = std::min(Session::block, end - pos);
        const bool faster = pos >= step;
        const double ppq = faster ? 1. + (step - 2 * loop) / 24000. + (pos - step) / 19200. : (pos % loop) / 24000.;
        moved.engine.process(moved.params, {faster ? 150. : 120., ppq, true}, moved.left.data() + pos,
                             moved.right.data() + pos, n);
    }
    int lost = 0;
    for (int i = latency; i < end; ++i)
        lost += moved.left[static_cast<std::size_t>(i)] != played[static_cast<std::size_t>(i - latency)];
    CHECK(lost == 0);
}

TEST_CASE("A seek fades the wet into the monitored input", "[engine]") {
    Session s;
    constexpr int n = Session::length;
    s.params[P::crestSafe] = 0.f;
    const int seek = n + s.engine.latencySamples() + 13 * Session::block;
    for (int i = 0; i < 4 * n; ++i)
        s.left[static_cast<std::size_t>(i)] = s.right[static_cast<std::size_t>(i)] = i < n ? .2f : -.2f;
    s.run(0, seek);
    REQUIRE(s.engine.telemetry().transformReady);
    const float before = s.left[static_cast<std::size_t>(seek - 1)];
    CHECK(before > .1f);
    const int end = seek + 4096;
    for (int pos = seek; pos < end; pos += Session::block)
        s.engine.process(s.params, {120., 8. + (pos - seek) / 24000., true}, s.left.data() + pos, s.right.data() + pos,
                         Session::block);
    CHECK_FALSE(s.engine.telemetry().transformReady);
    float jump = 0.f, settled = 0.f;
    for (int i = seek; i < end; ++i) {
        const auto at = static_cast<std::size_t>(i);
        jump = std::max(jump, std::fabs(s.left[at] - s.left[at - 1]));
        if (i >= seek + 512)
            settled = std::max(settled, std::fabs(s.left[at] + .2f));
    }
    CHECK(jump < .01f);
    CHECK(settled == 0.f);
}

TEST_CASE("A loop that comes back to its place in the bar plays as if there were no loop", "[engine]") {
    struct Loop {
        float window;  // Capture Length: a quarter bar, a half, one bar, two
        double meter;  // quarter notes in a bar
        double length; // quarter notes in the loop
        int block;
    };
    for (const auto& [window, meter, length, block] :
         {Loop{0.f, 4., 1., 64}, Loop{0.f, 4., 2., 480}, Loop{2.f, 1., 1., 64}, Loop{3.f, 1., 1., 64},
          Loop{0.f, 4., 1., 500}}) {
        CAPTURE(window, meter, length, block);
        const auto take = [&](bool loops) {
            Session s;
            s.params[P::captureLen] = window;
            for (std::size_t i = 0; i < s.left.size(); ++i)
                s.left[i] = s.right[i] = .3f * static_cast<float>(std::sin(static_cast<double>(i) * .05));
            for (int pos = 0; pos < static_cast<int>(s.left.size()); pos += block) {
                const double beat = pos / 24000.;
                const double ppq = 8. + (loops ? std::fmod(beat, length) : beat);
                s.engine.process(s.params, {120., ppq, true, meter, 8. + std::floor((ppq - 8.) / meter) * meter},
                                 s.left.data() + pos, s.right.data() + pos,
                                 std::min(block, static_cast<int>(s.left.size()) - pos));
            }
            CHECK(s.engine.telemetry().transformReady);
            return std::move(s.left);
        };
        CHECK((take(true) == take(false)));
    }
}

TEST_CASE("A loop between samples keeps the effect playing, and one that lands elsewhere drops it", "[engine]") {
    constexpr double bpm = 172.;
    constexpr int block = 64;
    for (const double length : {1., 1.5}) {
        CAPTURE(length);
        Session s;
        s.params[P::captureLen] = 0.f;
        std::vector<float> left(block), right(block);
        double ppq = 0.;
        int dry = 0, wet = 0;
        for (int pos = 0; pos < 40 * 16744; pos += block) {
            for (int i = 0; i < block; ++i)
                left[static_cast<std::size_t>(i)] = right[static_cast<std::size_t>(i)] =
                    .3f * static_cast<float>(std::sin((pos + i) * .05));
            s.engine.process(s.params, {bpm, ppq, true}, left.data(), right.data(), block);
            if (pos > 16745 + s.engine.latencySamples() + block)
                ++(s.engine.telemetry().transformReady ? wet : dry);
            // The host returns to the loop's start on a block, whatever fraction of a sample was left.
            ppq += block * bpm / (60. * 48000.);
            if (ppq >= length)
                ppq = std::floor((ppq - length) * 60. * 48000. / bpm) * bpm / (60. * 48000.);
        }
        CHECK((dry == 0) == (length == 1.));
        CHECK(wet > 0);
    }
}

TEST_CASE("A loop of a sixteenth drops the effect when the tempo falls with it", "[engine]") {
    Session s;
    s.params[P::captureLen] = 0.f;
    constexpr int block = 64;
    std::vector<float> left(block), right(block);
    double ppq = 0.;
    int pos = 0;
    const auto play = [&](double bpm) {
        for (std::size_t i = 0; i < left.size(); ++i)
            left[i] = right[i] = .3f * static_cast<float>(std::sin(pos++ * .05));
        s.engine.process(s.params, {bpm, ppq, true, 4., 0., block / 48000.}, left.data(), right.data(), block);
        ppq += block * bpm / (60. * 48000.);
    };
    while (ppq < 3.4)
        play(174.);
    REQUIRE(s.engine.telemetry().transformReady);
    ppq -= .25;
    play(87.);
    CHECK_FALSE(s.engine.telemetry().transformReady);
}

TEST_CASE("A tempo step inside a block keeps the recorded prefix and the windows on the beat", "[engine]") {
    constexpr int beat = 24000;
    // The last block ends 100 samples before the predicted beat, with the host already past it.
    for (const auto& [step, block] :
         {std::pair{1000, 512}, {9001, 512}, {23560, 512}, {23990, 512}, {24100, 512}, {47800, 512}, {23430, 478}}) {
        CAPTURE(step, block);
        Session s;
        s.engine.setWorkerMode(true);
        s.params[P::captureLen] = 0.f;
        s.left[0] = .4f;
        const auto host = [&](int pos) { return pos < step ? pos / 24000. : step / 24000. + (pos - step) / 19200.; };
        auto job = preparedJob(32768);
        bool fetched = false;
        int end = 0;
        for (; end < 3 * beat; end += block) {
            s.engine.process(s.params, {end < step ? 120. : 150., host(end), true, 4., 0., block / 48000.},
                             s.left.data() + end, s.right.data() + end, block);
            if (!fetched && s.engine.fetchTransformJob(job)) {
                fetched = true;
                CHECK(job.inL[0] == .4f);
            }
        }
        CHECK(fetched);
        const auto& t = s.engine.telemetry();
        const double off = t.captureNorm - (host(end) - std::floor(host(end)));
        CHECK(std::fabs(off - std::round(off)) * 19200. < 3.);
    }
}

TEST_CASE("An isolated event survives the whole capture and plays once after the monitored pass", "[engine]") {
    Session s;
    constexpr int n = Session::length;
    s.params[P::phaseScale] = 0.f;
    s.left[1000] = s.right[1000] = .4f;
    const int first = n + s.engine.latencySamples();
    std::size_t allocs = 0;
    {
        hba::core::test::Allocations probe;
        s.run(0, 4 * n);
        allocs = probe.allocated() + probe.freed();
    }
    CHECK(allocs == 0);
    REQUIRE(s.engine.telemetry().field.outputPeak > 0.1f);
    CHECK(s.peak(first, first + n) > 0.1f);
    CHECK(s.peak(first + n + 6000, 4 * n) < 0.0001f);
    CHECK(s.engine.tailSeconds() > static_cast<double>(first + n) / 48000.);
    CHECK(std::isinf(s.engine.tailSeconds(true)));
}

TEST_CASE("Delayed workers cannot revive a reset or a transport seek", "[engine]") {
    for (const bool reset : {true, false}) {
        Session s;
        constexpr int n = Session::length;
        s.engine.setWorkerMode(true);
        s.left[0] = s.right[0] = .4f;
        s.run(0, n);
        auto job = preparedJob(n);
        REQUIRE(s.engine.fetchTransformJob(job));
        if (reset)
            s.engine.reset();
        else
            s.run(2 * n, 2 * n + 64);
        sk::GroupDelayTransformer tr;
        tr.prepare(65536);
        sk::executeTransformJob(tr, job);
        s.engine.publishTransformResult(job);
        s.params[P::freeze] = 1.f;
        const int off = reset ? n : 2 * n + 64;
        s.run(off, off + n);
        CHECK_FALSE(s.engine.telemetry().transformReady);
        CHECK(s.peak(off, off + n) == 0.f);
    }
}

TEST_CASE("A worker deadline miss preserves the downbeat and a recalled Freeze primes itself", "[engine]") {
    Session s;
    constexpr int n = Session::length;
    s.engine.setWorkerMode(true);
    s.params[P::freeze] = 1.f;
    s.left[0] = s.right[0] = .5f;
    s.run(0, n);
    auto job = preparedJob(n);
    REQUIRE(s.engine.fetchTransformJob(job));
    sk::GroupDelayTransformer tr;
    tr.prepare(65536);
    sk::executeTransformJob(tr, job);
    const int late = n + s.engine.latencySamples() + 512;
    const int downbeat = late - 512;
    std::size_t allocations = 0;
    {
        hba::core::test::Allocations probe;
        s.run(n, late);
        allocations = probe.allocated() + probe.freed();
    }
    CHECK(allocations == 0);
    CHECK(s.engine.telemetry().transformReady);
    CHECK(s.peak(downbeat, downbeat + 1) > 0.2f);
    s.engine.publishTransformResult(job);
    s.run(late, late + 512);
    CHECK(s.engine.telemetry().transformReady);
    CHECK(s.peak(late, late + 512) < 0.01f);
    s.run(late + 512, late + n + 512);
    CHECK(s.peak(downbeat + n, downbeat + n + 1) > 0.2f);
}

TEST_CASE("Full FFT playback with no worker matches both offline channels at the advertised sample", "[engine]") {
    constexpr int window = 96000;
    const auto take = [](bool worker, int blockSize) {
        Session s;
        s.engine.prepare(48000., blockSize, sk::kMaxGiantFftSize);
        s.engine.setWorkerMode(worker);
        s.params[P::captureLen] = 7.f;
        s.params[P::phaseScale] = 0.42f;
        s.params[P::bounce] = 0.65f;
        s.params[P::shear] = 0.42f;
        s.params[P::freeze] = 1.f;
        const int start = window + s.engine.latencySamples();
        const int frames = start + window;
        s.left.resize(static_cast<std::size_t>(frames));
        s.right.resize(static_cast<std::size_t>(frames));
        for (std::size_t i = 0; i < window; ++i) {
            s.left[i] = 0.25f * std::sin(0.057f * static_cast<float>(i));
            s.right[i] = 0.25f * std::sin(0.132f * static_cast<float>(i));
        }
        std::size_t allocations = 0;
        {
            hba::core::test::Allocations probe;
            s.run(0, frames, blockSize);
            allocations = probe.allocated() + probe.freed();
        }
        CHECK(allocations == 0);
        CHECK(s.engine.telemetry().field.fftSize == sk::kMaxGiantFftSize);
        CHECK(s.peak(start, frames) > 0.05f);
        return std::pair{std::move(s.left), std::move(s.right)};
    };
    const auto offline = take(false, 193);
    for (int blockSize : {32, 64}) {
        CAPTURE(blockSize);
        CHECK((take(true, blockSize) == offline));
    }
}

TEST_CASE("Worker publication and editor recapture stay safe across concurrent resets", "[engine]") {
    Session s;
    constexpr int n = Session::length;
    auto job = preparedJob(n);
    s.engine.setWorkerMode(true);
    for (int round = 0; round < 4; ++round) {
        s.left[0] = s.right[0] = .25f;
        s.run(0, n);
        REQUIRE(s.engine.fetchTransformJob(job));
        std::thread worker([&] {
            sk::GroupDelayTransformer t;
            t.prepare(65536);
            sk::executeTransformJob(t, job);
            s.engine.publishTransformResult(job);
        });
        std::thread editor([&] {
            for (int i = 0; i < 100; ++i)
                s.engine.triggerRecapture();
        });
        s.engine.reset();
        s.run(n, n + 2048);
        editor.join();
        worker.join();
        s.run(n + 2048, n + 8192);
        CHECK_FALSE(s.engine.telemetry().transformReady);
        s.engine.reset();
    }
}

TEST_CASE("Recapture while the capture rolls keeps every window on the beat", "[engine]") {
    Session s;
    constexpr int n = Session::length, press = n + 8000;
    s.engine.setWorkerMode(true);
    s.params[P::captureLen] = 0.f;
    std::fill(s.left.begin(), s.left.end(), .4f);
    auto job = preparedJob(65536);
    int windows = 0;
    for (int pos = 0; pos < 4 * n; pos += Session::block) {
        if (pos == press)
            s.engine.triggerRecapture();
        s.run(pos, pos + Session::block);
        if (!s.engine.fetchTransformJob(job))
            continue;
        CHECK((pos + Session::block) % n == 0);
        if (++windows == 2) {
            CHECK(job.inL[press - n - 1] == 0.f);
            CHECK(job.inL[press - n] == .4f);
        }
    }
    CHECK(windows == 4);
}

TEST_CASE("A scrub settling on zero from below never reads past the capture", "[engine]") {
    Session s;
    constexpr int n = Session::length;
    for (const P off : {P::crestSafe, P::limit})
        s.params[off] = 0.f;
    s.params[P::scrub] = -.4f;
    std::vector<float> left(Session::block), right(Session::block);
    const auto play = [&](int frames, float level) {
        float peak = 0.f;
        for (int pos = 0; pos < frames; pos += Session::block) {
            std::fill(left.begin(), left.end(), level);
            std::fill(right.begin(), right.end(), level);
            s.engine.process(s.params, {120., 0., false}, left.data(), right.data(), Session::block);
            peak = std::max(peak, s.engine.telemetry().outPeakL);
        }
        return peak;
    };
    // Two loud windows of one second leave both playback buffers loud past the half second that follows.
    s.params[P::captureLen] = 6.f;
    play(6 * n, .4f);
    s.params[P::captureLen] = 5.f;
    play(4 * n, .1f);
    s.params[P::freeze] = 1.f;
    s.params[P::scrub] = 0.f;
    CHECK(play(4 * n, 0.f) < .11f);
}

TEST_CASE("Host meter and PPQ set capture phase and oversized requests use musical subdivisions", "[engine]") {
    CHECK(sk::Engine::captureSamplesFor(2, 120, 48000, 0, 262144, 3.) == 72000);
    CHECK(sk::Engine::captureSamplesFor(4, 174, 48000, 0, 262144) == 66207);
    CHECK(sk::Engine::captureSamplesFor(2, 174, 96000, 0, 262144) == 66207);
    Session s;
    s.params[P::captureLen] = 0.f;
    s.engine.setWorkerMode(true);
    std::fill_n(s.left.begin(), 6000, .4f);
    s.engine.process(s.params, {120., 5.50, true, 3., 5.}, s.left.data(), s.right.data(), 5999);
    auto job = preparedJob(18000);
    CHECK_FALSE(s.engine.fetchTransformJob(job));
    s.engine.process(s.params, {120., 5.50 + 5999. / 24000., true, 3., 5.}, s.left.data() + 5999, s.right.data() + 5999,
                     1);
    REQUIRE(s.engine.fetchTransformJob(job));
    CHECK(job.captureSamples == 18000);
    CHECK(job.inL[11999] == 0.f);
    CHECK(job.inL[12000] == .4f);
}

TEST_CASE("Spectral modulation follows the sample clock over repeated preparation and async playback", "[engine]") {
    Session s;
    auto render = [&](int block, bool worker, bool modulate) {
        s.engine.prepare(48000., block, 65536);
        s.engine.setWorkerMode(worker);
        auto job = preparedJob(65536);
        sk::GroupDelayTransformer tr;
        tr.prepare(65536);
        s.params[P::captureLen] = 0.f;
        s.params[P::phaseScale] = .42f;
        s.params[P::freeze] = 1.f;
        s.params[P::padMode] = 1.f;
        sk::ModRoutes routes{};
        if (modulate)
            routes[0] = sk::makeRoute(sk::ModSource::mod1, P::shear, .75f);
        s.engine.setRoutes(routes);
        for (std::size_t i = 0; i < s.left.size(); ++i)
            s.left[i] = s.right[i] = static_cast<float>(.2 * std::sin(.05 * static_cast<double>(i)));
        for (int off = 0; off < 65536; off += block) {
            auto n = std::min(block, 65536 - off);
            s.engine.process(s.params, {192., off / 15000., true}, s.left.data() + off, s.right.data() + off, n);
            if (worker && s.engine.fetchTransformJob(job)) {
                sk::executeTransformJob(tr, job);
                s.engine.publishTransformResult(job);
            }
        }
        REQUIRE(s.engine.telemetry().transformReady);
        REQUIRE(s.peak(32768, 65536) > .01f);
        return s.left;
    };
    auto reference = render(64, false, true);
    CHECK(reference == render(512, false, true));
    CHECK(reference == render(127, true, true));
    CHECK(reference != render(64, false, false));
}

TEST_CASE("Motion sends use previous lane values, release runs on, via and sidechain remain truthful", "[engine]") {
    Session s;
    s.params[P::motion] = 1.f;
    s.params[P::mod1Phase] = s.params[P::mod2Phase] = 90.f;
    s.params[P::mod2On] = 1.f;
    s.params[P::mod2Depth] = 0.f;
    sk::ModRoutes routes{};
    routes[0] = sk::makeRoute(sk::ModSource::mod1, P::mod2Depth, 1.f);
    routes[1] = sk::makeRoute(sk::ModSource::wheel, P::shear, 1.f, {}, sk::ModSource::slide);
    s.engine.setModWheel(1.f);
    s.engine.setTimbre(.5f);
    s.engine.setRoutes(routes);
    s.run(0, 64);
    const auto& t = s.engine.telemetry();
    CHECK(t.modValue[1] > .9f);
    CHECK(std::fabs(t.route[1] - .5f) < .001f);
    s.params[P::mod1Mode] = 2.f;
    s.params[P::mod1Phase] = 0.f;
    s.params[P::mod1Sustain] = .4f;
    s.engine.noteOn(60);
    s.run(64, 4800);
    s.engine.noteOff(60);
    s.run(4800, 4864);
    const auto phase = t.modPhase[0];
    CHECK(phase >= .4f);
    s.run(4864, 9600);
    CHECK(t.modPhase[0] > phase);
    s.params[P::envSource] = 1.f;
    std::array<float, 4096> sc{};
    sc.fill(.25f);
    sc[0] = std::numeric_limits<float>::quiet_NaN();
    s.engine.process(s.params, {120., .4, true}, s.left.data(), s.right.data(), 4096, sc.data(), sc.data());
    CHECK(std::isfinite(t.envLevel));
    CHECK(t.envLevel > .1f);
}

TEST_CASE("A free lane keeps its place when its rate moves", "[engine]") {
    Session s;
    s.params[P::motion] = 1.f;
    s.params[P::mod1Mode] = 3.f;
    s.params[P::mod1Hz] = 1.f;
    const auto& value = s.engine.telemetry().modValue[0];
    std::vector<float> left(Session::block), right(Session::block);
    float last = 0.f, jump = 0.f;
    for (int pos = 0; pos < 3 * 48000; pos += Session::block) {
        // Two and a half cycles in, 1.1 Hz counted from the start would be a quarter of a cycle further on.
        if (pos >= 120000)
            s.params[P::mod1Hz] = 1.1f;
        s.engine.process(s.params, {120., 0., false}, left.data(), right.data(), Session::block);
        jump = std::max(jump, std::fabs(value - last));
        last = value;
    }
    CHECK(jump < .02f);
}

TEST_CASE("The follower falls 90% in its Release however loud the input", "[engine]") {
    for (const float sens : {6.f, 24.f}) {
        CAPTURE(sens);
        Session s;
        s.params[P::envSens] = sens;
        s.params[P::envRelease] = 260.f;
        std::fill_n(s.left.begin(), 48000, 1.f);
        s.run(0, 48000);
        CHECK(s.engine.telemetry().envLevel > .999f);
        int pos = 48000;
        while (s.engine.telemetry().envLevel > .1f) {
            REQUIRE(pos < 96000);
            s.run(pos, pos + Session::block);
            pos += Session::block;
        }
        CHECK(std::fabs((pos - 48000) / 48. - 260.) < 3.);
    }
}

TEST_CASE("The protected mid nulls at identity and recapture fades from the current readhead", "[engine]") {
    Session s;
    constexpr int n = Session::length;
    s.params[P::freeze] = 1.f;
    s.params[P::crestSafe] = 0.f;
    for (int i = 0; i < n; ++i)
        s.left[static_cast<std::size_t>(i)] = s.right[static_cast<std::size_t>(i)] =
            static_cast<float>(.20 + .05 * std::sin(i * 60. * 6.283185307179586 / 48000.));
    const auto input = s.left;
    const int first = n + s.engine.latencySamples();
    s.run(0, first + n);
    double err = 0.;
    for (int i = 0; i < n; ++i)
        err = std::max(err, std::fabs(static_cast<double>(s.left[static_cast<std::size_t>(first + i)] -
                                                          input[static_cast<std::size_t>(i)])));
    CHECK(err < .00001);
    s.engine.triggerRecapture();
    std::fill_n(s.left.begin() + first + n, n, -.2f);
    std::fill_n(s.right.begin() + first + n, n, -.2f);
    const int start = first + n;
    const int change = start + n + s.engine.latencySamples();
    s.run(start, change + 512);
    CHECK(s.left[static_cast<std::size_t>(change)] > .1f);
    CHECK(s.left[static_cast<std::size_t>(change + 256)] < -.1f);
    float jump = 0.f;
    for (int i = change - 1; i < change + 256; ++i)
        jump = std::max(jump, std::fabs(s.left[static_cast<std::size_t>(i + 1)] - s.left[static_cast<std::size_t>(i)]));
    CHECK(jump < .01f);
}

TEST_CASE("Tempo ramps preserve the recorded prefix and close on the next beat", "[engine]") {
    Session s;
    s.engine.setWorkerMode(true);
    s.params[P::captureLen] = 0.f;
    s.left[0] = .4f;
    double ppq = 0.;
    auto job = preparedJob(32768);
    for (int pos = 0; pos < 26000; pos += 64) {
        const double bpm = 120. + pos * .001;
        s.engine.process(s.params, {bpm, ppq, true}, s.left.data() + pos, s.right.data() + pos, 64);
        if (s.engine.fetchTransformJob(job)) {
            const double last = ppq + (job.captureSamples - pos) * bpm / (60. * 48000.);
            CHECK(std::abs(last - 1.) < .00005);
            CHECK(job.inL[0] == .4f);
            return;
        }
        ppq += 64. * bpm / (60. * 48000.);
    }
    FAIL("No capture on the first beat under tempo automation");
}
