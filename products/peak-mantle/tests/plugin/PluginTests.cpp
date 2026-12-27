// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "cr/renamed.h"

#include "../../tools/test_signal.h"

#include <hba/core/mutate.h>
#include <hba/dsp/bark_masking.h>
#include <hba/dsp/gain.h>
#include <hba/host/held_keys_probe.h>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/render_quality_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {
std::unique_ptr<cr::PluginProcessor> makeProcessor() { return std::make_unique<cr::PluginProcessor>(); }

float playedNow(cr::PluginProcessor& proc, cr::ParamId id) {
    cr::ui::Visuals visuals;
    proc.analysis.update(visuals, 0.016f);
    return visuals.engine.played[static_cast<std::size_t>(id)];
}

void restoreDefaults(cr::PluginProcessor& proc) {
    juce::MemoryBlock blob;
    cr::PluginProcessor::copyXmlToBinary(*juce::ValueTree(proc.state.state.getType()).createXml(), blob);
    proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
}

std::unique_ptr<cr::PluginProcessor> saveAndRestore(cr::PluginProcessor& proc) {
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

struct GestureCounter final : juce::AudioProcessorListener {
    std::array<int, cr::kParamCount> open{};
    int begun = 0, faults = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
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

// How often the host is told its program changed.
struct ProgramCounter final : juce::AudioProcessorListener {
    int changed = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
        changed += details.programChanged ? 1 : 0;
    }
};
} // namespace

TEST_CASE("Peak Mantle's factory presets are the host's programs, picked as the library picks them",
          "[plugin][programs]") {
    const juce::ScopedJuceInitialiser_GUI gui; // the host's picks are applied on the message thread
    const auto focus = cr::ParamId::chirpFocus;
    auto proc = makeProcessor();
    const auto& all = proc->presets.all();
    const int count = static_cast<int>(hba::product::programs.size());
    REQUIRE(count == 34);
    REQUIRE(proc->getNumPrograms() == count);
    REQUIRE(static_cast<int>(all.size()) >= count);
    for (int i = 0; i < count; ++i) {
        INFO("program " << i);
        CHECK(proc->getProgramName(i).toStdString() == all[static_cast<std::size_t>(i)].name);
    }
    CHECK(proc->getProgramName(-1).isEmpty());
    CHECK(proc->getProgramName(count).isEmpty());

    const auto factory = [&all](int index) {
        return all[static_cast<std::size_t>(index)].params[cr::ParamId::chirpFocus];
    };
    proc->setCurrentProgram(5);
    CHECK(proc->getCurrentProgram() == 5);
    CHECK(proc->presets.currentName() == all[5].name);
    CHECK(proc->currentParams()[focus] == Catch::Approx(factory(5)).epsilon(1e-3f));

    ProgramCounter counter;
    proc->addListener(&counter);
    proc->presets.load(9);
    CHECK(proc->getCurrentProgram() == 9);
    CHECK(counter.changed == 1);
    proc->presets.setCurrentName("Mine");
    CHECK(proc->getCurrentProgram() == 9);
    CHECK(counter.changed == 1);
    proc->removeListener(&counter);

    // A session saved on a program and edited after: the host setting that program again keeps the edit.
    proc->setCurrentProgram(12);
    {
        cr::PluginModel model(*proc);
        model.begin(focus);
        model.set(focus, 1234.0f);
        model.end(focus);
    }
    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    auto restored = makeProcessor();
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored->getCurrentProgram() == 12);
    restored->setCurrentProgram(12);
    CHECK(restored->currentParams()[focus] == Catch::Approx(1234.0f).epsilon(1e-2f));

    // With the editor open a pick is one undo step, and Undo takes the program back too.
    auto edited = makeProcessor();
    cr::PluginModel model(*edited);
    const hba::host::ProgramRoute route(edited->programs, [&model](int index) { model.loadPreset(index); });
    edited->setCurrentProgram(3);
    edited->setCurrentProgram(20);
    CHECK(edited->currentParams()[focus] == Catch::Approx(factory(20)).epsilon(1e-3f));
    model.undo();
    CHECK(edited->getCurrentProgram() == 3);
    CHECK(edited->currentParams()[focus] == Catch::Approx(factory(3)).epsilon(1e-3f));
}

