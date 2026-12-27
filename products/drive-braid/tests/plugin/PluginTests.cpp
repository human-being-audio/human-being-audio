// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "../../ui/src/pen.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/dsp/crossover.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/host/held_keys_probe.h>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/render_quality_probe.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

namespace {
using Specs = std::remove_const_t<decltype(xd::kParams)>;
using Snapshotter = hba::host::ParameterSnapshotter<xd::Params, decltype(xd::kParams)>;
using State = const juce::AudioProcessorValueTreeState&;
static_assert(std::is_constructible_v<Snapshotter, State, Specs&>);
static_assert(std::is_constructible_v<Snapshotter, State, const Specs&>);
static_assert(!std::is_constructible_v<Snapshotter, State, Specs&&>);
static_assert(!std::is_constructible_v<Snapshotter, State, const Specs&&>);

std::unique_ptr<xd::PluginProcessor> makeProcessor() { return std::make_unique<xd::PluginProcessor>(); }

float playedNow(xd::PluginProcessor& proc, xd::ParamId id) {
    xd::ui::Visuals visuals;
    proc.analysis.update(visuals, 0.016f);
    return visuals.engine.played[static_cast<std::size_t>(id)];
}

// A host restore of a session that carries nothing: every parameter, route, name and curve at its default.
void restoreDefaults(xd::PluginProcessor& proc) {
    juce::MemoryBlock blob;
    xd::PluginProcessor::copyXmlToBinary(*juce::ValueTree(proc.state.state.getType()).createXml(), blob);
    proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
}

std::unique_ptr<xd::PluginProcessor> saveAndRestore(xd::PluginProcessor& proc) {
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
    std::array<int, xd::kParamCount> open{};
    int begun = 0, faults = 0;
    std::array<float, xd::kParamCount> lastValue{};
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

TEST_CASE("Host program names and recalls match the committed program order", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000, 128);
    std::ifstream program(std::filesystem::path(XD_PRESET_DIR) / "programs.txt");
    REQUIRE(program.good());
    std::string file;
    int i = 0;
    while (std::getline(program, file)) {
        std::ifstream input(std::filesystem::path(XD_PRESET_DIR) / file);
        std::stringstream text;
        text << input.rdbuf();
        auto preset = xd::parsePreset(text.str());
        REQUIRE(preset);
        REQUIRE(i < proc->getNumPrograms());
        CHECK(proc->getProgramName(i).toStdString() == preset->name);
        proc->setCurrentProgram(i);
        CHECK(proc->presets.currentName() == preset->name);
        CHECK(proc->routes() == preset->routes);
        ++i;
    }
    CHECK(proc->getNumPrograms() == i);
}

TEST_CASE("Drive Braid loads and processes every factory preset", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    const auto& bank = proc->presets.all();
    REQUIRE_FALSE(bank.empty());

    // Every file in presets/ is in the bank: none failed to parse.
    std::size_t files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(XD_PRESET_DIR))
        files += entry.path().extension() == ".json" ? 1u : 0u;
    const auto factory = static_cast<std::size_t>(
        std::count_if(bank.begin(), bank.end(), [](const xd::Preset& p) { return p.category != "User"; }));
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
        for (const auto& s : xd::kParams) {
            if (!xd::presetCarries(s.id))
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

TEST_CASE("Night Bus and Freight keep the weight of a bass with a strong eighth harmonic", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr int block = 256;
    constexpr double rate = 48000.0;
    const auto coefs = hba::dsp::Bw4Coefs::make(4000.0, rate);
    for (const auto* name : {"Night Bus", "Freight"}) {
        CAPTURE(name);
        auto proc = makeProcessor();
        const auto& bank = proc->presets.all();
        const auto it = std::find_if(bank.begin(), bank.end(),
                                     [name](const auto& p) { return p.category != "User" && p.name == name; });
        REQUIRE(it != bank.end());
        proc->presets.load(static_cast<int>(it - bank.begin()));
        proc->prepareToPlay(rate, block);

        juce::AudioBuffer<float> audio(2, block);
        juce::MidiBuffer midi;
        std::array<hba::dsp::SvfState, 2> treble;
        double power = 0.0, bright = 0.0;
        for (int start = 0; start < 2 * rate; start += block) {
            for (int i = 0; i < block; ++i) {
                const double phase = juce::MathConstants<double>::twoPi * 110.0 * (start + i) / rate;
                const auto sample = static_cast<float>(0.35 * std::sin(phase) + 0.2 * std::sin(8.0 * phase));
                audio.setSample(0, i, sample);
                audio.setSample(1, i, sample);
            }
            proc->processBlock(audio, midi);
            for (int i = 0; i < block; ++i) {
                const double y = audio.getSample(0, i);
                const double high = treble[1].highpass(coefs.second, treble[0].highpass(coefs.first, y));
                power += y * y;
                bright += high * high;
            }
        }
        INFO("Back off the fold and mid feed if bass harmonics spray above 4 kHz");
        REQUIRE(power > 0.0);
        CHECK(bright / power < 0.0025);
    }
}

TEST_CASE("The state round-trips parameters, routes, macro names, curves and the preset's name", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);

    // Every parameter somewhere other than its default.
    for (const auto& s : xd::kParams) {
        auto* p = proc->state.getParameter(xd::toJuce(s.key));
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(xd::toNormalised(s, s.def) < 0.5f ? 0.8f : 0.2f);
    }
    proc->curves.set(0, hba::dsp::curves::rampUp());
    proc->curves.set(3, hba::dsp::curves::square());
    auto routes = proc->routes();
    routes[30] = xd::makeRoute(xd::ModSource::mod3, xd::ParamId::midHigh, -0.25f,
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
    for (const auto& s : xd::kParams) {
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
    routes[20] = xd::makeRoute(xd::ModSource::mod2, xd::ParamId::highSplit, 0.4f, {}, xd::ModSource::wheel);
    routes[21] = xd::makeRoute(xd::ModSource::env, xd::ParamId::fold, -0.6f,
                               hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth},
                                                     {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}),
                               xd::ModSource::macro5);
    proc->setRoutes(routes);
    REQUIRE(proc->routes()[20].scaled());

    const auto restored = saveAndRestore(*proc);
    const auto got = restored->routes();
    CHECK(got[20].source == xd::ModSource::mod2);
    CHECK(got[20].via == xd::ModSource::wheel);
    CHECK(got[20].amount == Catch::Approx(0.4f));
    CHECK(got[21].via == xd::ModSource::macro5);
    CHECK(got == routes);

    // The same through the editor's model, as one undo step.
    xd::PluginModel model(*restored);
    CHECK(model.routesVia());
    auto route = model.modRoute(20);
    route.via = xd::ModSource::pressure;
    model.beginMatrixEdit();
    model.setModRoute(20, route);
    model.endMatrixEdit();
    CHECK(saveAndRestore(*restored)->routes()[20].via == xd::ModSource::pressure);
    model.undo();
    CHECK(restored->routes()[20].via == xd::ModSource::wheel);
}

TEST_CASE("A session restores from the defaults: what it does not carry takes its default", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    if (auto* p = proc->state.getParameter("lowMid"))
        p->setValueNotifyingHost(0.9f);
    auto routes = proc->routes();
    routes[31] = xd::makeRoute(xd::ModSource::env, xd::ParamId::mix, 0.5f);
    proc->setRoutes(routes);
    proc->curves.set(1, hba::dsp::curves::square());
    for (const auto key : {"shape", "lowWet", "midWet", "highWet", "point1", "point16"}) {
        auto* p = proc->state.getParameter(key);
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(0.75f);
    }
    // A session that carries one parameter and nothing else.
    juce::ValueTree session(proc->state.state.getType());
    juce::ValueTree param("PARAM");
    param.setProperty("id", "bias", nullptr);
    param.setProperty("value", 0.71f, nullptr);
    session.appendChild(param, nullptr);
    juce::MemoryBlock blob;
    proc->copyXmlToBinary(*session.createXml(), blob);
    proc->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    const auto params = proc->currentParams();
    CHECK(params[xd::ParamId::bias] == Catch::Approx(0.71f).margin(1e-5f));
    for (const auto& s : xd::kParams)
        if (s.id >= xd::ParamId::shape)
            CHECK(params[s.id] == s.def);
    CHECK(params[xd::ParamId::lowMid] == Catch::Approx(xd::spec(xd::ParamId::lowMid).def).margin(1e-5f));
    CHECK(proc->routes() == xd::defaultRoutes());
    CHECK(proc->macroNames() == xd::defaultMacroNames());
    CHECK(proc->curves.all() == xd::defaultModCurves());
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
    for (const auto& s : xd::kParams) {
        INFO(std::string(s.key));
        CHECK(restored[s.id] == Catch::Approx(s.def).epsilon(1e-4).margin(1e-5));
    }
    CHECK(proc->routes() == xd::defaultRoutes());
    CHECK(proc->macroNames() == xd::defaultMacroNames());
}

TEST_CASE("The session remembers Monitor but choosing another sound clears it", "[plugin][monitor]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    auto* monitor = proc->state.getParameter("monitor");
    REQUIRE(monitor != nullptr);
    monitor->setValueNotifyingHost(1.f);
    juce::MemoryBlock session;
    proc->getStateInformation(session);
    proc->presets.load(1);
    CHECK(monitor->getValue() == 0.f);
    proc->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    CHECK(monitor->getValue() == 1.f);
    xd::Preset sound;
    sound.params[xd::ParamId::monitor] = 2.f;
    CHECK(xd::serialisePreset(sound).find("\"monitor\"") == std::string::npos);
}

TEST_CASE("Host parameters keep their indices and expose the new controls after setup", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    const auto& all = proc->getParameters();
    REQUIRE(all.size() == xd::kParamCount + hba::core::kDepthSlots);
    int automatable = 0;
    for (int i = 0; i < xd::kParamCount; ++i) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(all[i]);
        REQUIRE(p != nullptr);
        CHECK(p->getParameterID().toStdString() == std::string(xd::kParams[static_cast<std::size_t>(i)].key));
        automatable += p->isAutomatable() ? 1 : 0;
        CHECK(p->isAutomatable() == xd::kParams[static_cast<std::size_t>(i)].automatable);
    }
    CHECK(automatable == xd::kAutomatableCount);
    CHECK(all[95]->getName(100).toStdString() == "Shape");
}

