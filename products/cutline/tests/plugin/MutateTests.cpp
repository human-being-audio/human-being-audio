// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mutate in Cutline: how loud a variation of the kit plays, what a press may move, one undo step.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/mutate_probe.h>

#include <catch2/catch_test_macros.hpp>

#include <memory>

namespace {
constexpr int kPresses = 6;

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<cl::PluginProcessor> processor = std::make_unique<cl::PluginProcessor>();
    std::unique_ptr<cl::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<cl::PluginModel>(*processor);
    }
};

// The kit as the scene plays it, which is what a press is measured by.
hba::core::Level kitLevel(const cl::PluginModel& model) {
    return model.mutateLevel(hba::host::modelValues(model)).value_or(hba::core::Level{});
}

void pressesHold(hba::host::MutateStart start) {
    Session s;
    auto& model = *s.model;
    REQUIRE(model.mutates());
    REQUIRE(hba::host::startMutateFrom(model, start));
    const auto take = hba::host::probeMutate(model, kPresses, 1.0f, [&] { return kitLevel(model); });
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

HBA_MUTATE_TESTS("Cutline's Mutate at full amount keeps the kit within the level limit and never silent, moves only "
                 "the hit controls its table marks and undoes in one step",
                 "[plugin][mutate]", pressesHold)

TEST_CASE("Cutline's Mutate varies only a voice's hit controls, never a macro, a lane's level or its engine",
          "[plugin][mutate]") {
    Session s;
    const auto& model = *s.model;
    for (int k = 0; k < model.macroCount(); ++k)
        CHECK(model.param(model.macroParam(k)).mutate == 0.0f);
    int marked = 0;
    for (int p = 0; p < model.paramCount(); ++p) {
        const float share = model.param(p).mutate;
        if (share <= 0.0f)
            continue;
        ++marked;
        INFO(cl::spec(static_cast<cl::ParamId>(p)).key);
        CHECK(share <= 0.5f);
        CHECK(cl::spec(static_cast<cl::ParamId>(p)).timing == cl::ModTiming::hit);
        CHECK(cl::spec(static_cast<cl::ParamId>(p)).unit != cl::Unit::dB);
    }
    CHECK(marked >= 8 * 8);
}
