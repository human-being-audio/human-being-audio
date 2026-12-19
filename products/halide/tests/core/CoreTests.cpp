// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "hl/filter_law.h"
#include "hl/modulation.h"
#include "hl/params.h"
#include "hl/preset.h"
#include "hl/shaper_law.h"
#include "hl/wavetables.h"

#include <hba/dsp/stft.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

TEST_CASE("Parameter table invariants and formatting round-trip", "[core]") {
    int automatable = 0;
    for (std::size_t i = 0; i < hl::kParamCount; ++i) {
        const auto& s = hl::kParams[i];
        REQUIRE(static_cast<std::size_t>(s.id) == i);
        REQUIRE(!s.key.empty());
        REQUIRE(!s.name.empty());
        REQUIRE(hl::findParam(s.key) == s.id);
        if (s.automatable)
            ++automatable;

        const float normDef = hl::toNormalized(s, s.def);
        REQUIRE(normDef >= -1.0e-5f);
        REQUIRE(normDef <= 1.00001f);
        const float back = hl::fromNormalized(s, normDef);
        CHECK(back == Catch::Approx(s.def).margin(std::max(1.0e-3f, 1.0e-3f * std::abs(s.max - s.min))));

        const std::string text = hl::formatValue(s, s.def);
        REQUIRE(!text.empty());
        const auto parsed = hl::parseValue(s, text);
        REQUIRE(parsed.has_value());
    }
    CHECK(automatable == hl::kAutomatableCount);
    CHECK(automatable <= 64);
}

TEST_CASE("An unreadable via source cannot turn a preset route up to full strength", "[core][preset]") {
    std::string error;
    CHECK_FALSE(hl::parsePreset(
        R"({"modMatrix":[{"source":"Velocity","dest":"filt1Cutoff","amount":-1,"via":"Unknown"}]})", &error));
    CHECK(error.find("route 1") != std::string::npos);
}

TEST_CASE("Preset imports report the bad slot and reject an oversized matrix", "[core][preset]") {
    const std::string route = R"({"source":"Velocity","dest":"filt1Cutoff","amount":-1})";
    std::string list = R"({"modMatrix":[)" + route;
    for (const auto* bad : {R"({"source":"Velocity","dest":"typo","amount":-1})",
                            R"({"source":"Velocity","dest":"filt1Cutoff","amount":-1,"map":"invalid"})",
                            R"({"source":"Velocity","dest":"filt1Cutoff"})", "null"}) {
        CAPTURE(bad);
        std::string error;
        CHECK_FALSE(hl::parsePreset(list + "," + bad + "]}", &error));
        CHECK(error.find("route 2") != std::string::npos);
    }
    for (int i = 1; i < hl::kModSlotCount; ++i)
        list += "," + route;
    const auto full = hl::parsePreset(list + "]}");
    REQUIRE(full);
    CHECK(full->routes.back().source == hl::ModSource::vel);
    CHECK_FALSE(hl::parsePreset(list + "," + route + "]}"));
    CHECK_FALSE(hl::parsePreset(R"({"modMatrix":{}})"));
}

TEST_CASE("Legacy presets open on Original and new presets must identify their bank", "[core][preset]") {
    const auto original = hl::parsePreset(R"({"schemaVersion":1,"params":{"oscATable":"Liquid Metal"}})");
    REQUIRE(original);
    CHECK(original->params.wavetableIndex() == 15);
    CHECK_FALSE(hl::parsePreset(R"({"schemaVersion":2,"params":{}})"));
    CHECK_FALSE(hl::parsePreset(R"({"schemaVersion":2,"params":{"oscABank":"Missing"}})"));
    CHECK_FALSE(hl::parsePreset(R"({"schemaVersion":3})"));
}

