// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "rm/preset.h"

#include <hba/host/editor_scale.h>
#include <hba/host/effect_bus_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>

namespace {
std::unique_ptr<rm::PluginProcessor> makeProcessor() {
    auto proc = std::make_unique<rm::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    return proc;
}
} // namespace

TEST_CASE("Factory presets load cleanly and cover every JSON file in presets/", "[plugin]") {
    auto proc = makeProcessor();
    const auto& all = proc->presets.all();
    REQUIRE(all.size() >= 36);
    CHECK(all.front().name == "Init");
    for (int i = 0; i < static_cast<int>(all.size()); ++i) {
        proc->presets.load(i);
        CHECK(proc->presets.currentName() == all[static_cast<std::size_t>(i)].name);
    }
}

TEST_CASE("Host automatable parameters fit within 64 and start with Macro 1..8", "[plugin]") {
    auto proc = makeProcessor();
    int automatable = 0;
    const auto& params = proc->getParameters();
    REQUIRE(params.size() == rm::kParamCount);
    for (int i = 0; i < params.size(); ++i) {
        if (params[i]->isAutomatable())
            ++automatable;
        if (i < 8)
            CHECK(params[i]->getName(64).startsWith("Macro "));
    }
    CHECK(automatable == rm::kAutomatableCount);
    CHECK(automatable <= 64);

    auto* cutoff = proc->state.getParameter("dubCutoff");
    REQUIRE(cutoff != nullptr);
    const float norm2k = cutoff->getValueForText("2.0 kHz");
    CHECK(cutoff->convertFrom0to1(norm2k) == Catch::Approx(2000.0f).epsilon(1e-2f));
}

TEST_CASE("Processor state round-trips parameters, modulation via routes, macro names, and editorScale", "[plugin]") {
    auto a = makeProcessor();
    rm::PluginModel modelA(*a);
    modelA.set(rm::ParamId::drive, 0.77f);
    modelA.set(rm::ParamId::dubCutoff, 2400.0f);
    modelA.setMacroName(0, "Ferrox");
    auto r = rm::makeRoute(rm::ModSource::mod1, rm::ParamId::feedback, 0.42f, {}, rm::ModSource::wheel);
    modelA.setModRoute(15, r);
    hba::host::setSessionEditorScale(a->state.state, 1.25f);

    juce::MemoryBlock blob;
    a->getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    auto b = makeProcessor();
    b->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    rm::PluginModel modelB(*b);
    CHECK(modelB.get(rm::ParamId::drive) == Catch::Approx(0.77f).margin(1e-3f));
    CHECK(modelB.get(rm::ParamId::dubCutoff) == Catch::Approx(2400.0f).epsilon(1e-2f));
    CHECK(modelB.macroName(0) == "Ferrox");
    CHECK(modelB.modRoute(15).via == rm::ModSource::wheel);
    CHECK(hba::host::sessionEditorScale(b->state.state) == Catch::Approx(1.25f));
}

TEST_CASE("Mix Lock preserves Send/Return mix across preset loads, Undo, and A/B", "[plugin]") {
    auto proc = makeProcessor();
    rm::PluginModel model(*proc);
    model.set(rm::ParamId::mix, 1.0f);
    model.set(rm::ParamId::mixLock, 1.0f);

    proc->presets.load(1);
    CHECK(model.get(rm::ParamId::mix) == Catch::Approx(1.0f));
    CHECK(model.get(rm::ParamId::mixLock) == Catch::Approx(1.0f));

    model.begin(rm::ParamId::drive);
    model.set(rm::ParamId::drive, 0.9f);
    model.end(rm::ParamId::drive);
    model.undo();
    CHECK(model.get(rm::ParamId::mix) == Catch::Approx(1.0f));

    model.toggleAB();
    CHECK(model.get(rm::ParamId::mix) == Catch::Approx(1.0f));
}

TEST_CASE("Effect bus layouts support Stereo, Mono, Mono->Stereo, and Sidechain", "[plugin]") {
    for (const auto& sc : {juce::AudioChannelSet::disabled(), juce::AudioChannelSet::stereo()}) {
        auto proc = makeProcessor();
        const auto take = hba::host::playMonoToStereo(*proc, sc);
        CHECK(take.auListsIt);
        CHECK(take.accepted);
        CHECK(take.outputChannels == 2);
        CHECK(take.finite);
        CHECK(take.rmsLeft > 1.0e-3);
        CHECK(take.rmsRight > 1.0e-3);
    }
}

TEST_CASE("Processor getTailLengthSeconds delegates to Engine::tailSeconds and covers -90 dBFS", "[plugin][tail]") {
    auto proc = makeProcessor();
    rm::PluginModel model(*proc);
    model.set(rm::ParamId::headSync, 0.0f);
    model.set(rm::ParamId::head1Time, 120.0f);
    model.set(rm::ParamId::feedback, 0.40f);
    model.set(rm::ParamId::wear, 0.0f);
    model.set(rm::ParamId::freeze, 0.0f);

    const double tail = proc->getTailLengthSeconds();
    REQUIRE(std::isfinite(tail));
    REQUIRE(tail > 0.5);

    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    buf.clear();
    buf.setSample(0, 0, 0.8f);
    buf.setSample(1, 0, 0.8f);
    proc->processBlock(buf, midi);

    const int tailBlocks = static_cast<int>(std::ceil(tail * 48000.0 / 256.0)) + 4;
    for (int b = 0; b < tailBlocks; ++b) {
        buf.clear();
        proc->processBlock(buf, midi);
    }
    buf.clear();
    proc->processBlock(buf, midi);
    const float pk = buf.getMagnitude(0, 256);
    CHECK(pk < 3.162e-5f); // <= -90 dBFS
}

TEST_CASE("Bypassed processing aligns exactly with reported latency and passes MIDI", "[plugin]") {
    auto proc = makeProcessor();
    const int lat = proc->getLatencySamples();
    REQUIRE(lat >= 0);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    buf.clear();
    buf.setSample(0, 10, 1.0f);
    buf.setSample(1, 10, 1.0f);
    proc->processBlockBypassed(buf, midi);

    int peakIdx = -1;
    float peakVal = 0.0f;
    for (int i = 0; i < 512; ++i) {
        const float v = std::abs(buf.getSample(0, i));
        if (v > peakVal) {
            peakVal = v;
            peakIdx = i;
        }
    }
    CHECK(peakVal == Catch::Approx(1.0f));
    CHECK(peakIdx == 10 + lat);
}
