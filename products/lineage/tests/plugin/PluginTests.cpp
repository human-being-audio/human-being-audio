// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"
#include "../../ui/src/controls.h"
#include "PluginProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <hba/core/wav.h>

#include <cmath>
#include <vector>

namespace {
struct JuceGuard {
    JuceGuard() { juce::initialiseJuce_GUI(); }
    ~JuceGuard() { juce::shutdownJuce_GUI(); }
};

JuceGuard& ensureJuce() {
    static JuceGuard guard;
    return guard;
}

float peakAndFinite(const juce::AudioBuffer<float>& buf, bool& allFinite) {
    float peak = 0.0f;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch) {
        const float* p = buf.getReadPointer(ch);
        for (int i = 0; i < buf.getNumSamples(); ++i) {
            if (!std::isfinite(p[i]))
                allFinite = false;
            peak = std::max(peak, std::abs(p[i]));
        }
    }
    return peak;
}
} // namespace

TEST_CASE("Lineage processor loads all factory presets cleanly with finite bounded audio", "[plugin]") {
    ensureJuce();
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    const auto entries = proc.presets.entries();
    REQUIRE(entries.size() >= 20);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;

    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        proc.presets.load(i);
        REQUIRE(proc.printStore.waitForIdle(8000));

        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOn(1, 29, 0.92f), 0); // F1

        bool finite = true;
        float maxPeak = 0.0f;
        for (int blk = 0; blk < 24; ++blk) {
            audio.clear();
            proc.processBlock(audio, midi);
            midi.clear();
            maxPeak = std::max(maxPeak, peakAndFinite(audio, finite));
        }

        INFO("Preset " << i << ": " << entries[static_cast<std::size_t>(i)].name);
        CHECK(finite);
        CHECK(maxPeak > 0.05f);
        CHECK(maxPeak <= 1.15f);

        midi.addEvent(juce::MidiMessage::noteOff(1, 29), 0);
        audio.clear();
        proc.processBlock(audio, midi);
    }
}

TEST_CASE("A fresh Lineage instance's engine reads the factory preset the host and editor show", "[plugin][presets]") {
    ensureJuce();
    ln::PluginProcessor proc;
    REQUIRE(proc.presets.currentIndex() == 0);
    const auto params = proc.currentParams();
    int changedFromDefault = 0;
    for (std::size_t i = 0; i < ln::kParams.size(); ++i) {
        const auto& spec = ln::kParams[i];
        CAPTURE(spec.key);
        auto* parameter = proc.state.getParameter(std::string(spec.key));
        REQUIRE(parameter != nullptr);
        const float shown = parameter->convertFrom0to1(parameter->getValue());
        CHECK(params[static_cast<ln::ParamId>(i)] == Catch::Approx(shown).margin(1e-3f));
        if (std::abs(shown - spec.def) > 1e-3f)
            ++changedFromDefault;
    }
    CHECK(changedFromDefault > 0);
}

TEST_CASE("Lineage live PrintStore Gen-2 bake and Gen-3 stack publish lock-free", "[plugin]") {
    ensureJuce();
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    proc.triggerPrintSync(false);
    REQUIRE(proc.printStore.generation() == 2);
    REQUIRE(proc.printStore.state() == ln::ui::PrintState::ready);

    // Switch Gen Mix to 100% and play note
    if (auto* p = proc.state.getParameter("genMix"))
        p->setValueNotifyingHost(1.0f);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 31, 0.9f), 0); // G1

    bool finite = true;
    float peak = 0.0f;
    for (int blk = 0; blk < 16; ++blk) {
        audio.clear();
        proc.processBlock(audio, midi);
        midi.clear();
        peak = std::max(peak, peakAndFinite(audio, finite));
    }
    CHECK(finite);
    CHECK(peak > 0.1f);
    CHECK(proc.telemetry.read().hasPrint);
    CHECK(proc.telemetry.read().generation == 2);

    // Stack Gen 3, then test non-destructive generation Step-Back!
    proc.triggerPrintSync(true);
    CHECK(proc.printStore.generation() == 3);
    REQUIRE(proc.printStore.canStepBack());

    REQUIRE(proc.printStore.stepBack());
    CHECK(proc.printStore.generation() == 2);
    CHECK_FALSE(proc.printStore.canStepBack());
}

