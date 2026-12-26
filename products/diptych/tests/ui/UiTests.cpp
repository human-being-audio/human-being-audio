// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor's model (the kit's reading of Diptych): where a handle's ring sits at rest, what a drag stores through
// the routes, how far a route reaches on each control, what a route's `via` does to it, and that the pictures draw
// what the engine plays.
#include <hba/kit/controls.h>
#include "fake_model.h"
#include "gallery.h"
#include "pictures.h"
#include <hba/kit/mod.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>
#include <sstream>
#include <hba/kit/script.h>

namespace {
constexpr int kFreeSlot = 20; // past the default routes
}

TEST_CASE("A script cannot pass by skipping a step or half a drag", "[script-contract]") {
    dp::ui::FakeModel model;
    hba::kit::Context context(model);
    hba::kit::Shell shell(context, 1280, 820);
    hba::kit::ScriptHooks hooks;
    int writes = 0;
    hooks.setParam = [&](int, float) { ++writes; };
    hooks.openGestures = [] { return 0; };
    auto run = [&](const std::string& line) {
        std::istringstream input("# rehearsal\n" + line + "\n");
        return hba::kit::runScript(input, shell, model, hooks);
    };
    for (const auto* line : {"drag 320 220 540 180",
                             "click 645 73",
                             "assert openGestures == 0",
                             "drag 320",
                             "drag 320 220",
                             "param macro1 0.5 extra",
                             "param macro1 bad",
                             "param missing 1",
                             "print missing",
                             "expect macro1",
                             "expect macro1 0 bad",
                             "shift 2",
                             "note maybe",
                             "focus 2 bad",
                             "key Unknown",
                             "dismiss extra",
                             "wait 0 trailing",
                             "finger 2 drag 320 220",
                             "finger 0 down 320 220",
                             "finger 2 press 320 220",
                             "finger 2 down 320"}) {
        CAPTURE(line);
        CHECK(run(line) != 0);
    }
    CHECK(writes == 0);
    CHECK(run("param macro1 0.5") == 0);
    CHECK(writes == 1);
    CHECK(run("expect gestures 0") == 0);
    int open = 0;
    hooks.openGestures = [&] { return open; };
    hooks.note = [&](bool on) { open = on ? 1 : 0; };
    CHECK(run("note on\nexpect gestures 0\nnote off") != 0);
    CHECK(run("note on\nexpect gestures 1\nnote off") == 0);
    CHECK(run("note on") == 2);
}

TEST_CASE("Keyboard focus activates a switch with Return and leaves Space for the host", "[ui][menu]") {
    dp::ui::FakeModel model;
    hba::kit::Context context(model);
    hba::kit::Toggle toggle(context, dp::ParamId::f1On, "On");
    using Key = visage::KeyCode;
    toggle.focusChanged(true, false);
    CHECK_FALSE(toggle.keyPress({Key::Space, 0, true}));
    REQUIRE(toggle.keyPress({Key::Return, 0, true}));
    CHECK(model.get(dp::ParamId::f1On) == 0.0f);
    toggle.focusChanged(true, true);
    CHECK_FALSE(toggle.keyPress({Key::Space, 0, true}));
    CHECK_FALSE(toggle.keyPress({Key::Return, 0, true}));
    CHECK(model.get(dp::ParamId::f1On) == 0.0f);
    CHECK(model.openGestures() == 0);
}

