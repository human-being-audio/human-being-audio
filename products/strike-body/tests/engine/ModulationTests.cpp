// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The matrix in the engine: each destination read when its table says, routes at rest changing nothing,
// and everything played reported to the editor.
#include "sb/engine.h"
#include "sb/export.h"
#include "sb/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <vector>

namespace {

struct Render {
    std::vector<float> left;
    sb::TelemetrySnapshot last;
};

// Hits at the given block numbers; `each` runs after every block.
Render render(const sb::Params& p, const sb::ModRoutes& routes, std::vector<int> hitBlocks, int blocks,
              const std::function<void(const sb::Engine&, int)>& each = {}, float velocity = 1.0f, int note = 60,
              int block = 64) {
    sb::Engine eng;
    eng.prepare(48000.0, block, 2);
    eng.setRoutes(routes);
    Render out;
    std::vector<float> l(static_cast<std::size_t>(block)), r(static_cast<std::size_t>(block));
    eng.process(p, nullptr, nullptr, 0);
    for (int b = 0; b < blocks; ++b) {
        if (std::find(hitBlocks.begin(), hitBlocks.end(), b) != hitBlocks.end())
            eng.trigger(sb::Articulation::main, velocity, 1.0f, note);
        eng.process(p, l.data(), r.data(), block);
        out.left.insert(out.left.end(), l.begin(), l.end());
        if (each)
            each(eng, b);
    }
    out.last = eng.telemetry();
    return out;
}

double rms(const std::vector<float>& x, std::size_t from = 0, std::size_t to = SIZE_MAX) {
    double sum = 0.0;
    to = std::min(to, x.size());
    for (std::size_t i = from; i < to; ++i)
        sum += static_cast<double>(x[i]) * x[i];
    return std::sqrt(sum / static_cast<double>(std::max<std::size_t>(1, to - from)));
}

sb::ModRoute route(sb::ModSource s, sb::ParamId p, float amount, hba::dsp::MapCurve map = {}) {
    return {s, sb::destOf(p), amount, map};
}

} // namespace

TEST_CASE("Routes at rest change nothing: no matrix, an empty one and zero-depth routes render alike",
          "[engine][mod]") {
    const auto p = sb::Params::defaults();
    sb::ModRoutes zero{};
    for (int s = 1; s < sb::kModSourceCount && s <= sb::kModSlotCount; ++s)
        zero[static_cast<std::size_t>(s - 1)] = route(static_cast<sb::ModSource>(s), sb::ParamId::bodyHz, 0.0f);
    sb::ModRoutes offSource{};
    offSource[0] = route(sb::ModSource::off, sb::ParamId::drive, 1.0f);
    const auto a = render(p, {}, {0}, 200).left;
    const auto b = render(p, zero, {0}, 200).left;
    const auto c = render(p, offSource, {0}, 200).left;
    REQUIRE(a == b);
    REQUIRE(a == c);
}

TEST_CASE("Velocity routed to a level moves the hit; a hit's destinations take the value at the hit", "[engine][mod]") {
    auto p = sb::Params::defaults();
    sb::ModRoutes routes{};
    routes[0] = route(sb::ModSource::velocity, sb::ParamId::bodyLevel, -1.0f); // soft hits keep more body
    const double loud = rms(render(p, routes, {0}, 150, {}, 1.0f).left);
    const double plain = rms(render(p, {}, {0}, 150, {}, 1.0f).left);
    CHECK(loud < plain * 0.95);

    // Random at the strike position: each hit lands somewhere new; without the route every hit is the same.
    routes = {};
    routes[0] = route(sb::ModSource::random, sb::ParamId::strikePos, 1.0f);
    std::vector<float> strikes;
    render(p, routes, {0, 40, 80, 120}, 160, [&](const sb::Engine& e, int b) {
        if (b == 1 || b == 41 || b == 81 || b == 121)
            strikes.push_back(e.telemetry().played[static_cast<std::size_t>(sb::ParamId::strikePos)]);
    });
    REQUIRE(strikes.size() == 4);
    CHECK(std::abs(strikes[0] - strikes[1]) + std::abs(strikes[1] - strikes[2]) > 0.05f);
    for (float s : strikes) {
        CHECK(s >= 0.0f);
        CHECK(s <= 1.0f);
    }
}

