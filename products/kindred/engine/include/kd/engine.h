// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <hba/dsp/nonblocking.h>

#include <cstdint>
#include <memory>
#include <span>

namespace kd {

inline constexpr int kBankSize = 9;

struct Audition {
    std::span<const float> left, right;
    double sourceRate = 0;
    float gain = 1.0f;
};

struct Playback {
    std::uint64_t token = 0;
    float position = 0; // Fraction of the clip rendered.
    bool playing = false;
    int slot = -1; // -1 for an individual audition. Bank voices report their generation as token.
};

class Engine {
  public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // Host lifecycle, serialized with process. A rate change requires a fresh decode.
    void prepare(double sampleRate);
    void suspend() noexcept HBA_NONBLOCKING;
    void reset() noexcept HBA_NONBLOCKING;

    // Reserve before decoding. A new selection invalidates the previous sample and its pending work.
    [[nodiscard]] std::uint64_t request() noexcept HBA_NONBLOCKING;

    // One serialized solo worker. Empty right duplicates left. False means stale ticket or invalid audio.
    [[nodiscard]] bool publish(std::uint64_t token, std::span<const float> left, std::span<const float> right,
                               double sourceRate, float gain = 1.0f);

    // Pin at 0 and neighbours at 1..8. One separate worker prepares the whole bank before making it playable.
    // Leave missing entries empty. Publication is silent. A new generation invalidates older triggers.
    [[nodiscard]] std::uint64_t requestBank() noexcept HBA_NONBLOCKING;
    [[nodiscard]] bool publishBank(std::uint64_t generation, std::span<const Audition> clips);
    [[nodiscard]] std::uint64_t bankGeneration() const noexcept HBA_NONBLOCKING;
    [[nodiscard]] bool triggerSlot(std::uint64_t generation, int slot, bool midi = false) noexcept HBA_NONBLOCKING;

    // Any thread. Stop cancels pending work but keeps the accepted clip. Clear also forgets that clip.
    void stop() noexcept HBA_NONBLOCKING;
    void clear() noexcept HBA_NONBLOCKING;
    void retrigger() noexcept HBA_NONBLOCKING;

    void begin(bool offline) noexcept HBA_NONBLOCKING;
    void process(float* outL, float* outR, int numSamples, float volume) noexcept HBA_NONBLOCKING;
    [[nodiscard]] Playback playback() const noexcept HBA_NONBLOCKING;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace kd