TEST_CASE("Lineage state round-trip, Undo/Redo and A/B history persist", "[plugin]") {
    ensureJuce();
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    ln::PluginModel model(proc);

    const float origHz = model.get(ln::ParamId::filt1Hz);
    model.begin(ln::ParamId::filt1Hz);
    model.set(ln::ParamId::filt1Hz, 2400.0f);
    model.end(ln::ParamId::filt1Hz);
    REQUIRE(model.get(ln::ParamId::filt1Hz) == Catch::Approx(2400.0f).margin(5.0f));
    REQUIRE(model.canUndo());

    model.undo();
    CHECK(model.get(ln::ParamId::filt1Hz) == Catch::Approx(origHz).margin(5.0f));
    REQUIRE(model.canRedo());

    model.redo();
    CHECK(model.get(ln::ParamId::filt1Hz) == Catch::Approx(2400.0f).margin(5.0f));

    // A/B compare
    model.toggleAB();
    CHECK(model.isSlotB());
    model.begin(ln::ParamId::drive);
    model.set(ln::ParamId::drive, 0.85f);
    model.end(ln::ParamId::drive);
    model.toggleAB();
    CHECK_FALSE(model.isSlotB());

    // State round-trip
    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    ln::PluginProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored.currentParams()[ln::ParamId::filt1Hz] == Catch::Approx(2400.0f).margin(5.0f));
}

TEST_CASE("Lineage host session retains exact stacked PCM and clears former step-back history", "[plugin][recall]") {
    ensureJuce();
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000, 64);
    proc.triggerPrintSync(false);
    proc.triggerPrintSync(true);
    const auto expected = proc.printStore.copyBuffer();
    REQUIRE(expected.generation == 3);
    juce::MemoryBlock saved;
    proc.getStateInformation(saved);
    ln::PluginProcessor restored;
    restored.prepareToPlay(44100, 256);
    restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    REQUIRE(restored.printStore.waitForIdle());
    const auto actual = restored.printStore.copyBuffer();
    CHECK(actual.generation == expected.generation);
    CHECK(actual.length == expected.length);
    CHECK(actual.sampleRate == expected.sampleRate);
    CHECK(actual.rootMidiNote == expected.rootMidiNote);
    CHECK(actual.label == expected.label);
    CHECK(bool(actual.left == expected.left));
    CHECK(bool(actual.right == expected.right));
    CHECK_FALSE(restored.printStore.canStepBack());
    ln::PluginModel model(proc);
    model.toggleAB();
    proc.printStore.clear();
    model.toggleAB();
    CHECK(proc.printStore.generation() == 3);
    model.toggleAB();
    CHECK_FALSE(proc.printStore.hasPrint());
}