TEST_CASE("An envelope routed to Body Hz sweeps the pitch within the hit, and the telemetry follows it",
          "[engine][mod]") {
    auto p = sb::Params::defaults();
    p.set(sb::ParamId::pitchDrop, 0.0f);
    p.set(sb::ParamId::env1Time, 200.0f);
    sb::ModRoutes routes{};
    routes[0] = route(sb::ModSource::env1, sb::ParamId::bodyHz, 0.5f); // +1 octave at the hit, back over 200 ms
    std::vector<float> hz, env;
    render(p, routes, {0}, 200, [&](const sb::Engine& e, int b) {
        if (b == 1 || b == 75 || b == 190) {
            hz.push_back(e.telemetry().played[static_cast<std::size_t>(sb::ParamId::bodyHz)]);
            env.push_back(e.telemetry().source[static_cast<std::size_t>(sb::ModSource::env1)]);
        }
    });
    REQUIRE(hz.size() == 3);
    CHECK(hz[0] == Catch::Approx(185.0f * 2.0f * std::exp2(-1.0f * (1.0f - env[0]))).epsilon(0.01));
    CHECK(hz[0] > hz[1]);
    CHECK(hz[2] == Catch::Approx(185.0f).epsilon(1e-4)); // the envelope has ended: back at rest
    CHECK(env[0] > env[1]);
    CHECK(env[2] == 0.0f);
}

TEST_CASE("A macro routed to a shared destination moves it for every voice, and reports it", "[engine][mod]") {
    auto p = sb::Params::defaults();
    sb::ModRoutes routes{};
    routes[0] = route(sb::ModSource::macro1, sb::ParamId::drive, 1.0f);
    p.set(sb::ParamId::macro1, 0.6f);
    const auto moved = render(p, routes, {0}, 120);
    const auto still = render(p, {}, {0}, 120);
    CHECK(moved.left != still.left);
    // Drive 0.42 + 0.6 x its reach (0.5) = 0.72.
    CHECK(moved.last.played[static_cast<std::size_t>(sb::ParamId::drive)] == Catch::Approx(0.72f).margin(1e-5));
    CHECK(moved.last.source[static_cast<std::size_t>(sb::ModSource::macro1)] == Catch::Approx(0.6f));
    CHECK(moved.last.route[0] == Catch::Approx(0.6f));
    CHECK(still.last.played[static_cast<std::size_t>(sb::ParamId::drive)] == Catch::Approx(0.42f));
}

TEST_CASE("The performance parameters' moves show in what is played", "[engine][mod]") {
    auto p = sb::Params::defaults();
    p.set(sb::ParamId::punch, 0.5f);
    p.set(sb::ParamId::smack, 1.0f);
    const auto r = render(p, {}, {0}, 4);
    const auto played = [&r](sb::ParamId id) { return r.last.played[static_cast<std::size_t>(id)]; };
    CHECK(played(sb::ParamId::pitchDrop) == Catch::Approx(19.0f + 3.0f));
    CHECK(played(sb::ParamId::clickAmt) == Catch::Approx(0.68f + 0.16f));
    CHECK(played(sb::ParamId::disperserAmt) == Catch::Approx(0.28f + 0.55f));
    CHECK(played(sb::ParamId::drive) == Catch::Approx(std::min(1.0f, 0.42f + 0.42f + 0.09f)));
    CHECK(played(sb::ParamId::punch) == 0.5f);
    // Without them, every parameter plays as set.
    const auto rest = render(sb::Params::defaults(), {}, {0}, 4);
    for (const auto& s : sb::kParams) {
        CAPTURE(s.key);
        if (s.id == sb::ParamId::pitchTime || s.id == sb::ParamId::bodyDecay || s.id == sb::ParamId::shellDecay ||
            s.id == sb::ParamId::wireDecay || s.id == sb::ParamId::wireDuckMs)
            CHECK(rest.last.played[static_cast<std::size_t>(s.id)] == Catch::Approx(s.def).epsilon(1e-5));
        else
            CHECK(rest.last.played[static_cast<std::size_t>(s.id)] == s.def);
    }
}

