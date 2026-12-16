// SPDX-License-Identifier: AGPL-3.0-or-later
// Mutate in Prism Vein: level-jump guard, marked parameter set, single-step Undo, A/B and session recall.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/mutate_probe.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>

namespace {
constexpr int kPresses = 8;

// Never varied: colour mix, vocoder carrier source, freeze, chord/key structure, shield sensitivity,
// sub crossover/level/mono, gain staging, limiter/ceiling, setup and modulator speeds.
constexpr std::array kLeftAlone{
    pv::ParamId::color,     pv::ParamId::carrier,     pv::ParamId::freeze,      pv::ParamId::progression,
    pv::ParamId::chord,     pv::ParamId::octave,      pv::ParamId::glideMs,     pv::ParamId::shieldSens,
    pv::ParamId::subLockHz, pv::ParamId::subLevelDb,  pv::ParamId::inputDb,     pv::ParamId::outputDb,
    pv::ParamId::ceilingDb, pv::ParamId::limitOn,     pv::ParamId::hold,        pv::ParamId::tuning,
    pv::ParamId::subMono,   pv::ParamId::chordSource, pv::ParamId::latencyMode, pv::ParamId::quality,
    pv::ParamId::demo,      pv::ParamId::mod1Speed,   pv::ParamId::mod2Speed,   pv::ParamId::mod3Speed,
    pv::ParamId::mod4Speed,
};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<pv::PluginProcessor> processor = std::make_unique<pv::PluginProcessor>();
    std::unique_ptr<pv::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<pv::PluginModel>(*processor);
    }
};

void pressesHold(hba::host::MutateStart start) {
    Session s;
    auto& model = *s.model;
    REQUIRE(model.mutates());
    REQUIRE(hba::host::startMutateFrom(model, start));
    const auto take =
        hba::host::probeMutate(model, kPresses, 1.0f, [&] { return model.signalLevel(s.processor->currentParams()); });
    INFO(model.presetName() << ": " << take.made << " made, " << take.refused << " refused, loudest rise "
                            << take.loudestRiseDb << " dB, deepest fall " << take.deepestFallDb << " dB");
    CHECK(take.made >= kPresses / 2);
    CHECK(take.overLimit == 0);
    CHECK(take.silent == 0);
    CHECK(take.unmarkedMoved == 0);
    CHECK(take.notOneStep == 0);
    CHECK(take.continuousMoved > 0);
}
} // namespace

HBA_MUTATE_TESTS(
    "Prism Vein's Mutate at full amount stays within the level limit and never falls silent, moves only what its "
    "table marks and undoes in one step",
    "[plugin][mutate]", pressesHold)

TEST_CASE("Prism Vein's Mutate never varies a macro or a control it must leave alone", "[plugin][mutate]") {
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

TEST_CASE(
    "Prism Vein's Mutate is one undo step in the slot it was pressed in, and its amount comes back with the session",
    "[plugin][mutate]") {
    Session s;
    auto& model = *s.model;
    model.setMutateAmount(0.75f);
    const auto a = hba::host::modelValues(model);
    model.toggleAB();
    REQUIRE(model.isSlotB());
    const auto b = hba::host::modelValues(model);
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
    auto restored = std::make_unique<pv::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(pv::PluginModel(*restored).mutateAmount() == 0.75f);
    auto fresh = std::make_unique<pv::PluginProcessor>();
    fresh->prepareToPlay(48000.0, 256);
    CHECK(pv::PluginModel(*fresh).mutateAmount() == hba::core::kMutateDefaultAmount);
}
