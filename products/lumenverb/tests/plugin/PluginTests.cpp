// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "ap/renamed.h"
#include <hba/host/held_keys_probe.h>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {
std::unique_ptr<ap::PluginProcessor> makeProcessor() { return std::make_unique<ap::PluginProcessor>(); }

float playedNow(ap::PluginProcessor& proc, ap::ParamId id) {
    ap::ui::Visuals visuals;
    proc.analysis.update(visuals, 0.016f);
    return visuals.engine.played[static_cast<std::size_t>(id)];
}

void restoreDefaults(ap::PluginProcessor& proc) {
    juce::MemoryBlock blob;
    ap::PluginProcessor::copyXmlToBinary(*juce::ValueTree(proc.state.state.getType()).createXml(), blob);
    proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
}

std::unique_ptr<ap::PluginProcessor> saveAndRestore(ap::PluginProcessor& proc) {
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
    std::array<int, ap::kParamCount> open{};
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

struct ProgramCounter final : juce::AudioProcessorListener {
    int changed = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
        changed += details.programChanged ? 1 : 0;
    }
};
} // namespace

TEST_CASE("Lumenverb's factory presets are the host's programs, picked as the library picks them",
          "[plugin][programs]") {
    const juce::ScopedJuceInitialiser_GUI gui; // the host's picks are applied on the message thread
    const auto decay = ap::ParamId::decay;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    const auto& all = proc->presets.all();
    const int count = static_cast<int>(hba::product::programs.size());
    REQUIRE(count == 100);
    REQUIRE(proc->getNumPrograms() == count);
    REQUIRE(static_cast<int>(all.size()) >= count);
    for (int i = 0; i < count; ++i) {
        INFO("program " << i);
        CHECK(proc->getProgramName(i).toStdString() == hba::product::programs[static_cast<std::size_t>(i)]);
    }
    CHECK(proc->getProgramName(-1).isEmpty());
    CHECK(proc->getProgramName(count).isEmpty());

    const auto factory = [&all](int index) {
        const auto name = hba::product::programs[static_cast<std::size_t>(index)];
        const auto it = std::find_if(all.begin(), all.end(), [&](const auto& p) { return p.name == name; });
        REQUIRE(it != all.end());
        return it->params[decay];
    };
    CHECK(proc->macroNames() == all.front().macroNames);
    CHECK(proc->routes() == all.front().routes);
    proc->setCurrentProgram(count - 1);
    CHECK(proc->getCurrentProgram() == count - 1);
    CHECK(proc->presets.currentName() == "End Of Transmission");
    CHECK(proc->currentParams()[decay] == Catch::Approx(factory(count - 1)).epsilon(1e-3f));

    proc->setCurrentProgram(5);
    CHECK(proc->getCurrentProgram() == 5);
    CHECK(proc->presets.currentName() == hba::product::programs[5]);
    CHECK(proc->currentParams()[decay] == Catch::Approx(factory(5)).epsilon(1e-3f));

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
        ap::PluginModel model(*proc);
        model.begin(decay);
        model.set(decay, 1234.0f);
        model.end(decay);
    }
    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    auto restored = makeProcessor();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored->getCurrentProgram() == 12);
    restored->setCurrentProgram(12);
    CHECK(restored->currentParams()[decay] == Catch::Approx(1234.0f).epsilon(1e-2f));

    // With the editor open a pick is one undo step, and Undo takes the program back too.
    auto edited = makeProcessor();
    edited->prepareToPlay(48000.0, 256);
    ap::PluginModel model(*edited);
    const hba::host::ProgramRoute route(edited->programs, [&model](int index) { model.loadPreset(index); });
    edited->setCurrentProgram(3);
    edited->setCurrentProgram(20);
    CHECK(edited->currentParams()[decay] == Catch::Approx(factory(20)).epsilon(1e-3f));
    model.undo();
    CHECK(edited->getCurrentProgram() == 3);
    CHECK(edited->currentParams()[decay] == Catch::Approx(factory(3)).epsilon(1e-3f));
}

