// SPDX-License-Identifier: AGPL-3.0-or-later
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "PluginModel.h"
#include "PluginProcessor.h"

#include <cmath>

using Catch::Approx;

TEST_CASE("PluginProcessor loads all 24 factory presets and renders audio cleanly", "[plugin]") {
    sb::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    const auto list = proc.presets.entries();
    REQUIRE(list.size() >= 24);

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
    sb::PluginProcessor a;
    a.prepareToPlay(48000.0, 256);
    a.presets.load(5);

    if (auto* p = a.state.getParameter("macroPunch"))
        p->setValueNotifyingHost(p->convertTo0to1(62.0f));
    if (auto* p = a.state.getParameter("roomAmt"))
        p->setValueNotifyingHost(p->convertTo0to1(35.0f));

    juce::MemoryBlock saved;
    a.getStateInformation(saved);
    REQUIRE(saved.getSize() > 32);

    sb::PluginProcessor b;
    b.prepareToPlay(48000.0, 256);
    b.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));

    REQUIRE(b.presets.currentName() == a.presets.currentName());
    REQUIRE(b.currentParams().real(sb::ParamId::macroPunch) == Approx(62.0f).margin(0.5f));
    REQUIRE(b.currentParams().real(sb::ParamId::roomAmt) == Approx(35.0f).margin(0.5f));
}

TEST_CASE("PluginModel Undo/Redo, A/B, Archetypes, Mutate, and Auto-Align work end-to-end", "[plugin][model]") {
    sb::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    sb::PluginModel model(proc);

    const float initialTension = model.get(sb::ParamId::shellTension);
    model.begin(sb::ParamId::shellTension);
    model.set(sb::ParamId::shellTension, 84.0f);
    model.end(sb::ParamId::shellTension);
    REQUIRE(model.get(sb::ParamId::shellTension) == Approx(84.0f).margin(0.5f));
    REQUIRE(model.canUndo());

    model.undo();
    REQUIRE(model.get(sb::ParamId::shellTension) == Approx(initialTension).margin(0.5f));
    REQUIRE(model.canRedo());

    model.redo();
    REQUIRE(model.get(sb::ParamId::shellTension) == Approx(84.0f).margin(0.5f));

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
    sb::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    sb::PluginModel model(proc);

    model.begin(sb::ParamId::shellTension);
    model.set(sb::ParamId::shellTension, 84.0f);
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
    sb::PluginProcessor proc;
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
    sb::PluginProcessor proc;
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
    sb::PluginProcessor proc;
    auto* bypass = proc.state.getParameter("bypass");
    REQUIRE(bypass != nullptr);
    CHECK(proc.getBypassParameter() == bypass);
    CHECK(proc.bouncer.cancellable());
}

TEST_CASE("Strike Body wheel nudges coalesce into one undo step and a session load clears history", "[plugin][model]") {
    sb::PluginProcessor proc;
    sb::PluginModel model(proc);
    const float start = model.get(sb::ParamId::shellTension);
    for (int i = 0; i < 5; ++i) {
        model.beginNudge(sb::ParamId::shellTension);
        model.set(sb::ParamId::shellTension, model.get(sb::ParamId::shellTension) + 1.0f);
        model.end(sb::ParamId::shellTension);
    }
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(sb::ParamId::shellTension) == Approx(start).margin(1.0e-3));
    CHECK_FALSE(model.canUndo());

    model.begin(sb::ParamId::drive);
    model.set(sb::ParamId::drive, 80.0f);
    model.end(sb::ParamId::drive);
    REQUIRE(model.canUndo());
    juce::MemoryBlock saved;
    proc.getStateInformation(saved);
    proc.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK_FALSE(model.canUndo());
}
