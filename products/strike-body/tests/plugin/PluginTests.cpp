// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <hba/host/pending_wav.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <embedded/sb_brand.h>

#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <hba/core/wav.h>
#include <hba/host/message_thread.h>
#include <hba/host/recall_fixture.h>
#include <hba/host/render_quality_probe.h>
#include "sb/performance.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>

// Every processor here is made on the heap, as a host makes one: it is about 0.5 MB (most of it the engine), and
// two on the stack overflow the 1 MB stack Windows gives a test.
static std::unique_ptr<sb::PluginProcessor> makeProcessor() { return std::make_unique<sb::PluginProcessor>(); }

using Catch::Approx;

TEST_CASE("PluginProcessor loads all factory presets and renders audio cleanly", "[plugin]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.prepareToPlay(48000.0, 256);

    const auto& list = proc.presets.all();
    REQUIRE(proc.getNumPrograms() == 100);
    REQUIRE(list.size() >= 100);
    for (const auto& entry : list)
        CHECK(entry.category != "Kick");

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;

    for (int idx = 0; idx < static_cast<int>(list.size()); ++idx) {
        proc.presets.load(idx);
        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(120)), 0);
        audio.clear();

        double energy = 0.0;
        for (int b = 0; b < 16; ++b) {
            proc.processBlock(audio, midi);
            midi.clear();
            for (int ch = 0; ch < 2; ++ch) {
                for (int i = 0; i < 256; ++i) {
                    const float s = audio.getSample(ch, i);
                    REQUIRE(std::isfinite(s));
                    energy += static_cast<double>(s * s);
                }
            }
        }
        REQUIRE(energy > 0.02);
    }
}

TEST_CASE("PluginProcessor state serialization recalls parameters, macros, and preset name", "[plugin][recall]") {
    auto aOwned = makeProcessor();
    auto& a = *aOwned;
    a.prepareToPlay(48000.0, 256);
    a.presets.load(5);

    if (auto* p = a.state.getParameter("punch"))
        p->setValueNotifyingHost(p->convertTo0to1(0.62f));
    if (auto* p = a.state.getParameter("roomAmt"))
        p->setValueNotifyingHost(p->convertTo0to1(0.35f));

    juce::MemoryBlock saved;
    a.getStateInformation(saved);
    REQUIRE(saved.getSize() > 32);

    auto bOwned = makeProcessor();

    auto& b = *bOwned;
    b.prepareToPlay(48000.0, 256);
    b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));

    REQUIRE(b.presets.currentName() == a.presets.currentName());
    REQUIRE(b.currentParams().real(sb::ParamId::punch) == Approx(0.62f).margin(0.005f));
    REQUIRE(b.currentParams().real(sb::ParamId::roomAmt) == Approx(0.35f).margin(0.005f));
}

TEST_CASE("PluginModel Undo/Redo, A/B, Archetypes, Mutate, and Auto-Align work end-to-end", "[plugin][model]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.prepareToPlay(48000.0, 256);
    sb::PluginModel model(proc);

    const float initialTension = model.get(sb::ParamId::shellTension);
    model.begin(sb::ParamId::shellTension);
    model.set(sb::ParamId::shellTension, 0.84f);
    model.end(sb::ParamId::shellTension);
    REQUIRE(model.get(sb::ParamId::shellTension) == Approx(0.84f).margin(0.005f));
    REQUIRE(model.canUndo());

    model.undo();
    REQUIRE(model.get(sb::ParamId::shellTension) == Approx(initialTension).margin(0.005f));
    REQUIRE(model.canRedo());

    model.redo();
    REQUIRE(model.get(sb::ParamId::shellTension) == Approx(0.84f).margin(0.005f));

    // A/B compare
    model.toggleAB();
    REQUIRE(model.isSlotB());
    model.toggleAB();
    REQUIRE(!model.isSlotB());

    // Quick-Start Archetype + Smart Mutate + Undo
    model.loadArchetype(sb::ui::Archetype::clap);
    REQUIRE(model.presetName() == "Init Layered Clap");
    REQUIRE(model.mutate(1u));
    REQUIRE(model.presetName().find("(Mut)") != std::string::npos);

    // Auto-Align commits parameters & queues a live audition hit
    model.runAutoAlign();

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    double energy = 0.0;
    for (int b = 0; b < 12; ++b) {
        proc.processBlock(audio, midi);
        for (int i = 0; i < 256; ++i)
            energy += static_cast<double>(audio.getSample(0, i) * audio.getSample(0, i));
    }
    REQUIRE(energy > 0.02);
    model.refreshVisuals();
    REQUIRE(model.visuals().triggerCount >= 1u);
}

TEST_CASE("Mutate and a starting point strike the preview hit once, at the level shown", "[plugin][model]") {
    // The preset menu strikes nothing of its own: the one hit is the model's.
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.prepareToPlay(48000.0, 256);
    sb::PluginModel model(proc);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    model.triggerAudition(sb::Articulation::main);
    proc.processBlock(audio, midi); // the engine's own count from here on (not the preview's it was seeded with)
    const auto strikes = [&](const std::function<void()>& action) {
        const auto before = proc.telemetry.read().triggerCount;
        action();
        proc.processBlock(audio, midi);
        const auto after = proc.telemetry.read();
        CHECK(after.lastVelocity == Approx(sb::kShownVelocity));
        return after.triggerCount - before;
    };
    CHECK(strikes([&] { REQUIRE(model.mutate(1u)); }) == 1u);
    CHECK(strikes([&] { model.loadArchetype(sb::Archetype::clap); }) == 1u);
}

