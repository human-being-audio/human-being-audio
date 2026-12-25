// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "ln/engine.h"
#include "ln/ui/model.h"

#include <hba/host/stereo_analysis.h>
#include <hba/host/telemetry_channel.h>

#include <atomic>

namespace ln {

class Analysis {
  public:
    Analysis() = default;

    void push(const float* left, const float* right, int numSamples) noexcept;
    void setTelemetry(const TelemetrySnapshot& tel) noexcept;
    void setSampleRate(double sampleRate) noexcept { sampleRate_.store(sampleRate, std::memory_order_relaxed); }

    // Editor thread, as an editor opens: what was heard with none open is not shown.
    void discard() noexcept { core_.discard(); }

    bool hasLiveTelemetry() const noexcept { return live_.load(std::memory_order_acquire); }
    void update(ui::Visuals& visuals, float secondsSinceLastUpdate);

  private:
    enum Channel { left, right, numChannels };
    static constexpr int kQueueSize = 1 << 15;
    static constexpr int kHistorySize = 1 << 14;
    static constexpr int kFftOrder = 13;

    hba::host::StereoAnalyzerBase<numChannels, kQueueSize, kHistorySize, kFftOrder, ui::Visuals::kSpectrumBands> core_;
    std::atomic<double> sampleRate_{48000.0};
    std::atomic<bool> live_{false};
    hba::host::TelemetryChannel<TelemetrySnapshot> telemetry_;
    float silentSeconds_ = 0.0f;
    bool spectrumIdle_ = false;
};

} // namespace ln
