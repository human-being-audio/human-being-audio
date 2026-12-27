// SPDX-License-Identifier: GPL-3.0-or-later
// MIDI learn on each product's processor (hba/host/midi_learn.h), built by hba_product_tests against its plug-in: a
// control learns a controller without moving, each later message moves it to one of its own steps within the block,
// and the host hears of it on the message thread, never from inside the block: one gesture per burst, and nothing when
// nothing moved. The session keeps what was learned, presets do not touch it, and an older session loads with nothing
// learned.
#include <hba/core/modulation.h>
#include <hba/host/message_thread.h>
#include <hba/host/midi_learn.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
using hba::core::MidiLearn;

bool inBlock = false;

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

// One block with these controllers in it, on channel 1; `bypassed` as a host plays a bypassed plug-in.
void play(juce::AudioProcessor& processor, const std::vector<std::pair<int, int>>& controllers, bool bypassed = false) {
    juce::AudioBuffer<float> buffer(
        std::max(1, std::max(processor.getTotalNumInputChannels(), processor.getTotalNumOutputChannels())), 512);
    buffer.clear();
    juce::MidiBuffer midi;
    int at = 0;
    for (const auto& [cc, value] : controllers)
        midi.addEvent(juce::MidiMessage::controllerEvent(1, cc, value), at++);
    inBlock = true;
    if (bypassed)
        processor.processBlockBypassed(buffer, midi);
    else
        processor.processBlock(buffer, midi);
    inBlock = false;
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
        if (!table.learnableParam(i))
            continue;
        const auto& p = *parameters[i];
        if (std::abs(landed(p, static_cast<float>(value) / 127.0f) - p.getValue()) > 1.0e-3f)
            return i;
    }
    return MidiLearn::kNone;
}

// The first parameter of this kind with at least `minSteps` steps a controller may move, or kNone.
template <typename Kind> int firstLearnable(juce::AudioProcessor& processor, const MidiLearn& table, int minSteps) {
    const auto& parameters = processor.getParameters();
    for (int i = 0; i < table.paramCount(); ++i)
        if (dynamic_cast<const Kind*>(parameters[i]) != nullptr && table.learnableParam(i) &&
            parameters[i]->getNumSteps() >= minSteps)
            return i;
    return MidiLearn::kNone;
}

int freeController(const MidiLearn& table, int after = 19) {
    for (int cc = after + 1; cc < 120; ++cc)
        if (table.learnable(cc))
            return cc;
    return MidiLearn::kNone;
}

// What the processor's listeners (the host's wrapper among them) were told: 'b' a gesture's begin, 'c' a value, 'e' its
// end; and how many of those came from inside a block.
struct Heard final : juce::AudioProcessorListener {
    void audioProcessorParameterChanged(juce::AudioProcessor*, int index, float value) override {
        hear('c', index, value);
    }
    std::function<void(int)> onBegin;
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int index) override {
        hear('b', index, 0);
        if (onBegin)
            onBegin(index);
    }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int index) override { hear('e', index, 0); }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}

    void hear(char kind, int index, float value) {
        events.push_back({kind, index, value});
        if (inBlock)
            ++fromBlock;
    }
    std::vector<float> of(int param) const {
        std::vector<float> values;
        for (const auto& e : events)
            if (e.index == param && e.kind == 'c')
                values.push_back(e.value);
        return values;
    }
    std::string sequence(int param) const {
        std::string kinds;
        for (const auto& e : events)
            if (e.index == param)
                kinds += e.kind;
        return kinds;
    }

    struct Event {
        char kind;
        int index;
        float value;
    };
    std::vector<Event> events;
    int fromBlock = 0;
};

// Learns `cc` for `param` from a message at 0, which leaves the parameter where it was.
void learn(juce::AudioProcessor& processor, MidiLearn& table, int param, int cc) {
    table.arm(param);
    REQUIRE(table.armed() == param);
    play(processor, {{cc, 0}});
    REQUIRE(table.paramOf(cc) == param);
}
} // namespace

