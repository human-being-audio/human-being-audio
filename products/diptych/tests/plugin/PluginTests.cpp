// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "fake_model.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/host/held_keys_probe.h>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/preset_library.h>
#include <hba/kit/library.h>
#include <hba/host/render_quality_probe.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

namespace {
using Specs = std::remove_const_t<decltype(dp::kParams)>;
using Snapshotter = hba::host::ParameterSnapshotter<dp::Params, decltype(dp::kParams)>;
using State = const juce::AudioProcessorValueTreeState&;
static_assert(std::is_constructible_v<Snapshotter, State, Specs&>);
static_assert(std::is_constructible_v<Snapshotter, State, const Specs&>);
static_assert(!std::is_constructible_v<Snapshotter, State, Specs&&>);
static_assert(!std::is_constructible_v<Snapshotter, State, const Specs&&>);

std::unique_ptr<dp::PluginProcessor> makeProcessor() { return std::make_unique<dp::PluginProcessor>(); }

float playedNow(dp::PluginProcessor& proc, dp::ParamId id) {
    dp::ui::Visuals visuals;
    proc.analysis.update(visuals, 0.016f);
    return visuals.engine.played[static_cast<std::size_t>(id)];
}

// A host restore of a session that carries nothing: every parameter, route, name and curve at its default.
void restoreDefaults(dp::PluginProcessor& proc) {
    juce::MemoryBlock blob;
    dp::PluginProcessor::copyXmlToBinary(*juce::ValueTree(proc.state.state.getType()).createXml(), blob);
    proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
}

std::unique_ptr<dp::PluginProcessor> saveAndRestore(dp::PluginProcessor& proc) {
    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    auto restored = makeProcessor();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    return restored;
}

juce::AudioProcessor::BusesLayout layoutOf(const juce::AudioChannelSet& in, const juce::AudioChannelSet& out,
                                           const juce::AudioChannelSet& sidechain) {
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(in);
    layout.inputBuses.add(sidechain);
    layout.outputBuses.add(out);
    return layout;
}

// What a host sees of the gestures: every begin closed by one end, none opened twice, none closed unopened.
struct GestureCounter final : juce::AudioProcessorListener {
    std::array<int, dp::kParamCount> open{};
    int begun = 0, faults = 0;
    std::array<float, dp::kParamCount> lastValue{};
    void audioProcessorParameterChanged(juce::AudioProcessor*, int index, float value) override {
        lastValue[static_cast<std::size_t>(index)] = value;
    }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int index) override {
        auto& n = open[static_cast<std::size_t>(index)];
        faults += n > 0 ? 1 : 0;
        ++n;
        ++begun;
    }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int index) override {
        auto& n = open[static_cast<std::size_t>(index)];
        faults += n <= 0 ? 1 : 0;
        --n;
    }
    int stillOpen() const {
        int n = 0;
        for (int o : open)
            n += std::abs(o);
        return n;
    }
};
} // namespace

TEST_CASE("The snapshot editor walks the same factory presets as the plug-in", "[plugin][presets]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    dp::PluginModel real(*proc);
    auto snapshot = std::make_unique<dp::ui::FakeModel>();
    constexpr auto init = DP_PRESET_DIR "/init.json";
    REQUIRE(snapshot->loadFile(init));
    snapshot->loadBank(init);
    const auto actual = snapshot->presets();
    const auto expected = real.presets();
    REQUIRE(actual.size() == static_cast<std::size_t>(proc->programs.factoryCount()));
    REQUIRE(expected.size() >= actual.size());
    REQUIRE(actual.size() > 1);
    CHECK(snapshot->presetName() == real.presetName());
    CHECK(snapshot->presetName() == expected.front().name);
    for (std::size_t i = 0; i < actual.size(); ++i) {
        CAPTURE(i);
        CHECK(actual[i].name == expected[i].name);
        CHECK(actual[i].category == expected[i].category);
        CHECK(snapshot->presetName() == expected[i].name);
        snapshot->stepPreset(1);
    }
    CHECK(snapshot->presetName() == expected.front().name);
    snapshot->stepPreset(-1);
    CHECK(snapshot->presetName() == expected[actual.size() - 1].name);
}

TEST_CASE("Diptych loads and processes every factory preset", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    const auto& bank = proc->presets.all();
    REQUIRE_FALSE(bank.empty());

    // Every file in presets/ is in the bank: none failed to parse.
    std::size_t files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(DP_PRESET_DIR))
        files += entry.path().extension() == ".json" ? 1u : 0u;
    const auto factory = static_cast<std::size_t>(
        std::count_if(bank.begin(), bank.end(), [](const dp::Preset& p) { return p.category != "User"; }));
    CHECK(factory == files);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    for (std::size_t idx = 0; idx < bank.size(); ++idx) {
        INFO(bank[idx].name);
        proc->presets.load(static_cast<int>(idx));
        CHECK(proc->presets.currentName() == bank[idx].name);
        CHECK(proc->routes() == bank[idx].routes);
        CHECK(proc->macroNames() == bank[idx].macroNames);
        CHECK(proc->curves.all() == bank[idx].curves);
        const auto params = proc->currentParams();
        for (const auto& s : dp::kParams) {
            if (!dp::presetCarries(s.id))
                continue;
            INFO(std::string(s.key));
            CHECK(params[s.id] == Catch::Approx(bank[idx].params[s.id]).epsilon(1e-4).margin(1e-4));
        }
        for (int b = 0; b < 8; ++b) {
            for (int i = 0; i < 256; ++i) {
                const float t = static_cast<float>(b * 256 + i) / 48000.0f;
                const float v = 0.35f * std::sin(2.0f * 3.14159265f * 110.0f * t) +
                                0.2f * std::sin(2.0f * 3.14159265f * 880.0f * t);
                audio.setSample(0, i, v);
                audio.setSample(1, i, v);
            }
            proc->processBlock(audio, midi);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 256; ++i)
                    REQUIRE(std::isfinite(audio.getSample(c, i)));
        }
    }
}

TEST_CASE("The state round-trips parameters, routes, macro names, curves and the preset's name", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);

    // Every parameter somewhere other than its default.
    for (const auto& s : dp::kParams) {
        auto* p = proc->state.getParameter(dp::toJuce(s.key));
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(dp::toNormalised(s, s.def) < 0.5f ? 0.8f : 0.2f);
    }
    proc->curves.set(0, hba::dsp::curves::rampUp());
    proc->curves.set(3, hba::dsp::curves::square());
    auto routes = proc->routes();
    routes[30] = dp::makeRoute(dp::ModSource::mod3, dp::ParamId::f2Res, -0.25f,
                               hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth},
                                                     {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}));
    proc->setRoutes(routes);
    auto names = proc->macroNames();
    names[3] = "Wobble";
    proc->setMacroNames(names);
    proc->presets.setCurrentName("Mine");

    const auto restored = saveAndRestore(*proc);
    const auto before = proc->currentParams();
    const auto after = restored->currentParams();
    for (const auto& s : dp::kParams) {
        INFO(std::string(s.key));
        CHECK(after[s.id] != Catch::Approx(s.def).margin(1e-5));
        CHECK(after[s.id] == Catch::Approx(before[s.id]).epsilon(1e-5).margin(1e-5));
    }
    CHECK(restored->curves.all() == proc->curves.all());
    CHECK(restored->curves.get(0) == hba::dsp::curves::rampUp());
    CHECK(restored->routes() == routes);
    CHECK(restored->macroNames() == names);
    CHECK(restored->presets.currentName() == "Mine");
}

