// SPDX-License-Identifier: GPL-3.0-or-later
// How much of the audio thread's time a processor takes: each block's wall time over the block's own duration,
// smoothed over about a third of a second of audio, for the top bar. 1 is a block that took as long as it lasts.
// The processor measures its whole processBlock with a Scope, and processBlockBypassed too, so a bypassed plug-in
// reads what bypassing costs rather than holding its last figure; the editor reads load() from any thread.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <atomic>
#include <chrono>
#include <cmath>

namespace hba::host {

class CpuLoad {
  public:
    using Clock = std::chrono::steady_clock;
    static_assert(Clock::is_steady);
    static_assert(std::atomic<float>::is_always_lock_free);

    // How long, in seconds of audio, the readout takes to follow a change.
    static constexpr double kSmoothingSeconds = 0.3;

    // prepareToPlay: the rate the blocks' durations are counted at. Starts the reading again.
    void prepare(double sampleRate) noexcept {
        sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
        smoothed_ = 0.0;
        primed_ = false;
        load_.store(0.0f, std::memory_order_relaxed);
    }

    // Counts one block of `numSamples` that took `seconds`. The audio thread.
    void add(double seconds, int numSamples) noexcept HBA_NONBLOCKING {
        if (numSamples <= 0 || !(seconds >= 0.0))
            return;
        const double duration = static_cast<double>(numSamples) / sampleRate_;
        const double share = seconds / duration;
        // A one-pole over audio time, so a host's block size does not change how fast it follows.
        smoothed_ = primed_ ? smoothed_ + (1.0 - std::exp(-duration / kSmoothingSeconds)) * (share - smoothed_) : share;
        primed_ = true;
        load_.store(static_cast<float>(smoothed_), std::memory_order_relaxed);
    }

    // The smoothed share. Any thread.
    float load() const noexcept { return load_.load(std::memory_order_relaxed); }

    // The clock the blocks are timed on. steady_clock reads a counter the OS maps into the process (the commpage on
    // macOS, the vDSO on Linux, QueryPerformanceCounter on Windows): no system call and no lock, but its declaration
    // carries no effect attribute, so this one audited call is allowed in nonblocking code.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfunction-effects"
#endif
    static Clock::time_point now() noexcept HBA_NONBLOCKING { return Clock::now(); }
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

    // Times a block from construction to destruction: the first and last thing in processBlock.
    class Scope {
      public:
        Scope(CpuLoad& load, int numSamples) noexcept HBA_NONBLOCKING : load_(load),
                                                                        numSamples_(numSamples),
                                                                        start_(now()) {}
        ~Scope() HBA_NONBLOCKING { load_.add(std::chrono::duration<double>(now() - start_).count(), numSamples_); }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

      private:
        CpuLoad& load_;
        int numSamples_;
        Clock::time_point start_;
    };

    [[nodiscard]] Scope measure(int numSamples) noexcept HBA_NONBLOCKING { return Scope(*this, numSamples); }

  private:
    double sampleRate_ = 48000.0;
    double smoothed_ = 0.0;
    bool primed_ = false;
    std::atomic<float> load_{0.0f};
};

} // namespace hba::host