TEST_CASE("A control learns a controller without moving; each later message moves it within the block, and the host "
          "hears of it on the message thread",
          "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& learning = learnOf(*processor);
    auto& table = learning.table();
    REQUIRE(table.paramCount() == processor->getParameters().size());
    const int cc = freeController(table);
    REQUIRE(cc != MidiLearn::kNone);
    // One a message at 0 would move: a host sending 0 on stop must not slam it to its minimum while it learns.
    const int param = movable(*processor, table, 0);
    INFO("no parameter a controller may move");
    REQUIRE(param != MidiLearn::kNone);
    auto& parameter = *processor->getParameters()[param];
    INFO("parameter " << table.key(param) << ", CC " << cc);
    const float before = parameter.getValue();

    table.arm(param);
    REQUIRE(table.armed() == param);
    Heard heard;
    processor->addListener(&heard);
    play(*processor, {{cc, 0}});
    CHECK(table.armed() == MidiLearn::kNone);
    CHECK(table.paramOf(cc) == param);
    CHECK(parameter.getValue() == before);
    hba::host::runMessageThread();
    CHECK(heard.sequence(param).empty());

    // The engine hears the move in the block that carries it; the host hears of it once the message thread has run.
    play(*processor, {{cc, 0}});
    CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 0.0f)).margin(1.0e-4));
    CHECK(heard.sequence(param).empty());
    hba::host::runMessageThread();
    CHECK(heard.sequence(param) == "bce");
    CHECK(heard.of(param) == std::vector<float>{parameter.getValue()});
    play(*processor, {{cc, 127}});
    CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 1.0f)).margin(1.0e-4));
    // Bypassed, it still moves.
    play(*processor, {{cc, 0}}, true);
    CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 0.0f)).margin(1.0e-4));
    learning.tellHost();
    processor->removeListener(&heard);
    CHECK(heard.fromBlock == 0);

    // Forgotten, the controller moves nothing.
    table.forget(param);
    play(*processor, {{cc, 127}});
    CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 0.0f)).margin(1.0e-4));
    CHECK(table.save().empty());
}

TEST_CASE("A burst of moves reaches the host as one gesture, never from inside a block, and nothing is sent when no "
          "learned controller moved",
          "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& learning = learnOf(*processor);
    auto& table = learning.table();
    const int cc = freeController(table);
    const int other = freeController(table, cc);
    REQUIRE(other != MidiLearn::kNone);
    const int param = movable(*processor, table, 127);
    REQUIRE(param != MidiLearn::kNone);
    auto& parameter = *processor->getParameters()[param];
    INFO("parameter " << table.key(param) << ", CC " << cc);
    learn(*processor, table, param, cc);

    Heard heard;
    processor->addListener(&heard);
    for (const int value : {10, 40, 90, 127})
        play(*processor, {{cc, value}});
    CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 1.0f)).margin(1.0e-4));
    CHECK(heard.events.empty());
    learning.tellHost();
    CHECK(heard.sequence(param) == "bce");
    CHECK(heard.of(param) == std::vector<float>{parameter.getValue()});
    learning.tellHost();
    CHECK(heard.sequence(param) == "bce");

    // At the value it holds, a learned controller moves nothing; one not learned moves nothing either.
    heard.events.clear();
    play(*processor, {{cc, 127}});
    play(*processor, {{other, 64}});
    play(*processor, {});
    learning.tellHost();
    processor->removeListener(&heard);
    CHECK(heard.events.empty());
    CHECK(heard.fromBlock == 0);
}

TEST_CASE("A learned toggle flips at the midpoint, and the host is told only when it flips", "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& learning = learnOf(*processor);
    auto& table = learning.table();
    const int param = firstLearnable<juce::AudioParameterBool>(*processor, table, 2);
    if (param == MidiLearn::kNone) {
        WARN("no toggle a controller may move");
        return;
    }
    const int cc = freeController(table);
    auto& parameter = *processor->getParameters()[param];
    INFO("toggle " << table.key(param) << ", CC " << cc);
    learn(*processor, table, param, cc);
    play(*processor, {{cc, 0}});
    learning.tellHost();
    REQUIRE(parameter.getValue() == 0.0f);

    Heard heard;
    processor->addListener(&heard);
    for (const int value : {0, 63, 64, 127, 100, 63, 0}) {
        play(*processor, {{cc, value}});
        learning.tellHost();
    }
    processor->removeListener(&heard);
    CHECK(heard.of(param) == std::vector<float>{1.0f, 0.0f});
    CHECK(heard.sequence(param) == "bcebce");
    CHECK(parameter.getValue() == 0.0f);
}

