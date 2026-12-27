// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mutate in Phase Weld: level-jump guard, marked parameter set, single-step Undo, A/B and session recall.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/mutate_probe.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>

namespace {
constexpr int kPresses = 8;

// Never varied: mix, sidechain/peer routing, monitoring/audition switches, sub polarity/shield/trim,
// live performance XY offsets, gain staging/limiter/auto-makeup and quality.
constexpr std::array kLeftAlone{
    cd::ParamId::mix,           cd::ParamId::sensitivity,    cd::ParamId::triggerSource, cd::ParamId::deltaListen,
    cd::ParamId::subPolarity,   cd::ParamId::subShield,      cd::ParamId::subGain,       cd::ParamId::perfX,
    cd::ParamId::perfY,         cd::ParamId::peerRole,       cd::ParamId::peerSendBus,   cd::ParamId::limit,
    cd::ParamId::ceiling,       cd::ParamId::outputGain,     cd::ParamId::autoGain,      cd::ParamId::quality,
    cd::ParamId::auditionScene, cd::ParamId::monitorTrigger,
};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<cd::PluginProcessor> processor = std::make_unique<cd::PluginProcessor>();
    std::unique_ptr<cd::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<cd::PluginModel>(*processor);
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
    "Phase Weld's Mutate at full amount stays within the level limit and never falls silent, moves only what its "
    "table marks and undoes in one step",
    "[plugin][mutate]", pressesHold)

TEST_CASE("Phase Weld's Mutate never varies a macro or a control it must leave alone", "[plugin][mutate]") {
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
    "Phase Weld's Mutate is one undo step in the slot it was pressed in, and its amount comes back with the session",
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
    auto restored = std::make_unique<cd::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(cd::PluginModel(*restored).mutateAmount() == 0.75f);
    auto fresh = std::make_unique<cd::PluginProcessor>();
    fresh->prepareToPlay(48000.0, 256);
    CHECK(cd::PluginModel(*fresh).mutateAmount() == hba::core::kMutateDefaultAmount);
}

TEST_CASE("Mutate measures its variations without taking a track's Peer Bus", "[plugin][mutate][peer]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto& bus = cd::FieldBusRegistry::instance().bus(0);
    cd::FieldBusRegistry::instance().resetAll();
    const std::vector<float> in(512, 0.25f);
    const auto wroteOnto = [&](std::uint64_t sender) {
        const auto before = bus.written();
        bus.publishAudio(in.data(), in.data(), 512, 0, 0.25f, sender);
        return bus.written() > before;
    };
    REQUIRE(wroteOnto(1001));
    {
        cd::PluginProcessor processor;
        const cd::PluginModel model(processor);
        model.signalLevel(processor.currentParams());
        CHECK_FALSE(wroteOnto(1002));
        CHECK(wroteOnto(1001));
    }
    cd::FieldBusRegistry::instance().resetAll();
}
