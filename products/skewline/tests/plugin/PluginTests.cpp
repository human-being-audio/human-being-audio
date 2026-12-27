// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include <hba/host/held_keys_probe.h>
#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/render_quality_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <hba/host/playback_modes.h>
#include <cmath>
#include <memory>

TEST_CASE("Skewline plugin loads presets, round-trips session state and processes audio safely", "[plugin]") {
    auto proc = std::make_unique<sk::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    CHECK(proc->getNumPrograms() >= 24);

    if (auto* param = proc->state.getParameter("phaseScale"))
        param->setValueNotifyingHost(param->convertTo0to1(0.0f));
    if (auto* param = proc->state.getParameter("shear"))
        param->setValueNotifyingHost(param->convertTo0to1(0.62f));

    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    auto restored = std::make_unique<sk::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    const auto p = restored->currentParams();
    CHECK(p[sk::ParamId::phaseScale] == Catch::Approx(0.0f).margin(0.01f));
    CHECK(p[sk::ParamId::shear] == Catch::Approx(0.62f).margin(0.01f));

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

TEST_CASE("Skewline meters host bypass and releases its playback display", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<sk::PluginProcessor>();
    const auto take = hba::host::meterBypassed<sk::ui::Visuals>(*p);
    CHECK(take.played.sounding);
    CHECK(take.faults().empty());
    CHECK_FALSE(take.bypassedFrame.engine.transformReady);
}

TEST_CASE("Skewline widens mono input with each sidechain layout", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    using Set = juce::AudioChannelSet;
    for (const auto& side : {Set::disabled(), Set::mono(), Set::stereo()}) {
        auto p = std::make_unique<sk::PluginProcessor>();
        auto result = hba::host::playMonoToStereo(*p, side);
        CHECK(result.auListsIt);
        REQUIRE(result.accepted);
        CHECK(result.outputChannels == 2);
        CHECK(result.finite);
        CHECK(result.rmsLeft > 0.001);
        CHECK(result.rmsRight > 0.001);
    }
}

TEST_CASE("Freeze switches the reported tail between finite and unbounded", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<sk::PluginProcessor>();
    p->prepareToPlay(48000, 64);
    CHECK(std::isfinite(p->getTailLengthSeconds()));
    hba::host::setParameter(*p, "freeze", 1.f);
    CHECK(std::isinf(p->getTailLengthSeconds()));
    hba::host::setParameter(*p, "freeze", 0.f);
    CHECK(std::isfinite(p->getTailLengthSeconds()));
}

TEST_CASE("Flatten Curve restores every knot with one undo", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<sk::PluginProcessor>();
    for (auto id : sk::kWarps)
        hba::host::setParameter(*p, sk::toJuce(sk::spec(id).key), 0.625f);
    sk::PluginModel model(*p);
    model.flattenWarp();
    for (auto id : sk::kWarps)
        CHECK(std::abs(model.get(id)) < 1.e-5f);
    model.undo();
    for (auto id : sk::kWarps)
        CHECK(model.get(id) == Catch::Approx(0.625f).margin(1.e-5));
    CHECK_FALSE(model.canUndo());
}

TEST_CASE("Render quality selects the actual FFT budget and restores the live step", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto make = [] { return std::make_unique<sk::PluginProcessor>(); };
    hba::host::BounceSetup setup;
    // This shared probe drives live mode faster than real time. Compare the compensated monitor
    // here, and test worker deadlines and the rendered capture separately.
    setup.expectQualityDifference = false;
    setup.patch = [](juce::AudioProcessor& p) { hba::host::setParameter(p, "mix", 0.f); };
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
    hba::host::setParameter(*p, "quality", 0.f);
    p->renderQuality.set(2);
    for (bool offline : {false, true, false}) {
        p->setNonRealtime(offline);
        p->prepareToPlay(48000, 64);
        CHECK(p->preparedMaxFftSize() == sk::kMaxFftByQuality[offline ? 2 : 0]);
    }
}

TEST_CASE("Worker and offline playback agree across a complete frozen wet window after recall", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr int window = 24000;
    constexpr int block = 192;
    auto source = std::make_unique<sk::PluginProcessor>();
    hba::host::setParameter(*source, "captureLen", 5.f);
    hba::host::setParameter(*source, "freeze", 1.f);
    hba::host::setParameter(*source, "phaseScale", 0.42f);
    hba::host::setParameter(*source, "mix", 1.f);
    juce::MemoryBlock session;
    source->getStateInformation(session);
    using hba::host::test::Playback;
    const auto take = [&](Playback mode, int size) {
        auto p = std::make_unique<sk::PluginProcessor>();
        p->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
        p->setNonRealtime(mode == Playback::offline);
        p->prepareToPlay(48000, size);
        const int start = window + p->getLatencySamples();
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> storage(2, size);
        std::vector<float> output;
        hba::host::test::playBlocks(*p, mode, start + window, size, 48000., [&](int at, int n) {
            juce::AudioBuffer<float> b(storage.getArrayOfWritePointers(), 2, n);
            b.clear();
            for (int i = 0; i < n && at + i < window; ++i) {
                b.setSample(0, i, 0.25f * std::sin(0.057f * static_cast<float>(at + i)));
                b.setSample(1, i, 0.25f * std::sin(0.132f * static_cast<float>(at + i)));
            }
            p->processBlock(b, midi);
            for (int i = std::max(0, start - at); i < n; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    output.push_back(b.getSample(ch, i));
        });
        return output;
    };
    const auto reference = take(Playback::offline, block);
    REQUIRE(reference.size() == 2 * window);
    REQUIRE(*std::max_element(reference.begin(), reference.end()) > 0.05f);
    for (const int size : {64, 193, 8192}) {
        CAPTURE(size);
        CHECK((take(Playback::accelerated, size) == reference));
    }
    CHECK((take(Playback::device, block) == reference));
}

TEST_CASE("A key is down until every channel holding it lets go, and a stray release changes nothing",
          "[plugin][midi]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<sk::PluginProcessor>();
    CHECK(hba::host::heldKeyFaults(*proc, [&] {
              sk::ui::Visuals visuals;
              proc->analysis.update(visuals, 0.016f);
              return visuals.engine.modPhase[0];
          }) == "");
}
