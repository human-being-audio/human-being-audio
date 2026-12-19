// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/core/wav.h>

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <memory>
#include <thread>

TEST_CASE("WAV drag-out plays the chosen root for all four bars and rejects stale auditions", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<so::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    so::PluginModel model(*proc);
    proc->modulation.setRoutes({});
    model.set(so::ParamId::subLevel, 1.f);
    model.set(so::ParamId::cutoff, 20.f);
    model.set(so::ParamId::highpass, 10000.f);
    model.set(so::ParamId::fltEnvAmt, 0.f);
    model.set(so::ParamId::ampSustain, 1.f);
    const so::ui::Audition selection{45, 0, 4};
    model.selectAudition(selection);
    model.prepareWavBounce(true);
    using State = so::ui::BounceState;
    for (int tries = 0; tries < 400 && model.bounceState() == State::rendering; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(model.bounceState() == State::ready);
    const auto file = proc->bouncer.file();
    const auto data = hba::core::readWav(file.getFullPathName().toStdString());
    REQUIRE(data);
    REQUIRE(data->channels == 2);
    REQUIRE(data->sampleRate == 48000);
    const std::size_t rate = static_cast<std::size_t>(data->sampleRate);
    const auto& stereo = data->interleaved;
    REQUIRE(stereo.size() > 16 * rate);
    // One second in bar four at 120 BPM should still contain a sustained A2.
    int crossings = 0;
    for (std::size_t i = 12 * rate; i < 14 * rate; i += 2)
        if (stereo[i - 2] <= 0.f && stereo[i] > 0.f)
            ++crossings;
    CHECK(crossings >= 109);
    CHECK(crossings <= 111);
    model.selectAudition(selection);
    CHECK(model.bounceState() == State::ready);
    REQUIRE(file.deleteFile());
    model.startWavDrag();
    CHECK(model.bounceState() == State::failed);
    model.selectAudition({46, 0, 4});
    CHECK(model.bounceState() == State::idle);
}

TEST_CASE("Four bars in 6/4 at 20 bpm can be exported and pathological lengths are refused", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    so::Bouncer worker;
    so::BounceRequest req;
    req.bpm = 20.;
    req.sampleRate = 8000.;
    req.oversampling = 1;
    req.audition.bars = 4;
    for (double beats : {6., 11.}) {
        req.barQuarters = beats;
        REQUIRE(worker.start(req, "Slow audition"));
        using State = so::ui::BounceState;
        for (int tries = 0; tries < 400 && worker.state() == State::rendering; ++tries)
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        if (beats == 6.) {
            REQUIRE(worker.state() == State::ready);
            const auto file = worker.file();
            CHECK(file.getSize() >= 72 * 8000 * 8);
            file.deleteFile();
        } else {
            CHECK(worker.state() == State::failed);
        }
    }
}
