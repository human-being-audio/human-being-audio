// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vt/modulation.h"
#include "vt/param_help.h"
#include "vt/params.h"
#include "vt/preset.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

TEST_CASE("Parameter table respects Live 64-parameter limit and Push bank layout", "[core]") {
    int automatable = 0;
    for (std::size_t i = 0; i < vt::kParamCount; ++i) {
        const auto& spec = vt::kParams[i];
        REQUIRE(static_cast<std::size_t>(spec.id) == i);
        REQUIRE(!spec.key.empty());
        REQUIRE(!spec.name.empty());
        if (spec.automatable)
            ++automatable;
        if (i < 8) {
            CHECK(spec.automatable);
            CHECK(spec.section == vt::Section::macro);
        }
    }
    CHECK(automatable == 64);
    CHECK(vt::kParamHelp.size() == vt::kParamCount);
}

TEST_CASE("Format and parse round-trip across every parameter and special unit forms", "[core]") {
    for (const auto& spec : vt::kParams) {
        const std::string text = vt::formatValue(spec, spec.def);
        REQUIRE(!text.empty());
        const auto parsed = vt::parseValue(spec, text);
        INFO("key=" << spec.key << " formatted=" << text);
        REQUIRE(parsed.has_value());
        CHECK(*parsed == Catch::Approx(spec.def).margin(std::max(0.05f, (spec.max - spec.min) * 0.01f)));
    }

    // Spot check user-friendly host-typed shorthand values
    const auto& cut = vt::specOf(vt::ParamId::filtCutoff);
    CHECK(vt::parseValue(cut, "2.4k").value_or(0.0f) == Catch::Approx(2400.0f).margin(1.0f));
    const auto& atk = vt::specOf(vt::ParamId::ampAttack);
    CHECK(vt::parseValue(atk, "350 ms").value_or(0.0f) == Catch::Approx(350.0f).margin(0.5f));
    const auto& out = vt::specOf(vt::ParamId::outputGain);
    CHECK(vt::parseValue(out, "-3 dB").value_or(0.0f) == Catch::Approx(-3.0f).margin(0.05f));
    const auto& qual = vt::specOf(vt::ParamId::quality);
    CHECK(vt::parseValue(qual, "4x").value_or(-1.0f) == Catch::Approx(2.0f));
    const auto& bend = vt::specOf(vt::ParamId::bendRange);
    CHECK(vt::parseValue(bend, "12 st").value_or(-1.0f) == Catch::Approx(2.0f));
}

TEST_CASE("An unreadable via source cannot turn a preset route up to full strength", "[core][preset]") {
    std::string error;
    CHECK_FALSE(vt::parsePreset(R"({"modMatrix":[{"source":"Velocity","dest":"excPos","amount":-1,"via":"Unknown"}]})",
                                &error));
    CHECK(error.find("route 1") != std::string::npos);
}

TEST_CASE("Preset JSON round-trips params, via-scaled routes, response maps, curves, and Free EG lanes", "[core]") {
    vt::Preset orig;
    orig.name = "Chladni Wire";
    orig.category = "Techno";
    orig.params[vt::ParamId::wgModel] = static_cast<float>(vt::WaveguideModel::brassLip);
    orig.params[vt::ParamId::bodyMaterial] = static_cast<float>(vt::BodyMaterial::stretchedLatex);
    orig.params[vt::ParamId::filtCutoff] = 1850.0f;
    orig.params[vt::ParamId::morph] = 0.42f;
    orig.params[vt::ParamId::freeEgMode] = static_cast<float>(vt::FreeEgMode::pingPong);
    orig.macroNames = {"Snap", "Morph", "Bite", "Stiff", "Latex", "Vowel", "Ring", "Space"};

    orig.routes[0] = vt::ModRoute{vt::ModSource::free1, *vt::Matrix::destFor(vt::ParamId::excPos), 0.55f, {}};
    orig.routes[0].via = vt::ModSource::vel;
    orig.routes[0].map.count = 3;
    orig.routes[0].map.points[0] = {0.0f, 0.0f, 0.0f, hba::dsp::Segment::line};
    orig.routes[0].map.points[1] = {0.5f, 0.8f, 0.0f, hba::dsp::Segment::smooth};
    orig.routes[0].map.points[2] = {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line};

    orig.freeCurves[2].count = 3;
    orig.freeCurves[2].points[0] = {0.0f, -0.75f, 0.0f, hba::dsp::Segment::smooth};
    orig.freeCurves[2].points[1] = {0.5f, 0.90f, 0.0f, hba::dsp::Segment::line};
    orig.freeCurves[2].points[2] = {0.95f, -0.25f, 0.0f, hba::dsp::Segment::smooth};

    const std::string json = vt::serializePreset(orig);
    std::string err;
    const auto loaded = vt::parsePreset(json, &err);
    INFO("parse error: " << err);
    REQUIRE(loaded.has_value());
    CHECK(loaded->name == orig.name);
    CHECK(loaded->category == orig.category);
    CHECK(loaded->params[vt::ParamId::wgModel] == orig.params[vt::ParamId::wgModel]);
    CHECK(loaded->params[vt::ParamId::bodyMaterial] == orig.params[vt::ParamId::bodyMaterial]);
    CHECK(loaded->params[vt::ParamId::filtCutoff] == Catch::Approx(1850.0f).margin(0.1f));
    CHECK(loaded->params[vt::ParamId::morph] == Catch::Approx(0.42f).margin(0.001f));
    CHECK(loaded->params[vt::ParamId::freeEgMode] == orig.params[vt::ParamId::freeEgMode]);
    CHECK(loaded->macroNames == orig.macroNames);
    CHECK(loaded->routes[0].source == vt::ModSource::free1);
    CHECK(loaded->routes[0].via == vt::ModSource::vel);
    CHECK(loaded->routes[0].amount == Catch::Approx(0.55f).margin(0.001f));
    CHECK(loaded->routes[0].map.count == 3);
    CHECK(loaded->freeCurves[2].count == 3);
    CHECK(loaded->freeCurves[2].points[1].y == Catch::Approx(0.90f).margin(0.005f));
}
