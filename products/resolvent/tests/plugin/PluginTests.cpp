// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the shared host suite (hba_program_tests) does not cover: Resolvent's own bank, state, expression and tail.
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "cn/dsp_law.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/host/held_keys_probe.h>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/recall_fixture.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

using namespace cn;

namespace {
std::unique_ptr<PluginProcessor> prepared(int block = 256) {
    auto proc = std::make_unique<PluginProcessor>();
    proc->prepareToPlay(48000.0, block);
    return proc;
}

std::unique_ptr<PluginProcessor> saveAndRestore(PluginProcessor& proc) {
    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    auto restored = prepared();
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    return restored;
}

void set(PluginProcessor& proc, const char* id, float value) {
    auto* param = proc.state.getParameter(id);
    REQUIRE(param != nullptr);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

TelemetrySnapshot report(PluginProcessor& proc) {
    ui::Visuals visuals;
    proc.analysis.update(visuals, 0.016f);
    return visuals.engine;
}

// A chord of sines that sit between the scale's notes, so a Notes target has something to move.
float chordSample(int n) {
    const double t = static_cast<double>(n) / 48000.0;
    double v = 0.0;
    for (const double hz : {113.0, 226.0, 339.0, 452.0, 905.0})
        v += 0.12 * std::sin(2.0 * std::numbers::pi * hz * t);
    return static_cast<float>(v);
}
} // namespace

TEST_CASE("Every factory preset loads as its file says and plays finite, audible audio", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = prepared();
    const auto& bank = proc->presets.all();

    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(CN_PRESETS_DIR))
        files += entry.path().extension() == ".json" ? 1 : 0;
    const auto factory = std::count_if(bank.begin(), bank.end(), [](const Preset& p) { return p.category != "User"; });
    CHECK(files == 100);
    CHECK(factory == files);
    CHECK(proc->programs.factoryCount() == files);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    for (std::size_t i = 0; i < bank.size(); ++i) {
        const auto& preset = bank[i];
        INFO(preset.name);
        proc->presets.load(static_cast<int>(i));
        CHECK(proc->presets.currentName() == preset.name);
        CHECK(proc->routes() == preset.routes);
        CHECK(proc->macroNames() == preset.macroNames);
        CHECK(proc->curves.all() == preset.curves);
        const auto params = proc->currentParams();
        for (const auto& s : kParams) {
            if (!presetCarries(s.id))
                continue;
            INFO(std::string(s.key));
            CHECK(params[s.id] == Catch::Approx(preset.params[s.id]).epsilon(1e-4).margin(1e-4));
        }

        proc->reset();
        double energy = 0.0;
        bool finite = true;
        for (int b = 0; b < 64; ++b) { // 0.34 s: past the analysis latency
            for (int n = 0; n < 256; ++n) {
                const float v = chordSample(b * 256 + n);
                audio.setSample(0, n, v);
                audio.setSample(1, n, v);
            }
            proc->processBlock(audio, midi);
            for (int c = 0; c < 2; ++c)
                for (int n = 0; n < 256; ++n) {
                    const float s = audio.getSample(c, n);
                    finite = finite && std::isfinite(s);
                    energy += b >= 32 ? static_cast<double>(s) * s : 0.0;
                }
        }
        CHECK(finite);
        CHECK(energy > 1.0);
    }
}

