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
    auto proc = std::make_unique<hx::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    int program = 0;
    while (program < proc->getNumPrograms() && proc->getProgramName(program) != "Sine Driver")
        ++program;
    REQUIRE(program < proc->getNumPrograms());
    proc->setCurrentProgram(program);
    hx::PluginModel model(*proc);
    const hx::ui::Audition selection{45, 0, 4};
    model.selectAudition(selection);
    model.prepareWavBounce(true);
    using State = hx::ui::BounceState;
    for (int tries = 0; tries < 400 && model.bounceState() == State::rendering; ++tries)
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    REQUIRE(model.bounceState() == State::ready);
    const auto file = proc->bouncer.file();
    const auto data = hba::core::readWav(file.getFullPathName().toStdString());
    file.deleteFile();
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
    model.selectAudition({46, 0, 4});
    CHECK(model.bounceState() == State::idle);
}

TEST_CASE("Four bars in 6/4 at 20 bpm can be exported and pathological lengths are refused", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    hx::Bouncer worker;
    hx::BounceRequest req;
    req.bpm = 20.;
    req.sampleRate = 8000.;
    req.oversampling = 1;
    req.audition.bars = 4;
    for (double beats : {6., 11.}) {
        req.barQuarters = beats;
        REQUIRE(worker.start(req, "Slow audition"));
        using State = hx::ui::BounceState;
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

TEST_CASE("HBA-3X12 keeps SEQ and ARP banks together while preserving the original host program order", "[plugin]") {
    const auto& rank = hx::PresetTraits::categoryRank;
    CHECK(rank("SEQ") != rank("ARP"));
    CHECK(rank("Arpeggios") != rank("SEQ"));
    CHECK(rank("ARP") != rank("Arpeggios"));
    juce::ScopedJuceInitialiser_GUI gui;
    const auto proc = std::make_unique<hx::PluginProcessor>();
    CHECK(proc->getProgramName(29) == "Hailstone");
    CHECK(proc->getProgramName(33) == "Asphalt");
}
