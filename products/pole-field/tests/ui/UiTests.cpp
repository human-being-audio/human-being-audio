// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor's model (the kit's reading of Pole Field): where a handle's ring sits at rest, what a drag stores through
// the routes, how far a route reaches on each control, and that the pictures draw what the engine plays.
#include "fake_model.h"
#include "pf/ui/editor.h"
#include "pictures.h"
#include "theme.h"

#include <hba/kit/context.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/shell.h>
#include <hba/kit/text.h>
#include <hba/kit/top_bar.h>
#include <hba/ui/accessible_controls.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <numbers>
#include <string>
#include <tuple>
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

TEST_CASE("The pictures draw again once the engine plays at another rate, not only when a control moves", "[ui]") {
    pf::ui::FakeModel model;
    model.set(pf::ParamId::quality, 0.0f);
    model.refreshVisuals();
    model.refreshVisuals();
    const int before = model.oversampling();
    model.set(pf::ParamId::quality, 1.0f);
    // The control has moved, and the engine still reports the rate it last played at.
    REQUIRE(model.oversampling() == before);
    const float moved = model.wiredKey();
    model.refreshVisuals();
    model.refreshVisuals();
    REQUIRE(model.oversampling() != before);
    CHECK(model.wiredKey() != moved);
}

TEST_CASE("Text shrinks with the editor down to 7.5 px, and no further", "[ui]") {
    pf::ui::FakeModel model;
    hba::kit::Context context(model);
    context.scale = 0.8f; // a 1366 x 768 screen opens the editor at 80 %
    CHECK(context.textPx(8.0f) == Catch::Approx(7.5f));
    CHECK(context.textPx(9.0f) == Catch::Approx(7.5f));
    CHECK(context.textPx(12.0f) == Catch::Approx(9.6f));
    CHECK(context.textPx(6.0f) == Catch::Approx(6.0f)); // designed smaller: as designed
    context.scale = 1.0f;
    CHECK(context.textPx(8.0f) == Catch::Approx(8.0f));
    context.scale = 2.0f;
    CHECK(context.textPx(8.0f) == Catch::Approx(16.0f));
}

TEST_CASE("Curves that end together share one label naming them all", "[ui]") {
    // Heights of five curves' ends, top first once sorted: 50 and 60 meet, 75 is alone, both 100s meet.
    const auto labels = hba::kit::endLabels({100.0f, 50.0f, 100.0f, 60.0f, 75.0f}, 14.0f);
    REQUIRE(labels.size() == 3);
    CHECK(labels[0].y == 50.0f);
    CHECK(labels[0].curves == std::vector<std::size_t>{1, 3});
    CHECK(labels[1].curves == std::vector<std::size_t>{4});
    CHECK(labels[2].y == 100.0f);
    CHECK(labels[2].curves == std::vector<std::size_t>{0, 2});
    // No two labels closer than the gap, so none is pushed off its curve.
    for (std::size_t i = 1; i < labels.size(); ++i)
        CHECK(labels[i].y - labels[i - 1].y >= 14.0f);

    pf::ui::FakeModel model;
    hba::kit::Context context(model);
    const std::vector<std::string> names{"Morph X", "Morph Y", "Drive"};
    const float two = hba::kit::textWidth(context, "Morph X, Morph Y +1", 9.5f);
    REQUIRE(hba::kit::textWidth(context, "Morph X, Morph Y, Drive", 9.5f) > two);
    CHECK(hba::kit::sharedName(context, names, 400.0f, 9.5f) == "Morph X, Morph Y, Drive");
    CHECK(hba::kit::sharedName(context, names, two, 9.5f) == "Morph X, Morph Y +1");
    CHECK(hba::kit::sharedName(context, names, 10.0f, 9.5f) == "Morph X +2");
}

namespace {
int level(const visage::Screenshot& shot, int x, int y) {
    const auto* p =
        shot.data() +
        (static_cast<std::size_t>(y) * static_cast<std::size_t>(shot.width()) + static_cast<std::size_t>(x)) * 4;
    return std::max({p[0], p[1], p[2]});
}
} // namespace

TEST_CASE("A value's reach bars stay clear of its digits, at full size and at 80 %", "[ui]") {
    // Morph X's value beside the Morph page's picture: x 924..1060, y 484..530 in design pixels, its rail 42 down.
    constexpr float kTapeX = 924.0f, kTapeY = 484.0f, kTapeW = 136.0f, kRailY = 42.0f;
    for (const float size : {1.0f, 0.8f}) {
        pf::ui::FakeModel model;
        for (int slot = 0; slot < static_cast<int>(std::tuple_size_v<pf::ModRoutes>); ++slot)
            model.setModRoute(slot, {});
        // "10 %", with three rows of reach running right from it, under the digits.
        model.set(pf::ParamId::morphX, 0.1f);
        for (int k = 0; k < 3; ++k)
            model.setModRoute(k, pf::makeRoute(pf::macroSource(k), pf::ParamId::morphX, 0.5f));
        model.refreshVisuals();
        pf::ui::Editor editor(model);
        auto& shell = editor.shell();
        shell.showAt(size);
        editor.setFocus(0);
        shell.advance(45);
        const visage::Screenshot routed = shell.screenshot();
        for (int k = 0; k < 3; ++k)
            model.setModRoute(k, {});
        model.refreshVisuals();
        shell.advance(45);
        const visage::Screenshot bare = shell.screenshot();

        const float f = static_cast<float>(bare.width()) / static_cast<float>(pf::ui::kDefaultWidth);
        const auto at = [f](float design) { return static_cast<int>(std::lround(design * f)); };
        const int x0 = at(kTapeX), x1 = at(kTapeX + kTapeW), band0 = at(kTapeY + 11.0f);
        // The digits and unit: what the bare value draws between its label and its rail's marks.
        int top = INT_MAX, bottom = -1, left = INT_MAX, right = -1;
        for (int y = band0; y < at(kTapeY + kRailY - 4.0f); ++y)
            for (int x = x0; x < x1; ++x)
                if (level(bare, x, y) > 90) {
                    top = std::min(top, y), bottom = std::max(bottom, y);
                    left = std::min(left, x), right = std::max(right, x);
                }
        REQUIRE(bottom > top);
        // The reach: what the routes add above the rail.
        int bars = 0, touching = 0;
        for (int y = band0; y < at(kTapeY + kRailY); ++y)
            for (int x = x0; x < x1; ++x)
                if (std::abs(level(routed, x, y) - level(bare, x, y)) > 40) {
                    ++bars;
                    touching += x >= left && x <= right && y >= top && y <= bottom ? 1 : 0;
                }
        INFO("at " << size * 100.0f << " %");
        CHECK(bars > 0);
        CHECK(touching == 0);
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
    editor.setFocus(pf::ui::kImprintPage);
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
