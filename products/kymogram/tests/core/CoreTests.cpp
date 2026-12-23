// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vn/dac_law.h"
#include "vn/modulation.h"
#include "vn/params.h"
#include "vn/preset.h"
#include "vn/sample.h"
#include "vn/zplane_law.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

namespace {

double framePeak(const vn::SampleData& s, int frame) {
    double peak = 0.0;
    for (int k = 0; k < vn::kScanFrameLength; ++k)
        peak = std::max(
            peak, static_cast<double>(std::abs(s.mips[0][static_cast<std::size_t>(frame * vn::kScanFrameLength + k)])));
    return peak;
}

// The largest change in dB anywhere above -30 dB between neighbouring morph settings `step` apart.
double steepestMorphStep(int model, double step) {
    constexpr double fs = 48000.0;
    vn::zplane::Setting s;
    s.model = model;
    s.freq = 0.5;
    s.transform = 0.5;
    s.twelve = true;
    double worst = 0.0;
    for (double m = 0.0; m + step <= 1.0 + 1e-12; m += step) {
        s.morph = m;
        const auto a = vn::zplane::design(s, fs);
        s.morph = m + step;
        const auto b = vn::zplane::design(s, fs);
        for (int k = 0; k < 64; ++k) {
            const double hz = 30.0 * std::pow(18000.0 / 30.0, static_cast<double>(k) / 63.0);
            const double da = vn::zplane::magnitudeDb(a, hz, fs);
            const double db = vn::zplane::magnitudeDb(b, hz, fs);
            if (da > -30.0 && db > -30.0)
                worst = std::max(worst, std::abs(da - db));
        }
    }
    return worst;
}

} // namespace

TEST_CASE("Parameter table invariants and formatting round-trip", "[core]") {
    int featured = 0;
    for (std::size_t i = 0; i < vn::kParamCount; ++i) {
        const auto& s = vn::kParams[i];
        REQUIRE(static_cast<std::size_t>(s.id) == i);
        REQUIRE(!s.key.empty());
        REQUIRE(!s.name.empty());
        REQUIRE(vn::findParam(s.key) == s.id);
        if (s.featured)
            ++featured;

        const float normDef = vn::toNormalized(s, s.def);
        REQUIRE(normDef >= -1.0e-5f);
        REQUIRE(normDef <= 1.00001f);
        const float back = vn::fromNormalized(s, normDef);
        CHECK(back == Catch::Approx(s.def).margin(std::max(1.0e-3f, 1.0e-3f * std::abs(s.max - s.min))));

        const std::string text = vn::formatValue(s, s.def);
        REQUIRE(!text.empty());
        const auto parsed = vn::parseValue(s, text);
        REQUIRE(parsed.has_value());
    }
    CHECK(featured == vn::kFeaturedCount);
    CHECK(featured > 0);
    CHECK(vn::kAutomatableCount == 185);
    CHECK(vn::spec(vn::ParamId::source).choices.size() == static_cast<std::size_t>(vn::kSourceCount));
    CHECK(vn::spec(vn::ParamId::zModel).choices.size() == static_cast<std::size_t>(vn::kZModelCount));
}

TEST_CASE("An unreadable via source cannot turn a preset route up to full strength", "[core][preset]") {
    std::string error;
    CHECK_FALSE(
        vn::parsePreset(R"({"modMatrix":[{"source":"Velocity","dest":"zFreq","amount":-1,"via":"Unknown"}]})", &error));
    CHECK(error.find("route 1") != std::string::npos);
}

