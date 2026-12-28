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
