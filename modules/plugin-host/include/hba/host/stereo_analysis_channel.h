// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/host/peak_meter.h>
#include <hba/host/stereo_analysis.h>
#include <hba/host/telemetry_channel.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <type_traits>
#include <vector>

namespace hba::host {

// Where a meter's peaks come from: the samples pushed, or the peaks the engine reports with its telemetry
// (inPeakL/R, outPeakL/R), for a meter that reads a point of the engine no pushed sample shows.
enum class MeterSource { none, samples, telemetry };
enum class SpectrumOf { none, input, output };

namespace detail {
template <typename Visuals, SpectrumOf Spectrum> constexpr int spectrumBands() {
    if constexpr (Spectrum == SpectrumOf::none)
        return 1;
    else
        return Visuals::kSpectrumBands;
}
} // namespace detail

// What an effect's editor reads of its audio and its engine, once a frame: the input and output meters (sample peaks
// with StereoAnalyzerBase's ballistics), a Hann-windowed 4096-point spectrum of one side, the engine's latest report
// and the latency the effect plays at. Visuals is the product's: update() fills its engine, peakDbLeft/Right and
// gainReductionDb, its inPeakDbLeft/Right for a metered input, its spectrumDb (output) or inputSpectrumDb (input), and
// where it has them, its latencySamples and its envHistory (the engine's envLevel, newest last).
template <typename Visuals, SpectrumOf Spectrum, MeterSource Input = MeterSource::samples,
          MeterSource Output = MeterSource::samples>
class StereoAnalysisChannel {
    static_assert(Output != MeterSource::none, "Every effect meters its output");

  public:
    using Telemetry = decltype(Visuals::engine);

    // Audio thread: the block as it came in and as it went out. The side the channel reads no samples of may be null.
    void push(const float* inLeft, const float* inRight, const float* outLeft, const float* outRight,
              int numSamples) noexcept {
        if constexpr (kInputAnalyzed)
            in_.pushChannels({inLeft, inRight}, numSamples);
        if constexpr (kOutputAnalyzed)
            out_.pushChannels({outLeft, outRight}, numSamples);
    }

    void setTelemetry(const Telemetry& snapshot) noexcept {
        telemetry_.publish(snapshot);
        if constexpr (Input == MeterSource::telemetry) {
            reportedIn_[0].publishPeak(snapshot.inPeakL);
            reportedIn_[1].publishPeak(snapshot.inPeakR);
        }
        if constexpr (Output == MeterSource::telemetry) {
            reportedOut_[0].publishPeak(snapshot.outPeakL);
            reportedOut_[1].publishPeak(snapshot.outPeakR);
        }
    }

    // Audio thread, while the host bypasses the effect: what passes is both what comes in and what goes out, and
    // `rest`, the engine's report at rest, is published with no gain reduction and, for a meter that reads the
    // report, the peaks of what passes.
    void pushBypassed(const float* left, const float* right, int numSamples, Telemetry rest) noexcept {
        push(left, right, left, right, numSamples);
        if constexpr (Input == MeterSource::telemetry || Output == MeterSource::telemetry) {
            const StereoPeaks passing = samplePeaks(left, right, numSamples);
            if constexpr (Input == MeterSource::telemetry) {
                rest.inPeakL = passing.left;
                rest.inPeakR = passing.right;
            }
            if constexpr (Output == MeterSource::telemetry) {
                rest.outPeakL = passing.left;
                rest.outPeakR = passing.right;
            }
        }
        rest.gainReductionDb = 0.0f;
        setTelemetry(rest);
    }

    void setSampleRate(double sampleRate) noexcept { sampleRate_.store(sampleRate, std::memory_order_relaxed); }
    void setLatency(int samples) noexcept { latency_.store(samples, std::memory_order_relaxed); }

    // Editor thread, as an editor opens: what was heard with none open is not shown (StudioModelCore calls it).
    void discard() noexcept {
        if constexpr (kInputAnalyzed)
            in_.discard();
        if constexpr (kOutputAnalyzed)
            out_.discard();
        takePeaks(reportedIn_);
        takePeaks(reportedOut_);
        drainedIn_ = drainedOut_ = {};
        inMeter_ = outMeter_ = {};
    }

