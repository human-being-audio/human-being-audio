// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mutate in Sendust: level-jump guard, marked parameter set, single-step Undo, A/B and session recall.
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

// Never varied: tempo-sync division, momentary transport/dub holds, sub anchor, mix/mix-lock/tape-bus routing,
// follower calibration/source, gain staging, limiter/ceiling, glide, inertia, MIDI door and quality.
constexpr std::array kLeftAlone{
    rm::ParamId::headSync,  rm::ParamId::headBeats,  rm::ParamId::sendThrow,  rm::ParamId::freeze,
    rm::ParamId::subAnchor, rm::ParamId::mix,        rm::ParamId::outputGain, rm::ParamId::envSens,
    rm::ParamId::mod1Speed, rm::ParamId::mod2Speed,  rm::ParamId::mod3Speed,  rm::ParamId::mod4Speed,
    rm::ParamId::tapeInDry, rm::ParamId::brake,      rm::ParamId::reverse,    rm::ParamId::kick,
    rm::ParamId::dubThrow,  rm::ParamId::midiMode,   rm::ParamId::subLock,    rm::ParamId::envSource,
    rm::ParamId::envAttack, rm::ParamId::envRelease, rm::ParamId::inputGain,  rm::ParamId::limit,
    rm::ParamId::ceiling,   rm::ParamId::glide,      rm::ParamId::mixLock,    rm::ParamId::inertia,
    rm::ParamId::quality,
};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<rm::PluginProcessor> processor = std::make_unique<rm::PluginProcessor>();
    std::unique_ptr<rm::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<rm::PluginModel>(*processor);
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
    "Sendust's Mutate at full amount stays within the level limit and never falls silent, moves only what its "
    "table marks and undoes in one step",
    "[plugin][mutate]", pressesHold)

TEST_CASE("Sendust's Mutate never varies a macro or a control it must leave alone", "[plugin][mutate]") {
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

TEST_CASE("Sendust's Mutate measures the active dub loop even when Send Throw is gated", "[plugin][mutate]") {
    Session s;
    auto& model = *s.model;
    model.set(rm::ParamId::sendThrow, 1.0f);
    model.set(rm::ParamId::dubThrow, 0.0f);
    model.set(rm::ParamId::mix, 1.0f);

    // An independent engine with the send gate open must respond to dub-loop settings, matching signalLevel.
    rm::Params loud = s.processor->currentParams();
    loud[rm::ParamId::head1Level] = 1.0f;
    loud[rm::ParamId::feedback] = 0.80f;
    loud[rm::ParamId::dubCutoff] = 14000.0f;
    rm::Params quiet = loud;
    quiet[rm::ParamId::head1Level] = 0.05f;
    quiet[rm::ParamId::head2Level] = 0.0f;
    quiet[rm::ParamId::head3Level] = 0.0f;
    quiet[rm::ParamId::head4Level] = 0.0f;
    quiet[rm::ParamId::feedback] = 0.0f;
    const auto loudLevel = model.signalLevel(loud);
    const auto quietLevel = model.signalLevel(quiet);
    CHECK(loudLevel.rmsDb > -40.0f);
    CHECK(loudLevel.rmsDb - quietLevel.rmsDb > 6.0f);

    const auto take = hba::host::probeMutate(model, kPresses, 1.0f, [&] {
        constexpr double kRate = 48000.0;
        constexpr double kBpm = 172.0;
        constexpr int kBlock = 256, kWarmup = 282, kMeasure = 562, kTotal = kWarmup + kMeasure;
        static const auto kMain = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kTotal, kRate, kBpm);
        rm::Params p = s.processor->currentParams();
        p[rm::ParamId::quality] = 0.0f;
        p[rm::ParamId::dubThrow] = 1.0f;
        rm::Engine engine;
        engine.prepare(kRate, kBlock, 1);
        engine.setRoutes(s.processor->routes());
        engine.setModCurves(s.processor->curves.all());
        std::vector<float> left(static_cast<std::size_t>(kBlock * kTotal)), right(left.size());
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = kMain[i * 2];
            right[i] = kMain[i * 2 + 1];
        }
        double ppq = 0.0;
        for (int b = 0; b < kTotal; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine.process(p, rm::Transport{kBpm, ppq, true}, left.data() + at, right.data() + at, kBlock);
            ppq += kBpm / 60.0 * kBlock / kRate;
        }
        const auto start = static_cast<std::size_t>(kWarmup * kBlock);
        const auto len = static_cast<std::size_t>(kMeasure * kBlock);
        return hba::core::measureLevel(std::span<const float>(left).subspan(start, len),
                                       std::span<const float>(right).subspan(start, len), kRate);
    });
    CHECK(take.made >= kPresses / 2);
    CHECK(take.overLimit == 0);
    CHECK(take.silent == 0);
    CHECK(take.unmarkedMoved == 0);
    CHECK(take.notOneStep == 0);
}

TEST_CASE("Sendust's Mutate is one undo step in the slot it was pressed in, and its amount comes back with the session",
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
    auto restored = std::make_unique<rm::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(rm::PluginModel(*restored).mutateAmount() == 0.75f);
    auto fresh = std::make_unique<rm::PluginProcessor>();
    fresh->prepareToPlay(48000.0, 256);
    CHECK(rm::PluginModel(*fresh).mutateAmount() == hba::core::kMutateDefaultAmount);
}