TEST_CASE("The session keeps parameters, routes with their maps and vias, macro names, curves and the preset name",
          "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = prepared();
    for (const auto& s : kParams) {
        auto* p = proc->state.getParameter(hba::host::toJuce(s.key));
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(toNormalised(s, s.def) < 0.5f ? 0.8f : 0.2f);
    }
    proc->curves.set(0, hba::dsp::curves::rampUp());
    proc->curves.set(3, hba::dsp::curves::square());
    auto routes = proc->routes();
    routes[30] = makeRoute(ModSource::mod3, ParamId::climb, -0.25f,
                           hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth},
                                                 {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}),
                           ModSource::wheel);
    proc->setRoutes(routes);
    auto names = proc->macroNames();
    names[3] = "Tide";
    proc->setMacroNames(names);
    proc->presets.setCurrentName("Mine");

    const auto restored = saveAndRestore(*proc);
    const auto before = proc->currentParams();
    const auto after = restored->currentParams();
    for (const auto& s : kParams) {
        INFO(std::string(s.key));
        CHECK(after[s.id] == Catch::Approx(before[s.id]).epsilon(1e-5).margin(1e-5));
    }
    CHECK(restored->curves.all() == proc->curves.all());
    CHECK(restored->routes() == routes);
    CHECK(restored->routes()[30].via == ModSource::wheel);
    CHECK(restored->macroNames() == names);
    CHECK(restored->presets.currentName() == "Mine");
    CHECK(restored->getLatencySamples() == proc->getLatencySamples());
}

TEST_CASE("The latency the host is told follows the analysis window, which doubles with the rate", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    PluginProcessor proc;
    const auto latencyAt = [&proc](double rate) {
        proc.prepareToPlay(rate, 512);
        return proc.getLatencySamples();
    };
    // The window, plus the output limiter's lookahead (a few milliseconds, so a few more samples at a higher rate).
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        CAPTURE(rate);
        const int lookahead = latencyAt(rate) - law::fftSizeFor(rate);
        CHECK(lookahead >= 0);
        CHECK(lookahead <= static_cast<int>(0.005 * rate));
    }
    CHECK(law::fftSizeFor(96000.0) == 2 * law::fftSizeFor(48000.0));
}

TEST_CASE("Played notes set a Notes target and the wheel moves its route, as the engine reports", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = prepared();
    set(*proc, "follow", 1.0f); // held notes replace the scale
    set(*proc, "motion", 0.0f);
    auto routes = ModRoutes{};
    routes[0] = makeRoute(ModSource::wheel, ParamId::climb, 0.5f);
    proc->setRoutes(routes);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 62, 0.8f), 0); // D
    midi.addEvent(juce::MidiMessage::noteOn(1, 69, 0.8f), 0); // A
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
    for (int b = 0; b < 48; ++b) {
        for (int n = 0; n < 256; ++n) {
            const float v = chordSample(b * 256 + n);
            audio.setSample(0, n, v);
            audio.setSample(1, n, v);
        }
        proc->processBlock(audio, midi);
        midi.clear();
    }
    const auto now = report(*proc);
    CHECK(now.heldClasses == ((1u << 2) | (1u << 9)));
    CHECK(now.lowestHeld == 62);
    CHECK(now.played[static_cast<std::size_t>(ParamId::climb)] == Catch::Approx(6.0f).margin(0.05f)); // half of 12

    // Let go of D while A stays down and only A sets the target; let go of A too and A stays.
    for (const int note : {62, 69}) {
        midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);
        for (int b = 0; b < 30; ++b) {
            proc->processBlock(audio, midi);
            midi.clear();
        }
        const auto after = report(*proc);
        CHECK(after.heldClasses == (1u << 9));
        CHECK(after.lowestHeld == 69);
    }

    // The editor's hand on the target lets go of it, though nothing it sets has changed: the scale plays again.
    PluginModel model(*proc);
    model.letGoOfHeld();
    for (int b = 0; b < 2; ++b) {
        proc->processBlock(audio, midi);
        midi.clear();
    }
    CHECK(report(*proc).lowestHeld == -1);
}

TEST_CASE("Back from the host's bypass, nothing from before it plays", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = prepared();
    set(*proc, "echo", 1.0f);
    set(*proc, "echoFeedback", 0.9f);
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    for (int b = 0; b < 30; ++b) {
        for (int n = 0; n < 256; ++n) {
            const float v = chordSample(b * 256 + n);
            audio.setSample(0, n, v);
            audio.setSample(1, n, v);
        }
        proc->processBlock(audio, midi);
    }
    // Bypassed with nothing coming in for longer than the analysis window, then back on, still with nothing.
    for (int b = 0; b < 40; ++b) {
        audio.clear();
        proc->processBlockBypassed(audio, midi);
    }
    float loudest = 0.0f;
    for (int b = 0; b < 200; ++b) {
        audio.clear();
        proc->processBlock(audio, midi);
        loudest = std::max({loudest, audio.getMagnitude(0, 0, 256), audio.getMagnitude(1, 0, 256)});
    }
    CHECK(loudest < 1.0e-6f);
}