TEST_CASE("The telemetry reports the gate, the sources, the routes and the curves' playheads", "[engine][mod]") {
    auto p = sb::Params::defaults();
    p.set(sb::ParamId::lfoShape, 6.0f); // Custom: its playhead shows
    p.set(sb::ParamId::lfoMode, 2.0f);  // Free
    sb::ModRoutes routes{};
    routes[3] = route(sb::ModSource::lfo, sb::ParamId::wireTone, 0.3f);
    routes[4] =
        route(sb::ModSource::velocity, sb::ParamId::clickAmt, 0.5f, hba::dsp::maps::make({{0.0f, 0.0f}, {1.0f, 0.5f}}));
    sb::TelemetrySnapshot during{};
    const auto r = render(
        p, routes, {0}, 3000,
        [&](const sb::Engine& e, int b) {
            if (b == 10)
                during = e.telemetry();
        },
        0.8f, 72);
    CHECK(during.active);
    CHECK(during.source[static_cast<std::size_t>(sb::ModSource::velocity)] == Catch::Approx(0.8f));
    CHECK(during.source[static_cast<std::size_t>(sb::ModSource::note)] == Catch::Approx(0.5f));
    CHECK(during.route[4] == Catch::Approx(0.8f * 0.5f * 0.5f));
    CHECK(during.curvePhase[0] > 0.0f);
    CHECK(during.curvePhase[0] < 1.0f);
    CHECK(during.curvePhase[2] >= 0.0f);
    CHECK(!r.last.active); // rung out after 4 s
    CHECK(r.last.curvePhase[0] < 0.0f);
}

TEST_CASE("A synced LFO runs on while the song is stopped, at any block size", "[engine][mod]") {
    auto p = sb::Params::defaults();
    p.set(sb::ParamId::lfoMode, 0.0f);   // Sync
    p.set(sb::ParamId::lfoShape, 2.0f);  // ramp
    p.set(sb::ParamId::lfoRate, 11.0f);  // 1/16
    p.set(sb::ParamId::shellMute, 1.0f); // the body alone, whose pitch the LFO moves
    p.set(sb::ParamId::wireMute, 1.0f);
    sb::ModRoutes routes{};
    routes[0] = route(sb::ModSource::lfo, sb::ParamId::bodyHz, 0.3f);
    // A hit a beat into a song that plays from between two of the LFO's cycles and, with `stops`, halts there: the
    // host then reports the place it stopped at.
    const auto take = [&](int block, bool stops) {
        constexpr int kBeat = 24576, kHeard = 8192; // samples: a block of each size starts there
        constexpr double kPerSample = 1.0 / kBeat;
        sb::Engine eng;
        eng.prepare(48000.0, block, 2);
        eng.setRoutes(routes);
        std::vector<float> left(kHeard), l(static_cast<std::size_t>(block)), r(static_cast<std::size_t>(block));
        for (int n = 0; n < kBeat + kHeard; n += block) {
            const bool playing = !stops || n < kBeat;
            const sb::Transport song{60.0 * 48000.0 * kPerSample, 1.1 + (playing ? n : kBeat) * kPerSample, playing};
            if (n == kBeat) {
                eng.process(p, song, nullptr, nullptr, 0);
                eng.trigger(sb::Articulation::main, 1.0f, 1.0f);
            }
            eng.process(p, song, l.data(), r.data(), block);
            if (n >= kBeat)
                std::copy(l.begin(), l.end(), left.begin() + (n - kBeat));
        }
        return left;
    };
    for (int block : {64, 512, 2048}) {
        CAPTURE(block);
        const auto rolling = take(block, false);
        const auto stopped = take(block, true);
        REQUIRE(rms(rolling) > 0.05);
        double apart = 0.0;
        for (std::size_t i = 0; i < rolling.size(); ++i)
            apart = std::max(apart, std::abs(static_cast<double>(rolling[i]) - stopped[i]));
        CHECK(apart < 1.0e-4);
    }
}

