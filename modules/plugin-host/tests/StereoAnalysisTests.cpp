// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/host/stereo_analysis.h>
#include <hba/host/stereo_analysis_channel.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <numbers>
#include <vector>

namespace {

constexpr int kRing = 8192;
constexpr int kBands = 32;

// The loudest band of one spectrum of a tone at (fractional) `bin` of the analyzer's transform. Where these tones
// sit each band spans several bins, so the loudest band reads the peak bin itself.
template <int FftOrder>
float loudestBandDb(double amplitudeLeft, double amplitudeRight, double bin, double sampleRate = 32000.0) {
    // A JUCE AbstractFifo holds one sample fewer than its size, so the queue is the larger.
    using Analyzer = hba::host::StereoAnalyzerBase<2, 2 * kRing, kRing, FftOrder, kBands>;
    auto analyzer = std::make_unique<Analyzer>();
    const double hz = bin * sampleRate / Analyzer::kFftSize;
    std::vector<float> left(kRing), right(kRing);
    for (std::size_t i = 0; i < left.size(); ++i) {
        const double phase = 2.0 * std::numbers::pi * hz * static_cast<double>(i) / sampleRate;
        left[i] = static_cast<float>(amplitudeLeft * std::sin(phase));
        right[i] = static_cast<float>(amplitudeRight * std::sin(phase));
    }
    analyzer->pushChannels({left.data(), right.data()}, kRing);
    float peakLeft = 0.0f, peakRight = 0.0f;
    analyzer->drainQueue(0, 1, peakLeft, peakRight);
    std::array<float, kBands> bands{};
    analyzer->computeSpectrum(0, 1, sampleRate, 0.0f, bands);
    return *std::ranges::max_element(bands);
}

struct Report {
    float inPeakL = 0.0f, inPeakR = 0.0f, outPeakL = 0.0f, outPeakR = 0.0f;
    float gainReductionDb = 0.0f;
    float envLevel = 0.0f;
};

// The fields an effect's Visuals carries, each struct one product's set.
struct SpectrumVisuals {
    static constexpr int kSpectrumBands = kBands;
    Report engine{};
    std::array<float, kBands> spectrumDb{};
    float peakDbLeft = -100.0f, peakDbRight = -100.0f, inPeakDbLeft = -100.0f, inPeakDbRight = -100.0f;
    float gainReductionDb = 0.0f;
    int latencySamples = 0;
};

struct InputSpectrumVisuals {
    static constexpr int kSpectrumBands = kBands;
    Report engine{};
    std::array<float, kBands> inputSpectrumDb{};
    std::array<float, 4> envHistory{};
    float peakDbLeft = -100.0f, peakDbRight = -100.0f, inPeakDbLeft = -100.0f, inPeakDbRight = -100.0f;
    float gainReductionDb = 0.0f;
};

struct MeterVisuals {
    Report engine{};
    float peakDbLeft = -100.0f, peakDbRight = -100.0f;
    float gainReductionDb = 0.0f;
};

float db(float linear) { return 20.0f * std::log10(linear); }

Report peaks(float inLeft, float inRight, float outLeft, float outRight) {
    Report report;
    report.inPeakL = inLeft;
    report.inPeakR = inRight;
    report.outPeakL = outLeft;
    report.outPeakR = outRight;
    return report;
}

} // namespace

TEST_CASE("A full-scale sine centred on a bin reads 0 dBFS", "[analysis]") {
    // 1 kHz at 32 kHz lands on bin 128 of 4096 and bin 256 of 8192.
    CHECK(loudestBandDb<12>(1.0, 1.0, 128.0) == Catch::Approx(0.0).margin(0.01));
    CHECK(loudestBandDb<13>(1.0, 1.0, 256.0) == Catch::Approx(0.0).margin(0.01));
}

TEST_CASE("A sine centred on a bin reads its amplitude in dBFS", "[analysis]") {
    for (const double amplitude : {0.5, 0.1, 0.01}) {
        for (const double bin : {16.0, 128.0, 1024.0}) {
            INFO("amplitude " << amplitude << ", bin " << bin);
            const double expected = 20.0 * std::log10(amplitude);
            CHECK(loudestBandDb<12>(amplitude, amplitude, bin) == Catch::Approx(expected).margin(0.01));
            CHECK(loudestBandDb<13>(amplitude, amplitude, 2.0 * bin) == Catch::Approx(expected).margin(0.01));
        }
    }
}

TEST_CASE("A tone in one channel reads the power mean of the two, 3 dB down", "[analysis]") {
    CHECK(loudestBandDb<12>(1.0, 0.0, 128.0) == Catch::Approx(-3.0103).margin(0.01));
    CHECK(loudestBandDb<12>(0.0, 1.0, 128.0) == Catch::Approx(-3.0103).margin(0.01));
}

