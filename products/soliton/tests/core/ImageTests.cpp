// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "so/image.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

TEST_CASE("WAV resynthesis finds a weak off-bin root below a changing series of overtones", "[image]") {
    for (const int rate : {44100, 48000, 96000}) {
        CAPTURE(rate);
        std::vector<float> audio(static_cast<std::size_t>(rate));
        for (std::size_t i = 0; i < audio.size(); ++i) {
            const double angle = 2 * std::numbers::pi * 59.37 * static_cast<double>(i) / rate;
            audio[i] =
                static_cast<float>(.2 * std::sin(angle) + std::sin(2 * angle) +
                                   (i < audio.size() / 2 ? .6 * std::sin(3 * angle) : .45 * std::sin(111 * angle)));
        }
        const auto result = so::analyseAudio("Reed", audio, rate);
        INFO(result.error);
        REQUIRE(result.image);
        const auto& image = *result.image;
        CHECK(image.name == "Reed");
        CHECK(image.amplitude(1, .25f) == Catch::Approx(.2f).margin(.015f));
        CHECK(image.amplitude(2, .25f) == Catch::Approx(1.f).margin(.015f));
        CHECK(image.amplitude(3, .25f) == Catch::Approx(.6f).margin(.015f));
        CHECK(image.amplitude(3, .75f) < .003f);
        CHECK(image.amplitude(111, .25f) < .003f);
        CHECK(image.amplitude(111, .75f) == Catch::Approx(.45f).margin(.015f));
    }
}

TEST_CASE("Ultrasonic energy never folds onto the audible harmonics", "[image]") {
    for (const int rate : {88200, 96000, 176400, 192000}) {
        CAPTURE(rate);
        std::vector<float> samples(static_cast<std::size_t>(rate));
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const double phase = 2 * std::numbers::pi * 100 * static_cast<double>(i) / rate;
            samples[i] = static_cast<float>(std::sin(phase) + .5 * std::sin(2 * phase) + .25 * std::sin(200 * phase) +
                                            .4 * std::sin(400 * phase));
        }
        const auto result = so::analyseAudio("High rate", samples, rate);
        REQUIRE(result.image);
        CHECK(result.image->amplitude(2, .5f) == Catch::Approx(.5f).margin(.01f));
        CHECK(result.image->amplitude(41, .5f) < .001f);
        CHECK(result.image->amplitude(80, .5f) < .001f);
        CHECK(result.image->amplitude(200, .5f) == Catch::Approx(.25f).margin(.005f));
        CHECK(result.image->amplitude(400, .5f) < .001f);
    }
}

TEST_CASE("PNG columns scan left to right with nine octaves from the bottom", "[image]") {
    std::array<float, 20> levels{};
    levels[0] = 1.f;
    levels[17] = .7f;
    levels[18] = .1f;
    const auto result = so::analysePixels("Arc", levels, 2, 10);
    REQUIRE(result.image);
    const auto& image = *result.image;
    CHECK(image.amplitude(1, 0) == Catch::Approx(.1f).margin(.001f));
    CHECK(image.amplitude(2, 1) == Catch::Approx(.7f).margin(.001f));
    CHECK(image.amplitude(4, 1) == 0);
    CHECK(image.amplitude(512, 0) == 1);
    CHECK(image.amplitude(512, .5f) == Catch::Approx(.5f).margin(.001f));
    CHECK(image.amplitude(512, 1) == 0);
}

TEST_CASE("A one-pixel gesture survives reducing a large picture to a playable image", "[image]") {
    std::vector<float> levels(1536 * 1536);
    levels[1200 * 1536 + 100] = 1.f;
    const auto result = so::analysePixels("Dot", levels, 1536, 1536);
    REQUIRE(result.image);
    CHECK(result.image->amplitude(4, 8.f / 127.f) == Catch::Approx(1.f).margin(.001f));
}

TEST_CASE("Image recall is exact without the source file and rejects damaged data", "[image]") {
    const auto source = so::analysePixels("Rain: 雨", std::array{.12f, .92f, .74f, .83f}, 2, 2);
    REQUIRE(source.image);
    const auto encoded = so::serializeImage(*source.image);
    std::string error;
    const auto image = so::parseImage(encoded, &error);
    INFO(error);
    REQUIRE(image);
    CHECK(image->name == source.image->name);
    CHECK(so::serializeImage(*image) == encoded);
    for (int h = 1; h <= 512; ++h)
        CHECK(image->amplitude(h, .43f) == source.image->amplitude(h, .43f));
    auto damaged = encoded;
    damaged[1000] = damaged[1000] == 'a' ? 'b' : 'a';
    for (const auto& data : {std::string{}, encoded.substr(0, encoded.size() - 1), damaged, encoded + "x"}) {
        error.clear();
        CHECK_FALSE(so::parseImage(data, &error));
        CHECK_FALSE(error.empty());
    }
}

TEST_CASE("Unplayable imports return a reason", "[image]") {
    const std::vector<float> silence(48000);
    const std::vector<float> dc(48000, .7f);
    std::array<float, 10> onlyAnchor{};
    onlyAnchor.back() = 1.f;
    CHECK_FALSE(so::analysePixels("Sub", onlyAnchor, 1, 10).image);
    const std::array<float, 2> invalid{1.f, std::numeric_limits<float>::quiet_NaN()};
    for (const auto& result : {so::analyseAudio("Empty", {}, 48000), so::analyseAudio("Hush", silence, 48000),
                               so::analyseAudio("Rate", silence, 0), so::analyseAudio("DC", dc, 48000),
                               so::analysePixels("Bad", invalid, 1, 2), so::analysePixels("Black", silence, 480, 100),
                               so::analysePixels("Size", silence, 1, 2)}) {
        CHECK_FALSE(result.image);
        CHECK_FALSE(result.error.empty());
    }
}