TEST_CASE("Peak Mantle loads and processes every factory preset", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    const auto& bank = proc->presets.all();
    REQUIRE_FALSE(bank.empty());

    std::size_t files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(CR_PRESET_DIR))
        files += entry.path().extension() == ".json" ? 1u : 0u;
    const auto factory = static_cast<std::size_t>(
        std::count_if(bank.begin(), bank.end(), [](const cr::Preset& p) { return p.category != "User"; }));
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
        for (const auto& s : cr::kParams) {
            if (!cr::presetCarries(s.id))
                continue;
            INFO(std::string(s.key));
            CHECK(params[s.id] == Catch::Approx(bank[idx].params[s.id]).epsilon(1e-4).margin(1e-4));
        }
        for (int b = 0; b < 8; ++b) {
            for (int i = 0; i < 256; ++i) {
                const float t = static_cast<float>(b * 256 + i) / 48000.0f;
                const float v = 0.45f * std::sin(2.0f * 3.14159265f * 55.0f * t) +
                                0.25f * std::sin(2.0f * 3.14159265f * 1400.0f * t);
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

TEST_CASE("The state round-trips parameters, routes, macro names, curves and preset name", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);

    for (const auto& s : cr::kParams) {
        auto* p = proc->state.getParameter(cr::toJuce(s.key));
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(cr::toNormalised(s, s.def) < 0.5f ? 0.8f : 0.2f);
    }
    proc->curves.set(0, hba::dsp::curves::rampUp());
    proc->curves.set(3, hba::dsp::curves::square());
    auto routes = proc->routes();
    routes[30] = cr::makeRoute(cr::ModSource::mod3, cr::ParamId::clipDrive, -0.25f,
                               hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth},
                                                     {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}));
    proc->setRoutes(routes);
    auto names = proc->macroNames();
    names[3] = "Punch";
    proc->setMacroNames(names);
    proc->presets.setCurrentName("Mine");

    const auto restored = saveAndRestore(*proc);
    const auto before = proc->currentParams();
    const auto after = restored->currentParams();
    for (const auto& s : cr::kParams) {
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

TEST_CASE("A session saved with a retired parameter loads every other value and is saved without it", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    for (const auto& s : cr::kParams)
        proc->state.getParameter(cr::toJuce(s.key))
            ->setValueNotifyingHost(cr::toNormalised(s, s.def) < 0.5f ? 0.8f : 0.2f);
    auto old = proc->state.copyState();
    for (const auto key : cr::kRetiredParams) {
        juce::ValueTree retired("PARAM");
        retired.setProperty("id", cr::toJuce(key), nullptr);
        retired.setProperty("value", 2.0f, nullptr);
        old.addChild(retired, old.getNumChildren() / 2, nullptr);
    }
    juce::MemoryBlock blob;
    cr::PluginProcessor::copyXmlToBinary(*old.createXml(), blob);

    auto restored = makeProcessor();
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    for (const auto& s : cr::kParams) {
        INFO(std::string(s.key));
        CHECK(restored->currentParams()[s.id] == Catch::Approx(proc->currentParams()[s.id]).epsilon(1e-5).margin(1e-5));
    }
    for (const auto key : cr::kRetiredParams)
        CHECK_FALSE(restored->state.copyState().getChildWithProperty("id", cr::toJuce(key)).isValid());
}

TEST_CASE("A route scaled by a via source survives a state save and restore", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    auto routes = proc->routes();
    routes[24] = cr::makeRoute(cr::ModSource::mod2, cr::ParamId::dispersion, 0.4f, {}, cr::ModSource::wheel);
    routes[25] = cr::makeRoute(cr::ModSource::env, cr::ParamId::clipDrive, -0.6f,
                               hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth},
                                                     {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}),
                               cr::ModSource::macro5);
    proc->setRoutes(routes);
    REQUIRE(proc->routes()[24].scaled());

    const auto restored = saveAndRestore(*proc);
    const auto got = restored->routes();
    CHECK(got[24].source == cr::ModSource::mod2);
    CHECK(got[24].via == cr::ModSource::wheel);
    CHECK(got[24].amount == Catch::Approx(0.4f));
    CHECK(got[25].via == cr::ModSource::macro5);
    CHECK(got == routes);

    cr::PluginModel model(*restored);
    CHECK(model.routesVia());
    auto route = model.modRoute(24);
    route.via = cr::ModSource::pressure;
    model.beginMatrixEdit();
    model.setModRoute(24, route);
    model.endMatrixEdit();
    CHECK(saveAndRestore(*restored)->routes()[24].via == cr::ModSource::pressure);
    model.undo();
    CHECK(restored->routes()[24].via == cr::ModSource::wheel);
}

