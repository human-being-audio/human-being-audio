// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginEditor.h"
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/recall_fixture.h>
#include <hba/host/render_quality_probe.h>

#include <cmath>
#include <cstring>
#include <memory>
#include <numbers>
#include <set>
#include <string>

using namespace pv;
using Catch::Approx;

namespace {
juce::RangedAudioParameter& parameter(PluginProcessor& proc, ParamId id) {
    auto* p = proc.state.getParameter(juce::String(std::string(spec(id).key)));
    REQUIRE(p != nullptr);
    return *p;
}

float real(PluginProcessor& proc, ParamId id) {
    auto& p = parameter(proc, id);
    return p.convertFrom0to1(p.getValue());
}

int choice(PluginProcessor& proc, ParamId id) { return static_cast<int>(std::lround(real(proc, id))); }

void fill(juce::AudioBuffer<float>& buffer, double hz, double rate, int offset) {
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int s = 0; s < buffer.getNumSamples(); ++s)
            buffer.setSample(ch, s,
                             static_cast<float>(0.35 * std::sin(2.0 * std::numbers::pi * hz * (offset + s) / rate)));
}

bool finite(const juce::AudioBuffer<float>& buffer) {
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        for (int s = 0; s < buffer.getNumSamples(); ++s)
            if (!std::isfinite(buffer.getSample(ch, s)))
                return false;
    return true;
}

ModRoute route(ModSource source, ParamId dest, float amount) { return makeRoute(source, dest, amount); }
} // namespace

TEST_CASE("The 100 factory presets load in ten categories and every one plays finite audio with MIDI",
          "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    REQUIRE(proc->presets.all().size() == 100);
    REQUIRE(proc->getNumPrograms() == 100);
    CHECK(proc->getProgramName(52).toStdString() == "MPE Vowel Relay");
    CHECK(proc->getProgramName(53).toStdString() == "Jungle Carillon");
    CHECK(proc->getProgramName(99).toStdString() == "Ash Wednesday");
    proc->setCurrentProgram(99);
    CHECK(proc->macroNames().front() == "Embers");
    proc->setCurrentProgram(53);
    CHECK(proc->macroNames().front() == "Clapper");
    std::set<std::string> categories;
    for (const auto& entry : proc->presets.all())
        categories.insert(entry.category);
    CHECK(categories == std::set<std::string>(kPresetCategories.begin(), kPresetCategories.end()));

    proc->prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;
    for (int i = 0; i < static_cast<int>(proc->presets.all().size()); ++i) {
        CAPTURE(i);
        proc->presets.load(i);
        for (int block = 0; block < 24; ++block) {
            fill(buffer, 110.0, 48000.0, block * 256);
            midi.clear();
            if (block == 1) {
                midi.addEvent(juce::MidiMessage::noteOn(1, 53, 0.85f), 0);
                midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.85f), 0);
                midi.addEvent(juce::MidiMessage::noteOn(1, 63, 0.85f), 3);
                midi.addEvent(juce::MidiMessage::pitchWheel(1, 12288), 16);
                midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 96), 24);
                midi.addEvent(juce::MidiMessage::channelPressureChange(1, 80), 40);
            }
            proc->processBlock(buffer, midi);
            REQUIRE(finite(buffer));
        }
    }
}

TEST_CASE("Prism Vein takes mono or stereo in to the same out, or mono to stereo, with an optional sidechain",
          "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    juce::AudioProcessor::BusesLayout stereo;
    stereo.inputBuses.add(juce::AudioChannelSet::stereo());
    stereo.inputBuses.add(juce::AudioChannelSet::stereo());
    stereo.outputBuses.add(juce::AudioChannelSet::stereo());
    CHECK(proc->isBusesLayoutSupported(stereo));
    juce::AudioProcessor::BusesLayout mono;
    mono.inputBuses.add(juce::AudioChannelSet::mono());
    mono.inputBuses.add(juce::AudioChannelSet::disabled());
    mono.outputBuses.add(juce::AudioChannelSet::mono());
    CHECK(proc->isBusesLayoutSupported(mono));
    juce::AudioProcessor::BusesLayout widening;
    widening.inputBuses.add(juce::AudioChannelSet::mono());
    widening.outputBuses.add(juce::AudioChannelSet::stereo());
    CHECK(proc->isBusesLayoutSupported(widening));
}