TEST_CASE("A learned choice sweeps its options, landing on each, and the host is told once per option",
          "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& learning = learnOf(*processor);
    auto& table = learning.table();
    const int param = firstLearnable<juce::AudioParameterChoice>(*processor, table, 3);
    if (param == MidiLearn::kNone) {
        WARN("no choice of three or more options a controller may move");
        return;
    }
    const int cc = freeController(table);
    auto& parameter = *processor->getParameters()[param];
    const int steps = parameter.getNumSteps();
    INFO("choice " << table.key(param) << " of " << steps << " options, CC " << cc);
    learn(*processor, table, param, cc);
    play(*processor, {{cc, 0}});
    learning.tellHost();
    REQUIRE(parameter.getValue() == 0.0f);

    Heard heard;
    processor->addListener(&heard);
    for (int value = 0; value < 128; ++value) {
        play(*processor, {{cc, value}});
        learning.tellHost();
    }
    processor->removeListener(&heard);
    const auto told = heard.of(param);
    CHECK(static_cast<int>(told.size()) == steps - 1);
    for (const float value : told) {
        const float step = value * static_cast<float>(steps - 1);
        CHECK(step == Catch::Approx(std::round(step)).margin(1.0e-4));
    }
    CHECK(std::is_sorted(told.begin(), told.end()));
    CHECK(parameter.getValue() == 1.0f);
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
    // A host's sustain-off on stop is no hand on a controller: the control keeps waiting.
    play(*processor, {{64, 0}});
    CHECK(table.armed() == param);
    CHECK(table.paramOf(64) == MidiLearn::kNone);
}

