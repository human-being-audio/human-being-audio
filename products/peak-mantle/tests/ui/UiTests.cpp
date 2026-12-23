// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "fake_model.h"
#include "pictures.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace {
constexpr int kFreeSlot = 26;
}

TEST_CASE("At rest routes play macros and handles store inverse throughRoutes", "[ui]") {
    cr::ui::FakeModel model;
    model.setModRoute(kFreeSlot, cr::makeRoute(cr::ModSource::macro1, cr::ParamId::chirpFocus, 0.5f));
    model.set(cr::ParamId::chirpFocus, 500.0f);
    model.set(cr::ParamId::macro1, 0.5f);
    model.refreshVisuals();
    // chirpFocus reach is 3 octaves -> 0.5 * 0.5 * 3 = +0.75 octaves
    const double expected = 500.0 * std::pow(2.0, 0.75);
    CHECK(model.restParams()[cr::ParamId::chirpFocus] == Catch::Approx(expected).epsilon(1e-4));
    const float stored = model.throughRoutes(cr::ParamId::chirpFocus, 1000.0);
    model.set(cr::ParamId::chirpFocus, stored);
    model.refreshVisuals();
    CHECK(model.restParams()[cr::ParamId::chirpFocus] == Catch::Approx(1000.0).epsilon(1e-4));
}

TEST_CASE("Via scaling modulates route depth smoothly across 0..1", "[ui]") {
    cr::ui::FakeModel model;
    REQUIRE(model.routesVia());
    for (int s = 0; s < cr::kModSlotCount; ++s)
        model.setModRoute(s, cr::ModRoute{});
    model.set(cr::ParamId::dispersion, 0.1f);
    model.setModRoute(kFreeSlot,
                      cr::makeRoute(cr::ModSource::macro2, cr::ParamId::dispersion, 0.6f, {}, cr::ModSource::macro3));
    model.set(cr::ParamId::macro2, 1.0f);
    model.set(cr::ParamId::macro3, 0.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[cr::ParamId::dispersion] == Catch::Approx(0.1f).margin(1e-4f));

    model.set(cr::ParamId::macro3, 0.5f);
    model.refreshVisuals();
    CHECK(model.restParams()[cr::ParamId::dispersion] == Catch::Approx(0.4f).margin(1e-4f));

    model.set(cr::ParamId::macro3, 1.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[cr::ParamId::dispersion] == Catch::Approx(0.7f).margin(1e-4f));
}

TEST_CASE("UI Pictures match cr/crest.h exact analytical laws", "[ui]") {
    cr::ui::FakeModel model;
    model.set(cr::ParamId::dispersion, 0.7f);
    model.set(cr::ParamId::chirpFocus, 900.0f);
    model.set(cr::ParamId::ottDepth, 0.55f);
    model.set(cr::ParamId::clipDrive, 6.0f);
    model.set(cr::ParamId::clipThresh, -2.0f);
    model.set(cr::ParamId::ceiling, -1.0f);
    model.play(true);
    for (int i = 0; i < 40; ++i)
        model.refreshVisuals();
    REQUIRE(model.sounding());

    const auto played = model.playedParams();
    cr::ui::Pictures pic{};
    cr::ui::fillPictures(pic, played, model.sampleRate());
    for (int i = 0; i < cr::ui::kCurvePoints; i += 19) {
        const auto idx = static_cast<std::size_t>(i);
        const double hz = static_cast<double>(cr::ui::gridHz(i));
        CHECK(pic.chirpGdMs[idx] ==
              Catch::Approx(cr::law::chirpGroupDelayMs(hz, pic.chirpPlan, model.sampleRate())).margin(1e-4));
        const double x = -1.0 + 2.0 * static_cast<double>(i) / static_cast<double>(cr::ui::kCurvePoints - 1);
        CHECK(pic.clipTransfer[idx] ==
              Catch::Approx(cr::law::evalClipTransfer(x, pic.clipMode, pic.clipDriveDb, pic.clipThreshDb, pic.clipKnee))
                  .margin(1e-5));
    }
}