TEST_CASE("Typed values: the host reads what the editor reads, and every parameter's text reads back", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    const auto typed = [&](const char* id, const char* text) {
        auto* p = proc->state.getParameter(id);
        REQUIRE(p != nullptr);
        return p->convertFrom0to1(p->getValueForText(text));
    };
    CHECK(typed("highSplit", "2.4k") == Catch::Approx(2400.0f).margin(0.5f));
    CHECK(typed("lowSplit", "82 Hz") == Catch::Approx(82.0f).margin(0.01f));
    CHECK(typed("lowSplit", "A3") == Catch::Approx(220.0f).margin(0.05f));
    CHECK(typed("envRelease", "0.5 s") == Catch::Approx(500.0f).margin(0.5f));
    CHECK(typed("outputGain", "-3 dB") == Catch::Approx(-3.0f).margin(0.01f));
    CHECK(typed("lowMid", "40%") == Catch::Approx(0.4f).margin(1e-4f));
    CHECK(std::lround(typed("solo", "Low + High")) == 5);
    CHECK(std::lround(typed("envSource", "Sidechain")) == static_cast<long>(xd::EnvSource::sidechain));
    CHECK(std::lround(typed("limit", "On")) == 1);

    // What the host shows for a value is what the editor shows, and typing it back gives the value that shows it.
    for (const auto& s : xd::kParams) {
        auto* p = proc->state.getParameter(xd::toJuce(s.key));
        REQUIRE(p != nullptr);
        for (float norm : {0.0f, 0.13f, 0.25f, 0.5f, 0.77f, 1.0f}) {
            const float real = p->convertFrom0to1(norm);
            const auto text = p->getText(p->convertTo0to1(real), 64);
            INFO(std::string(s.key) << " at " << norm << " reads \"" << text.toStdString() << "\"");
            CHECK(text.toStdString() == xd::formatValue(s, real));
            const float back = p->getValueForText(text);
            const auto parsed = xd::parseValueText(s, text.toStdString());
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
        xd::PluginModel model(*proc);
        model.begin(xd::ParamId::lowSplit);
        model.set(xd::ParamId::lowSplit, 1000000.0f);
        CHECK(counter.lastValue[static_cast<std::size_t>(xd::ParamId::lowSplit)] == 1.0f);
        model.set(xd::ParamId::lowSplit, 800.0f);
        model.set(xd::ParamId::lowSplit, 400.0f);
        CHECK(counter.open[static_cast<std::size_t>(xd::ParamId::lowSplit)] == 1);
        model.end(xd::ParamId::lowSplit);
        CHECK(counter.stillOpen() == 0);

        // A handle that moves two parameters: one gesture each, one undo step.
        model.beginPair(xd::ParamId::highSplit, xd::ParamId::midHigh);
        model.set(xd::ParamId::highSplit, 3000.0f);
        model.set(xd::ParamId::midHigh, 0.7f);
        CHECK(counter.open[static_cast<std::size_t>(xd::ParamId::highSplit)] == 1);
        CHECK(counter.open[static_cast<std::size_t>(xd::ParamId::midHigh)] == 1);
        model.endPair(xd::ParamId::highSplit, xd::ParamId::midHigh);
        CHECK(counter.stillOpen() == 0);
        model.undo();
        CHECK(model.get(xd::ParamId::highSplit) == Catch::Approx(xd::spec(xd::ParamId::highSplit).def).epsilon(1e-4));
        CHECK(model.get(xd::ParamId::midHigh) == Catch::Approx(xd::spec(xd::ParamId::midHigh).def).margin(1e-4f));

        for (int i = 0; i < 3; ++i) {
            model.beginNudge(xd::ParamId::mix);
            model.set(xd::ParamId::mix, model.get(xd::ParamId::mix) - 0.05f);
            model.end(xd::ParamId::mix);
        }
        // The kit's interface, by index, reaches the same parameters.
        const int quality = static_cast<int>(xd::ParamId::quality);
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
        model.setModRoute(31, xd::makeRoute(xd::ModSource::env, xd::ParamId::lowMid, 0.5f));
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

TEST_CASE("MIDI moves the curve and splits through the routes it shows: bend, wheel, slide, pressure and CC121",
          "[plugin]") {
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
    const auto defaults = xd::Params::defaults();
    const double octave = 2.0;
    CHECK(playedNow(*proc, xd::ParamId::lowSplit) ==
          Catch::Approx(octave * defaults[xd::ParamId::lowSplit]).epsilon(0.01));
    CHECK(playedNow(*proc, xd::ParamId::highSplit) ==
          Catch::Approx(octave * octave * defaults[xd::ParamId::highSplit]).epsilon(0.01));
    CHECK(playedNow(*proc, xd::ParamId::drive) == Catch::Approx(defaults[xd::ParamId::drive] + 7.2f).margin(0.01f));
    CHECK(playedNow(*proc, xd::ParamId::fold) == Catch::Approx(0.55f).margin(0.01f));

    juce::MidiBuffer resetMidi;
    resetMidi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0);
    audio.clear();
    proc->processBlock(audio, resetMidi);
    settle();
    CHECK(playedNow(*proc, xd::ParamId::lowSplit) == Catch::Approx(defaults[xd::ParamId::lowSplit]).epsilon(0.01));
    CHECK(playedNow(*proc, xd::ParamId::highSplit) == Catch::Approx(defaults[xd::ParamId::highSplit]).epsilon(0.01));
    CHECK(playedNow(*proc, xd::ParamId::lowMid) == Catch::Approx(defaults[xd::ParamId::lowMid]).margin(0.01f));
}

TEST_CASE("A learned controller moves its control in a block with no samples, which some hosts send",
          "[plugin][midi-learn]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    auto& table = proc->midiLearn().table();
    const int cutoff = table.indexOf("lowSplit");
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
    routes[31] = xd::makeRoute(xd::ModSource::key, xd::ParamId::highSplit, 1.0f);
    proc->setRoutes(routes);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 72, 0.8f), 0); // an octave above middle C
    for (int i = 0; i < 200; ++i) {
        audio.clear();
        proc->processBlock(audio, midi);
        midi.clear();
    }
    xd::ui::Visuals visuals;
    proc->analysis.update(visuals, 0.016f);
    CHECK(visuals.engine.note == 72);
    CHECK(visuals.engine.noteHeld);
    CHECK(visuals.engine.played[static_cast<std::size_t>(xd::ParamId::highSplit)] ==
          Catch::Approx(2.0f * xd::spec(xd::ParamId::highSplit).def).epsilon(0.01));
}

