// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "rm/telemetry.h"
#include "rm/ui/model.h"

#include <hba/host/stereo_analysis.h>
#include <hba/host/telemetry_channel.h>

#include <atomic>

namespace rm {

class Analysis {
  public:
    Analysis();

    void push(const float* inLeft, const float* inRight, const float* outLeft, const float* outRight,
              int numSamples) noexcept;
    void setTelemetry(const TelemetrySnapshot& snapshot) noexcept { telemetry_.publish(snapshot); }
    void setSampleRate(double sampleRate) noexcept { sampleRate_.store(sampleRate, std::memory_order_relaxed); }
    void setLatency(int samples) noexcept { latency_.store(samples, std::memory_order_relaxed); }

    void update(ui::Visuals& visuals, float secondsSinceLastUpdate);

  private:
    static constexpr int kQueueSize = 1 << 15;
    static constexpr int kHistorySize = 1 << 15;
    static constexpr int kFftOrder = 12;
    using PeakAnalyzer = hba::host::StereoAnalyzerBase<2, kQueueSize, 4, 2, 1>;
    using Analyzer = hba::host::StereoAnalyzerBase<2, kQueueSize, kHistorySize, kFftOrder, ui::Visuals::kSpectrumBands>;

    PeakAnalyzer in_;
    Analyzer out_;
    hba::host::TelemetryChannel<TelemetrySnapshot> telemetry_;
    std::atomic<double> sampleRate_{48000.0};
    std::atomic<int> latency_{0};
};

} // namespace rm