TEST_CASE("The stage plays on through a gap between hits and rests once its history is empty", "[ui]") {
    cr::ui::FakeModel model;
    model.play(true);
    for (int i = 0; i < 40; ++i)
        model.refreshVisuals();
    model.play(false);
    // A frame is 16.7 ms, so half a second of silence is 30 of them and as many columns or more.
    const auto before = model.visuals().engine.horizonSeq;
    for (int i = 0; i < 30; ++i) {
        model.refreshVisuals();
        REQUIRE(model.sounding());
    }
    CHECK(model.visuals().engine.horizonSeq >= before + 30);
    for (int i = 0; i < 150; ++i)
        model.refreshVisuals();
    CHECK_FALSE(model.sounding());
}

namespace {
// A host that calls the plug-in for a while, stops, and calls it again: what the engine reports, read at 60 frames a
// second, and what the editor shows of it.
struct Host {
    cr::ui::Visuals last;
    cr::ui::HorizonHistory history;

    explicit Host(std::uint32_t seq = 0) {
        auto& e = last.engine;
        e.active = true;
        e.gainReductionDb = last.gainReductionDb = 6.0f;
        e.clipShaveDb = 4.0f;
        e.chirpCrestReductionDb = 3.0f;
        e.momentaryLufs = e.shortTermLufs = -14.0f;
        e.horizonSeq = seq;
        read();
    }
    void play(int columns, float peak) {
        auto& e = last.engine;
        for (int i = 0; i < columns; ++i) {
            e.horizonHead = (e.horizonHead + 1) % cr::kHorizonHistory;
            const auto at = static_cast<std::size_t>(e.horizonHead);
            e.horizonInPeak[at] = e.horizonChirpPeak[at] = e.horizonOutPeak[at] = peak;
            e.horizonLufs[at] = -20.0f;
            ++e.horizonSeq;
        }
    }
    cr::ui::Visuals read() {
        auto visuals = last;
        history.follow(visuals, 1.0 / 60.0);
        return visuals;
    }
};

// What is drawn, oldest first.
std::vector<float> drawn(const cr::TelemetrySnapshot& e, const std::array<float, cr::kHorizonHistory>& ring) {
    std::vector<float> out;
    for (int i = 0; i < cr::kHorizonHistory; ++i)
        out.push_back(ring[static_cast<std::size_t>((e.horizonHead + 1 + i) % cr::kHorizonHistory)]);
    return out;
}
} // namespace

TEST_CASE("The horizon shows the engine's columns as they come", "[ui]") {
    Host host{GENERATE(0u, 0xffffffffu - 200u)}; // the count wraps on the way
    host.play(cr::kHorizonHistory, 0.1f);
    host.read();
    float peak = 0.2f;
    for (const int columns : {1, 0, 3, 1, 40, 127, 128, 300}) {
        INFO("columns=" << columns);
        host.play(columns, peak += 0.01f);
        const auto shown = host.read().engine;
        CHECK(shown.active);
        CHECK(drawn(shown, shown.horizonInPeak) == drawn(host.last.engine, host.last.engine.horizonInPeak));
        CHECK(drawn(shown, shown.horizonLufs) == drawn(host.last.engine, host.last.engine.horizonLufs));
    }
}

