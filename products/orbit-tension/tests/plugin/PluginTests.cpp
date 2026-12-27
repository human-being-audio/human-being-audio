// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <hba/host/held_keys_probe.h>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/mutate_probe.h>
#include <hba/host/render_quality_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {
std::unique_ptr<co::PluginProcessor> makeProcessor() { return std::make_unique<co::PluginProcessor>(); }

std::unique_ptr<co::PluginProcessor> saveAndRestore(co::PluginProcessor& proc) {
    juce::MemoryBlock blob;
    proc.getStateInformation(blob);
    auto restored = makeProcessor();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    return restored;
}
} // namespace

TEST_CASE("Orbit Tension loads and processes every factory preset cleanly", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    const auto& bank = proc->presets.all();
    REQUIRE_FALSE(bank.empty());

    std::size_t files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(CO_PRESET_DIR))
        files += entry.path().extension() == ".json" ? 1u : 0u;
    const auto factory = static_cast<std::size_t>(
        std::count_if(bank.begin(), bank.end(), [](const co::Preset& p) { return p.category != "User"; }));
    CHECK(factory == files);
    INFO("Keep all 100 Orbit Tension factory programs in the plug-in when expanding the bank.");
    CHECK(factory >= 100);

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    for (std::size_t idx = 0; idx < bank.size(); ++idx) {
        CAPTURE(bank[idx].name);
        proc->presets.load(static_cast<int>(idx));
        CHECK(proc->presets.currentName() == bank[idx].name);
        CHECK(proc->macroNames() == bank[idx].macroNames);
        CHECK(proc->routes() == bank[idx].routes);
        for (int b = 0; b < 4; ++b) {
            for (int i = 0; i < 256; ++i) {
                const float t = static_cast<float>(b * 256 + i) / 48000.0f;
                const float v = 0.35f * std::sin(2.0f * 3.14159265f * 110.0f * t);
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

TEST_CASE("Orbit Tension host parameters respect automatable count, text parsing, and state recall", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);

    int automatable = 0;
    for (auto* p : proc->getParameters())
        if (p->isAutomatable())
            ++automatable;
    CHECK(automatable == co::kAutomatableCount + hba::core::kDepthSlots);

    auto* cutoff = proc->state.getParameter("filterCutoff");
    REQUIRE(cutoff != nullptr);
    const float norm = cutoff->getValueForText("2.4k");
    CHECK(cutoff->convertFrom0to1(norm) == Catch::Approx(2400.0f).margin(5.0f));

    auto* morph = proc->state.getParameter("morph");
    REQUIRE(morph != nullptr);
    morph->setValueNotifyingHost(morph->convertTo0to1(0.73f));
    auto restored = saveAndRestore(*proc);
    CHECK(restored->currentParams()[co::ParamId::morph] == Catch::Approx(0.73f).margin(1e-3f));
}

TEST_CASE("A bypassed Orbit Tension meters the audio passing and shows its engine at rest", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<co::PluginProcessor>();
    const auto take = hba::host::meterBypassed<co::ui::Visuals>(*proc);
    REQUIRE(take.played.sounding);
    CHECK(take.faults() == "");
    const auto& played = take.playedFrame.engine;
    const auto& rest = take.bypassedFrame.engine;
    CHECK(rest.sampleRate == 48000.0f);
    CHECK(rest.bpm == played.bpm);
    CHECK(rest.envLevel == 0.0f);
    CHECK(rest.tankGain == 1.0f);
    for (const float level : rest.nodeLevel)
        CHECK(level == 0.0f);
}

TEST_CASE("Orbit Tension plays mono-to-stereo cleanly with sidechain preserved", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    for (const auto& sc : {juce::AudioChannelSet::disabled(), juce::AudioChannelSet::stereo()}) {
        auto proc = makeProcessor();
        const auto take = hba::host::playMonoToStereo(*proc, sc);
        CHECK(take.auListsIt);
        CHECK(take.accepted);
        CHECK(take.outputChannels == 2);
        CHECK(take.finite);
        CHECK(take.rmsLeft > 0.05);
        CHECK(take.rmsRight > 0.05);
    }
}

TEST_CASE("Orbit Tension Undo/Redo and A/B history round-trip cleanly", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    co::PluginModel model(*proc);

    const float initialMorph = model.get(co::ParamId::morph);
    model.begin(co::ParamId::morph);
    model.set(co::ParamId::morph, 0.88f);
    model.end(co::ParamId::morph);
    CHECK(model.get(co::ParamId::morph) == Catch::Approx(0.88f).margin(1e-3f));
    REQUIRE(model.canUndo());
    model.undo();
    CHECK(model.get(co::ParamId::morph) == Catch::Approx(initialMorph).margin(1e-3f));
    REQUIRE(model.canRedo());
    model.redo();
    CHECK(model.get(co::ParamId::morph) == Catch::Approx(0.88f).margin(1e-3f));

    model.toggleAB();
    CHECK(model.isSlotB());
    model.toggleAB();
    CHECK_FALSE(model.isSlotB());
}

TEST_CASE("Orbit Tension HostPrograms exposes every factory program cleanly", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    REQUIRE(proc->getNumPrograms() >= 1);
    proc->setCurrentProgram(0);
    CHECK(proc->getCurrentProgram() == 0);
    CHECK_FALSE(proc->getProgramName(0).isEmpty());
}

TEST_CASE("Orbit Tension reset, Mix Lock, full state round-trip, and gesture balance hold", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);

    // Full state round-trip preserves custom ModCurves, ModRoutes (with via + MapCurve), and MacroNames.
    hba::dsp::MapCurve mapCurve;
    mapCurve.count = 3;
    mapCurve.points[0] = {0.0f, 0.0f};
    mapCurve.points[1] = {0.5f, 0.8f};
    mapCurve.points[2] = {1.0f, 1.0f};
    auto routes = proc->routes();
    routes[20] = co::makeRoute(co::ModSource::mod1, co::ParamId::filterCutoff, -0.45f, mapCurve, co::ModSource::wheel);
    proc->setRoutes(routes);
    auto names = proc->macroNames();
    names[0] = "Flux";
    proc->setMacroNames(names);
    const auto customCurve = hba::dsp::curves::rampUp();
    proc->curves.set(0, customCurve);

    auto restored = saveAndRestore(*proc);
    CHECK(restored->routes()[20] == routes[20]);
    CHECK(restored->macroNames()[0] == "Flux");
    CHECK(restored->curves.get(0) == customCurve);

    // Mix Lock preserves mix across preset loads, and no-op load/step/drag leave no undo step.
    co::PluginModel model(*proc);
    model.begin(co::ParamId::mix);
    model.set(co::ParamId::mix, 0.27f);
    model.end(co::ParamId::mix);
    model.begin(co::ParamId::mixLock);
    model.set(co::ParamId::mixLock, 1.0f);
    model.end(co::ParamId::mixLock);
    model.loadPreset(1);
    CHECK(model.get(co::ParamId::mix) == Catch::Approx(0.27f).margin(1e-3f));

    proc->history = {};
    model.loadPreset(-1);
    model.stepPreset(0);
    model.begin(co::ParamId::morph);
    model.end(co::ParamId::morph);
    CHECK_FALSE(model.canUndo());

    // Excite wet tail then reset() -> next silent block must be silent.
    proc->reset();
    juce::AudioBuffer<float> audio(2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < 512; ++i) {
        audio.setSample(0, i, 0.6f);
        audio.setSample(1, i, 0.6f);
    }
    proc->processBlock(audio, midi);
    proc->reset();
    audio.clear();
    proc->processBlock(audio, midi);
    float peak = 0.0f;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 512; ++i)
            peak = std::max(peak, std::abs(audio.getSample(c, i)));
    CHECK(peak < 1.0e-5f);
}