TEST_CASE("The tail length covers the routes' longest reach", "[engine][mod]") {
    auto p = sb::Params::defaults();
    const double plain = sb::Engine::tailSeconds(p);
    sb::ModRoutes routes{};
    routes[0] = route(sb::ModSource::velocity, sb::ParamId::shellDecay, 1.0f);
    const double longer = sb::Engine::tailSeconds(p, routes);
    // The shell's decay is the longest, and a full-depth route reaches two octaves (x4) further.
    CHECK(longer > plain * 3.0);
    routes[1] = route(sb::ModSource::lfo, sb::ParamId::tight, -1.0f); // can loosen Tight to -100%
    CHECK(sb::Engine::tailSeconds(p, routes) > longer * 2.0);

    // A one-shot bounce with the route rings out within it.
    sb::OneShotRequest req;
    req.routes[0] = route(sb::ModSource::velocity, sb::ParamId::shellDecay, 0.5f);
    req.oversampling = 2;
    req.normalizePeak = false;
    const auto out = sb::renderOneShot(req);
    const std::size_t frames = out.size() / 2u;
    float peak = 0.0f, tail = 0.0f;
    for (std::size_t i = 0; i < frames; ++i)
        peak = std::max(peak, std::abs(out[2 * i]));
    for (std::size_t i = frames - 900; i < frames - 300; ++i)
        tail = std::max(tail, std::abs(out[2 * i]));
    CHECK(tail < peak * 1.0e-3f);
}

TEST_CASE("Note follows the key: a Note route to Body Hz at full depth tracks the keyboard", "[engine][mod]") {
    auto p = sb::Params::defaults();
    p.set(sb::ParamId::bodyHz, 150.0f);
    sb::ModRoutes routes{};
    routes[0] = route(sb::ModSource::note, sb::ParamId::bodyHz, 1.0f);
    float hz = 0.0f;
    render(
        p, routes, {0}, 3,
        [&](const sb::Engine& e, int) { hz = e.telemetry().played[static_cast<std::size_t>(sb::ParamId::bodyHz)]; },
        1.0f, 72);
    CHECK(hz == Catch::Approx(300.0f).epsilon(1e-5)); // an octave up for C5 (within Body Hz's 360 Hz)
}

namespace {
std::vector<float> hitAt(const sb::Params& p, const sb::ModRoutes* routes, float velocity,
                         sb::TelemetrySnapshot* t = nullptr, const sb::ModCurves* curves = nullptr) {
    sb::Engine eng;
    eng.prepare(48000.0, 64, 2);
    if (routes != nullptr)
        eng.setRoutes(*routes);
    if (curves != nullptr)
        eng.setCurves(*curves);
    std::vector<float> out, l(64), r(64);
    eng.process(p, nullptr, nullptr, 0);
    eng.trigger(sb::Articulation::main, velocity, 1.0f, 60);
    for (int b = 0; b < 120; ++b) {
        eng.process(p, l.data(), r.data(), 64);
        out.insert(out.end(), l.begin(), l.end());
        out.insert(out.end(), r.begin(), r.end());
        if (b == 0 && t != nullptr)
            *t = eng.telemetry();
    }
    return out;
}
} // namespace

TEST_CASE("Force at 1 with no route plays every velocity at full force", "[engine][mod][force]") {
    const auto p = sb::Params::defaults();
    const sb::ModRoutes none{};
    const auto full = hitAt(p, &none, 1.0f);
    for (float v : {0.05f, 0.3f, 0.7f})
        REQUIRE(hitAt(p, &none, v) == full);
}

TEST_CASE("The default route makes Force follow velocity exactly", "[engine][mod][force]") {
    // A new engine has the default patch's route.
    const auto routes = sb::defaultRoutes();
    for (float v : {0.25f, 0.5f, 0.75f, 1.0f}) {
        sb::TelemetrySnapshot t{};
        const auto routed = hitAt(sb::Params::defaults(), nullptr, v, &t);
        CHECK(t.played[static_cast<std::size_t>(sb::ParamId::force)] == v);
        // The same as Force set to the velocity with no route at all.
        auto set = sb::Params::defaults();
        set.set(sb::ParamId::force, v);
        const sb::ModRoutes none{};
        CAPTURE(v);
        REQUIRE(routed == hitAt(set, &none, v));
        REQUIRE(routed == hitAt(sb::Params::defaults(), &routes, v));
    }
    // Every MIDI velocity, within half a float step: the map evaluates in float, and v - 1 is exact for v >= 0.5.
    for (int k = 1; k <= 127; ++k) {
        const float v = static_cast<float>(k) / 127.0f;
        sb::TelemetrySnapshot t{};
        hitAt(sb::Params::defaults(), nullptr, v, &t);
        const float force = t.played[static_cast<std::size_t>(sb::ParamId::force)];
        CAPTURE(k);
        if (v >= 0.5f)
            CHECK(force == std::max(v, 0.05f));
        else
            CHECK(std::abs(force - std::max(v, 0.05f)) <= 6.0e-8f);
    }
}

