// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor's model over the real processor: one user action is one undo step (and an action that changed
// nothing is none), the performance (the pad, the drone) stays out of the history, the chords and the matrix undo
// with the parameters, and every value reads back from its own text.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "PluginModel.h"
#include "PluginProcessor.h"
#include "world.h"

#include <cmath>
#include <memory>
#include <string>

using Catch::Approx;

namespace {
// On the heap, as a host makes one: the engine is large (Windows gives a test a 1 MB stack).
std::unique_ptr<tg::PluginProcessor> makeProcessor() { return std::make_unique<tg::PluginProcessor>(); }
} // namespace

TEST_CASE("A drag is one undo step, a click that changes nothing is none", "[ui][undo]") {
    auto proc = makeProcessor();
    tg::PluginModel model(*proc);
    const float before = model.get(tg::ParamId::filterHz);
    model.begin(tg::ParamId::filterHz);
    model.set(tg::ParamId::filterHz, 900.0f);
    model.set(tg::ParamId::filterHz, 1200.0f);
    model.end(tg::ParamId::filterHz);
    REQUIRE(model.canUndo());
    CHECK(model.get(tg::ParamId::filterHz) == Approx(1200.0f).epsilon(1.0e-4));
    model.undo();
    CHECK(model.get(tg::ParamId::filterHz) == Approx(before).epsilon(1.0e-4));
    CHECK_FALSE(model.canUndo());
    model.redo();
    CHECK(model.get(tg::ParamId::filterHz) == Approx(1200.0f).epsilon(1.0e-4));

    auto fresh = makeProcessor();
    tg::PluginModel still(*fresh);
    still.begin(tg::ParamId::drive);
    still.end(tg::ParamId::drive);
    CHECK_FALSE(still.canUndo());
}

TEST_CASE("Playing the pad and the drone leaves no undo step", "[ui][undo]") {
    auto proc = makeProcessor();
    tg::PluginModel model(*proc);
    model.beginPair(tg::ParamId::padX, tg::ParamId::padY);
    model.set(tg::ParamId::padX, 0.9f);
    model.set(tg::ParamId::padY, 0.1f);
    model.endPair(tg::ParamId::padX, tg::ParamId::padY);
    model.begin(tg::ParamId::padHold);
    model.set(tg::ParamId::padHold, 1.0f);
    model.end(tg::ParamId::padHold);
    CHECK_FALSE(model.canUndo());
    CHECK(model.get(tg::ParamId::padX) == Approx(0.9f).epsilon(1.0e-4));
}

TEST_CASE("A chord's note dragged is one undo step; a drag back to where it was is none", "[ui][undo][chords]") {
    auto proc = makeProcessor();
    tg::PluginModel model(*proc);
    const auto start = model.sceneMatrix();
    auto moved = start;
    moved.offsets[1][2] += 2.0f;
    moved.isCustom = true;
    model.beginSceneEdit();
    model.setSceneMatrix(moved);
    moved.offsets[1][2] += 1.0f;
    model.setSceneMatrix(moved);
    model.endSceneEdit();
    CHECK(model.sceneMatrix().offsets[1][2] == Approx(start.offsets[1][2] + 3.0f));
    model.undo();
    CHECK(model.sceneMatrix() == start);
    CHECK_FALSE(model.canUndo());

    model.beginSceneEdit();
    model.setSceneMatrix(moved);
    model.setSceneMatrix(start);
    model.endSceneEdit();
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Sliding to a scene sets the morph and lets Auto-Morph go in one step", "[ui][undo][chords]") {
    auto proc = makeProcessor();
    tg::PluginModel model(*proc);
    model.begin(tg::ParamId::mode);
    model.set(tg::ParamId::mode, static_cast<float>(tg::Mode::copedent));
    model.end(tg::ParamId::mode);
    model.begin(tg::ParamId::morphAuto);
    model.set(tg::ParamId::morphAuto, 1.0f);
    model.end(tg::ParamId::morphAuto);
    const float morph = model.get(tg::ParamId::morph);
    model.jumpToScene(2);
    CHECK(model.get(tg::ParamId::morph) == Approx(2.0f / 3.0f).epsilon(1.0e-4));
    CHECK(model.get(tg::ParamId::morphAuto) < 0.5f);
    model.undo();
    CHECK(model.get(tg::ParamId::morph) == Approx(morph).margin(1.0e-5));
    CHECK(model.get(tg::ParamId::morphAuto) > 0.5f);
}

