// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Library.h"
#include <hba/host/audio_file_loader.h>
#include <algorithm>
#include <functional>
#include <future>
#include <list>
#include <mutex>
#include <utility>

namespace kd::preview {
using Id = std::size_t;
using Audio = hba::host::LoadedAudio;

struct Changed : std::runtime_error {
    using std::runtime_error::runtime_error;
};

inline Audio read(const Sound& sound) {
    // A full-length preview's key covers the whole file. Never fetch the tail just to audition the start.
    const auto& clip = sound.clip;
    const bool nearLimit = clip.frames >= (clip.rate - .5) * kPreviewSeconds;
    const bool unchanged = nearLimit && current(sound);
    auto file = hba::host::loadAudioFile(sound.path, {.maxSeconds = kPreviewSeconds});
    if (!file.ok())
        throw std::runtime_error(file.error);
    const bool whole = static_cast<double>(file.audio.frames()) < file.audio.sampleRate * kPreviewSeconds;
    if (whole ? audioDigest(file.audio) != clip.digest : !unchanged || !current(sound))
        throw Changed((sound.title + " changed. Restore the original or replace it.").toStdString());
    return std::move(file.audio);
}

// Only workers touch this cache. The active pads hold their own references outside the LRU.
using Decoded = std::shared_ptr<const Audio>;
class Previews {
    struct Item {
        Digest key;
        Decoded audio;
    };
    std::mutex mutex;
    std::list<Item> items, speculative;
    Id used{}, pendingBytes{}, predicted{}, promoted{}, joined{};
    struct Read {
        Digest key;
        juce::File path;
        std::shared_future<Decoded> result;
    };
    std::list<Read> pending;
    std::function<Audio(const Sound&)> decode;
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

    void speculate(const Digest& key, const Decoded& audio) {
        const auto n = bytes(*audio);
        if (cached(key) || n > reserve)
            return;
        while (!speculative.empty() && (full(n) || pendingBytes + n > 8 * 1024 * 1024 || speculative.size() >= 16))
            dropPrediction();
        if (!full(n)) {
            speculative.push_front({key, audio});
            pendingBytes += n;
            used += n;
            ++predicted;
        }
    }
    Decoded retain(const Digest& key, const Decoded& audio) {
        if (auto hit = find(key))
            return hit;
        if (const auto n = bytes(*audio); n <= limit - reserve) {
            items.push_front({key, audio});
            used += n;
            trimDemand();
        }
        return audio;
    }

  public:
    explicit Previews(std::function<Audio(const Sound&)> reader = read) : decode(std::move(reader)) {}
    PreviewStats stats() {
        const std::lock_guard guard(mutex);
        return {predicted, promoted, pendingBytes, used, joined};
    }
    void remember(const Sound& s, Audio audio) {
        auto saved = std::make_shared<Audio>(std::move(audio));
        const std::lock_guard guard(mutex);
        retain(s.clip.digest, saved);
    }
    void predict(const Sound& s, const Cancel& cancel) { get(s, cancel); }
    Decoded get(const Sound& s, const Cancel& prediction = {}) {
        const auto& key = s.clip.digest;
        std::unique_lock lock(mutex);
        if (prediction) {
            if (prediction() || cached(key))
                return {};
        } else if (auto hit = find(key))
            return hit;
        // An offline path must never hold up an identical sample on a different volume.
        for (const auto& other : pending) {
            if (other.key != key || other.path != s.path)
                continue;
            if (prediction)
                return {};
            auto result = other.result;
            ++joined;
            lock.unlock();
            const auto audio = result.get();
            lock.lock();
            return retain(key, audio);
        }
        std::packaged_task<Decoded()> task([&] { return std::make_shared<Audio>(decode(s)); });
        const auto result = task.get_future().share();
        const auto ticket = pending.insert(pending.end(), {key, s.path, result});
        lock.unlock();
        task();
        lock.lock();
        pending.erase(ticket);
        const auto audio = result.get();
        if (!prediction)
            return retain(key, audio);
        speculate(key, audio);
        return {};
    }
};

} // namespace kd::preview
