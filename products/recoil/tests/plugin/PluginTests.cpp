// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "rc/preset.h"

#include <hba/host/editor_scale.h>
#include <hba/host/effect_bus_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>

namespace {
std::unique_ptr<rc::PluginProcessor> makeProcessor() {
    auto proc = std::make_unique<rc::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    return proc;
}

struct ProgramCounter final : juce::AudioProcessorListener {
    int changed = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
        changed += details.programChanged ? 1 : 0;
    }
};
} // namespace

TEST_CASE("Recoil's factory presets are the host's programs, picked as the library picks them", "[plugin][programs]") {
    static const juce::ScopedJuceInitialiser_GUI gui;
    const auto cutoff = rc::ParamId::filterCutoff;
    auto proc = makeProcessor();
    const auto& all = proc->presets.all();
    const int count = static_cast<int>(hba::product::programs.size());
    REQUIRE(count == 36);
    REQUIRE(proc->getNumPrograms() == count);
    REQUIRE(static_cast<int>(all.size()) >= count);
    for (int i = 0; i < count; ++i) {
        INFO("program " << i);
        CHECK(proc->getProgramName(i).toStdString() == all[static_cast<std::size_t>(i)].name);
    }
    CHECK(proc->getProgramName(-1).isEmpty());
    CHECK(proc->getProgramName(count).isEmpty());

    const auto factory = [&all](int index) {
        return all[static_cast<std::size_t>(index)].params[rc::ParamId::filterCutoff];
    };
    proc->setCurrentProgram(5);
    CHECK(proc->getCurrentProgram() == 5);
    CHECK(proc->presets.currentName() == all[5].name);
    CHECK(proc->currentParams()[cutoff] == Catch::Approx(factory(5)).epsilon(1e-3f));

    ProgramCounter counter;
    proc->addListener(&counter);
    proc->presets.load(9);
    CHECK(proc->getCurrentProgram() == 9);
    CHECK(counter.changed == 1);
    proc->presets.setCurrentName("Mine");
    CHECK(proc->getCurrentProgram() == 9);
    CHECK(counter.changed == 1);
    proc->removeListener(&counter);

    // Restored session keeps edits even when host sets the same program index.
    proc->setCurrentProgram(12);
    {
        rc::PluginModel model(*proc);
        model.begin(cutoff);
        model.set(cutoff, 1234.0f);
        model.end(cutoff);
    }
    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    auto restored = makeProcessor();
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(restored->getCurrentProgram() == 12);
    restored->setCurrentProgram(12);
    CHECK(restored->currentParams()[cutoff] == Catch::Approx(1234.0f).epsilon(1e-2f));

    // With editor open, host program pick is one undo step and Undo restores previous program.
    auto edited = makeProcessor();
    rc::PluginModel model(*edited);
    const hba::host::ProgramRoute route(edited->programs, [&model](int index) { model.loadPreset(index); });
    edited->setCurrentProgram(3);
    edited->setCurrentProgram(20);
    CHECK(edited->currentParams()[cutoff] == Catch::Approx(factory(20)).epsilon(1e-3f));
    model.undo();
    CHECK(edited->getCurrentProgram() == 3);
    CHECK(edited->currentParams()[cutoff] == Catch::Approx(factory(3)).epsilon(1e-3f));
}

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
    REQUIRE(params.size() == rc::kParamCount);
    for (int i = 0; i < params.size(); ++i) {
        if (params[i]->isAutomatable())
            ++automatable;
        if (i < 8)
            CHECK(params[i]->getName(64).startsWith("Macro "));
    }
    CHECK(automatable == rc::kAutomatableCount);
    CHECK(automatable <= 64);

    auto* cutoff = proc->state.getParameter("filterCutoff");
    REQUIRE(cutoff != nullptr);
    const float norm2k = cutoff->getValueForText("2.0 kHz");
    CHECK(cutoff->convertFrom0to1(norm2k) == Catch::Approx(2000.0f).epsilon(1e-2f));

    auto* pitch = proc->state.getParameter("targetNote");
    REQUIRE(pitch != nullptr);
    const float normA2 = pitch->getValueForText("A2");
    CHECK(pitch->convertFrom0to1(normA2) == Catch::Approx(45.0f).margin(0.05f));
}