TEST_CASE("A route scaled by a via source survives a state save and restore", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    auto routes = proc->routes();
    routes[20] = dp::makeRoute(dp::ModSource::mod2, dp::ParamId::f2Cutoff, 0.4f, {}, dp::ModSource::wheel);
    routes[21] = dp::makeRoute(dp::ModSource::env, dp::ParamId::f1Drive, -0.6f,
                               hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth},
                                                     {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}),
                               dp::ModSource::macro5);
    proc->setRoutes(routes);
    REQUIRE(proc->routes()[20].scaled());

    const auto restored = saveAndRestore(*proc);
    const auto got = restored->routes();
    CHECK(got[20].source == dp::ModSource::mod2);
    CHECK(got[20].via == dp::ModSource::wheel);
    CHECK(got[20].amount == Catch::Approx(0.4f));
    CHECK(got[21].via == dp::ModSource::macro5);
    CHECK(got == routes);

    // The same through the editor's model, as one undo step.
    dp::PluginModel model(*restored);
    CHECK(model.routesVia());
    auto route = model.modRoute(20);
    route.via = dp::ModSource::pressure;
    model.beginMatrixEdit();
    model.setModRoute(20, route);
    model.endMatrixEdit();
    CHECK(saveAndRestore(*restored)->routes()[20].via == dp::ModSource::pressure);
    model.undo();
    CHECK(restored->routes()[20].via == dp::ModSource::wheel);
}

TEST_CASE("A session restores from the defaults: what it does not carry takes its default", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    if (auto* p = proc->state.getParameter("f1Res"))
        p->setValueNotifyingHost(0.9f);
    for (const char* id : {"f1Instrument", "f2Instrument"}) {
        auto* instrument = proc->state.getParameter(id);
        REQUIRE(instrument != nullptr);
        instrument->setValueNotifyingHost(1.0f);
    }
    auto routes = proc->routes();
    routes[31] = dp::makeRoute(dp::ModSource::env, dp::ParamId::mix, 0.5f);
    proc->setRoutes(routes);
    proc->curves.set(1, hba::dsp::curves::square());
    // A session that carries one parameter and nothing else.
    juce::ValueTree session(proc->state.state.getType());
    juce::ValueTree param("PARAM");
    param.setProperty("id", "balance", nullptr);
    param.setProperty("value", 0.71f, nullptr);
    session.appendChild(param, nullptr);
    juce::MemoryBlock blob;
    proc->copyXmlToBinary(*session.createXml(), blob);
    proc->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    const auto params = proc->currentParams();
    CHECK(params[dp::ParamId::balance] == Catch::Approx(0.71f).margin(1e-5f));
    CHECK(params[dp::ParamId::f1Res] == Catch::Approx(dp::spec(dp::ParamId::f1Res).def).margin(1e-5f));
    CHECK(params.choice(dp::ParamId::f1Instrument) == 0);
    CHECK(params.choice(dp::ParamId::f2Instrument) == 0);
    CHECK(proc->routes() == dp::defaultRoutes());
    CHECK(proc->macroNames() == dp::defaultMacroNames());
    CHECK(proc->curves.all() == dp::defaultModCurves());
}

TEST_CASE("A new instance plays the preset it shows, and a host restore replaces it", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    const int shown = proc->presets.currentIndex();
    REQUIRE(shown >= 0);
    const auto& preset = proc->presets.all()[static_cast<std::size_t>(shown)];
    CHECK(proc->presets.currentName() == preset.name);
    CHECK(proc->routes() == preset.routes);
    CHECK(proc->macroNames() == preset.macroNames);
    CHECK(proc->curves.all() == preset.curves);
    const auto opened = proc->currentParams();
    proc->presets.load(shown);
    CHECK(proc->currentParams() == opened);

    restoreDefaults(*proc);
    const auto restored = proc->currentParams();
    for (const auto& s : dp::kParams) {
        INFO(std::string(s.key));
        CHECK(restored[s.id] == Catch::Approx(s.def).epsilon(1e-4).margin(1e-5));
    }
    CHECK(proc->routes() == dp::defaultRoutes());
    CHECK(proc->macroNames() == dp::defaultMacroNames());
}

TEST_CASE("Host parameters: the table's order, each musical control recordable", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    const auto& all = proc->getParameters();
    REQUIRE(all.size() == dp::kParamCount + hba::core::kDepthSlots);
    int automatable = 0;
    for (int i = 0; i < dp::kParamCount; ++i) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(all[i]);
        REQUIRE(p != nullptr);
        CHECK(p->getParameterID().toStdString() == std::string(dp::kParams[static_cast<std::size_t>(i)].key));
        CHECK(p->getVersionHint() == 1);
        automatable += p->isAutomatable() ? 1 : 0;
        CHECK(p->isAutomatable() == dp::kParams[static_cast<std::size_t>(i)].automatable);
    }
    CHECK(automatable == dp::kAutomatableCount);
    CHECK(automatable == 96);
}

TEST_CASE("Recorded model automation still selects the shipped Studio filters", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    constexpr std::array shipped{"LP 12",     "LP 24",     "HP 12",      "HP 24",   "BP 12",    "BP 24",
                                 "Notch",     "Peak",      "Allpass",    "Morph",   "Ladder 6", "Ladder 12",
                                 "Ladder 18", "Ladder 24", "Sallen-Key", "Vari LP", "Vari HP",  "Vari BP",
                                 "Vowel",     "Stagger 5", "Comb+",      "Comb-",   "FreqShift"};
    for (const char* id : {"f1Model", "f2Model"}) {
        auto* model = proc->state.getParameter(id);
        REQUIRE(model != nullptr);
        REQUIRE(model->getNumSteps() == 23);
        for (std::size_t i = 0; i < shipped.size(); ++i)
            CHECK(model->getText(static_cast<float>(i) / 22.0f, 64).toStdString() == shipped[i]);
    }
}

TEST_CASE("Typed values: the host reads what the editor reads, and every parameter's text reads back", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    const auto typed = [&](const char* id, const char* text) {
        auto* p = proc->state.getParameter(id);
        REQUIRE(p != nullptr);
        return p->convertFrom0to1(p->getValueForText(text));
    };
    CHECK(typed("f1Cutoff", "2.4k") == Catch::Approx(2400.0f).margin(0.5f));
    CHECK(typed("f2Cutoff", "82 Hz") == Catch::Approx(82.0f).margin(0.01f));
    CHECK(typed("f1Cutoff", "A3") == Catch::Approx(220.0f).margin(0.05f));
    CHECK(typed("envRelease", "0.5 s") == Catch::Approx(500.0f).margin(0.5f));
    CHECK(typed("outputGain", "-3 dB") == Catch::Approx(-3.0f).margin(0.01f));
    CHECK(typed("f1Res", "40%") == Catch::Approx(0.4f).margin(1e-4f));
    CHECK(std::lround(typed("routing", "Mid/Side")) == static_cast<long>(dp::Routing::midSide));
    CHECK(std::lround(typed("f2Model", "Ladder 24")) == dp::modelChoice(hba::dsp::FilterModel::ladder24));
    CHECK(std::lround(typed("envSource", "Sidechain")) == static_cast<long>(dp::EnvSource::sidechain));
    CHECK(std::lround(typed("link", "On")) == 1);

    // What the host shows for a value is what the editor shows, and typing it back gives the value that shows it.
    for (const auto& s : dp::kParams) {
        auto* p = proc->state.getParameter(dp::toJuce(s.key));
        REQUIRE(p != nullptr);
        for (float norm : {0.0f, 0.13f, 0.25f, 0.5f, 0.77f, 1.0f}) {
            const float real = p->convertFrom0to1(norm);
            const auto text = p->getText(p->convertTo0to1(real), 64);
            INFO(std::string(s.key) << " at " << norm << " reads \"" << text.toStdString() << "\"");
            CHECK(text.toStdString() == dp::formatValue(s, real));
            const float back = p->getValueForText(text);
            const auto parsed = dp::parseValueText(s, text.toStdString());
            REQUIRE(parsed.has_value());
            CHECK(p->convertFrom0to1(back) == Catch::Approx(*parsed).epsilon(1e-4).margin(1e-4));
        }
    }
}