TEST_CASE("Preset JSON round-trips parameters, macro names, routes and response maps", "[core]") {
    vn::Preset p;
    p.name = "Glass Caliper";
    p.category = "Keys";
    p.params[vn::ParamId::source] = 3.0f;
    p.params[vn::ParamId::start] = 0.64f;
    p.params[vn::ParamId::loopLength] = 0.0123f;
    p.params[vn::ParamId::dacClock] = 22050.0f;
    p.params[vn::ParamId::zModel] = 5.0f;
    p.macroNames[0] = "Scan";
    p.macroNames[7] = "Space";

    const auto dst = vn::findModDest("zFreq");
    REQUIRE(dst.has_value());
    p.routes[0] = vn::ModRoute{vn::ModSource::macro1, *dst, 0.55f, {}, vn::ModSource::wheel};
    p.routes[0].map.count = 3;
    p.routes[0].map.points[0] = {0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[1] = {0.5f, 0.72f, 0.0f, hba::dsp::Segment::smooth};
    p.routes[0].map.points[2] = {1.0f, 1.0f, 0.0f, hba::dsp::Segment::smooth};

    const std::string json = vn::serializePreset(p);
    std::string err;
    const auto back = vn::parsePreset(json, &err);
    INFO(err);
    REQUIRE(back.has_value());
    CHECK(back->name == p.name);
    CHECK(back->category == p.category);
    CHECK(back->params[vn::ParamId::source] == Catch::Approx(3.0f));
    CHECK(back->params[vn::ParamId::start] == Catch::Approx(0.64f).margin(1e-5f));
    // A short loop is a few samples of a long source: it must survive the file to the sample.
    CHECK(back->params[vn::ParamId::loopLength] == Catch::Approx(0.0123f).margin(2e-6f));
    CHECK(back->params[vn::ParamId::dacClock] == Catch::Approx(22050.0f).margin(0.01f));
    CHECK(back->macroNames[0] == "Scan");
    CHECK(back->routes[0].source == vn::ModSource::macro1);
    CHECK(back->routes[0].via == vn::ModSource::wheel);
    CHECK(back->routes[0].amount == Catch::Approx(0.55f).margin(1e-3f));
    CHECK(back->routes[0].map.count == 3);
}

TEST_CASE("The vault: 12 scan tables and 12 samples, finite, bounded and built once", "[core]") {
    const auto& bank = vn::vault();
    REQUIRE(&bank == &vn::vault());
    for (int i = 0; i < vn::kVaultCount; ++i) {
        const auto& s = bank[static_cast<std::size_t>(i)];
        INFO("source " << i << " " << (s ? s->name : std::string("null")));
        REQUIRE(s != nullptr);
        CHECK(s->name == vn::spec(vn::ParamId::source).choices[static_cast<std::size_t>(i)]);
        CHECK(s->rate > 0.0);
        CHECK(s->rootHz > 8.0);
        CHECK(s->length >= 512);
        REQUIRE(s->mipCount >= 1);
        for (int m = 0; m < s->mipCount; ++m) {
            const auto& d = s->mips[static_cast<std::size_t>(m)];
            REQUIRE(!d.empty());
            double peak = 0.0;
            for (float x : d) {
                REQUIRE(std::isfinite(x));
                peak = std::max(peak, static_cast<double>(std::abs(x)));
            }
            CHECK(peak <= 1.0);
            CHECK(peak > 0.05);
        }
        if (i < vn::kScanTableCount) {
            REQUIRE(s->scan());
            CHECK(s->frames == vn::kScanFrames);
            CHECK(s->mips[0].size() == static_cast<std::size_t>(vn::kScanFrames * vn::kScanFrameLength));
            for (int f = 0; f < vn::kScanFrames; ++f) {
                double sum = 0.0, sq = 0.0;
                for (int k = 0; k < vn::kScanFrameLength; ++k) {
                    const double x =
                        static_cast<double>(s->mips[0][static_cast<std::size_t>(f * vn::kScanFrameLength + k)]);
                    sum += x;
                    sq += x * x;
                }
                const double n = static_cast<double>(vn::kScanFrameLength);
                CHECK(std::abs(sum / n) < 1.0e-3);
                // Every frame plays at one loudness, unless a peaky frame reached the ceiling first.
                const double rms = std::sqrt(sq / n);
                CHECK(rms <= 0.26);
                if (rms < 0.24)
                    CHECK(framePeak(*s, f) > 0.95);
            }
        } else {
            CHECK_FALSE(s->scan());
            CHECK(s->sliceCount >= 1);
            CHECK(s->sliceStart(0) == 0);
            CHECK(s->sliceEnd(s->sliceCount - 1) == s->length);
            for (int k = 0; k < s->sliceCount; ++k)
                CHECK(s->sliceEnd(k) > s->sliceStart(k));
        }
    }
    CHECK(bank[static_cast<std::size_t>(vn::kScanTableCount + 2)]->sliceCount == 16);
    CHECK(bank[static_cast<std::size_t>(vn::kScanTableCount + 9)]->sliceCount == 16);
}

TEST_CASE("The quantiser steps at 2^(bits-1) levels, holds 24 bits and is odd in mu-law", "[core]") {
    for (double bits : {6.0, 8.0, 12.0, 16.0}) {
        const double step = 1.0 / std::exp2(bits - 1.0);
        double worst = 0.0;
        for (int i = -1000; i <= 1000; ++i) {
            const double x = 0.95 * static_cast<double>(i) / 1000.0;
            worst = std::max(worst, std::abs(vn::dac::quantize(x, bits, false) - x));
        }
        CHECK(worst <= 0.5 * step + 1.0e-12);
        CHECK(vn::dac::stepDb(bits, false) == Catch::Approx(20.0 * std::log10(step)).margin(1e-9));
    }
    CHECK(vn::dac::quantize(0.123456789, 24.0, false) == Catch::Approx(0.123456789).margin(1e-7));
    double prev = -2.0;
    for (int i = -500; i <= 500; ++i) {
        const double x = static_cast<double>(i) / 500.0;
        const double q = vn::dac::quantize(x, 12.0, true);
        CHECK(q >= prev);
        CHECK(vn::dac::quantize(-x, 12.0, true) == Catch::Approx(-q).margin(1e-12));
        prev = q;
    }
    CHECK(vn::dac::quantize(0.0, 12.0, true) == 0.0);
    // Mu-law spends its steps on quiet signals: a quiet one keeps more of itself than at linear 12 bits.
    const double quiet = 0.0031;
    CHECK(std::abs(vn::dac::quantize(quiet, 12.0, true) - quiet) <
          std::abs(vn::dac::quantize(quiet, 12.0, false) - quiet));
}

TEST_CASE("The preamp's antiderivatives integrate its transfer", "[core]") {
    using S = vn::dac::PreampShaper;
    for (double u = -3.0; u <= 3.0; u += 0.0625) {
        constexpr double h = 1.0e-4;
        CHECK((S::ad1(u + h) - S::ad1(u - h)) / (2.0 * h) == Catch::Approx(S::eval(u)).margin(1e-6));
        CHECK((S::ad2(u + h) - S::ad2(u - h)) / (2.0 * h) == Catch::Approx(S::ad1(u)).margin(1e-6));
        CHECK(std::abs(S::eval(u)) <= 1.0);
    }
    for (double a : {0.0, 0.3, 1.0}) {
        // Unity small-signal gain at every amount, through its own bias, so the drive never jumps the level.
        constexpr double d = 1.0e-4;
        const double slope = (vn::dac::preampTransfer(d, a) - vn::dac::preampTransfer(-d, a)) / (2.0 * d);
        INFO("amount " << a);
        CHECK(vn::dac::preampTransfer(0.0, a) == Catch::Approx(0.0).margin(1e-12));
        CHECK(slope > 0.0);
    }
}

TEST_CASE("The output filter is -3.01 dB at its cutoff in Butterworth and Q in Warm", "[core]") {
    for (double fs : {44100.0, 96000.0, 192000.0}) {
        for (double clock : {8000.0, 22050.0, 32000.0}) {
            const auto bw = vn::dac::reconDesign(vn::Recon::butterworth, clock, fs);
            REQUIRE(bw.count == 2);
            const double fc = vn::dac::reconCutoffHz(vn::Recon::butterworth, clock);
            if (fc < 0.45 * fs) {
                CHECK(20.0 * std::log10(vn::dac::reconMagnitude(bw, fc, fs)) == Catch::Approx(-3.0103).margin(0.01));
                CHECK(vn::dac::reconMagnitude(bw, 10.0, fs) == Catch::Approx(1.0).margin(1e-4));
            }
            const auto warm = vn::dac::reconDesign(vn::Recon::warm, clock, fs);
            REQUIRE(warm.count == 1);
            const double fw = vn::dac::reconCutoffHz(vn::Recon::warm, clock);
            CHECK(vn::dac::reconMagnitude(warm, fw, fs) == Catch::Approx(vn::dac::kWarmQ).margin(1e-3));
            CHECK(vn::dac::reconDesign(vn::Recon::raw, clock, fs).count == 0);
        }
    }
}

TEST_CASE("Every z-plane model keeps every pole inside the unit circle at 44.1 to 192 kHz", "[core]") {
    int designs = 0;
    for (double fs : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0}) {
        for (int m = 0; m < vn::kZModelCount; ++m) {
            for (bool twelve : {false, true}) {
                for (int im = 0; im <= 4; ++im) {
                    for (int jf = 0; jf <= 10; ++jf) {
                        for (int kt = 0; kt <= 2; ++kt) {
                            for (double scale : {1.0 / 256.0, 0.5, 1.0, 4.0, 256.0}) {
                                vn::zplane::Setting s;
                                s.model = m;
                                s.morph = 0.25 * static_cast<double>(im);
                                s.freq = 0.1 * static_cast<double>(jf);
                                s.transform = 0.5 * static_cast<double>(kt);
                                s.scale = scale;
                                s.twelve = twelve;
                                const auto d = vn::zplane::design(s, fs);
                                REQUIRE(d.count == vn::zplane::sectionCount(twelve));
                                const double r = vn::zplane::maxPoleRadius(d);
                                INFO(vn::zplane::model(m).name << " fs " << fs << " morph " << s.morph << " freq "
                                                               << s.freq << " T " << s.transform << " scale " << scale);
                                REQUIRE(r < 1.0);
                                for (double hz : {20.0, 200.0, 2000.0, 0.4 * fs}) {
                                    const double g = vn::zplane::magnitude(d, hz, fs);
                                    REQUIRE(std::isfinite(g));
                                    REQUIRE(g < 1.0e4);
                                }
                                ++designs;
                            }
                        }
                    }
                }
            }
        }
    }
    CHECK(designs > 30000);
}