TEST_CASE("A sine half a bin off reads the Hann window's scalloping loss", "[analysis]") {
    CHECK(loudestBandDb<12>(1.0, 1.0, 128.5) == Catch::Approx(-1.42).margin(0.02));
    CHECK(loudestBandDb<13>(1.0, 1.0, 256.5) == Catch::Approx(-1.42).margin(0.02));
}

TEST_CASE("An analyzer too small to draw a spectrum still meters", "[analysis]") {
    hba::host::StereoAnalyzerBase<2, 64, 4, 2, 1> meterOnly;
    const std::vector<float> half(48, 0.5f), quarter(48, -0.25f);
    meterOnly.pushChannels({half.data(), quarter.data()}, 48);
    float peakLeft = 0.0f, peakRight = 0.0f;
    meterOnly.drainQueue(0, 1, peakLeft, peakRight);
    float leftDb = 0.0f, rightDb = 0.0f;
    meterOnly.updatePeakMeters(peakLeft, peakRight, 0.0f, leftDb, rightDb);
    CHECK(leftDb == Catch::Approx(-6.0206).margin(0.001));
    CHECK(rightDb == Catch::Approx(-12.0412).margin(0.001));
}

TEST_CASE("The channel meters both sides, draws the output and passes the engine's report on", "[analysis]") {
    using Channel = hba::host::StereoAnalysisChannel<SpectrumVisuals, hba::host::SpectrumOf::output>;
    auto channel = std::make_unique<Channel>();
    std::vector<float> in(4096), out(4096);
    for (std::size_t i = 0; i < in.size(); ++i) {
        const double phase = 2.0 * std::numbers::pi * 1000.0 * static_cast<double>(i) / 48000.0;
        in[i] = static_cast<float>(0.5 * std::sin(phase));
        out[i] = static_cast<float>(0.25 * std::sin(phase));
    }
    channel->setSampleRate(48000.0);
    channel->setLatency(64);
    channel->push(in.data(), in.data(), out.data(), out.data(), 4096);
    Report report;
    report.gainReductionDb = 3.0f;
    channel->setTelemetry(report);

    SpectrumVisuals visuals;
    channel->update(visuals, 0.016f);
    CHECK(visuals.inPeakDbLeft == Catch::Approx(db(0.5f)).margin(0.01));
    CHECK(visuals.inPeakDbRight == Catch::Approx(db(0.5f)).margin(0.01));
    CHECK(visuals.peakDbLeft == Catch::Approx(db(0.25f)).margin(0.01));
    CHECK(*std::ranges::max_element(visuals.spectrumDb) == Catch::Approx(db(0.25f)).margin(1.5));
    CHECK(visuals.gainReductionDb == 3.0f);
    CHECK(visuals.engine.gainReductionDb == 3.0f);
    CHECK(visuals.latencySamples == 64);

    channel->update(visuals, 0.5f);
    CHECK(visuals.peakDbLeft == Catch::Approx(db(0.25f) - 15.0f).margin(0.01));
}

TEST_CASE("A meter read from the report holds the largest peak since the last frame", "[analysis]") {
    using Channel = hba::host::StereoAnalysisChannel<MeterVisuals, hba::host::SpectrumOf::none,
                                                     hba::host::MeterSource::none, hba::host::MeterSource::telemetry>;
    Channel channel;
    channel.setTelemetry(peaks(0.0f, 0.0f, 0.8f, 0.5f));
    channel.setTelemetry(peaks(0.0f, 0.0f, 0.1f, 0.1f));
    MeterVisuals visuals;
    channel.update(visuals, 0.0f);
    CHECK(visuals.peakDbLeft == Catch::Approx(db(0.8f)).margin(0.001));
    CHECK(visuals.peakDbRight == Catch::Approx(db(0.5f)).margin(0.001));
    CHECK(visuals.engine.outPeakL == 0.1f);
}