TEST_CASE("Host parameters: the table's order, its automatable ones first in banks of eight", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto wrapper = GENERATE(juce::AudioProcessor::wrapperType_VST3, juce::AudioProcessor::wrapperType_AAX);
    juce::AudioProcessor::setTypeOfNextNewPlugin(wrapper);
    const juce::ScopeGuard reset{
        [] { juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Undefined); }};
    auto proc = makeProcessor();
    std::set<juce::String> names;
    const auto& all = proc->getParameters();
    REQUIRE(all.size() == cr::kParamCount + hba::core::kDepthSlots);
    int automatable = 0;
    for (int i = 0; i < cr::kParamCount; ++i) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(all[i]);
        REQUIRE(p != nullptr);
        if (wrapper == juce::AudioProcessor::wrapperType_AAX) {
            const auto name = p->getName(31);
            INFO(name);
            CHECK(names.insert(name).second);
        } else {
            CHECK(p->getName(128).toStdString() == cr::kParams[static_cast<std::size_t>(i)].name);
        }
        CHECK(p->getParameterID().toStdString() == std::string(cr::kParams[static_cast<std::size_t>(i)].key));
        automatable += p->isAutomatable() ? 1 : 0;
        CHECK(p->isAutomatable() == cr::kParams[static_cast<std::size_t>(i)].automatable);
    }
    CHECK(automatable == cr::kAutomatableCount);
}

TEST_CASE("Typed values: host getValueForText matches editor formatting across all parameters", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    const auto typed = [&](const char* id, const char* text) {
        auto* p = proc->state.getParameter(id);
        REQUIRE(p != nullptr);
        return p->convertFrom0to1(p->getValueForText(text));
    };
    CHECK(typed("highXover", "2.4k") == Catch::Approx(2400.0f).margin(0.5f));
    CHECK(typed("lowXover", "180 Hz") == Catch::Approx(180.0f).margin(0.05f));
    CHECK(typed("subAnchor", "82 Hz") == Catch::Approx(82.0f).margin(0.05f));
    CHECK(typed("limRelease", "120 ms") == Catch::Approx(120.0f).margin(0.5f));
    CHECK(typed("ceiling", "-1.5 dB") == Catch::Approx(-1.5f).margin(0.01f));
    CHECK(typed("dispersion", "65%") == Catch::Approx(0.65f).margin(1e-4f));
    CHECK(std::lround(typed("clipMode", "Warm")) == static_cast<long>(cr::ClipMode::warm));
    CHECK(std::lround(typed("chirpOrder", "16")) == 3);
    CHECK(std::lround(typed("oversample", "4x")) == static_cast<long>(cr::OversampleChoice::x4));
    CHECK(std::lround(typed("envSource", "Sidechain")) == static_cast<long>(cr::EnvSource::sidechain));
    CHECK(std::lround(typed("autoGain", "On")) == 1);

    for (const auto& s : cr::kParams) {
        auto* p = proc->state.getParameter(cr::toJuce(s.key));
        REQUIRE(p != nullptr);
        for (float norm : {0.0f, 0.13f, 0.25f, 0.5f, 0.77f, 1.0f}) {
            const float real = p->convertFrom0to1(norm);
            const auto text = p->getText(p->convertTo0to1(real), 64);
            INFO(std::string(s.key) << " at " << norm << " reads \"" << text.toStdString() << "\"");
            CHECK(text.toStdString() == cr::formatValue(s, real));
            const float back = p->getValueForText(text);
            const auto parsed = cr::parseValueText(s, text.toStdString());
            REQUIRE(parsed.has_value());
            CHECK(p->convertFrom0to1(back) == Catch::Approx(*parsed).epsilon(1e-4).margin(1e-4));
        }
    }
}