TEST_CASE("Gestures balance: every begin a host sees is closed by one end", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    GestureCounter counter;
    proc->addListener(&counter);
    {
        dp::PluginModel model(*proc);
        model.begin(dp::ParamId::f1Cutoff);
        model.set(dp::ParamId::f1Cutoff, 1000000.0f);
        CHECK(counter.lastValue[static_cast<std::size_t>(dp::ParamId::f1Cutoff)] == 1.0f);
        model.set(dp::ParamId::f1Cutoff, 800.0f);
        model.set(dp::ParamId::f1Cutoff, 400.0f);
        CHECK(counter.open[static_cast<std::size_t>(dp::ParamId::f1Cutoff)] == 1);
        model.end(dp::ParamId::f1Cutoff);
        CHECK(counter.stillOpen() == 0);

        // A handle that moves two parameters: one gesture each, one undo step.
        model.beginPair(dp::ParamId::f2Cutoff, dp::ParamId::f2Res);
        model.set(dp::ParamId::f2Cutoff, 3000.0f);
        model.set(dp::ParamId::f2Res, 0.7f);
        CHECK(counter.open[static_cast<std::size_t>(dp::ParamId::f2Cutoff)] == 1);
        CHECK(counter.open[static_cast<std::size_t>(dp::ParamId::f2Res)] == 1);
        model.endPair(dp::ParamId::f2Cutoff, dp::ParamId::f2Res);
        CHECK(counter.stillOpen() == 0);
        model.undo();
        CHECK(model.get(dp::ParamId::f2Cutoff) == Catch::Approx(dp::spec(dp::ParamId::f2Cutoff).def).epsilon(1e-4));
        CHECK(model.get(dp::ParamId::f2Res) == Catch::Approx(dp::spec(dp::ParamId::f2Res).def).margin(1e-4f));

        for (int i = 0; i < 3; ++i) {
            model.beginNudge(dp::ParamId::mix);
            model.set(dp::ParamId::mix, model.get(dp::ParamId::mix) - 0.05f);
            model.end(dp::ParamId::mix);
        }
        // The kit's interface, by index, reaches the same parameters.
        const int quality = static_cast<int>(dp::ParamId::quality);
        static_cast<hba::kit::Model&>(model).begin(quality);
        static_cast<hba::kit::Model&>(model).set(quality, 2.0f);
        static_cast<hba::kit::Model&>(model).end(quality);
        CHECK(counter.stillOpen() == 0);
        // Seven by hand, and the pair's undo, which moves each of its two in a gesture of its own.
        const int begunByHand = counter.begun;
        CHECK(begunByHand == 9);

        // Undo, redo, A/B, a matrix edit, a curve edit and a preset load open no gesture they leave open.
        model.undo();
        model.redo();
        model.toggleAB();
        model.copyAB();
        model.toggleAB();
        model.beginMatrixEdit();
        model.setModRoute(31, dp::makeRoute(dp::ModSource::env, dp::ParamId::f1Res, 0.5f));
        model.endMatrixEdit();
        model.beginCurveEdit();
        model.setModCurve(2, hba::dsp::curves::triangle());
        model.endCurveEdit();
        model.stepPreset(1);
        model.loadPreset(0);
        CHECK(counter.stillOpen() == 0);
    }
    CHECK(counter.faults == 0);
    CHECK(counter.stillOpen() == 0);
    proc->removeListener(&counter);
}

TEST_CASE("MIDI moves the filters through the routes it shows: bend, wheel, slide, pressure and CC121", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    restoreDefaults(*proc); // the default routes, which the expectations below are written against
    if (auto* motion = proc->state.getParameter("motion"))
        motion->setValueNotifyingHost(0.0f);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 101, 0), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 100, 0), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 6, 12), 0); // RPN 00 00 = 12 st
    midi.addEvent(juce::MidiMessage::pitchWheel(1, 16383), 0);      // +12 st
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 74, 127), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
    midi.addEvent(juce::MidiMessage::channelPressureChange(1, 127), 0);
    audio.clear();
    proc->processBlock(audio, midi);
    CHECK(midi.isEmpty()); // an effect passes no MIDI on
    juce::MidiBuffer empty;
    const auto settle = [&] {
        for (int i = 0; i < 64; ++i) {
            audio.clear();
            proc->processBlock(audio, empty);
        }
    };
    settle();
    const auto defaults = dp::Params::defaults();
    const double octave = 2.0;
    // Filter 1: the bend's octave and the wheel's two; Filter 2: the bend's octave and the slide's two.
    const double f1 = static_cast<double>(defaults[dp::ParamId::f1Cutoff]) *
                      std::pow(octave, 1.0 + static_cast<double>(dp::kWheelCutoffAmount * dp::kCutoffReachOctaves));
    const double f2 = static_cast<double>(defaults[dp::ParamId::f2Cutoff]) *
                      std::pow(octave, 1.0 + static_cast<double>(dp::kSlideCutoffAmount * dp::kCutoffReachOctaves));
    CHECK(static_cast<double>(playedNow(*proc, dp::ParamId::f1Cutoff)) == Catch::Approx(f1).epsilon(0.01));
    CHECK(static_cast<double>(playedNow(*proc, dp::ParamId::f2Cutoff)) == Catch::Approx(f2).epsilon(0.01));
    CHECK(playedNow(*proc, dp::ParamId::f1Res) ==
          Catch::Approx(defaults[dp::ParamId::f1Res] + 0.5f * dp::kPressureResAmount).margin(0.01f));

    juce::MidiBuffer resetMidi;
    resetMidi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0);
    audio.clear();
    proc->processBlock(audio, resetMidi);
    settle();
    CHECK(playedNow(*proc, dp::ParamId::f1Cutoff) == Catch::Approx(defaults[dp::ParamId::f1Cutoff]).epsilon(0.01));
    CHECK(playedNow(*proc, dp::ParamId::f2Cutoff) == Catch::Approx(defaults[dp::ParamId::f2Cutoff]).epsilon(0.01));
    CHECK(playedNow(*proc, dp::ParamId::f1Res) == Catch::Approx(defaults[dp::ParamId::f1Res]).margin(0.01f));
}