TEST_CASE("The horizon scrolls to rest where the host stops calling the plug-in", "[ui]") {
    Host host;
    host.play(cr::kHorizonHistory, 0.5f);
    auto shown = host.read();
    const auto first = shown.engine.horizonSeq;
    CHECK(shown.gainReductionDb == 6.0f);
    double restedAt = 0.0;
    for (int frame = 1; frame < 300; ++frame) {
        const double still = frame / 60.0;
        const auto before = shown.engine.horizonSeq;
        shown = host.read();
        const auto& e = shown.engine;
        INFO("still for " << still << " s");
        const int silent = static_cast<int>(e.horizonSeq - first);
        CHECK(e.horizonSeq - before <= 2);
        // Silence comes in from the right.
        std::vector<float> expected(static_cast<std::size_t>(cr::kHorizonHistory - silent), 0.5f);
        expected.resize(static_cast<std::size_t>(cr::kHorizonHistory), 0.0f);
        REQUIRE(drawn(e, e.horizonInPeak) == expected);
        CHECK(e.active == (silent < cr::kHorizonHistory));
        if (silent > 0) {
            CHECK(shown.gainReductionDb == 0.0f);
            CHECK(e.clipShaveDb == 0.0f);
            CHECK(e.momentaryLufs == -120.0f);
        }
        if (!e.active) {
            restedAt = restedAt == 0.0 ? still : restedAt;
            CHECK(e.chirpCrestReductionDb == 0.0f);
            CHECK(e.shortTermLufs == -120.0f);
        }
    }
    CHECK(restedAt == Catch::Approx(0.3 + 128 * 0.016).margin(0.05));
}

TEST_CASE("A pause in which the host never called the plug-in stays on the horizon as a pause", "[ui]") {
    Host host;
    host.play(cr::kHorizonHistory, 0.5f);
    host.read();
    const auto pause = [&](int frames) {
        for (int i = 0; i < frames; ++i)
            host.read();
    };
    SECTION("one that ends while the last hit is still shown") {
        pause(60);
        host.play(3, 0.7f);
        const auto shown = host.read().engine;
        const auto line = drawn(shown, shown.horizonInPeak);
        const auto gap = std::count(line.begin(), line.end(), 0.0f);
        CHECK(gap == static_cast<int>((1.0 - 0.3) / 0.016));
        CHECK(std::count(line.end() - 3, line.end(), 0.7f) == 3);
        CHECK(std::count(line.begin(), line.end() - 3 - gap, 0.5f) == cr::kHorizonHistory - 3 - gap);
        CHECK(shown.active);
    }
    SECTION("one so long that the horizon had come to rest") {
        pause(600);
        host.play(3, 0.7f);
        const auto shown = host.read();
        const auto line = drawn(shown.engine, shown.engine.horizonInPeak);
        CHECK(std::count(line.end() - 3, line.end(), 0.7f) == 3);
        CHECK(std::count(line.begin(), line.end() - 3, 0.0f) == cr::kHorizonHistory - 3);
        CHECK(shown.engine.active);
        CHECK(shown.gainReductionDb == 6.0f);
    }
}

TEST_CASE("A bypass leaves nothing on the horizon", "[ui]") {
    Host host;
    host.play(50, 0.5f);
    host.read();
    // What the plug-in reports while bypassed, and the engine on its return, emptied.
    host.last.engine = cr::TelemetrySnapshot{};
    CHECK_FALSE(host.read().engine.active);
    host.last.engine.active = true;
    host.last.engine.horizonSeq = 50;
    host.play(3, 0.7f);
    const auto shown = host.read().engine;
    const auto peaks = drawn(shown, shown.horizonInPeak);
    const auto loudness = drawn(shown, shown.horizonLufs);
    CHECK(std::count(peaks.begin(), peaks.end(), 0.0f) == cr::kHorizonHistory - 3);
    CHECK(std::count(loudness.begin(), loudness.end(), -60.0f) == cr::kHorizonHistory - 3);
}

TEST_CASE("The Chirp readout names a peak that rose as well as one that fell", "[ui]") {
    CHECK(cr::ui::chirpPeakText(3.21f) == "-3.2");
    CHECK(cr::ui::chirpPeakText(-1.28f) == "+1.3");
    CHECK(cr::ui::chirpPeakText(0.0f) == "0.0");
    CHECK(cr::ui::chirpPeakText(0.049f) == "0.0");
    CHECK(cr::ui::chirpPeakText(-0.049f) == "0.0");
    CHECK(cr::ui::chirpPeakText(14.6f) == "-14.6");
}