TEST_CASE("PluginModel Undo, Redo and A/B leave the host's Bypass alone", "[plugin][model]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.prepareToPlay(48000.0, 256);
    sb::PluginModel model(proc);

    model.begin(sb::ParamId::shellTension);
    model.set(sb::ParamId::shellTension, 0.84f);
    model.end(sb::ParamId::shellTension);

    auto* bypass = proc.state.getParameter("bypass");
    REQUIRE(bypass != nullptr);
    bypass->setValueNotifyingHost(1.0f);

    model.undo();
    CHECK(bypass->getValue() == Approx(1.0f));
    model.redo();
    CHECK(bypass->getValue() == Approx(1.0f));
    model.toggleAB();
    CHECK(bypass->getValue() == Approx(1.0f));
    model.toggleAB();
    CHECK(bypass->getValue() == Approx(1.0f));
}

TEST_CASE("strike-body renders a mono host block beyond the prepared size", "[plugin][oversized]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    auto layout = proc.getBusesLayout();
    layout.outputBuses.set(0, juce::AudioChannelSet::mono());
    REQUIRE(proc.setBusesLayout(layout));
    proc.prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(1, 8192);
    audio.clear();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.95f), 4096);
    midi.addEvent(juce::MidiMessage::noteOff(1, 36), 7800);
    proc.processBlock(audio, midi);
    CHECK(audio.getMagnitude(4096, 4096) > 0.001f);
}

TEST_CASE("A fresh Strike Body instance's engine reads the factory preset the host and editor show",
          "[plugin][presets]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    REQUIRE(proc.presets.currentIndex() == 0);
    const auto params = proc.currentParams();
    int changedFromDefault = 0;
    for (const auto& spec : sb::paramSpecs()) {
        CAPTURE(spec.key);
        auto* parameter = proc.state.getParameter(std::string(spec.key));
        REQUIRE(parameter != nullptr);
        const float shown = parameter->convertFrom0to1(parameter->getValue());
        CHECK(params.real(spec.id) == Catch::Approx(shown).margin(1e-3f));
        if (std::abs(shown - spec.def) > 1e-3f)
            ++changedFromDefault;
    }
    CHECK(changedFromDefault > 0);
}

TEST_CASE("Strike Body's Bypass parameter is the host bypass", "[plugin]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    auto* bypass = proc.state.getParameter("bypass");
    REQUIRE(bypass != nullptr);
    CHECK(proc.getBypassParameter() == bypass);
    CHECK(proc.bouncer.cancellable());
}

TEST_CASE("Strike Body wheel nudges coalesce into one undo step and a session load clears history", "[plugin][model]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    sb::PluginModel model(proc);
    const float start = model.get(sb::ParamId::shellTension);
    for (int i = 0; i < 5; ++i) {
        model.beginNudge(sb::ParamId::shellTension);
        model.set(sb::ParamId::shellTension, model.get(sb::ParamId::shellTension) + 0.01f);
        model.end(sb::ParamId::shellTension);
    }
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(sb::ParamId::shellTension) == Approx(start).margin(1.0e-3));
    CHECK_FALSE(model.canUndo());

    model.begin(sb::ParamId::drive);
    model.set(sb::ParamId::drive, 0.8f);
    model.end(sb::ParamId::drive);
    REQUIRE(model.canUndo());
    juce::MemoryBlock saved;
    proc.getStateInformation(saved);
    proc.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK_FALSE(model.canUndo());
}

namespace {
// Counts the host's gestures per parameter, as a host would see them.
struct GestureCounter final : juce::AudioProcessorListener {
    std::map<int, int> open;
    int begins = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int index) override {
        ++open[index];
        ++begins;
    }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int index) override { --open[index]; }
    bool balanced() const {
        return std::all_of(open.begin(), open.end(), [](const auto& kv) { return kv.second == 0; });
    }
};
} // namespace

TEST_CASE("Hosts see the table's automatable parameters, and the setup is not automatable", "[plugin][host]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    const auto& params = proc.getParameters();
    REQUIRE(params.size() == static_cast<int>(sb::kParamCount) + hba::core::kDepthSlots);
    int automatable = 0;
    for (auto* param : params)
        automatable += param->isAutomatable() ? 1 : 0;
    CHECK(automatable == sb::kAutomatableCount + hba::core::kDepthSlots);
    for (const char* setup : {"keyTrack", "chokeMode", "bypass", "bodyMute", "shellMute", "wireMute", "layerSolo"})
        CHECK(proc.state.getParameter(setup)->isAutomatable());
    CHECK_FALSE(proc.state.getParameter("quality")->isAutomatable());
}