TEST_CASE("Undo, redo and A/B hold parameters, routes, macro names and curves", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    xd::PluginModel model(*proc);
    CHECK_FALSE(model.canUndo());

    const float x0 = model.get(xd::ParamId::bias);
    model.begin(xd::ParamId::bias);
    model.set(xd::ParamId::bias, 0.9f);
    model.end(xd::ParamId::bias);
    CHECK(model.canUndo());

    // A matrix edit is one undo step; one that changes nothing leaves none.
    const auto routesBefore = proc->routes();
    const auto namesBefore = proc->macroNames();
    model.beginMatrixEdit();
    model.setModRoute(31, xd::makeRoute(xd::ModSource::env, xd::ParamId::lowMid, 0.5f));
    model.endMatrixEdit();
    CHECK(proc->routes()[31].source == xd::ModSource::env);
    model.setMacroName(0, "Snarl");
    CHECK(proc->macroNames()[0] == "Snarl");
    CHECK(model.macroName(0) == "Snarl");

    model.undo();
    CHECK(proc->macroNames() == namesBefore);
    model.undo();
    CHECK(proc->routes() == routesBefore);
    model.undo();
    CHECK(model.get(xd::ParamId::bias) == Catch::Approx(x0).margin(1e-4f));
    CHECK_FALSE(model.canUndo());
    model.redo();
    CHECK(model.get(xd::ParamId::bias) == Catch::Approx(0.9f).margin(1e-4f));

    const auto depth = model.canUndo();
    model.beginMatrixEdit();
    model.endMatrixEdit();
    CHECK(model.canUndo() == depth);

    // A gesture that ends where it began leaves no step.
    model.undo();
    REQUIRE_FALSE(model.canUndo());
    model.begin(xd::ParamId::fold);
    model.end(xd::ParamId::fold);
    CHECK_FALSE(model.canUndo());

    // A/B: B starts as A; edits on B leave A as it was.
    const float resA = model.get(xd::ParamId::lowMid);
    model.toggleAB();
    CHECK(model.isSlotB());
    CHECK(model.get(xd::ParamId::lowMid) == Catch::Approx(resA).margin(1e-4f));
    model.begin(xd::ParamId::lowMid);
    model.set(xd::ParamId::lowMid, 0.05f);
    model.end(xd::ParamId::lowMid);
    model.setModRoute(30, xd::makeRoute(xd::ModSource::mod2, xd::ParamId::mix, 0.3f, {}, xd::ModSource::wheel));
    model.toggleAB();
    CHECK_FALSE(model.isSlotB());
    CHECK(model.get(xd::ParamId::lowMid) == Catch::Approx(resA).margin(1e-4f));
    CHECK_FALSE(proc->routes()[30].active());
    model.toggleAB();
    CHECK(model.get(xd::ParamId::lowMid) == Catch::Approx(0.05f).margin(1e-4f));
    CHECK(proc->routes()[30].via == xd::ModSource::wheel);
}