TEST_CASE("Prism Vein reports the spectral latency, or the grit's alone at zero latency", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    CHECK(proc->getLatencySamples() == spectralFftSize(48000.0) + Engine::gritLatencySamples(2));
    parameter(*proc, ParamId::latencyMode).setValueNotifyingHost(1.0f);
    proc->prepareToPlay(48000.0, 256);
    CHECK(proc->getLatencySamples() == Engine::gritLatencySamples(2));
    // Freeze rings for ever: the host is told so.
    parameter(*proc, ParamId::freeze).setValueNotifyingHost(1.0f);
    CHECK(std::isinf(proc->getTailLengthSeconds()));
}

TEST_CASE("Prism Vein host bypass nulls against dry audio delayed by the reported latency", "[plugin][bypass]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    auto& latencyMode = parameter(*proc, ParamId::latencyMode);
    for (double rate : {44100.0, 96000.0}) {
        for (float mode : {0.0f, 1.0f}) { // spectral, zero
            latencyMode.setValueNotifyingHost(mode);
            proc->prepareToPlay(rate, 64);
            const int latency = proc->getLatencySamples();
            CHECK(latency == (mode < 0.5f ? spectralFftSize(rate) : 0) + Engine::gritLatencySamples(2));
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> active(2, 64);
            active.clear();
            active.setSample(0, 63, 0.7f);
            active.setSample(1, 63, -0.4f);
            proc->processBlock(active, midi);
            juce::AudioBuffer<float> bypass(2, latency + 64);
            bypass.clear();
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.8f), 8);
            proc->processBlockBypassed(bypass, midi);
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

TEST_CASE("Prism Vein renders a host block beyond the prepared size, mono and stereo", "[plugin][oversized]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> stereo(2, 8192);
    fill(stereo, 220.0, 48000.0, 0);
    proc->processBlock(stereo, midi);
    CHECK(finite(stereo));
    CHECK(stereo.getMagnitude(0, 8192) > 0.001f);
    juce::AudioProcessor::BusesLayout mono;
    mono.inputBuses.add(juce::AudioChannelSet::mono());
    mono.inputBuses.add(juce::AudioChannelSet::disabled());
    mono.outputBuses.add(juce::AudioChannelSet::mono());
    REQUIRE(proc->setBusesLayout(mono));
    proc->prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> single(1, 5000);
    fill(single, 220.0, 48000.0, 0);
    proc->processBlock(single, midi);
    CHECK(finite(single));
}

TEST_CASE("A fresh Prism Vein instance's engine reads the factory preset the host and editor show",
          "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    REQUIRE(proc->presets.currentIndex() == 0);
    const auto params = proc->currentParams();
    int changedFromDefault = 0;
    for (const auto& s : kParamSpecs) {
        CAPTURE(s.key);
        const float shown = real(*proc, s.id);
        CHECK(params[s.id] == Approx(shown).margin(1e-3f));
        if (std::abs(shown - s.def) > 1e-3f)
            ++changedFromDefault;
    }
    CHECK(changedFromDefault > 0);
}

TEST_CASE("The host sees the macros first, musical controls, and reads typed values", "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    const auto& parameters = proc->getParameters();
    REQUIRE(parameters.size() == kParamCount + hba::core::kDepthSlots);
    int automatable = 0;
    for (auto* p : parameters)
        automatable += p->isAutomatable() ? 1 : 0;
    CHECK(automatable == pv::kAutomatableCount + hba::core::kDepthSlots);
    // A host's typed entry reads the way the editor's fields do.
    const auto typed = [&](ParamId id, const char* text) {
        auto& p = parameter(*proc, id);
        return p.convertFrom0to1(p.getValueForText(text));
    };
    CHECK(typed(ParamId::color, "62%") == Approx(0.62f).margin(1e-4f));
    CHECK(typed(ParamId::shift, "-7 st") == Approx(-7.0f).margin(1e-3f));
    CHECK(typed(ParamId::decay, "2.5 s") == Approx(2500.0f).margin(1.0f));
    CHECK(typed(ParamId::tilt, "-3 dB/oct") == Approx(-3.0f).margin(1e-3f));
    CHECK(typed(ParamId::subLockHz, "90 Hz") == Approx(90.0f).margin(0.1f));
    CHECK(typed(ParamId::vowel, "O") == Approx(3.0f).margin(1e-3f));
    CHECK(typed(ParamId::mod1Speed, "x2") == Approx(2.0f).margin(1e-3f));
    auto& color = parameter(*proc, ParamId::color);
    CHECK(color.getText(color.convertTo0to1(0.62f), 32) == "62%");
}

TEST_CASE("State round-trips parameters, chords, routes, macro names and curves", "[plugin][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    PluginModel model(*proc);
    model.set(ParamId::color, 0.41f);
    model.set(ParamId::engine, static_cast<float>(EngineMode::comb));
    model.setChord(2, makeChord(2, {0, 4, 7, 11}));
    model.setModRoute(30, route(ModSource::random, ParamId::spin, -0.5f));
    model.setMacroName(4, "Snap");
    model.setModCurve(1, hba::dsp::curves::square());
    parameter(*proc, ParamId::latencyMode).setValueNotifyingHost(1.0f);

    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    auto restored = std::make_unique<PluginProcessor>();
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(real(*restored, ParamId::color) == Approx(0.41f).margin(1e-4f));
    CHECK(real(*restored, ParamId::engine) == Approx(static_cast<float>(EngineMode::comb)));
    CHECK(real(*restored, ParamId::latencyMode) == Approx(1.0f));
    CHECK(restored->chords.get()[2] == makeChord(2, {0, 4, 7, 11}));
    CHECK(restored->routes()[30] == route(ModSource::random, ParamId::spin, -0.5f));
    CHECK(restored->macroNames()[4] == "Snap");
    CHECK(restored->curves.get(1) == hba::dsp::curves::square());
    restored->prepareToPlay(48000.0, 256);
    CHECK(restored->getLatencySamples() == Engine::gritLatencySamples(2));
}

TEST_CASE("A session starts from the defaults: what it does not carry reads as a new instance has it",
          "[plugin][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    PluginModel model(*proc);
    model.set(ParamId::tame, 0.9f);
    model.setChord(0, makeChord(0, {0, 3, 7}));

    // A session that carries only Color.
    juce::ValueTree session(proc->state.state.getType());
    session.setProperty(PluginProcessor::kStateVersionId, PluginProcessor::kStateVersion, nullptr);
    juce::ValueTree color("PARAM");
    color.setProperty("id", "color", nullptr);
    color.setProperty("value", 0.33f, nullptr);
    session.appendChild(color, nullptr);
    juce::MemoryBlock blob;
    juce::AudioProcessor::copyXmlToBinary(*session.createXml(), blob);
    proc->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(real(*proc, ParamId::color) == Approx(0.33f).margin(1e-4f));
    CHECK(real(*proc, ParamId::tame) == Approx(spec(ParamId::tame).def).margin(1e-4f));
    CHECK(proc->chords.get() == defaultChords());
    CHECK(proc->routes() == defaultRoutes());
    CHECK(proc->macroNames() == defaultMacroNames());

    // A Prism Vein 1.0 session (no version) carries what still means what it meant: Color does, Decay does not.
    juce::ValueTree old(proc->state.state.getType());
    old.appendChild(color.createCopy(), nullptr);
    juce::ValueTree decay("PARAM");
    decay.setProperty("id", "decay", nullptr);
    decay.setProperty("value", 0.44f, nullptr); // v1's Decay was a percentage; v2's is milliseconds
    old.appendChild(decay, nullptr);
    blob.reset();
    juce::AudioProcessor::copyXmlToBinary(*old.createXml(), blob);
    proc->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(real(*proc, ParamId::color) == Approx(0.33f).margin(1e-4f));
    CHECK(real(*proc, ParamId::decay) == Approx(spec(ParamId::decay).def).margin(1e-2f));
    CHECK(proc->routes() == defaultRoutes());
}

TEST_CASE("A session Prism Vein 1.0 saved opens with its chord, its lanes as Motion and what has an equivalent",
          "[plugin][recall]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    hba::host::openFixture(*proc, hba::host::recallFixture("prism-vein-1.0.0.vststate"));

    CHECK(parameter(*proc, ParamId::color).getValue() == Approx(0.77f).margin(1e-6f));
    CHECK(parameter(*proc, ParamId::tame).getValue() == Approx(0.63f).margin(1e-6f));
    CHECK(real(*proc, ParamId::grit) == Approx(0.24f).margin(1e-6f));
    CHECK(real(*proc, ParamId::subLockHz) == Approx(105.0f).margin(1e-3f));
    CHECK(real(*proc, ParamId::partials) == Approx(10.0f).margin(1e-6f));
    CHECK(real(*proc, ParamId::shield) == Approx(0.58f).margin(1e-6f));
    CHECK(choice(*proc, ParamId::chordSource) == static_cast<int>(ChordSource::midiElseProgression));
    CHECK(choice(*proc, ParamId::engine) == static_cast<int>(EngineMode::lattice));
    // 1.0's Tilt 0.16 weighted harmonic h by h^(-0.58 + 0.76 * 0.16): that slope in dB per octave.
    CHECK(real(*proc, ParamId::tilt) == Approx(20.0 * std::log10(2.0) * (-0.58 + 0.76 * 0.16)).margin(1e-4));
    // No equivalent: today's own defaults, not 1.0's values read in other units.
    for (const auto id : {ParamId::decay, ParamId::damp, ParamId::morph, ParamId::width})
        CHECK(real(*proc, id) == Approx(spec(id).def).margin(1e-4f));

    // Its one chord, F m9's notes played from C up, is Chord 1, rooted where 1.0 voiced it.
    CHECK(proc->chords.get()[0] == pv::Chord{.root = 0, .mask = 425});

    // Lane 1 (Color, 1 bar, depth 25% at Motion 50%) is Mod 1; lane 2 (off, Shift) keeps its settings as Mod 2.
    CHECK(real(*proc, modParam(0, ModField::on)) == Approx(1.0f));
    CHECK(choice(*proc, modParam(0, ModField::rate)) == 5);
    CHECK(choice(*proc, modParam(0, ModField::feel)) == 0);
    CHECK(real(*proc, modParam(0, ModField::depth)) == Approx(0.125f).margin(1e-6f));
    CHECK(real(*proc, modParam(1, ModField::on)) == Approx(0.0f));
    CHECK(real(*proc, modParam(1, ModField::phase)) == Approx(90.0f).margin(1e-4f));
    CHECK(real(*proc, modParam(1, ModField::depth)) == Approx(0.15f).margin(1e-6f));
    const auto amountTo = [&](ModSource source, ParamId param) {
        for (const auto& route : proc->routes())
            if (route.source == source && Matrix::kDests[static_cast<std::size_t>(route.dest)].param == param)
                return static_cast<double>(route.amount);
        return 0.0;
    };
    const auto reach = [](ParamId param) {
        return Matrix::kDests[static_cast<std::size_t>(Matrix::kDestIndex[static_cast<std::size_t>(param)])].reach;
    };
    CHECK(amountTo(ModSource::mod1, ParamId::color) == Approx(0.5 / reach(ParamId::color)).margin(1e-6));
    CHECK(amountTo(ModSource::mod2, ParamId::shift) == Approx(12.0 / reach(ParamId::shift)).margin(1e-6));
    CHECK(hba::host::savedParamsStartingWith(*proc, "lane").isEmpty());

    // The lanes' drawn curves are the Mods'.
    const auto saved = proc->state.copyState().getChildWithName("PrismVeinModCurves");
    CHECK(saved.getProperty("lane1Curve").toString().contains("smooth"));
}

TEST_CASE("The About page draws the logotype at the proportions of its SVG", "[plugin][about]") {
    const auto cfg = aboutConfig();
    const std::string svg(static_cast<const char*>(cfg.wordmarkData), cfg.wordmarkSize);
    const auto attribute = [&](const char* name) {
        const auto at = svg.find(std::string(" ") + name + "=\"");
        REQUIRE(at != std::string::npos);
        return std::stod(svg.substr(at + std::strlen(name) + 3));
    };
    INFO("aboutConfig() in PluginEditor.cpp passes kitAboutConfig the logotype's width / height; "
         "change it with brand/logo/prism-vein-logotype-on-dark.svg");
    CHECK(cfg.wordmarkWidth / cfg.wordmarkHeight == Approx(attribute("width") / attribute("height")).epsilon(1.0e-6));
}

// Writes the plug-in's blob for a new fixture (run by hand: pv_plugin_tests "[.fixture]"); the release fixture wraps
// it in the VST3 component-state XML.
TEST_CASE("Write the recall fixture's component state", "[.fixture]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    proc->presets.load(static_cast<int>(proc->presets.all().size()) - 1);
    parameter(*proc, ParamId::color).setValueNotifyingHost(0.77f);
    parameter(*proc, ParamId::tame).setValueNotifyingHost(0.63f);
    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    REQUIRE(juce::File::getCurrentWorkingDirectory()
                .getChildFile("prism-vein.component")
                .replaceWithData(blob.getData(), blob.getSize()));
}

TEST_CASE("Undo: nudges coalesce, a drag is a step, a session load clears history", "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    PluginModel model(*proc);
    const float color0 = model.get(ParamId::color);
    for (int i = 1; i <= 4; ++i) {
        model.beginNudge(ParamId::color);
        model.set(ParamId::color, color0 - 0.05f * static_cast<float>(i));
        model.end(ParamId::color);
    }
    model.begin(ParamId::tame);
    model.set(ParamId::tame, 0.11f);
    model.end(ParamId::tame);
    model.undo();
    CHECK(model.get(ParamId::tame) != Approx(0.11f).margin(1e-3f));
    CHECK(model.get(ParamId::color) == Approx(color0 - 0.2f).margin(1e-3f));
    model.undo();
    CHECK(model.get(ParamId::color) == Approx(color0).margin(1e-3f));
    model.redo();
    REQUIRE(model.canUndo());
    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    proc->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK_FALSE(model.canUndo());
    CHECK_FALSE(model.canRedo());
}

TEST_CASE("A matrix edit, a rename, a chord and a curve stroke are each one undo step", "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    PluginModel model(*proc);
    hba::kit::Model& kit = model;
    const ModRoutes routes0 = proc->routes();
    const Chords chords0 = model.chords();
    const auto curve0 = model.modCurve(1);
    const std::string name0 = model.macroName(0);

    model.beginMatrixEdit();
    model.setModRoute(30, route(ModSource::velocity, ParamId::color, 0.5f));
    model.setModRoute(31, route(ModSource::velocity, ParamId::decay, 0.2f));
    model.endMatrixEdit();
    model.setMacroName(0, "Glow");
    model.setChord(1, makeChord(9, {0, 3, 7, 10}));
    kit.beginCurveEdit();
    kit.playCurve(1);
    kit.setCurve(1, hba::dsp::curves::square());
    kit.setCurve(1, hba::dsp::curves::triangle());
    kit.endCurveEdit();
    CHECK(kit.curvePlayed(1));

    model.undo(); // the stroke, and the switch to the drawn curve with it
    CHECK_FALSE(kit.curvePlayed(1));
    CHECK(model.modCurve(1) == curve0);
    CHECK(model.chords()[1] == makeChord(9, {0, 3, 7, 10}));
    model.undo(); // the chord
    CHECK(model.chords() == chords0);
    CHECK(model.macroName(0) == "Glow");
    model.undo(); // the rename
    CHECK(model.macroName(0) == name0);
    CHECK(model.modRoute(31).dest == modDestFor(ParamId::decay));
    model.undo(); // both routes at once
    CHECK(proc->routes() == routes0);
    CHECK_FALSE(model.canUndo());
    model.beginMatrixEdit(); // an edit that changed nothing leaves no step
    model.endMatrixEdit();
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("A and B each hold their own chords and routes", "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    PluginModel model(*proc);
    const Chords a = model.chords();
    model.toggleAB();
    REQUIRE(model.isSlotB());
    model.setChord(0, makeChord(4, {0, 4, 7}));
    model.setModRoute(31, route(ModSource::wheel, ParamId::shimmer, 1.0f));
    model.toggleAB();
    CHECK_FALSE(model.isSlotB());
    CHECK(model.chords() == a);
    CHECK(model.modRoute(31) != route(ModSource::wheel, ParamId::shimmer, 1.0f));
    model.toggleAB();
    CHECK(model.chords()[0] == makeChord(4, {0, 4, 7}));
    CHECK(model.modRoute(31) == route(ModSource::wheel, ParamId::shimmer, 1.0f));
}

TEST_CASE("A macro routed to Color plays, and the engine reports it played", "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    proc->prepareToPlay(48000.0, 512);
    PluginModel model(*proc);
    ModRoutes none{};
    proc->setRoutes(none);
    model.setModRoute(0, route(macroSource(0), ParamId::color, 0.5f));
    model.set(ParamId::color, 0.2f);
    model.set(macroParam(0), 0.6f);
    juce::AudioBuffer<float> audio(2, 512);
    juce::MidiBuffer midi;
    for (int block = 0; block < 4; ++block) {
        fill(audio, 220.0, 48000.0, block * 512);
        proc->processBlock(audio, midi);
    }
    model.refreshVisuals();
    // Macro 1 at 0.6 through a half-amount route, scaled by Color's reach (pv/modulation.h).
    const auto expected =
        static_cast<float>(hba::core::applyModulation(modDestInfo(*modDestFor(ParamId::color)), 0.2, 0.6 * 0.5));
    REQUIRE(expected > 0.25f);
    CHECK(model.played(static_cast<int>(ParamId::color)) == Approx(expected).margin(1e-4f));
    CHECK(model.playedParams()[ParamId::color] == Approx(expected).margin(1e-4f));
}

TEST_CASE("A library print is drawn again when a route's second source changes", "[plugin][presets]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    PluginModel model(proc);
    std::uint64_t before = 0, after = 0;
    std::function<std::array<float, 24>()> job;
    REQUIRE(model.presetPrint(0, before, job));
    auto& presets = const_cast<std::vector<PresetData>&>(proc.presets.all()); // the processor's own, not const
    presets[0].routes[0].via = ModSource::macro2;
    REQUIRE(model.presetPrint(0, after, job));
    CHECK(after != before);
}

TEST_CASE("A held MIDI chord is captured into a slot as one undo step", "[plugin][history]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    PluginModel model(*proc);
    model.set(ParamId::chordSource, static_cast<float>(ChordSource::midiElseProgression));
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 50, 0.8f), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 53, 0.8f), 0);
    midi.addEvent(juce::MidiMessage::noteOn(1, 57, 0.8f), 0);
    fill(audio, 220.0, 48000.0, 0);
    proc->processBlock(audio, midi);
    model.refreshVisuals();
    const Chords before = model.chords();
    REQUIRE(model.captureHeldChord(3));
    CHECK(model.chords()[3].root == 2);
    CHECK(model.chords()[3].mask == makeChord(2, {0, 3, 7}).mask);
    model.undo();
    CHECK(model.chords() == before);
}

