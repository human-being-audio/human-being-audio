// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <hba/core/wav.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/render_quality_probe.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {
std::unique_ptr<pf::PluginProcessor> makeProcessor() { return std::make_unique<pf::PluginProcessor>(); }

float playedNow(pf::PluginProcessor& proc, pf::ParamId id) {
    pf::ui::Visuals visuals;
    proc.analysis.update(visuals, 0.016f);
    return visuals.engine.played[static_cast<std::size_t>(id)];
}

// A host restore of a session that carries nothing: every parameter, route, name, curve and imprint at its default
// (a new instance opens on Neuro Chew).
void restoreDefaults(pf::PluginProcessor& proc) {
    juce::MemoryBlock blob;
    pf::PluginProcessor::copyXmlToBinary(*juce::ValueTree(proc.state.state.getType()).createXml(), blob);
    proc.setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
}
} // namespace

TEST_CASE("Pole Field processes every factory preset and round-trips its state: routes, names, curves, imprint",
          "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    REQUIRE(proc->presets.all().size() >= 50);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    for (std::size_t idx = 0; idx < proc->presets.all().size(); ++idx) {
        proc->presets.load(static_cast<int>(idx));
        CHECK(proc->routes() == proc->presets.all()[idx].routes);
        CHECK(proc->macroNames() == proc->presets.all()[idx].macroNames);
        for (int i = 0; i < 256; ++i) {
            const float v = 0.35f * std::sin(2.0f * 3.14159265f * 110.0f * static_cast<float>(i) / 48000.0f);
            audio.setSample(0, i, v);
            audio.setSample(1, i, v);
        }
        proc->processBlock(audio, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < 256; ++i)
                REQUIRE(std::isfinite(audio.getSample(c, i)));
    }

    pf::ImprintData imp;
    imp.setSlot(0, pf::cubeAt(1).corners[2]);
    proc->imprint.set(imp, "TestSample");
    proc->curves.set(0, hba::dsp::curves::rampUp());
    auto routes = proc->routes();
    routes[30] = pf::makeRoute(pf::ModSource::mod3, pf::ParamId::fit, -0.25f,
                               hba::dsp::maps::make({{0.0f, 0.0f, 0.0f, hba::dsp::Segment::smooth},
                                                     {1.0f, 1.0f, 0.0f, hba::dsp::Segment::line}}));
    proc->setRoutes(routes);
    auto names = proc->macroNames();
    names[3] = "Wobble";
    proc->setMacroNames(names);

    juce::MemoryBlock stateBlob;
    proc->getStateInformation(stateBlob);
    auto restored = makeProcessor();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(stateBlob.getData(), static_cast<int>(stateBlob.getSize()));
    CHECK(restored->imprint.get().slotEnabled(0));
    CHECK(restored->imprint.slotLabel(0) == "TestSample");
    CHECK(restored->curves.get(0) == hba::dsp::curves::rampUp());
    CHECK(restored->routes() == routes);
    CHECK(restored->macroNames() == names);
}

TEST_CASE("A session restores from the defaults: what it does not carry takes its default", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    proc->presets.load(5);
    if (auto* p = proc->state.getParameter("res"))
        p->setValueNotifyingHost(0.1f);
    // A session that carries one parameter and nothing else.
    juce::ValueTree session(proc->state.state.getType());
    juce::ValueTree param("PARAM");
    param.setProperty("id", "morphX", nullptr);
    param.setProperty("value", 0.71f, nullptr);
    session.appendChild(param, nullptr);
    juce::MemoryBlock blob;
    proc->copyXmlToBinary(*session.createXml(), blob);
    proc->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    const auto params = proc->currentParams();
    CHECK(params[pf::ParamId::morphX] == Catch::Approx(0.71f).margin(1e-5f));
    CHECK(params[pf::ParamId::res] == Catch::Approx(pf::spec(pf::ParamId::res).def).margin(1e-5f));
    CHECK(proc->routes() == pf::defaultRoutes());
    CHECK(proc->macroNames() == pf::defaultMacroNames());
    CHECK_FALSE(proc->imprint.get().hasAny());
}

