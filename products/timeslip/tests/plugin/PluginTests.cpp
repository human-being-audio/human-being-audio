// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/held_keys_probe.h>
#include <hba/host/render_quality_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>

TEST_CASE("Timeslip plugin loads presets, round-trips session state and 12-slot bank safely", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<tl::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    CHECK(proc->getNumPrograms() >= 1);

    if (auto* param = proc->state.getParameter("timeDepth"))
        param->setValueNotifyingHost(param->convertTo0to1(0.64f));
    if (auto* param = proc->state.getParameter("stereoSlip"))
        param->setValueNotifyingHost(param->convertTo0to1(-0.42f));

    auto custom = tl::makeSlot("Custom", tl::TimeMove::turntableChirp, tl::GateMove::transformCut, 7.0f, 2);
    proc->slots.set(3, custom);

    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    auto restored = std::make_unique<tl::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    const auto p = restored->currentParams();
    CHECK(p[tl::ParamId::timeDepth] == Catch::Approx(0.64f).margin(0.01f));
    CHECK(p[tl::ParamId::stereoSlip] == Catch::Approx(-0.42f).margin(0.01f));
    CHECK(restored->slots.get(3).name.view() == "Custom");
    CHECK(restored->slots.get(3).pitchOffsetSt == Catch::Approx(7.0f).margin(0.01f));

    juce::AudioBuffer<float> buf(2, 256);
    buf.clear();
    juce::MidiBuffer midi;
    for (int i = 0; i < 256; ++i) {
        const float s = 0.25f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
        buf.setSample(0, i, s);
        buf.setSample(1, i, s);
    }
    restored->processBlock(buf, midi);
    for (int i = 0; i < 256; ++i) {
        CHECK(std::isfinite(buf.getSample(0, i)));
        CHECK(std::isfinite(buf.getSample(1, i)));
    }
}

TEST_CASE("Timeslip meters host bypass and releases its playback display", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<tl::PluginProcessor>();
    const auto take = hba::host::meterBypassed<tl::ui::Visuals>(*p);
    CHECK(take.played.sounding);
    CHECK(take.faults().empty());
}

TEST_CASE("Timeslip widens mono input with each sidechain layout", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    using Set = juce::AudioChannelSet;
    for (const auto& side : {Set::disabled(), Set::mono(), Set::stereo()}) {
        auto p = std::make_unique<tl::PluginProcessor>();
        auto result = hba::host::playMonoToStereo(*p, side);
        CHECK(result.auListsIt);
        REQUIRE(result.accepted);
        CHECK(result.outputChannels == 2);
        CHECK(result.finite);
        CHECK(result.rmsLeft > 0.001);
        CHECK(result.rmsRight > 0.001);
    }
}

TEST_CASE("Self-oscillating Ladder 24 switches reported tail between finite and infinite", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<tl::PluginProcessor>();
    p->prepareToPlay(48000.0, 64);
    CHECK(std::isfinite(p->getTailLengthSeconds()));
    hba::host::setParameter(*p, "filterOn", 1.0f);
    hba::host::setParameter(*p, "filterModel", static_cast<float>(hba::dsp::FilterModel::ladder24));
    hba::host::setParameter(*p, "filterRes", 1.0f);
    CHECK(std::isinf(p->getTailLengthSeconds()));
    hba::host::setParameter(*p, "filterRes", 0.2f);
    CHECK(std::isfinite(p->getTailLengthSeconds()));
}