TEST_CASE("Orbit Tension Mutate stays within level limits, respects marked parameters, persists amount, and undoes in "
          "one step",
          "[plugin][mutate]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);
    co::PluginModel model(*proc);
    REQUIRE(model.mutates());

    model.setMutateAmount(0.75f);
    CHECK(model.mutateAmount() == Catch::Approx(0.75f).margin(1e-5f));
    auto restored = saveAndRestore(*proc);
    co::PluginModel restoredModel(*restored);
    CHECK(restoredModel.mutateAmount() == Catch::Approx(0.75f).margin(1e-5f));

    const auto levelNow = [&] {
        const auto vals = hba::host::modelValues(model);
        return model.mutateLevel(vals).value_or(hba::core::Level{});
    };
    const auto take = hba::host::probeMutate(model, 8, 1.0f, levelNow);
    CHECK(take.made >= 4);
    CHECK(take.overLimit == 0);
    CHECK(take.silent == 0);
    CHECK(take.unmarkedMoved == 0);
    CHECK(take.notOneStep == 0);
    CHECK(take.continuousMoved > 0);
}

TEST_CASE("Orbit Tension bounces at its on-render Quality and plays live as before", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    hba::host::BounceSetup setup;
    setup.patch = [](juce::AudioProcessor& p) {
        using hba::host::setParameter;
        setParameter(p, "mix", 1.0f);
        setParameter(p, "drive", 1.0f);
        setParameter(p, "subLock", 0.0f);
        setParameter(p, "limit", 0.0f);
        setParameter(p, "motion", 0.0f);
        setParameter(p, "fbBtoA", 0.0f);
        setParameter(p, "fbDtoC", 0.0f);
        setParameter(p, "fbSpiral", 0.0f);
        setParameter(p, "filterModel", 0.0f);
        setParameter(p, "nodeALevel", 0.0f);
        setParameter(p, "nodeBLevel", 0.0f);
        setParameter(p, "nodeCLevel", 0.0f);
        setParameter(p, "nodeDLevel", 0.0f);
        setParameter(p, "quality", 0.0f); // 1x live
    };
    const auto make = [] { return std::make_unique<co::PluginProcessor>(); };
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

TEST_CASE("Orbit Tension updates Quality and reported latency without a MessageManager", "[plugin][render-quality]") {
    REQUIRE(juce::MessageManager::getInstanceWithoutCreating() == nullptr);
    auto proc = std::make_unique<co::PluginProcessor>();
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

TEST_CASE("Orbit Tension tells the host the engine's tail at its current settings and tempo", "[plugin][tail]") {
    struct PlayHead final : juce::AudioPlayHead {
        double bpm = 120.0;
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setBpm(bpm);
            return info;
        }
    };
    juce::ScopedJuceInitialiser_GUI juceInit;
    PlayHead head;
    auto proc = makeProcessor();
    proc->setPlayHead(&head);
    proc->prepareToPlay(48000.0, 256);
    proc->setRoutes(co::ModRoutes{});
    const auto play = [&](double bpm) {
        head.bpm = bpm;
        juce::AudioBuffer<float> audio(2, 256);
        juce::MidiBuffer midi;
        audio.clear();
        proc->processBlock(audio, midi);
    };
    const auto set = [&proc](co::ParamId id, float value) {
        auto* param = proc->state.getParameter(juce::String(std::string(co::spec(id).key)));
        REQUIRE(param != nullptr);
        param->setValueNotifyingHost(param->convertTo0to1(value));
    };
    // An engine of its own, which has played a block at `bpm`.
    const auto fresh = [&proc](double bpm) {
        co::Engine engine;
        engine.prepare(48000.0, 256);
        std::vector<float> l(256), r(256);
        engine.process(proc->currentParams(), co::Transport{bpm, 0.0, false}, l.data(), r.data(), 256);
        return engine.tailSeconds(proc->currentParams(), proc->routes());
    };

    for (const auto id : {co::ParamId::fbBtoA, co::ParamId::fbDtoC, co::ParamId::fbSpiral, co::ParamId::tempoSync})
        set(id, id == co::ParamId::tempoSync ? 1.0f : 0.0f);
    set(co::ParamId::nodeAEngine, static_cast<float>(co::NodeEngine::vortex));
    set(co::ParamId::nodeAFeedback, 0.9f);
    play(60.0);
    const double slow = proc->getTailLengthSeconds();
    CHECK(std::isfinite(slow));
    CHECK(slow == Catch::Approx(fresh(60.0)));
    play(240.0);
    CHECK(proc->getTailLengthSeconds() == Catch::Approx(fresh(240.0)));
    CHECK(proc->getTailLengthSeconds() < slow);

    set(co::ParamId::freeze, 1.0f);
    CHECK(std::isinf(proc->getTailLengthSeconds()));
    set(co::ParamId::freeze, 0.0f);
    CHECK(std::isfinite(proc->getTailLengthSeconds()));

    // A route counts though its source is at rest.
    set(co::ParamId::nodeAEngine, static_cast<float>(co::NodeEngine::cavity));
    set(co::ParamId::nodeAFeedback, 0.6f);
    co::ModRoutes routes{};
    routes[0] = co::makeRoute(co::ModSource::macro1, co::ParamId::fbBtoA, 0.95f);
    const double unrouted = proc->getTailLengthSeconds();
    proc->setRoutes(routes);
    CHECK(proc->getTailLengthSeconds() > unrouted);
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<co::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] {
              co::ui::Visuals visuals;
              proc->analysis.update(visuals, 0.016f);
              return visuals.engine.modPhase[0];
          }) == "");
}
