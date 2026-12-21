// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Score.h"
#include <hba/core/history.h>
#include <hba/core/drum_map.h>
#include <memory>
#include <mutex>

namespace afterbar {
namespace drums = hba::core::drums;

// Resolve output once per note on the publishing or file-writing thread. The score and its audition stay in GM.
template <class Emit> void outputNotes(const Clip& clip, const drums::Map& map, Emit emit) {
    std::array<int, 128> end{}, source{};
    for (auto n : clip.notes) {
        int out = map.output(n.pitch);
        if (out < 0)
            throw std::runtime_error("Open Custom keys and assign note " + std::to_string(n.pitch) + ".");
        if (end.at(size_t(out)) > n.tick)
            throw std::runtime_error("Overlapping hits " + std::to_string(source[size_t(out)]) + " and " +
                                     std::to_string(n.pitch) + " on output " + std::to_string(out) +
                                     ". Assign separate keys.");
        source[size_t(out)] = n.pitch;
        end[size_t(out)] = n.tick + n.length;
        n.pitch = out;
        emit(n);
    }
}
// MIDI entering a drum part is read through its kit, so the stored clip stays GM and plays back out on the keys it
// came in on. Two keys read as one hit share a note: a later onset ends the earlier one and a common onset keeps the
// louder. Returns the keys the kit does not name, which read as the GM hits of their own numbers.
std::vector<int> inputNotes(Clip& clip, const drums::Map& map);
using Source = std::shared_ptr<const Clip>;
// MIDI that has just entered a drum part with a kit, read one way, with the same notes read the other way kept for one
// click.
struct KitRead {
    std::string said, otherSaid, kit;
    Source other;
    bool asGm = false;
};
enum class Send { off, focus, all };
enum class Voice { poly, mono, drums };
inline constexpr int takeLimit = 32;
// Requested titles run to 30 characters and ideas to 160. A take keeps these limits when it is made, so a saved
// project always reopens.
inline constexpr size_t takeNameBytes = 256, takeIdeaBytes = 1024, takeKeyBytes = 48;
inline constexpr int legacy = -1, standalone = -2;
struct Take {
    Source clip;
    std::string name{}, idea{};
    double dollars = 0;
    int from = legacy;
    bool landing = false;
    // The key or mode the reply that wrote this take named for its music, empty when it named none.
    std::string key{};
    bool operator==(const Take&) const = default;
};
struct Lane {
    std::string name;
    int channel;
    Voice voice;
    Source a{}, b{};
    std::vector<Take> takes{};
    int pick = 0;
    bool mute = false, solo = false;
    // Whether a request carries this part: its chosen clip goes with the others', and a request for every part writes
    // it. What is heard is mute and solo's alone.
    bool included = true;
    int arpSource = -1;
    std::string character{};
    bool mixReference = false;
    int bendRange = 2;
    drums::Map kit{};
    drums::Map outputMap() const { return voice == Voice::drums ? kit : drums::Map{}; }
    void setVoice(Voice next) {
        voice = next;
        auto update = [drum = next == Voice::drums](Source& src) {
            if (!src || src->notes.empty() || src->drums == drum)
                return;
            auto changed = std::make_shared<Clip>(*src);
            changed->drums = drum;
            src = std::move(changed);
        };
        update(a);
        update(b);
        for (auto& take : takes)
            update(take.clip);
    }
    // Reads the MIDI that has just entered A or B through the kit of a drum part, and says how for the message. It is
    // read as GM instead where the file says it is GM: it sends GM System On, or every note is a GM drum and some
    // note is on a key the kit plays nothing on.
    KitRead readThroughKit(int slot, bool named = false, bool generalMidi = false);
    Source at(int index) const {
        if (index == 0)
            return a;
        if (index == 1)
            return b;
        return index >= 2 && index < int(takes.size()) + 2 ? takes[size_t(index - 2)].clip : nullptr;
    }
    Source selected() const { return at(pick); }
    void setSound(Source recording, SoundUse use);
    // The slot a take was written after, or standalone when that slot is empty. A take saved before this was kept
    // follows A and lands on B when there is one.
    int follows(int slot) const {
        if (slot < 2 || slot >= int(takes.size()) + 2)
            return standalone;
        const int from = takes[size_t(slot - 2)].from == legacy ? 0 : takes[size_t(slot - 2)].from;
        return from >= 0 && from < slot && at(from) ? from : standalone;
    }
    bool lands(int slot) const {
        if (slot < 2 || slot >= int(takes.size()) + 2)
            return false;
        const auto& t = takes[size_t(slot - 2)];
        return t.from == legacy ? bool(b) : t.landing;
    }
    // From the clip the line started with to the slot itself, each written after the one before. A landing is not
    // part of it.
    std::vector<int> chain(int slot) const {
        std::vector<int> path;
        for (int step = at(slot) ? slot : standalone; step != standalone; step = follows(step))
            path.insert(path.begin(), step);
        return path;
    }
    // What Play plays with the Chain scope, and what Join runs through: the chain, then its landing.
    std::vector<int> context(int slot) const {
        auto path = chain(slot);
        if (!path.empty() && lands(slot) && b)
            path.push_back(1);
        return path;
    }
    int predecessor() const { return pick < 2 ? pick : follows(pick); }
    void eraseTake() {
        takes.erase(takes.begin() + pick - 2);
        for (auto& t : takes) {
            if (t.from == pick) {
                t.from = standalone;
                t.landing = false;
            } else if (t.from > pick)
                --t.from;
        }
        pick = takes.empty() ? 0 : std::min(pick, int(takes.size()) + 1);
    }
    void add(Clip clip, std::string title, std::string idea = {}, double dollars = 0, int from = legacy,
             bool landing = false) {
        if (takes.size() >= takeLimit)
            throw std::runtime_error("This part has 32 takes. Save and clear one first.");
        if (title.size() > takeNameBytes || idea.size() > takeIdeaBytes)
            throw std::runtime_error("This take's name or idea is too long.");
        takes.push_back(
            {std::make_shared<const Clip>(std::move(clip)), std::move(title), std::move(idea), dollars, from, landing});
        pick = int(takes.size()) + 1;
    }
    bool operator==(const Lane&) const = default;
};
inline constexpr int variationCount = 3;
inline constexpr int variationBars = 8;
inline bool singleKey(const Clip& c) {
    return !c.drums && !c.notes.empty() &&
           std::all_of(c.notes.begin(), c.notes.end(), [&](auto n) { return n.pitch == c.notes.front().pitch; });
}
bool samePerformance(const Clip&, const Clip&);
Clip pickBars(const Lane&, const std::vector<int>& slots);
inline constexpr int projectMiB = 640;
struct Song {
    size_t encodedBound() const;
    void checkSize() const;
    std::vector<Lane> lanes{
        {"Drums", 10, Voice::drums}, {"Bass", 1, Voice::mono}, {"Chords", 2, Voice::poly}, {"Lead", 3, Voice::mono}};
    int count() const { return int(lanes.size()); }
    // The channel a part of this voice takes when it is new: drums the drum channel while it is free, any other voice
    // the first free channel that is not. skip: a part whose own channel does not count as taken.
    int channelFor(Voice voice, int skip = -1) const {
        auto free = [&](int id) {
            for (int i = 0; i < count(); ++i)
                if (i != skip && lanes[size_t(i)].channel == id)
                    return false;
            return true;
        };
        int channel = 1;
        while (channel <= 16 && (channel == 10 || !free(channel)))
            ++channel;
        return channel > 16 || (voice == Voice::drums && free(10)) ? 10 : channel;
    }
    void addPart(std::string name, Voice voice, int arp = -1) {
        if (count() >= maxLanes)
            throw std::runtime_error("All 16 MIDI channels are in use.");
        if (arp >= count() || arp < -1 || name.empty() || name.size() > 100)
            throw std::runtime_error("Check the part name and chord source.");
        const int channel = channelFor(voice);
        auto& l = lanes.emplace_back(Lane{std::move(name), channel, voice});
        l.arpSource = arp;
    }
    void removePart(int index) {
        if (count() <= 1 || index < 0 || index >= count())
            throw std::runtime_error("Keep at least one part.");
        lanes.erase(lanes.begin() + index);
        for (auto& l : lanes) {
            if (l.arpSource == index)
                l.arpSource = -1;
            else if (l.arpSource > index)
                --l.arpSource;
        }
        focus = std::min(focus - (focus > index), count() - 1);
    }
    Send send = Send::off;
    int focus = 1;
    Grid grid{120, 4, 4};
    Mode mode = Mode::continuation;
    int bars = 4;
    std::string brief, receipt;
    auto& lane() { return lanes.at(size_t(focus)); }
    const auto& lane() const { return lanes.at(size_t(focus)); }
    bool audible(int index) const {
        const auto& l = lanes.at(size_t(index));
        return !l.mute && (l.solo || std::none_of(lanes.begin(), lanes.end(), [](auto& item) { return item.solo; }));
    }
    bool operator==(const Song&) const = default;
};

enum class Arp { up, down, bounce };
Clip arpeggiate(const Clip&, Arp, int step);

enum class Listen { clip, context, mix, song };
struct Segment {
    Source clip;
    int offset;
    int lane;
    int slot;
};
using Timeline = std::vector<Segment>;
Timeline timeline(const Song&, Listen);
Song exampleSong();
class Book {
    mutable std::mutex mutex;
    hba::core::History<Song, 32> history;
    Song song;