TEST_CASE("The wheel plays one Diptych cutoff, handing off between the patch and Macro 1 without a host edit",
          "[plugin][midi-learn][wheel]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    restoreDefaults(*proc);
    using Mode = hba::core::MidiLearn::WheelMode;
    auto& table = proc->midiLearn().table();
    auto* macro = proc->state.getParameter("macro1");
    REQUIRE(macro != nullptr);
    macro->setValueNotifyingHost(0.25f);
    // One octave either way. Reading the two played cutoffs separately catches a wheel that fires twice.
    constexpr auto first = dp::ParamId::f1Cutoff;
    constexpr auto second = dp::ParamId::f2Cutoff;
    const auto defaults = dp::Params::defaults();
    const float octave = 1.0f / dp::kCutoffReachOctaves;
    dp::ModRoutes routes{};
    routes[0] = dp::makeRoute(dp::ModSource::wheel, first, octave);
    routes[1] = dp::makeRoute(dp::ModSource::macro1, second, octave);
    proc->setRoutes(routes);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    const auto expect = [&](float wheel, float playedMacro, float base) {
        for (int i = 0; i < 64; ++i) {
            audio.clear();
            proc->processBlock(audio, midi);
        }
        CHECK(playedNow(*proc, first) == Catch::Approx(defaults[first] * std::exp2(wheel)).epsilon(0.01));
        CHECK(playedNow(*proc, second) == Catch::Approx(defaults[second] * std::exp2(playedMacro)).epsilon(0.01));
        CHECK(macro->getValue() == base);
    };
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 128);
    expect(1.0f, 0.25f, 0.25f);
    table.setWheelMode(Mode::macro);
    expect(0.0f, 1.0f, 0.25f);
    table.setWheelMode(Mode::off);
    expect(0.0f, 0.25f, 0.25f);
    table.setWheelMode(Mode::automatic);
    routes[0] = {};
    proc->setRoutes(routes);
    expect(0.0f, 1.0f, 0.25f);
    macro->setValueNotifyingHost(0.5f);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 64), 32);
    expect(0.0f, 0.5f + 0.5f * 64.0f / 127.0f, 0.5f);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0);
    expect(0.0f, 0.5f, 0.5f);
}

TEST_CASE("A learned controller moves its control in a block with no samples, which some hosts send",
          "[plugin][midi-learn]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    auto& table = proc->midiLearn().table();
    const int cutoff = table.indexOf("f1Cutoff");
    REQUIRE(table.assign(20, cutoff));
    juce::AudioBuffer<float> audio(2, 0);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 20, 127), 0);
    proc->processBlock(audio, midi);
    CHECK(proc->getParameters()[cutoff]->getValue() == 1.0f);
}

TEST_CASE("A note is the Key source: a Key route tracks a cutoff by the played semitones", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    restoreDefaults(*proc);
    if (auto* motion = proc->state.getParameter("motion"))
        motion->setValueNotifyingHost(0.0f);
    auto routes = proc->routes();
    routes[31] = dp::makeRoute(dp::ModSource::key, dp::ParamId::f2Cutoff, dp::kKeyCutoffAmount);
    proc->setRoutes(routes);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 72, 0.8f), 0); // an octave above middle C
    for (int i = 0; i < 200; ++i) {
        audio.clear();
        proc->processBlock(audio, midi);
        midi.clear();
    }
    dp::ui::Visuals visuals;
    proc->analysis.update(visuals, 0.016f);
    CHECK(visuals.engine.note == 72);
    CHECK(visuals.engine.noteHeld);
    CHECK(visuals.engine.played[static_cast<std::size_t>(dp::ParamId::f2Cutoff)] ==
          Catch::Approx(2.0f * dp::spec(dp::ParamId::f2Cutoff).def).epsilon(0.01));
}

TEST_CASE("Undo, redo and A/B hold parameters, routes, macro names and curves", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    dp::PluginModel model(*proc);
    CHECK_FALSE(model.canUndo());

    const float x0 = model.get(dp::ParamId::balance);
    model.begin(dp::ParamId::balance);
    model.set(dp::ParamId::balance, 0.9f);
    model.end(dp::ParamId::balance);
    CHECK(model.canUndo());

    // A matrix edit is one undo step; one that changes nothing leaves none.
    const auto routesBefore = proc->routes();
    const auto namesBefore = proc->macroNames();
    model.beginMatrixEdit();
    model.setModRoute(31, dp::makeRoute(dp::ModSource::env, dp::ParamId::f1Res, 0.5f));
    model.endMatrixEdit();
    CHECK(proc->routes()[31].source == dp::ModSource::env);
    model.setMacroName(0, "Snarl");
    CHECK(proc->macroNames()[0] == "Snarl");
    CHECK(model.macroName(0) == "Snarl");

    model.undo();
    CHECK(proc->macroNames() == namesBefore);
    model.undo();
    CHECK(proc->routes() == routesBefore);
    model.undo();
    CHECK(model.get(dp::ParamId::balance) == Catch::Approx(x0).margin(1e-4f));
    CHECK_FALSE(model.canUndo());
    model.redo();
    CHECK(model.get(dp::ParamId::balance) == Catch::Approx(0.9f).margin(1e-4f));

    const auto depth = model.canUndo();
    model.beginMatrixEdit();
    model.endMatrixEdit();
    CHECK(model.canUndo() == depth);

    // A gesture that ends where it began leaves no step.
    model.undo();
    REQUIRE_FALSE(model.canUndo());
    model.begin(dp::ParamId::f1Drive);
    model.end(dp::ParamId::f1Drive);
    CHECK_FALSE(model.canUndo());

    // A/B: B starts as A; edits on B leave A as it was.
    const float resA = model.get(dp::ParamId::f1Res);
    model.toggleAB();
    CHECK(model.isSlotB());
    CHECK(model.get(dp::ParamId::f1Res) == Catch::Approx(resA).margin(1e-4f));
    model.begin(dp::ParamId::f1Res);
    model.set(dp::ParamId::f1Res, 0.05f);
    model.end(dp::ParamId::f1Res);
    model.setModRoute(30, dp::makeRoute(dp::ModSource::mod2, dp::ParamId::mix, 0.3f, {}, dp::ModSource::wheel));
    model.toggleAB();
    CHECK_FALSE(model.isSlotB());
    CHECK(model.get(dp::ParamId::f1Res) == Catch::Approx(resA).margin(1e-4f));
    CHECK_FALSE(proc->routes()[30].active());
    model.toggleAB();
    CHECK(model.get(dp::ParamId::f1Res) == Catch::Approx(0.05f).margin(1e-4f));
    CHECK(proc->routes()[30].via == dp::ModSource::wheel);
}

TEST_CASE("Undo and A/B belong to the processor: they outlive the editor's model", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    const float start = proc->currentParams()[dp::ParamId::f1Res];
    {
        dp::PluginModel model(*proc);
        model.begin(dp::ParamId::f1Res);
        model.set(dp::ParamId::f1Res, 0.85f);
        model.end(dp::ParamId::f1Res);
    }
    dp::PluginModel reopened(*proc);
    REQUIRE(reopened.canUndo());
    reopened.undo();
    CHECK(reopened.get(dp::ParamId::f1Res) == Catch::Approx(start).margin(1e-4f));
}