TEST_CASE("Echo Feedback has its own automation lane and controls the second repeat", "[plugin][automation]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = prepared();
    REQUIRE(proc->state.getParameter("feedback") == nullptr);
    const auto retired = juce::VST3ClientExtensions::convertJuceParameterId("feedback");
    for (const auto& s : kParams) {
        auto* param = proc->state.getParameter(hba::host::toJuce(s.key));
        REQUIRE(param != nullptr);
        INFO(param->getParameterID().toStdString());
        CHECK(juce::VST3ClientExtensions::convertJuceParameterId(param->getParameterID()) != retired);
    }
    auto* feedback = proc->state.getParameter("echoFeedback");
    REQUIRE(feedback != nullptr);
    REQUIRE(feedback->isAutomatable());
    proc->setRoutes({});
    set(*proc, "morph", 0.0f);
    set(*proc, "mix", 0.8f);
    set(*proc, "guard", 0.0f);
    set(*proc, "bloom", 300.0f);
    set(*proc, "echo", 0.75f);
    set(*proc, "echoTime", 6.0f);
    set(*proc, "resolve", 0.0f);
    set(*proc, "pingPong", 0.0f);
    set(*proc, "echoTilt", 0.0f);

    // Turn Feedback up after the chord stops and before its first quarter-note repeat.
    const auto secondRepeat = [&](float normalised) {
        proc->reset();
        feedback->setValueNotifyingHost(0.0f);
        juce::AudioBuffer<float> audio(2, 256);
        juce::MidiBuffer midi;
        const int beat = static_cast<int>(48000.0 * 60.0 / Transport{}.bpm);
        const int second = proc->getLatencySamples() + 2 * beat;
        float peak = 0.0f;
        for (int at = 0; at < second + beat / 2; at += 256) {
            if (at == 4096)
                feedback->setValueNotifyingHost(normalised);
            audio.clear();
            if (at < 4096)
                for (int n = 0; n < 256; ++n)
                    for (int c = 0; c < 2; ++c)
                        audio.setSample(c, n, chordSample(at + n));
            proc->processBlock(audio, midi);
            if (at >= second)
                peak = std::max(peak, audio.getMagnitude(0, 256));
        }
        return peak;
    };
    CHECK(secondRepeat(0.0f) < 1.0e-5f);
    CHECK(secondRepeat(0.8f) > 0.01f);
    const auto params = proc->currentParams();
    CHECK(params[ParamId::feedback] == Catch::Approx(0.72f).margin(1e-5f));
    CHECK(params[ParamId::mix] == Catch::Approx(0.8f).margin(1e-5f));
    CHECK(params[ParamId::bloom] == Catch::Approx(300.0f).margin(1e-3f));
}

TEST_CASE("The host is told the echo's real tail, and an endless one while Hold or an audition plays",
          "[plugin][tail]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = prepared(512);
    proc->setRoutes(ModRoutes{});
    set(*proc, "echo", 0.0f);
    const double dry = proc->getTailLengthSeconds();
    CHECK(std::isfinite(dry));
    CHECK(dry > 4096.0 / 48000.0);
    CHECK(dry < 0.5);

    set(*proc, "echo", 0.5f);
    set(*proc, "echoFeedback", 0.0f);
    const double one = proc->getTailLengthSeconds();
    CHECK(one > dry);
    set(*proc, "echoFeedback", 0.6f);
    const double repeats = proc->getTailLengthSeconds();
    CHECK(std::isfinite(repeats));
    CHECK(repeats > one + 1.0);

    set(*proc, "hold", 1.0f);
    CHECK(std::isinf(proc->getTailLengthSeconds()));
    set(*proc, "hold", 0.0f);
    set(*proc, "audition", static_cast<float>(AuditionLoop::pad));
    CHECK(std::isinf(proc->getTailLengthSeconds()));
}