TEST_CASE("Typed values reach the host's parameters in the shared spellings", "[plugin][host]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    const auto real = [&proc](const char* id, const char* text) {
        auto* p = proc.state.getParameter(id);
        return p->convertFrom0to1(p->getValueForText(text));
    };
    CHECK(real("clickTone", "2.4k") == Approx(2400.0f).margin(0.5f));
    CHECK(real("bodyHz", "G3") == Approx(196.0f).margin(0.05f));
    CHECK(real("bodyHz", "185 Hz") == Approx(185.0f).margin(0.05f));
    CHECK(real("shellTune", "+2.0 st") == Approx(2.0f).margin(0.01f));
    CHECK(real("bodyPhase", "90\xc2\xb0") == Approx(90.0f).margin(0.05f));
    CHECK(real("bodyFmRatio", "2.35x") == Approx(2.35f).margin(0.001f));
    CHECK(real("shellOffsetMs", "+0.50 ms") == Approx(0.5f).margin(0.001f));
    CHECK(real("outputDb", "-1.5 dB") == Approx(-1.5f).margin(0.001f));
    CHECK(real("drive", "20%") == Approx(0.2f).margin(0.0005f));
    auto* hz = proc.state.getParameter("bodyHz");
    CHECK(hz->getText(hz->convertTo0to1(185.0f), 64) == "185 Hz F#3");
}

TEST_CASE("A session round-trips the matrix, response maps, macro names and curves", "[plugin][recall]") {
    auto aOwned = makeProcessor();
    auto& a = *aOwned;
    sb::ModRoutes routes{};
    routes[2] = {sb::ModSource::env1, sb::destOf(sb::ParamId::clickTone), -0.4f,
                 hba::dsp::maps::make({{0.0f, 0.0f}, {0.5f, 0.9f, 0.3f, hba::dsp::Segment::smooth}, {1.0f, 1.0f}})};
    routes[7] = {sb::ModSource::macro1, sb::destOf(sb::ParamId::drive), 0.75f};
    a.setRoutes(routes);
    auto names = sb::defaultMacroNames();
    names[0] = "Crush";
    a.setMacroNames(names);
    auto curves = sb::defaultModCurves();
    curves[1] = hba::dsp::curves::make({{0.0f, 1.0f}, {0.3f, 0.4f, -0.6f}, {0.9999f, 0.0f}});
    a.setModCurves(curves);

    juce::MemoryBlock saved;
    a.getStateInformation(saved);
    auto bOwned = makeProcessor();
    auto& b = *bOwned;
    b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(b.routes() == routes);
    CHECK(b.macroNames() == names);
    CHECK(b.modCurves() == curves);

    // The routes reach the engine: Macro 1 up moves Drive as played.
    if (auto* m = b.state.getParameter("macro1"))
        m->setValueNotifyingHost(1.0f);
    b.prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(120)), 0);
    b.processBlock(audio, midi);
    const auto t = b.telemetry.read();
    CHECK(t.route[7] == Approx(0.75f));
    CHECK(t.played[static_cast<std::size_t>(sb::ParamId::drive)] > b.currentParams().real(sb::ParamId::drive));
}

TEST_CASE("Auto-Align, Mutate and a starting point are one undo step each, with balanced gestures", "[plugin][model]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.prepareToPlay(48000.0, 256);
    GestureCounter gestures;
    proc.addListener(&gestures);
    sb::PluginModel model(proc);

    // The first factory preset: Velocity -> Force in slot 0, its macros' routes after, the last slots the player's.
    CHECK(proc.routes()[0] == sb::velocityForceRoute());
    constexpr int kFree = sb::kModSlotCount - 1;
    REQUIRE(!proc.routes()[kFree].active());
    sb::ModRoutes routes = proc.routes();
    routes[kFree] = {sb::ModSource::velocity, sb::destOf(sb::ParamId::bodyLevel), 0.5f};
    model.beginMatrixEdit();
    model.setModRoute(kFree, routes[kFree]);
    model.endMatrixEdit();
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(!proc.routes()[kFree].active());
    model.redo();
    CHECK(proc.routes()[kFree] == routes[kFree]);

    const auto stepsAfter = [&](const std::function<void()>& action) {
        int steps = 0;
        while (model.canUndo()) {
            model.undo();
            ++steps;
        }
        while (model.canRedo())
            model.redo();
        action();
        int after = 0;
        while (model.canUndo()) {
            model.undo();
            ++after;
        }
        while (model.canRedo())
            model.redo();
        return after - steps;
    };

    auto* phase = proc.state.getParameter("bodyPhase");
    phase->setValueNotifyingHost(phase->convertTo0to1(270.0f));
    CHECK(stepsAfter([&] { model.runAutoAlign(); }) == 1);
    CHECK(stepsAfter([&] { REQUIRE(model.mutate(1u)); }) == 1);
    CHECK(proc.routes() == routes); // Mutate keeps the matrix
    CHECK(stepsAfter([&] { model.loadArchetype(sb::Archetype::metal); }) == 1);
    CHECK(model.presetName() == "Init Steel Anvil");
    CHECK(proc.routes() == sb::defaultRoutes()); // a starting point replaces the whole sound: the default matrix
    model.undo();
    CHECK(proc.routes() == routes); // and Undo brings it back
    CHECK(gestures.begins > 0);
    CHECK(gestures.balanced());

    // A matrix edit that changed nothing leaves no step.
    while (model.canUndo())
        model.undo();
    while (model.canRedo())
        model.redo();
    int steps = 0;
    while (model.canUndo()) {
        model.undo();
        ++steps;
    }
    while (model.canRedo())
        model.redo();
    model.beginMatrixEdit();
    model.setModRoute(1, proc.routes()[1]);
    model.endMatrixEdit();
    int after = 0;
    while (model.canUndo()) {
        model.undo();
        ++after;
    }
    CHECK(after == steps);
    proc.removeListener(&gestures);
}