TEST_CASE("Nudges coalesce into one undo step, a curve edit is one, and loading a session clears history", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    dp::PluginModel model(*proc);
    const float start = model.get(dp::ParamId::f1Res);
    model.begin(dp::ParamId::f1Res);
    model.set(dp::ParamId::f1Res, start + 0.1f);
    model.set(dp::ParamId::f1Res, start);
    model.end(dp::ParamId::f1Res);
    CHECK_FALSE(model.canUndo());

    for (int i = 0; i < 5; ++i) {
        model.beginNudge(dp::ParamId::f1Res);
        model.set(dp::ParamId::f1Res, model.get(dp::ParamId::f1Res) + 0.01f);
        model.end(dp::ParamId::f1Res);
    }
    model.undo();
    CHECK(model.get(dp::ParamId::f1Res) == Catch::Approx(start).margin(1e-4f));
    CHECK_FALSE(model.canUndo());

    model.beginCurveEdit();
    model.setModCurve(1, hba::dsp::curves::square());
    model.setModCurve(1, hba::dsp::curves::triangle());
    model.endCurveEdit();
    model.undo();
    CHECK(model.modCurve(1) == dp::defaultModCurves()[1]);

    // Quality is the session's CPU, not the sound: it leaves no undo step.
    model.begin(dp::ParamId::quality);
    model.set(dp::ParamId::quality, 2.0f);
    model.end(dp::ParamId::quality);
    CHECK_FALSE(model.canUndo());

    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    model.begin(dp::ParamId::f1Drive);
    model.set(dp::ParamId::f1Drive, 0.9f);
    model.end(dp::ParamId::f1Drive);
    CHECK(model.canUndo());
    proc->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Bus layouts: mono or stereo in and out alike, or mono in and stereo out, with an optional sidechain",
          "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    using Set = juce::AudioChannelSet;
    REQUIRE(proc->getBusCount(true) == 2);
    REQUIRE(proc->getBusCount(false) == 1);
    CHECK(proc->getBus(true, 1)->getName() == "Sidechain");
    CHECK_FALSE(proc->getBus(true, 1)->isEnabledByDefault());
    CHECK(proc->acceptsMidi());
    CHECK_FALSE(proc->producesMidi());

    for (const auto& main : {Set::mono(), Set::stereo()})
        for (const auto& sidechain : {Set::disabled(), Set::mono(), Set::stereo()}) {
            INFO(main.getDescription() << " with sidechain " << sidechain.getDescription());
            const auto layout = layoutOf(main, main, sidechain);
            CHECK(proc->isBusesLayoutSupported(layout));
            CHECK(proc->setBusesLayout(layout));
        }
    CHECK(proc->isBusesLayoutSupported(layoutOf(Set::mono(), Set::stereo(), Set::disabled())));
    CHECK_FALSE(proc->isBusesLayoutSupported(layoutOf(Set::stereo(), Set::mono(), Set::disabled())));
    CHECK_FALSE(proc->isBusesLayoutSupported(layoutOf(Set::create5point1(), Set::create5point1(), Set::disabled())));
    CHECK_FALSE(proc->isBusesLayoutSupported(layoutOf(Set::stereo(), Set::stereo(), Set::create5point1())));
    CHECK_FALSE(proc->isBusesLayoutSupported(layoutOf(Set::disabled(), Set::disabled(), Set::disabled())));
}

TEST_CASE("A bypassed Diptych meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<dp::PluginProcessor>();
    const auto take = hba::host::meterBypassed<dp::ui::Visuals>(*proc);
    REQUIRE(take.played.sounding);
    CHECK(take.faults() == "");
    const auto& played = take.playedFrame.engine;
    const auto& rest = take.bypassedFrame.engine;
    CHECK(rest.sampleRate == 48000.0f);
    CHECK(rest.oversampling == played.oversampling);
    CHECK(rest.envLevel == 0.0f);
}

TEST_CASE("Diptych on a mono track outputs stereo, with or without its sidechain", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    using Set = juce::AudioChannelSet;
    for (const auto& sidechain : {Set::disabled(), Set::mono(), Set::stereo()}) {
        INFO("sidechain " << sidechain.getDescription());
        auto proc = makeProcessor();
        const auto take = hba::host::playMonoToStereo(*proc, sidechain);
        CHECK(take.auListsIt);
        REQUIRE(take.accepted);
        CHECK(take.outputChannels == 2);
        CHECK(take.finite);
        CHECK(take.rmsLeft > 1.0e-3);
        CHECK(take.rmsRight > 1.0e-3);
    }
}

// On a mono track the sidechain's left channel shares the process buffer's channel 1 with the output's right side.
TEST_CASE("On a mono track widened to stereo the follower still hears the sidechain's left channel", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    using Set = juce::AudioChannelSet;
    const auto follower = [](const Set& sidechain, int block) {
        auto proc = makeProcessor();
        REQUIRE(proc->setBusesLayout(layoutOf(Set::mono(), Set::stereo(), sidechain)));
        auto* p = proc->state.getParameter("envSource");
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(dp::EnvSource::sidechain)));
        proc->prepareToPlay(48000.0, 256);
        constexpr int frames = 8193;
        for (int start = 0; start < frames; start += block) {
            const int count = std::min(block, frames - start);
            juce::AudioBuffer<float> buf(1 + sidechain.size(), count);
            buf.clear();
            for (int i = 0; i < count; ++i)
                buf.setSample(1, i,
                              0.7f * std::sin(2.0f * 3.14159265f * 200.0f * static_cast<float>(start + i) / 48000.0f));
            juce::MidiBuffer midi;
            if (start <= 461 && start + count > 461)
                midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.7f), 461 - start);
            proc->processBlock(buf, midi);
            CHECK(midi.isEmpty());
        }
        dp::ui::Visuals visuals;
        proc->analysis.update(visuals, 0.016f);
        return visuals.engine.envLevel;
    };
    for (const auto& sidechain : {Set::mono(), Set::stereo()}) {
        const float reference = follower(sidechain, 256);
        REQUIRE(reference > 0.2f);
        CHECK(follower(sidechain, 8193) == Catch::Approx(reference).margin(1.0e-5));
    }
}

TEST_CASE("The follower hears the sidechain when Env Source says so, and the input otherwise", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    // A silent main input and a loud sidechain: the follower's level after a quarter of a second.
    const auto envLevel = [](dp::EnvSource source, bool sidechainConnected) {
        auto proc = makeProcessor();
        using Set = juce::AudioChannelSet;
        REQUIRE(proc->setBusesLayout(
            layoutOf(Set::stereo(), Set::stereo(), sidechainConnected ? Set::stereo() : Set::disabled())));
        auto* p = proc->state.getParameter("envSource");
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(source)));
        proc->prepareToPlay(48000.0, 256);
        juce::AudioBuffer<float> buf(sidechainConnected ? 4 : 2, 256);
        juce::MidiBuffer midi;
        for (int b = 0; b < 48; ++b) {
            buf.clear();
            if (sidechainConnected)
                for (int i = 0; i < 256; ++i) {
                    const float v =
                        0.7f * std::sin(2.0f * 3.14159265f * 200.0f * static_cast<float>(b * 256 + i) / 48000.0f);
                    buf.setSample(2, i, v);
                    buf.setSample(3, i, v);
                }
            proc->processBlock(buf, midi);
        }
        dp::ui::Visuals visuals;
        proc->analysis.update(visuals, 0.016f);
        return visuals.engine.envLevel;
    };
    CHECK(envLevel(dp::EnvSource::sidechain, true) > 0.2f);
    CHECK(envLevel(dp::EnvSource::input, true) < 1.0e-3f);
    // Asked for a sidechain that is not connected, the follower hears the input (here, silence).
    CHECK(envLevel(dp::EnvSource::sidechain, false) < 1.0e-3f);
}