TEST_CASE("A handle offers the two host parameters separately, with typed edits and macro assignment", "[ui][menu]") {
    dp::ui::FakeModel model;
    constexpr auto cutoff = dp::ParamId::f1Cutoff, res = dp::ParamId::f1Res;
    constexpr int x = static_cast<int>(cutoff), y = static_cast<int>(res);
    model.set(cutoff, 1200.0f);
    model.set(res, 0.2f);
    model.setMacroName(7, "Edge");
    hba::kit::Context context(model);
    context.keepMenus = true;
    visage::Frame pad;
    hba::kit::Shell shell(context, 600.0f, 500.0f);
    shell.place(&pad, {40.0f, 20.0f, 300.0f, 240.0f});
    shell.finish();
    shell.openOffscreen(600, 500);
    const auto open = [&] { hba::kit::showAxesMenu(context, pad, x, y, {120.0f, 100.0f}); };
    open();
    REQUIRE_FALSE(shell.offers("Host menu").has_value());
    REQUIRE(shell.choose("Edit value"));
    REQUIRE(shell.typeText("880 Hz"));
    CHECK(model.get(cutoff) == Catch::Approx(880.0f));
    CHECK(model.get(res) == 0.2f);
    CHECK(model.openGestures() == 0);

    int calls = 0;
    model.hostParameterMenu = [&](std::string_view key) -> hba::kit::Model::HostMenu {
        if (key == "f1Res")
            return [&] { ++calls; };
        return {};
    };
    open();
    REQUIRE(shell.choose("Host menu"));
    CHECK(calls == 1);
    open();
    REQUIRE(context.shownMenu->options().size() == 2);
    const auto& vertical = context.shownMenu->options()[1];
    REQUIRE(vertical.name().toUtf8().starts_with("Y"));
    const auto find = [](const visage::PopupMenu& menu, const std::string& name) -> const visage::PopupMenu& {
        const auto& options = menu.options();
        const auto item = std::find_if(options.begin(), options.end(),
                                       [&](const auto& option) { return option.name().toUtf8() == name; });
        REQUIRE(item != options.end());
        return *item;
    };
    const auto& macro = find(find(vertical, "Assign to Macro"), "Macro 8 · Edge");
    REQUIRE(macro.enabled());
    context.shownMenu->onSelection().callback(macro.id());
    shell.dismiss();
    CHECK(context.selectedSource == model.macroSource(7));
    const auto routes = model.routesTo(y);
    CHECK(std::any_of(routes.begin(), routes.end(),
                      [&](const auto& route) { return route.source == model.macroSource(7); }));
    CHECK(model.openGestures() == 0);
    open();
    const auto& assigned = find(find(context.shownMenu->options()[1], "Assign to Macro"), "Macro 8 · Edge");
    CHECK_FALSE(assigned.enabled());
    CHECK(assigned.selected());
    shell.dismiss();
    shell.release();
}

TEST_CASE("At rest the routes play the macros where they are set, and a handle stores through them", "[ui]") {
    dp::ui::FakeModel model;
    model.set(dp::ParamId::f1Cutoff, 1200.0f);
    model.set(dp::ParamId::macro1, 0.5f);
    model.refreshVisuals();
    // Default routes: Macro 1 +37.5% on Filter 1's cutoff, three of its eight octaves: an octave and a half at 50%.
    CHECK(model.restParams()[dp::ParamId::f1Cutoff] == Catch::Approx(1200.0 * std::pow(2.0, 1.5)).epsilon(1e-4));
    const float stored = model.throughRoutes(dp::ParamId::f1Cutoff, 2400.0);
    model.set(dp::ParamId::f1Cutoff, stored);
    model.refreshVisuals();
    CHECK(stored == Catch::Approx(2400.0 / std::pow(2.0, 1.5)).epsilon(1e-4));
    CHECK(model.restParams()[dp::ParamId::f1Cutoff] == Catch::Approx(2400.0).epsilon(1e-4));
}

TEST_CASE("A route reaches as far on its control as the engine moves it", "[ui]") {
    dp::ui::FakeModel model;
    // A cutoff: eight octaves at 100%, so an eighth is one octave.
    CHECK(model.moved(static_cast<int>(dp::ParamId::f1Cutoff), 1000.0f, 0.125f).value() == Catch::Approx(2000.0f));
    CHECK(model.moved(static_cast<int>(dp::ParamId::f2Cutoff), 1000.0f, -0.125f).value() == Catch::Approx(500.0f));
    // Resonance: half its travel.
    CHECK(model.reach(static_cast<int>(dp::ParamId::f1Res)) == Catch::Approx(0.5f));
    CHECK(model.moved(static_cast<int>(dp::ParamId::f1Res), 0.3f, 1.0f).value() == Catch::Approx(0.8f));
    // A choice is not a destination.
    CHECK(model.reach(static_cast<int>(dp::ParamId::f1Model)) == 0.0f);
    CHECK(model.reach(static_cast<int>(dp::ParamId::routing)) == 0.0f);
}