TEST_CASE("Undo, Redo and A/B outlive the editor's model, and a gesture is one step", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = prepared();
    const float morph = proc->currentParams()[ParamId::morph];
    {
        PluginModel model(*proc);
        model.begin(ParamId::morph);
        model.set(ParamId::morph, 0.2f);
        model.set(ParamId::morph, 0.9f);
        model.end(ParamId::morph);
        model.toggleAB();
        model.begin(ParamId::echo);
        model.set(ParamId::echo, 0.7f);
        model.end(ParamId::echo);
        model.toggleAB();
        CHECK(model.get(ParamId::echo) == Catch::Approx(spec(ParamId::echo).def).margin(1e-4f));
    }
    PluginModel reopened(*proc);
    CHECK(reopened.get(ParamId::morph) == Catch::Approx(0.9f).margin(1e-4f));
    REQUIRE(reopened.canUndo());
    reopened.undo();
    CHECK(reopened.get(ParamId::morph) == Catch::Approx(morph).margin(1e-4f));
}

TEST_CASE("A bypassed Resolvent meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<cn::PluginProcessor>();
    const auto take = hba::host::meterBypassed<cn::ui::Visuals>(*proc);
    REQUIRE(take.played.sounding);
    CHECK(take.faults() == "");
    const auto& played = take.playedFrame.engine;
    const auto& rest = take.bypassedFrame.engine;
    CHECK(rest.sampleRate == 48000.0f);
    CHECK(rest.fftSize == played.fftSize);
    CHECK(rest.latency == played.latency);
    CHECK(rest.toneCount == 0);
    CHECK(rest.arcCount == 0);
    CHECK(rest.echoLevel == 0.0f);
    CHECK(rest.duckGain == 1.0f);
}

