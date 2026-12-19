// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mutate in Resolvent: level-jump guard, marked parameter set, single-step Undo, A/B and session recall.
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

// Never varied: harmonic target/root/scale/octave/MIDI follow/hold/custom notes, echo ducking,
// low-end guardrails, mix, gain staging, limiter/ceiling and audition loop.
constexpr std::array kLeftAlone{
    cn::ParamId::target,     cn::ParamId::root,  cn::ParamId::notes,   cn::ParamId::octave,   cn::ParamId::follow,
    cn::ParamId::hold,       cn::ParamId::duck,  cn::ParamId::guard,   cn::ParamId::guardHz,  cn::ParamId::mix,
    cn::ParamId::outputGain, cn::ParamId::limit, cn::ParamId::ceiling, cn::ParamId::audition, cn::ParamId::customNotes,
};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<cn::PluginProcessor> processor = std::make_unique<cn::PluginProcessor>();
    std::unique_ptr<cn::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<cn::PluginModel>(*processor);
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
    "Resolvent's Mutate at full amount stays within the level limit and never falls silent, moves only what its "
    "table marks and undoes in one step",
    "[plugin][mutate]", pressesHold)

TEST_CASE("Resolvent's Mutate never varies a macro or a control it must leave alone", "[plugin][mutate]") {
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

TEST_CASE("Resolvent's Mutate measures 1-Bar echo repeats and feedback buildup", "[plugin][mutate]") {
    Session s;
    auto& model = *s.model;
    model.set(cn::ParamId::echoTime,
              static_cast<float>(cn::choices::echoTime.size() - 1)); // 1 Bar (1.395 s at 172 BPM)
    model.set(cn::ParamId::guard, 0.0f);
    model.set(cn::ParamId::limit, 0.0f);
    model.set(cn::ParamId::duck, 0.0f);
    model.set(cn::ParamId::echo, 0.0f);
    model.set(cn::ParamId::feedback, 0.0f);

    // Turning on a 1-Bar high-feedback echo must noticeably raise the measured level.
    const cn::Params dry = s.processor->currentParams();
    cn::Params wet = dry;
    wet[cn::ParamId::echo] = 1.0f;
    wet[cn::ParamId::feedback] = 0.85f;
    wet[cn::ParamId::echoTilt] = 6.0f;
    const auto dryLevel = model.signalLevel(dry);
    const auto wetLevel = model.signalLevel(wet);
    CHECK(wetLevel.rmsDb - dryLevel.rmsDb > 0.4f);

    // Independent 4.5 s render confirms Mutate enforces the level limit on 1-Bar echo patches even with limiter off.
    model.set(cn::ParamId::echo, 0.85f);
    model.set(cn::ParamId::feedback, 0.75f);
    const auto take = hba::host::probeMutate(model, kPresses, 1.0f, [&] {
        constexpr double kRate = 48000.0;
        constexpr double kBpm = 172.0;
        constexpr int kBlock = 256, kWarmup = 282, kMeasure = 562, kTotal = kWarmup + kMeasure;
        static const auto kAudio = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kTotal, kRate, kBpm);
        static const auto kSide = hba::core::testSignal(hba::core::TestSource::bass, kBlock * kTotal, kRate, kBpm);
        cn::Params p = s.processor->currentParams();
        p[cn::ParamId::audition] = 0.0f;
        cn::Engine engine;
        engine.prepare(kRate, kBlock);
        engine.setRoutes(s.processor->routes());
        engine.setModCurves(s.processor->curves.all());
        std::vector<float> left(static_cast<std::size_t>(kBlock * kTotal)), right(left.size());
        std::vector<float> scL(left.size()), scR(left.size());
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = kAudio[i * 2];
            right[i] = kAudio[i * 2 + 1];
            scL[i] = kSide[i * 2];
            scR[i] = kSide[i * 2 + 1];
        }
        double ppq = 0.0;
        for (int b = 0; b < kTotal; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine.process(p, cn::Transport{kBpm, ppq, true}, left.data() + at, right.data() + at, kBlock,
                           scL.data() + at, scR.data() + at);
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

TEST_CASE(
    "Resolvent's Mutate is one undo step in the slot it was pressed in, and its amount comes back with the session",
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
    auto restored = std::make_unique<cn::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(cn::PluginModel(*restored).mutateAmount() == 0.75f);
    auto fresh = std::make_unique<cn::PluginProcessor>();
    fresh->prepareToPlay(48000.0, 256);
    CHECK(cn::PluginModel(*fresh).mutateAmount() == hba::core::kMutateDefaultAmount);
}