  public:
    Song get() const {
        std::lock_guard lock(mutex);
        return song;
    }
    void push(Song value, int tag = 0, std::int64_t ms = 0) {
        std::lock_guard lock(mutex);
        if (value == song)
            return;
        if (tag)
            history.pushCoalesced(song, std::uint64_t(tag), ms);
        else
            history.push(song);
        song = std::move(value);
    }
    void select(int lane, int slot) {
        std::lock_guard lock(mutex);
        song.lanes.at(size_t(lane)).pick = slot;
        song.focus = lane;
    }
    void restore(Song value) {
        std::lock_guard lock(mutex);
        history.clearHistory();
        song = std::move(value);
    }
    void undo() {
        std::lock_guard lock(mutex);
        if (auto s = history.undo(song))
            song = std::move(*s);
    }
    void redo() {
        std::lock_guard lock(mutex);
        if (auto s = history.redo(song))
            song = std::move(*s);
    }
    bool canUndo() const {
        std::lock_guard lock(mutex);
        return history.canUndo();
    }
    bool canRedo() const {
        std::lock_guard lock(mutex);
        return history.canRedo();
    }
};
using Bytes = std::vector<std::uint8_t>;
Bytes saveSong(const Song&, const ClickSettings* app = nullptr, float audition = 1.f);
Song readSong(std::span<const std::uint8_t>, ClickSettings* app = nullptr, float* audition = nullptr);
struct TrackFile {
    Source clip;
    int channel;
    std::string name;
    // The file sends GM System On.
    bool generalMidi = false;
};
Bytes laneMidi(const Lane&, const Clip&);
Bytes bandMidi(const Song&, bool full = false);
std::vector<TrackFile> splitMidi(std::span<const std::uint8_t>, Grid);
} // namespace afterbar
