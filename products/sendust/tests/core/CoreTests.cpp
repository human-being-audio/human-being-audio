// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "rm/modulation.h"
#include "rm/params.h"
#include "rm/preset.h"
#include "rm/tape.h"

#include <hba/core/preset_json.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

TEST_CASE("Sendust's factory bank gives each sound a distinct first gesture and eight mapped macros",
          "[core][presets]") {
    std::set<std::string> names;
    std::set<std::string> labels;
    std::set<std::set<rm::ModDest>> gestures;
    for (const auto& entry : std::filesystem::directory_iterator(RM_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path());
        const std::string text{std::istreambuf_iterator<char>(in), {}};
        std::string error;
        const auto preset = rm::parsePreset(text, &error);
        CAPTURE(entry.path().filename().string(), error);
        REQUIRE(preset);
        CHECK(names.insert(preset->name).second);
        CHECK(labels.insert(preset->macroNames.front()).second);
        const auto used =
            std::count_if(preset->routes.begin(), preset->routes.end(), [](const auto& r) { return r.active(); });
        CHECK(static_cast<std::size_t>(used) == hba::core::Json::parse(text).at("modMatrix").size());
        CHECK(used <= rm::kModSlotCount - 4);
        if (preset->category == "Steppers" || preset->category == "Motor" || preset->category == "Choir" ||
            preset->category == "Spring") {
            const auto hasRoute = [&](rm::ModSource source, rm::ModSource via = rm::ModSource::off) {
                return std::any_of(preset->routes.begin(), preset->routes.end(),
                                   [&](const auto& r) { return r.active() && r.source == source && r.via == via; });
            };
            CHECK(hasRoute(rm::ModSource::env));
            CHECK(hasRoute(rm::ModSource::wheel));
            CHECK(hasRoute(rm::ModSource::mod1, rm::ModSource::macro5));
        }
        std::set<std::string> bar;
        for (int i = 0; i < rm::kMacroCount; ++i) {
            INFO("Macro " << i + 1);
            const auto& label = preset->macroNames[static_cast<std::size_t>(i)];
            CHECK_FALSE(label.empty());
            CHECK(bar.insert(label).second);
            CHECK(preset->params[rm::macroParam(i)] == 0.0f);
            std::set<rm::ModDest> targets;
            bool shaped = false;
            for (const auto& route : preset->routes) {
                if (!route.active() || route.source != rm::macroSource(i) ||
                    route.dest == rm::modDestFor(rm::ParamId::outputGain))
                    continue;
                CHECK(targets.insert(route.dest).second);
                shaped |= route.map.count >= 3;
            }
            CHECK(shaped);
            CHECK(targets.size() >= 2);
            if (i == 0)
                CHECK(gestures.insert(targets).second);
        }
    }
    CHECK(names.size() == 100);
}

TEST_CASE("Every Sendust parameter round-trips format and parseValueText", "[core]") {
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

TEST_CASE("Sendust presets round-trip JSON cleanly and exclude session Mix Lock", "[core]") {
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

TEST_CASE("The Kronecker gain table reads the scan at any Cross-Feed, and heads off their spacing take the bound",
          "[core]") {
    const auto& table = rm::kroneckerGains();
    for (int pat = 0; pat < 6; ++pat) {
        const auto pattern = static_cast<rm::HeadPattern>(pat);
        double under = 0.0, over = 0.0;
        for (int k = 0; k < 1000; ++k) {
            const double cf = (k + 0.37) / 1000.0; // between the table's points
            const double err = table.at(cf, pattern) / rm::loopMode(rm::DubRouting::kronecker, cf, pattern).gain - 1.0;
            under = std::max(under, -err);
            over = std::max(over, err);
        }
        // Under would let the strongest mode return above Feedback; over only makes it a little quieter.
        INFO("pattern " << pat << ": up to " << under * 100.0 << "% under the scan, " << over * 100.0 << "% over");
        CHECK(under < 1.0e-4);
        CHECK(over < 2.0e-3);
    }

    // Quarter at 2 s on tape slowed an octave: three heads pressed together at the tape's end.
    rm::Params p = rm::Params::defaults();
    p[rm::ParamId::headSync] = 0.0f;
    p[rm::ParamId::head1Time] = 2000.0f;
    p[rm::ParamId::varispeed] = -12.0f;
    p[rm::ParamId::headPattern] = static_cast<float>(rm::HeadPattern::quarter);
    const auto pressed = rm::headDelayTimesMs(p, 120.0);
    CHECK_FALSE(rm::headsKeepPattern(pressed, rm::HeadPattern::quarter));
    CHECK(rm::loopModeAt(rm::DubRouting::kronecker, 1.0, rm::HeadPattern::quarter, pressed).gain ==
          Catch::Approx(rm::kroneckerBoundMode(1.0).gain));
    p[rm::ParamId::head1Time] = 500.0f;
    const auto free = rm::headDelayTimesMs(p, 120.0);
    CHECK(rm::headsKeepPattern(free, rm::HeadPattern::quarter));
    CHECK(rm::loopModeAt(rm::DubRouting::kronecker, 1.0, rm::HeadPattern::quarter, free).gain ==
          Catch::Approx(rm::loopMode(rm::DubRouting::kronecker, 1.0, rm::HeadPattern::quarter).gain));
}

TEST_CASE("Dub Resonance lets the loop grow from the Feedback the release note and manual give", "[core]") {
    // The resonant low-pass alone peaks at Q / sqrt(1 - 1 / 4Q^2), as the search finds.
    for (const double res : {0.18, 0.3, 0.6, 0.9}) {
        const double q = rm::dubFilterQ(res);
        INFO("Dub Resonance " << res);
        CHECK(rm::dubPeakGain(4000.0, res, 20.0, false, 110.0, 48000.0) ==
              Catch::Approx(q / std::sqrt(1.0 - 1.0 / (4.0 * q * q))).epsilon(2.0e-3));
    }
    CHECK(rm::dubPeakGain(4000.0, 0.0, 20.0, false, 110.0, 48000.0) <= 1.0);

    // Init's dub filter: the Feedback, in whole percent, at which the loop's strongest mode reaches 100%.
    struct Documented {
        double res;
        long percent;
    };
    for (const auto d : {Documented{0.0, 100}, Documented{0.18, 93}, Documented{0.3, 74}, Documented{0.9, 18}}) {
        const double peak = rm::dubPeakGain(4200.0, d.res, 140.0, true, 110.0, 48000.0);
        INFO("Dub Resonance " << d.res << " peaks at " << 20.0 * std::log10(peak) << " dB");
        CHECK(std::lround(100.0 / peak) == d.percent);
    }
}