TEST_CASE("Gestures balance and undo/redo/A-B outlive editor model on processor", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    GestureCounter counter;
    proc->addListener(&counter);
    const float startDisp = proc->currentParams()[cr::ParamId::dispersion];
    {
        cr::PluginModel model(*proc);
        model.beginPair(cr::ParamId::chirpFocus, cr::ParamId::dispersion);
        model.set(cr::ParamId::chirpFocus, 1200.0f);
        model.set(cr::ParamId::dispersion, 0.75f);
        model.endPair(cr::ParamId::chirpFocus, cr::ParamId::dispersion);
        CHECK(counter.stillOpen() == 0);

        for (int i = 0; i < 4; ++i) {
            model.beginNudge(cr::ParamId::clipDrive);
            model.set(cr::ParamId::clipDrive, model.get(cr::ParamId::clipDrive) + 0.5f);
            model.end(cr::ParamId::clipDrive);
        }
        model.undo(); // undoes coalesced nudges
        CHECK(model.get(cr::ParamId::dispersion) == Catch::Approx(0.75f).margin(1e-4f));

        model.toggleAB();
        CHECK(model.isSlotB());
        model.begin(cr::ParamId::ottDepth);
        model.set(cr::ParamId::ottDepth, 0.6f);
        model.end(cr::ParamId::ottDepth);
        model.toggleAB();
        CHECK_FALSE(model.isSlotB());
        CHECK(model.get(cr::ParamId::ottDepth) == Catch::Approx(cr::spec(cr::ParamId::ottDepth).def).margin(1e-4f));
    }
    cr::PluginModel reopened(*proc);
    REQUIRE(reopened.canUndo());
    reopened.undo();
    CHECK(reopened.get(cr::ParamId::dispersion) == Catch::Approx(startDisp).margin(1e-4f));
    CHECK(counter.faults == 0);
    CHECK(counter.stillOpen() == 0);
    proc->removeListener(&counter);
}

TEST_CASE("Bus layouts and sidechain isolation match studio host rules", "[plugin]") {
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
        for (const auto& sc : {Set::disabled(), Set::mono(), Set::stereo()}) {
            const auto layout = layoutOf(main, main, sc);
            CHECK(proc->isBusesLayoutSupported(layout));
            CHECK(proc->setBusesLayout(layout));
        }
    CHECK(proc->isBusesLayoutSupported(layoutOf(Set::mono(), Set::stereo(), Set::disabled())));
    CHECK_FALSE(proc->isBusesLayoutSupported(layoutOf(Set::stereo(), Set::mono(), Set::disabled())));
    CHECK_FALSE(proc->isBusesLayoutSupported(layoutOf(Set::create5point1(), Set::create5point1(), Set::disabled())));
}

