// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mutate in Strike Body: how loud a variation plays, what a press may move, one undo step, A/B and the session.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/core/mutate.h>
#include <hba/core/test/sweep.h>
#include <hba/host/mutate_probe.h>

#include "sb/engine.h"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace {
constexpr int kPresses = 8;

// Never varied: the output, the limiter and Bypass, the layers' levels, mutes and solo, the kit's Ghost threshold,
// choke and key tracking, and Quality.
constexpr std::array kLeftAlone{
    sb::ParamId::outputDb,   sb::ParamId::limiter,   sb::ParamId::bypass,   sb::ParamId::bodyLevel,
    sb::ParamId::shellLevel, sb::ParamId::wireLevel, sb::ParamId::bodyMute, sb::ParamId::shellMute,
    sb::ParamId::wireMute,   sb::ParamId::layerSolo, sb::ParamId::subMono,  sb::ParamId::ghostBelow,
    sb::ParamId::chokeMode,  sb::ParamId::keyTrack,  sb::ParamId::quality,
};

// What Strike Body sets itself after a variation: the layers' alignment (PluginModel::finishMutation).
constexpr std::array kAligned{static_cast<int>(sb::ParamId::bodyPhase), static_cast<int>(sb::ParamId::shellOffsetMs),
                              static_cast<int>(sb::ParamId::shellInvert), static_cast<int>(sb::ParamId::wireOffsetMs),
                              static_cast<int>(sb::ParamId::wireInvert)};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<sb::PluginProcessor> processor = std::make_unique<sb::PluginProcessor>();
    std::unique_ptr<sb::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<sb::PluginModel>(*processor);
    }
};

// One sound's presses: what every case below checks.
void pressesHold(hba::host::MutateStart start) {
    Session s;
    auto& model = *s.model;
    REQUIRE(model.mutates());
    REQUIRE(hba::host::startMutateFrom(model, start));
    const auto take = hba::host::probeMutate(
        model, kPresses, 1.0f, [&] { return model.hitLevel(s.processor->currentParams()); }, kAligned);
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
    "Strike Body's Mutate at full amount stays within the level limit and never falls silent, moves only what its "
    "table marks and undoes in one step",
    "[plugin][mutate]", pressesHold)

TEST_CASE("Strike Body's Mutate never varies a macro or a control it must leave alone", "[plugin][mutate]") {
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
    "Strike Body's Mutate is one undo step in the slot it was pressed in, and its amount comes back with the session",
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
    auto restored = std::make_unique<sb::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(sb::PluginModel(*restored).mutateAmount() == 0.75f);
    auto fresh = std::make_unique<sb::PluginProcessor>();
    fresh->prepareToPlay(48000.0, 256);
    CHECK(sb::PluginModel(*fresh).mutateAmount() == hba::core::kMutateDefaultAmount);
}

TEMPLATE_TEST_CASE_SIG("Auto-align and Mutate never lower Lock, in any factory preset with any macro at full",
                       "[plugin][mutate]", ((std::size_t kSlice), kSlice), 0, 1, 2, 3) {
    using P = sb::ParamId;
    Session s;
    auto& model = *s.model;
    auto& proc = *s.processor;
    // The meter as the hit the editor strikes reads it.
    const auto lockOf = [&](sb::Params p) {
        p.set(P::humanize, 0.0f);
        auto engine = std::make_unique<sb::Engine>();
        engine->prepare(48000.0, 64, 2);
        engine->setRoutes(proc.playedRoutes());
        engine->setCurves(proc.modCurves());
        engine->process(p, nullptr, nullptr, 0);
        engine->trigger(sb::Articulation::main, sb::kShownVelocity, 1.0f);
        std::array<float, 64> l{}, r{};
        for (int block = 0; block < 16; ++block)
            engine->process(p, l.data(), r.data(), 64);
        return engine->telemetry().phaseLockPct;
    };
    constexpr float kRead = 0.05f; // a value a host's 0..1 round trip moves
    for (const auto at : hba::core::test::sweepSlice(proc.presets.all().size(), kSlice, 4, 11))
        for (int macro = -1; macro < sb::kMacroCount; ++macro) {
            const int i = static_cast<int>(at);
            proc.presets.load(i);
            if (macro >= 0)
                model.set(sb::macroParam(macro), 1.0f);
            const auto set = proc.currentParams();
            INFO(proc.presets.all()[at].name << ", macro " << macro + 1);

            // A variation as a press draws it.
            std::vector<hba::core::MutateSlot> slots;
            for (const auto& ps : sb::kParams)
                slots.push_back({sb::toNormalised(ps, set[ps.id]), ps.mutate, static_cast<int>(ps.choices.size())});
            const auto drawn = hba::core::drawMutation(slots, 1.0f, static_cast<std::uint32_t>(i * 9 + macro + 2));
            std::vector<float> values(set.values.begin(), set.values.end());
            for (std::size_t p = 0; p < values.size(); ++p)
                if (drawn[p] != slots[p].position)
                    values[p] = sb::fromNormalised(sb::kParams[p], drawn[p]);
            const auto paramsOf = [&] {
                sb::Params p = set;
                for (std::size_t k = 0; k < values.size(); ++k)
                    p.set(static_cast<P>(k), values[k]);
                return p;
            };
            const float varied = lockOf(paramsOf());
            model.finishMutation(values);
            CHECK(lockOf(paramsOf()) >= varied - kRead);

            const float before = lockOf(set);
            model.runAutoAlign();
            CHECK(lockOf(proc.currentParams()) >= before - kRead);
        }
}