TEST_CASE("Stamping a Time move onto a slot is one undo step and survives A/B", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<tl::PluginProcessor>();
    tl::PluginModel model(*p);
    const auto original = model.slotData(0);
    model.stampTimeMove(0, tl::TimeMove::turntableChirp);
    CHECK(model.slotData(0).name.view() == "Chirp");
    CHECK(model.canUndo());
    model.undo();
    CHECK(model.slotData(0) == original);
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Render quality selects oversampling factor on offline bounce and restores live",
          "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto make = [] { return std::make_unique<tl::PluginProcessor>(); };
    hba::host::BounceSetup setup;
    setup.expectQualityDifference = false;
    setup.patch = [](juce::AudioProcessor& p) {
        hba::host::setParameter(p, "timeDepth", 0.0f);
        hba::host::setParameter(p, "filterOn", 1.0f);
        hba::host::setParameter(p, "drive", 0.5f);
    };
    const auto found = hba::host::compareRenderQuality(make, setup, 2, setup.inputHz);
    CHECK(found.finite);
    CHECK(found.liveUntouched);
    CHECK(found.asLiveBouncesLive);
    CHECK(found.bounceIsThatStep);
    CHECK(found.switchesBack);
    const auto session = hba::host::checkRenderQualitySession(make, 2);
    CHECK(session.restored == 2);
    CHECK(session.oldSession == hba::core::kRenderAsLive);
    auto p = make();
    hba::host::setParameter(*p, "quality", 0.0f);
    p->renderQuality.set(2);
    for (bool offline : {false, true, false}) {
        p->setNonRealtime(offline);
        p->prepareToPlay(48000.0, 64);
        CHECK(p->preparedQualityFactor() == tl::kQualityFactors[offline ? 2 : 0]);
    }
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<tl::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] {
              tl::ui::Visuals visuals;
              proc->analysis.update(visuals, 0.016f);
              return visuals.engine.modPhase[0];
          }) == "");
}

TEST_CASE("Splice records its host controls and clears them on restoring a pre-Splice session", "[plugin][splice]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<tl::PluginProcessor>();
    hba::host::setParameter(*p, "timeDepth", 0.64f);
    auto old = p->state.copyState();
    for (const auto& row : tl::kParams) {
        if (row.section != tl::Section::splice)
            continue;
        const auto id = tl::toJuce(row.key);
        auto* parameter = p->state.getParameter(id);
        REQUIRE(parameter != nullptr);
        CHECK(parameter->isAutomatable());
        CHECK(parameter->getVersionHint() == (row.id == tl::ParamId::padScan ? 3 : 2));
        old.removeChild(old.getChildWithProperty("id", id), nullptr);
        parameter->setValueNotifyingHost(1.0f);
    }

    juce::MemoryBlock saved;
    p->getStateInformation(saved);
    juce::MemoryBlock previous;
    juce::AudioProcessor::copyXmlToBinary(*old.createXml(), previous);
    p->setStateInformation(previous.getData(), static_cast<int>(previous.getSize()));
    const auto cleared = p->currentParams();
    CHECK(cleared[tl::ParamId::timeDepth] == Catch::Approx(0.64f).margin(1e-6));
    p->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    const auto restored = p->currentParams();
    for (const auto& row : tl::kParams) {
        if (row.section == tl::Section::splice) {
            CAPTURE(row.key);
            CHECK(cleared[row.id] == Catch::Approx(row.def).margin(1e-6));
            CHECK(restored[row.id] == Catch::Approx(row.max).margin(1e-6));
        }
    }
}

TEST_CASE("Paired shapes fill a bank as one edit, preserve pad settings and recall with automation",
          "[plugin][splice]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<tl::PluginProcessor>();
    auto custom = tl::makeSlot("Custom", tl::TimeMove::clean, tl::GateMove::open, 7, 3);
    p->slots.set(4, custom);
    tl::PluginModel model(*p);
    const auto before = p->slots.all();
    model.applyShapes(4, 24, false, true, true);
    const auto bank = p->slots.all();
    for (int i = 0; i < tl::kSlotCount; ++i) {
        const auto& slot = bank[static_cast<std::size_t>(i)];
        CHECK(slot.timeCurve == tl::bankShape(false, 24 + i));
        CHECK(slot.gateCurve == tl::bankShape(true, 24 + i));
    }
    CHECK(bank[4].cycleOverride == 3);
    CHECK(bank[4].pitchOffsetSt == 7.0f);
    model.undo();
    CHECK(p->slots.all() == before);
    CHECK_FALSE(model.canUndo());
    model.redo();
    CHECK(p->slots.all() == bank);
    model.applyShapes(4, 43, true, false, false);
    const auto gate = model.slotData(4);
    CHECK(gate.gateCurve == tl::bankShape(true, 43));
    CHECK(gate.timeCurve == bank[4].timeCurve);
    model.undo();
    CHECK(p->slots.all() == bank);
    using P = tl::ParamId;
    model.beginPair(P::spliceCenter, P::spliceAmount);
    model.set(P::spliceCenter, 0.36f);
    model.set(P::spliceAmount, 0.83f);
    model.end(P::spliceAmount);
    model.end(P::spliceCenter);
    model.undo();
    CHECK(model.get(P::spliceAmount) == 0);
    CHECK(model.get(P::spliceCenter) == Catch::Approx(0.875f));
    model.redo();
    juce::MemoryBlock state;
    p->getStateInformation(state);
    auto next = std::make_unique<tl::PluginProcessor>();
    next->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    CHECK(next->currentParams()[P::spliceCenter] == Catch::Approx(0.36f));
    CHECK(next->currentParams()[P::spliceAmount] == Catch::Approx(0.83f));
    CHECK(next->slots.all() == bank);
}

