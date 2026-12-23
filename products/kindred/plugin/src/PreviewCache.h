// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Library.h"
#include <hba/host/audio_file_loader.h>
#include <algorithm>
#include <future>
#include <list>
#include <mutex>
#include <utility>

namespace kd::preview {
using Id = std::size_t;
using Audio = hba::host::LoadedAudio;

inline Audio read(const Sound& sound) {
    if (!current(sound))
        throw std::runtime_error((sound.title + " changed or moved. Choose Map again in Maps.").toStdString());
    auto file = hba::host::loadAudioFile(sound.path, {.maxSeconds = kPreviewSeconds});
    if (!file.ok())
        throw std::runtime_error(file.error);
    if (!current(sound))
        throw std::runtime_error("The sample changed while loading. Choose Map again in Maps.");
    return std::move(file.audio);
}

// Decoded source frames are independent of both the device rate and the
// map. Keep the six active pads alive separately from this evictable LRU.
// Only workers call get(). Never hold the cache lock during share I/O.
using Decoded = std::shared_ptr<const Audio>;
class Previews {
    struct Item {
        Digest key;
        Decoded audio;
    };
    std::mutex mutex;
    std::list<Item> items, speculative;
    Id used{}, pendingBytes{}, predicted{}, promoted{}, joined{};
    Digest loading{};
    juce::File path;
    std::shared_future<Decoded> inFlight;
    // Reserve one maximum prediction even if the demand LRU is full.
    static constexpr Id limit = 64 * 1024 * 1024, reserve = 2 * 1024 * 1024;
    static Id bytes(const Audio& a) { return a.frames() * 2 * sizeof(float); }
    static auto lookup(std::list<Item>& list, const Digest& key) {
        return std::find_if(list.begin(), list.end(), [&](const auto& item) { return item.key == key; });
    }
    Decoded find(const Digest& key) {
        if (auto it = lookup(items, key); it != items.end()) {
            items.splice(items.begin(), items, it);
        } else {
            auto warm = lookup(speculative, key);
            if (warm == speculative.end())
                return {};
            pendingBytes -= bytes(*warm->audio);
            ++promoted;
            items.splice(items.begin(), speculative, warm);
            trimDemand();
        }
        return items.front().audio;
    }
    void dropPrediction() {
        pendingBytes -= bytes(*speculative.back().audio);
        used -= bytes(*speculative.back().audio);
        speculative.pop_back();
    }
    void trimDemand() {
        while (used - pendingBytes > limit - reserve || items.size() > 511) {
            used -= bytes(*items.back().audio);
            items.pop_back();
        }
        while (used > limit || items.size() + speculative.size() > 512)
            dropPrediction();
    }
    bool full(Id n) const { return used + n > limit || items.size() + speculative.size() >= 512; }
    bool cached(const Digest& key) {
        return lookup(items, key) != items.end() || lookup(speculative, key) != speculative.end();
    }

  public:
    PreviewStats stats() {
        const std::lock_guard guard(mutex);
        return {predicted, promoted, pendingBytes, used, joined};
    }
    // Speculation borrows only spare capacity. A miss, a cancellation or a
    // changed file has no effect on the current audition, bank or kit.
    void predict(const Sound& s, const Cancel& cancel) {
        std::packaged_task<Decoded()> task([&] { return std::make_shared<Audio>(read(s)); });
        {
            const std::lock_guard guard(mutex);
            if (cancel() || cached(s.clip.digest))
                return;
            loading = s.clip.digest;
            path = s.path;
            inFlight = task.get_future().share();
        }
        task();
        const std::lock_guard guard(mutex);
        // Clear the ticket even if decoding failed. LatestRender discards
        // speculative failures, an explicit listener gets its own error.
        auto result = std::exchange(inFlight, {});
        const auto audio = result.get();
        const auto n = bytes(*audio);
        // A press cancels any queued hover. Keep a read already completed
        // through that handoff, even if the player has yet to take the lock.
        if (cached(s.clip.digest) || n > reserve)
            return;
        while (!speculative.empty() && (full(n) || pendingBytes + n > 8 * 1024 * 1024 || speculative.size() >= 16))
            dropPrediction();
        if (full(n))
            return;
        speculative.push_front({s.clip.digest, audio});
        pendingBytes += n;
        used += n;
        ++predicted;
    }
    Decoded get(const Sound& s) {
        std::shared_future<Decoded> pending;
        {
            const std::lock_guard guard(mutex);
            if (auto hit = find(s.clip.digest))
                return hit;
            if (inFlight.valid() && loading == s.clip.digest && path == s.path) {
                pending = inFlight;
                ++joined;
            }
        }
        // Demand workers join only a read of this exact waveform. No lock
        // during the wait and no unrelated file can delay a request.
        auto audio = pending.valid() ? pending.get() : std::make_shared<Audio>(read(s));
        const auto n = bytes(*audio);
        if (n > limit - reserve)
            return audio;
        const std::lock_guard guard(mutex);
        if (auto hit = find(s.clip.digest))
            return hit;
        items.push_front({s.clip.digest, audio});
        used += n;
        trimDemand();
        return audio;
    }
};

} // namespace kd::preview