TEST_CASE("A mono track with a stereo sidechain renders only the main bus", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto render = [](bool withSidechain) {
        auto proc = makeProcessor();
        using Set = juce::AudioChannelSet;
        REQUIRE(
            proc->setBusesLayout(layoutOf(Set::mono(), Set::mono(), withSidechain ? Set::stereo() : Set::disabled())));
        proc->prepareToPlay(48000.0, 256);
        std::vector<float> out;
        juce::AudioBuffer<float> buf(withSidechain ? 3 : 1, 256);
        juce::MidiBuffer midi;
        for (int b = 0; b < 16; ++b) {
            buf.clear();
            for (int i = 0; i < 256; ++i)
                buf.setSample(
                    0, i, 0.4f * std::sin(2.0f * 3.14159265f * 180.0f * static_cast<float>(b * 256 + i) / 48000.0f));
            if (b == 4)
                midi.addEvent(juce::MidiMessage::noteOn(1, 41, 0.8f), 100); // splits the block mid-way
            proc->processBlock(buf, midi);
            midi.clear();
            for (int i = 0; i < 256; ++i)
                out.push_back(buf.getSample(0, i));
            if (withSidechain)
                for (int ch = 1; ch < 3; ++ch)
                    for (int i = 0; i < 256; ++i)
                        REQUIRE(buf.getSample(ch, i) == 0.0f); // the sidechain is never written as "right"
        }
        return out;
    };
    const auto plain = render(false);
    const auto withSc = render(true);
    REQUIRE(plain.size() == withSc.size());
    float maxDiff = 0.0f, peak = 0.0f;
    for (std::size_t i = 0; i < plain.size(); ++i) {
        REQUIRE(std::isfinite(plain[i]));
        maxDiff = std::max(maxDiff, std::abs(plain[i] - withSc[i]));
        peak = std::max(peak, std::abs(plain[i]));
    }
    CHECK(peak > 0.05f);
    CHECK(maxDiff == 0.0f);
}

TEST_CASE("Host bypass nulls against dry audio delayed by the reported latency", "[plugin][bypass]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    auto* quality = proc->state.getParameter("quality");
    REQUIRE(quality != nullptr);
    for (double rate : {44100.0, 96000.0}) {
        for (float q : {0.0f, 0.5f, 1.0f}) {
            quality->setValueNotifyingHost(q);
            proc->prepareToPlay(rate, 64);
            const int latency = proc->getLatencySamples();
            REQUIRE(latency > 0);
            juce::MidiBuffer midi;
            juce::AudioBuffer<float> active(2, 64);
            active.clear();
            active.setSample(0, 63, 0.7f);
            active.setSample(1, 63, -0.4f);
            proc->processBlock(active, midi);
            juce::AudioBuffer<float> bypass(2, latency + 64);
            bypass.clear();
            proc->processBlockBypassed(bypass, midi);
            bypass.addSample(0, latency - 1, -0.7f);
            bypass.addSample(1, latency - 1, 0.4f);
            CAPTURE(rate, q, latency);
            CHECK(bypass.getMagnitude(0, bypass.getNumSamples()) == 0.0f);
        }
    }
}

TEST_CASE("The plugin's latency is the engine's: an impulse through the dry path arrives on time", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    if (auto* mix = proc->state.getParameter("mix"))
        mix->setValueNotifyingHost(0.0f);
    proc->prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int b = 0; b < 4; ++b) { // let the mix settle at dry
        buf.clear();
        proc->processBlock(buf, midi);
    }
    buf.clear();
    buf.setSample(0, 0, 0.25f);
    buf.setSample(1, 0, 0.25f);
    proc->processBlock(buf, midi);
    double sum = 0.0, moment = 0.0;
    for (int i = 0; i < 512; ++i) {
        sum += static_cast<double>(buf.getSample(0, i));
        moment += static_cast<double>(i) * static_cast<double>(buf.getSample(0, i));
    }
    REQUIRE(sum > 0.1);
    // The dry signal takes the oversamplers' round trip, whose delay is not a whole number of samples (5.45 at
    // 4x): the host is told the nearest, so the impulse's centre lands within half a sample of it.
    CHECK(std::abs(moment / sum - static_cast<double>(proc->getLatencySamples())) < 0.51);
}

TEST_CASE("The meters and the report reach the editor's model", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    dp::Analysis analysis;
    std::vector<float> in(256, 0.0f), out(256, 0.0f);
    in[100] = 0.9f;
    out[30] = -0.5f;
    analysis.push(in.data(), in.data(), out.data(), out.data(), 256);
    dp::TelemetrySnapshot snap{};
    snap.inPeakL = 0.9f;
    snap.inPeakR = 0.9f;
    analysis.setTelemetry(snap);
    dp::ui::Visuals visuals;
    analysis.update(visuals, 0.016f);
    CHECK(visuals.inPeakDbLeft == Catch::Approx(20.0f * std::log10(0.9f)).margin(0.01f));
    CHECK(visuals.inPeakDbRight == Catch::Approx(20.0f * std::log10(0.9f)).margin(0.01f));
    CHECK(visuals.peakDbLeft == Catch::Approx(20.0f * std::log10(0.5f)).margin(0.01f));

    auto proc = makeProcessor();
    for (float q : {0.0f, 1.0f}) {
        auto* inGainParam = proc->state.getParameter("inputGain");
        REQUIRE(inGainParam != nullptr);
        inGainParam->setValueNotifyingHost(inGainParam->convertTo0to1(-6.0f));
        proc->state.getParameter("quality")->setValueNotifyingHost(q);
        proc->prepareToPlay(96000.0, 256);
        dp::PluginModel model(*proc);
        juce::AudioBuffer<float> buf(2, 256);
        juce::MidiBuffer midi;
        for (int b = 0; b < 4; ++b) {
            for (int i = 0; i < 256; ++i) {
                const float v =
                    0.4f * std::sin(2.0f * 3.14159265f * 300.0f * static_cast<float>(b * 256 + i) / 96000.0f);
                buf.setSample(0, i, v);
                buf.setSample(1, i, v);
            }
            proc->processBlock(buf, midi);
        }
        model.refreshVisuals();
        // The IN meter reports the post-inputGain peak, matching telemetry.inPeakL/R and FakeModel.
        const float expectedInDb = 20.0f * std::log10(0.4f) - 6.0f;
        CHECK(model.visuals().inPeakDbLeft == Catch::Approx(expectedInDb).margin(0.25f));
        CHECK(model.visuals().inPeakDbRight == Catch::Approx(expectedInDb).margin(0.25f));
        // The rate the pictures draw the filters at is the rate they play at.
        CHECK(model.sampleRate() == 96000.0);
        CHECK(model.oversampling() == dp::kQualityFactors[q < 0.5f ? 0u : 2u]);
        CHECK(model.filterRate() == 96000.0 * model.oversampling());
        CHECK(model.visuals().latencySamples == proc->getLatencySamples());
        CHECK(model.visuals().engine.active);
        CHECK(model.sounding());
    }
}

TEST_CASE("Diptych tells the host the engine's tail at its current settings", "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 512);
    proc->setRoutes(dp::ModRoutes{});
    const auto set = [&proc](const char* id, float value) {
        auto* param = proc->state.getParameter(id);
        REQUIRE(param != nullptr);
        param->setValueNotifyingHost(param->convertTo0to1(value));
    };
    const double clean = proc->getTailLengthSeconds();
    CHECK(std::isfinite(clean));
    CHECK(clean > 0.0);

    set("f1Model", static_cast<float>(dp::modelChoice(hba::dsp::FilterModel::combPos)));
    set("f1Cutoff", 20.0f);
    set("f1Res", 1.0f);
    // Full feedback on a 20 Hz comb takes over ten seconds to fall 90 dB.
    CHECK(proc->getTailLengthSeconds() > 10.0);

    set("f1Model", static_cast<float>(dp::modelChoice(hba::dsp::FilterModel::ladder24)));
    CHECK(std::isinf(proc->getTailLengthSeconds()));
    set("f1On", 0.0f);
    CHECK(std::isfinite(proc->getTailLengthSeconds()));
}