TEST_CASE("Undo and A/B belong to the processor: they outlive the editor's model", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    const float start = proc->currentParams()[xd::ParamId::lowMid];
    {
        xd::PluginModel model(*proc);
        model.begin(xd::ParamId::lowMid);
        model.set(xd::ParamId::lowMid, 0.85f);
        model.end(xd::ParamId::lowMid);
    }
    xd::PluginModel reopened(*proc);
    REQUIRE(reopened.canUndo());
    reopened.undo();
    CHECK(reopened.get(xd::ParamId::lowMid) == Catch::Approx(start).margin(1e-4f));
}

TEST_CASE("Nudges coalesce into one undo step, a curve edit is one, and loading a session clears history", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    xd::PluginModel model(*proc);
    const float start = model.get(xd::ParamId::lowMid);
    model.begin(xd::ParamId::lowMid);
    model.set(xd::ParamId::lowMid, start + 0.1f);
    model.set(xd::ParamId::lowMid, start);
    model.end(xd::ParamId::lowMid);
    CHECK_FALSE(model.canUndo());

    for (int i = 0; i < 5; ++i) {
        model.beginNudge(xd::ParamId::lowMid);
        model.set(xd::ParamId::lowMid, model.get(xd::ParamId::lowMid) + 0.01f);
        model.end(xd::ParamId::lowMid);
    }
    model.undo();
    CHECK(model.get(xd::ParamId::lowMid) == Catch::Approx(start).margin(1e-4f));
    CHECK_FALSE(model.canUndo());

    model.beginCurveEdit();
    model.setModCurve(1, hba::dsp::curves::square());
    model.setModCurve(1, hba::dsp::curves::triangle());
    model.endCurveEdit();
    model.undo();
    CHECK(model.modCurve(1) == xd::defaultModCurves()[1]);

    // Quality is the session's CPU, not the sound: it leaves no undo step.
    model.begin(xd::ParamId::quality);
    model.set(xd::ParamId::quality, 2.0f);
    model.end(xd::ParamId::quality);
    CHECK_FALSE(model.canUndo());

    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    model.begin(xd::ParamId::fold);
    model.set(xd::ParamId::fold, 0.9f);
    model.end(xd::ParamId::fold);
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

TEST_CASE("A bypassed Drive Braid meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<xd::PluginProcessor>();
    const auto take = hba::host::meterBypassed<xd::ui::Visuals>(*proc);
    REQUIRE(take.played.sounding);
    CHECK(take.faults() == "");
    const auto& played = take.playedFrame.engine;
    const auto& rest = take.bypassedFrame.engine;
    CHECK(rest.sampleRate == 48000.0f);
    CHECK(rest.oversampling == played.oversampling);
    CHECK(rest.envLevel == 0.0f);
    for (const float peak : rest.stemPeaks)
        CHECK(peak == 0.0f);
}

TEST_CASE("Drive Braid on a mono track outputs stereo, with or without its sidechain", "[plugin]") {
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
    auto proc = makeProcessor();
    using Set = juce::AudioChannelSet;
    REQUIRE(proc->setBusesLayout(layoutOf(Set::mono(), Set::stereo(), Set::stereo())));
    auto* p = proc->state.getParameter("envSource");
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(xd::EnvSource::sidechain)));
    proc->prepareToPlay(48000.0, 256);
    juce::AudioBuffer<float> buf(3, 256);
    juce::MidiBuffer midi;
    for (int b = 0; b < 48; ++b) {
        buf.clear();
        for (int i = 0; i < 256; ++i)
            buf.setSample(1, i,
                          0.7f * std::sin(2.0f * 3.14159265f * 200.0f * static_cast<float>(b * 256 + i) / 48000.0f));
        proc->processBlock(buf, midi);
    }
    xd::ui::Visuals visuals;
    proc->analysis.update(visuals, 0.016f);
    CHECK(visuals.engine.envLevel > 0.2f);
}