TEST_CASE("A route scaled by another source plays as far as that source is up", "[ui]") {
    dp::ui::FakeModel model;
    REQUIRE(model.routesVia());
    model.set(dp::ParamId::f2Cutoff, 150.0f);
    model.set(dp::ParamId::macro4, 0.0f); // the default route from Macro 4 to this cutoff, out of the way
    // Macro 2 moves Filter 2's cutoff +25% (two octaves), scaled by Macro 3.
    model.setModRoute(kFreeSlot,
                      dp::makeRoute(dp::ModSource::macro2, dp::ParamId::f2Cutoff, 0.25f, {}, dp::ModSource::macro3));
    model.set(dp::ParamId::macro2, 1.0f);
    model.set(dp::ParamId::macro3, 0.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[dp::ParamId::f2Cutoff] == Catch::Approx(150.0).epsilon(1e-4));
    model.set(dp::ParamId::macro3, 0.5f);
    model.refreshVisuals();
    CHECK(model.restParams()[dp::ParamId::f2Cutoff] == Catch::Approx(300.0).epsilon(1e-4));
    model.set(dp::ParamId::macro3, 1.0f);
    model.refreshVisuals();
    CHECK(model.restParams()[dp::ParamId::f2Cutoff] == Catch::Approx(600.0).epsilon(1e-4));
    // The kit's route carries it both ways.
    const hba::kit::Route route = model.route(kFreeSlot);
    CHECK(route.via == static_cast<int>(dp::ModSource::macro3));
    hba::kit::Route cleared = route;
    cleared.via = hba::kit::kNoSource;
    model.setRoute(kFreeSlot, cleared);
    CHECK(model.modRoute(kFreeSlot).via == dp::ModSource::off);
}

TEST_CASE("The pictures are the circuit's formula at what the engine plays", "[ui]") {
    dp::ui::FakeModel model;
    model.set(dp::ParamId::routing, static_cast<float>(dp::Routing::parallel));
    model.play(true);
    for (int i = 0; i < 40; ++i)
        model.refreshVisuals();
    REQUIRE(model.sounding());
    const auto played = model.playedParams();
    auto pictures = std::make_unique<dp::ui::Pictures>();
    dp::CircuitResponse through;
    dp::ui::fillPictures(*pictures, played, model.filterRate(), through);
    const dp::CircuitResponse direct(dp::Circuit::of(played), model.filterRate());
    REQUIRE(pictures->drawable[0]);
    for (int i = 0; i < dp::ui::kCurvePoints; i += 17) {
        const double hz = static_cast<double>(dp::ui::gridHz(i));
        const auto at = static_cast<std::size_t>(i);
        CHECK(pictures->total[0][at] == Catch::Approx(20.0 * std::log10(std::abs(direct.total(0, hz)))).margin(1e-3));
        CHECK(pictures->filter[1][0][at] ==
              Catch::Approx(20.0 * std::log10(std::abs(direct.filter(1, 0, hz)))).margin(1e-3));
    }
    // A handle sits on its own filter's curve at its cutoff.
    const double cutoff = static_cast<double>(played[dp::ParamId::f1Cutoff]);
    CHECK(pictures->handleHz[0] == Catch::Approx(cutoff));
    CHECK(pictures->handleDb[0] ==
          Catch::Approx(20.0 * std::log10(std::abs(direct.filter(0, 0, cutoff)))).margin(1e-3));
    model.play(false);
    for (int i = 0; i < 30; ++i) // 300 ms of silence and the pictures rest
        model.refreshVisuals();
    CHECK_FALSE(model.sounding());
}