TEST_CASE("Resolvent on a mono track outputs stereo, with or without its sidechain", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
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

TEST_CASE("Resolvent recall keeps surviving controls and discards the retired Bloom key and routes",
          "[plugin][recall]") {
    // Both VST3 fixtures predate echoFeedback. Only a new save can carry that control.
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto open = [](const char* name) {
        auto proc = prepared();
        set(*proc, "echoFeedback", 0.1f);
        hba::host::openFixture(*proc, hba::host::recallFixture(name));
        const auto state = proc->state.copyState();
        CHECK_FALSE(state.getChildWithProperty("id", "feedback").isValid());
        CHECK_FALSE(state["modMatrix"].toString().contains("\"feedback\""));
        return proc;
    };
    const auto value = [](PluginProcessor& proc, const char* id) { return proc.state.getParameter(id)->getValue(); };

    auto now = open("resolvent.vststate");
    CHECK(value(*now, "morph") == Catch::Approx(0.73f).margin(1e-6f));
    CHECK(value(*now, "echo") == Catch::Approx(0.62f).margin(1e-6f));

    CHECK(now->currentParams()[ParamId::feedback] == Catch::Approx(spec(ParamId::feedback).def));
    for (const auto& route : now->routes())
        if (route.source != ModSource::off)
            CHECK(Matrix::destInfo(route.dest).param != ParamId::feedback);

    now->state.getParameter("echoFeedback")->setValueNotifyingHost(0.75f);
    auto again = saveAndRestore(*now);
    CHECK(value(*again, "echoFeedback") == Catch::Approx(0.75f).margin(1e-6f));

    auto old = open("resolvent-1.0.0.vststate");
    CHECK(value(*old, "morph") == Catch::Approx(0.73f).margin(1e-6f));
    CHECK(old->currentParams()[ParamId::feedback] == Catch::Approx(spec(ParamId::feedback).def));
    std::vector<std::pair<ModSource, ParamId>> kept;
    for (const auto& route : old->routes())
        if (route.source != ModSource::off)
            kept.emplace_back(route.source, Matrix::destInfo(route.dest).param);
    CHECK(kept == std::vector<std::pair<ModSource, ParamId>>{{ModSource::mod1, ParamId::morph},
                                                             {ModSource::macro1, ParamId::morph},
                                                             {ModSource::macro4, ParamId::outputGain},
                                                             {ModSource::macro7, ParamId::outputGain},
                                                             {ModSource::macro8, ParamId::width}});

    old->state.getParameter("echoFeedback")->setValueNotifyingHost(0.8f);
    auto routes = old->routes();
    const auto free = std::find_if(routes.begin(), routes.end(),
                                   [](const ModRoute& route) { return route.source == ModSource::off; });
    REQUIRE(free != routes.end());
    *free = makeRoute(ModSource::macro2, ParamId::feedback, 0.4f);
    old->setRoutes(routes);
    auto reopened = saveAndRestore(*old);
    CHECK(value(*reopened, "echoFeedback") == Catch::Approx(0.8f).margin(1e-6f));
    const auto reopenedRoutes = reopened->routes();
    CHECK(std::any_of(reopenedRoutes.begin(), reopenedRoutes.end(), [](const ModRoute& route) {
        return route.source == ModSource::macro2 && Matrix::destInfo(route.dest).param == ParamId::feedback;
    }));
    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;
    float peak = 0.0f;
    bool finite = true;
    for (int block = 0, n = 0; block < 200; ++block) {
        for (int i = 0; i < 256; ++i, ++n)
            buffer.setSample(0, i, chordSample(n)), buffer.setSample(1, i, chordSample(n));
        old->processBlock(buffer, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 256; ++i) {
                finite = finite && std::isfinite(buffer.getSample(c, i));
                peak = std::max(peak, std::abs(buffer.getSample(c, i)));
            }
    }
    CHECK(finite);
    CHECK(peak > 0.01f);
}

TEST_CASE("Resolvent's MPE switch recalls a lower zone with independent finger and master bends", "[plugin][mpe]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = prepared();
    REQUIRE_FALSE(proc->mpe.on());
    CHECK_FALSE(proc->midiLearn().table().learnable(64));
    CHECK_FALSE(proc->midiLearn().table().learnable(74));
    proc->mpe.set(true);
    set(*proc, "follow", 1);
    set(*proc, "target", 0);
    juce::MemoryBlock session;
    proc->getStateInformation(session);
    proc->mpe.set(false);
    proc->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    REQUIRE(proc->mpe.on());
    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    const auto play = [&] {
        for (int i = 0; i < 48; ++i) {
            audio.clear();
            proc->processBlock(audio, midi);
            midi.clear();
        }
        return report(*proc);
    };
    using M = juce::MidiMessage;
    midi.addEvent(M::pitchWheel(2, 8704), 0);
    midi.addEvent(M::noteOn(2, 60, 0.8f), 2);
    midi.addEvent(M::noteOn(3, 60, 0.7f), 5);
    midi.addEvent(M::pitchWheel(1, 16383), 9);
    midi.addEvent(M::channelPressureChange(2, 127), 35);
    midi.addEvent(M::controllerEvent(3, 74, 127), 36);
    const auto live = play();
    CHECK(live.expressive);
    const auto weight = [](const auto& t, float hz) {
        for (int i = 0; i < t.toneCount; ++i) {
            const auto& tone = t.tone[static_cast<std::size_t>(i)];
            if (std::abs(tone.hz - hz) < 0.15f)
                return tone.weight;
        }
        return 0.f;
    };
    CHECK(weight(live, 349.23f) > 1);
    CHECK(weight(live, 293.66f) > 0);
    midi.addEvent(M::allNotesOff(2), 0);
    const auto other = play();
    CHECK(weight(other, 349.23f) == 0);
    CHECK(weight(other, 293.66f) > 0);
    proc->mpe.set(false);
    CHECK_FALSE(play().expressive);
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<cn::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] {
              cn::ui::Visuals visuals;
              proc->analysis.update(visuals, 0.016f);
              return visuals.engine.modPhase[0];
          }) == "");
}
