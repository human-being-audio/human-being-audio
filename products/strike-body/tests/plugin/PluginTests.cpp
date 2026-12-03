// SPDX-License-Identifier: AGPL-3.0-or-later
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "PluginModel.h"
#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>

// Every processor here is made on the heap, as a host makes one: it is about 0.5 MB (most of it the engine), and
// two on the stack overflow the 1 MB stack Windows gives a test.
static std::unique_ptr<sb::PluginProcessor> makeProcessor() { return std::make_unique<sb::PluginProcessor>(); }

using Catch::Approx;

TEST_CASE("PluginProcessor loads all 22 factory presets and renders audio cleanly", "[plugin]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.prepareToPlay(48000.0, 256);

    const auto list = proc.presets.entries();
    REQUIRE(list.size() >= 22);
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
    model.mutateSound();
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

TEST_CASE("Hosts see the macros first and at most 64 automatable parameters", "[plugin][host]") {
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    const auto& params = proc.getParameters();
    REQUIRE(params.size() == static_cast<int>(sb::kParamCount));
    int automatable = 0;
    for (auto* param : params)
        automatable += param->isAutomatable() ? 1 : 0;
    CHECK(automatable <= 64);
    CHECK(automatable == sb::kAutomatableCount);
    for (int k = 0; k < sb::kMacroCount; ++k) {
        auto* macro = dynamic_cast<juce::RangedAudioParameter*>(params[k]);
        REQUIRE(macro != nullptr);
        CHECK(macro->getParameterID() == juce::String("macro") + juce::String(k + 1));
        CHECK(macro->isAutomatable());
    }
    for (const char* setup :
         {"keyTrack", "chokeMode", "quality", "bypass", "bodyMute", "shellMute", "wireMute", "layerSolo"})
        CHECK(!proc.state.getParameter(setup)->isAutomatable());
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
    CHECK(stepsAfter([&] { model.mutateSound(); }) == 1);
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

    const auto drawn = hba::dsp::curves::make({{0.0f, 1.0f}, {0.5f, 0.0f, 0.5f}});
    model.beginCurveEdit();
    model.setModCurve(0, drawn);
    CHECK(model.modCurve(0) == drawn);
    model.toggleAB();
    CHECK(model.modCurve(0) == drawn); // B starts as a copy of A
    model.setModCurve(0, hba::dsp::curves::sine());
    model.toggleAB();
    CHECK(model.modCurve(0) == drawn);
    model.undo();
    CHECK(model.modCurve(0) == sb::defaultModCurves()[0]);
}

TEST_CASE("The release's saved VST3 session restores the parameters the recall check expects", "[plugin][recall]") {
    // factory/release/verify_recall.py loads this session into the installed plug-in and reads Tension and
    // Disperser (fixtures/parameters.json); here the same session reaches the processor as the VST3 wrapper hands it.
    juce::MemoryBlock file;
    REQUIRE(juce::File(SB_RECALL_FIXTURE).loadFileAsData(file));
    const auto text =
        juce::String::fromUTF8(static_cast<const char*>(file.getData()) + 8, static_cast<int>(file.getSize()) - 8);
    const auto encoded =
        text.fromFirstOccurrenceOf("<IComponent>", false, false).upToFirstOccurrenceOf("</IComponent>", false, false);
    juce::MemoryBlock component;
    REQUIRE(component.fromBase64Encoding(encoded));
    auto procOwned = makeProcessor();
    auto& proc = *procOwned;
    proc.setStateInformation(component.getData(), static_cast<int>(component.getSize()));
    CHECK(proc.state.getParameter("shellTension")->getValue() == Approx(0.78f).margin(1e-6f));
    CHECK(proc.state.getParameter("disperserAmt")->getValue() == Approx(0.64f).margin(1e-6f));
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
    CHECK(!b.state.getParameter("ghostBelow")->isAutomatable());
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