TEST_CASE("Playing a saved shape sets its length and feel only on an independent lane", "[ui]") {
    dp::ui::FakeModel model;
    const auto rate = dp::modParam(1, dp::ModField::rate);
    const auto feel = dp::modParam(1, dp::ModField::feel);
    const auto follow = dp::modParam(1, dp::ModField::follow);
    model.set(follow, 0.0f);
    REQUIRE(model.setCurveQuarters(1, 1.5));
    CHECK(dp::kModRateQuarters[static_cast<std::size_t>(model.get(rate))] == 1.0);
    CHECK(model.get(feel) == 1.0f);
    CHECK_FALSE(model.setCurveQuarters(1, 1.49));
    model.set(follow, 1.0f);
    CHECK_FALSE(model.setCurveQuarters(1, 2.0));
    CHECK(dp::kModRateQuarters[static_cast<std::size_t>(model.get(rate))] == 1.0);
    CHECK(model.get(feel) == 1.0f);
    CHECK(model.openGestures() == 0);
}

TEST_CASE("A cancelled Tape stops on the last deliberate value", "[tape-cancel]") {
    enum class End { release, cancel, hide };
    constexpr auto id = dp::ParamId::f1Cutoff;
    using Tape = hba::kit::Tape;
    for (const auto ending : {End::release, End::cancel, End::hide}) {
        CAPTURE(static_cast<int>(ending));
        dp::ui::FakeModel model;
        hba::kit::Context context(model);
        model.set(id, 1200.0f);
        Tape tape(context, id);
        tape.setBounds(0, 0, 440, 60);
        tape.tick();
        visage::MouseEvent e;
        e.button_id = visage::kMouseButtonLeft;
        e.position = {220, 20};
        tape.mouseDown(e);
        e.position.x = 192;
        tape.mouseDrag(e);
        tape.tick();
        const auto held = model.get(id);
        REQUIRE(held > 1200.0f);
        e.button_id = visage::kMouseButtonRight;
        tape.mouseUp(e);
        CHECK(model.openGestures() == 1);
        if (ending == End::hide) {
            tape.setDrawing(false);
            tape.tick();
            tape.setDrawing(true);
        } else {
            e.is_cancelled = ending == End::cancel;
            e.button_id = e.is_cancelled ? visage::kMouseButtonNone : visage::kMouseButtonLeft;
            tape.mouseUp(e);
        }
        CHECK(model.openGestures() == (ending == End::release ? 1 : 0));
        for (int n = 0; n < 6; ++n)
            tape.tick();
        if (ending == End::release)
            CHECK(model.get(id) > held);
        else
            CHECK(model.get(id) == held);
        for (int n = 0; n < 120; ++n)
            tape.tick();
        CHECK(model.openGestures() == 0);
    }
}

TEST_CASE("Only a completed Tape click opens a readout", "[tape-cancel]") {
    for (bool menu : {false, true}) {
        for (bool cancel : {false, true}) {
            CAPTURE(menu, cancel);
            dp::ui::FakeModel model;
            hba::kit::Context context(model);
            bool editing = false;
            context.editText = [&](auto&&...) { editing = true; };
            context.keepMenus = true;
            hba::kit::Tape tape(context, menu ? dp::ParamId::f1Model : dp::ParamId::f1Cutoff);
            tape.setCompact(true);
            tape.setBounds(0, 0, 150, 60);
            tape.tick();
            visage::MouseEvent e;
            e.position = {24, 20};
            e.button_id = visage::kMouseButtonLeft;
            tape.mouseDown(e);
            e.is_cancelled = cancel;
            tape.mouseUp(e);
            CHECK(editing == (!menu && !cancel));
            CHECK(context.shownMenu.has_value() == (menu && !cancel));
            CHECK(model.openGestures() == 0);
        }
    }
}

