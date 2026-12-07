// SPDX-License-Identifier: AGPL-3.0-or-later
// The editor's model (the kit's reading of Pole Field): where a handle's ring sits at rest, what a drag stores through
// the routes, how far a route reaches on each control, and that the pictures draw what the engine plays.
#include "fake_model.h"
#include "pf/ui/editor.h"
#include "pictures.h"
#include "theme.h"

#include <hba/kit/graph.h>
#include <hba/kit/shell.h>
#include <hba/kit/text.h>
#include <hba/kit/top_bar.h>
#include <hba/ui/accessible_controls.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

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

TEST_CASE("Captions keep a unit's own case in the small capitals around it", "[ui]") {
    using hba::kit::capsText;
    CHECK(capsText("Latency 64 samples (0.68 ms at 48.0 kHz)") == "LATENCY 64 SAMPLES (0.68 ms AT 48.0 kHz)");
    CHECK(capsText("Levels \xc2\xb7 sample peak, dBFS") == "LEVELS \xc2\xb7 SAMPLE PEAK, dBFS");
    CHECK(capsText("Gain reduction 3.0 dB") == "GAIN REDUCTION 3.0 dB");
    CHECK(capsText("2 s, 20 Hz, +12 st, 250ms") == "2 s, 20 Hz, +12 st, 250ms");
    // Only a word that is a unit as written: inside a word, after an apostrophe or in other letters, a letter like any.
    CHECK(capsText("ms Mass DB KHZ dbfs sub's") == "ms MASS DB KHZ DBFS SUB'S");
}

TEST_CASE("A name too long for its place keeps its start and its end, an ellipsis between", "[ui]") {
    pf::ui::FakeModel model;
    pf::ui::Context ctx(model);
    using hba::kit::Weight;
    const std::string name = "Imprint Glass Harp A";
    const float full = hba::kit::textWidth(ctx, name, 9.8f, Weight::medium);
    CHECK(hba::kit::fitText(ctx, name, full + 1.0f, 9.8f, Weight::medium) == name);
    const std::string fitted = hba::kit::fitText(ctx, name, full * 0.7f, 9.8f, Weight::medium);
    CHECK(hba::kit::textWidth(ctx, fitted, 9.8f, Weight::medium) <= full * 0.7f);
    CHECK(fitted.starts_with("Imprint"));
    CHECK(fitted.ends_with(" A")); // the corner's letter, which tells the four apart
    CHECK(fitted.find("\xe2\x80\xa6") != std::string::npos);
}

TEST_CASE("What a picture says under the pointer never covers a handle", "[ui]") {
    pf::ui::FakeModel model;
    pf::ui::Context ctx(model);
    const std::string said = "1.82 kHz  +0.7 dB";
    // Nothing near: above the pointer and to its right, as it always was.
    const auto free = hba::kit::descriptionBounds(ctx, said, 100.0f, 120.0f, 400.0f, 200.0f, {});
    CHECK(free.x() > 100.0f);
    CHECK(free.bottom() < 120.0f);
    // A handle just above and right of the pointer: the box goes where it covers none of it.
    const visage::Point handle{110.0f, 105.0f};
    const auto clear = hba::kit::descriptionBounds(ctx, said, 100.0f, 120.0f, 400.0f, 200.0f, {handle});
    const float reach = ctx.px(10.0f);
    const float nx = std::clamp(handle.x, clear.x(), clear.right()),
                ny = std::clamp(handle.y, clear.y(), clear.bottom());
    CHECK(std::hypot(handle.x - nx, handle.y - ny) >= reach);
    CHECK(clear.x() >= 0.0f);
    CHECK(clear.right() <= 400.0f);
    CHECK(clear.y() >= 0.0f);
    CHECK(clear.bottom() <= 200.0f);
}

TEST_CASE("The keyboard and a screen reader reach the Filter page's Magnitude and Phase", "[ui][host]") {
    pf::ui::FakeModel model;
    pf::ui::Editor editor(model);
    auto& shell = editor.shell();
    shell.openOffscreen(pf::ui::kDefaultWidth, pf::ui::kDefaultHeight);
    editor.setFocus(1);
    shell.advance(10);
    // What hba::host::AccessibleControls sees: every shown frame that is an action, by name.
    const auto find = [&shell](const std::string& name) -> visage::Frame* {
        visage::Frame* found = nullptr;
        std::function<void(visage::Frame&)> visit = [&](visage::Frame& parent) {
            for (auto* frame : parent.children()) {
                if (!frame->isVisible())
                    continue;
                if (dynamic_cast<hba::ui::ActionControl*>(frame) && frame->name() == name)
                    found = frame;
                visit(*frame);
            }
        };
        visit(shell.rootFrame());
        return found;
    };
    REQUIRE(find("Magnitude, selected") != nullptr);
    auto* phase = find("Phase");
    REQUIRE(phase != nullptr);
    dynamic_cast<hba::ui::ActionControl*>(phase)->activate();
    shell.advance(2);
    CHECK(find("Phase, selected") != nullptr);
    CHECK(find("Magnitude") != nullptr);
    // Return picks, the arrows step along the row, and a key it has no use for goes to the host.
    CHECK(phase->keyPress(visage::KeyEvent(visage::KeyCode::Left, 0, true)));
    CHECK_FALSE(phase->keyPress(visage::KeyEvent(visage::KeyCode::A, 0, true)));
}

TEST_CASE("The Imprint page's cube button says whether the Imprint Cube plays, to the eye and a screen reader",
          "[ui][host]") {
    pf::ui::FakeModel model;
    pf::ui::Editor editor(model);
    auto& shell = editor.shell();
    shell.openOffscreen(pf::ui::kDefaultWidth, pf::ui::kDefaultHeight);
    model.set(pf::ParamId::cube, 0.0f);
    editor.setFocus(5);
    shell.advance(10);
    const auto find = [&shell](const std::string& name) -> hba::ui::ActionControl* {
        hba::ui::ActionControl* found = nullptr;
        std::function<void(visage::Frame&)> visit = [&](visage::Frame& parent) {
            for (auto* frame : parent.children()) {
                if (!frame->isVisible())
                    continue;
                if (auto* action = dynamic_cast<hba::ui::ActionControl*>(frame); action && frame->name() == name)
                    found = action;
                visit(*frame);
            }
        };
        visit(shell.rootFrame());
        return found;
    };
    auto* use = find("Use the Imprint Cube");
    REQUIRE(use != nullptr);
    use->activate();
    shell.advance(2);
    CHECK(model.get(pf::ParamId::cube) == static_cast<float>(pf::kNumCubes - 1));
    CHECK(find("Use the Imprint Cube") == nullptr);
    CHECK(find("Imprint Cube in use") != nullptr);
}
