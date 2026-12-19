// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mutate in Hitglide: level-jump guard, marked parameter set, single-step Undo, A/B and session recall.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/core/test_signals.h>
#include <hba/host/mutate_probe.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace {
constexpr int kPresses = 8;

// Never varied: timing/trigger structure, musical key/sub-octave, source/capture routing, mix/mix-lock,
// live triggers, follower setup, gain staging, limiter, audio threshold, internal BPM and touch play.
constexpr std::array kLeftAlone{
    rc::ParamId::trigger,   rc::ParamId::span,        rc::ParamId::cycle,       rc::ParamId::startRate,
    rc::ParamId::startHz,   rc::ParamId::targetNote,  rc::ParamId::subOctave,   rc::ParamId::subSplitHz,
    rc::ParamId::source,    rc::ParamId::kitHit,      rc::ParamId::freeze,      rc::ParamId::dryDuck,
    rc::ParamId::mix,       rc::ParamId::outputGain,  rc::ParamId::fire,        rc::ParamId::latch,
    rc::ParamId::envSens,   rc::ParamId::mod1Speed,   rc::ParamId::mod2Speed,   rc::ParamId::mod3Speed,
    rc::ParamId::mod4Speed, rc::ParamId::captureBand, rc::ParamId::subLock,     rc::ParamId::envSource,
    rc::ParamId::envAttack, rc::ParamId::envRelease,  rc::ParamId::inputGain,   rc::ParamId::limit,
    rc::ParamId::ceiling,   rc::ParamId::mixLock,     rc::ParamId::audioThresh, rc::ParamId::internalBpm,
    rc::ParamId::touchPlay,
};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<rc::PluginProcessor> processor = std::make_unique<rc::PluginProcessor>();
    std::unique_ptr<rc::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<rc::PluginModel>(*processor);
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
    "Hitglide's Mutate at full amount stays within the level limit and never falls silent, moves only what its "
    "table marks and undoes in one step",
    "[plugin][mutate]", pressesHold)

TEST_CASE("Hitglide's Mutate never varies a macro or a control it must leave alone", "[plugin][mutate]") {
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

TEST_CASE("Hitglide's Mutate holds the level limit on MIDI-triggered patches as well", "[plugin][mutate]") {
    Session s;
    auto& model = *s.model;
    model.set(rc::ParamId::trigger, static_cast<float>(rc::TriggerMode::midi));
    model.set(rc::ParamId::source, static_cast<float>(rc::SourceMode::internal));
    model.set(rc::ParamId::mix, 1.0f);
    const auto take =
        hba::host::probeMutate(model, kPresses, 1.0f, [&] { return model.signalLevel(s.processor->currentParams()); });
    CHECK(take.made >= kPresses / 2);
    CHECK(take.overLimit == 0);
    CHECK(take.silent == 0);
    CHECK(take.unmarkedMoved == 0);
    CHECK(take.notOneStep == 0);
}

TEST_CASE(
    "Hitglide's Mutate is one undo step in the slot it was pressed in, and its amount comes back with the session",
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
    auto restored = std::make_unique<rc::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(rc::PluginModel(*restored).mutateAmount() == 0.75f);
    auto fresh = std::make_unique<rc::PluginProcessor>();
    fresh->prepareToPlay(48000.0, 256);
    CHECK(rc::PluginModel(*fresh).mutateAmount() == hba::core::kMutateDefaultAmount);
}