TEST_CASE("Macro names and curves are undo steps; undo and A/B carry them", "[plugin][model]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    sb::PluginModel model(proc);
    const auto preset = model.macroName(2); // the first factory preset's own name for it
    REQUIRE(preset != "Crack");
    model.setMacroName(2, "Crack");
    CHECK(model.macroName(2) == "Crack");
    model.setMacroName(2, "Crack"); // unchanged: no step
    model.undo();
    CHECK(model.macroName(2) == preset);
    model.redo();
    CHECK(model.macroName(2) == "Crack");

    const auto original = model.modCurve(0);
    const auto drawn = hba::dsp::curves::make({{0.0f, 1.0f}, {0.5f, 0.0f, 0.5f}});
    REQUIRE(original != drawn);
    model.beginCurveEdit();
    model.setModCurve(0, drawn);
    model.endCurveEdit();
    CHECK(model.modCurve(0) == drawn);
    model.toggleAB();
    CHECK(model.modCurve(0) == drawn); // B starts as a copy of A
    model.setModCurve(0, hba::dsp::curves::sine());
    model.toggleAB();
    CHECK(model.modCurve(0) == drawn);
    model.undo();
    CHECK(model.modCurve(0) == original);
}

TEST_CASE("The About page draws the logotype at the proportions of the logotype it embeds", "[plugin]") {
    const auto& logotype = sb::ui::brand::strike_body_logotype_on_dark_svg;
    const std::string svg(static_cast<const char*>(static_cast<const void*>(logotype.data)),
                          static_cast<std::size_t>(logotype.size));
    const auto attribute = [&svg](const std::string& name) {
        const auto at = svg.find(" " + name + "=\"");
        REQUIRE(at != std::string::npos);
        return std::stod(svg.substr(at + name.size() + 3));
    };
    const auto about = sb::aboutConfig();
    INFO("aboutConfig() in plugin/src/PluginEditor.cpp passes kitAboutConfig the logotype's width over its height: "
         "set it to the embedded SVG's (brand/logo/strike-body-logotype-on-dark.svg)");
    CHECK(static_cast<double>(about.wordmarkWidth) / static_cast<double>(about.wordmarkHeight) ==
          Approx(attribute("width") / attribute("height")).epsilon(1e-4));
}

TEST_CASE("The release's saved VST3 session keeps its body's pitch and its preset's name", "[plugin][recall]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    hba::host::openFixture(proc, hba::host::recallFixture("strike-body.vststate"));
    CHECK(proc.currentParams().real(sb::ParamId::bodyHz) == 185.0f);
    CHECK(proc.presets.currentName() == "Neuro Crack 185Hz");

    // Strike Body 1.0 saved percentages and time constants: the same session from it opens in today's units.
    hba::host::openFixture(proc, hba::host::recallFixture("strike-body-1.0.0.vststate"));
    CHECK(proc.currentParams().real(sb::ParamId::bodyHz) == 185.0f);
    CHECK(proc.presets.currentName() == "Neuro Crack 185Hz");
}

TEST_CASE("A new instance, its session and its history carry the default route, Force and Ghost below",
          "[plugin][recall][force]") {
    auto aOwned = makeProcessor();
    auto& a = *aOwned;
    CHECK(a.routes()[0] == sb::velocityForceRoute()); // the first factory preset's, ahead of its macros' routes
    CHECK(a.currentParams().real(sb::ParamId::force) == 1.0f);
    // A session with Force and Ghost below moved and the default route's map edited round-trips.
    if (auto* p = a.state.getParameter("force"))
        p->setValueNotifyingHost(p->convertTo0to1(0.8f));
    if (auto* p = a.state.getParameter("ghostBelow"))
        p->setValueNotifyingHost(p->convertTo0to1(0.0f));
    auto routes = a.routes();
    routes[0].map = hba::dsp::maps::make({{0.0f, -1.0f}, {0.5f, -0.2f, -0.4f}, {1.0f, 0.0f}});
    a.setRoutes(routes);
    juce::MemoryBlock saved;
    a.getStateInformation(saved);
    auto bOwned = makeProcessor();
    auto& b = *bOwned;
    b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(b.routes() == routes);
    CHECK(b.currentParams().real(sb::ParamId::force) == Approx(0.8f).margin(1e-6f));
    CHECK(b.currentParams().real(sb::ParamId::ghostBelow) == 0.0f);
    CHECK(b.state.getParameter("ghostBelow")->isAutomatable());
    CHECK(b.state.getParameter("force")->isAutomatable());

    // Undo and A/B carry the matrix and Force.
    sb::PluginModel model(b);
    model.begin(sb::ParamId::force);
    model.set(sb::ParamId::force, 0.3f);
    model.end(sb::ParamId::force);
    model.beginMatrixEdit();
    model.setModRoute(0, sb::ModRoute{});
    model.endMatrixEdit();
    model.undo();
    CHECK(b.routes() == routes);
    model.undo();
    CHECK(model.get(sb::ParamId::force) == Approx(0.8f).margin(1e-6f));
    model.toggleAB();
    model.setModRoute(0, sb::ModRoute{});
    model.toggleAB();
    CHECK(b.routes() == routes);
}