TEST_CASE("Cancelling Tape depth leaves an existing quiet route alone", "[tape-cancel]") {
    enum class End { release, cancel, hide };
    for (bool existing : {false, true}) {
        for (const auto ending : {End::release, End::cancel, End::hide}) {
            CAPTURE(existing, static_cast<int>(ending));
            dp::ui::FakeModel model;
            hba::kit::Context context(model);
            constexpr auto id = dp::ParamId::f1Cutoff;
            const int dest = static_cast<int>(id);
            context.selectedSource = model.macroSource(0);
            const int slot = model.findRoute(context.selectedSource, dest);
            REQUIRE(slot >= 0);
            auto route = model.route(slot);
            route.amount = 0.002f;
            model.setRoute(slot, existing ? route : hba::kit::Route{});
            hba::kit::Tape tape(context, id);
            tape.setBounds(0, 0, 440, 60);
            visage::MouseEvent e;
            e.modifiers = visage::kModifierAlt;
            e.button_id = visage::kMouseButtonLeft;
            tape.mouseDown(e);
            REQUIRE(model.findRoute(context.selectedSource, dest) >= 0);
            REQUIRE(model.openGestures() == 1);
            if (ending == End::hide) {
                tape.setDrawing(false);
                tape.tick();
            } else {
                e.is_cancelled = ending == End::cancel;
                tape.mouseUp(e);
            }
            CHECK(model.openGestures() == 0);
            if (existing && ending != End::release)
                CHECK(model.route(slot) == route);
            else
                CHECK(model.findRoute(context.selectedSource, dest) == -1);
        }
    }
}

TEST_CASE("Every gallery choice selects the named filter and refreshes the response without touching the other slot",
          "[ui]") {
    using namespace dp;
    ui::FakeModel model;
    ui::Context ctx(model);
    ui::Pictured cached(ctx);
    for (int f : {0, 1}) {
        const auto other = ui::selected(ctx, 1 - f);
        for (std::size_t n = 0; n < ui::kVoices.size(); ++n) {
            const FilterChoice choice{static_cast<int>(n)};
            ui::selectVoice(ctx, f, choice);
            model.refreshVisuals();
            CAPTURE(f, n);
            CHECK(ui::selected(ctx, 1 - f) == other);
            CHECK(ui::selected(ctx, f) == choice);
            CHECK(model.openGestures() == 0);
            const auto& v = ui::voice(choice);
            CHECK_FALSE(v.title.empty());
            if (const int id = choice.instrument()) {
                CHECK(v.title == choices::instrument[static_cast<std::size_t>(id)]);
                CHECK(v.source == (id >= kFirstKymogram ? ui::Source::kymogram : ui::Source::nitride));
            }
            const CircuitResponse expected(Circuit::of(model.restParams()), model.filterRate());
            const auto& picture = cached.rest();
            REQUIRE(picture.hasResponse[static_cast<std::size_t>(f)] == expected.hasResponse(f));
            if (!expected.hasResponse(f))
                continue;
            for (float x : {0.1f, 0.4f, 0.6f, 0.8f}) {
                const auto i = picture.nearest(x);
                const double magnitude = std::abs(expected.filter(f, 0, picture.hz(i)));
                CHECK(picture.filter[static_cast<std::size_t>(f)][0][i] ==
                      Catch::Approx(20.0 * std::log10(std::max(1.0e-9, magnitude))).margin(0.001));
            }
        }
    }
}

TEST_CASE("Kymogram's narrow peaks survive the response grid in both the filter and the circuit", "[ui]") {
    using namespace dp;
    struct Peak {
        int instrument;
        float morph;
        double hz;
    };
    for (const Peak peak : {Peak{14, 1.0f, 800.0}, Peak{17, 0.35f, 691.5}}) {
        auto params = Params::defaults();
        params[ParamId::f1Instrument] = static_cast<float>(peak.instrument);
        params[ParamId::f1Cutoff] = std::sqrt(kCutoffMinHz * kCutoffMaxHz);
        params[ParamId::f1Res] = 1.0f;
        params[ParamId::f1Shape] = peak.morph;
        params[ParamId::f2On] = 0.0f;
        CircuitResponse response;
        ui::Pictures picture;
        ui::fillPictures(picture, params, 192000.0, response);
        const double db = 20.0 * std::log10(std::abs(response.filter(0, 0, peak.hz)));
        CAPTURE(peak.instrument, peak.hz);
        for (const auto* curve : {&picture.filter[0][0], &picture.total[0]})
            CHECK(*std::max_element(curve->begin(), curve->end()) == Catch::Approx(db).margin(0.8));
    }
}

