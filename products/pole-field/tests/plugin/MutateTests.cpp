// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mutate in Pole Field: level-jump guard, marked parameter set, single-step Undo, A/B and session recall.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/mutate_probe.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>

namespace {
constexpr int kPresses = 8;

// Never varied: cube identity (preserves Imprint Cube), stereo routing, mix, sub-lock guardrails,
// gain staging/limiter, follower calibration/sources, glide, modulator speeds and quality.
constexpr std::array kLeftAlone{
    pf::ParamId::mix,       pf::ParamId::cube,      pf::ParamId::stereoMode, pf::ParamId::subLock,
    pf::ParamId::subSplit,  pf::ParamId::inputGain, pf::ParamId::outputGain, pf::ParamId::limit,
    pf::ParamId::ceiling,   pf::ParamId::envSens,   pf::ParamId::envAttack,  pf::ParamId::envRelease,
    pf::ParamId::mod1Speed, pf::ParamId::mod2Speed, pf::ParamId::mod3Speed,  pf::ParamId::mod4Speed,
    pf::ParamId::quality,   pf::ParamId::glide,     pf::ParamId::fmSource,   pf::ParamId::envSource,
};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<pf::PluginProcessor> processor = std::make_unique<pf::PluginProcessor>();
    std::unique_ptr<pf::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<pf::PluginModel>(*processor);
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
    "Pole Field's Mutate at full amount stays within the level limit and never falls silent, moves only what its "
    "table marks and undoes in one step",
    "[plugin][mutate]", pressesHold)

TEST_CASE("Pole Field's Mutate never varies a macro or a control it must leave alone", "[plugin][mutate]") {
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
    "Pole Field's Mutate is one undo step in the slot it was pressed in, and its amount comes back with the session",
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
    auto restored = std::make_unique<pf::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(pf::PluginModel(*restored).mutateAmount() == 0.75f);
    auto fresh = std::make_unique<pf::PluginProcessor>();
    fresh->prepareToPlay(48000.0, 256);
    CHECK(pf::PluginModel(*fresh).mutateAmount() == hba::core::kMutateDefaultAmount);
}
