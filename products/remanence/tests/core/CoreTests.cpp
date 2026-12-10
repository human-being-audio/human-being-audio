// SPDX-License-Identifier: AGPL-3.0-or-later
#include "rm/modulation.h"
#include "rm/params.h"
#include "rm/preset.h"
#include "rm/tape.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

TEST_CASE("Every Remanence parameter round-trips format and parseValueText", "[core]") {
    CHECK(rm::kAutomatableCount == 56);
    CHECK(rm::kAutomatableCount % 8 == 0);
    for (const auto& s : rm::kParams) {
        for (float norm : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
            const float val = rm::fromNormalised(s, norm);
            const std::string text = rm::formatValue(s, val);
            const auto parsed = rm::parseValueText(s, text);
            INFO(std::string(s.key) << " norm=" << norm << " text=" << text);
            REQUIRE(parsed.has_value());
            CHECK(rm::formatValue(s, *parsed) == text);
        }
    }
}

TEST_CASE("Remanence presets round-trip JSON cleanly and exclude session Mix Lock", "[core]") {
    rm::Preset p;
    p.name = "Dub Test";
    p.category = "Dub Echo";
    p.params[rm::ParamId::formulation] = static_cast<float>(rm::TapeFormulation::worn);
    p.params[rm::ParamId::feedback] = 0.72f;
    p.params[rm::ParamId::mixLock] = 1.0f;
    p.routes[20] = rm::makeRoute(rm::ModSource::mod2, rm::ParamId::dubCutoff, -0.45f, {}, rm::ModSource::wheel);
    p.macroNames[0] = "Flux";

    const auto back = rm::fromJson(rm::toJson(p));
    REQUIRE(back.has_value());
    CHECK(back->name == "Dub Test");
    CHECK(back->params[rm::ParamId::formulation] == Catch::Approx(3.0f));
    CHECK(back->params[rm::ParamId::feedback] == Catch::Approx(0.72f).margin(1e-4f));
    CHECK(back->params[rm::ParamId::mixLock] == 0.0f); // session-only, never stored in preset
    CHECK(back->macroNames[0] == "Flux");
    bool foundVia = false;
    for (const auto& r : back->routes)
        if (r.active() && r.via == rm::ModSource::wheel && r.source == rm::ModSource::mod2)
            foundVia = true;
    CHECK(foundVia);
}

TEST_CASE("Equal-power mix law and B-H loop generator behave monotonically", "[core]") {
    for (double m : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const auto [d, w] = rm::mixGains(m);
        CHECK(d * d + w * w == Catch::Approx(1.0).margin(1e-12));
    }
    std::array<float, 64> h{}, m{};
    rm::computeBhLoop(rm::TapeFormulation::ferric, 0.65, 0.0, h, m);
    double maxM = 0.0;
    for (float v : m)
        maxM = std::max(maxM, std::abs(static_cast<double>(v)));
    CHECK(maxM > 0.4);
}

TEST_CASE("The B-H picture keeps its axes: more Drive draws a wider loop on the same grid", "[core]") {
    double lastReach = 0.0;
    for (double drive : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        std::array<float, 128> h{}, m{};
        rm::computeBhLoop(rm::TapeFormulation::chrome, drive, 1.0, h, m);
        double reach = 0.0;
        for (std::size_t i = 0; i < h.size(); ++i) {
            CHECK(std::abs(h[i]) <= 1.0f);
            CHECK(std::abs(m[i]) <= 1.0f);
            reach = std::max(reach, static_cast<double>(h[i]));
        }
        CHECK(reach > lastReach);
        lastReach = reach;
    }
    CHECK(lastReach == Catch::Approx(1.0).margin(1.0e-3));
}