TEST_CASE("The follower hears the sidechain when Env Source says so, and the input otherwise", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    // A loud input on one bus at a time.
    const auto envLevel = [](xd::EnvSource source, bool sidechainConnected) {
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
            for (int i = 0; i < 256; ++i) {
                const float v =
                    0.7f * std::sin(2.0f * 3.14159265f * 200.0f * static_cast<float>(b * 256 + i) / 48000.0f);
                buf.setSample(sidechainConnected ? 2 : 0, i, v);
                buf.setSample(sidechainConnected ? 3 : 1, i, v);
            }
            proc->processBlock(buf, midi);
        }
        xd::ui::Visuals visuals;
        proc->analysis.update(visuals, 0.016f);
        return visuals.engine.envLevel;
    };
    CHECK(envLevel(xd::EnvSource::sidechain, true) > 0.2f);
    CHECK(envLevel(xd::EnvSource::input, true) < 1.0e-3f);
    CHECK(envLevel(xd::EnvSource::input, false) > 0.2f);
    // Asked for a sidechain that is not connected, the follower hears the input.
    CHECK(envLevel(xd::EnvSource::sidechain, false) > 0.2f);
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

TEST_CASE("Dry arrives through both all-passes and DC rejection at the reported processing latency", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    proc->state.getParameter("mix")->setValueNotifyingHost(0);
    proc->prepareToPlay(48000, 512);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    buf.clear();
    for (int ch = 0; ch < 2; ++ch)
        buf.setSample(ch, 0, 0.25f);
    proc->processBlock(buf, midi);

    // The crossover all-passes and the DC blocker have frequency-dependent phase.
    // They are part of the sound, separate from host delay compensation.
    const auto p = xd::Params::defaults();
    hba::dsp::Oversampler sampler;
    sampler.prepare(4);
    hba::dsp::Limiter limiter;
    limiter.prepare(48000);
    CHECK(proc->getLatencySamples() == sampler.latencySamples() + limiter.latency());
    const auto low = hba::dsp::butterworth(p[xd::ParamId::lowSplit], 192000.0);
    const auto high = hba::dsp::butterworth(p[xd::ParamId::highSplit], 192000.0);
    const double gain = hba::dsp::dbToGain(p[xd::ParamId::outputGain]);
    hba::dsp::Lr4Allpass a, b;
    hba::dsp::DcBlocker dc;
    dc.prepare(5.0, 48000);
    double worst = 0;
    for (int i = 0; i < 512; ++i) {
        double expected = 0;
        if (i >= limiter.latency()) {
            std::array<float, 4> block{};
            sampler.up(i == limiter.latency() ? 0.25f : 0.0f, block.data());
            for (auto& x : block)
                x = static_cast<float>(b.process(high, a.process(low, x)));
            expected = gain * dc.process(sampler.down(block.data()));
        }
        worst = std::max(worst, std::abs(expected - buf.getSample(0, i)));
    }
    CHECK(worst < 1.e-6);
}