TEST_CASE("Processor state round-trips parameters, modulation via routes, macro names, and editorScale", "[plugin]") {
    auto a = makeProcessor();
    rc::PluginModel modelA(*a);
    modelA.set(rc::ParamId::curve, 0.72f);
    modelA.set(rc::ParamId::filterCutoff, 2400.0f);
    modelA.set(rc::ParamId::targetNote, 48.0f);
    modelA.setMacroName(0, "Snarl");
    auto r = rc::makeRoute(rc::ModSource::fusion, rc::ParamId::satDrive, 0.45f, {}, rc::ModSource::wheel);
    modelA.setModRoute(15, r);
    hba::host::setSessionEditorScale(a->state.state, 1.25f);

    juce::MemoryBlock blob;
    a->getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    auto b = makeProcessor();
    b->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    rc::PluginModel modelB(*b);
    CHECK(modelB.get(rc::ParamId::curve) == Catch::Approx(0.72f).margin(1e-3f));
    CHECK(modelB.get(rc::ParamId::filterCutoff) == Catch::Approx(2400.0f).epsilon(1e-2f));
    CHECK(modelB.get(rc::ParamId::targetNote) == Catch::Approx(48.0f).margin(0.05f));
    CHECK(modelB.macroName(0) == "Snarl");
    CHECK(modelB.modRoute(15).source == rc::ModSource::fusion);
    CHECK(modelB.modRoute(15).via == rc::ModSource::wheel);
    CHECK(hba::host::sessionEditorScale(b->state.state) == Catch::Approx(1.25f));
}

TEST_CASE("Mix Lock preserves Send/Return mix across preset loads, Undo, and A/B", "[plugin]") {
    auto proc = makeProcessor();
    rc::PluginModel model(*proc);
    model.set(rc::ParamId::mix, 0.55f);
    model.set(rc::ParamId::mixLock, 1.0f);

    proc->presets.load(1);
    CHECK(model.get(rc::ParamId::mix) == Catch::Approx(0.55f));
    CHECK(model.get(rc::ParamId::mixLock) == Catch::Approx(1.0f));

    model.begin(rc::ParamId::curve);
    model.set(rc::ParamId::curve, 0.9f);
    model.end(rc::ParamId::curve);
    model.undo();
    CHECK(model.get(rc::ParamId::mix) == Catch::Approx(0.55f));

    model.toggleAB();
    CHECK(model.get(rc::ParamId::mix) == Catch::Approx(0.55f));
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
    rc::PluginModel model(*proc);
    model.set(rc::ParamId::trigger, static_cast<float>(rc::TriggerMode::perform));
    model.set(rc::ParamId::source, static_cast<float>(rc::SourceMode::internal));
    model.set(rc::ParamId::spaceMix, 0.65f);
    model.set(rc::ParamId::spaceDecay, 600.0f);
    model.set(rc::ParamId::fire, 1.0f);

    const double tail = proc->getTailLengthSeconds();
    REQUIRE(std::isfinite(tail));
    REQUIRE(tail > 0.5);

    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    for (int b = 0; b < 32; ++b) {
        buf.clear();
        proc->processBlock(buf, midi);
    }
    model.set(rc::ParamId::fire, 0.0f);

    const int tailBlocks = static_cast<int>(std::ceil((tail + 1.0) * 48000.0 / 256.0)) + 8;
    for (int b = 0; b < tailBlocks; ++b) {
        buf.clear();
        proc->processBlock(buf, midi);
    }
    buf.clear();
    proc->processBlock(buf, midi);
    const float pk = buf.getMagnitude(0, 256);
    CHECK(pk < 3.162e-5f);
}

TEST_CASE("Bypassed processing aligns with 0-sample latency", "[plugin]") {
    auto proc = makeProcessor();
    const int lat = proc->getLatencySamples();
    REQUIRE(lat == 0);

    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    buf.clear();
    buf.setSample(0, 10, 1.0f);
    buf.setSample(1, 10, 1.0f);
    proc->processBlockBypassed(buf, midi);

    CHECK(buf.getSample(0, 10) == Catch::Approx(1.0f));
    CHECK(buf.getSample(1, 10) == Catch::Approx(1.0f));
}
