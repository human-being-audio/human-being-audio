// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Match phase lines up the hit that was heard. The best Start phase against a bass depends on the hit: a softer
// one sweeps less and lands its sub at another phase, and a Chromatic key plays another pitch than the pad on its
// note. The solver strikes the captured hit (its slot, note, velocity and whether a key played it) and must land
// where a brute-force search of the real output says.
#include "dt/engine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace {

constexpr double kFs = 48000.0;
constexpr double kBassHz = 55.0; // A1
constexpr double kBassLevel = 0.3;
constexpr int kBlock = 256;
constexpr int kHitAt = kBlock * 8; // the bass runs a while first, as it would in a track

struct Strike {
    int slot = 0;
    int note = 36;
    float velocity = 1.0f;
    bool midi = false; // a key (triggerMidi) rather than a pad (triggerSlot)
};

double bass(long n) {
    return kBassLevel * std::sin(2.0 * 3.14159265358979323846 * kBassHz * static_cast<double>(n) / kFs + 0.7);
}

void strike(dt::Engine& eng, const Strike& s) {
    if (s.midi)
        eng.triggerMidi(s.note, s.velocity);
    else
        eng.triggerSlot(s.slot, s.velocity);
}

// The hit with the bass on the sidechain, played until the scope has its window: what Sub-Link captured.
dt::TelemetrySnapshot capture(const dt::Params& p, const Strike& s) {
    dt::Engine eng;
    eng.prepare(kFs, kBlock, 4);
    eng.setPatch(dt::Patch{});
    const int total = kHitAt + static_cast<int>(0.25 * kFs);
    std::vector<float> l(kBlock), r(kBlock), sc(kBlock);
    for (int pos = 0; pos < total; pos += kBlock) {
        if (pos == kHitAt)
            strike(eng, s);
        for (int i = 0; i < kBlock; ++i)
            sc[static_cast<std::size_t>(i)] = static_cast<float>(bass(pos + i));
        eng.process(p, {172.0, 0.0, false}, l.data(), r.data(), kBlock, sc.data(), sc.data());
    }
    return eng.telemetry();
}

// How well the kick at Start phase `deg` lines up with the bass it is heard against: the normalized correlation of
// the real output (latency removed: the host compensates it) with the bass, over the solver's window (22 to 180 ms
// after the hit, past the pitch chirp).
double correlation(dt::Params p, const Strike& s, double deg) {
    p[dt::ParamId::startPhase] = static_cast<float>(deg);
    dt::Engine eng;
    eng.prepare(kFs, kBlock, 4);
    eng.setPatch(dt::Patch{});
    strike(eng, s);
    const int latency = eng.latencySamples();
    const int frames = static_cast<int>(0.18 * kFs) + latency;
    std::vector<float> l(static_cast<std::size_t>(frames) + kBlock), r(l.size());
    for (int pos = 0; pos < frames; pos += kBlock)
        eng.process(p, {172.0, 0.0, false}, l.data() + pos, r.data() + pos, kBlock);
    double dot = 0.0, kk = 0.0, bb = 0.0;
    for (int t = static_cast<int>(0.022 * kFs); t < static_cast<int>(0.18 * kFs); ++t) {
        const auto i = static_cast<std::size_t>(t + latency);
        const double k = 0.5 * (static_cast<double>(l[i]) + static_cast<double>(r[i]));
        const double b = bass(kHitAt + t);
        dot += k * b;
        kk += k * k;
        bb += b * b;
    }
    return dot / std::sqrt(kk * bb);
}

double bestPhase(const dt::Params& p, const Strike& s) {
    double best = 0.0, bestC = -2.0;
    for (int a = 0; a < 360; a += 3) {
        const double c = correlation(p, s, a);
        if (c > bestC) {
            bestC = c;
            best = a;
        }
    }
    const double coarse = best;
    for (double d = -3.0; d <= 3.0; d += 0.5) {
        const double a = std::fmod(coarse + d + 360.0, 360.0);
        const double c = correlation(p, s, a);
        if (c > bestC) {
            bestC = c;
            best = a;
        }
    }
    return best;
}