TEST_CASE("Notes and controllers played during bypass survive the return to wet", "[plugin][bypass]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000, 512);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    buf.clear();
    midi.addEvent(juce::MidiMessage::noteOn(1, 48, 1.f), 12);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 99), 99);
    proc->processBlockBypassed(buf, midi);
    proc->processBlock(buf, midi);
    xd::ui::Visuals visuals;
    proc->analysis.update(visuals, 0.016f);
    CHECK(visuals.engine.noteHeld);
    CHECK(visuals.engine.note == 48);
    CHECK(visuals.engine.source[static_cast<std::size_t>(xd::ModSource::wheel)] == Catch::Approx(99.0 / 127.0));
}

TEST_CASE("A late controller leaves the previous slices' stem peaks visible", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    std::array<float, 7> reference{};
    for (bool sliced : {false, true}) {
        auto proc = makeProcessor();
        proc->prepareToPlay(48000, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        buf.clear();
        buf.setSample(0, 12, 0.85f);
        if (sliced)
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 99), 510);
        proc->processBlock(buf, midi);
        xd::ui::Visuals visuals;
        proc->analysis.update(visuals, 0.016f);
        if (!sliced) {
            reference = visuals.engine.stemPeaks;
            REQUIRE(reference[2] > 0.25f);
        } else
            CHECK(visuals.engine.stemPeaks == reference);
    }
}