TEST_CASE("A handle's value stored through the routes plays at the target, with a macro on it", "[plugin][host]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    PluginModel model(*proc);
    proc->setRoutes(ModRoutes{});
    model.setModRoute(0, route(macroSource(0), ParamId::decay, 0.6f));
    model.setModRoute(1, route(macroSource(0), ParamId::shift, 0.25f));
    model.set(macroParam(0), 0.5f);
    for (const double target : {400.0, 2000.0, 5000.0}) {
        model.set(ParamId::decay, model.throughRoutes(ParamId::decay, target));
        CAPTURE(target, model.get(ParamId::decay));
        CHECK(model.get(ParamId::decay) != Approx(static_cast<float>(target)).epsilon(0.01));
        CHECK(model.restParams()[ParamId::decay] == Approx(static_cast<float>(target)).epsilon(1e-3));
    }
    for (const double target : {-5.0, 0.0, 7.0}) {
        model.set(ParamId::shift, model.throughRoutes(ParamId::shift, target));
        CAPTURE(target, model.get(ParamId::shift));
        CHECK(model.restParams()[ParamId::shift] == Approx(static_cast<float>(target)).margin(1e-3));
    }
}

TEST_CASE("A bypassed Prism Vein meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    PluginModel model(*proc);
    const auto db = [](float linear) { return linear > 1.0e-5f ? 20.0f * std::log10(linear) : -100.0f; };
    const auto take = hba::host::meterBypassed(*proc, [&](float) {
        model.refreshVisuals();
        const auto& v = model.visuals();
        hba::host::MeterFrame shown;
        shown.inLeftDb = db(v.inPeakL);
        shown.inRightDb = db(v.inPeakR);
        shown.outLeftDb = db(v.peakL);
        shown.outRightDb = db(v.peakR);
        shown.gainReductionDb = v.gainReductionDb;
        shown.sounding = v.sounding;
        return shown;
    });
    REQUIRE(take.played.sounding);
    CHECK(take.faults() == "");
    const auto& rest = model.visuals();
    CHECK(rest.sampleRate == 48000.0f);
    CHECK(rest.voiceCount == 0);
    CHECK(rest.matchDb == 0.0f);
    for (const float cut : rest.tameDb)
        CHECK(cut == 0.0f);
}