TEST_CASE("A pad sweep through bypass cannot lose the last lift or a short latch tap", "[plugin][splice]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<tl::PluginProcessor>();
    p->prepareToPlay(48000.0, 256);
    hba::host::setParameter(*p, "playMode", 1);
    hba::host::setParameter(*p, "launchQuant", 0);
    hba::host::setParameter(*p, "releaseQuant", 0);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer(2, 256);
    tl::ui::Visuals visuals;
    const auto play = [&] {
        buffer.clear();
        buffer.setSample(0, 0, 0.2f);
        p->processBlock(buffer, midi);
        p->analysis.update(visuals, 0.016f);
        return visuals.engine.slotEngaged;
    };
    p->postStagePad(1, true);
    REQUIRE(play());
    for (int i = 0; i < 35; ++i) {
        p->postStagePad(i % tl::kSlotCount, true);
        p->processBlockBypassed(buffer, midi);
    }
    p->postStagePad(34 % tl::kSlotCount, false);
    CHECK_FALSE(play());
    hba::host::setParameter(*p, "playMode", 2);
    p->postStagePad(6, true);
    p->postStagePad(6, false);
    CHECK(play());
    CHECK(visuals.engine.activeSlot == 6);
}

TEST_CASE("A saved Splice keeps its donor and clears only Pad Scan when that lane is missing", "[plugin][scan]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<tl::PluginProcessor>();
    auto* scan = p->state.getParameter("padScan");
    REQUIRE(scan != nullptr);
    CHECK(scan->isAutomatable());
    CHECK(scan->getVersionHint() == 3);
    hba::host::setParameter(*p, "spliceSlot", 11);
    hba::host::setParameter(*p, "spliceAmount", 0.64f);
    hba::host::setParameter(*p, "padScan", 2.375f);
    juce::MemoryBlock saved;
    p->getStateInformation(saved);
    auto old = p->state.copyState();
    old.removeChild(old.getChildWithProperty("id", "padScan"), nullptr);
    juce::MemoryBlock before;
    juce::AudioProcessor::copyXmlToBinary(*old.createXml(), before);
    p->setStateInformation(before.getData(), static_cast<int>(before.getSize()));
    CHECK(scan->getValue() == 0.0f);
    const auto params = p->currentParams();
    CHECK(params[tl::ParamId::spliceSlot] == 11.0f);
    CHECK(params[tl::ParamId::spliceAmount] == Catch::Approx(0.64f).margin(1e-6));
    p->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    CHECK(scan->convertFrom0to1(scan->getValue()) == Catch::Approx(2.375f).margin(0.0001));
}