TEST_CASE("A Strike Body session starts from the defaults: what it does not carry is not left from before",
          "[plugin][recall]") {
    auto aOwned = makeProcessor();
    auto& a = *aOwned;
    juce::MemoryBlock saved;
    a.getStateInformation(saved);
    const std::array<sb::ParamId, 10> missing{sb::ParamId::macro1,     sb::ParamId::force,     sb::ParamId::ghostBelow,
                                              sb::ParamId::env1Time,   sb::ParamId::dynamics,  sb::ParamId::attackWidth,
                                              sb::ParamId::widthTime,  sb::ParamId::clapHands, sb::ParamId::clapGap,
                                              sb::ParamId::clapTexture};
    auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
    REQUIRE(xml != nullptr);
    for (const auto id : missing)
        if (auto* param = xml->getChildByAttribute("id", std::string(sb::spec(id).key)))
            xml->removeChildElement(param, true);
    juce::MemoryBlock partial;
    juce::AudioProcessor::copyXmlToBinary(*xml, partial);

    auto bOwned = makeProcessor();
    auto& b = *bOwned;
    for (const auto id : missing) {
        auto* p = b.state.getParameter(std::string(sb::spec(id).key));
        p->setValueNotifyingHost(p->getValue() < 0.5f ? 0.8f : 0.2f);
    }
    b.setStateInformation(partial.getData(), static_cast<int>(partial.getSize()));
    for (const auto id : missing) {
        CAPTURE(sb::spec(id).key);
        CHECK(b.currentParams().real(id) == Approx(sb::spec(id).def).epsilon(1e-4).margin(1e-5f));
    }
    // What it carried, it restores.
    CHECK(b.currentParams().real(sb::ParamId::shellTension) ==
          Approx(a.currentParams().real(sb::ParamId::shellTension)));
}

TEST_CASE("A Strike Body 1.x session plays as it did: its percentages, decays and macros in today's parameters",
          "[plugin][recall]") {
    // The 1.0 release's recall session as 1.0 saved it (every parameter, percentages 0..100, decays as one-pole time
    // constants, the drop's old curve, the built-in macros), here with Punch and Tight moved and Quality at 8x.
    const std::array<std::pair<const char*, double>, 56> legacy{{
        {"bodyDecay", 146.0},   {"bodyFm", 22.0},       {"bodyFmRatio", 2.35},  {"bodyHz", 185.0},
        {"bodyLevel", 92.0},    {"bodyMute", 0.0},      {"bodyPhase", 90.0},    {"bodyWave", 1.0},
        {"bypass", 0.0},        {"chokeMode", 0.0},     {"clickAmt", 74.0},     {"clickTone", 4900.0},
        {"disperserAmt", 64.0}, {"disperserHz", 340.0}, {"drive", 46.0},        {"driveModel", 0.0},
        {"humanize", 0.0},      {"keyTrack", 0.0},      {"layerSolo", 0.0},     {"limiter", 1.0},
        {"macroMetal", 0.0},    {"macroPunch", 40.0},   {"macroSmack", 0.0},    {"macroTight", -50.0},
        {"malletType", 0.0},    {"outputDb", -1.5},     {"pitchCurve", 64.0},   {"pitchDrop", 20.0},
        {"pitchTime", 10.5},    {"quality", 2.0},       {"roomAmt", 16.0},      {"scoopAmt", 28.0},
        {"shellDamp", 44.0},    {"shellDecay", 165.0},  {"shellInvert", 0.0},   {"shellLevel", 74.0},
        {"shellModel", 0.0},    {"shellMute", 0.0},     {"shellOffsetMs", 0.0}, {"shellSpread", 38.0},
        {"shellStretch", 0.0},  {"shellTension", 78.0}, {"shellTune", 4.0},     {"strikePos", 32.0},
        {"subMono", 1.0},       {"wireBuzz", 44.0},     {"wireColor", 0.0},     {"wireDecay", 158.0},
        {"wireDuck", 80.0},     {"wireDuckMs", 10.0},   {"wireInvert", 0.0},    {"wireLevel", 74.0},
        {"wireMute", 0.0},      {"wireOffsetMs", 0.0},  {"wireTone", 6200.0},   {"wireWidth", 48.0},
    }};
    juce::XmlElement xml("StrikeBody");
    xml.setAttribute("StrikeBodyPresetName", "Neuro Crack 185Hz");
    for (const auto& [id, value] : legacy) {
        auto* param = xml.createNewChildElement("PARAM");
        param->setAttribute("id", id);
        param->setAttribute("value", value);
    }
    juce::MemoryBlock session;
    juce::AudioProcessor::copyXmlToBinary(xml, session);
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.setStateInformation(session.getData(), static_cast<int>(session.getSize()));

    const auto p = proc.currentParams();
    const auto approx = [](double value) { return Approx(value).epsilon(1e-4); };
    CHECK(p.real(sb::ParamId::shellTension) == approx(0.78));
    CHECK(p.real(sb::ParamId::bodyLevel) == approx(0.92));
    CHECK(p.real(sb::ParamId::scoopAmt) == approx(0.28));
    CHECK(p.real(sb::ParamId::disperserAmt) == approx(0.64));
    CHECK(p.real(sb::ParamId::bodyDecay) == approx(146.0 * sb::kLn1000));
    CHECK(p.real(sb::ParamId::shellDecay) == approx(165.0 * sb::kLn1000));
    CHECK(p.real(sb::ParamId::wireDuckMs) == approx(10.0 * sb::kLn1000));
    CHECK(p.real(sb::ParamId::punch) == approx(0.4));
    CHECK(p.real(sb::ParamId::tight) == approx(-0.5));
    CHECK(p.real(sb::ParamId::pitchCurve) == approx(0.5));
    CHECK(p.real(sb::ParamId::pitchTime) == approx(sb::perf::legacyDropTimeMs(10.5, 0.64)));
    CHECK(p.real(sb::ParamId::bodyHz) == approx(185.0));
    CHECK(p.choice(sb::ParamId::bodyWave) == 1);
    CHECK(p.choice(sb::ParamId::quality) == 2);                                  // a session setting: kept as it was
    CHECK(p.real(sb::ParamId::force) == approx(sb::spec(sb::ParamId::force).def)); // not in 1.x: the default
    CHECK(p.real(sb::ParamId::ghostBelow) == approx(sb::spec(sb::ParamId::ghostBelow).def));
    CHECK(proc.routes() == sb::defaultRoutes());
    CHECK(proc.presets.currentName() == "Neuro Crack 185Hz");
}