TEST_CASE("A new instance plays the preset it shows, and a host restore replaces it", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    CHECK(proc->presets.currentName() == "Neuro Chew");
    const int shown = proc->presets.currentIndex();
    // It leads the list, so the first press of the arrows beside its name walks from it, and back to it.
    REQUIRE(shown == 0);
    // Still among its own category, which leads: each category stays one run, as the library groups them.
    const auto& all = proc->presets.all();
    std::vector<std::string> categories;
    for (const auto& p : all)
        if (categories.empty() || categories.back() != p.category)
            categories.push_back(p.category);
    CHECK(std::set<std::string>(categories.begin(), categories.end()).size() == categories.size());
    const auto& preset = all[static_cast<std::size_t>(shown)];
    CHECK(proc->routes() == preset.routes);
    CHECK(proc->macroNames() == preset.macroNames);
    CHECK(proc->curves.all() == preset.curves);
    const auto opened = proc->currentParams();
    proc->presets.load(shown);
    CHECK(proc->currentParams() == opened);

    restoreDefaults(*proc);
    const auto restored = proc->currentParams();
    for (const auto& s : pf::kParams) {
        INFO(std::string(s.key));
        CHECK(restored[s.id] == Catch::Approx(s.def).epsilon(1e-4).margin(1e-5));
    }
    CHECK(proc->routes() == pf::defaultRoutes());
    CHECK(proc->macroNames() == pf::defaultMacroNames());
}

TEST_CASE("Host parameters: macros 0..7, 40 automatable in banks of eight, typed values read as shown", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    const auto& all = proc->getParameters();
    REQUIRE(all.size() == pf::kParamCount);
    int automatable = 0;
    for (int i = 0; i < all.size(); ++i) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(all[i]);
        REQUIRE(p != nullptr);
        CHECK(p->getParameterID().toStdString() == std::string(pf::kParams[static_cast<std::size_t>(i)].key));
        automatable += p->isAutomatable() ? 1 : 0;
        CHECK(p->isAutomatable() == (i < pf::kAutomatableCount));
    }
    CHECK(automatable == 40);
    // What the host shows, typed back in the host.
    auto* split = proc->state.getParameter("subSplit");
    CHECK(split->convertFrom0to1(split->getValueForText("82 Hz")) == Catch::Approx(82.0f).margin(0.01f));
    auto* release = proc->state.getParameter("envRelease");
    CHECK(release->convertFrom0to1(release->getValueForText("0.5 s")) == Catch::Approx(500.0f).margin(0.5f));
    auto* freq = proc->state.getParameter("freq");
    CHECK(freq->convertFrom0to1(freq->getValueForText("-12 st")) == Catch::Approx(-12.0f).margin(0.01f));
    auto* pos = proc->state.getParameter("drivePos");
    CHECK(std::lround(pos->convertFrom0to1(pos->getValueForText("After"))) == 2);
}

TEST_CASE("MIDI moves the poles through the routes it shows: bend, wheel, slide, pressure and CC121", "[plugin]") {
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
    juce::MidiBuffer empty;
    for (int i = 0; i < 16; ++i) {
        audio.clear();
        proc->processBlock(audio, empty);
    }
    const auto defaults = pf::Params::defaults();
    CHECK(playedNow(*proc, pf::ParamId::freq) == Catch::Approx(12.0f).margin(0.05f));
    CHECK(playedNow(*proc, pf::ParamId::morphX) ==
          Catch::Approx(std::min(1.0f, defaults[pf::ParamId::morphX] + 0.45f * 127.0f / 127.0f)).margin(0.02f));
    CHECK(playedNow(*proc, pf::ParamId::morphY) == Catch::Approx(defaults[pf::ParamId::morphY] + 0.45f).margin(0.02f));
    CHECK(playedNow(*proc, pf::ParamId::morphZ) == Catch::Approx(defaults[pf::ParamId::morphZ] + 0.4f).margin(0.02f));
    CHECK(playedNow(*proc, pf::ParamId::drive) == Catch::Approx(defaults[pf::ParamId::drive] + 0.25f).margin(0.02f));

    juce::MidiBuffer resetMidi;
    resetMidi.addEvent(juce::MidiMessage::controllerEvent(1, 121, 0), 0);
    audio.clear();
    proc->processBlock(audio, resetMidi);
    for (int i = 0; i < 16; ++i) {
        audio.clear();
        proc->processBlock(audio, empty);
    }
    CHECK(playedNow(*proc, pf::ParamId::freq) == Catch::Approx(0.0f).margin(0.05f));
    CHECK(playedNow(*proc, pf::ParamId::morphY) == Catch::Approx(defaults[pf::ParamId::morphY]).margin(0.02f));
}