TEST_CASE("A shape menu edits only the record it showed and stars it as requested", "[ui][shape-actions]") {
    using namespace hba::kit;
    const Shape original{"Twin", factoryShapes().back().curve, 4.0};
    enum class Change { unrelated, replaced, removed, duplicate, starred };
    for (const auto change :
         {Change::unrelated, Change::replaced, Change::removed, Change::duplicate, Change::starred}) {
        for (const std::string action : {"Delete", "Rename", "Replace with this curve", "Add to favourites"}) {
            CAPTURE(action, static_cast<int>(change));
            dp::ui::FakeModel model;
            REQUIRE(model.setShapeLibrary({{original}, {}}));
            model.set(dp::ParamId::mod1Rate, 4.0f); // two bars: not the length the shape was saved with
            Context ctx(model);
            ctx.keepMenus = true;
            Page page(ctx, {}, [] { return std::string{}; });
            auto* browser = addMotion(page, 0).browser;
            page.setBounds(0, 0, 1280, 281);
            browser->setVisible(true);
            browser->tick();
            const auto user = static_cast<int>(factoryBanks().size()) + 1;
            visage::MouseEvent press;
            press.button_id = visage::kMouseButtonLeft;
            press.position = {kLeftX + 10.0f + 142.0f * static_cast<float>(user / 6),
                              110.0f + 26.0f * static_cast<float>(user % 6)};
            browser->onMouseDown().callback(press);
            press.button_id = visage::kMouseButtonRight;
            press.position = {kCentreX + 12.0f, 55.0f};
            browser->onMouseDown().callback(press);
            REQUIRE(ctx.shownMenu);
            auto& menu = *ctx.shownMenu;
            int option = -1;
            for (const auto& item : menu.options())
                if (item.name().toUtf8() == action)
                    option = item.id();
            REQUIRE(option > 0);
            std::function<void(const std::string&)> commit;
            ctx.editText = [&](visage::Frame&, float, float, float, float, const std::string&, float,
                               std::function<void(const std::string&)> done, bool) { commit = std::move(done); };
            if (action == "Rename") {
                menu.onSelection().callback(option);
                REQUIRE(commit);
            }
            ShapeLibrary other{{original}, {}};
            other.shapes.push_back({"New", original.curve, 16.0});
            if (change == Change::removed || change == Change::replaced)
                other.shapes.erase(other.shapes.begin());
            if (change == Change::replaced || change == Change::duplicate)
                other.shapes.back().name = "Twin";
            if (change == Change::starred)
                other.favourites.emplace_back("Yours/Twin");
            REQUIRE(model.setShapeLibrary(other));
            if (commit)
                commit("Changed");
            else
                menu.onSelection().callback(option);

            if (change == Change::unrelated || change == Change::starred) {
                if (action == "Delete") {
                    other.shapes.erase(other.shapes.begin());
                    other.favourites.clear();
                } else if (action == "Rename") {
                    other.shapes.front().name = "Changed";
                    if (!other.favourites.empty())
                        other.favourites.front() = "Yours/Changed";
                } else if (action == "Replace with this curve") {
                    other.shapes.front().curve = model.curvePlayed(0) ? model.curve(0) : model.stockCurve(0);
                    other.shapes.front().quarters = 8.0;
                } else {
                    other.favourites = {"Yours/Twin"};
                }
            }
            CHECK(model.shapeLibrary() == other);
        }
    }
}