TEST_CASE("An input metered from the report ignores the samples, which draw its spectrum", "[analysis]") {
    using Channel = hba::host::StereoAnalysisChannel<InputSpectrumVisuals, hba::host::SpectrumOf::input,
                                                     hba::host::MeterSource::telemetry>;
    auto channel = std::make_unique<Channel>();
    const std::vector<float> loud(256, 0.9f), quiet(256, 0.1f);
    channel->push(loud.data(), loud.data(), quiet.data(), quiet.data(), 256);
    Report report = peaks(0.5f, 0.25f, 0.0f, 0.0f);
    report.envLevel = 0.7f;
    channel->setTelemetry(report);
    InputSpectrumVisuals visuals;
    channel->update(visuals, 0.0f);
    CHECK(visuals.inPeakDbLeft == Catch::Approx(db(0.5f)).margin(0.001));
    CHECK(visuals.inPeakDbRight == Catch::Approx(db(0.25f)).margin(0.001));
    CHECK(visuals.peakDbLeft == Catch::Approx(db(0.1f)).margin(0.001));
    CHECK(*std::ranges::max_element(visuals.inputSpectrumDb) > -100.0f);
    CHECK(visuals.envHistory == std::array<float, 4>{0.0f, 0.0f, 0.0f, 0.7f});
}

TEST_CASE("A capture of the input leaves its peaks to the meter", "[analysis]") {
    using Channel = hba::host::StereoAnalysisChannel<InputSpectrumVisuals, hba::host::SpectrumOf::input>;
    auto channel = std::make_unique<Channel>();
    std::vector<float> left(8, 0.0f), right(8, 0.0f);
    left[3] = 0.5f;
    right[5] = -0.25f;
    channel->setSampleRate(44100.0);
    channel->push(left.data(), right.data(), left.data(), right.data(), 8);
    std::vector<float> captured;
    double sampleRate = 0.0;
    channel->snapshotInput(captured, sampleRate);
    CHECK(sampleRate == 44100.0);
    REQUIRE(captured.size() == 1u << 15);
    CHECK(captured[captured.size() - 5] == 0.25f);
    CHECK(captured[captured.size() - 3] == -0.125f);

    InputSpectrumVisuals visuals;
    channel->update(visuals, 0.0f);
    CHECK(visuals.inPeakDbLeft == Catch::Approx(db(0.5f)).margin(0.001));
    CHECK(visuals.inPeakDbRight == Catch::Approx(db(0.25f)).margin(0.001));
}

TEST_CASE("A bypassed effect meters what passes on both sides and its engine at rest", "[analysis][bypass]") {
    const std::vector<float> left(512, 0.5f), right(512, -0.25f);
    Report rest;
    rest.gainReductionDb = 4.0f;
    {
        using Channel = hba::host::StereoAnalysisChannel<SpectrumVisuals, hba::host::SpectrumOf::output>;
        auto channel = std::make_unique<Channel>();
        Report playing;
        playing.gainReductionDb = 6.0f;
        channel->setTelemetry(playing);
        channel->pushBypassed(left.data(), right.data(), 512, rest);
        SpectrumVisuals visuals;
        channel->update(visuals, 0.016f);
        CHECK(visuals.inPeakDbLeft == Catch::Approx(db(0.5f)).margin(0.001));
        CHECK(visuals.inPeakDbRight == Catch::Approx(db(0.25f)).margin(0.001));
        CHECK(visuals.peakDbLeft == Catch::Approx(db(0.5f)).margin(0.001));
        CHECK(visuals.peakDbRight == Catch::Approx(db(0.25f)).margin(0.001));
        CHECK(visuals.gainReductionDb == 0.0f);
        CHECK(visuals.engine.gainReductionDb == 0.0f);
    }
    {
        using Channel = hba::host::StereoAnalysisChannel<InputSpectrumVisuals, hba::host::SpectrumOf::input,
                                                         hba::host::MeterSource::telemetry>;
        auto channel = std::make_unique<Channel>();
        channel->pushBypassed(left.data(), right.data(), 512, rest);
        InputSpectrumVisuals visuals;
        channel->update(visuals, 0.016f);
        CHECK(visuals.inPeakDbLeft == Catch::Approx(db(0.5f)).margin(0.001));
        CHECK(visuals.inPeakDbRight == Catch::Approx(db(0.25f)).margin(0.001));
        CHECK(visuals.peakDbLeft == Catch::Approx(db(0.5f)).margin(0.001));
        CHECK(*std::ranges::max_element(visuals.inputSpectrumDb) > -100.0f);
    }
    {
        using Channel =
            hba::host::StereoAnalysisChannel<MeterVisuals, hba::host::SpectrumOf::none, hba::host::MeterSource::none,
                                             hba::host::MeterSource::telemetry>;
        Channel channel;
        channel.pushBypassed(left.data(), right.data(), 512, rest);
        MeterVisuals visuals;
        channel.update(visuals, 0.016f);
        CHECK(visuals.peakDbLeft == Catch::Approx(db(0.5f)).margin(0.001));
        CHECK(visuals.peakDbRight == Catch::Approx(db(0.25f)).margin(0.001));
        CHECK(visuals.gainReductionDb == 0.0f);
    }
}

