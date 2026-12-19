// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mutate in Strand: stays within level limit, never falls silent, varies only marked parameters, one undo step.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/mutate_probe.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <memory>

namespace {
constexpr int kPresses = 10;

constexpr std::array kLeftAlone{
    sn::ParamId::oscAOctave, sn::ParamId::outputGain, sn::ParamId::subLevel, sn::ParamId::touchPlay,
    sn::ParamId::voiceMode,  sn::ParamId::glideMode,  sn::ParamId::glideMs,  sn::ParamId::bendRange,
    sn::ParamId::octave,     sn::ParamId::quality,    sn::ParamId::limit,    sn::ParamId::ceiling,
};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<sn::PluginProcessor> processor = std::make_unique<sn::PluginProcessor>();
    std::unique_ptr<sn::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<sn::PluginModel>(*processor);
    }
};

void pressesHold(hba::host::MutateStart start) {
    Session s;
    auto& model = *s.model;
    REQUIRE(model.mutates());
    REQUIRE(hba::host::startMutateFrom(model, start));
    const auto take =
        hba::host::probeMutate(model, kPresses, 1.0f, [&] { return model.noteLevel(s.processor->currentParams()); });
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
    "Strand Mutate stays within level limit, never falls silent, moves only marked params, undoes in one step",
    "[plugin][mutate]", pressesHold)

TEST_CASE("Strand Mutate never varies macros or protected controls", "[plugin][mutate]") {
    Session s;
    const auto& model = *s.model;
    for (const auto id : kLeftAlone)
        CHECK(model.param(static_cast<int>(id)).mutate == 0.0f);
    for (int k = 0; k < model.macroCount(); ++k)
        CHECK(model.param(model.macroParam(k)).mutate == 0.0f);
    int marked = 0;
    for (int p = 0; p < model.paramCount(); ++p) {
        if (const float share = model.param(p).mutate; share > 0.0f) {
            ++marked;
            CHECK(share <= 0.5f);
        }
    }
    CHECK(marked >= 16);
}