TEST_CASE("Lineage migrates legacy host print metadata", "[plugin][recall][legacy]") {
    ensureJuce();
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000, 64);
    auto legacy = proc.state.copyState();
    legacy.setProperty("LineagePrintGen", 2, nullptr);
    legacy.setProperty("LineagePrintRoot", 36, nullptr);
    const auto open = [&] {
        juce::MemoryBlock blob;
        juce::AudioProcessor::copyXmlToBinary(*legacy.createXml(), blob);
        proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    };
    const auto savedTree = [&] {
        juce::MemoryBlock blob;
        proc.getStateInformation(blob);
        return juce::ValueTree::fromXml(
            *juce::AudioProcessor::getXmlFromBinary(blob.getData(), static_cast<int>(blob.getSize())));
    };

    SECTION("an existing imported file becomes a self-contained print") {
        juce::TemporaryFile wav(".wav");
        std::array<float, 512> samples{};
        samples[96] = -0.5f;
        samples[145] = 0.25f;
        REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 2, 44100));
        ln::PluginProcessor reference;
        REQUIRE(reference.printStore.loadAudioFile(wav.getFile(), 48000));
        legacy.setProperty("LineagePrintFile", wav.getFile().getFullPathName(), nullptr);
        open();
        REQUIRE(proc.printStore.hasPrint());
        CHECK(bool(proc.printStore.snapshot().audio->left == reference.printStore.snapshot().audio->left));
        CHECK(bool(proc.printStore.snapshot().audio->right == reference.printStore.snapshot().audio->right));
        REQUIRE(wav.getFile().deleteFile());
        legacy = savedTree();
        REQUIRE(legacy.getChildWithName("Print").isValid());
        CHECK_FALSE(legacy.hasProperty("LineagePrintFile"));
        open();
        CHECK(bool(proc.printStore.snapshot().audio->left == reference.printStore.snapshot().audio->left));
    }
    SECTION("a generation-two bake uses the previous reader's recipe") {
        const double bpm = GENERATE(123.0, 172.0);
        if (bpm != 172.0)
            legacy.setProperty("LineagePrintBpm", bpm, nullptr);
        open();
        const auto expected = ln::Engine::renderPrint(proc.currentParams(), proc.curves.all(), 48000, bpm, 36);
        REQUIRE(proc.printStore.hasPrint());
        CHECK(proc.printStore.snapshot().audio->rootMidiNote == 36);
        CHECK(bool(proc.printStore.snapshot().audio->left == expected.left));
        CHECK(savedTree().getChildWithName("Print").isValid());
    }
    SECTION("missing imports and unavailable stacked audio remain recoverable") {
        juce::TemporaryFile missing(".wav");
        const bool imported = GENERATE(false, true);
        if (imported)
            legacy.setProperty("LineagePrintFile", missing.getFile().getFullPathName(), nullptr);
        else
            legacy.setProperty("LineagePrintGen", 3, nullptr);
        open();
        CHECK_FALSE(proc.printStore.hasPrint());
        CHECK(proc.printStore.label() != "Not printed");
        const auto saved = savedTree();
        CHECK(saved["LineagePrintGen"] == legacy["LineagePrintGen"]);
        CHECK(saved["LineagePrintFile"] == legacy["LineagePrintFile"]);
        ln::PluginModel model(proc);
        model.toggleAB();
        proc.printStore.clear();
        CHECK_FALSE(savedTree().hasProperty("LineagePrintGen"));
        model.toggleAB();
        CHECK(savedTree()["LineagePrintGen"] == legacy["LineagePrintGen"]);
        if (imported) {
            std::array<float, 256> samples{};
            samples[128] = 0.5f;
            REQUIRE(hba::core::writeWavFloat(missing.getFile().getFullPathName().toStdString(), samples, 2, 48000));
            legacy = savedTree();
            open();
            CHECK(proc.printStore.hasPrint());
            CHECK_FALSE(savedTree().hasProperty("LineagePrintFile"));
        }
    }
}

TEST_CASE("Lineage recalls imported stereo audio without the file and prints four full bars", "[plugin][recall]") {
    ensureJuce();
    ln::PluginProcessor source;
    juce::TemporaryFile wav(".wav");
    std::array<float, 512> samples{};
    samples[96] = -0.5f;
    samples[145] = 0.25f;
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 2, 44100));
    REQUIRE(source.printStore.loadAudioFile(wav.getFile(), 48000));
    juce::MemoryBlock state;
    source.getStateInformation(state);
    REQUIRE(wav.getFile().deleteFile());
    ln::PluginProcessor restored;
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    const auto actual = restored.printStore.copyBuffer();
    const auto expected = source.printStore.copyBuffer();
    CHECK(bool(actual.left == expected.left));
    CHECK(bool(actual.right == expected.right));
    CHECK(actual.label == expected.label);

    auto params = source.currentParams();
    params[ln::ParamId::printBars] = 2;
    source.printStore.renderSync(params, source.curves.all(), 48000, 120, 29, false);
    CHECK(source.printStore.copyBuffer().length == 384000);
}