TEST_CASE("The meters and the report reach the editor's model", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    xd::Analysis analysis;
    std::vector<float> in(256, 0.0f), out(256, 0.0f);
    in[100] = 0.9f;
    out[30] = -0.5f;
    analysis.push(in.data(), in.data(), out.data(), out.data(), 256);
    xd::TelemetrySnapshot snap{};
    snap.inPeakL = 0.9f;
    snap.inPeakR = 0.9f;
    analysis.setTelemetry(snap);
    xd::ui::Visuals visuals;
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
        xd::PluginModel model(*proc);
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
        CHECK(model.oversampling() == xd::kQualityFactors[q < 0.5f ? 0u : 2u]);
        CHECK(model.filterRate() == 96000.0 * model.oversampling());
        CHECK(model.visuals().latencySamples == proc->getLatencySamples());
        CHECK(model.visuals().engine.active);
        CHECK(model.sounding());
    }
}

TEST_CASE("Drive Braid tells the host the engine's tail at its current settings", "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 512);
    proc->setRoutes(xd::ModRoutes{});
    CHECK(proc->getTailLengthSeconds() == xd::Engine::tailSeconds());
}

TEST_CASE("Drive Braid bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    hba::host::BounceSetup setup;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        setParameter(p, "motion", 0.0f);
        setParameter(p, "drive", 25.0f);
        setParameter(p, "fold", 0.73f);
        setParameter(p, "inputGain", 8.0f);
    };
    const auto make = [] { return std::make_unique<xd::PluginProcessor>(); };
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

TEST_CASE("A final bypassed hit survives the wet path priming across short MIDI slices", "[plugin][bypass]") {
    juce::ScopedJuceInitialiser_GUI gui;
    for (float q : {0.0f, 0.5f, 1.0f}) {
        auto proc = makeProcessor();
        proc->state.getParameter("quality")->setValueNotifyingHost(q);
        proc->prepareToPlay(48000, 64);
        const int delay = proc->getLatencySamples();
        juce::AudioBuffer<float> buf(2, 64);
        juce::MidiBuffer midi;
        buf.clear();
        buf.setSample(0, 63, 0.45f);
        buf.setSample(1, 63, -0.32f);
        proc->processBlockBypassed(buf, midi);
        for (int n = 0; n < delay + 256; n += 64) {
            buf.clear();
            midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 85), 17);
            proc->processBlock(buf, midi);
            for (int i = 0; i < 64; ++i) {
                const bool hit = n + i == delay - 1;
                REQUIRE(buf.getSample(0, i) == (hit ? 0.45f : 0.0f));
                REQUIRE(buf.getSample(1, i) == (hit ? -0.32f : 0.0f));
            }
        }
    }
}

TEST_CASE("A zero-frame MIDI flush delivers key releases and controllers without echoing them",
          "[plugin][continuity]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000, 64);
    juce::AudioBuffer<float> audio(2, 64), flush(2, 0);
    juce::MidiBuffer midi;
    audio.clear();
    midi.addEvent(juce::MidiMessage::noteOn(1, 56, 1.f), 0);
    proc->processBlock(audio, midi);
    midi.addEvent(juce::MidiMessage::noteOff(1, 56), 0);
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
    proc->processBlock(flush, midi);
    CHECK(midi.isEmpty());
    midi.clear();
    proc->processBlock(audio, midi);
    xd::ui::Visuals visuals;
    proc->analysis.update(visuals, 0.016f);
    CHECK_FALSE(visuals.engine.noteHeld);
    CHECK(visuals.engine.source[static_cast<std::size_t>(xd::ModSource::wheel)] == 1.0f);
}

TEST_CASE("Sync keeps moving through a tempo-only playhead and follows host seeks", "[plugin][continuity]") {
    juce::ScopedJuceInitialiser_GUI gui;
    struct Head final : juce::AudioPlayHead {
        PositionInfo position;
        juce::Optional<PositionInfo> getPosition() const override { return position; }
    } head;
    head.position.setBpm(120);
    head.position.setIsPlaying(true);
    auto proc = makeProcessor();
    restoreDefaults(*proc);
    proc->prepareToPlay(48000, 240);
    proc->setPlayHead(&head);
    juce::AudioBuffer<float> audio(2, 240);
    juce::MidiBuffer midi;
    const auto lastTick = [&] {
        audio.clear();
        midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 13), 45);
        proc->processBlock(audio, midi);
        xd::ui::Visuals visuals;
        proc->analysis.update(visuals, 0.016f);
        return visuals.engine.modClock[0];
    };
    const double start = lastTick();
    CHECK(lastTick() == Catch::Approx(start + 0.01).margin(1.e-10));
    head.position.setPpqPosition(12.0);
    CHECK(lastTick() == Catch::Approx(12.0 + start).margin(1.e-10));
    head.position.setPpqPosition(0.0);
    CHECK(lastTick() == Catch::Approx(start).margin(1.e-10));
    proc->setPlayHead(nullptr);
}

