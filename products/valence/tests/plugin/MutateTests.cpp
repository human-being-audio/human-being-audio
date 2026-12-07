// SPDX-License-Identifier: AGPL-3.0-or-later
// Mutate in Valence: how loud a variation plays, what a press may move, one undo step, A/B and the session, which
// keeps its amount beside the on-render Quality.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/mutate_probe.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>

namespace {
constexpr int kPresses = 16;

// Never varied: the output and the sub's level, the effects' mixes, the saws' count, the second oscillator's pitch, the
// oscillators' modes and wave banks, the LFOs' depths (one can reach pitch), the voicing and Quality.
constexpr std::array kLeftAlone{
    vl::ParamId::outputGain, vl::ParamId::subLevel,  vl::ParamId::phaserMix,    vl::ParamId::chorusMix,
    vl::ParamId::delayMix,   vl::ParamId::reverbMix, vl::ParamId::hyperDensity, vl::ParamId::osc2Semi,
    vl::ParamId::osc2Fine,   vl::ParamId::osc1Mode,  vl::ParamId::osc1Wave,     vl::ParamId::osc2Mode,
    vl::ParamId::osc2Wave,   vl::ParamId::monoSubHz, vl::ParamId::playMode,     vl::ParamId::glide,
    vl::ParamId::bendRange,  vl::ParamId::octave,    vl::ParamId::quality,      vl::ParamId::lfo1Amt,
    vl::ParamId::lfo2Amt,
};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<vl::PluginProcessor> processor = std::make_unique<vl::PluginProcessor>();
    std::unique_ptr<vl::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<vl::PluginModel>(*processor);
    }
};
} // namespace

TEST_CASE("Valence's Mutate at full amount stays within the level limit and never falls silent, moves only what its "
          "table marks and undoes in one step",
          "[plugin][mutate]") {
    Session s;
    auto& model = *s.model;
    REQUIRE(model.mutates());
    const int presets = static_cast<int>(model.presets().size());
    REQUIRE(presets > 1);
    // The sound a new instance opens with, then the first and last factory presets.
    for (const int preset : {-1, 0, presets - 1}) {
        if (preset >= 0)
            model.loadPreset(preset);
        const auto take = hba::host::probeMutate(model, kPresses, 1.0f,
                                                 [&] { return model.noteLevel(s.processor->currentParams()); });
        INFO(model.presetName() << ": " << take.made << " made, " << take.refused << " refused, loudest rise "
                                << take.loudestRiseDb << " dB, deepest fall " << take.deepestFallDb << " dB");
        CHECK(take.made >= kPresses / 2);
        CHECK(take.overLimit == 0);
        CHECK(take.silent == 0);
        CHECK(take.unmarkedMoved == 0);
        CHECK(take.notOneStep == 0);
        CHECK(take.continuousMoved > 0);
    }
}

TEST_CASE("Valence's Mutate never varies a macro or a control it must leave alone", "[plugin][mutate]") {
    Session s;
    const auto& model = *s.model;
    for (const auto id : kLeftAlone)
        CHECK(model.param(static_cast<int>(id)).mutate == 0.0f);
    for (int k = 0; k < model.macroCount(); ++k)
        CHECK(model.param(model.macroParam(k)).mutate == 0.0f);
    int marked = 0;
    for (int p = 0; p < model.paramCount(); ++p)
        if (const float share = model.param(p).mutate; share > 0.0f) {
            ++marked;
            CHECK(share <= 0.5f);
        }
    CHECK(marked >= 8);
}

TEST_CASE("Valence's Mutate is one undo step in the slot it was pressed in, and its amount comes back with the session",
          "[plugin][mutate]") {
    Session s;
    auto& model = *s.model;
    model.setMutateAmount(0.75f);
    const auto a = hba::host::modelValues(model);
    model.toggleAB();
    REQUIRE(model.isSlotB());
    const auto b = hba::host::modelValues(model);
    // A press: the first seed the level limit lets through.
    bool made = false;
    for (std::uint32_t seed = 1; !made && seed <= 8; ++seed)
        made = model.mutate(seed);
    REQUIRE(made);
    const auto varied = hba::host::modelValues(model);
    CHECK_FALSE(hba::host::sameValues(model, varied, b));
    model.toggleAB();
    CHECK(hba::host::sameValues(model, hba::host::modelValues(model), a));
    model.toggleAB();
    CHECK(hba::host::sameValues(model, hba::host::modelValues(model), varied));
    model.undo();
    CHECK(hba::host::sameValues(model, hba::host::modelValues(model), b));
    model.loadPreset(0);
    CHECK(model.mutateAmount() == 0.75f);

    juce::MemoryBlock blob;
    s.processor->getStateInformation(blob);
    auto restored = std::make_unique<vl::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(vl::PluginModel(*restored).mutateAmount() == 0.75f);
    auto fresh = std::make_unique<vl::PluginProcessor>();
    fresh->prepareToPlay(48000.0, 256);
    CHECK(vl::PluginModel(*fresh).mutateAmount() == hba::core::kMutateDefaultAmount);
}

TEST_CASE("Valence's session brings back its Mutate amount and its on-render Quality together, and presets, A/B and "
          "Undo leave both where they are",
          "[plugin][mutate][render-quality]") {
    Session s;
    auto& model = *s.model;
    model.setMutateAmount(0.25f);
    s.processor->renderQuality.set(2);
    bool made = false;
    for (std::uint32_t seed = 1; !made && seed <= 8; ++seed)
        made = model.mutate(seed);
    REQUIRE(made);
    model.undo();
    model.loadPreset(0);
    model.toggleAB();
    CHECK(model.mutateAmount() == 0.25f);
    CHECK(s.processor->renderQuality.step() == 2);

    juce::MemoryBlock blob;
    s.processor->getStateInformation(blob);
    auto restored = std::make_unique<vl::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(vl::PluginModel(*restored).mutateAmount() == 0.25f);
    CHECK(restored->renderQuality.step() == 2);
}
