#include "co/modulation.h"
#include "co/modulators.h"
#include "co/params.h"
#include "co/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

TEST_CASE("Orbit Tension parameter table formatting, parsing, and normalisation round-trip", "[core]") {
    for (const auto& s : co::kParams) {
        const float norm = co::toNormalised(s, s.def);
        REQUIRE(norm >= 0.0f);
        REQUIRE(norm <= 1.0f);
        const float back = co::fromNormalised(s, norm);
        CHECK(back == Catch::Approx(s.def).margin(1.0e-3f * std::max(1.0f, std::abs(s.max - s.min))));

        const std::string text = co::formatValue(s, s.def);
        REQUIRE(!text.empty());
        const auto parsed = co::parseValueText(s, text);
        REQUIRE(parsed.has_value());
        if (s.kind != co::ParamKind::continuous) {
            CHECK(*parsed == Catch::Approx(s.def).margin(1.0e-4f));
        } else {
            CHECK(*parsed == Catch::Approx(s.def).margin(std::max(0.05f, 0.02f * std::abs(s.max - s.min))));
        }
    }

    // Specific typed shorthand checks.
    const auto cutoff = co::parseValueText(co::spec(co::ParamId::filterCutoff), "2.4k");
    REQUIRE(cutoff.has_value());
    CHECK(*cutoff == Catch::Approx(2400.0f).margin(1.0f));

    const auto tilt = co::parseValueText(co::spec(co::ParamId::tilt), "-3 dB");
    REQUIRE(tilt.has_value());
    CHECK(*tilt == Catch::Approx(-3.0f).margin(0.01f));

    const auto morph = co::parseValueText(co::spec(co::ParamId::morph), "75%");
    REQUIRE(morph.has_value());
    CHECK(*morph == Catch::Approx(0.75f).margin(0.005f));
}

TEST_CASE("Orbit Tension presets serialise and parse cleanly, excluding Mix Lock", "[core]") {
    co::Preset p;
    p.name = "Spiral Test";
    p.category = "Neuro";
    p.params.set(co::ParamId::morph, 0.62f);
    p.params.set(co::ParamId::fbSpiral, -0.45f);
    p.params.set(co::ParamId::mixLock, 1.0f);
    p.routes[10] = co::makeRoute(co::ModSource::morph, co::ParamId::filterCutoff, 0.55f, {}, co::ModSource::env);

    const std::string json = co::serialisePreset(p);
    std::string err;
    const auto back = co::parsePreset(json, &err);
    INFO(err);
    REQUIRE(back.has_value());
    CHECK(back->name == p.name);
    CHECK(back->category == p.category);
    CHECK(back->params[co::ParamId::morph] == Catch::Approx(0.62f).margin(1.0e-4f));
    CHECK(back->params[co::ParamId::fbSpiral] == Catch::Approx(-0.45f).margin(1.0e-4f));
    CHECK(back->params[co::ParamId::mixLock] == 0.0f); // Mix Lock is session-local, not preset-carried.

    // Check every preset JSON in CO_PRESET_DIR parses cleanly.
    const std::filesystem::path dir(CO_PRESET_DIR);
    if (std::filesystem::exists(dir)) {
        int count = 0;
        for (const auto& entry : std::filesystem::directory_iterator(dir)) {
            if (entry.path().extension() != ".json")
                continue;
            std::ifstream in(entry.path());
            std::ostringstream ss;
            ss << in.rdbuf();
            std::string parseErr;
            const auto loaded = co::parsePreset(ss.str(), &parseErr);
            INFO(entry.path().filename().string() << ": " << parseErr);
            REQUIRE(loaded.has_value());
            ++count;
        }
        CHECK(count >= 1);
    }
}
