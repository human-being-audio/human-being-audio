// SPDX-License-Identifier: GPL-3.0-or-later
// Lock-free, zero-allocation stop-time audition player for Rolling Bar Capture tiles.
// UI thread writes stereo float samples into the inactive slot and bumps an atomic serial;
// audio thread plays with smooth 2 ms cosine edges while host transport is stopped and
// automatically fades out whenever live transport resumes.
#pragma once

#include "PhraseCapture.h"

#include <hba/dsp/nonblocking.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace livecut {

class AuditionPlayer {
    struct Storage;

  public:
    static constexpr double kMaxSeconds = 12.0;
    static constexpr std::size_t kMaxFrames = 48000u * 12u;

    class Prepared {
      public:
        Prepared() = default;
        Prepared(Prepared&&) noexcept = default;
        Prepared& operator=(Prepared&&) noexcept = default;
        Prepared(const Prepared&) = delete;
        Prepared& operator=(const Prepared&) = delete;

      private:
        friend class AuditionPlayer;
        std::shared_ptr<Storage> storage;
    };

    static Prepared prepareStorage(double sampleRate, std::size_t capacityFrames = 0);
    Prepared installPrepared(Prepared prepared);
    void prepare(double sampleRate, std::size_t capacityFrames = 0);

    // UI thread: starts auditioning `phrase` (or toggles off if same id+isPin is already playing).
    bool play(const CapturedPhrase& phrase, std::uint64_t id, bool isPin);
    void stop();

    // Audio thread only: strictly lock-free and zero-allocation.
    void render(float* left, float* right, int numSamples, bool transportRunning) noexcept HBA_NONBLOCKING;

    // UI thread status reads (lock-free).
    bool isPlaying() const noexcept;
    std::uint64_t activeId() const noexcept;
    bool activeIsPin() const noexcept;
    float progress() const noexcept;

  private:
    mutable std::mutex preparationMutex;
    std::shared_ptr<Storage> storage;
    Storage* active = nullptr;
};

} // namespace livecut
