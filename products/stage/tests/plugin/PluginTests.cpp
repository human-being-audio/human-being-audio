// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <hba/host/held_keys_probe.h>
#include "fake_screen.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <memory>
#include <numbers>
#include <vector>

namespace {
using st::ParamId, st::test::noScreen;

// Plays `seconds` of a tone into the sidechain (none at amplitude 0) and returns the scene controls as played.
std::array<float, st::kKnobCount> play(st::PluginProcessor& processor, double seconds, double hz = 0.0,
                                       double amplitude = 0.0, juce::MidiBuffer midi = {}) {
    juce::AudioBuffer<float> buffer(2, 256);
    long time = 0;
    for (long at = 0; at < static_cast<long>(seconds * 48000.0); at += 256) {
        for (int i = 0; i < 256; ++i, ++time)
            for (int ch = 0; ch < 2; ++ch)
                buffer.setSample(ch, i,
                                 static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * hz *
                                                                         static_cast<double>(time) / 48000.0)));
        processor.processBlock(buffer, midi);
        midi.clear();
    }
    std::array<float, st::kKnobCount> knobs{};
    for (int k = 0; k < st::kKnobCount; ++k)
        knobs[static_cast<std::size_t>(k)] =
            processor.telemetry.read().played[static_cast<std::size_t>(st::knobParam(k))];
    return knobs;
}

std::unique_ptr<st::PluginProcessor> make(bool sidechain) {
    auto processor = std::make_unique<st::PluginProcessor>(noScreen());
    if (sidechain)
        processor->enableAllBuses();
    processor->setRateAndBufferSizeDetails(48000.0, 256);
    processor->prepareToPlay(48000.0, 256);
    return processor;
}
} // namespace

TEST_CASE("The sidechain moves the scene's controls, and Stage itself stays silent", "[plugin][sound]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = make(true);
    CHECK(play(*processor, 0.6, 60.0, 0.8)[0] > 0.8f); // Init routes Low to Knob 1
    juce::AudioBuffer<float> buffer(2, 256);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 256; ++i)
            buffer.setSample(ch, i, 0.5f);
    juce::MidiBuffer midi;
    processor->processBlock(buffer, midi);
    CHECK(buffer.getMagnitude(0, 256) == 0.0f);
}

TEST_CASE("Stage makes no sound, so nothing rings on: its tail is none", "[plugin][tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    CHECK(st::PluginProcessor{noScreen()}.getTailLengthSeconds() == 0.0);
}

TEST_CASE("Without a sidechain nothing is heard, whatever is in the output's channels", "[plugin][sound]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = make(false);
    play(*processor, 0.3, 60.0, 0.8);
    CHECK(processor->telemetry.read().heard.frame == 0);
}

TEST_CASE("A host is told the first input is a sidechain, not the instrument's main input", "[plugin][formats]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    st::PluginProcessor processor(noScreen());
    REQUIRE(processor.getVST3ClientExtensions() != nullptr);
    CHECK_FALSE(processor.getVST3ClientExtensions()->getPluginHasMainInput());
}

TEST_CASE("Each new instance takes the lowest free layer, and gives it back", "[plugin][role]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto first = std::make_unique<st::PluginProcessor>(noScreen());
    const st::PluginProcessor second(noScreen());
    CHECK(first->role() == 1);
    CHECK(second.role() == 2);
    first.reset();
    const st::PluginProcessor third(noScreen());
    CHECK(third.role() == 1);
}

TEST_CASE("The layer an instance leaves is free for the next one, and one that two play is taken until both go",
          "[plugin][role]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const st::PluginProcessor picture(noScreen());
    st::PluginProcessor drums(noScreen());
    drums.setRole(st::kDrumsRole);
    auto third = std::make_unique<st::PluginProcessor>(noScreen());
    CHECK(third->role() == 2);

    juce::MemoryBlock session;
    drums.getStateInformation(session);
    third->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    CHECK(third->role() == st::kDrumsRole);
    CHECK(st::PluginProcessor{noScreen()}.role() == 2);

    third->setRole(1);
    third.reset();
    CHECK(st::PluginProcessor{noScreen()}.role() == 2);
    drums.setRole(2);
    CHECK(st::PluginProcessor{noScreen()}.role() == 3);
}

TEST_CASE("What a track plays comes back with the session, and no preset moves it", "[plugin][role][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    st::PluginProcessor drums(noScreen());
    drums.setRole(st::kDrumsRole);
    juce::MemoryBlock session;
    drums.getStateInformation(session);
    st::PluginProcessor opened(noScreen());
    opened.setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    CHECK(opened.role() == st::kDrumsRole);
    for (int i = 0; i < opened.getNumPrograms(); ++i) {
        opened.setCurrentProgram(i);
        CHECK(opened.role() == st::kDrumsRole);
    }
    opened.setRole(99);
    CHECK(opened.role() == st::kLastLayerRole);
}

TEST_CASE("A note moves Key's control from its own sample on", "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = make(false);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 84, 0.8f), 128);
    CHECK(play(*processor, 0.02, 0.0, 0.0, midi)[7] == Catch::Approx(0.75f).margin(0.01)); // Init routes Key to Knob 8
}

TEST_CASE("Bypassed, the editor is told Stage is at rest and the notes keep their place", "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = make(true);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 84, 0.8f), 0);
    play(*processor, 0.05, 60.0, 0.8, midi);
    CHECK(processor->telemetry.read().active);
    juce::AudioBuffer<float> buffer(2, 256);
    buffer.clear();
    midi.addEvent(juce::MidiMessage::noteOff(1, 84), 0);
    processor->processBlockBypassed(buffer, midi);
    CHECK_FALSE(processor->telemetry.read().active);
    midi.clear();
    processor->processBlock(buffer, midi);
    CHECK_FALSE(processor->telemetry.read().noteHeld);
}

TEST_CASE("The model reads and sets what the track plays", "[plugin][model]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const st::test::Screen screen;
    st::PluginProcessor processor(screen.file.getFile()); // the file is still empty: no Screen
    st::PluginModel model(processor);
    model.setTrackRole(3);
    CHECK(processor.role() == 3);
    CHECK(model.trackRole() == 3);
    model.refreshVisuals();
    CHECK_FALSE(model.visuals().connected);
    screen.announce();
    processor.setRateAndBufferSizeDetails(48000.0, 256);
    processor.prepareToPlay(48000.0, 256);
    REQUIRE(st::test::waitFor([&] {
        play(processor, 0.005);
        return processor.screenConnected();
    }));
    model.refreshVisuals();
    CHECK(model.visuals().connected);
}

TEST_CASE("A preset's fingerprint is its own", "[plugin][model]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    st::PluginProcessor processor(noScreen());
    const st::PluginModel model(processor);
    std::uint64_t first = 0, second = 0;
    std::function<std::array<float, 24>()> job, other;
    REQUIRE(model.presetPrint(0, first, job));
    REQUIRE(model.presetPrint(1, second, other));
    CHECK(first != second);
    CHECK(job() != other());
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<st::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] { return proc->telemetry.read().modPhase[0]; }) == "");
}
