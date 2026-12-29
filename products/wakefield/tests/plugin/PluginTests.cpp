// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/host/bypass_meter_probe.h>
#include <hba/host/effect_bus_probe.h>
#include <hba/host/playback_modes.h>
#include <hba/host/render_quality_probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <thread>
#include <vector>

#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

TEST_CASE("Preparing the Wakefield worker preserves the Windows host priority class", "[plugin][worker]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto host = GetCurrentProcess();
    const auto priority = GetPriorityClass(host);
    REQUIRE(priority != 0);
    {
        auto p = std::make_unique<wk::PluginProcessor>();
        p->prepareToPlay(48000.0, 512);
        CHECK(GetPriorityClass(host) == priority);
        p->prepareToPlay(44100.0, 64);
        CHECK(GetPriorityClass(host) == priority);
    }
    CHECK(GetPriorityClass(host) == priority);
}
#endif

TEST_CASE("Wakefield plugin loads presets, round-trips session state and processes audio safely", "[plugin]") {
    auto proc = std::make_unique<wk::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    CHECK(proc->getNumPrograms() >= 24);

    if (auto* param = proc->state.getParameter("crash"))
        param->setValueNotifyingHost(param->convertTo0to1(0.84f));
    if (auto* param = proc->state.getParameter("floquetDepth"))
        param->setValueNotifyingHost(param->convertTo0to1(0.65f));

    juce::MemoryBlock blob;
    proc->getStateInformation(blob);
    REQUIRE(blob.getSize() > 0);

    auto restored = std::make_unique<wk::PluginProcessor>();
    restored->prepareToPlay(48000.0, 256);
    restored->setStateInformation(blob.getData(), static_cast<int>(blob.getSize()));
    const auto p = restored->currentParams();
    CHECK(p[wk::ParamId::crash] == Catch::Approx(0.84f).margin(0.01f));
    CHECK(p[wk::ParamId::floquetDepth] == Catch::Approx(0.65f).margin(0.01f));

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

TEST_CASE("Wakefield meters host bypass and releases its playback display", "[plugin][bypass][meter]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<wk::PluginProcessor>();
    const auto take = hba::host::meterBypassed<wk::ui::Visuals>(*p);
    CHECK(take.played.sounding);
    CHECK(take.faults().empty());
    CHECK_FALSE(take.bypassedFrame.engine.active);
}

TEST_CASE("Wakefield widens mono input with each sidechain layout", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    using Set = juce::AudioChannelSet;
    for (const auto& side : {Set::disabled(), Set::mono(), Set::stereo()}) {
        auto p = std::make_unique<wk::PluginProcessor>();
        auto result = hba::host::playMonoToStereo(*p, side);
        CHECK(result.auListsIt);
        REQUIRE(result.accepted);
        CHECK(result.outputChannels == 2);
        CHECK(result.finite);
        CHECK(result.rmsLeft > 0.001);
        CHECK(result.rmsRight > 0.001);
    }
}

TEST_CASE("Tail length reflects freeze, decay, modulation, and ongoing kinetic excitation", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    auto p = std::make_unique<wk::PluginProcessor>();
    p->prepareToPlay(48000, 64);
    hba::host::setParameter(*p, "orbitMode", 0.f);
    hba::host::setParameter(*p, "bow", 0.f);
    hba::host::setParameter(*p, "machWake", 0.f);
    hba::host::setParameter(*p, "decay", 0.1f);
    const double shortTail = p->getTailLengthSeconds();
    REQUIRE(std::isfinite(shortTail));
    hba::host::setParameter(*p, "decay", 1.0f);
    const double longTail = p->getTailLengthSeconds();
    CHECK(std::isfinite(longTail));
    CHECK(longTail > shortTail * 5.0);
    CHECK(longTail > 15.0);

    hba::host::setParameter(*p, "decay", 0.1f);
    wk::ModRoutes routes{};
    routes[0] = wk::makeRoute(wk::ModSource::mod1, wk::ParamId::decay, 1.0f);
    p->setRoutes(routes);
    CHECK(p->getTailLengthSeconds() > shortTail * 2.0);
    p->setRoutes({});

    hba::host::setParameter(*p, "bow", 0.5f);
    hba::host::setParameter(*p, "orbitMode", 1.f);
    CHECK(std::isinf(p->getTailLengthSeconds()));
    hba::host::setParameter(*p, "orbitMode", 0.f);
    CHECK(std::isfinite(p->getTailLengthSeconds()));

    routes[0] = wk::makeRoute(wk::ModSource::mod1, wk::ParamId::excX, 0.5f);
    p->setRoutes(routes);
    CHECK(std::isinf(p->getTailLengthSeconds()));
    p->setRoutes({});
    CHECK(std::isfinite(p->getTailLengthSeconds()));

    hba::host::setParameter(*p, "freeze", 1.f);
    CHECK(std::isinf(p->getTailLengthSeconds()));
    hba::host::setParameter(*p, "freeze", 0.f);
    CHECK(std::isfinite(p->getTailLengthSeconds()));
}

TEST_CASE("Render quality selects the grid resolution and restores the live step", "[plugin][render-quality]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto make = [] { return std::make_unique<wk::PluginProcessor>(); };
    hba::host::BounceSetup setup;
    setup.frames = 2048;
    setup.expectQualityDifference = false;
    setup.patch = [](juce::AudioProcessor& p) { hba::host::setParameter(p, "mix", 0.f); };
    const auto found = hba::host::compareRenderQuality(make, setup, 2, setup.inputHz, 512);
    CHECK(found.finite);
    CHECK(found.liveUntouched);
    CHECK(found.asLiveBouncesLive);
    CHECK(found.bounceIsThatStep);
    CHECK(found.switchesBack);
    const auto session = hba::host::checkRenderQualitySession(make, 3);
    CHECK(session.restored == 3);
    CHECK(session.oldSession == hba::core::kRenderAsLive);

    auto p = make();
    hba::host::setParameter(*p, "quality", 0.f);
    p->renderQuality.set(3);
    for (bool offline : {false, true, false}) {
        p->setNonRealtime(offline);
        p->prepareToPlay(48000, 64);
        CHECK(p->preparedGridN() == wk::kGridSizes[offline ? 3 : 0]);
    }
    p->setNonRealtime(true);
    p->prepareToPlay(48000, 256);
    CHECK(p->preparedGridN() == wk::kGridSizes[3]);
    juce::AudioBuffer<float> buf(2, 256);
    juce::MidiBuffer midi;
    buf.clear();
    buf.setSample(0, 0, 0.5f);
    buf.setSample(1, 0, 0.5f);
    p->processBlock(buf, midi);
    CHECK(std::isfinite(buf.getMagnitude(0, 0, 256)));
}

TEST_CASE("Offline GPU render matches across arbitrary host block sizes", "[plugin]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr int frames = 3072;
    auto take = [](int blockSize) {
        auto p = std::make_unique<wk::PluginProcessor>();
        hba::host::setParameter(*p, "quality", 0.f); // 64^2 for fast cross-platform test
        hba::host::setParameter(*p, "mix", 1.f);
        hba::host::setParameter(*p, "crash", 0.72f);
        p->setNonRealtime(true);
        p->prepareToPlay(48000.0, blockSize);
        juce::AudioBuffer<float> storage(2, blockSize);
        juce::MidiBuffer midi;
        std::vector<float> out;
        out.reserve(static_cast<std::size_t>(frames * 2));
        for (int at = 0; at < frames; at += blockSize) {
            const int n = std::min(blockSize, frames - at);
            juce::AudioBuffer<float> b(storage.getArrayOfWritePointers(), 2, n);
            b.clear();
            for (int i = 0; i < n; ++i) {
                const int idx = at + i;
                const float s = idx < 48 ? 0.6f * std::sin(3.14159265f * static_cast<float>(idx) / 48.0f) : 0.0f;
                b.setSample(0, i, s);
                b.setSample(1, i, s);
            }
            p->processBlock(b, midi);
            for (int i = 0; i < n; ++i) {
                out.push_back(b.getSample(0, i));
                out.push_back(b.getSample(1, i));
            }
        }
        return out;
    };

    const auto ref = take(256);
    REQUIRE(*std::max_element(ref.begin(), ref.end()) > 0.02f);
    for (int sz : {64, 193, 512}) {
        const auto got = take(sz);
        REQUIRE(got.size() == ref.size());
        float maxDiff = 0.0f;
        for (std::size_t i = 0; i < ref.size(); ++i)
            maxDiff = std::max(maxDiff, std::fabs(got[i] - ref[i]));
        CAPTURE(sz, maxDiff);
        CHECK(maxDiff < 1.0e-5f);
    }
}

TEST_CASE("Live async worker delivers GPU batches at real-time cadence and matches side-by-side tight loops",
          "[plugin][gpu]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    {
        auto p = std::make_unique<wk::PluginProcessor>();
        hba::host::setParameter(*p, "quality", 0.f);
        hba::host::setParameter(*p, "mix", 1.f);
        p->setNonRealtime(false);
        p->prepareToPlay(48000.0, 512);
        juce::AudioBuffer<float> buf(2, 512);
        juce::MidiBuffer midi;
        const bool waitWorker = p->activeBackend() == wk::ComputeBackend::cpu ||
                                juce::SystemStats::getEnvironmentVariable("CI", "").isNotEmpty();
        float peak = 0.0f;
        for (int b = 0; b < 6; ++b) {
            buf.clear();
            if (b == 0) {
                for (int i = 0; i < 48; ++i) {
                    const float s = 0.6f * std::sin(3.14159265f * static_cast<float>(i) / 48.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
            }
            p->processBlock(buf, midi);
            peak = std::max(peak, buf.getMagnitude(0, 0, 512));
            if (waitWorker) {
                const auto want = static_cast<std::uint64_t>((b + 1) * 2);
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                while (p->publishedWorkerBatches() < want && std::chrono::steady_clock::now() < deadline)
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(11));
            }
        }
        wk::ui::Visuals vis{};
        p->analysis.update(vis, 0.016f);
        CHECK(peak > 0.01f);
        CHECK(vis.engine.gpuBlockUs > 0.0f);
        CHECK(vis.engine.backend == p->activeBackend());
    }
    {
        auto a = std::make_unique<wk::PluginProcessor>();
        auto b = std::make_unique<wk::PluginProcessor>();
        for (auto* p : {a.get(), b.get()}) {
            hba::host::setParameter(*p, "mix", 1.f);
            hba::host::setParameter(*p, "strikeGain", 0.75f);
            p->setNonRealtime(false);
            p->prepareToPlay(48000.0, 512);
        }
        juce::AudioBuffer<float> bufA(2, 512), bufB(2, 512);
        juce::MidiBuffer midiA, midiB;
        float maxDiff = 0.0f;
        for (int blk = 0; blk < 12; ++blk) {
            bufA.clear();
            bufB.clear();
            if (blk == 0) {
                midiA.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<std::uint8_t>(100)), 0);
                midiB.addEvent(juce::MidiMessage::noteOn(1, 36, static_cast<std::uint8_t>(100)), 0);
            }
            a->processBlock(bufA, midiA);
            b->processBlock(bufB, midiB);
            midiA.clear();
            midiB.clear();
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i)
                    maxDiff = std::max(maxDiff, std::fabs(bufA.getSample(ch, i) - bufB.getSample(ch, i)));
        }
        CHECK(maxDiff < 1.0e-5f);
    }
}