namespace {
// Frames of the editor until the bounce is in `want` (or about ten seconds pass), `each` before every one.
template <typename Each> bool bounceReaches(sb::PluginModel& model, sb::ui::BounceState want, Each&& each) {
    for (int frame = 0; frame < 2000; ++frame) {
        each(frame);
        model.refreshVisuals();
        if (model.bounceState() == want)
            return true;
        juce::Thread::sleep(5);
    }
    return false;
}
} // namespace

TEST_CASE("Automation never cancels the bounce; a change that holds makes it stale", "[plugin][export]") {
    using sb::ui::BounceState;
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder =
        juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("sb-bounces-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory());
    {
        auto procOwned = makeProcessor();
        auto& proc = *procOwned;
        proc.prepareToPlay(48000.0, 256);
        proc.bouncer.setDirectory(folder);
        sb::PluginModel model(proc);
        auto* drive = proc.state.getParameter("drive");

        // Drive automated every frame while the hit renders: the render still finishes.
        model.startBounce();
        CHECK(bounceReaches(model, BounceState::ready, [drive](int frame) {
            drive->setValueNotifyingHost(0.3f + 0.002f * static_cast<float>(frame % 50));
        }));
        // Once it holds still, what was rendered is not what is set: stale.
        drive->setValueNotifyingHost(0.9f);
        model.refreshVisuals();
        CHECK(model.bounceState() == BounceState::ready); // not at once: it may still be moving
        juce::Thread::sleep(static_cast<int>(sb::PluginModel::kExportSettleMs) + 50);
        CHECK(bounceReaches(model, BounceState::idle, [](int) {}));
    }
    folder.deleteRecursively();
}

TEST_CASE("Dragging a bounce whose file is gone renders it again", "[plugin][export]") {
    using sb::ui::BounceState;
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder =
        juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("sb-bounces-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory());
    {
        auto proc = makeProcessor();
        proc->prepareToPlay(48000.0, 256);
        proc->bouncer.setDirectory(folder);
        sb::PluginModel model(*proc);
        model.startBounce();
        REQUIRE(bounceReaches(model, BounceState::ready, [](int) {}));
        REQUIRE(proc->bouncer.file().deleteFile());
        {
            const hba::host::PendingWav pending(proc->bouncer);
            model.dragBouncedWav();
            CHECK(model.bounceState() == BounceState::rendering);
        }
        REQUIRE(bounceReaches(model, BounceState::ready, [](int) {}));
        CHECK(proc->bouncer.file().existsAsFile());
    }
    folder.deleteRecursively();
}

TEST_CASE("A bounce plays the mod wheel where the player has it", "[plugin][export]") {
    using sb::ui::BounceState;
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto folder =
        juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("sb-wheel-" + juce::Uuid().toString());
    REQUIRE(folder.createDirectory());
    {
        auto procOwned = makeProcessor();
        auto& proc = *procOwned;
        proc.prepareToPlay(48000.0, 256);
        proc.bouncer.setDirectory(folder);
        sb::PluginModel model(proc);
        for (int slot = 0; slot < sb::kModSlotCount; ++slot)
            model.setModRoute(slot, {});
        const auto tune = *sb::modDestFor(sb::ParamId::bodyHz);
        model.setModRoute(0, {sb::ModSource::wheel, tune, 0.5f, {}});
        const auto wheel = [&](int value) {
            juce::AudioBuffer<float> audio(2, 256);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, value), 0);
            proc.processBlock(audio, midi);
        };
        const auto bounce = [&] {
            proc.bouncer.invalidate();
            model.startBounce();
            REQUIRE(hba::host::runMessageThreadUntil([&] { return proc.bouncer.state() == BounceState::ready; }));
            const auto wav = hba::core::readWav(proc.bouncer.file().getFullPathName().toStdString());
            REQUIRE(wav);
            return wav->interleaved;
        };
        // No hit has been played: the engine has reported nothing.
        wheel(0);
        const auto atRest = bounce();
        model.refreshVisuals();
        REQUIRE(model.bounceState() == BounceState::ready);
        wheel(127);
        model.refreshVisuals();
        juce::Thread::sleep(static_cast<int>(sb::PluginModel::kExportSettleMs) + 50);
        model.refreshVisuals();
        CHECK(model.bounceState() == BounceState::idle);
        const auto routed = bounce();
        CHECK(bool(routed != atRest));
        {
            // The same hit from an engine whose wheel is up, brought to the file's level and start.
            auto params = proc.currentParams();
            params.set(sb::ParamId::humanize, 0.0f);
            sb::Engine live;
            live.prepare(48000.0, 256, 8);
            live.setRoutes(proc.routes());
            live.setCurves(proc.modCurves());
            live.setModWheel(1.0f);
            live.process(params, nullptr, nullptr, 0);
            live.trigger(sb::Articulation::main, 1.0f, 1.0f);
            constexpr std::size_t kFrames = 4096;
            std::vector<float> l(2 * kFrames), r(2 * kFrames);
            for (std::size_t at = 0; at < l.size(); at += 256)
                live.process(params, l.data() + at, r.data() + at, 256);
            const auto peakOf = [](const std::vector<float>& x, std::size_t from, std::size_t step, std::size_t count) {
                float peak = 0.0f;
                for (std::size_t i = 0; i < count; ++i)
                    peak = std::max(peak, std::abs(x[from + i * step]));
                return peak;
            };
            float closest = 1.0f;
            for (std::size_t start = 0; start < 1024; ++start) {
                const float gain = peakOf(routed, 0, 2, kFrames) / std::max(1e-6f, peakOf(l, start, 1, kFrames));
                float off = 0.0f;
                for (std::size_t i = 4; i < kFrames; ++i)
                    off = std::max(off, std::abs(routed[2 * i] - gain * l[start + i]));
                closest = std::min(closest, off);
            }
            CHECK(closest < 1.0e-4f);
        }
        wheel(0);
        CHECK(bool(bounce() == atRest));

        // With no route from the wheel, it plays Macro 1.
        model.setModRoute(0, {sb::macroSource(0), tune, 0.5f, {}});
        model.set(sb::macroParam(0), 0.0f);
        wheel(127);
        const auto wheelUp = bounce();
        CHECK(bool(wheelUp != atRest));
        wheel(0);
        model.set(sb::macroParam(0), 1.0f);
        CHECK(bool(bounce() == wheelUp));
    }
    folder.deleteRecursively();
}