    // Editor thread.
    void update(Visuals& visuals, float secondsSinceLastUpdate) {
        const float seconds = secondsSinceLastUpdate;
        if constexpr (kInputAnalyzed)
            in_.drainQueue(0, 1, drainedIn_[0], drainedIn_[1]);
        if constexpr (kOutputAnalyzed)
            out_.drainQueue(0, 1, drainedOut_[0], drainedOut_[1]);

        const double sampleRate = sampleRate_.load(std::memory_order_relaxed);
        if constexpr (Spectrum == SpectrumOf::input)
            in_.computeSpectrum(0, 1, sampleRate, seconds, visuals.inputSpectrumDb);
        if constexpr (Spectrum == SpectrumOf::output)
            out_.computeSpectrum(0, 1, sampleRate, seconds, visuals.spectrumDb);

        if constexpr (Input != MeterSource::none) {
            const auto peaks = Input == MeterSource::samples ? drainedIn_ : takePeaks(reportedIn_);
            inMeter_.update(peaks, seconds, visuals.inPeakDbLeft, visuals.inPeakDbRight);
        }
        const auto peaks = Output == MeterSource::samples ? drainedOut_ : takePeaks(reportedOut_);
        outMeter_.update(peaks, seconds, visuals.peakDbLeft, visuals.peakDbRight);
        drainedIn_ = drainedOut_ = {};

        visuals.engine = telemetry_.read();
        visuals.gainReductionDb = visuals.engine.gainReductionDb;
        if constexpr (requires { visuals.latencySamples; })
            visuals.latencySamples = latency_.load(std::memory_order_relaxed);
        if constexpr (requires { visuals.envHistory; }) {
            std::rotate(visuals.envHistory.begin(), visuals.envHistory.begin() + 1, visuals.envHistory.end());
            visuals.envHistory.back() = visuals.engine.envLevel;
        }
    }

    // Editor thread: the last kHistorySize samples of the input (~0.68 s at 48 kHz), mono. The peaks it drains wait
    // for the meter's next update, so a capture never hides one from it.
    void snapshotInput(std::vector<float>& destination, double& outSampleRate)
        requires(Spectrum == SpectrumOf::input)
    {
        in_.drainQueue(0, 1, drainedIn_[0], drainedIn_[1]);
        outSampleRate = sampleRate_.load(std::memory_order_relaxed);
        destination.resize(static_cast<std::size_t>(kHistorySize));
        for (int i = 0; i < kHistorySize; ++i)
            destination[static_cast<std::size_t>(i)] =
                0.5f * (in_.history(0, kHistorySize - 1 - i) + in_.history(1, kHistorySize - 1 - i));
    }

  private:
    static constexpr int kQueueSize = 1 << 15;
    static constexpr int kHistorySize = 1 << 15;
    static constexpr int kFftOrder = 12;

    using SpectrumAnalyzer =
        StereoAnalyzerBase<2, kQueueSize, kHistorySize, kFftOrder, detail::spectrumBands<Visuals, Spectrum>()>;
    using PeakAnalyzer = StereoAnalyzerBase<2, kQueueSize, 4, 2, 1>;
    struct Absent {};

    static constexpr bool kInputAnalyzed = Input == MeterSource::samples || Spectrum == SpectrumOf::input;
    static constexpr bool kOutputAnalyzed = Output == MeterSource::samples || Spectrum == SpectrumOf::output;
    template <bool Analyzed, bool Spectral>
    using Side = std::conditional_t<!Analyzed, Absent, std::conditional_t<Spectral, SpectrumAnalyzer, PeakAnalyzer>>;

    using Peaks = std::array<float, 2>;

    static Peaks takePeaks(std::array<PeakSinceLastRead, 2>& reported) noexcept {
        return {reported[0].takePeak(), reported[1].takePeak()};
    }

    struct Ballistics {
        float leftDb = PeakAnalyzer::kFloorDb;
        float rightDb = PeakAnalyzer::kFloorDb;

        void update(const Peaks& peaks, float seconds, float& outLeftDb, float& outRightDb) noexcept {
            const float fall = PeakAnalyzer::kMeterFallDbPerSecond * seconds;
            leftDb = std::max(PeakAnalyzer::linearToDb(peaks[0]), leftDb - fall);
            rightDb = std::max(PeakAnalyzer::linearToDb(peaks[1]), rightDb - fall);
            outLeftDb = leftDb;
            outRightDb = rightDb;
        }
    };

    Side<kInputAnalyzed, Spectrum == SpectrumOf::input> in_;
    Side<kOutputAnalyzed, Spectrum == SpectrumOf::output> out_;
    Peaks drainedIn_{}, drainedOut_{};
    std::array<PeakSinceLastRead, 2> reportedIn_, reportedOut_;
    Ballistics inMeter_, outMeter_;
    TelemetryChannel<Telemetry> telemetry_;
    std::atomic<double> sampleRate_{48000.0};
    std::atomic<int> latency_{0};
};

} // namespace hba::host
