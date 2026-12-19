// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mutate in Vitrelith: stays within level limit, never falls silent, varies only marked parameters, one undo step.
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/host/mutate_probe.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <memory>

namespace {
constexpr int kPresses = 10;

constexpr std::array kLeftAlone{
    vt::ParamId::excModel, vt::ParamId::wgModel,   vt::ParamId::bodyMaterial, vt::ParamId::outputGain,
    vt::ParamId::subLevel, vt::ParamId::touchPlay, vt::ParamId::voiceMode,    vt::ParamId::glideMode,
    vt::ParamId::glideMs,  vt::ParamId::bendRange, vt::ParamId::octave,       vt::ParamId::quality,
    vt::ParamId::limit,    vt::ParamId::ceiling,
};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<vt::PluginProcessor> processor = std::make_unique<vt::PluginProcessor>();
    std::unique_ptr<vt::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<vt::PluginModel>(*processor);
    }
};
} // namespace

TEST_CASE("Vitrelith Mutate stays within level limit, never falls silent, moves only marked params, undoes in one step",
          "[plugin][mutate]") {
    Session s;
    auto& model = *s.model;
    REQUIRE(model.mutates());
    const auto take =
        hba::host::probeMutate(model, kPresses, 1.0f, [&] { return model.noteLevel(s.processor->currentParams()); });
    INFO("Init: " << take.made << " made, " << take.refused << " refused, loudest rise " << take.loudestRiseDb
                  << " dB, deepest fall " << take.deepestFallDb << " dB");
    CHECK(take.made >= kPresses / 2);
    CHECK(take.overLimit == 0);
    CHECK(take.silent == 0);
    CHECK(take.unmarkedMoved == 0);
    CHECK(take.notOneStep == 0);
    CHECK(take.continuousMoved > 0);
}

TEST_CASE("Vitrelith Mutate never varies macros or protected controls", "[plugin][mutate]") {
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
