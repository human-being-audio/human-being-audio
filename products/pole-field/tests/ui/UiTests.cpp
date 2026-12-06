// SPDX-License-Identifier: AGPL-3.0-or-later
// The editor's model (the kit's reading of Pole Field): where a handle's ring sits at rest, what a drag stores through
// the routes, how far a route reaches on each control, and that the pictures draw what the engine plays.
#include "fake_model.h"
#include "pictures.h"
#include "theme.h"

#include <hba/kit/top_bar.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

TEST_CASE("At rest the routes play the macros where they are set, and a handle stores through them", "[ui]") {
    pf::ui::FakeModel model;
    model.setModRoute(20, pf::makeRoute(pf::ModSource::macro2, pf::ParamId::morphX, 0.5f));
    model.set(pf::ParamId::macro2, 0.4f);
    model.set(pf::ParamId::morphX, 0.30f);
    model.refreshVisuals();
    // Default routes: Macro 1 +0.8 on Morph X (at 0), Macro 2 +0.5 here: 0.30 + 0.5 * 0.5 * 0.4.
    CHECK(model.restParams()[pf::ParamId::morphX] == Catch::Approx(0.40f).margin(1e-5f));
    const float stored = model.throughRoutes(pf::ParamId::morphX, 0.65);
    model.set(pf::ParamId::morphX, stored);
    model.refreshVisuals();
    CHECK(model.restParams()[pf::ParamId::morphX] == Catch::Approx(0.65f).margin(1e-4f));
    // Out of reach: the nearest it can.
    CHECK(model.throughRoutes(pf::ParamId::morphX, 0.05) == Catch::Approx(0.0f));
}

TEST_CASE("A route reaches as far on its control as the engine moves it", "[ui]") {
    pf::ui::FakeModel model;
    // Freq: 96 semitones of its 96-semitone set range (what plays may go past it, to +-96, as Key tracks).
    CHECK(model.reach(static_cast<int>(pf::ParamId::freq)) == Catch::Approx(1.0f));
    CHECK(model.moved(static_cast<int>(pf::ParamId::freq), 40.0f, 0.5f).value() == Catch::Approx(88.0f));
    // Sub split: one octave of log2(250 / 40) octaves.
    CHECK(model.reach(static_cast<int>(pf::ParamId::subSplit)) == Catch::Approx(1.0f / std::log2(250.0f / 40.0f)));
    CHECK(model.moved(static_cast<int>(pf::ParamId::subSplit), 100.0f, 1.0f).value() == Catch::Approx(200.0f));
    CHECK(model.reach(static_cast<int>(pf::ParamId::cube)) == 0.0f);
}

TEST_CASE("The stage's response is the engine's: the played values through the same formula", "[ui]") {
    pf::ui::FakeModel model;
    model.play(true);
    for (int i = 0; i < 40; ++i)
        model.refreshVisuals();
    REQUIRE(model.sounding());
    const auto played = model.playedParams();
    const auto r = pf::ui::computeResponses(played, model.imprint(), model.sampleRate(), model.oversampling());
    const pf::response::OversamplerResponse os(model.oversampling(), model.sampleRate());
    const pf::response::EffectResponse direct(played, nullptr, model.sampleRate(), model.oversampling(), &os);
    for (int i = 0; i < pf::ui::kCurvePoints; i += 17) {
        const double hz = static_cast<double>(pf::ui::gridHz(i));
        const double db = 20.0 * std::log10(std::abs(direct.at(hz).left));
        CHECK(r.left[static_cast<std::size_t>(i)] == Catch::Approx(db).margin(1e-3));
    }
    model.play(false);
    for (int i = 0; i < 30; ++i) // 300 ms of silence and the pictures rest
        model.refreshVisuals();
    CHECK_FALSE(model.sounding());
}