TEST_CASE("A long mono-to-stereo bounce hears the sidechain across MIDI and scratch boundaries",
          "[plugin][continuity]") {
    juce::ScopedJuceInitialiser_GUI gui;
    using Set = juce::AudioChannelSet;
    for (const auto& sidechain : {Set::mono(), Set::stereo()}) {
        CAPTURE(sidechain.size());
        auto proc = makeProcessor();
        REQUIRE(proc->setBusesLayout(layoutOf(Set::mono(), Set::stereo(), sidechain)));
        proc->state.getParameter("envSource")->setValueNotifyingHost(1.0f);
        proc->prepareToPlay(48000, 64);
        constexpr int frames = 8193;
        juce::AudioBuffer<float> audio(1 + sidechain.size(), frames);
        audio.clear();
        for (int i = frames - 1600; i < frames; ++i)
            audio.setSample(1, i, 0.8f);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 52, 0.5f), 29);
        midi.addEvent(juce::MidiMessage::noteOff(1, 52), frames - 451);
        proc->processBlock(audio, midi);
        CHECK(midi.isEmpty());
        xd::ui::Visuals visuals;
        proc->analysis.update(visuals, 0.016f);
        CHECK(visuals.engine.envLevel > 0.2f);
        CHECK(audio.getMagnitude(0, 0, frames) == 0.0f);
        CHECK(audio.getMagnitude(1, 0, frames) == 0.0f);
    }
}

TEST_CASE("Invalid samples stay out of the dry delay on both sides of bypass", "[plugin][continuity]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000, 64);
    const int delay = proc->getLatencySamples();
    juce::AudioBuffer<float> first(2, 64), second(2, delay + 1);
    juce::MidiBuffer midi;
    first.clear();
    first.setSample(0, 63, std::numeric_limits<float>::quiet_NaN());
    proc->processBlock(first, midi);
    second.clear();
    second.setSample(1, delay, std::numeric_limits<float>::infinity());
    proc->processBlockBypassed(second, midi);
    CHECK(second.getSample(0, delay - 1) == 0.0f);
    second.clear();
    proc->processBlock(second, midi);
    CHECK(second.getSample(1, delay - 1) == 0.0f);
}

TEST_CASE("Trace and a fast Drive Braid stroke each take one Undo and the points survive a host save",
          "[plugin][draw]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    xd::PluginModel model(*proc);
    xd::ui::Context ctx(model);
    const auto initial = proc->currentParams();
    xd::ui::reshape(ctx, xd::ui::Tool::trace);
    const auto traced = proc->currentParams();
    REQUIRE(traced.choice(xd::ParamId::shape) == static_cast<int>(xd::Shape::draw));
    const auto previous = xd::Circuit(initial).shape;
    for (std::size_t i = 0; i < xd::kPoints.size(); ++i)
        CHECK(traced[xd::kPoints[i]] == Catch::Approx(std::clamp(previous(xd::pointX(i)), -1., 1.)).margin(1.e-5));
    xd::ui::Stroke stroke(ctx);
    stroke.pen({1.f, 0.f});
    stroke.pen({0.f, 1.f});
    stroke.finish();
    const auto drawn = proc->currentParams();
    for (std::size_t i = 0; i < xd::kPoints.size(); ++i)
        CHECK(drawn[xd::kPoints[i]] == Catch::Approx(-xd::pointX(i)).margin(1.e-5));
    juce::MemoryBlock data;
    proc->getStateInformation(data);
    auto restored = makeProcessor();
    restored->setStateInformation(data.getData(), static_cast<int>(data.getSize()));
    CHECK(restored->currentParams() == drawn);
    model.undo();
    CHECK(proc->currentParams() == traced);
    model.undo();
    CHECK(proc->currentParams() == initial);
    model.redo();
    model.redo();
    CHECK(proc->currentParams() == drawn);
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<xd::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] {
              xd::ui::Visuals visuals;
              proc->analysis.update(visuals, 0.016f);
              return visuals.engine.modPhase[0];
          }) == "");
}