TEST_CASE("Switching from live async playback to offline preserves in-flight wet batches", "[plugin][gpu]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    constexpr int kBlocks = 14;
    constexpr int kBlock = 256;

    auto run = [](bool startLive) {
        auto p = std::make_unique<wk::PluginProcessor>();
        hba::host::setParameter(*p, "quality", 0.f);
        hba::host::setParameter(*p, "mix", 1.f);
        hba::host::setParameter(*p, "crash", 0.55f);
        hba::host::setParameter(*p, "orbitMode", 0.f);
        p->setNonRealtime(!startLive);
        p->prepareToPlay(48000.0, kBlock);
        const bool waitWorker = p->activeBackend() == wk::ComputeBackend::cpu ||
                                juce::SystemStats::getEnvironmentVariable("CI", "").isNotEmpty();
        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        std::vector<float> out;
        out.reserve(static_cast<std::size_t>(kBlocks * kBlock * 2));
        for (int b = 0; b < kBlocks; ++b) {
            if (startLive && b == 4)
                p->setNonRealtime(true);
            buf.clear();
            if (b == 0) {
                for (int i = 0; i < 48; ++i) {
                    const float s = 0.6f * std::sin(3.14159265f * static_cast<float>(i) / 48.0f);
                    buf.setSample(0, i, s);
                    buf.setSample(1, i, s);
                }
            }
            p->processBlock(buf, midi);
            for (int i = 0; i < kBlock; ++i) {
                out.push_back(buf.getSample(0, i));
                out.push_back(buf.getSample(1, i));
            }
            if (startLive && b < 3) {
                if (waitWorker) {
                    const auto want = static_cast<std::uint64_t>(b + 1);
                    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                    while (p->publishedWorkerBatches() < want && std::chrono::steady_clock::now() < deadline)
                        std::this_thread::sleep_for(std::chrono::milliseconds(2));
                } else {
                    std::this_thread::sleep_for(std::chrono::milliseconds(15));
                }
            } else if (startLive && b == 3) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        return out;
    };

    const auto ref = run(false);
    const auto switched = run(true);
    REQUIRE(switched.size() == ref.size());
    float peakRef = 0.0f;
    float maxDiff = 0.0f;
    for (std::size_t i = 0; i < ref.size(); ++i) {
        REQUIRE(std::isfinite(switched[i]));
        peakRef = std::max(peakRef, std::fabs(ref[i]));
        maxDiff = std::max(maxDiff, std::fabs(switched[i] - ref[i]));
    }
    REQUIRE(peakRef > 0.02f);
    CHECK(maxDiff < 1.0e-5f);
}
