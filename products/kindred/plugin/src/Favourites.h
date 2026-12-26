// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Library.h"
#include <atomic>
#include <map>
#include <mutex>
#include <vector>

namespace kd {
// The sounds the player starred, by their audio's digest, so a star follows a sound into every map that holds it.
// They belong to the player, not a session: one list per maps folder, shared by every instance in the process. Other
// processes keep the same file, so a change is made to the list as the file has it then, off the message thread.
class Favourites final {
  public:
    static std::shared_ptr<Favourites> at(const juce::File& file);
    ~Favourites();
    Favourites(const Favourites&) = delete;
    Favourites& operator=(const Favourites&) = delete;

    bool has(const Digest& sound) const;
    void set(const Digest& sound, bool starred);
    // Counts every change, from any instance; one made in another process counts once a change here reads it.
    std::uint64_t revision() const { return changes.load(); }
    // True once the file holds every change made so far.
    bool saved() const;
    // False while the file is there but is not a list of stars: it is left as it is, and stars last until this closes.
    bool readable() const { return listed.load(); }
    juce::File file() const { return path; }

  private:
    explicit Favourites(juce::File file);
    // Makes the changes the file does not hold yet; those it could not make wait for the next call.
    void write();
    struct Writer;
    struct Change {
        bool starred = false;
        std::uint64_t revision = 0;
    };
    const juce::File path;
    mutable std::mutex lock;
    std::vector<Digest> sorted;
    std::map<Digest, Change> unsaved;
    std::atomic<std::uint64_t> changes{};
    std::atomic<bool> listed{true};
    std::unique_ptr<Writer> writer;
};
} // namespace kd
