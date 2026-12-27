// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"
#include "rm/preset.h"

#include <hba/host/held_keys_probe.h>
#include <hba/host/editor_scale.h>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/render_quality_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {
std::unique_ptr<rm::PluginProcessor> makeProcessor() {
    auto proc = std::make_unique<rm::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    return proc;
}

// How often the host is told its program changed.
struct ProgramCounter final : juce::AudioProcessorListener {
    int changed = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
        changed += details.programChanged ? 1 : 0;
    }
};
} // namespace

TEST_CASE("Sendust's factory presets are the host's programs, picked as the library picks them", "[plugin][programs]") {
    const juce::ScopedJuceInitialiser_GUI gui; // the host's picks are applied on the message thread
    const auto cutoff = rm::ParamId::dubCutoff;
    auto proc = makeProcessor();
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

    // programs.txt only grows at its end, so a preset added later sits elsewhere in the library's order.
    const auto libraryIndex = [&all](int program) {
        const auto name = hba::product::programs[static_cast<std::size_t>(program)];
        const auto it = std::find_if(all.begin(), all.end(), [&](const auto& p) { return p.name == name; });
        REQUIRE(it != all.end());
        return static_cast<int>(it - all.begin());
    };
    const auto factory = [&all, &libraryIndex](int program) {
        return all[static_cast<std::size_t>(libraryIndex(program))].params[rm::ParamId::dubCutoff];
    };
    CHECK(libraryIndex(40) != 40);
    proc->setCurrentProgram(5);
    CHECK(proc->getCurrentProgram() == 5);
    CHECK(proc->presets.currentName() == hba::product::programs[5]);
    CHECK(proc->currentParams()[cutoff] == Catch::Approx(factory(5)).epsilon(1e-3f));
    proc->setCurrentProgram(40);
    CHECK(proc->presets.currentName() == hba::product::programs[40]);
    CHECK(proc->currentParams()[cutoff] == Catch::Approx(factory(40)).epsilon(1e-3f));

    proc->setCurrentProgram(99);
    CHECK(proc->presets.currentName() == "Chapel Exit");
    CHECK(proc->currentParams()[cutoff] == Catch::Approx(factory(99)).epsilon(1e-3f));

    ProgramCounter counter;
    proc->addListener(&counter);
    proc->presets.load(libraryIndex(9));
    CHECK(proc->getCurrentProgram() == 9);
    CHECK(counter.changed == 1);
    proc->presets.setCurrentName("Mine");
    CHECK(proc->getCurrentProgram() == 9);
    CHECK(counter.changed == 1);
    proc->removeListener(&counter);

    // A session saved on a program and edited after: the host setting that program again keeps the edit.
    proc->setCurrentProgram(12);
    {
        rm::PluginModel model(*proc);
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

    // With the editor open a pick is one undo step, and Undo takes the program back too.
    auto edited = makeProcessor();
    rm::PluginModel model(*edited);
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
    REQUIRE(all.size() >= hba::product::programs.size());
    CHECK(all.front().name == "Init");
    for (int i = 0; i < static_cast<int>(all.size()); ++i) {
        proc->presets.load(i);
        CHECK(proc->presets.currentName() == all[static_cast<std::size_t>(i)].name);
    }
}

TEST_CASE("Host parameters start with Macro 1..8", "[plugin]") {
    auto proc = makeProcessor();
    int automatable = 0;
    const auto& params = proc->getParameters();
    REQUIRE(params.size() == rm::kParamCount + hba::core::kDepthSlots);
    for (int i = 0; i < params.size(); ++i) {
        if (params[i]->isAutomatable())
            ++automatable;
        if (i < 8)
            CHECK(params[i]->getName(64).startsWith("Macro "));
    }
    CHECK(automatable == rm::kAutomatableCount + hba::core::kDepthSlots);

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

TEST_CASE("The matrix offers every destination in a group its menus list", "[plugin]") {
    auto proc = makeProcessor();
    const rm::PluginModel model(*proc);
    const auto groups = model.destGroupOrder();
    const auto dests = model.destinations();
    for (const int d : dests) {
        CAPTURE(model.param(d).name, model.destGroup(d));
        CHECK(std::ranges::count(groups, std::string(model.destGroup(d))) == 1);
    }
    for (const auto& group : groups) {
        CAPTURE(group);
        CHECK(std::ranges::any_of(dests, [&](int d) { return model.destGroup(d) == group; }));
    }
}

TEST_CASE("A slow echo's fingerprint in the library shows its echoes", "[plugin][library]") {
    auto proc = makeProcessor();
    const rm::PluginModel model(*proc);
    // Their first echo comes after 469 ms or more. A print taken before it is the input's, the same for them all.
    std::vector<std::array<float, 24>> prints;
    const auto presets = model.presets();
    for (const char* name : {"Init", "Abyss Fall", "Berlin Chord Echo", "Kingston Space Dub", "Spring Dub Chamber"}) {
        const auto at = std::ranges::find(presets, name, &rm::ui::PresetInfo::name);
        REQUIRE(at != presets.end());
        std::uint64_t key = 0;
        std::function<std::array<float, 24>()> job;
        REQUIRE(model.presetPrint(static_cast<int>(at - presets.begin()), key, job));
        prints.push_back(job());
    }
    for (std::size_t a = 0; a < prints.size(); ++a) {
        for (std::size_t b = 0; b < a; ++b) {
            float apart = 0.0f;
            for (std::size_t i = 0; i < prints[a].size(); ++i)
                apart = std::max(apart, std::abs(prints[a][i] - prints[b][i]));
            CAPTURE(a, b);
            CHECK(apart > 0.05f); // 2.7 dB in some band
        }
    }
}

TEST_CASE("A bypassed Sendust meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<rm::PluginProcessor>();
    const auto take = hba::host::meterBypassed<rm::ui::Visuals>(*proc);
    REQUIRE(take.played.sounding);
    CHECK(take.faults() == "");
    const auto& played = take.playedFrame.engine;
    const auto& rest = take.bypassedFrame.engine;
    CHECK(rest.sampleRate == 48000.0f);
    CHECK(rest.bpm == played.bpm);
    CHECK(rest.envLevel == 0.0f);
    CHECK(rest.springLevel == 0.0f);
    CHECK(rest.motorSpeed == 1.0f);
    for (const float level : rest.headLevel)
        CHECK(level == 0.0f);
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
    // Init's macros, all at full with the wheel, reach the bloom zone, whose tail is honestly infinite.
    proc->setRoutes(rm::ModRoutes{});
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

TEST_CASE("Sendust bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    hba::host::BounceSetup setup;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        setParameter(p, "tapeInDry", 1.0f);
        setParameter(p, "mix", 0.0f);
        setParameter(p, "drive", 1.0f);
        setParameter(p, "formulation", 3.0f); // Worn oxide
        setParameter(p, "subLock", 0.0f);
        setParameter(p, "limit", 0.0f);
        setParameter(p, "motion", 0.0f);
        setParameter(p, "wear", 0.0f);
        setParameter(p, "headBump", 0.0f);
        setParameter(p, "gapLoss", 0.0f);
        setParameter(p, "tilt", 0.0f);
        setParameter(p, "quality", 0.0f); // 1x live
    };
    const auto make = [] { return std::make_unique<rm::PluginProcessor>(); };
    const auto found = hba::host::compareRenderQuality(make, setup, 2, setup.inputHz);
    INFO("folded partials: live 1x " << found.liveFoldDb << " dB, bounced 4x " << found.bounceFoldDb << " dB");
    CHECK(found.finite);
    CHECK(found.liveUntouched);
    CHECK(found.asLiveBouncesLive);
    CHECK(found.bounceIsThatStep);
    CHECK(found.switchesBack);
    CHECK(found.bounceFoldDb < found.liveFoldDb - 20.0);

    const auto session = hba::host::checkRenderQualitySession(make, 2);
    CHECK(session.restored == 2);
    CHECK(session.oldSession == hba::core::kRenderAsLive);
}

TEST_CASE("Sendust updates Quality and reported latency without a MessageManager", "[plugin][render-quality]") {
    REQUIRE(juce::MessageManager::getInstanceWithoutCreating() == nullptr);
    auto proc = std::make_unique<rm::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    auto* quality = proc->state.getParameter("quality");
    REQUIRE(quality != nullptr);

    quality->setValueNotifyingHost(0.0f); // 1x
    const int lat1x = proc->getLatencySamples();
    quality->setValueNotifyingHost(0.5f); // 2x
    const int lat2x = proc->getLatencySamples();
    quality->setValueNotifyingHost(1.0f); // 4x
    const int lat4x = proc->getLatencySamples();
    CHECK(lat1x < lat2x);
    CHECK(lat2x < lat4x);
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<rm::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] {
              rm::ui::Visuals visuals;
              proc->analysis.update(visuals, 0.016f);
              return visuals.engine.modPhase[0];
          }) == "");
}
