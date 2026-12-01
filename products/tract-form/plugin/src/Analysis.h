// Turns audio into pictures. The audio thread pushes samples into a lock-free
// queue and never waits; the interface thread pops them and does the maths.
#pragma once

#include "tf/engine.h"
#include "tf/ui/model.h"

#include <hba/host/stereo_analysis.h>
#include <hba/host/telemetry_channel.h>

#include <array>
#include <atomic>

namespace tf {

class Analysis {
  public:
    Analysis() = default;

    // Audio thread. Any pointer may be null (treated as silence). Drops the block
    // when the queue is full, which is what happens while the editor is closed.
    void push(const float* master, const float* sub, const float* growl, const float* left, const float* right,
              int numSamples) noexcept;

    // Audio thread: state of the engine after the block, published whole so the interface never
    // reads one block's gate with another's note.
    struct Status {
        float hz = 0.0f;
        int note = -1;
        bool gate = false;
        float gainReductionDb = 0.0f;
        float growlClipDb = 0.0f;
        float squashMakeupDb = 0.0f;
        double bpm = 174.0;
        int oversampling = 4;
        double ppq = 0.0;
        double notePpq = 0.0;
        double freeSec = 0.0;
        double noteSec = 0.0;
        ModulationState modulation{};
        bool live = false; // false until the engine has run a block
    };
    void setStatus(const Status& status) noexcept;
    // Any thread but the audio thread: the latest status.
    Status status() const { return status_.read(); }
    void setSampleRate(double sampleRate) noexcept { sampleRate_.store(sampleRate, std::memory_order_relaxed); }

    // Interface thread, once per frame.
    void update(ui::Visuals& visuals, float secondsSinceLastUpdate);

  private:
    enum Channel { master, sub, growl, left, right, numChannels };
    static constexpr int kQueueSize = 1 << 15;
    static constexpr int kHistorySize = 1 << 14;
    static constexpr int kFftOrder = 13;

    void updateScope(ui::Visuals& visuals, double sampleRate, float hz) const;

    hba::host::StereoAnalyzerBase<numChannels, kQueueSize, kHistorySize, kFftOrder, ui::Visuals::kSpectrumBands> core_;

    std::atomic<double> sampleRate_{48000.0};
    hba::host::TelemetryChannel<Status> status_;
};

} // namespace tf