TEST_CASE("Undo, redo and A/B hold parameters, routes, macro names, curves and the imprint", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    pf::PluginModel model(*proc);
    CHECK_FALSE(model.canUndo());

    const float x0 = model.get(pf::ParamId::morphX);
    model.begin(pf::ParamId::morphX);
    model.set(pf::ParamId::morphX, 0.9f);
    model.end(pf::ParamId::morphX);
    CHECK(model.canUndo());

    // A matrix edit is one undo step; one that changes nothing leaves none.
    const auto routesBefore = proc->routes();
    const auto namesBefore = proc->macroNames();
    model.beginMatrixEdit();
    model.setModRoute(31, pf::makeRoute(pf::ModSource::env, pf::ParamId::res, 0.5f));
    model.endMatrixEdit();
    CHECK(proc->routes()[31].source == pf::ModSource::env);
    model.setMacroName(0, "Snarl");
    CHECK(proc->macroNames()[0] == "Snarl");

    model.undo();
    CHECK(proc->macroNames() == namesBefore);
    model.undo();
    CHECK(proc->routes() == routesBefore);
    model.undo();
    CHECK(model.get(pf::ParamId::morphX) == Catch::Approx(x0).margin(1e-4f));
    model.redo();
    CHECK(model.get(pf::ParamId::morphX) == Catch::Approx(0.9f).margin(1e-4f));

    const auto depth = model.canUndo();
    model.beginMatrixEdit();
    model.endMatrixEdit();
    CHECK(model.canUndo() == depth);

    // A/B: B starts as A; edits on B leave A as it was.
    model.toggleAB();
    CHECK(model.isSlotB());
    model.begin(pf::ParamId::res);
    model.set(pf::ParamId::res, 0.05f);
    model.end(pf::ParamId::res);
    model.toggleAB();
    CHECK_FALSE(model.isSlotB());
    CHECK(model.get(pf::ParamId::res) != Catch::Approx(0.05f).margin(1e-4f));
}