TEST_CASE("Host bypass nulls against dry audio delayed by reported latency in Precision and Direct modes",
          "[plugin][bypass]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();

    // Precision across 44.1 / 48 / 96 kHz, even when inputGain != 0 dB
    if (auto* p = proc->state.getParameter("inputGain"))
        p->setValueNotifyingHost(p->convertTo0to1(6.0f));
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        proc->prepareToPlay(rate, 64);
        const int latency = proc->getLatencySamples();
        REQUIRE(latency == cr::law::precisionLatencySamples(rate));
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
        CAPTURE(rate, latency);
        CHECK(bypass.getMagnitude(0, bypass.getNumSamples()) == 0.0f);
    }

    // Direct (0 samples)
    if (auto* lm = proc->state.getParameter("latencyMode"))
        lm->setValueNotifyingHost(lm->convertTo0to1(static_cast<float>(cr::LatencyMode::direct)));
    proc->prepareToPlay(48000.0, 64);
    REQUIRE(proc->getLatencySamples() == 0);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> bypass(2, 64);
    bypass.clear();
    bypass.setSample(0, 12, 0.65f);
    bypass.setSample(1, 12, -0.35f);
    proc->processBlockBypassed(bypass, midi);
    bypass.addSample(0, 12, -0.65f);
    bypass.addSample(1, 12, 0.35f);
    CHECK(bypass.getMagnitude(0, bypass.getNumSamples()) == 0.0f);
}

TEST_CASE("MIDI Key and CC expression route cleanly into Peak Mantle parameters", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    restoreDefaults(*proc);
    if (auto* motion = proc->state.getParameter("motion"))
        motion->setValueNotifyingHost(0.0f);
    auto routes = proc->routes();
    routes[28] = cr::makeRoute(cr::ModSource::wheel, cr::ParamId::dispersion, 0.5f);
    routes[29] = cr::makeRoute(cr::ModSource::key, cr::ParamId::chirpFocus, 1.0f);
    proc->setRoutes(routes);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 72, 0.8f), 0); // +12 st -> Key = +0.25, +0.75 oct on 3-oct reach
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
    for (int i = 0; i < 64; ++i) {
        audio.clear();
        proc->processBlock(audio, midi);
        midi.clear();
    }
    CHECK(playedNow(*proc, cr::ParamId::dispersion) == Catch::Approx(0.5f).margin(0.02f));
    CHECK(playedNow(*proc, cr::ParamId::chirpFocus) == Catch::Approx(650.0 * std::pow(2.0, 0.75)).epsilon(0.02));
}

TEST_CASE("Mix Lock preserves wet mix across preset loads and stays outside Undo and A/B", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    const auto& bank = proc->presets.all();
    REQUIRE_FALSE(bank.empty());

    cr::PluginModel model(*proc);
    model.begin(cr::ParamId::mix);
    model.set(cr::ParamId::mix, 0.5f);
    model.end(cr::ParamId::mix);
    REQUIRE(model.canUndo());

    // Toggling Mix Lock and Delta must not push to Undo history.
    model.undo();
    CHECK_FALSE(model.canUndo());
    model.begin(cr::ParamId::mixLock);
    model.set(cr::ParamId::mixLock, 1.0f);
    model.end(cr::ParamId::mixLock);
    model.begin(cr::ParamId::delta);
    model.set(cr::ParamId::delta, 1.0f);
    model.end(cr::ParamId::delta);
    CHECK_FALSE(model.canUndo());

    model.begin(cr::ParamId::mix);
    model.set(cr::ParamId::mix, 0.65f);
    model.end(cr::ParamId::mix);

    proc->presets.load(0);
    CHECK(proc->currentParams()[cr::ParamId::mix] == Catch::Approx(0.65f).margin(1e-4f));
    CHECK(proc->currentParams()[cr::ParamId::mixLock] == Catch::Approx(1.0f).margin(1e-4f));
    CHECK(proc->currentParams()[cr::ParamId::delta] == Catch::Approx(1.0f).margin(1e-4f));

    // Undo and A/B switches never revert Mix Lock or Delta.
    model.undo();
    CHECK(model.get(cr::ParamId::mixLock) == Catch::Approx(1.0f).margin(1e-4f));
    CHECK(model.get(cr::ParamId::delta) == Catch::Approx(1.0f).margin(1e-4f));
    model.toggleAB();
    CHECK(model.get(cr::ParamId::mixLock) == Catch::Approx(1.0f).margin(1e-4f));
    CHECK(model.get(cr::ParamId::delta) == Catch::Approx(1.0f).margin(1e-4f));
    model.toggleAB();

    model.begin(cr::ParamId::mixLock);
    model.set(cr::ParamId::mixLock, 0.0f);
    model.end(cr::ParamId::mixLock);
    proc->presets.load(0);
    CHECK(proc->currentParams()[cr::ParamId::mix] == Catch::Approx(bank[0].params[cr::ParamId::mix]).margin(1e-4f));
}