TEST_CASE("The session keeps what was learned; presets leave it, and an older session learned nothing",
          "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& table = learnOf(*processor).table();
    const int cc = freeController(table);
    const int param = movable(*processor, table, 0);
    REQUIRE(param != MidiLearn::kNone);
    learn(*processor, table, param, cc);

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

TEST_CASE("A session loaded on a host's own thread is saved back as it was before the message thread runs",
          "[midi-learn][session]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto source = plugin();
    auto& learned = learnOf(*source);
    const int cc = freeController(learned.table());
    const int param = movable(*source, learned.table(), 0);
    REQUIRE(param != MidiLearn::kNone);
    learn(*source, learned.table(), param, cc);
    learned.table().setWheelMode(MidiLearn::WheelMode::off);
    learned.depths.assign(0, 7, "Wheel to pitch", 0.25f);
    juce::MemoryBlock session;
    source->getStateInformation(session);

    // Over an instance with assignments of its own, which must not be saved into the session it was given.
    const auto processor = plugin();
    auto& own = learnOf(*processor);
    learn(*processor, own.table(), param, freeController(own.table(), cc));
    juce::MemoryBlock saved;
    std::thread([&] {
        processor->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
        processor->getStateInformation(saved);
    }).join();

    const auto reopened = plugin();
    reopened->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    auto& kept = learnOf(*reopened);
    CHECK(kept.table().save() == learned.table().save());
    CHECK(kept.table().wheelMode() == MidiLearn::WheelMode::off);
    CHECK(kept.depths.target(0) == 7);
}

TEST_CASE("A session saved or loaded before the host hears of a move keeps the value that plays, or its own",
          "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& table = learnOf(*processor).table();
    const int cc = freeController(table);
    const int param = movable(*processor, table, 127);
    REQUIRE(param != MidiLearn::kNone);
    auto& parameter = *processor->getParameters()[param];
    INFO("parameter " << table.key(param) << ", CC " << cc);
    learn(*processor, table, param, cc);
    const float before = parameter.getValue();
    juce::MemoryBlock earlier;
    processor->getStateInformation(earlier);

    // Saved before the timer runs: the value the controller set, not APVTS's copy from before it.
    play(*processor, {{cc, 127}});
    REQUIRE(parameter.getValue() == Catch::Approx(landed(parameter, 1.0f)).margin(1.0e-4));
    juce::MemoryBlock moved;
    processor->getStateInformation(moved);
    const auto other = plugin();
    other->setStateInformation(moved.getData(), static_cast<int>(moved.getSize()));
    CHECK(other->getParameters()[param]->getValue() == Catch::Approx(parameter.getValue()).margin(1.0e-4));

    // Loaded before the timer runs: the session's own value, though it equals APVTS's copy from before the move.
    processor->setStateInformation(earlier.getData(), static_cast<int>(earlier.getSize()));
    CHECK(parameter.getValue() == Catch::Approx(before).margin(1.0e-4));
}

TEST_CASE("A host saving from gesture begin recalls the playing controller value", "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& bridge = learnOf(*processor);
    auto& table = bridge.table();
    const int cc = freeController(table);
    const int param = movable(*processor, table, 127);
    REQUIRE(param != MidiLearn::kNone);
    learn(*processor, table, param, cc);
    auto& parameter = *processor->getParameters()[param];
    const float original = parameter.getValue();
    juce::MemoryBlock earlier;
    processor->getStateInformation(earlier);
    play(*processor, {{cc, 127}});
    const float played = parameter.getValue();
    REQUIRE(played != original);
    Heard heard;
    SECTION("restore discards a pending move without reporting a new edit") {
        processor->addListener(&heard);
        processor->setStateInformation(earlier.getData(), static_cast<int>(earlier.getSize()));
        bridge.tellHost();
        processor->removeListener(&heard);
        CHECK(parameter.getValue() == Catch::Approx(original).margin(1.0e-4));
        CHECK(heard.sequence(param).empty());
    }
    SECTION("restore from gesture begin supersedes the claimed move") {
        heard.onBegin = [&](int index) {
            if (index == param)
                processor->setStateInformation(earlier.getData(), static_cast<int>(earlier.getSize()));
        };
        processor->addListener(&heard);
        bridge.tellHost();
        processor->removeListener(&heard);
        CHECK(parameter.getValue() == Catch::Approx(original).margin(1.0e-4));
        CHECK(heard.sequence(param) == "be");
    }
    SECTION("save before, during and after notification") {
        juce::MemoryBlock before, during, after;
        processor->getStateInformation(before);
        heard.onBegin = [&](int index) {
            if (index == param)
                processor->getStateInformation(during);
        };
        processor->addListener(&heard);
        bridge.tellHost();
        processor->removeListener(&heard);
        processor->getStateInformation(after);
        for (const auto* saved : {&before, &during, &after}) {
            REQUIRE(saved->getSize() > 0);
            const auto other = plugin();
            other->setStateInformation(saved->getData(), static_cast<int>(saved->getSize()));
            CHECK(other->getParameters()[param]->getValue() == Catch::Approx(played).margin(1.0e-4));
        }
    }
    SECTION("a second move during delivery survives for the next gesture") {
        heard.onBegin = [&](int index) {
            if (index == param)
                play(*processor, {{cc, 0}});
        };
        processor->addListener(&heard);
        bridge.tellHost();
        heard.onBegin = {};
        bridge.tellHost();
        processor->removeListener(&heard);
        CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 0)).margin(1.0e-4));
        CHECK(heard.sequence(param) == "bcebce");
    }
}