TEST_CASE("A route made from the editor undoes with the parameters, and its map with it", "[ui][undo][matrix]") {
    auto proc = makeProcessor();
    tg::PluginModel model(*proc);
    const auto before = model.route(31);
    REQUIRE(before.source == hba::kit::kNoSource);
    model.beginMatrixEdit();
    hba::kit::Route r;
    r.source = static_cast<int>(tg::ModSource::mod3);
    r.dest = static_cast<int>(tg::ParamId::bellCenter);
    r.amount = -0.4f;
    r.map = tg::unipolarMap();
    model.setRoute(31, r);
    model.endMatrixEdit();
    CHECK(model.route(31) == r);
    CHECK(proc->routes()[31].source == tg::ModSource::mod3);
    model.undo();
    CHECK(model.route(31).source == hba::kit::kNoSource);
    model.redo();
    CHECK(model.route(31) == r);

    // A matrix edit that changed nothing leaves no step.
    model.undo();
    REQUIRE_FALSE(model.canUndo());
    model.beginMatrixEdit();
    model.endMatrixEdit();
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("A macro renamed is one step", "[ui][undo][macros]") {
    auto proc = makeProcessor();
    tg::PluginModel model(*proc);
    const auto old = model.macroName(3);
    model.setMacroName(3, "Tilt");
    CHECK(model.macroName(3) == "Tilt");
    CHECK(proc->macroNames()[3] == "Tilt");
    model.undo();
    CHECK(model.macroName(3) == old);
}

TEST_CASE("Every value the editor shows reads back from its own text", "[ui][text]") {
    auto proc = makeProcessor();
    tg::PluginModel model(*proc);
    for (int id = 0; id < model.paramCount(); ++id) {
        const auto& p = model.param(id);
        const std::vector<float> values = p.kind == hba::kit::Kind::continuous
                                              ? std::vector<float>{p.min, p.def, p.max, p.min + 0.37f * (p.max - p.min)}
                                              : std::vector<float>{p.min, p.max};
        for (float v : values) {
            const std::string text = model.format(id, v);
            const auto back = model.parse(id, text);
            INFO(p.key << " " << v << " as \"" << text << "\"");
            REQUIRE(back.has_value());
            // What is read back formats to the same text (the text is what was shown).
            CHECK(model.format(id, *back) == text);
        }
    }
    CHECK(model.format(static_cast<int>(tg::ParamId::quality), 1.0f) == "4\xc3\x97");
    CHECK(*model.parse(static_cast<int>(tg::ParamId::quality), "8\xc3\x97") == Approx(2.0f));
    CHECK(model.format(static_cast<int>(tg::ParamId::mode), 2.0f) == "M\xc3\xb6"
                                                                     "bius");
    CHECK(*model.parse(static_cast<int>(tg::ParamId::filterHz), "2.4k") == Approx(2400.0f));
}

TEST_CASE("At rest the editor plays the macros through their routes", "[ui][played]") {
    auto proc = makeProcessor();
    tg::PluginModel model(*proc);
    model.refreshVisuals();
    REQUIRE_FALSE(model.sounding());
    const float set = model.get(tg::ParamId::gravity);
    hba::kit::Route r;
    r.source = static_cast<int>(tg::ModSource::macro5);
    r.dest = static_cast<int>(tg::ParamId::gravity);
    r.amount = 0.9f;
    model.beginMatrixEdit();
    model.setRoute(31, r);
    model.endMatrixEdit();
    model.begin(tg::ParamId::macro5);
    model.set(tg::ParamId::macro5, 0.5f);
    model.end(tg::ParamId::macro5);
    CHECK(model.effective(tg::ParamId::gravity) > set + 0.1f);
    CHECK(model.get(tg::ParamId::gravity) == Approx(set));
}

TEST_CASE("What plays at rest follows every step of a drag, not only each frame", "[ui][played]") {
    auto proc = makeProcessor();
    tg::PluginModel model(*proc);
    model.refreshVisuals();
    hba::kit::Route r;
    r.source = static_cast<int>(tg::ModSource::macro5);
    r.dest = static_cast<int>(tg::ParamId::filterHz);
    r.amount = 0.5f; // +1.5 octaves at full
    model.beginMatrixEdit();
    model.setRoute(31, r);
    model.endMatrixEdit();
    // Within one frame (no new telemetry): the routes over the values as they are now.
    model.begin(tg::ParamId::filterHz);
    model.set(tg::ParamId::filterHz, 1000.0f);
    model.end(tg::ParamId::filterHz);
    model.begin(tg::ParamId::macro5);
    model.set(tg::ParamId::macro5, 0.0f);
    model.end(tg::ParamId::macro5);
    const float off = model.restParams()[tg::ParamId::filterHz];
    model.begin(tg::ParamId::macro5);
    model.set(tg::ParamId::macro5, 0.5f);
    model.end(tg::ParamId::macro5);
    CHECK(model.restParams()[tg::ParamId::filterHz] == Approx(off * std::exp2(0.75f)).epsilon(1.0e-3));
    // Two steps of one drag inside one frame: the second reads the routes over the value the first stored.
    model.begin(tg::ParamId::filterHz);
    model.set(tg::ParamId::filterHz, 1000.0f);
    const float a = model.restParams()[tg::ParamId::filterHz];
    model.set(tg::ParamId::filterHz, 500.0f);
    const float b = model.restParams()[tg::ParamId::filterHz];
    model.end(tg::ParamId::filterHz);
    CHECK(b == Approx(a * 0.5f).epsilon(1.0e-3));
}

TEST_CASE("Picking the Mobius world brings its mode and voicings in one step; Abyss keeps the mode", "[ui][undo]") {
    auto proc = makeProcessor();
    tg::PluginModel model(*proc);
    tg::ui::Context ctx(model);
    model.begin(tg::ParamId::voicingPack);
    model.set(tg::ParamId::voicingPack, 0.0f);
    model.end(tg::ParamId::voicingPack);
    const float mode = model.get(tg::ParamId::mode);
    const float program = model.get(tg::ParamId::padProgram);
    tg::ui::pickWorld(ctx, static_cast<int>(tg::PadProgram::mobius));
    CHECK(model.get(tg::ParamId::padProgram) == Approx(static_cast<float>(tg::PadProgram::mobius)));
    CHECK(model.get(tg::ParamId::mode) == Approx(static_cast<float>(tg::Mode::mobius)));
    CHECK(model.get(tg::ParamId::voicingPack) == Approx(6.0f));
    tg::ui::pickWorld(ctx, static_cast<int>(tg::PadProgram::abyss));
    CHECK(model.get(tg::ParamId::mode) == Approx(static_cast<float>(tg::Mode::mobius)));
    model.undo(); // back to the Möbius world
    CHECK(model.get(tg::ParamId::padProgram) == Approx(static_cast<float>(tg::PadProgram::mobius)));
    model.undo(); // the world, the mode and the voicings together
    CHECK(model.get(tg::ParamId::padProgram) == Approx(program));
    CHECK(model.get(tg::ParamId::mode) == Approx(mode));
    CHECK(model.get(tg::ParamId::voicingPack) == Approx(0.0f));
}

TEST_CASE("A click on a chord starts the next note on it, through the routes", "[ui][chords]") {
    auto proc = makeProcessor();
    tg::PluginModel model(*proc);
    model.refreshVisuals();
    model.begin(tg::ParamId::mode);
    model.set(tg::ParamId::mode, static_cast<float>(tg::Mode::copedent));
    model.end(tg::ParamId::mode);
    // Macro 4 at half on a route of +80% into Morph: the next note starts 0.4 further on than Morph is set.
    hba::kit::Route r;
    r.source = static_cast<int>(tg::ModSource::macro4);
    r.dest = static_cast<int>(tg::ParamId::morph);
    r.amount = 0.8f;
    model.beginMatrixEdit();
    for (int s = 0; s < tg::kModSlotCount; ++s)
        model.setRoute(s, hba::kit::Route{});
    model.setRoute(0, r);
    model.endMatrixEdit();
    model.begin(tg::ParamId::macro4);
    model.set(tg::ParamId::macro4, 0.5f);
    model.end(tg::ParamId::macro4);
    model.jumpToScene(2); // C, two thirds of the way
    CHECK(model.get(tg::ParamId::morph) == Approx(2.0f / 3.0f - 0.4f).margin(1.0e-4));
    CHECK(model.restParams()[tg::ParamId::morph] == Approx(2.0f / 3.0f).margin(1.0e-4));
    model.jumpToScene(0); // A is out of reach: Morph to 0, the next note at 0.4, the nearest
    CHECK(model.get(tg::ParamId::morph) == Approx(0.0f).margin(1.0e-6));
    CHECK(model.restParams()[tg::ParamId::morph] == Approx(0.4f).margin(1.0e-4));
}
