// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <kd/kit_selector.h>
#include <kd/model.h>
#include <kd/oneshot_gate.h>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

namespace {
std::vector<float> makeLong808Kick(int sr = 48000, double sec = 2.6) {
    const std::size_t n = static_cast<std::size_t>(sr * sec);
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / sr;
        const double phase = 2.0 * std::numbers::pi * (48.0 * t + 95.0 * 0.04 * (1.0 - std::exp(-t / 0.04)));
        const double env = std::exp(-t / 0.72) * std::min(1.0, t / 0.003);
        x[i] = static_cast<float>(std::sin(phase) * env);
    }
    return x;
}

std::vector<float> makeSparseKickLoop(int sr = 48000, double bpm = 82.0, int beats = 4) {
    const double beatS = 60.0 / bpm;
    const std::size_t n = static_cast<std::size_t>(beats * beatS * sr);
    std::vector<float> x(n, 0.f);
    const auto hit = makeLong808Kick(sr, 0.35);
    for (int b = 0; b < beats; ++b) {
        const std::size_t pos = static_cast<std::size_t>(b * beatS * sr);
        for (std::size_t k = 0; k < hit.size() && pos + k < n; ++k)
            x[pos + k] += hit[k];
    }
    return x;
}

std::vector<float> makeSlowRiser(int sr = 48000, double sec = 2.5) {
    const std::size_t n = static_cast<std::size_t>(sr * sec);
    std::vector<float> x(n);
    std::uint32_t s = 23001u;
    for (std::size_t i = 0; i < n; ++i) {
        s = s * 1664525u + 1013904223u;
        const float noise = static_cast<float>((s >> 9) & 0x7fffff) / 4194304.f - 1.f;
        const double t = static_cast<double>(i) / static_cast<double>(n);
        const double env = t * t * std::min(1.0, (1.0 - t) * 20.0);
        x[i] = static_cast<float>(noise * env);
    }
    return x;
}
} // namespace

TEST_CASE("Duration-invariant one-shot gate preserves long 808 kicks and rejects sparse loops and risers") {
    const auto kick808 = makeLong808Kick();
    const auto loop82 = makeSparseKickLoop();
    const auto riser = makeSlowRiser();

    const float pKick = kd::evaluateOneShotGate(kick808, 48000);
    const float pLoop = kd::evaluateOneShotGate(loop82, 48000);
    const float pRiser = kd::evaluateOneShotGate(riser, 48000);

    CHECK(pKick >= kd::kOneShotThresholdDefault);
    CHECK(pKick >= 0.70f);
    CHECK(pLoop < kd::kOneShotThresholdDefault);
    CHECK(pRiser < kd::kOneShotThresholdDefault);

    // Level & polarity invariance
    std::vector<float> invKick(kick808.size());
    for (std::size_t i = 0; i < kick808.size(); ++i)
        invKick[i] = -0.15f * kick808[i];
    CHECK(std::abs(kd::evaluateOneShotGate(invKick, 48000) - pKick) < 1.e-5f);
}

TEST_CASE("KitSelector eligibility gate filters loops while keeping default Preview 05 mode invariant") {
    kd::Scores kickP{};
    kickP.fill(0.01f / 16.f);
    kickP[0] = 0.99f;
    kd::Scores kickP2{};
    kickP2.fill(0.04f / 16.f);
    kickP2[0] = 0.96f;
    kd::Tone tone{};
    tone[0] = 1.f;

    const std::array<kd::Scores, 2> scores{kickP, kickP2};
    const std::array<float, 2> os{0.05f,
                                  0.95f}; // clip 0 is a high-confidence kick LOOP, clip 1 is a real kick one-shot!

    // Compatibility config (minOneShot = 0.f): exact Preview 05 behavior picks clip 0
    kd::KitSelector selDefault({.minOneShot = 0.f});
    selDefault.build(2, [&](std::size_t i) { return kd::KitSelector::Clip{scores[i], scores[i], tone, os[i]}; });
    kd::KitSelector::Pads empty;
    empty.fill(SIZE_MAX);
    CHECK(selDefault.first(empty, {})[0] == 0);

    // v23 config (minOneShot = 0.34f): filters clip 0 loop and picks real kick one-shot clip 1!
    kd::KitSelector::Config cfg{};
    cfg.minOneShot = kd::kOneShotThresholdDefault;
    kd::KitSelector selV23(cfg);
    selV23.build(2, [&](std::size_t i) { return kd::KitSelector::Clip{scores[i], scores[i], tone, os[i]}; });
    CHECK(selV23.first(empty, {})[0] == 1);
    CHECK_FALSE(selV23.canChange(selV23.first(empty, {}), 0));
}

TEST_CASE("Sub-frame tails at every supported extreme are bounded and finite", "[gate]") {
    for (int rate : {8000, 44100, 48000, 768000}) {
        for (std::size_t n : {0u, 1u, 63u, 64u, 65u, 400u}) {
            std::vector<float> x(n, 0.f);
            if (n)
                x.back() = 1.f;
            const float score = kd::evaluateOneShotGate(x, rate);
            CHECK(score >= 0.f);
            CHECK(score <= 1.f);
        }
    }
}

TEST_CASE("Ranked one-shot checks agree with exhaustive selection on sparse folders and exact ties", "[gate]") {
    constexpr std::size_t count = 1400;
    std::vector<kd::Scores> roles(count);
    kd::Tone tone{};
    tone[0] = 1.f;
    std::vector<float> eager(count), targeted(count, kd::kUncheckedShot);
    for (std::size_t i = 0; i < count; ++i) {
        const auto slot = i % 7;
        roles[i][slot] = .88f + .01f * static_cast<float>(i % 8);
        // One absent role, many ties, and the percussion family the Flex pads draw from.
        eager[i] = slot == 2 || i % 5 ? .08f : kd::kOneShotThresholdDefault;
        if (i % 19 == 0)
            targeted[i] = eager[i];
    }
    auto clip = [&](const auto& scores, std::size_t i) {
        return kd::KitSelector::Clip{roles[i], roles[i], tone, scores[i]};
    };
    std::size_t checked = 0;
    kd::KitSelector picker;
    picker.qualify(
        count, [&](std::size_t i) { return clip(targeted, i); },
        [&](const auto& todo) {
            // At most every class's shortlist at once: 112 for the drum pads and 16 for each other family.
            REQUIRE(todo.size() <= 112 + 11 * 16);
            for (auto i : todo) {
                REQUIRE(targeted[i] == kd::kUncheckedShot);
                targeted[i] = eager[i];
                ++checked;
            }
            return true;
        });
    CHECK(checked > 112);
    CHECK(checked < count);
    auto pool = [&](const auto& scores) {
        std::vector<std::size_t> ids;
        picker.build(count, [&](std::size_t i) { return clip(scores, i); });
        picker.forEachCandidate([&](std::size_t id) { ids.push_back(id); });
        return ids;
    };
    CHECK(pool(targeted) == pool(eager));
}
