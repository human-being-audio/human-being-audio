// SPDX-License-Identifier: GPL-3.0-or-later
// MIDI learn on each product's processor (hba/host/midi_learn.h), built by hba_product_tests against its plug-in: a
// control learns a controller, which moves it as host automation would; the session keeps what was learned, presets
// do not touch it, and an older session loads with nothing learned.
#include <hba/host/midi_learn.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
using hba::core::MidiLearn;

std::unique_ptr<juce::AudioProcessor> plugin() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    REQUIRE(processor != nullptr);
    processor->prepareToPlay(48000.0, 512);
    return processor;
}

hba::host::MidiLearn& learnOf(juce::AudioProcessor& processor) {
    auto* host = dynamic_cast<hba::host::MidiLearnHost*>(&processor);
    INFO("The processor has no MIDI learn. Derive it from hba::host::MidiLearnHost and keep an hba::host::MidiLearn "
         "after `state`; call its process(midi) in processBlock (and processBlockBypassed) before the parameters are "
         "read, save(tree) in getStateInformation and restore(tree) in setStateInformation; return its table from the "
         "PluginModel's midiLearn() (hba/host/midi_learn.h).");
    REQUIRE(host != nullptr);
    return host->midiLearn();
}

// One block with these controllers in it, on channel 1.
void play(juce::AudioProcessor& processor, const std::vector<std::pair<int, int>>& controllers) {
    juce::AudioBuffer<float> buffer(
        std::max(1, std::max(processor.getTotalNumInputChannels(), processor.getTotalNumOutputChannels())), 512);
    buffer.clear();
    juce::MidiBuffer midi;
    int at = 0;
    for (const auto& [cc, value] : controllers)
        midi.addEvent(juce::MidiMessage::controllerEvent(1, cc, value), at++);
    processor.processBlock(buffer, midi);
}

// What the parameter holds once moved to `normalised`: its own steps, as a host's automation would land.
float landed(const juce::AudioProcessorParameter& parameter, float normalised) {
    if (const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(&parameter))
        return ranged->convertTo0to1(ranged->convertFrom0to1(normalised));
    return normalised;
}

// The first parameter a controller may move whose value a controller at `value` would change.
int movable(juce::AudioProcessor& processor, const MidiLearn& table, int value) {
    const auto& parameters = processor.getParameters();
    for (int i = 0; i < table.paramCount(); ++i) {
        if (table.key(i).empty())
            continue;
        const auto& p = *parameters[i];
        if (std::abs(landed(p, static_cast<float>(value) / 127.0f) - p.getValue()) > 1.0e-3f)
            return i;
    }
    return MidiLearn::kNone;
}

int freeController(const MidiLearn& table) {
    for (int cc = 20; cc < 120; ++cc)
        if (table.learnable(cc))
            return cc;
    return MidiLearn::kNone;
}

struct Heard final : juce::AudioProcessorListener {
    void audioProcessorParameterChanged(juce::AudioProcessor*, int index, float value) override {
        changes.emplace_back(index, value);
    }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
    std::vector<std::pair<int, float>> changes;
};
} // namespace

TEST_CASE("A control learns a controller, which then moves its parameter as host automation does", "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& table = learnOf(*processor).table();
    REQUIRE(table.paramCount() == processor->getParameters().size());
    const int cc = freeController(table);
    REQUIRE(cc != MidiLearn::kNone);
    const int param = movable(*processor, table, 100);
    INFO("no parameter a controller may move");
    REQUIRE(param != MidiLearn::kNone);
    auto& parameter = *processor->getParameters()[param];
    INFO("parameter " << table.key(param) << ", CC " << cc);

    table.arm(param);
    REQUIRE(table.armed() == param);
    Heard heard;
    processor->addListener(&heard);
    play(*processor, {{cc, 100}});
    processor->removeListener(&heard);
    CHECK(table.armed() == MidiLearn::kNone);
    CHECK(table.paramOf(cc) == param);
    CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 100.0f / 127.0f)).margin(1.0e-4));
    // The host hears it as it hears automation: through the processor's listeners.
    const bool told = std::any_of(heard.changes.begin(), heard.changes.end(),
                                  [param](const auto& change) { return change.first == param; });
    CHECK(told);
    play(*processor, {{cc, 0}});
    CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 0.0f)).margin(1.0e-4));

    // Forgotten, the controller moves nothing.
    table.forget(param);
    play(*processor, {{cc, 127}});
    CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 0.0f)).margin(1.0e-4));
    CHECK(table.save().empty());
}

TEST_CASE("Controllers the product plays, and the reserved ones, are never learned, and the editor can say why",
          "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& table = learnOf(*processor).table();
    const int param = movable(*processor, table, 100);
    REQUIRE(param != MidiLearn::kNone);
    table.arm(param);
    for (int cc = 0; cc < MidiLearn::kControllers; ++cc) {
        if (table.learnable(cc))
            continue;
        INFO("CC " << cc);
        CHECK_FALSE(table.whyNot(cc).empty());
        if (cc == 121 || cc == 123 || cc < 120) {
            play(*processor, {{cc, 100}});
            CHECK(table.armed() == param); // still waiting for one it may take
            CHECK(table.paramOf(cc) == MidiLearn::kNone);
            CHECK(table.report().refused);
        }
    }
    for (const int cc : {0, 6, 32, 38, 96, 101, 120, 121, 127})
        CHECK_FALSE(table.learnable(cc));
}

TEST_CASE("The session keeps what was learned; presets leave it, and an older session learned nothing",
          "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& table = learnOf(*processor).table();
    const int cc = freeController(table);
    const int param = movable(*processor, table, 100);
    REQUIRE(param != MidiLearn::kNone);
    table.arm(param);
    play(*processor, {{cc, 100}});
    REQUIRE(table.paramOf(cc) == param);

    // A preset (the host's program list) changes the sound, not the controllers.
    const int programs = processor->getNumPrograms();
    processor->setCurrentProgram(programs - 1);
    CHECK(table.paramOf(cc) == param);
    play(*processor, {{cc, 0}});
    auto& parameter = *processor->getParameters()[param];
    CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 0.0f)).margin(1.0e-4));

    juce::MemoryBlock session;
    processor->getStateInformation(session);
    const auto restored = plugin();
    auto& restoredTable = learnOf(*restored).table();
    restored->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    CHECK(restoredTable.paramOf(cc) == param);
    CHECK(restoredTable.armed() == MidiLearn::kNone);
    auto& restoredParameter = *restored->getParameters()[param];
    play(*restored, {{cc, 127}});
    CHECK(restoredParameter.getValue() == Catch::Approx(landed(restoredParameter, 1.0f)).margin(1.0e-4));

    // The same session from before MIDI learn: nothing learned, even over an instance that had learned something.
    const auto xml = juce::AudioProcessor::getXmlFromBinary(session.getData(), static_cast<int>(session.getSize()));
    REQUIRE(xml != nullptr);
    REQUIRE(xml->hasAttribute(hba::host::kMidiLearnProperty.toString()));
    xml->removeAttribute(hba::host::kMidiLearnProperty.toString());
    juce::MemoryBlock older;
    juce::AudioProcessor::copyXmlToBinary(*xml, older);
    restored->setStateInformation(older.getData(), static_cast<int>(older.getSize()));
    CHECK(restoredTable.save().empty());
    CHECK(restoredTable.paramOf(cc) == MidiLearn::kNone);
}
