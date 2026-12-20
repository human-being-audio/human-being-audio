// SPDX-License-Identifier: GPL-3.0-or-later
// Lock-free retrospective rolling bar capture: continuously records post-mix stereo audio into a
// pre-allocated ring buffer and indexes up to 16 recent bars with pre-computed peak waveforms.
// Audio-thread writes are strictly zero-allocation and lock-free ([[clang::nonblocking]]);
// UI/export reads verify seqlock + ring overwrite bounds before and after copying samples.
#pragma once

#include "PhraseCapture.h"

#include <hba/dsp/nonblocking.h>
#include <lc/bar_history.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace livecut {

class RollingBarCapture {
    struct Storage;

  public:
    // Fixed ~24 MB ceiling at any sample rate (64 s at 48 kHz = 16 bars down to 60 BPM).
    static constexpr std::size_t kMaxBufferFrames = 48000u * 64u;
    static constexpr double kTargetSeconds = 64.0;
    static constexpr std::size_t kOverwriteMargin = 2048u;

    class Prepared {
      public:
        Prepared() = default;
        Prepared(Prepared&&) noexcept = default;
        Prepared& operator=(Prepared&&) noexcept = default;
        Prepared(const Prepared&) = delete;
        Prepared& operator=(const Prepared&) = delete;

      private:
        friend class RollingBarCapture;
        std::shared_ptr<Storage> storage;
    };

    static Prepared prepareStorage(double sampleRate, std::size_t capacityFrames = 0);
    Prepared installPrepared(Prepared prepared);
    void prepare(double sampleRate, std::size_t capacityFrames = 0);

    // Audio thread only: strictly lock-free and zero-allocation.
    void beginBar(std::int64_t hostBar, double bpm, double beatsPerBar, std::uint8_t procedure,
                  std::uint16_t seed) noexcept HBA_NONBLOCKING;
    void setFallbackMeta(std::int64_t hostBar, double bpm, double beatsPerBar, std::uint8_t procedure,
                         std::uint16_t seed) noexcept HBA_NONBLOCKING;
    void updateLiveMeta(std::uint8_t procedure, std::uint16_t seed) noexcept HBA_NONBLOCKING;
    void push(float left, float right, bool spectralWarmup = false, double step = 0) noexcept HBA_NONBLOCKING;
    void transportStopped() noexcept HBA_NONBLOCKING;
    void discontinuity() noexcept HBA_NONBLOCKING;

    // Non-audio thread reads (lock-free against audio thread).
    std::uint64_t revision() const noexcept;
    std::vector<lc::BarSummary> snapshotBars() const;
    bool copyRange(std::uint64_t fromSerial, std::uint64_t toSerial, CapturedPhrase& out, lc::BarSummary& outMeta,
                   int& outBarCount, bool declickEdges = true) const;
    bool copyLatestBars(int barCount, CapturedPhrase& out, lc::BarSummary& outMeta, int& outBarCount,
                        bool declickEdges = true) const;
    bool hasAnyBar() const noexcept;

  private:
    void commitCurrentBar(bool completeBar) noexcept HBA_NONBLOCKING;
    void publishLiveRecording() noexcept HBA_NONBLOCKING;

    mutable std::mutex preparationMutex;
    std::shared_ptr<Storage> storage;
    Storage* active = nullptr;
    std::atomic<std::uint64_t> revisionCounter{0};
    std::atomic<std::uint64_t> serialCounter{1};
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
};

} // namespace livecut