TEST_CASE("Latency and Oversample stay with the session across presets, programs, Undo and A/B", "[plugin][presets]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    cr::PluginModel model(*proc);
    for (const auto id : {cr::ParamId::latencyMode, cr::ParamId::oversample}) {
        model.begin(id);
        model.set(id, 0.0f);
        model.end(id);
    }
    CHECK_FALSE(model.canUndo());
    const auto keeps = [](cr::PluginProcessor& p) {
        p.prepareToPlay(48000.0, 256);
        const auto params = p.currentParams();
        return params.choice(cr::ParamId::latencyMode) == static_cast<int>(cr::LatencyMode::direct) &&
               params.choice(cr::ParamId::oversample) == static_cast<int>(cr::OversampleChoice::x1) &&
               p.getLatencySamples() == 0;
    };
    REQUIRE(keeps(*proc));

    for (int i = 0; i < static_cast<int>(proc->presets.all().size()); ++i) {
        model.loadPreset(i);
        INFO(proc->presets.currentName());
        CHECK(keeps(*proc));
    }
    proc->setCurrentProgram(3);
    CHECK(keeps(*proc));
    model.toggleAB();
    CHECK(keeps(*proc));
    model.toggleAB();
    model.undo();
    CHECK(keeps(*proc));

    // A preset file from before says both; the session keeps its own.
    const auto older = cr::parsePreset(R"({"version": 1, "name": "Older", "category": "User",
        "params": {"latencyMode": 1, "oversample": 2, "clipDrive": 7.5}})");
    REQUIRE(older.has_value());
    cr::PresetTraits::Stores stores{proc->state, proc->curves, proc->modulation};
    cr::PresetTraits::apply(stores, *older);
    CHECK(proc->currentParams()[cr::ParamId::clipDrive] == Catch::Approx(7.5f).margin(1e-3f));
    CHECK(keeps(*proc));

    CHECK(keeps(*saveAndRestore(*proc)));
}

TEST_CASE("A session or a favourite naming a factory preset by its old name finds it by its new one",
          "[plugin][presets]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto proc = makeProcessor();
    const auto keyOf = [](const auto& p) { return p.category + "/" + p.name; };
    const auto shipped = proc->presets.all();
    for (const auto& renamed : cr::kRenamedFavourites) {
        INFO(renamed.was);
        CHECK(std::ranges::any_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.is; }));
        CHECK(std::ranges::none_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.was; }));
    }
    for (const auto& renamed : cr::kRenamedPresets) {
        INFO(renamed.was);
        juce::MemoryBlock saved;
        {
            const auto saving = makeProcessor();
            saving->presets.setCurrentName(std::string(renamed.was));
            saving->getStateInformation(saved);
        }
        const auto restored = makeProcessor();
        restored->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        CHECK(restored->presets.currentName() == renamed.is);
        const int index = restored->presets.currentIndex();
        REQUIRE(index >= 0);
        const auto& preset = shipped[static_cast<std::size_t>(index)];
        CHECK(preset.name == renamed.is);
        const std::string was = preset.category + "/" + std::string(renamed.was);
        const std::string is = preset.category + "/" + std::string(renamed.is);
        CHECK(std::ranges::any_of(cr::kRenamedFavourites, [&](const auto& r) { return r.was == was && r.is == is; }));
    }
}