TEST_CASE("Lumenverb loads and processes every factory preset", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    const auto& bank = proc->presets.all();
    REQUIRE_FALSE(bank.empty());

    std::size_t files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(AP_PRESET_DIR))
        files += entry.path().extension() == ".json" ? 1u : 0u;
    const auto factory = static_cast<std::size_t>(
        std::count_if(bank.begin(), bank.end(), [](const ap::Preset& p) { return p.category != "User"; }));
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
        for (const auto& s : ap::kParams) {
            if (!ap::presetCarries(s.id))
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

TEST_CASE("The state round-trips parameters, routes, macro names, curves and preset name", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);

    for (const auto& s : ap::kParams) {
        auto* p = proc->state.getParameter(ap::toJuce(s.key));
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(ap::toNormalised(s, s.def) < 0.5f ? 0.8f : 0.2f);
    }
    proc->curves.set(0, hba::dsp::curves::rampUp());
    proc->curves.set(3, hba::dsp::curves::square());
    auto routes = proc->routes();
    routes[30] = ap::makeRoute(ap::ModSource::mod3, ap::ParamId::shimmer, -0.25f,
                               hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth},
                                                     {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}));
    proc->setRoutes(routes);
    auto names = proc->macroNames();
    names[3] = "Halo";
    proc->setMacroNames(names);
    proc->presets.setCurrentName("Mine");

    const auto restored = saveAndRestore(*proc);
    const auto before = proc->currentParams();
    const auto after = restored->currentParams();
    for (const auto& s : ap::kParams) {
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
    routes[24] = ap::makeRoute(ap::ModSource::mod2, ap::ParamId::size, 0.4f, {}, ap::ModSource::wheel);
    routes[25] = ap::makeRoute(ap::ModSource::env, ap::ParamId::drive, -0.6f,
                               hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth},
                                                     {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}),
                               ap::ModSource::macro5);
    proc->setRoutes(routes);
    REQUIRE(proc->routes()[24].scaled());

    const auto restored = saveAndRestore(*proc);
    const auto got = restored->routes();
    CHECK(got[24].source == ap::ModSource::mod2);
    CHECK(got[24].via == ap::ModSource::wheel);
    CHECK(got[24].amount == Catch::Approx(0.4f));
    CHECK(got[25].via == ap::ModSource::macro5);
    CHECK(got == routes);

    ap::PluginModel model(*restored);
    CHECK(model.routesVia());
    auto route = model.modRoute(24);
    route.via = ap::ModSource::pressure;
    model.beginMatrixEdit();
    model.setModRoute(24, route);
    model.endMatrixEdit();
    CHECK(saveAndRestore(*restored)->routes()[24].via == ap::ModSource::pressure);
    model.undo();
    CHECK(restored->routes()[24].via == ap::ModSource::wheel);
}

TEST_CASE("Host parameters: the table's order, its automatable ones first in banks of eight", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    const auto& all = proc->getParameters();
    REQUIRE(all.size() == ap::kParamCount + hba::core::kDepthSlots);
    int automatable = 0;
    for (int i = 0; i < ap::kParamCount; ++i) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(all[i]);
        REQUIRE(p != nullptr);
        CHECK(p->getParameterID().toStdString() == std::string(ap::kParams[static_cast<std::size_t>(i)].key));
        automatable += p->isAutomatable() ? 1 : 0;
        CHECK(p->isAutomatable() == ap::kParams[static_cast<std::size_t>(i)].automatable);
    }
    CHECK(automatable == ap::kAutomatableCount);
}