TEST_CASE("The mod wheel plays one target at its event offset, returning to the automated base at rest",
          "[midi-learn][wheel]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& learning = learnOf(*processor);
    auto& table = learning.table();
    using Mode = MidiLearn::WheelMode;
    REQUIRE(table.wheelMode() == Mode::automatic);
    enum class Source { off, wheel, other, count };
    std::array<hba::core::ModRoute<Source, int>, 1> routes{};
    routes[0].source = Source::off;
    routes[0].amount = 0;
    juce::MidiBuffer midi;
    const auto full = juce::MidiMessage::controllerEvent(1, 1, 127);
    const auto reset = juce::MidiMessage::controllerEvent(1, 121, 0);
    midi.addEvent(full, 128);
    learning.process(midi);
    float macro = 0.3f;
    auto block = learning.wheel(macro, routes, Source::wheel);
    CHECK(macro == 0.3f);
    CHECK(block.consume(full));
    CHECK(macro == 1.0f);
    CHECK(block.patch() == 0.0f);
    midi.clear();
    learning.process(midi);
    // A route added while the wheel is up takes over without another CC.
    routes[0].amount = -0.25f;
    for (const bool via : {false, true}) {
        routes[0].source = via ? Source::other : Source::wheel;
        routes[0].via = via ? Source::wheel : Source::off;
        float base = 0.2f;
        auto patch = learning.wheel(base, routes, Source::wheel);
        CHECK(patch.patch() == 1.0f);
        CHECK_FALSE(patch.consume(full));
        CHECK(base == 0.2f);
    }
    table.setWheelMode(Mode::macro);
    float automated = 0.25f;
    auto exclusive = learning.wheel(automated, routes, Source::wheel);
    CHECK(exclusive.patch() == 0.0f);
    CHECK(automated == 1.0f);
    CHECK(exclusive.consume(juce::MidiMessage::controllerEvent(1, 1, 64)));
    CHECK(automated == Catch::Approx(0.25f + 0.75f * 64.0f / 127.0f));
    CHECK_FALSE(exclusive.consume(reset));
    CHECK(automated == 0.25f);
    table.setWheelMode(Mode::off);
    auto disabled = learning.wheel(automated, routes, Source::wheel);
    CHECK(disabled.consume(full));
    CHECK(disabled.patch() == 0.0f);
    CHECK(automated == 0.25f);
    table.setWheelMode(Mode::patch);
    routes[0].amount = 0.0f;
    learning.process(midi, true);
    auto master = learning.wheel(automated, routes, Source::wheel);
    CHECK(master.consume(juce::MidiMessage::controllerEvent(2, 1, 0)));
    CHECK_FALSE(master.consume(juce::MidiMessage::controllerEvent(2, 121, 0)));
    CHECK(master.patch() == 1.0f);
    CHECK_FALSE(master.consume(reset));
    CHECK(master.patch() == 0.0f);
}

TEST_CASE("An export plays the wheel on the target it plays live", "[midi-learn][wheel]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& learning = learnOf(*processor);
    enum class Source { off, wheel, count };
    std::array<hba::core::ModRoute<Source, int>, 1> routes{};
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
    learning.process(midi);
    learning.process({});
    float played = 0.25f, exported = 0.25f;
    learning.wheel(played, routes, Source::wheel);
    CHECK(learning.exportWheel(exported) == 0.0f);
    CHECK(exported == 1.0f);

    routes[0].source = Source::wheel;
    played = exported = 0.25f;
    learning.wheel(played, routes, Source::wheel);
    CHECK(learning.exportWheel(exported) == 1.0f);
    CHECK(exported == 0.25f);

    learning.resetWheel();
    CHECK(learning.exportWheel(exported) == 0.0f);
    CHECK(exported == 0.25f);
}

TEST_CASE("CC1 is exclusive, leaves host automation intact and recalls its target without the held value",
          "[midi-learn][wheel]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& learning = learnOf(*processor);
    auto& table = learning.table();
    const auto macro = table.indexOf("macro1");
    REQUIRE(macro >= 0);
    auto& parameter = *processor->getParameters()[macro];
    parameter.setValueNotifyingHost(0.25f);
    const float base = parameter.getValue();
    CHECK_FALSE(table.assign(1, macro));
    table.setWheelMode(MidiLearn::WheelMode::macro);
    Heard heard;
    processor->addListener(&heard);
    play(*processor, {{1, 127}});
    CHECK(table.macroWheel() == 1.0f);
    learning.tellHost();
    CHECK(heard.sequence(macro).empty());
    CHECK(parameter.getValue() == base);
    processor->removeListener(&heard);
    juce::MemoryBlock saved;
    processor->getStateInformation(saved);
    table.setWheelMode(MidiLearn::WheelMode::off);
    processor->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    play(*processor, {});
    CHECK(table.wheelMode() == MidiLearn::WheelMode::macro);
    CHECK(table.macroWheel() == 0.0f);
    CHECK(parameter.getValue() == Catch::Approx(base));
    play(*processor, {{1, 127}});
    play(*processor, {{121, 0}}, true);
    play(*processor, {});
    CHECK(table.macroWheel() == 0.0f);
}