TEST_CASE("Freq's handles sit on the line drawn, at the centre of the poles", "[ui]") {
    pf::ui::FakeModel model;
    const auto& rest = model.restParams();
    const auto r = pf::ui::computeResponses(rest, model.imprint(), model.sampleRate(), model.oversampling());
    const auto imp = model.imprint();
    CHECK(r.centreHz == Catch::Approx(pf::response::poleCentreHz(rest, &imp)).epsilon(1e-6));
    // Read between the points the way the line is drawn: straight between them on the log axis.
    for (int i = 0; i + 1 < pf::ui::kCurvePoints; i += 23) {
        const auto at = static_cast<std::size_t>(i);
        const float lo = pf::ui::gridHz(i), hi = pf::ui::gridHz(i + 1);
        CHECK(pf::ui::curveAt(r.left, lo) == Catch::Approx(r.left[at]).margin(1e-3));
        CHECK(pf::ui::curveAt(r.left, std::sqrt(lo * hi)) ==
              Catch::Approx(0.5f * (r.left[at] + r.left[at + 1])).margin(1e-3));
    }
    // A phase that wraps between two points is read the short way round, never through 0.
    pf::ui::Curve phase{};
    phase.fill(0.0f);
    phase[100] = 170.0f;
    phase[101] = -170.0f;
    const float mid = std::sqrt(pf::ui::gridHz(100) * pf::ui::gridHz(101));
    CHECK(std::abs(pf::ui::phaseAt(phase, mid)) == Catch::Approx(180.0f).margin(0.01f));
}

TEST_CASE("Fit's handle stays on the crest under the hand as Fit turns through 0, never leaping half the plot",
          "[ui]") {
    // A drag across the whole plot stores Fit = 90 - 720 x (two cycles span it), wrapping through 0 twice on the
    // way: the handle is always the crest under the pointer.
    float at = pf::ui::fitCrestUnit(90.0f, 0.0f);
    for (int k = 0; k <= 1000; ++k) {
        const float x = static_cast<float>(k) / 1000.0f;
        const float deg = std::fmod(std::fmod(90.0f - 720.0f * x, 360.0f) + 360.0f, 360.0f);
        at = pf::ui::fitCrestUnit(deg, at);
        CAPTURE(x, deg, at);
        CHECK(std::abs(at - x) < 1.0e-3f);
        // A crest of the sub as drawn, sin(phase + Fit).
        constexpr double kPi = std::numbers::pi;
        CHECK(std::sin(4.0 * kPi * static_cast<double>(at) + static_cast<double>(deg) * kPi / 180.0) > 0.99999);
    }
}

TEST_CASE("The output meter redraws only when what it shows changes", "[ui]") {
    pf::ui::FakeModel model;
    pf::ui::Context context(model);
    float peak = 0.0f;
    hba::kit::TopBarConfig config;
    config.meter = [&peak] { return hba::kit::TopBarConfig::Meter{peak, peak, 0.0f}; };
    hba::kit::TopBar bar(context, config);
    bar.setBounds(0.0f, 0.0f, 1280.0f, 56.0f);
    visage::FrameEventHandler handler;
    bool asked = false;
    handler.request_redraw = [&](visage::Frame* frame) { asked = asked || frame == &bar; };
    const auto redraws = [&] {
        asked = false;
        bar.setEventHandler(&handler); // forgets the redraw already asked for, as drawing it would
        bar.tick();
        return asked;
    };
    for (int i = 0; i < 10; ++i)
        redraws();

    // Silence: the peak falls 0.6 dB a frame and reads "-inf" below -90 dB, 150 frames on, with no bar left. It goes on
    // falling to -100 unseen.
    peak = -100.0f;
    int last = -1;
    for (int frame = 0; frame < 300; ++frame)
        if (redraws())
            last = frame;
    CHECK(last >= 148);
    CHECK(last <= 151);

    // A level steadier than the read-out's tenth of a dB and the bar's pixel.
    int moved = 0;
    for (int frame = 0; frame < 60; ++frame) {
        peak = frame % 2 == 0 ? -20.01f : -20.02f;
        moved += redraws() && frame > 0 ? 1 : 0;
    }
    CHECK(moved == 0);
}
