// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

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

TEST_CASE("Valence processor loads all 72 factory presets with finite bounded stereo audio", "[plugin]") {
    ensureJuce();
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);

    const auto entries = proc.presets.entries();
    REQUIRE(entries.size() >= 72);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;

    for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
        proc.presets.load(i);

        midi.clear();
        midi.addEvent(juce::MidiMessage::noteOn(1, 48, 0.9f), 0);
        midi.addEvent(juce::MidiMessage::noteOn(1, 55, 0.85f), 0);
        midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.85f), 0);

        bool finite = true;
        float maxPeak = 0.0f;
        for (int blk = 0; blk < 28; ++blk) {
            audio.clear();
            proc.processBlock(audio, midi);
            midi.clear();
            maxPeak = std::max(maxPeak, peakAndFinite(audio, finite));
        }

        INFO("Preset " << i << ": " << entries[static_cast<std::size_t>(i)].name << " peak=" << maxPeak);
        CHECK(finite);
        CHECK(maxPeak > 0.02f);
        CHECK(maxPeak <= 1.15f);

        midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
        audio.clear();
        proc.processBlock(audio, midi);
    }
}

TEST_CASE("Valence state round-trip, Undo/Redo, and A/B history persist", "[plugin]") {
    ensureJuce();
    vl::PluginProcessor proc;
    proc.prepareToPlay(48000.0, 256);
    vl::PluginModel model(proc);

    const float origHz = model.get(vl::ParamId::cutoff1);
    model.begin(vl::ParamId::cutoff1);
    model.set(vl::ParamId::cutoff1, 5400.0f);
    model.end(vl::ParamId::cutoff1);
    REQUIRE(model.get(vl::ParamId::cutoff1) == Catch::Approx(5400.0f).margin(10.0f));
    REQUIRE(model.canUndo());

    model.undo();
    CHECK(model.get(vl::ParamId::cutoff1) == Catch::Approx(origHz).margin(10.0f));
    REQUIRE(model.canRedo());

    model.redo();
    CHECK(model.get(vl::ParamId::cutoff1) == Catch::Approx(5400.0f).margin(10.0f));

    // A/B compare
    model.toggleAB();
    CHECK(model.isSlotB());
    model.begin(vl::ParamId::drive);
    model.set(vl::ParamId::drive, 0.88f);
    model.end(vl::ParamId::drive);
    model.toggleAB();
    CHECK_FALSE(model.isSlotB());

    // Wheel nudges on one control coalesce into a single undo step; XY pair drag is a single undo step
    const float preNudge = model.get(vl::ParamId::res1);
    for (int k = 1; k <= 5; ++k) {
        model.beginNudge(vl::ParamId::res1);
        model.set(vl::ParamId::res1, 0.1f * static_cast<float>(k));
        model.end(vl::ParamId::res1);
    }
    model.undo();
    CHECK(model.get(vl::ParamId::res1) == Catch::Approx(preNudge).margin(0.02f));

    // Custom LFO curve & ModMatrix round-trip through processor state XML
    hba::dsp::Curve custom{};
    hba::dsp::addPoint(custom, {0.0f, 0.77f, 0.0f, hba::dsp::Segment::hold});
    hba::dsp::addPoint(custom, {0.5f, -0.66f, 0.0f, hba::dsp::Segment::line});
    model.setCustomLfoCurveSingleStep(0, custom);

    const vl::ModSlot testSlot{vl::ModSource::velocity, vl::ModDest::drive, 0.62f};
    model.beginMatrixEdit();
    model.setModSlot(2, testSlot);

    // State round-trip
    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    vl::PluginProcessor restored;
    restored.prepareToPlay(48000.0, 256);
    restored.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored.currentParams()[vl::ParamId::cutoff1] == Catch::Approx(5400.0f).margin(10.0f));
    CHECK(restored.curves.get(0) == custom);
    CHECK(restored.modMatrix()[2].source == testSlot.source);
    CHECK(restored.modMatrix()[2].dest == testSlot.dest);
    CHECK(restored.modMatrix()[2].amount == Catch::Approx(testSlot.amount).margin(0.005f));
}

TEST_CASE("Valence renders a mono host block beyond prepared size", "[plugin][oversized]") {
    ensureJuce();
    vl::PluginProcessor proc;
    auto layout = proc.getBusesLayout();
    layout.outputBuses.set(0, juce::AudioChannelSet::mono());
    REQUIRE(proc.setBusesLayout(layout));
    proc.prepareToPlay(48000.0, 64);

    juce::AudioBuffer<float> audio(1, 8192);
    audio.clear();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.9f), 2048);
    midi.addEvent(juce::MidiMessage::noteOff(1, 60), 7000);
    proc.processBlock(audio, midi);
    CHECK(audio.getMagnitude(2048, 4096) > 0.005f);
}