TEST_CASE("Route Depth holds its target across session recall and cannot jump to a replacement route",
          "[automation][depth]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& slots = learnOf(*processor).depths;
    const auto& parameters = processor->getParameters();
    const int first = parameters.size() - hba::core::kDepthSlots;
    REQUIRE(first >= 8);
    for (int index = 0; index < hba::core::kDepthSlots; ++index) {
        const auto* parameter = dynamic_cast<juce::RangedAudioParameter*>(parameters[first + index]);
        REQUIRE(parameter);
        CHECK(parameter->getParameterID() == hba::host::depthId(index));
        CHECK(parameter->isAutomatable());
        CHECK(parameter->convertFrom0to1(0.0f) == -1.0f);
        CHECK(parameter->convertFrom0to1(1.0f) == 1.0f);
    }
    enum class Source { off, wheel, macro, count };
    using Routes = std::array<hba::core::ModRoute<Source, int>, 1>;
    struct Store {
        Routes patch{};
        bool changed = true;
        bool pull(Routes& out) {
            if (!changed)
                return false;
            out = patch;
            changed = false;
            return true;
        }
    } store;
    store.patch[0].source = Source::wheel;
    store.patch[0].dest = 271;
    store.patch[0].amount = 0.25f;
    const auto key = hba::core::depthTarget(0, store.patch[0]);
    slots.assign(0, key, "Wheel to pitch", 0.25f);
    slots.assign(1, key, "Duplicate", 0.5f);
    CHECK(slots.target(1) == 0);
    Routes audio{};
    REQUIRE(slots.pull(store, audio));
    CHECK(audio[0].amount == 0.25f);
    CHECK_FALSE(slots.pull(store, audio));
    parameters[first]->setValueNotifyingHost(0.125f);
    REQUIRE(slots.pull(store, audio));
    CHECK(audio[0].amount == -0.75f);
    juce::MemoryBlock session;
    processor->getStateInformation(session);
    const auto restored = plugin();
    restored->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    auto& loaded = learnOf(*restored).depths;
    REQUIRE(loaded.target(0) == key);
    CHECK(loaded.label(0) == "Wheel to pitch");
    CHECK(loaded.amount(0) == -0.75f);
    store.changed = true;
    store.patch[0].via = Source::macro;
    REQUIRE(loaded.pull(store, audio));
    CHECK(audio[0].amount == 0.25f);
    store.changed = true;
    store.patch[0].via = Source::off;
    REQUIRE(loaded.pull(store, audio));
    CHECK(audio[0].amount == -0.75f);
    loaded.assign(0, 0, {}, 0.0f);
    REQUIRE(loaded.pull(store, audio));
    CHECK(audio[0].amount == 0.25f);
}

TEST_CASE("Learned faders pick up after automation and encoders accumulate within one block", "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& learning = learnOf(*processor);
    auto& table = learning.table();
    const int macro = table.indexOf("macro1");
    REQUIRE(macro >= 0);
    auto& parameter = *processor->getParameters()[macro];
    parameter.setValueNotifyingHost(0.5f);
    const int cc = freeController(table);
    REQUIRE(table.assign(cc, macro, MidiLearn::Mode::pickup));
    play(*processor, {{cc, 0}, {cc, 30}});
    CHECK(parameter.getValue() == Catch::Approx(0.5f));
    play(*processor, {{cc, 70}, {cc, 80}});
    CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 80.0f / 127.0f)));
    parameter.setValueNotifyingHost(0.25f);
    play(*processor, {{cc, 75}});
    CHECK(parameter.getValue() == Catch::Approx(0.25f));
    table.setMode(cc, MidiLearn::Mode::twosComplement);
    play(*processor, {{cc, 1}, {cc, 4}, {cc, 127}});
    CHECK(parameter.getValue() == Catch::Approx(landed(parameter, 0.25f + 4.0f / 127.0f)).margin(0.00001f));
    juce::MemoryBlock saved;
    processor->getStateInformation(saved);
    table.forget(macro);
    processor->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(table.modeOf(cc) == MidiLearn::Mode::twosComplement);
    CHECK(table.paramOf(cc) == macro);
}