TEST_CASE("Peak Mantle reports its finite engine tail to the host", "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 512);
    proc->setRoutes(cr::ModRoutes{});
    const double tail = proc->getTailLengthSeconds();
    CHECK(std::isfinite(tail));
    CHECK(tail >= 0.05);
    CHECK(tail <= 4.0);
}

TEST_CASE("A bypassed Peak Mantle meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<cr::PluginProcessor>();
    const auto take = hba::host::meterBypassed<cr::ui::Visuals>(*proc);
    REQUIRE(take.played.sounding);
    CHECK(take.faults() == "");
    const auto& played = take.playedFrame.engine;
    const auto& rest = take.bypassedFrame.engine;
    CHECK(rest.sampleRate == 48000.0f);
    CHECK(rest.latencySamples == played.latencySamples);
    CHECK(rest.envLevel == 0.0f);
    CHECK(rest.chirpCrestReductionDb == 0.0f);
    CHECK(rest.clipShaveDb == 0.0f);
    CHECK(rest.shortTermLufs == -120.0f);
}

TEST_CASE("The editor's horizon scrolls on once the host stops calling Peak Mantle", "[plugin][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 512);
    cr::PluginModel model(*proc);
    juce::AudioBuffer<float> buffer(proc->getTotalNumInputChannels(), 512);
    juce::MidiBuffer midi;
    for (int b = 0; b < 20; ++b) {
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            for (int i = 0; i < 512; ++i)
                buffer.setSample(ch, i, 0.5f * std::sin(0.05f * static_cast<float>(i)));
        proc->processBlock(buffer, midi);
    }
    model.refreshVisuals();
    REQUIRE(model.sounding());
    const auto last = model.visuals().engine.horizonSeq;
    // One refresh counts at most 0.25 s, which each of these sleeps covers.
    for (int i = 0; i < 3; ++i) {
        juce::Thread::sleep(300);
        model.refreshVisuals();
    }
    CHECK(model.visuals().engine.horizonSeq ==
          last + static_cast<std::uint32_t>((0.75 - cr::ui::HorizonHistory::kStandsStill) / cr::kHorizonColumnSeconds));
}

TEST_CASE("Peak Mantle on a mono track outputs stereo, with or without its sidechain", "[plugin]") {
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

TEST_CASE("On a mono track widened to stereo the follower still hears the sidechain's left channel", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    using Set = juce::AudioChannelSet;
    REQUIRE(proc->setBusesLayout(layoutOf(Set::mono(), Set::stereo(), Set::stereo())));
    auto* p = proc->state.getParameter("envSource");
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(cr::EnvSource::sidechain)));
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
    cr::ui::Visuals visuals;
    proc->analysis.update(visuals, 0.016f);
    CHECK(visuals.engine.envLevel > 0.2f);
}