TEST_CASE("Prism Vein on a mono track outputs stereo, with or without its sidechain", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    using Set = juce::AudioChannelSet;
    for (const auto& sidechain : {Set::disabled(), Set::mono(), Set::stereo()}) {
        INFO("sidechain " << sidechain.getDescription());
        auto proc = std::make_unique<PluginProcessor>();
        const auto take = hba::host::playMonoToStereo(*proc, sidechain);
        CHECK(take.auListsIt);
        REQUIRE(take.accepted);
        CHECK(take.outputChannels == 2);
        CHECK(take.finite);
        CHECK(take.rmsLeft > 1.0e-3);
        CHECK(take.rmsRight > 1.0e-3);
    }
}

TEST_CASE("Prism Vein bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // A high sine with the colour out and the grit full, nothing moving it: what is off the sine's harmonics is the
    // grit folding.
    hba::host::BounceSetup setup;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        for (const auto* id : {"color", "shimmer", "tame", "spin", "mod1On", "mod2On", "mod3On", "mod4On"})
            setParameter(p, id, 0.0f);
        setParameter(p, "grit", 1.0f);
        setParameter(p, "inputDb", 12.0f);
    };
    const auto make = [] { return std::make_unique<pv::PluginProcessor>(); };
    const auto found = hba::host::compareRenderQuality(make, setup, 2, setup.inputHz);
    INFO("folded partials: live 1x " << found.liveFoldDb << " dB, bounced 4x " << found.bounceFoldDb << " dB");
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

