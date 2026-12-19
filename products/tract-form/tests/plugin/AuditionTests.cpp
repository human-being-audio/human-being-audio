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
    auto proc = std::make_unique<tf::PluginProcessor>();
    proc->prepareToPlay(48000.0, 256);
    int program = 0;
    while (program < proc->getNumPrograms() && proc->getProgramName(program) != "Init")
        ++program;
    REQUIRE(program < proc->getNumPrograms());
    proc->setCurrentProgram(program);
    tf::PluginModel model(*proc);
    const tf::ui::Audition selection{45, 0, 4};
    model.selectAudition(selection);
    model.prepareWavBounce(true);
    using State = tf::ui::BounceState;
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
    // Check the fundamental independently of the stronger formant harmonics.
    auto amplitude = [&](double hz) {
        double re = 0., im = 0.;
        for (std::size_t i = 6 * rate; i < 7 * rate; ++i) {
            const double phase = hba::dsp::kTwoPi * hz * static_cast<double>(i) / static_cast<double>(rate);
            const auto sample = stereo[2 * i];
            re += sample * std::cos(phase);
            im += sample * std::sin(phase);
        }
        return std::hypot(re, im) / static_cast<double>(rate);
    };
    REQUIRE(amplitude(110.) > .01);
    CHECK(amplitude(110.) > 10. * std::max(amplitude(108.), amplitude(112.)));
    model.selectAudition(selection);
    CHECK(model.bounceState() == State::ready);
    model.selectAudition({46, 0, 4});
    CHECK(model.bounceState() == State::idle);
}

TEST_CASE("Four bars in 6/4 at 20 bpm can be exported and pathological lengths are refused", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    tf::Bouncer worker;
    tf::BounceRequest req;
    req.bpm = 20.;
    req.sampleRate = 8000.;
    req.oversampling = 1;
    req.audition.bars = 4;
    for (double beats : {6., 11.}) {
        req.barQuarters = beats;
        REQUIRE(worker.start(req, "Slow audition"));
        using State = tf::ui::BounceState;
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

TEST_CASE("A live sidechain has to be captured before the WAV export can use it", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<tf::PluginProcessor>();
    proc->prepareToPlay(48000., 256);
    tf::PluginModel model(*proc);
    model.begin(tf::ParamId::follow);
    model.set(tf::ParamId::follow, 1.f);
    model.end(tf::ParamId::follow);
    model.prepareWavBounce(true);
    CHECK(model.bounceState() == tf::ui::BounceState::needsCapture);
}

TEST_CASE("Modulating Follow is a live dependency even when its knob is at zero", "[plugin]") {
    juce::ScopedJuceInitialiser_GUI gui;
    auto proc = std::make_unique<tf::PluginProcessor>();
    proc->prepareToPlay(48000., 256);
    tf::PluginModel model(*proc);
    model.beginMatrixEdit();
    model.setModRoute(47, tf::Matrix::route(tf::ModSource::macro1, tf::ParamId::follow, 1.f));
    model.endMatrixEdit();
    model.begin(tf::ParamId::macro1);
    model.set(tf::ParamId::macro1, 1.f);
    model.end(tf::ParamId::macro1);
    CHECK(model.bounceState() == tf::ui::BounceState::needsCapture);
}