TEST_CASE("Preset JSON serialization round-trips parameters, macros, routes, and curves", "[core]") {
    hl::Preset p;
    p.name = "Silver Prism";
    p.category = "Keys";
    p.params[hl::ParamId::oscATable] = 2.0f;
    p.params[hl::ParamId::oscABank] = 1.0f;
    p.params[hl::ParamId::oscAPos] = 0.64f;
    p.params[hl::ParamId::oscBFmAmt] = 0.42f;
    p.params[hl::ParamId::filt1Cutoff] = 1850.0f;
    p.params[hl::ParamId::filt2Model] = 5.0f;
    p.macroNames[0] = "Shimmer";
    p.macroNames[7] = "Space";

    const auto dst = hl::findModDest("filt1Cutoff");
    REQUIRE(dst.has_value());
    p.routes[0] = hl::ModRoute{hl::ModSource::macro1, *dst, 0.55f, {}, hl::ModSource::wheel};
    p.routes[0].map.count = 3;
    p.routes[0].map.points[0] = {0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[1] = {0.5f, 0.72f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[2] = {1.0f, 1.0f, 0.0f, hba::dsp::Segment::smooth};

    const std::string json = hl::serializePreset(p);
    std::string err;
    const auto back = hl::parsePreset(json, &err);
    INFO(err);
    REQUIRE(back.has_value());
    CHECK(back->params.wavetableIndex() == 18);
    CHECK(back->name == p.name);
    CHECK(back->category == p.category);
    CHECK(back->params[hl::ParamId::oscATable] == Catch::Approx(2.0f));
    CHECK(back->params[hl::ParamId::oscAPos] == Catch::Approx(0.64f).margin(1e-3f));
    CHECK(back->params[hl::ParamId::filt1Cutoff] == Catch::Approx(1850.0f).margin(1.0f));
    CHECK(back->macroNames[0] == "Shimmer");
    CHECK(back->routes[0].source == hl::ModSource::macro1);
    CHECK(back->routes[0].via == hl::ModSource::wheel);
    CHECK(back->routes[0].amount == Catch::Approx(0.55f).margin(1e-3f));
    CHECK(back->routes[0].map.count == 3);
}

TEST_CASE("All 32 wavetables are finite, zero-mean, bounded, and octave mip-limited", "[core]") {
    const auto& bank = hl::wavetableBank();
    REQUIRE(bank.tables.size() == 32);
    for (int ti = 0; ti < hl::kWavetableCount; ++ti) {
        for (int fi = 0; fi < hl::kWtFrames; ++fi) {
            const auto& mip0 =
                bank.tables[static_cast<std::size_t>(ti)].frames[static_cast<std::size_t>(fi)].mips[0].data;
            double sum = 0.0;
            double sumSq = 0.0;
            for (int n = 0; n < hl::kWtSamples; ++n) {
                const double v = mip0[static_cast<std::size_t>(n)];
                REQUIRE(std::isfinite(v));
                REQUIRE(std::abs(v) <= 1.26);
                sum += v;
                sumSq += v * v;
            }
            CHECK(std::abs(sum / static_cast<double>(hl::kWtSamples)) < 0.02);
            const double rms = std::sqrt(sumSq / static_cast<double>(hl::kWtSamples));
            CHECK(rms > 0.20);
            CHECK(rms < 0.72);
            CHECK(mip0[hl::kWtSamples] == mip0[0]);
        }
    }
}

TEST_CASE("Contrast tables have distinct spectra and a moving scan", "[core]") {
    const auto& tables = hl::wavetableBank().tables;
    const auto distance = [](const hl::WavetableFrame& a, const hl::WavetableFrame& b) {
        double power = 0;
        for (std::size_t n = 0; n < hl::kWtSamples; ++n) {
            const double delta = a.mips[0].data[n] - b.mips[0].data[n];
            power += delta * delta;
        }
        return std::sqrt(power / hl::kWtSamples);
    };
    for (std::size_t i = hl::kTablesPerBank; i < tables.size(); ++i) {
        const auto& frames = tables[i].frames;
        CAPTURE(i);
        CHECK(distance(frames.front(), frames.back()) > 0.1);
        for (std::size_t j = 0; j < i; ++j) {
            CAPTURE(j);
            CHECK(distance(frames[hl::kWtFrames / 2], tables[j].frames[hl::kWtFrames / 2]) > 0.05);
        }
    }
}

TEST_CASE("Every mip removes harmonics above its octave limit", "[core]") {
    const hba::dsp::RealFft<hl::kWtSamples> fft;
    for (const auto& table : hl::wavetableBank().tables) {
        for (const auto& frame : table.frames) {
            for (std::size_t m = 1; m < frame.mips.size(); ++m) {
                auto real = frame.mips[m].data;
                CHECK(real.front() == real.back());
                std::array<float, hl::kWtSamples> imag{};
                fft.transformComplex(real.data(), imag.data(), false);
                const std::size_t nyquist = hl::kWtSamples / 2;
                double residual = std::abs(real[0]);
                for (std::size_t k = (nyquist >> m) + 1; k <= nyquist; ++k)
                    residual += std::abs(real[k]) + std::abs(imag[k]);
                CHECK(residual / hl::kWtSamples < 1.0e-5);
            }
        }
    }
}

TEST_CASE("Osc B's Saw and Pulse pictures bend their phase as the engine does", "[core]") {
    for (double fb : {0.25, 0.6, 1.0}) {
        for (double phase = 0.01; phase < 1.0; phase += 0.0371) {
            CAPTURE(fb, phase);
            const double bent = hl::oscBEdgeFeedbackPhase(phase, fb);
            CHECK(hl::evalOscBShape(hl::OscBShape::saw, phase, fb) == Catch::Approx(2.0 * bent - 1.0).margin(1.0e-12));
            CHECK(hl::evalOscBShape(hl::OscBShape::pulse, phase, fb) == (bent < 0.5 ? 0.88 : -0.88));
        }
    }
}

TEST_CASE("Shaper first antiderivatives match raw nonlinearities numerically", "[core]") {
    constexpr double h = 1.0e-5;
    for (int m = 0; m < static_cast<int>(hl::DriveMode::count); ++m) {
        const auto mode = static_cast<hl::DriveMode>(m);
        for (double u : {-1.8, -1.1, -0.75, -0.25, 0.0, 0.25, 0.75, 1.1, 1.8}) {
            const double deriv = (hl::shaperF1(mode, u + h) - hl::shaperF1(mode, u - h)) / (2.0 * h);
            const double exact = hl::shaperRaw(mode, u);
            CHECK(deriv == Catch::Approx(exact).margin(1.0e-4));
        }
    }
}

TEST_CASE("AdaaShaper handles live DriveMode switches at tiny du and non-finite inputs without spikes", "[core]") {
    hl::AdaaShaper sh;
    sh.reset();
    // Prime in Quartic at x = 0.65, then switch across every mode with tiny du = 1e-5 where a stale F1 would explode!
    double x = 0.65;
    const double y0 = sh.process(hl::DriveMode::quartic, 0.85, x);
    REQUIRE(std::isfinite(y0));
    for (hl::DriveMode m : {hl::DriveMode::cubic, hl::DriveMode::waveWrap, hl::DriveMode::sineClip,
                            hl::DriveMode::quartic, hl::DriveMode::clean, hl::DriveMode::waveWrap}) {
        x += 1.0e-5;
        const double y = sh.process(m, 0.85, x);
        REQUIRE(std::isfinite(y));
        CHECK(std::abs(y) < 1.5);
    }
    CHECK(sh.process(hl::DriveMode::quartic, 0.9, std::numeric_limits<double>::quiet_NaN()) == 0.0);
    CHECK(std::isfinite(sh.process(hl::DriveMode::quartic, 0.9, 1.0e6)));
}

TEST_CASE("Choice parser accepts ergonomic ASCII fallbacks for Unicode symbols", "[core]") {
    const auto q2 = hl::parseValue(hl::spec(hl::ParamId::quality), "2x");
    const auto q4 = hl::parseValue(hl::spec(hl::ParamId::quality), "4X");
    REQUIRE(q2.has_value());
    REQUIRE(q4.has_value());
    CHECK(*q2 == Catch::Approx(1.0f));
    CHECK(*q4 == Catch::Approx(2.0f));

    const auto b12 = hl::parseValue(hl::spec(hl::ParamId::bendRange), "12");
    const auto b12st = hl::parseValue(hl::spec(hl::ParamId::bendRange), "+-12 st");
    const auto b48 = hl::parseValue(hl::spec(hl::ParamId::bendRange), "48 st");
    REQUIRE(b12.has_value());
    REQUIRE(b12st.has_value());
    REQUIRE(b48.has_value());
    CHECK(*b12 == Catch::Approx(2.0f));
    CHECK(*b12st == Catch::Approx(2.0f));
    CHECK(*b48 == Catch::Approx(4.0f));

    const auto rHalf = hl::parseValue(hl::spec(hl::ParamId::mod1Ratio), "/2");
    const auto r2x = hl::parseValue(hl::spec(hl::ParamId::mod1Ratio), "2x");
    REQUIRE(rHalf.has_value());
    REQUIRE(r2x.has_value());
    CHECK(*rHalf == Catch::Approx(2.0f));
    CHECK(*r2x == Catch::Approx(4.0f));
}
