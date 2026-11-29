// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

TEST_CASE(
    "Prism Vein plugin loads all factory presets, recalls chord/curves/latency state, and handles MIDI expression",
    "[plugin]") {
    pv::PluginProcessor proc;
    REQUIRE(proc.presets.count() >= 28);

    // Verify Audio FX + Optional Sidechain bus layout support.
    juce::AudioProcessor::BusesLayout stereoWithSc;
    stereoWithSc.inputBuses.add(juce::AudioChannelSet::stereo());
    stereoWithSc.inputBuses.add(juce::AudioChannelSet::stereo());
    stereoWithSc.outputBuses.add(juce::AudioChannelSet::stereo());
    CHECK(proc.isBusesLayoutSupported(stereoWithSc));

    juce::AudioProcessor::BusesLayout monoNoSc;
    monoNoSc.inputBuses.add(juce::AudioChannelSet::mono());
    monoNoSc.inputBuses.add(juce::AudioChannelSet::disabled());
    monoNoSc.outputBuses.add(juce::AudioChannelSet::mono());
    CHECK(proc.isBusesLayoutSupported(monoNoSc));

    proc.prepareToPlay(48000.0, 256);
    // Default Quality is 2x: STFT latency plus the always-on Grit oversampler.
    CHECK(proc.getLatencySamples() == pv::Engine::kFftSize + pv::Engine::gritLatencySamples(2));

    // Load every factory preset and process a stereo audio block with live MIDI expression.
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    for (int i = 0; i < proc.presets.count(); ++i) {
        proc.presets.load(i);
        for (int ch = 0; ch < 2; ++ch) {
            auto* ptr = buf.getWritePointer(ch);
            for (int s = 0; s < 256; ++s)
                ptr[s] = static_cast<float>(0.35 * std::sin(hba::dsp::kTwoPi * 110.0 * s / 48000.0));
        }
        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOn(1, 53, 0.85f), 0);
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.85f), 0);
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 64, 127), 8); // Sustain pedal down
        midi.addEvent(juce::MidiMessage::pitchWheel(1, 12288), 16);       // Pitch bend up
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 96), 24);  // Mod wheel
        proc.processBlock(buf, midi);

        for (int ch = 0; ch < 2; ++ch) {
            const auto* ptr = buf.getReadPointer(ch);
            for (int s = 0; s < 256; ++s)
                REQUIRE(std::isfinite(ptr[s]));
        }
    }

    // Large host offline block (> 4096 samples) processes cleanly without overflow.
    juce::AudioBuffer<float> hugeBuf(2, 8192);
    hugeBuf.clear();
    midi.clear();
    proc.processBlock(hugeBuf, midi);
    for (int s = 0; s < 8192; ++s) {
        REQUIRE(std::isfinite(hugeBuf.getSample(0, s)));
        REQUIRE(std::isfinite(hugeBuf.getSample(1, s)));
    }

    // Full state round-trip preserves parameters, custom chordMask, drawn lane curve, and Live 0ms latency!
    proc.stateStore.setChordMask(0x04ACu);
    proc.stateStore.setLaneCurve(1, hba::dsp::curves::square());
    if (auto* p = proc.state.getParameter("tame"))
        p->setValueNotifyingHost(0.73f);
    if (auto* p = proc.state.getParameter("latencyMode"))
        p->setValueNotifyingHost(1.0f); // Live 0ms

    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    pv::PluginProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored.stateStore.chordMask() == 0x04ACu);
    CHECK(restored.stateStore.laneCurve(1) == hba::dsp::curves::square());
    CHECK(restored.currentParams().real(pv::ParamId::tame) == Catch::Approx(0.73f).margin(0.01f));
    CHECK(restored.getLatencySamples() == pv::Engine::gritLatencySamples(2));
}