TEST_CASE("A learned whole-number control steps by one with an encoder and follows a pickup fader", "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& table = learnOf(*processor).table();
    // A row of the product's table whose values are whole numbers, few enough that a controller can reach each.
    const auto whole = [&](int index) {
        const auto* p = dynamic_cast<const juce::AudioParameterFloat*>(processor->getParameters()[index]);
        if (p == nullptr || p->range.end - p->range.start < 2.0f || p->range.end - p->range.start > 64.0f)
            return false;
        for (int i = 1; i < 32; ++i)
            if (const float value = p->convertFrom0to1(static_cast<float>(i) / 32.7f); value != std::round(value))
                return false;
        return true;
    };
    int param = MidiLearn::kNone;
    for (int i = 0; i < table.paramCount() && param == MidiLearn::kNone; ++i)
        if (table.learnableParam(i) && whole(i))
            param = i;
    if (param == MidiLearn::kNone)
        SKIP("no whole-number control a controller may move");
    auto& parameter = dynamic_cast<juce::RangedAudioParameter&>(*processor->getParameters()[param]);
    const auto range = parameter.getNormalisableRange();
    const auto now = [&] { return parameter.convertFrom0to1(parameter.getValue()); };
    const int cc = freeController(table);
    INFO("control " << table.key(param) << ", " << range.start << " to " << range.end);

    REQUIRE(table.assign(cc, param, MidiLearn::Mode::twosComplement));
    parameter.setValueNotifyingHost(0.0f);
    play(*processor, {{cc, 1}});
    CHECK(now() == range.start + 1.0f);
    play(*processor, {{cc, 1}});
    CHECK(now() == range.start + 2.0f);
    play(*processor, {{cc, 127}});
    CHECK(now() == range.start + 1.0f);

    // Down from the top and part of the way back up, in single steps of the fader: always on the value nearest it.
    table.setMode(cc, MidiLearn::Mode::pickup);
    parameter.setValueNotifyingHost(1.0f);
    std::string lost;
    for (int step = 0; step <= 160; ++step) {
        const int value = step <= 100 ? 127 - step : step - 73;
        play(*processor, {{cc, value}});
        if (const float nearest =
                range.start + std::round(static_cast<float>(value) / 127.0f * (range.end - range.start));
            now() != nearest)
            lost += " " + std::to_string(value);
    }
    INFO("fader positions the control did not follow:" << lost);
    CHECK(lost.empty());
}

TEST_CASE("Every whole-number control climbs its whole range with an encoder and a pickup fader, however it is skewed",
          "[midi-learn]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    auto& table = learnOf(*processor).table();
    const int cc = freeController(table);
    std::string stuck;
    int checked = 0;
    for (int param = 0; param < table.paramCount(); ++param) {
        auto* parameter = dynamic_cast<juce::AudioParameterFloat*>(processor->getParameters()[param]);
        if (parameter == nullptr || !table.learnableParam(param) ||
            parameter->range.end - parameter->range.start < 2.0f)
            continue;
        bool whole = true;
        for (int i = 1; i < 64 && whole; ++i) {
            const float value = parameter->convertFrom0to1(static_cast<float>(i) / 64.7f);
            whole = value == std::round(value);
        }
        if (!whole)
            continue;
        ++checked;
        const auto now = [&] { return parameter->get(); };
        const auto name = std::string(table.key(param));

        REQUIRE(table.assign(cc, param, MidiLearn::Mode::twosComplement));
        parameter->setValueNotifyingHost(0.0f);
        for (int tick = 0; tick < 127; ++tick) {
            const float before = now();
            play(*processor, {{cc, 1}});
            if (before < parameter->range.end && !(now() >= before + 1.0f)) {
                stuck += "\n  " + name + ": an encoder turned up stays at " + std::to_string(before);
                break;
            }
        }
        for (int tick = 0; tick < 127; ++tick) {
            const float before = now();
            play(*processor, {{cc, 127}});
            if (before > parameter->range.start && !(now() <= before - 1.0f)) {
                stuck += "\n  " + name + ": an encoder turned down stays at " + std::to_string(before);
                break;
            }
        }

        table.setMode(cc, MidiLearn::Mode::pickup);
        parameter->setValueNotifyingHost(0.0f);
        for (int value = 0; value < 128; ++value) {
            play(*processor, {{cc, value}});
            if (const float under = parameter->convertFrom0to1(static_cast<float>(value) / 127.0f); now() != under) {
                stuck += "\n  " + name + ": a pickup fader at " + std::to_string(value) + " leaves it at " +
                         std::to_string(now()) + ", not " + std::to_string(under);
                break;
            }
        }
        table.forget(param);
    }
    if (checked == 0)
        SKIP("no whole-number control a controller may move");
    INFO("controls a learned controller loses:" << stuck);
    CHECK(stuck.empty());
}