namespace {
// The tail an engine prepared as `proc`'s is (live, at its Quality) works out at its settings now.
double freshTail(const dp::PluginProcessor& proc, double rate) {
    dp::Engine engine;
    const auto params = proc.currentParams();
    engine.prepare(rate, dp::kQualityFactors[static_cast<std::size_t>(params.choice(dp::ParamId::quality))]);
    return engine.tailSeconds(params, proc.routes());
}

void setPlain(dp::PluginProcessor& proc, std::string_view key, float value) {
    auto* param = proc.state.getParameter(dp::toJuce(key));
    REQUIRE(param != nullptr);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

dp::ModRoutes withRoute(dp::ModRoutes routes, dp::ParamId id, float amount) {
    routes[routes.size() - 1] = dp::makeRoute(dp::ModSource::macro1, id, amount);
    return routes;
}

float randUnit(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return static_cast<float>(s >> 8) * (1.0f / 16777216.0f);
}
} // namespace

TEST_CASE("Diptych's tail is the engine's at every factory preset and any setting, asked once or again",
          "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    for (std::size_t i = 0; i < proc->presets.all().size(); ++i) {
        proc->presets.load(static_cast<int>(i));
        INFO(proc->presets.all()[i].name);
        const double tail = proc->getTailLengthSeconds();
        CHECK(tail == freshTail(*proc, 48000.0));
        CHECK(proc->getTailLengthSeconds() == tail);
    }

    // Every parameter the tail reads anywhere in its range, with routes on a few of them.
    std::uint32_t seed = 0xd1b7u;
    for (int trial = 0; trial < 24; ++trial) {
        for (const dp::ParamId id : dp::Engine::kTailParams) {
            const auto& spec = dp::spec(id);
            const float at = spec.min + randUnit(seed) * (spec.max - spec.min);
            setPlain(*proc, spec.key, spec.kind == dp::ParamKind::continuous ? at : std::round(at));
        }
        dp::ModRoutes routes{};
        std::size_t slot = 0;
        for (const dp::ParamId id : {dp::ParamId::f1Cutoff, dp::ParamId::f2Res, dp::ParamId::f1Spread,
                                     dp::ParamId::f2Shape, dp::ParamId::mix}) {
            if (randUnit(seed) < 0.5f)
                routes[slot++] = dp::makeRoute(dp::ModSource::macro1, id, 2.0f * randUnit(seed) - 1.0f);
        }
        proc->setRoutes(routes);
        INFO("trial " << trial);
        const double tail = proc->getTailLengthSeconds();
        CHECK(tail == freshTail(*proc, 48000.0));
        CHECK(proc->getTailLengthSeconds() == tail);
    }
}

TEST_CASE("The call after any change to what Diptych's tail is worked out from reports the new tail",
          "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    double rate = 48000.0;
    proc->prepareToPlay(rate, 256);
    setPlain(*proc, "f1Res", 0.3f);
    proc->setRoutes(dp::ModRoutes{});
    const auto changes = [&](const char* what, auto&& change) {
        const double before = proc->getTailLengthSeconds();
        change();
        const double after = proc->getTailLengthSeconds();
        INFO(what << " changed the tail from " << before << " s to " << freshTail(*proc, rate)
                  << " s: the key Diptych keeps its tail under must count it");
        CHECK(after == freshTail(*proc, rate));
        CHECK(after != before);
    };
    changes("a parameter", [&] { setPlain(*proc, "f1Res", 0.8f); });
    changes("a route", [&] { proc->setRoutes(withRoute(proc->routes(), dp::ParamId::f1Cutoff, -0.6f)); });
    // Filter 2's cutoff follows the route on Filter 1's.
    changes("Link", [&] { setPlain(*proc, "link", 1.0f); });
    changes("the sample rate", [&] {
        rate = 96000.0;
        proc->prepareToPlay(rate, 256);
    });
    changes("the Quality", [&] { setPlain(*proc, "quality", 2.0f); });
}

TEST_CASE("A tail Diptych is asked for while another thread changes the settings is the tail of settings it had",
          "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    constexpr double kRate = 48000.0;
    proc->prepareToPlay(kRate, 256);
    const dp::ModRoutes still{}, lower = withRoute(still, dp::ParamId::f1Cutoff, -0.6f);
    // Three settings, one bit each of a state: the routes, Filter 1's resonance and the output gain. Only what
    // differs is set.
    int current = -1;
    const auto apply = [&](int state) {
        const int differs = current < 0 ? 7 : state ^ current;
        current = state;
        if ((differs & 1) != 0)
            proc->setRoutes((state & 1) != 0 ? lower : still);
        if ((differs & 2) != 0)
            setPlain(*proc, "f1Res", (state & 2) != 0 ? 0.8f : 0.3f);
        if ((differs & 4) != 0)
            setPlain(*proc, "outputGain", (state & 4) != 0 ? 12.0f : 0.0f);
    };
    std::array<double, 8> tails{};
    for (int state = 0; state < 8; ++state) {
        apply(state);
        tails[static_cast<std::size_t>(state)] = freshTail(*proc, kRate);
    }
    REQUIRE(std::set<double>(tails.begin(), tails.end()).size() == tails.size());

    // Even while no change is under way, and then the state is (changes / 2) % 8. The host thread says which count it
    // last checked a tail at.
    std::atomic<std::uint64_t> changes{0}, checked{0};
    std::atomic<bool> done{false};
    std::atomic<int> foreign{0}, stale{0};
    apply(0);
    std::thread host([&] {
        while (!done.load(std::memory_order_acquire)) {
            const std::uint64_t before = changes.load(std::memory_order_acquire);
            const double tail = proc->getTailLengthSeconds();
            const std::uint64_t after = changes.load(std::memory_order_acquire);
            if (std::ranges::find(tails, tail) == tails.end())
                foreign.fetch_add(1);
            if (before == after && before % 2 == 0) {
                if (tail != tails[static_cast<std::size_t>((before / 2) % 8)])
                    stale.fetch_add(1);
                checked.store(before, std::memory_order_release);
            }
        }
    });
    // Two states of three wait until the host thread has checked their tail, however long this machine takes over it:
    // a sleep would leave a slow one with nothing checked. The third is replaced at once, while its tail may still be
    // being worked out.
    int unchecked = 0;
    for (int step = 1; step <= 160; ++step) {
        changes.fetch_add(1, std::memory_order_acq_rel);
        apply(step % 8);
        const std::uint64_t now = changes.fetch_add(1, std::memory_order_acq_rel) + 1;
        if (step % 3 == 0)
            continue;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (checked.load(std::memory_order_acquire) != now && std::chrono::steady_clock::now() < deadline)
            std::this_thread::yield();
        if (checked.load(std::memory_order_acquire) != now)
            ++unchecked;
    }
    done.store(true, std::memory_order_release);
    host.join();
    CHECK(foreign.load() == 0);
    CHECK(stale.load() == 0);
    CHECK(unchecked == 0);
    CHECK(proc->getTailLengthSeconds() == tails[160 % 8]);
}