TEST_CASE("A z-plane morph glides: its steps shrink with the step, so nothing in it jumps", "[core]") {
    for (int m = 0; m < vn::kZModelCount; ++m) {
        const double coarse = steepestMorphStep(m, 0.01);
        const double fine = steepestMorphStep(m, 0.001);
        INFO(vn::zplane::model(m).name << ": " << coarse << " dB per 1%, " << fine << " dB per 0.1%");
        CHECK(fine < 0.3 * coarse + 0.02);
    }
}

TEST_CASE("Pitch detection finds a low note at every import rate", "[core]") {
    for (const double rate : {44100.0, 96000.0, 192000.0, 384000.0}) {
        for (const double hz : {55.0, 110.0, 440.0}) {
            std::vector<float> tone(static_cast<std::size_t>(0.5 * rate));
            for (std::size_t i = 0; i < tone.size(); ++i)
                tone[i] =
                    static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / rate));
            INFO(hz << " Hz at " << rate << " Hz");
            CHECK(vn::detectPitch(tone, rate) == Catch::Approx(hz).epsilon(0.003));
        }
    }
}

TEST_CASE("Import finds the pitch, the hits and the level of a player's sample", "[core]") {
    constexpr double rate = 44100.0;
    std::vector<float> tone(static_cast<std::size_t>(rate));
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] =
            static_cast<float>(0.2 + 0.4 * std::sin(2.0 * std::numbers::pi * 220.0 * static_cast<double>(i) / rate));
    CHECK(vn::detectPitch(tone, rate) == Catch::Approx(220.0).epsilon(0.003));

    vn::ImportReport report;
    const auto user = vn::buildUserSample(tone, rate, "tone", &report);
    REQUIRE(user != nullptr);
    CHECK(user->user);
    CHECK(user->rootHz == Catch::Approx(220.0).epsilon(0.003));
    CHECK(report.detectedHz == Catch::Approx(220.0).epsilon(0.003));
    double mean = 0.0, peak = 0.0;
    const auto& d = user->mips[0];
    for (std::size_t i = 0; i < d.size(); ++i) {
        if (i >= d.size() / 2)
            mean += static_cast<double>(d[i]);
        peak = std::max(peak, static_cast<double>(std::abs(d[i])));
    }
    mean /= static_cast<double>(d.size() - d.size() / 2);
    CHECK(std::abs(mean) < 0.01); // the 0.2 offset is gone
    CHECK(peak == Catch::Approx(0.891).margin(0.01));
    CHECK(static_cast<int>(user->overviewMin.size()) == vn::kOverviewPoints);

    // Four hits a quarter second apart: four slices, each starting at its hit.
    std::vector<float> hits(static_cast<std::size_t>(rate));
    for (int h = 0; h < 4; ++h) {
        const auto start = static_cast<std::size_t>(0.25 * rate * h + 100);
        for (std::size_t i = 0; i < 2000; ++i)
            hits[start + i] =
                static_cast<float>(0.8 * std::exp(-static_cast<double>(i) / 300.0) *
                                   std::sin(2.0 * std::numbers::pi * 180.0 * static_cast<double>(i) / rate));
    }
    const auto slices = vn::detectSlices(hits, rate, vn::kMaxSlices);
    REQUIRE(slices.size() == 4);
    for (int h = 0; h < 4; ++h)
        CHECK(std::abs(slices[static_cast<std::size_t>(h)] - static_cast<int>(0.25 * rate * h + 100)) < 400);

    // A silent file still loads as something playable, never a divide by zero.
    std::vector<float> silence(64, 0.0f);
    const auto quiet = vn::buildUserSample(silence, rate, "silence", nullptr);
    REQUIRE(quiet != nullptr);
    for (float x : quiet->mips[0])
        CHECK(std::isfinite(x));
    CHECK(quiet->length >= 512);
}