TEST_CASE("Nudges coalesce into one undo step, a curve edit is one, and loading a session clears history", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    pf::PluginModel model(*proc);
    const float start = model.get(pf::ParamId::res);
    for (int i = 0; i < 5; ++i) {
        model.beginNudge(pf::ParamId::res);
        model.set(pf::ParamId::res, model.get(pf::ParamId::res) + 0.01f);
        model.end(pf::ParamId::res);
    }
    model.undo();
    CHECK(model.get(pf::ParamId::res) == Catch::Approx(start).margin(1e-4f));
    CHECK_FALSE(model.canUndo());

    model.beginCurveEdit();
    model.setModCurve(1, hba::dsp::curves::square());
    model.setModCurve(1, hba::dsp::curves::triangle());
    model.undo();
    CHECK(model.modCurve(1) == pf::defaultModCurves()[1]);

    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    model.begin(pf::ParamId::drive);
    model.set(pf::ParamId::drive, 0.9f);
    model.end(pf::ParamId::drive);
    CHECK(model.canUndo());
    proc->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("A preset with no imprint clears a stale one, and a capture imprints a corner as one undo step", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    juce::AudioProcessor::BusesLayout layout;
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.inputBuses.add(juce::AudioChannelSet::stereo());
    layout.outputBuses.add(juce::AudioChannelSet::stereo());
    REQUIRE(proc->isBusesLayoutSupported(layout));
    REQUIRE(proc->setBusesLayout(layout));
    proc->prepareToPlay(48000.0, 256);

    pf::ImprintData imp;
    imp.setSlot(2, pf::cubeAt(3).corners[1]);
    proc->imprint.set(imp, "Old");
    int plain = -1;
    for (std::size_t i = 0; i < proc->presets.all().size(); ++i)
        if (!proc->presets.all()[i].imprint.hasAny())
            plain = static_cast<int>(i);
    REQUIRE(plain >= 0);
    proc->presets.load(plain);
    CHECK_FALSE(proc->imprint.get().hasAny());

    juce::AudioBuffer<float> buf(4, 256);
    juce::MidiBuffer midi;
    for (int b = 0; b < 8; ++b) {
        for (int i = 0; i < 256; ++i) {
            const double t = static_cast<double>(b * 256 + i) / 48000.0;
            const auto s = static_cast<float>(0.5 * std::sin(2.0 * 3.141592653589793 * 900.0 * t) +
                                              0.35 * std::sin(2.0 * 3.141592653589793 * 2200.0 * t));
            for (int ch = 0; ch < 4; ++ch)
                buf.setSample(ch, i, s);
        }
        proc->processBlock(buf, midi);
    }
    pf::PluginModel model(*proc);
    model.refreshVisuals();
    REQUIRE(model.captureLiveImprint(1));
    CHECK(model.imprint().slotEnabled(1));
    CHECK(model.imprintSlotLabel(1) == "Live B");
    CHECK(std::lround(model.get(pf::ParamId::cube)) == pf::kNumCubes - 1);
    model.undo();
    CHECK_FALSE(model.imprint().slotEnabled(1));
    CHECK(std::lround(model.get(pf::ParamId::cube)) != pf::kNumCubes - 1);
}

TEST_CASE("A dropped file imprints from the mean of its channels, its NaN silent, as one undo step", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    pf::PluginModel model(*proc);

    // Three channels of tones and one NaN: what imprints is the folded mono with the NaN as silence.
    constexpr int kFrames = 9600;
    std::vector<float> interleaved(3u * kFrames), expected(kFrames);
    for (int i = 0; i < kFrames; ++i) {
        const double t = i / 48000.0;
        for (int ch = 0; ch < 3; ++ch)
            interleaved[static_cast<std::size_t>(3 * i + ch)] =
                static_cast<float>(0.3 * std::sin(2.0 * 3.141592653589793 * (500.0 + 900.0 * ch) * t));
    }
    interleaved[3u * 4000u + 1u] = std::numeric_limits<float>::quiet_NaN();
    for (int i = 0; i < kFrames; ++i) {
        float sum = 0.0f;
        for (int ch = 0; ch < 3; ++ch) {
            const float v = interleaved[static_cast<std::size_t>(3 * i + ch)];
            sum += std::isfinite(v) ? v : 0.0f;
        }
        expected[static_cast<std::size_t>(i)] = sum * (1.0f / 3.0f);
    }
    juce::TemporaryFile wav(".wav");
    const auto file = wav.getFile().getSiblingFile("Three Tones.wav");
    REQUIRE(hba::core::writeWavFloat(file.getFullPathName().toStdString(), interleaved, 3, 48000));

    REQUIRE(model.imprintFileToSlot(file, 0));
    CHECK(model.imprint().slotEnabled(0));
    CHECK(model.imprintSlotLabel(0) == "Three Tones");
    CHECK(model.imprint().slotCorner(0) == pf::imprintFromAudio(expected, 48000.0));
    model.undo();
    CHECK_FALSE(model.imprint().slotEnabled(0));

    CHECK_FALSE(model.imprintFileToSlot(file.getSiblingFile("Not There.wav"), 0));
    CHECK_FALSE(model.imprintFileToSlot(file, pf::kNumImprintSlots));
    file.deleteFile();
}

TEST_CASE("A mono track with a stereo sidechain renders only the main bus", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto render = [](bool withSidechain) {
        auto proc = makeProcessor();
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add(juce::AudioChannelSet::mono());
        layout.inputBuses.add(withSidechain ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled());
        layout.outputBuses.add(juce::AudioChannelSet::mono());
        REQUIRE(proc->setBusesLayout(layout));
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
    if (auto* lock = proc->state.getParameter("subLock"))
        lock->setValueNotifyingHost(0.0f);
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
    CHECK(std::abs(moment / sum - static_cast<double>(proc->getLatencySamples())) < 0.2);
}

TEST_CASE("Capturing the input for an imprint leaves its peaks to the input meter", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    pf::Analysis analysis;
    std::vector<float> in(256, 0.0f), out(256, 0.0f);
    in[100] = 0.9f;
    analysis.push(in.data(), in.data(), out.data(), out.data(), 256);
    std::vector<float> captured;
    double sampleRate = 0.0;
    analysis.snapshotInput(captured, sampleRate);
    REQUIRE(std::find(captured.begin(), captured.end(), 0.9f) != captured.end());
    pf::ui::Visuals visuals;
    analysis.update(visuals, 0.016f);
    CHECK(visuals.inPeakDbLeft == Catch::Approx(20.0f * std::log10(0.9f)).margin(0.01f));
    CHECK(visuals.inPeakDbRight == Catch::Approx(20.0f * std::log10(0.9f)).margin(0.01f));
}

TEST_CASE("The output meters hold each channel's loudest block and decay by elapsed time", "[plugin][meter]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    pf::Analysis analysis;
    const float left = -0.5f, right = 0.25f, quiet = 0.1f;
    analysis.push(&quiet, &quiet, &left, &right, 1);
    analysis.push(&quiet, &quiet, &quiet, &quiet, 1);
    pf::ui::Visuals visuals;
    analysis.update(visuals, 0.0f);
    const float leftDb = 20.0f * std::log10(-left);
    const float rightDb = 20.0f * std::log10(right);
    CHECK(visuals.peakDbLeft == Catch::Approx(leftDb).margin(0.01f));
    CHECK(visuals.peakDbRight == Catch::Approx(rightDb).margin(0.01f));
    analysis.update(visuals, 0.1f);
    CHECK(visuals.peakDbLeft == Catch::Approx(leftDb - 3.0f).margin(0.01f));
    CHECK(visuals.peakDbRight == Catch::Approx(rightDb - 3.0f).margin(0.01f));
}

TEST_CASE("A session Pole Field 1.1.3 saved plays its lanes as routes", "[plugin][state][legacy]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    // tests/fixtures/1.1.3: a session 1.1.3's own code saved, and the user preset it saved from the same settings.
    const juce::File old(PF_LEGACY_FIXTURE_DIR);
    juce::MemoryBlock state;
    REQUIRE(old.getChildFile("session-lanes.bin").loadFileAsData(state));
    const auto preset = pf::parsePreset(old.getChildFile("user/old-lanes.json").loadFileAsString().toStdString());
    REQUIRE(preset.has_value());

    pf::PluginProcessor proc;
    proc.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    const auto plays = [&](pf::PluginProcessor& p) {
        for (const auto& s : pf::kParams) {
            INFO(s.key);
            // As the preset, but for the Quality (8x), which the session keeps and a preset leaves to it.
            const float expected = s.id == pf::ParamId::quality ? 2.0f : preset->params[s.id];
            CHECK(p.state.getRawParameterValue(juce::String(std::string(s.key)))->load() ==
                  Catch::Approx(expected).margin(1e-3));
        }
        const auto routes = p.routes();
        for (std::size_t slot = 0; slot < routes.size(); ++slot) {
            INFO("route " << slot);
            CHECK(routes[slot].source == preset->routes[slot].source);
            CHECK(routes[slot].dest == preset->routes[slot].dest);
            CHECK(routes[slot].amount == Catch::Approx(preset->routes[slot].amount).margin(1e-5));
        }
        CHECK(p.macroNames() == preset->macroNames);
        CHECK(p.curves.all() == preset->curves);
        CHECK(p.imprint.slotLabel(0) == "Old Sample");
        CHECK(p.imprint.get() == preset->imprint);
        CHECK(p.presets.currentName() == "Old Lanes");
    };
    plays(proc);

    // Saved again, it is this version's session and opens as itself.
    juce::MemoryBlock resaved;
    proc.getStateInformation(resaved);
    pf::PluginProcessor reopened;
    reopened.setStateInformation(resaved.getData(), static_cast<int>(resaved.getSize()));
    plays(reopened);
}

TEST_CASE("A 1.1 session 1.2.0 opened and saved again opens as 1.2.0 played it", "[plugin][state][legacy]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::MemoryBlock old;
    REQUIRE(juce::File(PF_LEGACY_FIXTURE_DIR).getChildFile("session-lanes.bin").loadFileAsData(old));
    const auto xml = pf::PluginProcessor::getXmlFromBinary(old.getData(), static_cast<int>(old.getSize()));
    REQUIRE(xml != nullptr);
    // What 1.2.0 saved from it: the 1.1 lanes kept, each of its own parameters added at its default, no matrix.
    auto session = juce::ValueTree::fromXml(*xml);
    for (const auto& s : pf::kParams) {
        const juce::String id(std::string(s.key));
        if (!session.getChildWithProperty("id", id).isValid()) {
            juce::ValueTree param("PARAM");
            param.setProperty("id", id, nullptr);
            param.setProperty("value", s.def, nullptr);
            session.appendChild(param, nullptr);
        }
    }
    REQUIRE(session.getChildWithProperty("id", "lane1On").isValid());
    REQUIRE_FALSE(session.hasProperty("modMatrix"));
    juce::MemoryBlock saved;
    pf::PluginProcessor::copyXmlToBinary(*session.createXml(), saved);

    const auto playsAs120 = [&](pf::PluginProcessor& p) {
        for (const auto& s : pf::kParams) {
            INFO(s.key);
            const juce::String id(std::string(s.key));
            const float value =
                static_cast<float>(static_cast<double>(session.getChildWithProperty("id", id).getProperty("value")));
            CHECK(p.state.getRawParameterValue(id)->load() ==
                  Catch::Approx(p.state.getParameter(id)->getNormalisableRange().snapToLegalValue(value))
                      .epsilon(1e-4)
                      .margin(1e-4));
        }
        CHECK(p.routes() == pf::defaultRoutes());
    };
    pf::PluginProcessor proc;
    proc.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    playsAs120(proc);

    juce::MemoryBlock resaved;
    proc.getStateInformation(resaved);
    pf::PluginProcessor reopened;
    reopened.setStateInformation(resaved.getData(), static_cast<int>(resaved.getSize()));
    playsAs120(reopened);
}

TEST_CASE("Pole Field tells the host the engine's tail at its current settings", "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 512);
    proc->setRoutes(pf::ModRoutes{});
    const auto set = [&proc](const char* id, float value) {
        auto* param = proc->state.getParameter(id);
        REQUIRE(param != nullptr);
        param->setValueNotifyingHost(param->convertTo0to1(value));
    };
    set("res", 0.0f);
    const double broad = proc->getTailLengthSeconds();
    CHECK(std::isfinite(broad));
    set("res", 1.0f);
    set("freq", -48.0f);
    // Poles at Q 45 down at 30 Hz ring for seconds, far past the quarter second this once reported.
    CHECK(proc->getTailLengthSeconds() > 2.0);
    CHECK(proc->getTailLengthSeconds() > broad);
}

namespace {
// The tail an engine prepared as `proc`'s is (live, at its Quality) works out at its settings now.
double freshTail(const pf::PluginProcessor& proc, double rate) {
    pf::Engine engine;
    const auto params = proc.currentParams();
    engine.prepare(rate, 256, pf::kQualityFactors[static_cast<std::size_t>(params.choice(pf::ParamId::quality))]);
    return engine.tailSeconds(params, proc.routes(), proc.imprint.get());
}

void setPlain(pf::PluginProcessor& proc, const char* id, float value) {
    auto* param = proc.state.getParameter(id);
    REQUIRE(param != nullptr);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

pf::ModRoutes withRoute(pf::ModRoutes routes, pf::ParamId id, float amount) {
    routes[31] = pf::makeRoute(pf::ModSource::macro1, id, amount);
    return routes;
}
} // namespace

TEST_CASE("Pole Field's tail is the engine's at every factory preset, asked once or again", "[plugin][tail]") {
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
}

TEST_CASE("The call after any change to what Pole Field's tail is worked out from reports the new tail",
          "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    double rate = 48000.0;
    proc->prepareToPlay(rate, 256);
    setPlain(*proc, "cube", static_cast<float>(pf::kNumCubes - 1));
    setPlain(*proc, "res", 0.3f);
    proc->setRoutes(pf::ModRoutes{});
    const auto changes = [&](const char* what, auto&& change) {
        const double before = proc->getTailLengthSeconds();
        change();
        const double after = proc->getTailLengthSeconds();
        INFO(what << " changed the tail from " << before << " s to " << freshTail(*proc, rate)
                  << " s: the key Pole Field keeps its tail under must count it");
        CHECK(after == freshTail(*proc, rate));
        CHECK(after != before);
    };
    changes("a parameter", [&] { setPlain(*proc, "res", 0.8f); });
    changes("a route", [&] { proc->setRoutes(withRoute(proc->routes(), pf::ParamId::freq, -0.6f)); });
    changes("an imprinted corner", [&] {
        pf::ImprintData imprint;
        imprint.setSlot(0, pf::cubeAt(1).corners[2]);
        proc->imprint.set(imprint, "Test");
    });
    changes("the sample rate", [&] {
        rate = 96000.0;
        proc->prepareToPlay(rate, 256);
    });
    changes("the Quality", [&] { setPlain(*proc, "quality", 2.0f); });
}

TEST_CASE("A tail asked for while another thread changes the settings is the tail of settings it had",
          "[plugin][tail]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    constexpr double kRate = 48000.0;
    proc->prepareToPlay(kRate, 256);
    setPlain(*proc, "cube", static_cast<float>(pf::kNumCubes - 1));
    const pf::ModRoutes still{}, lower = withRoute(still, pf::ParamId::freq, -0.6f);
    pf::ImprintData plain, imprinted;
    imprinted.setSlot(0, pf::cubeAt(1).corners[2]);
    // Three settings, one bit each of a state: the routes, the imprint and Resonance. Only what differs is set.
    int current = -1;
    const auto apply = [&](int state) {
        const int differs = current < 0 ? 7 : state ^ current;
        current = state;
        if ((differs & 1) != 0)
            proc->setRoutes((state & 1) != 0 ? lower : still);
        if ((differs & 2) != 0)
            proc->imprint.set((state & 2) != 0 ? imprinted : plain, "Test");
        if ((differs & 4) != 0)
            setPlain(*proc, "res", (state & 4) != 0 ? 0.8f : 0.3f);
    };
    std::array<double, 8> tails{};
    for (int state = 0; state < 8; ++state) {
        apply(state);
        tails[static_cast<std::size_t>(state)] = freshTail(*proc, kRate);
    }
    REQUIRE(std::set<double>(tails.begin(), tails.end()).size() == tails.size());

    // Even while no change is under way, and then the state is (changes / 2) % 8.
    std::atomic<std::uint64_t> changes{0};
    std::atomic<bool> done{false};
    std::atomic<int> foreign{0}, stale{0}, settled{0};
    apply(0);
    std::thread host([&] {
        while (!done.load(std::memory_order_acquire)) {
            const std::uint64_t before = changes.load(std::memory_order_acquire);
            const double tail = proc->getTailLengthSeconds();
            const std::uint64_t after = changes.load(std::memory_order_acquire);
            if (std::ranges::find(tails, tail) == tails.end())
                foreign.fetch_add(1);
            if (before == after && before % 2 == 0) {
                settled.fetch_add(1);
                if (tail != tails[static_cast<std::size_t>((before / 2) % 8)])
                    stale.fetch_add(1);
            }
        }
    });
    for (int step = 1; step <= 160; ++step) {
        changes.fetch_add(1, std::memory_order_acq_rel);
        apply(step % 8);
        changes.fetch_add(1, std::memory_order_acq_rel);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    done.store(true, std::memory_order_release);
    host.join();
    CHECK(foreign.load() == 0);
    CHECK(stale.load() == 0);
    CHECK(settled.load() > 0);
    CHECK(proc->getTailLengthSeconds() == tails[160 % 8]);
}

TEST_CASE("A bypassed Pole Field meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    setPlain(*proc, "inputGain", 12.0f);
    setPlain(*proc, "outputGain", 24.0f);
    proc->prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;
    int at = 0;
    const auto sine = [&](float amplitude) {
        for (int i = 0; i < 512; ++i, ++at)
            for (int ch = 0; ch < 2; ++ch)
                buffer.setSample(ch, i,
                                 amplitude * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(at) / 48000.0f));
    };
    for (int b = 0; b < 20; ++b) {
        sine(0.9f);
        proc->processBlock(buffer, midi);
    }
    pf::ui::Visuals visuals;
    proc->analysis.update(visuals, 0.016f);
    REQUIRE(visuals.engine.active);
    REQUIRE(visuals.gainReductionDb > 1.0f);

    // The first bypassed block still plays the latency's length of what came in before it.
    sine(0.5f);
    proc->processBlockBypassed(buffer, midi);
    proc->analysis.update(visuals, 0.016f);
    for (int b = 0; b < 20; ++b) {
        sine(0.5f);
        proc->processBlockBypassed(buffer, midi);
    }
    proc->analysis.update(visuals, 1.0f);
    const float passing = 20.0f * std::log10(0.5f);
    CHECK(visuals.inPeakDbLeft == Catch::Approx(passing).margin(0.05f));
    CHECK(visuals.inPeakDbRight == Catch::Approx(passing).margin(0.05f));
    CHECK(visuals.peakDbLeft == Catch::Approx(passing).margin(0.05f));
    CHECK(visuals.peakDbRight == Catch::Approx(passing).margin(0.05f));
    CHECK(*std::ranges::max_element(visuals.inputSpectrumDb) > passing - 10.0f);
    CHECK_FALSE(visuals.engine.active);
    CHECK(visuals.engine.envLevel == 0.0f);
    CHECK(visuals.gainReductionDb == 0.0f);
    CHECK(visuals.engine.sampleRate == 48000.0f);
    CHECK(visuals.engine.oversampling == pf::kQualityFactors[1]);
}

TEST_CASE("Pole Field on a mono track outputs stereo, with or without its sidechain", "[plugin]") {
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

TEST_CASE("A session or a favourite naming a factory preset by its old name finds it by its new one",
          "[plugin][presets]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto proc = makeProcessor();
    const auto keyOf = [](const auto& p) { return p.category + "/" + p.name; };
    const auto shipped = proc->presets.all();
    for (const auto& renamed : pf::kRenamedFavourites) {
        INFO(renamed.was);
        CHECK(std::ranges::any_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.is; }));
        CHECK(std::ranges::none_of(shipped, [&](const auto& p) { return keyOf(p) == renamed.was; }));
    }
    for (const auto& renamed : pf::kRenamedPresets) {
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
        CHECK(std::ranges::any_of(pf::kRenamedFavourites, [&](const auto& r) { return r.was == was && r.is == is; }));
    }
}

TEST_CASE("Pole Field bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    // A high sine driven hard into the filterbank, nothing moving it: what is off the sine's harmonics is the drive
    // folding.
    hba::host::BounceSetup setup;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        for (const auto* id : {"motion", "res", "spread", "mod1On", "mod2On", "mod3On", "mod4On"})
            setParameter(p, id, 0.0f);
        setParameter(p, "drive", 1.0f);
        setParameter(p, "inputGain", 12.0f);
    };
    const auto make = [] { return std::make_unique<pf::PluginProcessor>(); };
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