TEST_CASE("A session or a favourite naming a factory preset by its old name finds it by its new one",
          "[plugin][presets]") {
    const auto proc = makeProcessor();
    const auto keyOf = [](const auto& p) { return p.category + "/" + p.name; };
    const auto& shipped = proc->presets.all();
    for (const auto& renamed : sb::kRenamedFavourites) {
        INFO(renamed.was);
        CHECK(std::ranges::any_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.is; }));
        CHECK(std::ranges::none_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.was; }));
    }
    for (const auto& renamed : sb::kRenamedPresets) {
        INFO(renamed.was);
        juce::MemoryBlock saved;
        {
            const auto saving = makeProcessor();
            saving->presets.setCurrentName(std::string(renamed.was));
            saving->getStateInformation(saved);
        }
        const auto restored = makeProcessor();
        restored->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(restored->presets.currentName() == renamed.is);
        const int index = restored->presets.currentIndex();
        REQUIRE(index >= 0);
        const auto& preset = shipped[static_cast<std::size_t>(index)];
        CHECK(preset.name == renamed.is);
        const std::string was = preset.category + "/" + std::string(renamed.was);
        const std::string is = preset.category + "/" + std::string(renamed.is);
        CHECK(std::ranges::any_of(sb::kRenamedFavourites, [&](const auto& r) { return r.was == was && r.is == is; }));
    }
}

TEST_CASE("A library print is drawn again when a route's second source changes", "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto owner = std::make_unique<sb::PluginProcessor>();
    auto& proc = *owner;
    sb::PluginModel model(proc);
    std::uint64_t before = 0, after = 0;
    std::function<std::array<float, 24>()> job;
    REQUIRE(model.presetPrint(0, before, job));
    auto& presets = const_cast<std::vector<sb::PresetData>&>(proc.presets.all()); // the processor's own, not const
    presets[0].routes[0].via = sb::ModSource::macro2;
    REQUIRE(model.presetPrint(0, after, job));
    CHECK(after != before);
}