TEST_CASE("Factory presets keep their level and their ceiling in Precision and in Direct", "[plugin][presets]") {
    // The session picks the latency, so a preset plays in either.
    juce::ScopedJuceInitialiser_GUI juceInit;
    constexpr double kRate = 48000.0, kBpm = 172.0;
    constexpr int kBlock = 256, kBlocks = 563; // 3 s
    const auto signal = cr::tools::makeTestSignal("mix", static_cast<double>(kBlock * kBlocks) / kRate, kRate, kBpm);
    const auto proc = makeProcessor();
    for (const auto& preset : proc->presets.all()) {
        std::array<double, 2> lufs{}, over{};
        for (const auto mode : {cr::LatencyMode::direct, cr::LatencyMode::precision}) {
            auto params = preset.params;
            params.set(cr::ParamId::latencyMode, static_cast<float>(mode));
            auto engine = std::make_unique<cr::Engine>();
            engine->prepare(kRate, kBlock);
            engine->setRoutes(preset.routes);
            engine->setModCurves(preset.curves);
            auto left = signal.left, right = signal.right;
            for (int b = 0; b < kBlocks; ++b) {
                const auto at = static_cast<std::size_t>(b * kBlock);
                const cr::Transport transport{kBpm, kBpm / 60.0 * static_cast<double>(at) / kRate, true};
                engine->process(params, transport, left.data() + at, right.data() + at, kBlock);
            }
            double peak = 0.0;
            for (std::size_t i = 0; i < left.size(); ++i)
                peak =
                    std::max({peak, std::abs(static_cast<double>(left[i])), std::abs(static_cast<double>(right[i]))});
            const auto m = static_cast<std::size_t>(mode);
            lufs[m] = hba::dsp::LoudnessMeter::measureIntegratedLufs(left.data(), right.data(),
                                                                     static_cast<int>(left.size()), kRate);
            over[m] = hba::dsp::gainToDb(peak) - static_cast<double>(params[cr::ParamId::ceiling]) -
                      static_cast<double>(params[cr::ParamId::outputGain]);
        }
        INFO(preset.name << ": Direct " << lufs[0] << " LUFS, Precision " << lufs[1] << "; peak over its ceiling "
                         << over[0] << " and " << over[1] << " dB");
        CHECK(std::abs(lufs[0] - lufs[1]) < hba::core::kMutateMaxRiseDb);
        CHECK(over[0] < 0.05);
        CHECK(over[1] < 0.05);
    }
}

TEST_CASE("Factory presets never defeat Stage 4 ceiling with positive post-limiter outputGain", "[plugin][presets]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    const auto& bank = proc->presets.all();
    REQUIRE(bank.size() >= 34);
    for (const auto& preset : bank) {
        INFO("Preset \"" << preset.name
                         << "\" must keep outputGain <= 0 dB so Stage 4's brickwall ceiling is never exceeded; "
                            "drive pre-chain inputGain instead.");
        CHECK(preset.params[cr::ParamId::outputGain] <= 0.0f);
        CHECK(preset.params[cr::ParamId::ceiling] <= -0.1f);
    }
}

TEST_CASE("Peak Mantle bounces at its on-render Oversample and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // A high sine into the hard clipper alone, nothing moving it: what is off the sine's harmonics is the clipper
    // folding.
    hba::host::BounceSetup setup;
    setup.qualityId = "oversample";
    setup.qualityFollowsBlockMode = true;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        for (const auto* id :
             {"chirpOn", "ottDepth", "limitOn", "motion", "autoGain", "mod1On", "mod2On", "mod3On", "mod4On"})
            setParameter(p, id, 0.0f);
        setParameter(p, "clipOn", 1.0f);
        setParameter(p, "clipMode", 1.0f); // Hard
        setParameter(p, "clipDrive", 12.0f);
    };
    const auto make = [] { return std::make_unique<cr::PluginProcessor>(); };
    const auto found = hba::host::compareRenderQuality(make, setup, 2, setup.inputHz);
    INFO("folded partials: live 1x " << found.liveFoldDb << " dB, bounced 8x " << found.bounceFoldDb << " dB");
    CHECK(found.finite);
    CHECK(found.liveUntouched);
    CHECK(found.asLiveBouncesLive);
    CHECK(found.bounceIsThatStep);
    CHECK(found.switchesBack);
    CHECK(found.bounceFoldDb < found.liveFoldDb - 10.0);
    // Every step plays at the same latency.
    CHECK(found.bounceLatency == found.liveLatency);

    const auto session = hba::host::checkRenderQualitySession(make, 2);
    CHECK(session.restored == 2);
    CHECK(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<cr::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] {
              cr::ui::Visuals visuals;
              proc->analysis.update(visuals, 0.016f);
              return visuals.engine.modPhase[0];
          }) == "");
}
