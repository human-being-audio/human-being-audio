// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Library.h"
#include <atomic>
#include <mutex>
#include <vector>

namespace kd {
// The sounds the player starred, by their audio's digest, so a star follows a sound into every map that holds it.
// They belong to the player, not a session: one list per maps folder, shared by every instance in the process and
// written off the message thread, whole, through a temporary file.
class Favourites final {
  public:
    static std::shared_ptr<Favourites> at(const juce::File& file);
    ~Favourites();
    Favourites(const Favourites&) = delete;
    Favourites& operator=(const Favourites&) = delete;

    bool has(const Digest& sound) const;
    void set(const Digest& sound, bool starred);
    // Counts every change, from this instance or another in the process.
    std::uint64_t revision() const { return changes.load(); }
    // True once the file holds every change made so far.
    bool saved() const { return written.load() == changes.load(); }
    juce::File file() const { return path; }

  private:
    explicit Favourites(juce::File file);
    struct Writer;
    const juce::File path;
    mutable std::mutex lock;
    std::vector<Digest> sorted;
    std::atomic<std::uint64_t> changes{}, written{};
    std::unique_ptr<Writer> writer;
};
} // namespace kd
