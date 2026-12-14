// SPDX-License-Identifier: GPL-3.0-or-later
#include "AuditionPlayer.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <new>
#include <numbers>
#include <utility>

namespace livecut {

struct AuditionPlayer::Storage {
    static constexpr int kSlotCount = 3;
    enum class Cmd : std::uint32_t { none = 0, play = 1, stop = 2 };

    struct Slot {
        std::array<std::unique_ptr<float[]>, 2> audio;
        std::size_t capacity = 0;
        std::size_t length = 0;
        std::uint64_t id = 0;
        bool isPin = false;

        // Only the UI-owned slot can grow. The writer fills both channels before publishing it.
        bool reserve(std::size_t frames) {
            if (frames <= capacity)
                return true;
            try {
                audio = {std::make_unique_for_overwrite<float[]>(frames),
                         std::make_unique_for_overwrite<float[]>(frames)};
            } catch (const std::bad_alloc&) {
                return false;
            }
            capacity = frames;
            return true;
        }
    };

    double sampleRate = 48000.0;
    std::size_t capacity = 0;
    int fadeFrames = 96;
    std::array<Slot, kSlotCount> slots{};
    // Pre-allocated audio-thread-only crossfade/fade-out tail buffer.
    std::array<std::vector<float>, 2> outgoingTail;

    // UI-thread-only writer state (never acquired on audio thread).
    std::mutex uiMutex;
    int writeSlot = 0;

    // Lock-free triple-buffer mailbox: (cmd << 3) | (dirty << 2) | slotIdx.
    // `{writeSlot, mailbox & 3, audioSlot}` is always a permutation of `{0, 1, 2}`.
    std::atomic<std::uint32_t> mailbox{1u};

    // UI status published atomically from audio thread: 0 = idle, else (id << 1) | (isPin ? 1 : 0).
    std::atomic<std::uint64_t> playingTag{0};
    std::atomic<float> playingProgress{0.0f};

    // Audio-thread-only playback state.
    int audioSlot = 2;
    bool playing = false;
    std::size_t cursor = 0;
    int tailLength = 0;
    int tailPos = 0;

    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert(std::atomic<float>::is_always_lock_free);
};

namespace {

inline float slotEdgeEnvelope(std::size_t pos, std::size_t len, int fade) noexcept HBA_NONBLOCKING {
    float env = 1.0f;
    if (pos < static_cast<std::size_t>(fade)) {
        const float u = static_cast<float>(pos) / static_cast<float>(fade);
        env *= 0.5f - 0.5f * std::cos(std::numbers::pi_v<float> * u);
    }
    const std::size_t rem = len - 1u - pos;
    if (rem < static_cast<std::size_t>(fade)) {
        const float u = static_cast<float>(rem) / static_cast<float>(fade);
        env *= 0.5f - 0.5f * std::cos(std::numbers::pi_v<float> * u);
    }
    return env;
}

template <typename StorageT> void captureOutgoingTail(StorageT& s) noexcept HBA_NONBLOCKING {
    const int nMax = s.fadeFrames;
    if (nMax <= 0) {
        s.tailLength = s.tailPos = 0;
        return;
    }
    const bool hadTail = s.tailPos < s.tailLength;
    int newLen = 0;
    const auto& slot = s.slots[static_cast<std::size_t>(s.audioSlot)];
    const std::size_t len = slot.length;
    const int fade = len > 0 ? std::min<int>(s.fadeFrames, static_cast<int>(std::max<std::size_t>(1u, len / 4u))) : 1;
    const int slotRem = (s.playing && s.cursor < len)
                            ? static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(nMax), len - s.cursor))
                            : 0;
    const int oldRem = hadTail ? (s.tailLength - s.tailPos) : 0;
    newLen = std::max(slotRem, oldRem);
    if (newLen <= 0) {
        s.tailLength = s.tailPos = 0;
        return;
    }
    for (int k = 0; k < newLen; ++k) {
        float l = 0.0f;
        float r = 0.0f;
        if (k < oldRem) {
            const int oldIdx = s.tailPos + k;
            const float uOld = static_cast<float>(oldIdx + 1) / static_cast<float>(s.tailLength + 1);
            const float wOld = 0.5f + 0.5f * std::cos(std::numbers::pi_v<float> * uOld);
            l += wOld * s.outgoingTail[0][static_cast<std::size_t>(oldIdx)];
            r += wOld * s.outgoingTail[1][static_cast<std::size_t>(oldIdx)];
        }
        if (k < slotRem) {
            const std::size_t pos = s.cursor + static_cast<std::size_t>(k);
            const float env = slotEdgeEnvelope(pos, len, fade);
            l += env * slot.audio[0][pos];
            r += env * slot.audio[1][pos];
        }
        s.outgoingTail[0][static_cast<std::size_t>(k)] = l;
        s.outgoingTail[1][static_cast<std::size_t>(k)] = r;
    }
    s.tailLength = newLen;
    s.tailPos = 0;
}

} // namespace