TEST_CASE("Typed values: host getValueForText matches editor formatting across all parameters", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    const auto typed = [&](const char* id, const char* text) {
        auto* p = proc->state.getParameter(id);
        REQUIRE(p != nullptr);
        return p->convertFrom0to1(p->getValueForText(text));
    };
    CHECK(typed("highCut", "4.8k") == Catch::Approx(4800.0f).margin(0.5f));
    CHECK(typed("lowCut", "82 Hz") == Catch::Approx(82.0f).margin(0.01f));
    CHECK(typed("lowCut", "A3") == Catch::Approx(220.0f).margin(0.05f));
    CHECK(typed("decay", "2.4 s") == Catch::Approx(2400.0f).margin(1.0f));
    CHECK(typed("outputGain", "-3 dB") == Catch::Approx(-3.0f).margin(0.01f));
    CHECK(typed("shimmer", "40%") == Catch::Approx(0.4f).margin(1e-4f));
    CHECK(std::lround(typed("shimmerShift", "Oct+5th")) == static_cast<long>(ap::ShimmerShift::octFifth));
    CHECK(std::lround(typed("geometry", "Cathedral")) == static_cast<long>(ap::FdnGeometry::cathedral));
    CHECK(std::lround(typed("midiDoor", "Choke")) == static_cast<long>(ap::MidiDoor::choke));
    CHECK(std::lround(typed("dvnBeats", "1/2")) == 6);
    CHECK(std::lround(typed("envSource", "Sidechain")) == static_cast<long>(ap::EnvSource::sidechain));
    CHECK(std::lround(typed("freeze", "On")) == 1);

    for (const auto& s : ap::kParams) {
        auto* p = proc->state.getParameter(ap::toJuce(s.key));
        REQUIRE(p != nullptr);
        for (float norm : {0.0f, 0.13f, 0.25f, 0.5f, 0.77f, 1.0f}) {
            const float real = p->convertFrom0to1(norm);
            const auto text = p->getText(p->convertTo0to1(real), 64);
            INFO(std::string(s.key) << " at " << norm << " reads \"" << text.toStdString() << "\"");
            CHECK(text.toStdString() == ap::formatValue(s, real));
            const float back = p->getValueForText(text);
            const auto parsed = ap::parseValueText(s, text.toStdString());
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
    const float startShape = proc->currentParams()[ap::ParamId::shape];
    {
        ap::PluginModel model(*proc);
        model.beginPair(ap::ParamId::dvnLength, ap::ParamId::shape);
        model.set(ap::ParamId::dvnLength, 920.0f);
        model.set(ap::ParamId::shape, 0.75f);
        model.endPair(ap::ParamId::dvnLength, ap::ParamId::shape);
        CHECK(counter.stillOpen() == 0);

        for (int i = 0; i < 4; ++i) {
            model.beginNudge(ap::ParamId::mix);
            model.set(ap::ParamId::mix, model.get(ap::ParamId::mix) + 0.02f);
            model.end(ap::ParamId::mix);
        }
        model.undo(); // undoes coalesced nudges
        CHECK(model.get(ap::ParamId::shape) == Catch::Approx(0.75f).margin(1e-4f));

        model.toggleAB();
        CHECK(model.isSlotB());
        model.begin(ap::ParamId::shimmer);
        model.set(ap::ParamId::shimmer, 0.8f);
        model.end(ap::ParamId::shimmer);
        model.toggleAB();
        CHECK_FALSE(model.isSlotB());
        CHECK(model.get(ap::ParamId::shimmer) == Catch::Approx(ap::spec(ap::ParamId::shimmer).def).margin(1e-4f));
    }
    ap::PluginModel reopened(*proc);
    REQUIRE(reopened.canUndo());
    reopened.undo();
    CHECK(reopened.get(ap::ParamId::shape) == Catch::Approx(startShape).margin(1e-4f));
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

TEST_CASE("Host bypass nulls against dry audio delayed by reported latency", "[plugin][bypass]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = makeProcessor();
    for (double rate : {44100.0, 48000.0, 96000.0}) {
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
        CAPTURE(rate, latency);
        CHECK(bypass.getMagnitude(0, bypass.getNumSamples()) == 0.0f);
    }
}

TEST_CASE("A bypassed Lumenverb meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    const auto take = hba::host::meterBypassed<ap::ui::Visuals>(*proc);
    REQUIRE(take.played.sounding);
    REQUIRE(take.playedFrame.engine.fdnLevel + take.playedFrame.engine.dvnLevel > 0.0f);
    CHECK(take.faults() == "");
    const auto& rest = take.bypassedFrame.engine;
    CHECK(rest.sampleRate == 48000.0f);
    CHECK(rest.bpm == take.playedFrame.engine.bpm);
    CHECK(rest.envLevel == 0.0f);
    CHECK(rest.dvnLevel == 0.0f);
    CHECK(rest.fdnLevel == 0.0f);
    CHECK(rest.duckGain == 1.0f);
    CHECK(rest.tankGain == 1.0f);
    CHECK(rest.wallVelocity == 0.0f);
}

TEST_CASE("MIDI Key and CC expression route cleanly into Lumenverb parameters", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    restoreDefaults(*proc);
    if (auto* motion = proc->state.getParameter("motion"))
        motion->setValueNotifyingHost(0.0f);
    auto routes = proc->routes();
    routes[28] = ap::makeRoute(ap::ModSource::wheel, ap::ParamId::shimmer, 0.5f);
    routes[29] = ap::makeRoute(ap::ModSource::key, ap::ParamId::lowCut, 1.0f);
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
    CHECK(playedNow(*proc, ap::ParamId::shimmer) == Catch::Approx(0.5f).margin(0.02f));
    CHECK(playedNow(*proc, ap::ParamId::lowCut) == Catch::Approx(120.0 * std::pow(2.0, 0.75)).epsilon(0.02));
}

TEST_CASE("Mix Lock preserves wet mix across preset loads and stays outside Undo and A/B", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    const auto& bank = proc->presets.all();
    REQUIRE(bank.size() >= 3);

    ap::PluginModel model(*proc);
    model.begin(ap::ParamId::mix);
    model.set(ap::ParamId::mix, 1.0f);
    model.end(ap::ParamId::mix);
    REQUIRE(model.canUndo());

    // Toggling Mix Lock must not push to Undo history.
    model.undo();
    CHECK_FALSE(model.canUndo());
    model.begin(ap::ParamId::mixLock);
    model.set(ap::ParamId::mixLock, 1.0f);
    model.end(ap::ParamId::mixLock);
    CHECK_FALSE(model.canUndo());

    model.begin(ap::ParamId::mix);
    model.set(ap::ParamId::mix, 1.0f);
    model.end(ap::ParamId::mix);

    // Loading presets with Mix Lock active keeps mix at 100% wet and mixLock engaged.
    for (int i = 0; i < 3; ++i) {
        proc->presets.load(i);
        CHECK(proc->currentParams()[ap::ParamId::mix] == Catch::Approx(1.0f).margin(1e-4f));
        CHECK(proc->currentParams()[ap::ParamId::mixLock] == Catch::Approx(1.0f).margin(1e-4f));
    }

    // Undo and A/B switches never revert Mix Lock.
    model.undo();
    CHECK(model.get(ap::ParamId::mixLock) == Catch::Approx(1.0f).margin(1e-4f));
    model.toggleAB();
    CHECK(model.get(ap::ParamId::mixLock) == Catch::Approx(1.0f).margin(1e-4f));
    model.toggleAB();

    // Disabling Mix Lock allows presets to restore their own mix.
    model.begin(ap::ParamId::mixLock);
    model.set(ap::ParamId::mixLock, 0.0f);
    model.end(ap::ParamId::mixLock);
    proc->presets.load(0);
    CHECK(proc->currentParams()[ap::ParamId::mix] == Catch::Approx(bank[0].params[ap::ParamId::mix]).margin(1e-4f));
}

TEST_CASE("Lumenverb reports its real engine tail to the host and infinity on Freeze", "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 512);
    proc->setRoutes(ap::ModRoutes{});
    const auto set = [&proc](const char* id, float value) {
        auto* param = proc->state.getParameter(id);
        REQUIRE(param != nullptr);
        param->setValueNotifyingHost(param->convertTo0to1(value));
    };

    set("decay", 800.0f);
    const double shortTail = proc->getTailLengthSeconds();
    CHECK(std::isfinite(shortTail));
    CHECK(shortTail > 1.0);

    set("decay", 8000.0f);
    CHECK(proc->getTailLengthSeconds() > shortTail + 8.0);

    set("freeze", 1.0f);
    CHECK(std::isinf(proc->getTailLengthSeconds()));
    set("freeze", 0.0f);
    CHECK(std::isfinite(proc->getTailLengthSeconds()));
}

TEST_CASE("Lumenverb on a mono track outputs stereo, with or without its sidechain", "[plugin]") {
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
    p->setValueNotifyingHost(p->convertTo0to1(static_cast<float>(ap::EnvSource::sidechain)));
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
    ap::ui::Visuals visuals;
    proc->analysis.update(visuals, 0.016f);
    CHECK(visuals.engine.envLevel > 0.2f);
}

TEST_CASE("A session or a favourite naming a factory preset by its old name finds it by its new one",
          "[plugin][presets]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto proc = makeProcessor();
    const auto keyOf = [](const auto& p) { return p.category + "/" + p.name; };
    const auto shipped = proc->presets.all();
    for (const auto& renamed : ap::kRenamedFavourites) {
        INFO(renamed.was);
        CHECK(std::ranges::any_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.is; }));
        CHECK(std::ranges::none_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.was; }));
    }
    for (const auto& renamed : ap::kRenamedPresets) {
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
        CHECK(std::ranges::any_of(ap::kRenamedFavourites, [&](const auto& r) { return r.was == was && r.is == is; }));
    }
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<ap::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] {
              ap::ui::Visuals visuals;
              proc->analysis.update(visuals, 0.016f);
              return visuals.engine.modPhase[0];
          }) == "");
}
