// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Mutate in Prism Vein: level-jump guard, marked parameter set, single-step Undo, A/B and session recall.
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

// Never varied: colour mix, vocoder carrier source, freeze, chord/key structure, shield sensitivity,
// sub crossover/level/mono, gain staging, limiter/ceiling, setup and modulator speeds.
constexpr std::array kLeftAlone{
    pv::ParamId::color,     pv::ParamId::carrier,     pv::ParamId::freeze,      pv::ParamId::progression,
    pv::ParamId::chord,     pv::ParamId::octave,      pv::ParamId::glideMs,     pv::ParamId::shieldSens,
    pv::ParamId::subLockHz, pv::ParamId::subLevelDb,  pv::ParamId::inputDb,     pv::ParamId::outputDb,
    pv::ParamId::ceilingDb, pv::ParamId::limitOn,     pv::ParamId::hold,        pv::ParamId::tuning,
    pv::ParamId::subMono,   pv::ParamId::chordSource, pv::ParamId::latencyMode, pv::ParamId::quality,
    pv::ParamId::demo,      pv::ParamId::mod1Speed,   pv::ParamId::mod2Speed,   pv::ParamId::mod3Speed,
    pv::ParamId::mod4Speed,
};

struct Session {
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<pv::PluginProcessor> processor = std::make_unique<pv::PluginProcessor>();
    std::unique_ptr<pv::PluginModel> model;
    Session() {
        processor->prepareToPlay(48000.0, 256);
        model = std::make_unique<pv::PluginModel>(*processor);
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
    "Prism Vein's Mutate at full amount stays within the level limit and never falls silent, moves only what its "
    "table marks and undoes in one step",
    "[plugin][mutate]", pressesHold)

TEST_CASE("Prism Vein's Mutate never varies a macro or a control it must leave alone", "[plugin][mutate]") {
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
    "Prism Vein's Mutate is one undo step in the slot it was pressed in, and its amount comes back with the session",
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
    auto restored = std::make_unique<pv::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    CHECK(pv::PluginModel(*restored).mutateAmount() == 0.75f);
    auto fresh = std::make_unique<pv::PluginProcessor>();
    fresh->prepareToPlay(48000.0, 256);
    CHECK(pv::PluginModel(*fresh).mutateAmount() == hba::core::kMutateDefaultAmount);
}

TEST_CASE("Prism Vein's Mutate guards MIDI-only patches with a sounding MIDI chord", "[plugin][mutate]") {
    Session s;
    auto& model = *s.model;
    model.set(pv::ParamId::chordSource, static_cast<float>(pv::ChordSource::midi));
    model.set(pv::ParamId::color, 1.0f);

    // Measure independently on a fresh engine driven by the held MIDI chord (never relying on model.signalLevel).
    auto measureSoundingMidiChord = [&](const pv::Params& params) {
        constexpr double kRate = 48000.0;
        constexpr int kBlock = 256, kBlocks = 64;
        static const auto kAudio = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kBlocks, kRate, 172.0);
        auto engine = std::make_unique<pv::Engine>();
        pv::Params p = params;
        p.set(pv::ParamId::demo, 0.0f);
        engine->setParams(p);
        engine->prepare(kRate, kBlock, 1);
        engine->setRoutes(s.processor->routes());
        engine->setCurves(s.processor->curves.all());
        const auto chords = s.processor->chords.get();
        engine->setChords(chords);
        std::array<int, pv::kMaxVoices> notes{};
        const int count = pv::chordNotes(chords[0].empty() ? pv::defaultChords()[0] : chords[0], 0, notes);
        for (int i = 0; i < count; ++i)
            engine->noteOn(notes[static_cast<std::size_t>(i)], 0.85f);
        std::vector<float> inL(static_cast<std::size_t>(kBlock * kBlocks)), inR(inL.size());
        std::vector<float> outL(inL.size()), outR(inL.size());
        for (std::size_t i = 0; i < inL.size(); ++i) {
            inL[i] = kAudio[i * 2];
            inR[i] = kAudio[i * 2 + 1];
        }
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->setTransport({172.0, ppq, true});
            engine->process(inL.data() + at, inR.data() + at, nullptr, nullptr, outL.data() + at, outR.data() + at,
                            kBlock);
            ppq += 172.0 / 60.0 * kBlock / kRate;
        }
        return hba::core::measureLevel(outL, outR, kRate);
    };

    // Confirm mutateLevel actually engages the resonator in MIDI-only mode rather than measuring the dry path
    // (when midiWaiting is true, changing colour parameters produces zero change because color ramps to 0).
    pv::Params brightRes = s.processor->currentParams();
    brightRes.set(pv::ParamId::decay, 8000.0f);
    brightRes.set(pv::ParamId::tilt, 6.0f);
    brightRes.set(pv::ParamId::drive, 1.0f);
    brightRes.set(pv::ParamId::engine, static_cast<float>(pv::EngineMode::comb));
    pv::Params darkRes = s.processor->currentParams();
    darkRes.set(pv::ParamId::decay, 30.0f);
    darkRes.set(pv::ParamId::tilt, -12.0f);
    darkRes.set(pv::ParamId::drive, 0.0f);
    darkRes.set(pv::ParamId::engine, static_cast<float>(pv::EngineMode::lattice));
    const auto brightLevel = model.signalLevel(brightRes);
    const auto darkLevel = model.signalLevel(darkRes);
    const float delta =
        std::max({std::abs(brightLevel.rmsDb - darkLevel.rmsDb), std::abs(brightLevel.peakDb - darkLevel.peakDb),
                  std::abs(brightLevel.loudestDb - darkLevel.loudestDb)});
    CHECK(delta > 0.5f);

    const auto take = hba::host::probeMutate(model, kPresses, 1.0f,
                                             [&] { return measureSoundingMidiChord(s.processor->currentParams()); });
    CHECK(take.made >= kPresses / 2);
    CHECK(take.overLimit == 0);
    CHECK(take.silent == 0);
    CHECK(take.unmarkedMoved == 0);
    CHECK(take.notOneStep == 0);
    CHECK(take.continuousMoved > 0);
}