AuditionPlayer::Prepared AuditionPlayer::prepareStorage(double sampleRate, std::size_t capacityFrames) {
    assert(std::isfinite(sampleRate) && sampleRate > 0.0);
    auto prepared = std::make_shared<Storage>();
    prepared->sampleRate = sampleRate;
    const std::size_t desired =
        capacityFrames != 0
            ? std::min(capacityFrames, kMaxFrames)
            : static_cast<std::size_t>(std::min(std::ceil(kMaxSeconds * sampleRate), static_cast<double>(kMaxFrames)));
    prepared->capacity = std::max<std::size_t>(desired, 64u);
    prepared->fadeFrames = std::max(1, static_cast<int>(std::lround(0.002 * sampleRate)));
    prepared->outgoingTail[0].assign(static_cast<std::size_t>(prepared->fadeFrames), 0.0f);
    prepared->outgoingTail[1].assign(static_cast<std::size_t>(prepared->fadeFrames), 0.0f);
    Prepared result;
    result.storage = std::move(prepared);
    return result;
}

AuditionPlayer::Prepared AuditionPlayer::installPrepared(Prepared prepared) {
    assert(prepared.storage != nullptr);
    const std::lock_guard lock(preparationMutex);
    storage.swap(prepared.storage);
    active = storage.get();
    return prepared;
}

void AuditionPlayer::prepare(double sampleRate, std::size_t capacityFrames) {
    auto retired = installPrepared(prepareStorage(sampleRate, capacityFrames));
    (void)retired;
}

bool AuditionPlayer::play(const CapturedPhrase& phrase, std::uint64_t id, bool isPin) {
    if (phrase.size() == 0 || phrase.channels[1].size() != phrase.size() || id == 0)
        return false;
    std::shared_ptr<Storage> dst;
    {
        const std::lock_guard lock(preparationMutex);
        dst = storage;
    }
    if (dst == nullptr)
        return false;

    const std::lock_guard uiLock(dst->uiMutex);
    auto& slot = dst->slots[static_cast<std::size_t>(dst->writeSlot)];
    const bool resample = phrase.sampleRate > 0.0 && std::abs(phrase.sampleRate - dst->sampleRate) > 1.0;
    const double ratio = resample ? phrase.sampleRate / dst->sampleRate : 1.0;
    if (!std::isfinite(ratio) || ratio <= 0.0)
        return false;
    const std::size_t count =
        resample ? static_cast<std::size_t>(std::clamp(std::floor(static_cast<double>(phrase.size()) / ratio), 1.0,
                                                       static_cast<double>(dst->capacity)))
                 : std::min(phrase.size(), dst->capacity);
    if (!slot.reserve(count))
        return false;
    if (resample) {
        const std::size_t srcLast = phrase.size() - 1u;
        for (std::size_t i = 0; i < count; ++i) {
            const double pos = static_cast<double>(i) * ratio;
            const std::size_t i0 = std::min(srcLast, static_cast<std::size_t>(pos));
            const std::size_t i1 = std::min(srcLast, i0 + 1u);
            const float f = static_cast<float>(pos - static_cast<double>(i0));
            slot.audio[0][i] = phrase.channels[0][i0] + f * (phrase.channels[0][i1] - phrase.channels[0][i0]);
            slot.audio[1][i] = phrase.channels[1][i0] + f * (phrase.channels[1][i1] - phrase.channels[1][i0]);
        }
    } else {
        std::copy_n(phrase.channels[0].data(), count, slot.audio[0].get());
        std::copy_n(phrase.channels[1].data(), count, slot.audio[1].get());
    }
    slot.length = count;
    slot.id = id;
    slot.isPin = isPin;

    const std::uint32_t next =
        (static_cast<std::uint32_t>(Storage::Cmd::play) << 3) | 4u | static_cast<std::uint32_t>(dst->writeSlot);
    const std::uint32_t prev = dst->mailbox.exchange(next, std::memory_order_acq_rel);
    dst->writeSlot = static_cast<int>(prev & 3u);
    return true;
}

void AuditionPlayer::stop() {
    std::shared_ptr<Storage> dst;
    {
        const std::lock_guard lock(preparationMutex);
        dst = storage;
    }
    if (dst == nullptr)
        return;
    const std::lock_guard uiLock(dst->uiMutex);
    const std::uint32_t next =
        (static_cast<std::uint32_t>(Storage::Cmd::stop) << 3) | 4u | static_cast<std::uint32_t>(dst->writeSlot);
    const std::uint32_t prev = dst->mailbox.exchange(next, std::memory_order_acq_rel);
    dst->writeSlot = static_cast<int>(prev & 3u);
}

