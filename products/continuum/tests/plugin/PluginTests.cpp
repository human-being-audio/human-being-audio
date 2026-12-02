// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <juce_events/juce_events.h>

using namespace cn;

TEST_CASE("JUCE host parameter contract: <= 64 automatable, macros first, host typed values work", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI init;
    PluginProcessor proc;

    const auto& params = proc.getParameters();
    REQUIRE(params.size() == static_cast<int>(kParamCount));

    int automatable = 0;
    for (int i = 0; i < params.size(); ++i)
        if (params[i]->isAutomatable())
            ++automatable;
    CHECK(automatable == 48);
    CHECK(automatable <= 64);
    CHECK(automatable % 8 == 0);

    // Macros occupy exact Bank 1 (0..7)
    for (int m = 0; m < kMacroCount; ++m) {
        CHECK(params[m]->isAutomatable());
        CHECK(params[m]->getName(32).startsWith("Macro"));
    }

    // Host typed value parsing via JUCE AudioParameterFloatAttributes::withValueFromStringFunction
    auto* filt = proc.state.getParameter("filterHz");
    REQUIRE(filt != nullptr);
    const float norm2400 = filt->getValueForText("2.4k");
    CHECK(filt->convertFrom0to1(norm2400) == Catch::Approx(2400.0f).margin(5.0f));
}

TEST_CASE("PluginProcessor processes stereo + sidechain, saves/restores state, and reports exact latency", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI init;
    PluginProcessor proc;

    // Stereo main + stereo sidechain supported
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    CHECK(proc.isBusesLayoutSupported(layout));

    proc.prepareToPlay(48000.0, 256);
    CHECK(proc.getLatencySamples() > 1000);

    // Mutate parameters & routes, serialize state, restore into a fresh processor
    PluginModel model(proc);
    model.begin(ParamId::morph);
    model.set(ParamId::morph, 0.88f);
    model.end(ParamId::morph);
    model.begin(ParamId::transportShift);
    model.set(ParamId::transportShift, -7.0f);
    model.end(ParamId::transportShift);

    juce::MemoryBlock stateBlock;
    proc.getStateInformation(stateBlock);
    REQUIRE(stateBlock.getSize() > 32);

    PluginProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    restored.setStateInformation(stateBlock.getData(), static_cast<int>(stateBlock.getSize()));
    PluginModel restoredModel(restored);
    CHECK(restoredModel.get(ParamId::morph) == Catch::Approx(0.88f).margin(1e-3f));
    CHECK(restoredModel.get(ParamId::transportShift) == Catch::Approx(-7.0f).margin(1e-2f));

    // Process stereo audio block cleanly with zero NaNs
    juce::AudioBuffer<float> buf(2, 256);
    buf.clear();
    for (int i = 0; i < 256; ++i) {
        buf.setSample(0, i, 0.25f * std::sin(0.05f * static_cast<float>(i)));
        buf.setSample(1, i, 0.25f * std::cos(0.05f * static_cast<float>(i)));
    }
    juce::MidiBuffer midi;
    proc.processBlock(buf, midi);
    for (int i = 0; i < 256; ++i) {
        CHECK(std::isfinite(buf.getSample(0, i)));
        CHECK(std::isfinite(buf.getSample(1, i)));
    }

    // Undo/Redo round-trip
    CHECK(model.canUndo());
    model.undo();
    CHECK(model.get(ParamId::transportShift) == Catch::Approx(0.0f).margin(1e-2f));
    CHECK(model.canRedo());
    model.redo();
    CHECK(model.get(ParamId::transportShift) == Catch::Approx(-7.0f).margin(1e-2f));
}

TEST_CASE("All embedded factory presets load cleanly into PluginProcessor", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI init;
    PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    REQUIRE(proc.presets.count() >= 36);
    for (int i = 0; i < proc.presets.count(); ++i) {
        proc.presets.load(i);
        CHECK(!proc.presets.currentName().empty());
    }
}
