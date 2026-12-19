// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mutate in Lumenverb: level-jump guard, marked parameter set, single-step Undo, A/B and session recall.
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

// Never varied: gating/freeze/MIDI door, tempo-sync selectors, sub-lock guardrail, mix/mix-lock/ducking,
// follower calibration/source, gain staging, limiter/ceiling, glide and modulator speeds.
constexpr std::array kLeftAlone{
    ap::ParamId::choke,      ap::ParamId::chokeTime,    ap::ParamId::freeze,        ap::ParamId::duck,
    ap::ParamId::mix,        ap::ParamId::outputGain,   ap::ParamId::envSens,       ap::ParamId::mod1Speed,
    ap::ParamId::mod2Speed,  ap::ParamId::mod3Speed,    ap::ParamId::mod4Speed,     ap::ParamId::dvnSync,
    ap::ParamId::dvnBeats,   ap::ParamId::preDelaySync, ap::ParamId::preDelayBeats, ap::ParamId::midiDoor,
    ap::ParamId::subLock,    ap::ParamId::mixLock,      ap::ParamId::envSource,     ap::ParamId::envAttack,
    ap::ParamId::envRelease, ap::ParamId::inputGain,    ap::ParamId::limit,         ap::ParamId::ceiling,
    ap::ParamId::glide,
};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<ap::PluginProcessor> processor = std::make_unique<ap::PluginProcessor>();
    std::unique_ptr<ap::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<ap::PluginModel>(*processor);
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
    "Lumenverb's Mutate at full amount stays within the level limit and never falls silent, moves only what its "
    "table marks and undoes in one step",
    "[plugin][mutate]", pressesHold)

TEST_CASE("Lumenverb's Mutate never varies a macro or a control it must leave alone", "[plugin][mutate]") {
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

TEST_CASE("Lumenverb's Mutate opens the MIDI gate when measuring Gate-mode patches", "[plugin][mutate]") {
    Session s;
    auto& model = *s.model;
    model.set(ap::ParamId::midiDoor, static_cast<float>(ap::MidiDoor::gate));
    model.set(ap::ParamId::mix, 1.0f);

    // At 100% wet under MIDI Door = Gate, signalLevel must hold a note and respond to wet-chamber tone/level changes.
    ap::Params bright = s.processor->currentParams();
    bright[ap::ParamId::tilt] = 12.0f;
    bright[ap::ParamId::decay] = 6000.0f;
    ap::Params dark = bright;
    dark[ap::ParamId::tilt] = -12.0f;
    dark[ap::ParamId::decay] = 300.0f;
    const auto brightLevel = model.signalLevel(bright);
    const auto darkLevel = model.signalLevel(dark);
    CHECK(brightLevel.rmsDb > -40.0f);
    CHECK(std::abs(brightLevel.rmsDb - darkLevel.rmsDb) > 3.0f);

    // Independent held-note engine verifies Mutate keeps Gate-mode patches within the level limit.
    const auto take = hba::host::probeMutate(model, kPresses, 1.0f, [&] {
        constexpr double kRate = 48000.0;
        constexpr int kBlock = 256, kBlocks = 188;
        static const auto kAudio = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kBlocks, kRate, 172.0);
        ap::Engine engine;
        engine.prepare(kRate, kBlock);
        engine.setRoutes(s.processor->routes());
        engine.setModCurves(s.processor->curves.all());
        engine.noteOn(60);
        std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size());
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = kAudio[i * 2];
            right[i] = kAudio[i * 2 + 1];
        }
        const auto params = s.processor->currentParams();
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine.process(params, ap::Transport{172.0, ppq, true}, left.data() + at, right.data() + at, kBlock);
            ppq += 172.0 / 60.0 * kBlock / kRate;
        }
        return hba::core::measureLevel(left, right, kRate);
    });
    CHECK(take.made >= kPresses / 2);
    CHECK(take.overLimit == 0);
    CHECK(take.silent == 0);
    CHECK(take.unmarkedMoved == 0);
    CHECK(take.notOneStep == 0);
}

TEST_CASE(
    "Lumenverb's Mutate is one undo step in the slot it was pressed in, and its amount comes back with the session",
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
    auto restored = std::make_unique<ap::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(ap::PluginModel(*restored).mutateAmount() == 0.75f);
    auto fresh = std::make_unique<ap::PluginProcessor>();
    fresh->prepareToPlay(48000.0, 256);
    CHECK(ap::PluginModel(*fresh).mutateAmount() == hba::core::kMutateDefaultAmount);
}