void AuditionPlayer::render(float* left, float* right, int numSamples, bool transportRunning) noexcept HBA_NONBLOCKING {
    if (active == nullptr || numSamples <= 0)
        return;
    auto& s = *active;

    const std::uint32_t peek = s.mailbox.load(std::memory_order_acquire);
    const bool hasCmd = (peek & 4u) != 0u;
    if (transportRunning) {
        if (s.playing) {
            captureOutgoingTail(s);
            s.playing = false;
            s.playingProgress.store(0.0f, std::memory_order_relaxed);
            s.playingTag.store(0ull, std::memory_order_release);
        }
        if (hasCmd) {
            const std::uint32_t got =
                s.mailbox.exchange(static_cast<std::uint32_t>(s.audioSlot), std::memory_order_acq_rel);
            s.audioSlot = static_cast<int>(got & 3u);
        }
    } else if (hasCmd) {
        if (s.playing) {
            captureOutgoingTail(s);
            s.playing = false;
        }
        const std::uint32_t got =
            s.mailbox.exchange(static_cast<std::uint32_t>(s.audioSlot), std::memory_order_acq_rel);
        s.audioSlot = static_cast<int>(got & 3u);
        const auto cmd = static_cast<Storage::Cmd>(got >> 3);
        const auto& slot = s.slots[static_cast<std::size_t>(s.audioSlot)];
        if (cmd == Storage::Cmd::play && slot.length > 0 && slot.id != 0) {
            s.playing = true;
            s.cursor = 0;
            s.playingProgress.store(0.0f, std::memory_order_relaxed);
            s.playingTag.store((slot.id << 1) | (slot.isPin ? 1ull : 0ull), std::memory_order_release);
        } else {
            s.playing = false;
            s.playingProgress.store(0.0f, std::memory_order_relaxed);
            s.playingTag.store(0ull, std::memory_order_release);
        }
    }

    if (!s.playing && s.tailPos >= s.tailLength)
        return;

    const auto& slot = s.slots[static_cast<std::size_t>(s.audioSlot)];
    const std::size_t len = slot.length;
    const int fade = len > 0 ? std::min<int>(s.fadeFrames, static_cast<int>(std::max<std::size_t>(1u, len / 4u))) : 1;

    for (int i = 0; i < numSamples; ++i) {
        float l = 0.0f;
        float r = 0.0f;
        if (s.tailPos < s.tailLength) {
            const float u = static_cast<float>(s.tailPos + 1) / static_cast<float>(s.tailLength + 1);
            const float w = 0.5f + 0.5f * std::cos(std::numbers::pi_v<float> * u);
            l += w * s.outgoingTail[0][static_cast<std::size_t>(s.tailPos)];
            r += w * s.outgoingTail[1][static_cast<std::size_t>(s.tailPos)];
            ++s.tailPos;
            if (s.tailPos >= s.tailLength)
                s.tailLength = s.tailPos = 0;
        }
        if (s.playing) {
            if (s.cursor >= len) {
                s.playing = false;
                s.playingProgress.store(0.0f, std::memory_order_relaxed);
                s.playingTag.store(0ull, std::memory_order_release);
            } else {
                const float env = slotEdgeEnvelope(s.cursor, len, fade);
                l += env * slot.audio[0][s.cursor];
                r += env * slot.audio[1][s.cursor];
                ++s.cursor;
                if (s.cursor >= len) {
                    s.playing = false;
                    s.playingProgress.store(0.0f, std::memory_order_relaxed);
                    s.playingTag.store(0ull, std::memory_order_release);
                }
            }
        }
        if (left != nullptr)
            left[i] += right != nullptr ? l : 0.5f * (l + r);
        if (right != nullptr)
            right[i] += r;
        if (!s.playing && s.tailPos >= s.tailLength)
            return;
    }

    if (s.playing && len > 0)
        s.playingProgress.store(static_cast<float>(s.cursor) / static_cast<float>(len), std::memory_order_relaxed);
}

bool AuditionPlayer::isPlaying() const noexcept { return activeId() != 0; }

std::uint64_t AuditionPlayer::activeId() const noexcept {
    std::shared_ptr<Storage> src;
    {
        const std::lock_guard lock(preparationMutex);
        src = storage;
    }
    return src != nullptr ? (src->playingTag.load(std::memory_order_acquire) >> 1) : 0;
}

bool AuditionPlayer::activeIsPin() const noexcept {
    std::shared_ptr<Storage> src;
    {
        const std::lock_guard lock(preparationMutex);
        src = storage;
    }
    if (src == nullptr)
        return false;
    const std::uint64_t tag = src->playingTag.load(std::memory_order_acquire);
    return tag != 0 && (tag & 1ull) != 0ull;
}

float AuditionPlayer::progress() const noexcept {
    std::shared_ptr<Storage> src;
    {
        const std::lock_guard lock(preparationMutex);
        src = storage;
    }
    return src != nullptr ? src->playingProgress.load(std::memory_order_acquire) : 0.0f;
}

} // namespace livecut
