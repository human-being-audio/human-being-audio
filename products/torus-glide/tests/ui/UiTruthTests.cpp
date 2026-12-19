// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The editor's pictures against the engine. The stage draws the manifold across its own cycle and puts the playhead
// where the engine reports it is; at that place the lines it draws must be the partials the engine plays. At rest the
// pictures draw the next note as the routes will start it; the engine's first control tick must play exactly that.
// The bell's handle stores the Bell Center that puts the peak under the pointer.
#include "panels.h"
#include "played.h"
#include "position.h"

#include "fake_model.h"
#include "tg/ui/editor.h"

#include <hba/kit/shell.h>
#include <hba/ui/accessible_controls.h>

#include "tg/engine.h"
#include "tg/manifold.h"
#include "tg/modulation.h"
#include "tg/pad.h"

#include <hba/dsp/crossover.h>
#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 256;

struct Run {
    std::unique_ptr<tg::Engine> engine = std::make_unique<tg::Engine>();
    std::vector<float> left = std::vector<float>(kBlock), right = std::vector<float>(kBlock);
    double ppq = 0.0;

    Run() { engine->prepare(kRate, kBlock, 4); }
    void play(const tg::Params& p, int blocks, double bpm = 172.0) {
        for (int b = 0; b < blocks; ++b) {
            engine->process(p, tg::Transport{bpm, ppq, true}, left.data(), right.data(), kBlock, nullptr);
            ppq += bpm / 60.0 * kBlock / kRate;
        }
    }
};

