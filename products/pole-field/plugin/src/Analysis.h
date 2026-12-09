// SPDX-License-Identifier: AGPL-3.0-or-later
// What the editor reads of the audio and the engine: the input (sample peaks with the shared meter ballistics and
// a Hann-windowed 4096-point spectrum), the output sample peaks, the engine's report (pf/telemetry.h) and the
// follower's recent levels. The audio thread pushes; the editor's thread updates its Visuals once a frame.
#pragma once

#include "pf/telemetry.h"
#include "pf/ui/model.h"

#include <hba/host/peak_meter.h>
#include <hba/host/stereo_analysis.h>
#include <hba/host/telemetry_channel.h>

#include <array>
#include <atomic>
#include <vector>

namespace pf {

class Analysis {
  public:
    Analysis();

    // Audio thread: the block as it came in and as it went out.
    void push(const float* inLeft, const float* inRight, const float* outLeft, const float* outRight,
              int numSamples) noexcept;
    void setTelemetry(const TelemetrySnapshot& snapshot) noexcept { telemetry_.publish(snapshot); }
    void setSampleRate(double sampleRate) noexcept { sampleRate_.store(sampleRate, std::memory_order_relaxed); }
    void setLatency(int samples) noexcept { latency_.store(samples, std::memory_order_relaxed); }

    // Editor thread.
    void update(ui::Visuals& visuals, float secondsSinceLastUpdate);
    // The last kHistorySize samples (~0.68 s at 48 kHz) of the input, mono, for a live imprint.
    void snapshotInput(std::vector<float>& destination, double& outSampleRate);

  private:
    static constexpr int kQueueSize = 1 << 15;
    static constexpr int kHistorySize = 1 << 15;
    static constexpr int kFftOrder = 12;
    using Analyzer = hba::host::StereoAnalyzerBase<2, kQueueSize, kHistorySize, kFftOrder, ui::Visuals::kSpectrumBands>;

    Analyzer in_;
    float heldInPeakL_ = 0.0f, heldInPeakR_ = 0.0f; // editor thread: input peaks snapshotInput drained
    hba::host::PeakSinceLastRead outPeakL_, outPeakR_;
    float outPeakDbL_ = Analyzer::kFloorDb, outPeakDbR_ = Analyzer::kFloorDb;
    hba::host::TelemetryChannel<TelemetrySnapshot> telemetry_;
    std::atomic<double> sampleRate_{48000.0};
    std::atomic<int> latency_{0};
};

} // namespace pf
