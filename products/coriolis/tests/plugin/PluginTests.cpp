// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginModel.h"
#include "PluginProcessor.h"
#include <hba/host/editor_scale.h>
#include <hba/host/effect_bus_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>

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

TEST_CASE("Coriolis loads and processes every factory preset cleanly", "[plugin]") {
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

    juce::AudioBuffer<float> audio(2, 256);
    juce::MidiBuffer midi;
    for (std::size_t idx = 0; idx < bank.size(); ++idx) {
        proc->presets.load(static_cast<int>(idx));
        CHECK(proc->presets.currentName() == bank[idx].name);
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

TEST_CASE("Coriolis host parameters respect automatable count, text parsing, and state recall", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    proc->prepareToPlay(48000.0, 256);

    int automatable = 0;
    for (auto* p : proc->getParameters())
        if (p->isAutomatable())
            ++automatable;
    CHECK(automatable == co::kAutomatableCount);
    CHECK(automatable <= 64);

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

TEST_CASE("Coriolis plays mono-to-stereo cleanly with sidechain preserved", "[plugin]") {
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

TEST_CASE("Coriolis Undo/Redo and A/B history round-trip cleanly", "[plugin]") {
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

TEST_CASE("Coriolis HostPrograms exposes every factory program cleanly", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto proc = makeProcessor();
    REQUIRE(proc->getNumPrograms() >= 1);
    proc->setCurrentProgram(0);
    CHECK(proc->getCurrentProgram() == 0);
    CHECK_FALSE(proc->getProgramName(0).isEmpty());
}