TEST_CASE("Ghost below switches soft Main hits to Ghost in Kit mode, and 0 never does", "[engine][force]") {
    sb::Engine eng;
    eng.prepare(48000.0, 64, 2);
    auto p = sb::Params::defaults();
    std::array<float, 64> l{}, r{};
    const auto articulation = [&](float velocity) {
        eng.noteOn(36, velocity, p);
        eng.process(p, l.data(), r.data(), 64);
        return eng.telemetry().lastArticulation;
    };
    CHECK(articulation(0.30f) == static_cast<int>(sb::Articulation::ghost));
    CHECK(articulation(0.40f) == static_cast<int>(sb::Articulation::main));
    p.set(sb::ParamId::ghostBelow, 0.0f);
    for (float v : {0.0f, 0.01f, 0.2f, 0.35f})
        CHECK(articulation(v) == static_cast<int>(sb::Articulation::main));
    p.set(sb::ParamId::ghostBelow, 0.5f);
    CHECK(articulation(0.45f) == static_cast<int>(sb::Articulation::ghost));
    // Chromatic mode never switches.
    p.set(sb::ParamId::keyTrack, 1.0f);
    CHECK(articulation(0.1f) == static_cast<int>(sb::Articulation::main));
}

TEST_CASE("Dynamics scales a saturated hit without changing its colour when Force is fixed", "[engine][strike]") {
    auto p = sb::Params::defaults();
    p.set(sb::ParamId::outputDb, 6.0f);
    p.set(sb::ParamId::drive, 0.95f);
    const sb::ModRoutes none{};
    for (float limited : {0.0f, 1.0f}) {
        p.set(sb::ParamId::limiter, limited);
        for (float model : {0.0f, 2.0f, 5.0f}) {
            p.set(sb::ParamId::driveModel, model);
            p.set(sb::ParamId::dynamics, 0.0f);
            const auto hard = hitAt(p, &none, 1.0f);
            p.set(sb::ParamId::dynamics, 1.0f);
            CHECK(hitAt(p, &none, 1.0f) == hard);
            const auto soft = hitAt(p, &none, 0.5f);
            double error = 0.0, power = 0.0;
            for (std::size_t i = 0; i < hard.size(); ++i) {
                const double residual = hard[i] - 2.0 * soft[i];
                error += residual * residual;
                power += hard[i] * hard[i];
            }
            CAPTURE(model, limited);
            CHECK(error < power * 1.0e-8);
        }
    }
}

TEST_CASE("Factory accents rise above medium strikes through the complete punch bus", "[engine][strike]") {
    for (const auto& file : std::filesystem::directory_iterator(SB_PRESET_DIR)) {
        if (file.path().extension() != ".json")
            continue;
        CAPTURE(file.path());
        std::ifstream in(file.path());
        std::ostringstream text;
        text << in.rdbuf();
        const auto preset = sb::parsePresetJson(text.str());
        REQUIRE(preset);
        const auto energy = [&](float velocity) {
            const auto x = hitAt(preset->params, &preset->routes, velocity, nullptr, &preset->curves);
            double sum = 0.0;
            // Stereo pairs of 64-sample blocks, over the first 100 ms at 48 kHz.
            for (std::size_t i = 0; i < 2 * 4800; ++i)
                sum += static_cast<double>(x[i]) * x[i];
            return sum;
        };
        const double medium = energy(0.45f), accent = energy(1.0f);
        REQUIRE(medium > 0.0);
        CHECK(10.0 * std::log10(accent / medium) > 3.0);
    }
}