TEST_CASE("Prism Vein host bypass nulls against dry audio delayed by the reported latency", "[plugin][bypass]") {
    juce::ScopedJuceInitialiser_GUI gui;
    pv::PluginProcessor proc;
    auto* latencyMode = proc.state.getParameter("latencyMode");
    REQUIRE(latencyMode != nullptr);
    for (double rate : {44100.0, 96000.0}) {
        for (float mode : {0.0f, 1.0f}) { // STFT 1024, Live 0ms
            latencyMode->setValueNotifyingHost(mode);
            proc.prepareToPlay(rate, 64);
            const int latency = proc.getLatencySamples();
            CHECK(latency == (mode < 0.5f ? pv::Engine::kFftSize : 0) + pv::Engine::gritLatencySamples(2));
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> active(2, 64);
            active.clear();
            active.setSample(0, 63, 0.7f);
            active.setSample(1, 63, -0.4f);
            proc.processBlock(active, midi);
            juce::AudioBuffer<float> bypass(2, latency + 64);
            bypass.clear();
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 8);
            proc.processBlockBypassed(bypass, midi);
            CHECK(midi.isEmpty());
            if (latency > 0) {
                bypass.addSample(0, latency - 1, -0.7f);
                bypass.addSample(1, latency - 1, 0.4f);
            }
            CAPTURE(rate, mode, latency);
            CHECK(bypass.getMagnitude(0, bypass.getNumSamples()) == 0.0f);
        }
    }
}

TEST_CASE("A fresh Prism Vein instance's engine reads the factory preset the host and editor show",
          "[plugin][presets]") {
    juce::ScopedJuceInitialiser_GUI gui;
    pv::PluginProcessor proc;
    REQUIRE(proc.presets.currentIndex() == 0);
    const auto params = proc.currentParams();
    int changedFromDefault = 0;
    for (const auto& spec : pv::kParamSpecs) {
        CAPTURE(spec.key);
        auto* parameter = proc.state.getParameter(std::string(spec.key));
        REQUIRE(parameter != nullptr);
        const float shown = parameter->convertFrom0to1(parameter->getValue());
        CHECK(params[spec.id] == Catch::Approx(shown).margin(1e-3f));
        if (std::abs(shown - spec.def) > 1e-3f)
            ++changedFromDefault;
    }
    CHECK(changedFromDefault > 0);
}

TEST_CASE("Prism Vein undo: nudges coalesce, a drawn curve is one step, a session load clears history",
          "[plugin][history]") {
    juce::ScopedJuceInitialiser_GUI gui;
    pv::PluginProcessor proc;
    pv::PluginModel model(proc);
    const float color0 = model.get(pv::ParamId::color);

    // A burst of wheel nudges on one knob is one undo step; a drag (begin) after it is another.
    for (int i = 1; i <= 4; ++i) {
        model.beginNudge(pv::ParamId::color);
        model.set(pv::ParamId::color, color0 - 0.05f * static_cast<float>(i));
        model.end(pv::ParamId::color);
    }
    model.begin(pv::ParamId::tame);
    model.set(pv::ParamId::tame, 0.11f);
    model.end(pv::ParamId::tame);
    model.undo();
    CHECK(model.get(pv::ParamId::tame) != Catch::Approx(0.11f).margin(1e-3f));
    CHECK(model.get(pv::ParamId::color) == Catch::Approx(color0 - 0.2f).margin(1e-3f));
    model.undo();
    CHECK(model.get(pv::ParamId::color) == Catch::Approx(color0).margin(1e-3f));

    // Drawing on a built-in lane shape writes the curve and flips the shape to Custom in one step.
    const auto shapeId = pv::laneParam(2, pv::LaneField::shape);
    const auto before = model.laneCurve(2);
    const float shape0 = model.get(shapeId);
    REQUIRE(static_cast<int>(shape0 + 0.5f) != static_cast<int>(pv::LaneShape::custom));
    model.setCustomLaneCurve(2, hba::dsp::curves::square());
    CHECK(static_cast<int>(model.get(shapeId) + 0.5f) == static_cast<int>(pv::LaneShape::custom));
    CHECK(model.laneCurve(2) == hba::dsp::curves::square());
    model.undo();
    CHECK(model.get(shapeId) == Catch::Approx(shape0));
    CHECK(model.laneCurve(2) == before);

    model.redo();
    REQUIRE(model.canUndo());
    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK_FALSE(model.canUndo());
    CHECK_FALSE(model.canRedo());
}