TEST_CASE("One infinite sample reads the meters' ceiling, which then fall as from any peak", "[analysis]") {
    using Channel = hba::host::StereoAnalysisChannel<SpectrumVisuals, hba::host::SpectrumOf::output>;
    auto channel = std::make_unique<Channel>();
    std::vector<float> audio(4096, 0.0f);
    audio[100] = std::numeric_limits<float>::infinity();
    SpectrumVisuals visuals;
    channel->push(audio.data(), audio.data(), audio.data(), audio.data(), 4096);
    channel->update(visuals, 0.0f);
    CHECK(visuals.inPeakDbLeft == 60.0f);
    CHECK(visuals.peakDbRight == 60.0f);

    audio[100] = 0.0f;
    for (int second = 0; second < 6; ++second) {
        channel->push(audio.data(), audio.data(), audio.data(), audio.data(), 4096);
        channel->update(visuals, 1.0f);
    }
    CHECK(visuals.inPeakDbLeft == -100.0f);
    CHECK(visuals.peakDbRight == -100.0f);
    CHECK(*std::ranges::max_element(visuals.spectrumDb) == -100.0f);
}

TEST_CASE("One infinite peak in the report leaves the meter it reads", "[analysis]") {
    using Channel = hba::host::StereoAnalysisChannel<MeterVisuals, hba::host::SpectrumOf::none,
                                                     hba::host::MeterSource::none, hba::host::MeterSource::telemetry>;
    Channel channel;
    channel.setTelemetry(peaks(0.0f, 0.0f, std::numeric_limits<float>::infinity(), 0.5f));
    MeterVisuals visuals;
    channel.update(visuals, 0.0f);
    CHECK(visuals.peakDbLeft == 60.0f);
    channel.setTelemetry(peaks(0.0f, 0.0f, 0.5f, 0.5f));
    channel.update(visuals, 6.0f);
    CHECK(visuals.peakDbLeft == Catch::Approx(db(0.5f)).margin(0.001));
}

TEST_CASE("An editor that opens on silence shows silence, whatever played while none was open", "[analysis]") {
    std::vector<float> loud(4096), silence(4096, 0.0f);
    for (std::size_t i = 0; i < loud.size(); ++i)
        loud[i] = 0.9f * static_cast<float>(std::sin(2.0 * std::numbers::pi * static_cast<double>(i) / 64.0));
    const auto playUnread = [&](auto& channel) {
        // An editor that has closed, then more than the queue holds with none to read it, then silence.
        channel.push(loud.data(), loud.data(), loud.data(), loud.data(), 4096);
        channel.setTelemetry(peaks(0.9f, 0.9f, 0.9f, 0.9f));
        for (int block = 0; block < 16; ++block) {
            channel.push(loud.data(), loud.data(), loud.data(), loud.data(), 4096);
            channel.setTelemetry(peaks(0.9f, 0.9f, 0.9f, 0.9f));
        }
        channel.push(silence.data(), silence.data(), silence.data(), silence.data(), 4096);
        channel.setTelemetry(peaks(0.0f, 0.0f, 0.0f, 0.0f));
    };
    {
        using Channel = hba::host::StereoAnalysisChannel<SpectrumVisuals, hba::host::SpectrumOf::output>;
        const auto channel = std::make_unique<Channel>();
        SpectrumVisuals closed, opened;
        channel->push(loud.data(), loud.data(), loud.data(), loud.data(), 4096);
        channel->update(closed, 0.0f);
        REQUIRE(closed.peakDbLeft > -1.0f);
        playUnread(*channel);
        channel->discard();
        channel->update(opened, 0.0f);
        CHECK(opened.peakDbLeft == -100.0f);
        CHECK(opened.peakDbRight == -100.0f);
        CHECK(opened.inPeakDbLeft == -100.0f);
        CHECK(*std::ranges::max_element(opened.spectrumDb) == -100.0f);
        // What plays from here on is shown.
        channel->push(loud.data(), loud.data(), loud.data(), loud.data(), 4096);
        channel->update(opened, 0.0f);
        CHECK(opened.peakDbLeft > -1.0f);
        CHECK(*std::ranges::max_element(opened.spectrumDb) > -3.0f);
    }
    {
        using Channel =
            hba::host::StereoAnalysisChannel<MeterVisuals, hba::host::SpectrumOf::none, hba::host::MeterSource::none,
                                             hba::host::MeterSource::telemetry>;
        const auto channel = std::make_unique<Channel>();
        MeterVisuals opened;
        playUnread(*channel);
        channel->discard();
        channel->update(opened, 0.0f);
        CHECK(opened.peakDbLeft == -100.0f);
        CHECK(opened.peakDbRight == -100.0f);
    }
}