TEST_CASE("MPE follows the session across presets, unison bends and bypass", "[plugin][mpe]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    REQUIRE(proc->supportsMPE());
    REQUIRE_FALSE(proc->mpe.on());
    proc->mpe.set(true);
    proc->presets.load(3);
    REQUIRE(proc->mpe.on());
    juce::MemoryBlock state;
    proc->getStateInformation(state);
    proc->mpe.set(false);
    proc->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE(proc->mpe.on());
    proc->prepareToPlay(48000, 256);
    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(2, 60, 0.9f), 0);
    midi.addEvent(juce::MidiMessage::noteOn(3, 60, 0.8f), 10);
    midi.addEvent(juce::MidiMessage::pitchWheel(3, 10240), 44);
    midi.addEvent(juce::MidiMessage::channelPressureChange(3, 95), 56);
    midi.addEvent(juce::MidiMessage::controllerEvent(3, 74, 127), 86);
    for (int i = 0; i < 24; ++i) {
        fill(buffer, 330, 48000, i * 256);
        proc->processBlock(buffer, midi);
        REQUIRE(finite(buffer));
    }
    const auto t = proc->telemetry.read();
    REQUIRE(t.voiceCount == 2);
    REQUIRE(t.voiceHz[1] / t.voiceHz[0] == Approx(2.0).epsilon(0.01));
    proc->mpe.set(false);
    proc->processBlockBypassed(buffer, midi);
    proc->mpe.set(true);
    proc->processBlock(buffer, midi);
    REQUIRE_FALSE(proc->telemetry.read().midiChord);
}

TEST_CASE("The host leaves time for the lift and a latched pressure catch", "[plugin][mpe]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<PluginProcessor>();
    proc->prepareToPlay(48000, 256);
    parameter(*proc, ParamId::demo).setValueNotifyingHost(0.0f);
    parameter(*proc, ParamId::engine).setValueNotifyingHost(0.0f);
    parameter(*proc, ParamId::hold).setValueNotifyingHost(0.0f);
    const double ordinary = proc->getTailLengthSeconds();
    REQUIRE(std::isfinite(ordinary));
    proc->mpe.set(true);
    CHECK(proc->getTailLengthSeconds() >= ordinary + 0.36);
    parameter(*proc, ParamId::hold).setValueNotifyingHost(1.0f);
    CHECK(proc->getTailLengthSeconds() >= 1.5 * kFreezeT60Seconds);
    proc->mpe.set(false);
    CHECK(proc->getTailLengthSeconds() == ordinary);
}