TEST_CASE("Diptych bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // A high sine through both filters in series, wide open and driven hard, nothing moving them: what is off the
    // sine's harmonics is the drive folding.
    hba::host::BounceSetup setup;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        setParameter(p, "routing", 0.0f); // Serial
        for (const auto* id : {"motion", "f1Res", "f2Res", "mod1On", "mod2On", "mod3On", "mod4On"})
            setParameter(p, id, 0.0f);
        for (const auto* id : {"f1Cutoff", "f2Cutoff"})
            setParameter(p, id, 20000.0f);
        for (const auto* id : {"f1Drive", "f2Drive"})
            setParameter(p, id, 1.0f);
        setParameter(p, "inputGain", 12.0f);
    };
    const auto make = [] { return std::make_unique<dp::PluginProcessor>(); };
    const auto found = hba::host::compareRenderQuality(make, setup, 2, setup.inputHz);
    INFO("folded partials: live 2x " << found.liveFoldDb << " dB, bounced 8x " << found.bounceFoldDb << " dB");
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

TEST_CASE("Library arrows and Trash follow the loaded preset across scans", "[preset-selection]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto processor = makeProcessor();
    class Bank final : public hba::host::StudioPluginModel<dp::ui::Model, dp::PluginProcessor, dp::ParamId> {
      public:
        explicit Bank(dp::PluginProcessor& p) : StudioPluginModel(p, [](dp::ParamId) { return true; }) {}
        const dp::ui::Visuals& visuals() const override { return visuals_; }
        void refreshVisuals() override {}
        std::vector<hba::kit::PresetInfo> presets() const override { return rows; }
        std::string presetName() const override { return name; }
        int selectedPresetIndex() const override { return picked; }
        void loadPreset(int index) override {
            picked = index;
            name = rows.at(static_cast<std::size_t>(index)).name;
        }
        std::vector<hba::kit::PresetInfo> rows{
            {"Init", "Factory"}, {"Twin", "Bass"}, {"Zinc", "Bass"}, {"Twin", "Pads"}, {"End", "Pads"}};
        int picked = 0;
        std::string name = "Init";

      private:
        dp::ui::Visuals visuals_{};
    } model(*processor);
    hba::kit::Context context(model);
    int trash = -1;
    model.presetFiles.firstUser = 1;
    model.presetFiles.import = [] {};
    model.presetFiles.trash = [&](int index) { trash = index; };
    auto panel = hba::kit::makeLibrary(context);
    panel->setBounds(0, 0, 1000, 400);
    panel->tick();
    const auto& children = panel->children();
    const auto grid = std::find_if(children.begin(), children.end(), [](auto* f) { return f->name() == "Presets"; });
    REQUIRE(grid != children.end());
    auto pick = [&](int column) {
        visage::MouseEvent press;
        press.button_id = visage::kMouseButtonLeft;
        press.position = {static_cast<float>(50 + 226 * column), 10};
        (*grid)->mouseDown(press);
        REQUIRE(model.picked == column);
    };
    auto requestTrash = [&] {
        trash = -1;
        (*grid)->keyPress({visage::KeyCode::Delete, 0, true});
        return trash;
    };
    pick(1);
    (*grid)->keyPress({visage::KeyCode::Right, 0, true});
    CHECK(model.picked == 2);
    pick(3);
    panel->tick();
    CHECK(requestTrash() == 3);
    model.presetScan().changed();
    CHECK(requestTrash() == -1);
    panel->tick();
    CHECK(requestTrash() == 3);
    panel->setDrawing(false);
    panel->tick();
    panel->setDrawing(true);
    panel->tick();
    CHECK(requestTrash() == 3);
    model.rows[0].name = "Twin";
    model.rows.erase(model.rows.begin() + 2);
    model.picked = 2;
    model.presetScan().changed();
    panel->tick();
    CHECK(requestTrash() == 2);
    model.loadPreset(0);
    CHECK(requestTrash() == -1);
    panel->tick();
    CHECK(requestTrash() == -1);
    model.loadPreset(1);
    panel->tick();
    CHECK(requestTrash() == 1);
    model.rows.erase(model.rows.begin() + 1);
    model.rows[0].name = "Init";
    model.picked = -1;
    model.presetScan().changed();
    panel->tick();
    CHECK(requestTrash() == -1);
}

TEST_CASE("Reopening the library reuses one list and the outstanding fingerprint work until a rescan", "[library]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto processor = makeProcessor();
    class CountingModel final : public hba::host::StudioPluginModel<dp::ui::Model, dp::PluginProcessor, dp::ParamId> {
      public:
        explicit CountingModel(dp::PluginProcessor& p) : StudioPluginModel(p, [](dp::ParamId) { return true; }) {}
        const dp::ui::Visuals& visuals() const override { return visuals_; }
        void refreshVisuals() override {}
        std::vector<hba::kit::PresetInfo> presets() const override {
            ++lists;
            return StudioPluginModel::presets();
        }
        mutable int lists = 0;

      private:
        dp::ui::Visuals visuals_{};
    } model(*processor);
    juce::Component parent;
    hba::host::PresetLibrary files(processor->programs, model, parent);
    hba::kit::Context context(model);
    int prepared = 0;
    int version = 1;
    std::mutex measuring;
    hba::kit::LibraryPrints prints;
    prints.prepare = [&](int index, std::uint64_t& key, std::function<hba::kit::Print()>& job) {
        ++prepared;
        key = static_cast<std::uint64_t>(version * 100000 + index);
        job = [&measuring] {
            const std::lock_guard lock(measuring);
            return hba::kit::Print{};
        };
        return true;
    };
    const auto count = static_cast<int>(processor->presets.all().size());
    REQUIRE(count > 1);
    auto panel = hba::kit::makeLibrary(context, prints);
    {
        // No fingerprint can finish on the opening tick, even on a fast worker.
        const std::lock_guard lock(measuring);
        panel->tick();
    }
    CHECK(hba::kit::unshownPrints() == count);
    CHECK(model.lists == 1);
    CHECK(prepared == count);
    panel->setDrawing(false);
    panel->tick();
    CHECK(hba::kit::unshownPrints() == 0);
    panel->setDrawing(true);
    panel->tick();
    CHECK(model.lists == 1);
    CHECK(prepared == count);
    REQUIRE(model.presetScan().printKeys.size() == processor->presets.all().size());
    CHECK(model.presetScan().printKeys.front() == 100000);
    CountingModel reopened(*processor);
    CHECK(&reopened.presetScan() == &model.presetScan());
    ++version;
    processor->presets.scan();
    CHECK(reopened.presetScan().printKeys.empty());
    const auto& children = panel->children();
    const auto grid =
        std::find_if(children.begin(), children.end(), [](auto* frame) { return frame->name() == "Presets"; });
    REQUIRE(grid != children.end());
    const visage::KeyEvent next(visage::KeyCode::Right, 0, true);
    const auto previous = model.presetName();
    (*grid)->keyPress(next);
    CHECK(model.presetName() == previous);
    panel->tick();
    CHECK(model.lists == 2);
    CHECK(prepared == 2 * count);
    REQUIRE(model.presetScan().printKeys.size() == processor->presets.all().size());
    CHECK(model.presetScan().printKeys.front() == 200000);
    (*grid)->keyPress(next);
    CHECK(model.presetName() != previous);
    panel.reset();
    CHECK(hba::kit::unshownPrints() == 0);
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<dp::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] {
              dp::ui::Visuals visuals;
              proc->analysis.update(visuals, 0.016f);
              return visuals.engine.modPhase[0];
          }) == "");
}
