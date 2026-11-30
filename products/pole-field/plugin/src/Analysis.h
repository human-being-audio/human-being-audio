// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "pf/engine.h"
#include "pf/ui/model.h"

#include <hba/host/stereo_analysis.h>
#include <hba/host/telemetry_channel.h>

#include <array>
#include <atomic>
#include <vector>

namespace pf {

class Analysis {
  public:
    Analysis();

    void push(const float* preInMono, const float* leftOut, const float* rightOut, int numSamples) noexcept;

    struct Status {
        float gainReductionDb = 0.0f;
        double ppq = 0.0;
        double notePpq = 0.0;
        double freeSec = 0.0;
        double noteSec = 0.0;
        int osFactor = 4;
        std::array<float, kLaneCount> lanePhase{};
        std::array<float, kLaneCount> laneValue{};
        Engine::EffectiveState effective{};
    };
    void setStatus(const Status& status) noexcept;
    void setSampleRate(double sampleRate) noexcept { sampleRate_.store(sampleRate, std::memory_order_relaxed); }

    void update(ui::Visuals& visuals, float secondsSinceLastUpdate);

    // Copies the most recent kHistorySize samples (~0.68 s at 48 kHz) of pre-filter mono input for Live Capture
    // Imprint. Message thread.
    void snapshotInput(std::vector<float>& destination, double& outSampleRate);

  private:
    enum Channel { left, right, preIn, numChannels };
    static constexpr int kQueueSize = 1 << 15;
    static constexpr int kHistorySize = 1 << 15;
    static constexpr int kFftOrder = 12;

    hba::host::StereoAnalyzerBase<numChannels, kQueueSize, kHistorySize, kFftOrder, ui::Visuals::kSpectrumBands> core_;
    std::array<float, ui::Visuals::kEnvHistoryPoints> envHistory_{};

    std::atomic<double> sampleRate_{48000.0};
    hba::host::TelemetryChannel<Status> status_;
};

} // namespace pf