TEST_CASE("Strike Body bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // The body alone, a pure sine held at one pitch with a long decay, driven hard through the Rectifier: every
    // partial above the fundamental is the shaper's, so what is off the harmonics is the shaper folding.
    hba::host::BounceSetup setup;
    setup.note = 84; // two octaves over the body's pitch, played chromatically
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        setParameter(p, "keyTrack", 1.0f);  // Chromatic
        setParameter(p, "layerSolo", 1.0f); // Body
        setParameter(p, "bodyWave", 0.0f);  // Pure Sine
        setParameter(p, "bodyHz", 360.0f);
        setParameter(p, "bodyDecay", 8000.0f);
        for (const auto* id : {"pitchDrop", "bodyFm", "clickAmt", "disperserAmt", "scoopAmt", "roomAmt"})
            setParameter(p, id, 0.0f);
        setParameter(p, "drive", 1.0f);
        setParameter(p, "driveModel", 9.0f); // Rectifier
    };
    const double f0 = 360.0 * std::pow(2.0, (setup.note - 60) / 12.0);
    const auto make = [] { return std::make_unique<sb::PluginProcessor>(); };
    const auto found = hba::host::compareRenderQuality(make, setup, 2, f0);
    INFO("folded partials: live 2x " << found.liveFoldDb << " dB, bounced 8x " << found.bounceFoldDb << " dB");
    CHECK(found.finite);
    CHECK(found.liveUntouched);
    CHECK(found.asLiveBouncesLive);
    CHECK(found.bounceIsThatStep);
    CHECK(found.switchesBack);
    CHECK(found.bounceFoldDb < found.liveFoldDb - 10.0);

    const auto session = hba::host::checkRenderQualitySession(make, 2);
    CHECK(session.restored == 2);
    CHECK(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("Strike Body's meter rests while the host bypasses it", "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto owned = std::make_unique<sb::PluginProcessor>();
    auto& proc = *owned;
    proc.prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> audio(proc.getTotalNumOutputChannels(), 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<juce::uint8>(110)), 0);
    for (int block = 0; block < 8; ++block)
        proc.processBlock(audio, midi);
    const auto heard = proc.telemetry.read();
    REQUIRE(heard.peakL > 0.01f);
    REQUIRE(heard.peakR > 0.01f);
    proc.processBlockBypassed(audio, midi);
    const auto passed = proc.telemetry.read();
    CHECK(passed.peakL == 0.0f);
    CHECK(passed.peakR == 0.0f);
    CHECK(passed.gainReductionDb == 0.0f);
}

namespace {
struct Playhead final : juce::AudioPlayHead {
    double ppq = 0.0;
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setIsPlaying(true);
        info.setBpm(125.0);
        info.setPpqPosition(ppq);
        return info;
    }
};
} // namespace

TEST_CASE("A hit on a block's first sample reads a synced LFO where the song is", "[plugin][mod]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // Shell Tune under a one-bar ramp, as a hit takes it: `offset` samples into a block that starts at bar 1, which
    // the host reached from `before` beats.
    const auto shellTune = [](double before, int offset, bool pad) {
        auto proc = makeProcessor();
        Playhead playhead;
        proc->setPlayHead(&playhead);
        proc->prepareToPlay(48000.0, 480);
        const auto set = [&](const char* id, float real) {
            auto* param = proc->state.getParameter(id);
            param->setValueNotifyingHost(param->convertTo0to1(real));
        };
        set("lfoMode", 0.0f);  // Sync
        set("lfoRate", 3.0f);  // 1 bar
        set("lfoShape", 2.0f); // ramp
        set("humanize", 0.0f);
        sb::ModRoutes routes{};
        routes[0] = {sb::ModSource::lfo, sb::destOf(sb::ParamId::shellTune), 1.0f, {}};
        proc->setRoutes(routes);
        juce::AudioBuffer<float> audio(2, 480);
        juce::MidiBuffer midi;
        playhead.ppq = before - 480 * 125.0 / 60.0 / 48000.0;
        proc->processBlock(audio, midi);
        playhead.ppq = 0.0;
        if (pad)
            proc->triggerAudition(sb::Articulation::main, 1.0f);
        else
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), offset);
        proc->processBlock(audio, midi);
        proc->setPlayHead(nullptr);
        return proc->telemetry.read().played[static_cast<std::size_t>(sb::ParamId::shellTune)];
    };
    const float expected = shellTune(4.0, 1, false); // a sample in, so the engine has already taken the position
    for (double before : {2.0, 3.0, 4.0}) {
        CAPTURE(before);
        CHECK(shellTune(before, 0, false) == Approx(expected).margin(0.01f));
        CHECK(shellTune(before, 0, true) == Approx(expected).margin(0.01f));
    }
}

TEST_CASE("A hit sounding when Strike Body is bypassed, or struck in the Bypass, is not heard when it ends",
          "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> audio(2, 256);
    auto* bypass = proc->state.getParameter("bypass");
    const auto play = [&](int blocks, juce::MidiBuffer midi = {}) {
        float peak = 0.0f;
        for (int b = 0; b < blocks; ++b) {
            proc->processBlock(audio, midi);
            midi.clear();
            peak = std::max(peak, audio.getMagnitude(0, 256));
        }
        return peak;
    };
    play(4);
    bypass->setValueNotifyingHost(1.0f);
    juce::MidiBuffer note;
    note.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0); // in the very block the bypass starts
    note.addEvent(juce::MidiMessage::noteOff(1, 60), 100);
    play(100, note);
    proc->triggerAudition(sb::Articulation::main, 1.0f);
    play(100);
    bypass->setValueNotifyingHost(0.0f);
    CHECK(play(200) == 0.0f);
    REQUIRE(play(4, note) > 0.05f); // and the next note plays

    bypass->setValueNotifyingHost(1.0f); // 21 ms into that hit
    play(375);                           // 2 s
    bypass->setValueNotifyingHost(0.0f);
    CHECK(play(19) == 0.0f); // 100 ms
}