TEST_CASE("Choice parser accepts ergonomic ASCII fallbacks for Unicode symbols", "[core]") {
    const auto q2 = vn::parseValue(vn::spec(vn::ParamId::quality), "2x");
    const auto q4 = vn::parseValue(vn::spec(vn::ParamId::quality), "4X");
    REQUIRE(q2.has_value());
    REQUIRE(q4.has_value());
    CHECK(*q2 == Catch::Approx(1.0f));
    CHECK(*q4 == Catch::Approx(2.0f));

    const auto b12 = vn::parseValue(vn::spec(vn::ParamId::bendRange), "12");
    const auto b48 = vn::parseValue(vn::spec(vn::ParamId::bendRange), "48 st");
    REQUIRE(b12.has_value());
    REQUIRE(b48.has_value());
    CHECK(*b12 == Catch::Approx(2.0f));
    CHECK(*b48 == Catch::Approx(4.0f));

    const auto clock = vn::parseValue(vn::spec(vn::ParamId::dacClock), "22.05k");
    REQUIRE(clock.has_value());
    CHECK(*clock == Catch::Approx(22050.0f).margin(1.0f));
}

TEST_CASE("Every engine row survives a preset and follows an automated macro through the matrix", "[core][engine]") {
    vn::Preset sound;
    sound.params[vn::ParamId::engine] = static_cast<float>(vn::SampleEngine::additive);
    for (const auto field : hba::core::kSampleOrder) {
        const auto id = vn::sampleParam(field);
        const auto& row = vn::spec(id);
        const auto index = static_cast<std::size_t>(field);
        CAPTURE(row.key);
        REQUIRE(vn::Matrix::destFor(id));
        REQUIRE(row.def == hba::core::sampleRange(field).def);
        sound.routes[index] = vn::Matrix::route(vn::ModSource::macro1, id, 1.0f);
        sound.params[id] = row.min;
    }
    const auto copy = vn::parsePreset(vn::serializePreset(sound));
    REQUIRE(copy);
    CHECK(copy->params.choice(vn::ParamId::engine) == static_cast<int>(vn::SampleEngine::additive));
    vn::ModSourceValues sources{};
    sources[static_cast<std::size_t>(vn::ModSource::macro1)] = 1.0;
    const auto moved = vn::Matrix::apply(copy->params, vn::Matrix::sums(copy->routes, sources));
    for (const auto f : hba::core::kSampleOrder) {
        const auto id = vn::sampleParam(f);
        CAPTURE(vn::spec(id).key);
        CHECK(copy->params[id] == vn::spec(id).min);
        CHECK(moved[id] > copy->params[id]);
        CHECK(moved[id] <= vn::spec(id).max);
    }
    const auto older = vn::parsePreset(R"({"params":{"zMorph":0.6}})");
    REQUIRE(older);
    CHECK(older->params.choice(vn::ParamId::engine) == 0);
    CHECK(older->params[vn::sampleParam(hba::core::SampleField::partials)] == 128.0f);
}