TEST_CASE("lineage renders a mono host block beyond the prepared size", "[plugin][oversized]") {
    juce::ScopedJuceInitialiser_GUI gui;
    ln::PluginProcessor proc;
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

TEST_CASE("Lineage bounce keeps small pointer movements as clicks", "[plugin][gesture]") {
    ensureJuce();
    ln::PluginProcessor processor;
    ln::PluginModel model(processor);
    ln::ui::Context context(model);
    int clicks = 0, drags = 0;
    ln::ui::PillButton button(context, "Bounce WAV", [&] { ++clicks; });
    button.setBounds(0, 0, 100, 28);
    button.setOnDragOut([&] { ++drags; });
    visage::MouseEvent event{};
    event.position = {10, 10};
    button.mouseDown(event);
    event.position.x += 1;
    button.mouseDrag(event);
    button.mouseUp(event);
    CHECK(clicks == 1);
    CHECK(drags == 0);
    button.mouseDown(event);
    event.position.x += 12;
    button.mouseDrag(event);
    button.mouseUp(event);
    CHECK(clicks == 1);
    CHECK(drags == 1);
}

TEST_CASE("Lineage wheel nudges on one control coalesce into one undo step; drags stay separate", "[plugin][undo]") {
    ensureJuce();
    ln::PluginProcessor proc;
    ln::PluginModel model(proc);
    const float start = model.get(ln::ParamId::drive);

    for (int i = 1; i <= 5; ++i) {
        model.beginNudge(ln::ParamId::drive);
        model.set(ln::ParamId::drive, start + 0.02f * static_cast<float>(i));
        model.end(ln::ParamId::drive);
    }
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(ln::ParamId::drive) == Catch::Approx(start).margin(1.0e-4));
    CHECK_FALSE(model.canUndo());

    model.redo();
    for (int i = 1; i <= 2; ++i) {
        model.begin(ln::ParamId::drive);
        model.set(ln::ParamId::drive, 0.5f + 0.1f * static_cast<float>(i));
        model.end(ln::ParamId::drive);
    }
    model.undo();
    CHECK(model.get(ln::ParamId::drive) == Catch::Approx(0.6f).margin(1.0e-4));
}

TEST_CASE("Lineage drawing a lane curve sets Custom shape in one undo step", "[plugin][undo]") {
    ensureJuce();
    ln::PluginProcessor proc;
    ln::PluginModel model(proc);
    const auto shapeId = ln::laneParam(0, ln::LaneField::shape);
    const float shapeBefore = model.get(shapeId);
    REQUIRE(static_cast<ln::LaneShape>(static_cast<int>(shapeBefore + 0.5f)) != ln::LaneShape::custom);
    const auto curveBefore = model.laneCurve(0);

    auto curve = ln::curves::sine();
    curve.points[0].y = 0.9f;
    model.setCustomLaneCurve(0, curve);
    CHECK(static_cast<ln::LaneShape>(static_cast<int>(model.get(shapeId) + 0.5f)) == ln::LaneShape::custom);
    CHECK(model.laneCurve(0) == curve);

    model.undo();
    CHECK(model.get(shapeId) == Catch::Approx(shapeBefore));
    CHECK(model.laneCurve(0) == curveBefore);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Lineage audio load opens Gen Mix only when a file loads, as one undo step", "[plugin][undo]") {
    ensureJuce();
    ln::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    ln::PluginModel model(proc);
    model.begin(ln::ParamId::genMix);
    model.set(ln::ParamId::genMix, 0.0f);
    model.end(ln::ParamId::genMix);
    proc.history.clearHistory();
    proc.printStore.clear();

    // A file that does not load changes nothing and records nothing.
    CHECK_FALSE(model.loadAudioFile(
        juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("lineage-missing-file.wav")));
    CHECK(model.get(ln::ParamId::genMix) == Catch::Approx(0.0f));
    CHECK_FALSE(model.canUndo());

    juce::TemporaryFile wav(".wav");
    std::array<float, 1024> samples{};
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = 0.4f * std::sin(0.05f * static_cast<float>(i));
    REQUIRE(hba::core::writeWavFloat(wav.getFile().getFullPathName().toStdString(), samples, 2, 48000));
    REQUIRE(model.loadAudioFile(wav.getFile()));
    CHECK(proc.printStore.hasPrint());
    CHECK(model.get(ln::ParamId::genMix) == Catch::Approx(0.85f).margin(1.0e-4));

    model.undo();
    CHECK(model.get(ln::ParamId::genMix) == Catch::Approx(0.0f));
    CHECK_FALSE(proc.printStore.hasPrint());
    CHECK_FALSE(model.canUndo());
}