TEST_CASE("Air, Body Shift and Tape Hit restore automation or their defaults in older songs without touching Pad Scan",
          "[plugin][air]") {
    using P = tl::ParamId;
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<tl::PluginProcessor>();
    hba::host::setParameter(*p, "padScan", 5.625f);
    auto old = p->state.copyState();
    for (const auto id : {"airReturn", "airEdge", "bodyShift"}) {
        auto* parameter = p->state.getParameter(id);
        REQUIRE(parameter != nullptr);
        CHECK(parameter->isAutomatable());
        CHECK(parameter->getVersionHint() == 4);
        old.removeChild(old.getChildWithProperty("id", id), nullptr);
    }
    for (const auto id : {"hitTail", "hitLead"}) {
        auto* parameter = p->state.getParameter(id);
        REQUIRE(parameter != nullptr);
        CHECK(parameter->isAutomatable());
        CHECK(parameter->getVersionHint() == 5);
        old.removeChild(old.getChildWithProperty("id", id), nullptr);
    }
    hba::host::setParameter(*p, "hitLead", 73.5f);
    hba::host::setParameter(*p, "hitTail", 317.5f);
    hba::host::setParameter(*p, "bodyShift", -4.5f);
    hba::host::setParameter(*p, "airReturn", 0.63f);
    hba::host::setParameter(*p, "airEdge", 6800.0f);
    juce::MemoryBlock upgraded, before;
    p->getStateInformation(upgraded);
    juce::AudioProcessor::copyXmlToBinary(*old.createXml(), before);
    p->setStateInformation(before.getData(), static_cast<int>(before.getSize()));
    const auto legacy = p->currentParams();
    CHECK(legacy[P::hitLead] == 0.0f);
    CHECK(legacy[P::hitTail] == Catch::Approx(180.0f).margin(0.01f));
    CHECK(legacy[P::bodyShift] == 0.0f);
    CHECK(legacy[P::airReturn] == 0.0f);
    CHECK(legacy[P::airEdge] == Catch::Approx(8000.0f).margin(0.01f));
    CHECK(legacy[P::padScan] == Catch::Approx(5.625f).margin(0.0001f));
    p->setStateInformation(upgraded.getData(), static_cast<int>(upgraded.getSize()));
    CHECK(p->currentParams()[P::airReturn] == Catch::Approx(0.63f).margin(0.0001f));
    CHECK(p->currentParams()[P::bodyShift] == Catch::Approx(-4.5f).margin(0.0001f));
    CHECK(p->currentParams()[P::airEdge] == Catch::Approx(6800.0f).margin(0.01f));
    CHECK(p->currentParams()[P::hitLead] == Catch::Approx(73.5f).margin(0.01f));
    CHECK(p->currentParams()[P::hitTail] == Catch::Approx(317.5f).margin(0.01f));
}

TEST_CASE("Printing a tape gesture detaches just the target Motion, survives recall and undoes in one step",
          "[plugin][traces]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<tl::PluginProcessor>();
    using P = tl::ParamId;
    hba::host::setParameter(*p, "mod2Follow", 1);
    hba::host::setParameter(*p, "mod2Phase", 90);
    hba::host::setParameter(*p, "mod2Mode", 2);
    hba::host::setParameter(*p, "mod2Speed", 2);
    hba::host::setParameter(*p, "traceHead", 5);
    hba::host::setParameter(*p, "traceDelay", 1.5f);
    tl::PluginModel model(*p);
    const auto leader = model.modCurve(0), original = model.modCurve(1);
    tl::TraceRoll r;
    CHECK_FALSE(model.printTrace(r, 4, 1, 1));
    for (int j = 0; j < 96; ++j) {
        tl::TraceFrame t{};
        t[4] = j == 54 ? 1.0f : -0.3f;
        r.push(t, j);
    }
    CHECK_FALSE(model.printTrace(r, 4, 2, 1));
    REQUIRE(model.printTrace(r, 4, 1, 1));
    REQUIRE(model.curvePlayed(1));
    const auto printed = model.modCurve(1);
    CHECK(printed != original);
    CHECK(model.modCurve(0) == leader);
    CHECK(model.get(P::mod2Phase) == 0);
    CHECK(model.get(P::mod2Follow) == 0);
    CHECK(model.get(P::mod2Mode) == 0);
    CHECK(model.get(P::mod2Speed) == 1);
    CHECK(model.get(P::mod2On) == 1);
    CHECK(tl::kModRateQuarters[static_cast<std::size_t>(model.get(P::mod2Rate))] == Catch::Approx(1.0));
    juce::MemoryBlock state;
    p->getStateInformation(state);
    model.undo();
    CHECK(model.modCurve(1) == original);
    CHECK(model.get(P::mod2Follow) == 1);
    CHECK(model.get(P::mod2Phase) == Catch::Approx(90));
    CHECK(model.get(P::mod2Mode) == 2);
    CHECK(model.get(P::mod2Speed) == 2);
    CHECK_FALSE(model.canUndo());
    auto other = std::make_unique<tl::PluginProcessor>();
    other->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    tl::PluginModel restored(*other);
    CHECK(restored.modCurve(1) == printed);
    CHECK(restored.get(P::traceHead) == 5);
    CHECK(restored.get(P::traceDelay) == Catch::Approx(1.5));
}