double angleBetween(double a, double b) {
    const double d = std::fmod(std::abs(a - b), 360.0);
    return std::min(d, 360.0 - d);
}

} // namespace

TEST_CASE("Match phase lines up the hit that was heard: its velocity and its Chromatic note", "[engine][sublink]") {
    const dt::Params defaults = dt::Params::defaults();
    dt::Params chromatic = defaults;
    chromatic[dt::ParamId::keyTrack] = 1.0f; // Chromatic

    struct Case {
        const char* name;
        dt::Params params;
        Strike strike;
    };
    const std::vector<Case> cases{
        {"a full-velocity pad", defaults, {0, 36, 1.0f, false}},
        {"velocity 0.7", defaults, {0, 36, 0.7f, false}},
        {"velocity 0.5", defaults, {0, 36, 0.5f, false}},
        {"velocity 0.3", defaults, {0, 36, 0.3f, false}},
        {"Chromatic D1", chromatic, {0, 38, 1.0f, true}},
        {"a pad in Chromatic", chromatic, {2, 38, 1.0f, false}},
    };
    std::vector<double> bests;
    for (const auto& c : cases) {
        const auto tel = capture(c.params, c.strike);
        REQUIRE(tel.scActive);
        REQUIRE(tel.scopeHit.velocity == c.strike.velocity);
        REQUIRE(tel.scopeHit.note == c.strike.note);
        float corr = 0.0f;
        const double solved = dt::Engine::solveSubLinkPhase(c.params, dt::Patch{}, tel.scScope, tel.scopeHit, &corr);
        const double best = bestPhase(c.params, c.strike);
        bests.push_back(best);
        INFO(c.name << ": solved " << solved << " deg, best " << best << " deg (correlation " << corr << ")");
        CHECK(angleBetween(solved, best) <= 6.0);
        // Solved, the kick plays with the bass about as well as it can.
        CHECK(correlation(c.params, c.strike, solved) >= correlation(c.params, c.strike, best) - 0.02);
    }
    // The hits differ enough that one answer for all of them would not do.
    CHECK(angleBetween(bests[0], bests[3]) > 45.0);
}

TEST_CASE("Sub-Link's scope keeps the hit it was captured after until a newer capture finishes", "[engine][sublink]") {
    // Slot A at full velocity, then slot B softly 300 ms later: until B's 180 ms capture finishes the scope still holds
    // the bass after A, and Match must solve for A.
    const dt::Params p = dt::Params::defaults();
    dt::Engine eng;
    eng.prepare(kFs, kBlock, 4);
    eng.setPatch(dt::Patch{});
    std::vector<float> l(kBlock), r(kBlock), sc(kBlock);
    int pos = 0;
    const auto play = [&](double seconds) {
        for (const int end = pos + static_cast<int>(kFs * seconds); pos < end; pos += kBlock) {
            for (int i = 0; i < kBlock; ++i)
                sc[static_cast<std::size_t>(i)] = static_cast<float>(bass(pos + i));
            eng.process(p, {172.0, 0.0, false}, l.data(), r.data(), kBlock, sc.data(), sc.data());
        }
    };
    eng.triggerSlot(0, 1.0f);
    play(0.3);
    REQUIRE(eng.telemetry().scopeHit.velocity == 1.0f);
    eng.triggerSlot(1, 0.4f);
    play(0.1); // 100 ms into B: its capture is still running
    CHECK(eng.telemetry().hit.slot == 1);
    CHECK(eng.telemetry().scopeHit.slot == 0);
    CHECK(eng.telemetry().scopeHit.velocity == 1.0f);
    play(0.15); // past B's window
    CHECK(eng.telemetry().scopeHit.slot == 1);
    CHECK(eng.telemetry().scopeHit.velocity == 0.4f);
}