// The root voice's partials as steps above the floor, sorted.
std::vector<double> drawnSteps(const tg::Params& played, double root, double barPhase) {
    std::array<tg::manifold::Line, tg::manifold::kMaxLines> lines{};
    const int n = tg::manifold::linesAt(played, tg::matrixForPack(0), tg::ui::positionAlong(played, root, barPhase),
                                        kRate, lines);
    const double floor = tg::manifold::spiralFloorMidi(root);
    std::vector<double> out;
    for (int i = 0; i < n; ++i)
        if (lines[static_cast<std::size_t>(i)].voice == 0)
            out.push_back((lines[static_cast<std::size_t>(i)].midi - floor) / tg::manifold::ratioSemitones(played));
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace

TEST_CASE("The stage's Spiral lines at the playhead are the partials the engine plays", "[ui][truth]") {
    for (const auto dir : {tg::SpiralDir::rise, tg::SpiralDir::fall, tg::SpiralDir::pendulum}) {
        for (const double padX : {0.5, 0.1, 0.85}) { // bar-locked, backwards, faster
            tg::Params p = tg::Params::defaults();
            p.set(tg::ParamId::mode, static_cast<float>(tg::Mode::spiral));
            p.set(tg::ParamId::spiralDir, static_cast<float>(dir));
            p.set(tg::ParamId::spiralRatio, 1.0f); // a fifth: the steps are not octaves
            p.set(tg::ParamId::bellWidth, 1.0f);   // every partial the bank keeps is drawn
            p.set(tg::ParamId::padProgram, static_cast<float>(tg::PadProgram::spiral));
            p.set(tg::ParamId::padX, static_cast<float>(padX));
            p.set(tg::ParamId::padTouch, 1.0f);
            Run run;
            run.engine->noteOn(41, 0.9f);
            for (int step = 0; step < 6; ++step) {
                run.play(p, 37);
                const auto& t = run.engine->telemetry();
                const double root = static_cast<double>(t.rootMidi);
                tg::Params played = tg::Params::defaults();
                played.values = t.played;
                std::vector<double> engine;
                for (float u : t.spiralPartialU)
                    engine.push_back(static_cast<double>(u));
                std::sort(engine.begin(), engine.end());
                const auto drawn = drawnSteps(played, root, static_cast<double>(t.barPhase));
                // The engine reports every partial; the picture leaves out the ones the bell silences exactly (at 0 or
                // 7 steps, where a partial enters and leaves): compare those it draws with their nearest.
                REQUIRE_FALSE(drawn.empty());
                for (double d : drawn) {
                    double nearest = 1.0e9;
                    for (double e : engine)
                        nearest = std::min(nearest, std::abs(e - d));
                    INFO("dir " << static_cast<int>(dir) << " padX " << padX << " step " << d);
                    CHECK(nearest < 2.0e-4); // float telemetry
                }
            }
        }
    }
}

TEST_CASE("The glide graph's curve is the root's pitch as the engine glides it", "[ui][truth]") {
    const auto progress = tg::ui::voicing().glideProgress;
    REQUIRE(progress);
    for (const float glideMs : {12.0f, 200.0f, 1000.0f}) {
        tg::Params p = tg::Params::defaults();
        p.set(tg::ParamId::glideMs, glideMs);
        Run run;
        run.engine->noteOn(41, 0.9f);
        run.play(p, 20);
        REQUIRE(run.engine->telemetry().rootMidi == Catch::Approx(41.0f));
        run.engine->noteOn(53, 0.9f); // legato: the root glides an octave, from 41 to 53
        int elapsed = 0;
        for (const double fraction : {0.1, 0.5, 1.0, 2.0}) {
            const int target = static_cast<int>(std::lround(fraction * static_cast<double>(glideMs) * 1.0e-3 * kRate));
            while (elapsed < target) {
                const int n = std::min(kBlock, target - elapsed);
                run.engine->process(p, tg::Transport{172.0, 0.0, true}, run.left.data(), run.right.data(), n, nullptr);
                elapsed += n;
            }
            const double played = (static_cast<double>(run.engine->telemetry().rootMidi) - 41.0) / 12.0;
            const double drawn = static_cast<double>(progress(static_cast<float>(elapsed * 1.0e3 / kRate), glideMs));
            CAPTURE(glideMs, fraction);
            CHECK(drawn == Catch::Approx(played).margin(1.0e-4));
        }
    }
    // Key Glide is the time to 90%, so that is where the curve stands at its own value.
    CHECK(progress(200.0f, 200.0f) == Catch::Approx(0.9f).margin(1.0e-5));
}

TEST_CASE("At rest the pictures play what the engine's first control tick plays", "[ui][truth]") {
    tg::ui::FakeModel model;
    // The modulators off (they would move on from their start), the macros routed by the defaults set.
    for (int m = 0; m < tg::kModCount; ++m)
        model.set(tg::modParam(m, tg::ModField::on), 0.0f);
    model.set(tg::ParamId::macro5, 0.7f); // gravity
    model.set(tg::ParamId::macro7, 0.4f); // sub warmth and sub-anchor
    model.set(tg::ParamId::macro6, 0.3f); // the Risset gate
    model.refreshVisuals();
    REQUIRE_FALSE(model.sounding());
    const tg::Params rest = model.playedParams();

    tg::Params set = tg::Params::defaults();
    for (std::size_t i = 0; i < tg::kParamCount; ++i)
        set.values[i] = model.get(static_cast<tg::ParamId>(i));
    tg::ModRoutes routes{};
    for (int s = 0; s < tg::kModSlotCount; ++s)
        routes[static_cast<std::size_t>(s)] = model.modRoute(s);
    auto engine = std::make_unique<tg::Engine>();
    engine->prepare(kRate, 32, 4);
    engine->setRoutes(routes);
    engine->noteOn(41, 0.95f);
    std::vector<float> l(32), r(32);
    engine->process(set, tg::Transport{172.0, 0.0, true}, l.data(), r.data(), 32, nullptr);
    const auto& t = engine->telemetry();
    for (const auto id :
         {tg::ParamId::gravity, tg::ParamId::subWarmth, tg::ParamId::subAnchor, tg::ParamId::rissetGate}) {
        INFO("parameter " << tg::spec(id).key);
        CHECK(rest[id] == Catch::Approx(t.played[static_cast<std::size_t>(id)]).margin(1.0e-6));
        CHECK(rest[id] != Catch::Approx(set[id]).margin(1.0e-3)); // the macros did move them
    }
}

namespace {

// The engine with the editor's values, the modulators off, a note held at the velocity the pictures assume, run until
// the pad's touch and position have settled: what it plays then.
tg::Params settledPlayed(const tg::ui::FakeModel& model) {
    tg::Params set = model.setValues();
    tg::ModRoutes routes{};
    for (int s = 0; s < tg::kModSlotCount; ++s)
        routes[static_cast<std::size_t>(s)] = model.modRoute(s);
    auto engine = std::make_unique<tg::Engine>();
    engine->prepare(kRate, kBlock, 4);
    engine->setRoutes(routes);
    engine->noteOn(41, 0.95f);
    std::vector<float> l(kBlock), r(kBlock);
    double ppq = 0.0;
    for (int b = 0; b < 100; ++b) { // half a second: the pad's 14 ms touch and 8 ms position long settled
        engine->process(set, tg::Transport{172.0, ppq, true}, l.data(), r.data(), kBlock, nullptr);
        ppq += 172.0 / 60.0 * kBlock / kRate;
    }
    tg::Params played = tg::Params::defaults();
    played.values = engine->telemetry().played;
    return played;
}

void quietModulators(tg::ui::FakeModel& model) {
    for (int m = 0; m < tg::kModCount; ++m)
        model.set(tg::modParam(m, tg::ModField::on), 0.0f);
}

} // namespace

TEST_CASE("While the pad plays, the next note's values are the engine's, the pad's world included", "[ui][truth]") {
    using tg::ParamId;
    for (int program = 0; program < tg::kPadProgramCount; ++program) {
        for (const auto [x, y] : {std::pair{1.0f, 0.0f}, std::pair{0.2f, 1.0f}, std::pair{0.5f, 0.5f}}) {
            tg::ui::FakeModel model;
            quietModulators(model);
            model.set(ParamId::padProgram, static_cast<float>(program));
            model.set(ParamId::padX, x);
            model.set(ParamId::padY, y);
            model.set(ParamId::padTouch, 1.0f);
            model.set(ParamId::macro8, 0.3f); // a route into a destination a world moves too (Space)
            const tg::Params rest = model.restParams();
            const tg::Params played = settledPlayed(model);
            for (const auto id : {ParamId::filterHz, ParamId::filterRes, ParamId::bellCenter, ParamId::bellWidth,
                                  ParamId::space, ParamId::width, ParamId::detune, ParamId::drive, ParamId::gravity,
                                  ParamId::stagger, ParamId::rissetGate, ParamId::subAnchor, ParamId::subWarmth}) {
                INFO("world " << program << " x " << x << " y " << y << " " << tg::spec(id).key);
                CHECK(rest[id] == Catch::Approx(played[id]).epsilon(2.0e-4).margin(1.0e-4));
            }
        }
    }
}

TEST_CASE("A handle dropped while the pad plays stores what then plays under the pointer", "[ui][truth]") {
    using tg::ParamId;
    struct Drop {
        tg::PadProgram world;
        float x, y;
        ParamId id;
        double target;
    };
    // The filter at 2 kHz on the Spiral, Abyss and Risset worlds, the bell at 640 Hz high on the Spiral; and
    // Sub-Anchor under the Abyss' pull.
    for (const Drop d : {Drop{tg::PadProgram::spiral, 0.5f, 0.5f, ParamId::filterHz, 2000.0},
                         Drop{tg::PadProgram::abyss, 1.0f, 0.0f, ParamId::filterHz, 2000.0},
                         Drop{tg::PadProgram::risset, 0.5f, 1.0f, ParamId::filterHz, 2000.0},
                         Drop{tg::PadProgram::spiral, 0.5f, 1.0f, ParamId::bellCenter, 640.0},
                         Drop{tg::PadProgram::abyss, 0.3f, 0.5f, ParamId::subAnchor, 0.8}}) {
        tg::ui::FakeModel model;
        quietModulators(model);
        model.set(ParamId::padProgram, static_cast<float>(d.world));
        model.set(ParamId::padX, d.x);
        model.set(ParamId::padY, d.y);
        model.set(ParamId::padHold, 1.0f);
        const float stored = model.throughRoutes(d.id, d.target);
        model.set(d.id, stored);
        INFO("world " << static_cast<int>(d.world) << " " << tg::spec(d.id).key << " stored " << stored);
        CHECK(model.restParams()[d.id] == Catch::Approx(d.target).epsilon(1.0e-4));
        CHECK(settledPlayed(model)[d.id] == Catch::Approx(d.target).epsilon(5.0e-4));
    }
    // What a world sets outright no handle can move: the drop leaves the value, and the editor says it is held. (With
    // no routes: Mod 1's route can carry Morph past the top, and what passes it the Copedent world lets through.)
    tg::ui::FakeModel model;
    for (int s = 0; s < tg::kModSlotCount; ++s)
        model.setModRoute(s, tg::ModRoute{});
    model.set(ParamId::padProgram, static_cast<float>(tg::PadProgram::copedent));
    model.set(ParamId::padHold, 1.0f);
    model.set(ParamId::morph, 0.2f);
    CHECK(model.heldByPad(ParamId::morph));
    CHECK(model.heldByPad(ParamId::stagger));
    CHECK_FALSE(model.heldByPad(ParamId::filterHz));
    CHECK(model.throughRoutes(ParamId::morph, 0.7) == Catch::Approx(0.2f));
    model.set(ParamId::padHold, 0.0f);
    CHECK_FALSE(model.heldByPad(ParamId::morph));
}

TEST_CASE("The halo drawn takes the Void world's shimmer as the engine does", "[ui][truth]") {
    using tg::ParamId;
    // The Void world at X 1 takes Space to full and the shimmer to full: the loop at its 0.80 ceiling rings to -60 dB
    // in 1.30 s (at 0.72 without the shimmer it would read 0.88 s). The tail itself cannot be measured while the pad
    // plays, as the pad keeps the note sounding.
    for (const bool touched : {false, true}) {
        tg::ui::FakeModel model;
        model.set(ParamId::space, 0.4f);
        model.set(ParamId::padProgram, static_cast<float>(tg::PadProgram::voidSpace));
        model.set(ParamId::padX, 1.0f);
        model.set(ParamId::padTouch, touched ? 1.0f : 0.0f);
        tg::ui::Context ctx(model);
        const double space = model.restParams()[ParamId::space];
        const double shimmer = tg::ui::shimmerNow(ctx, false);
        tg::Params scratch = tg::Params::defaults();
        CHECK(shimmer ==
              Catch::Approx(tg::pad::apply(tg::PadProgram::voidSpace, touched ? 1.0 : 0.0, 1.0, 0.0, scratch).shimmer));
        const tg::ui::Halo h = tg::ui::haloOf(space, shimmer, kRate);
        if (touched) {
            CHECK(space == Catch::Approx(1.0));
            CHECK(h.feedback == Catch::Approx(0.80));
            CHECK(h.mix == Catch::Approx(0.68));
            CHECK(h.t60() == Catch::Approx(1.30).margin(0.01));
        } else {
            CHECK(space == Catch::Approx(0.4));
            CHECK(h.feedback == Catch::Approx(0.24 + 0.48 * 0.4));
            CHECK(h.mix == Catch::Approx(std::pow(0.4, 1.25) * 0.48));
        }
    }
}

TEST_CASE("Sub Warmth as drawn is the engine's warmth stage, small-signal", "[ui][truth]") {
    for (const double warmth : {0.02, 0.35, 1.0}) {
        for (const double xover : {60.0, 84.0, 140.0}) {
            tg::Params p = tg::Params::defaults();
            p.set(tg::ParamId::subWarmth, static_cast<float>(warmth));
            p.set(tg::ParamId::subCutoff, static_cast<float>(xover));
            const auto coefs = hba::dsp::butterworth(tg::manifold::subWarmthCutoffHz(xover), kRate);
            for (const double hz : {30.0, 52.0, 120.0, 400.0}) {
                hba::dsp::SvfState lp;
                const auto played = hba::dsp::probe::responseAt(
                    [&](double in) {
                        constexpr double kSmall = 1.0e-4; // small-signal, as the picture reads it
                        const double x = in * kSmall;
                        const double warmed = tg::manifold::subWarmthSaturate(x, warmth);
                        const double low = lp.lowpass(coefs, warmed);
                        const double blend = warmth * tg::manifold::kSubWarmthFadeIn;
                        return (blend >= 1.0 ? low : x + blend * (low - x)) / kSmall;
                    },
                    hz, kRate, 0.4);
                const auto drawn = tg::ui::subWarmthResponse(p, hz, kRate);
                INFO("warmth " << warmth << " x-over " << xover << " at " << hz << " Hz");
                CHECK(20.0 * std::log10(std::abs(drawn)) ==
                      Catch::Approx(20.0 * std::log10(std::abs(played))).margin(0.02));
            }
        }
    }
}

TEST_CASE("The bell's handle stores the Bell Center that puts the peak under the pointer", "[ui][truth]") {
    for (const double ratioChoice : {0.0, 1.0, 4.0}) {
        for (const double root : {29.0, 41.0, 46.5, 53.0, 65.0}) {
            for (const double peak : {90.0, 250.0, 640.0, 1500.0}) {
                tg::Params p = tg::Params::defaults();
                p.set(tg::ParamId::spiralRatio, static_cast<float>(ratioChoice));
                const double bell = tg::ui::bellCenterForPeak(p, root, peak);
                const auto bank =
                    tg::manifold::spiralBank(root, 0.0, tg::manifold::ratioSemitones(p), std::log2(bell), 0.8);
                const double centre = bank.centreSteps;
                const double drawnPeak =
                    440.0 * std::exp2((bank.floorMidi + centre * tg::manifold::ratioSemitones(p) - 69.0) / 12.0);
                INFO("ratio " << ratioChoice << " root " << root << " peak " << peak);
                if (centre > 0.75 + 1.0e-9 && centre < 6.25 - 1.0e-9 && bank.effBellLog2 > 6.0224 &&
                    bank.effBellLog2 < 12.2288)
                    CHECK(drawnPeak == Catch::Approx(peak).epsilon(1.0e-9));
            }
        }
    }
}

TEST_CASE("Closing the editor mid-gesture lets every gesture go", "[ui][host]") {
    using P = hba::kit::Shell::Pointer;
    struct Press {
        int focus, tab;
        float x, y; // design pixels
    };
    // The pad on the stage, the bell's peak on the Spiral page, a chord's note, Cutoff's tape mid-drag, a macro.
    for (const Press press : {Press{1, 0, 466.0f, 226.0f}, Press{1, 0, 643.0f, 530.0f}, Press{2, 0, 540.0f, 584.35f},
                              Press{5, 0, 990.0f, 520.0f}, Press{5, 0, 148.0f, 776.0f}}) {
        tg::ui::FakeModel model;
        model.set(tg::ParamId::mode, press.focus == 2 ? 1.0f : 0.0f);
        model.set(tg::ParamId::bellCenter, 320.0f);
        model.set(tg::ParamId::bellWidth, 0.5f);
        {
            tg::ui::Editor editor(model);
            auto& shell = editor.shell();
            shell.openOffscreen(tg::ui::kDefaultWidth, tg::ui::kDefaultHeight);
            editor.setFocus(press.focus, press.tab);
            shell.advance(20);
            shell.pointer(P::move, press.x, press.y);
            shell.pointer(P::down, press.x, press.y);
            shell.pointer(P::drag, press.x + 12.0f, press.y - 9.0f);
            shell.pointer(P::drag, press.x + 30.0f, press.y - 20.0f);
            INFO("press at " << press.x << ", " << press.y);
            CHECK(model.openGestures() > 0); // the press took hold of something
        }
        CHECK(model.openGestures() == 0);
    }
}

TEST_CASE("A screen reader and the keyboard reach the stage: the note, the drone, the worlds, the pad, the stations",
          "[ui][host]") {
    tg::ui::FakeModel model;
    model.set(tg::ParamId::mode, static_cast<float>(tg::Mode::copedent));
    tg::ui::Editor editor(model);
    auto& shell = editor.shell();
    shell.openOffscreen(tg::ui::kDefaultWidth, tg::ui::kDefaultHeight);
    shell.advance(10);
    // What hba::host::AccessibleControls sees: every shown frame that is an action or a parameter, by name.
    std::vector<std::pair<std::string, visage::Frame*>> actions, values;
    std::function<void(visage::Frame&)> visit = [&](visage::Frame& parent) {
        for (auto* frame : parent.children()) {
            if (!frame->isVisible())
                continue;
            if (dynamic_cast<hba::ui::ActionControl*>(frame))
                actions.emplace_back(frame->name(), frame);
            if (dynamic_cast<hba::ui::ParameterControl*>(frame))
                values.emplace_back(frame->name(), frame);
            visit(*frame);
        }
    };
    visit(shell.rootFrame());
    const auto action = [&actions](const std::string& start) -> visage::Frame* {
        for (const auto& [name, frame] : actions)
            if (name.rfind(start, 0) == 0)
                return frame;
        return nullptr;
    };
    for (const char* name : {"Play the note", "Drone, off", "Spiral world",
                             "M\xc3\xb6"
                             "bius world",
                             "Copedent world", "Abyss world", "Risset world", "Void world", "Play page", "Chords page",
                             "Output page", "Slide to chord A", "Slide to chord D", "Bounce the loop to WAV"}) {
        INFO(name);
        CHECK(action(name) != nullptr);
    }
    bool pad = false;
    for (const auto& [name, frame] : values)
        pad = pad || name == "XY pad";
    CHECK(pad);

    // Pressed as a screen reader presses them.
    dynamic_cast<hba::ui::ActionControl*>(action("Drone"))->activate();
    CHECK(model.get(tg::ParamId::padHold) > 0.5f);
    dynamic_cast<hba::ui::ActionControl*>(action("Abyss world"))->activate();
    CHECK(model.get(tg::ParamId::padProgram) == Catch::Approx(static_cast<float>(tg::PadProgram::abyss)));
    // The stations: Return opens one, the arrows step along them.
    auto* shape = action("Shape page");
    REQUIRE(shape != nullptr);
    CHECK(shape->keyPress(visage::KeyEvent(visage::KeyCode::Return, 0, true)));
    CHECK(shape->name().rfind("Shape page, open", 0) == 0);
    // (Tab reaches them as it reaches every control, hba/ui/editor_window.h; off-screen there is no window to move
    // the focus, so only that the arrows are taken is checked here.)
    CHECK(shape->keyPress(visage::KeyEvent(visage::KeyCode::Right, 0, true)));
    CHECK_FALSE(shape->keyPress(visage::KeyEvent(visage::KeyCode::A, 0, true))); // the host's
    dynamic_cast<hba::ui::ActionControl*>(action("Drone"))->activate();
    CHECK(model.get(tg::ParamId::padHold) < 0.5f);
}

TEST_CASE("At rest the Spiral's pictures stand at the cycle's start, whatever the host's bar does", "[ui][truth]") {
    tg::ui::FakeModel model;
    tg::ui::Context ctx(model);
    for (int i = 0; i < 40; ++i)
        model.refreshVisuals();
    REQUIRE_FALSE(model.sounding());
    INFO("the engine's bar phase " << model.visuals().barPhase);
    CHECK(tg::ui::positionNow(ctx) == 0.0);
    model.note(true);
    for (int i = 0; i < 10; ++i)
        model.refreshVisuals();
    REQUIRE(model.sounding());
    CHECK(tg::ui::positionNow(ctx) == Catch::Approx(static_cast<double>(model.visuals().barPhase)));
    model.note(false);
}
