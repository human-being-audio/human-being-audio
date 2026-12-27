// SPDX-License-Identifier: GPL-3.0-or-later
#include "RollingBarCapture.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <numbers>
#include <utility>

namespace livecut {

struct RollingBarCapture::Storage {
    struct Slot {
        std::atomic<std::uint32_t> seq{0}; // even = stable, odd = writer mutating
        std::uint64_t serial = 0;
        std::uint64_t startFrame = 0;
        std::uint32_t frameCount = 0;
        std::int64_t hostBar = 0;
        std::uint64_t take = 0;
        double bpm = 120.0;
        float beatsPerBar = 4.0f;
        std::uint8_t procedure = 0;
        std::uint16_t seed = 1;
        bool complete = false;
        bool recording = false;
        bool spectralWarmup = false;
        std::array<float, lc::kBarPeakBins> peaks{};
        static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
    };

    double sampleRate = 48000.0;
    std::size_t capacity = 0;
    std::size_t overwriteMargin = kOverwriteMargin;
    std::array<std::vector<float>, 2> audio;
    std::atomic<std::uint64_t> writePos{0};
    std::array<Slot, lc::kBarHistorySlots> slots{};

    // Audio-thread-only active bar state.
    bool recording = false;
    bool startedOnBarLine = false;
    std::uint64_t take = 0;
    bool barPublished = false;
    bool currentWarmup = false;
    int currentSlot = 0;
    std::uint64_t barStartFrame = 0;
    std::uint32_t barWritten = 0;
    bool barCut = false; // longer than one bar may be: what is kept lacks its end
    std::int64_t barHostIndex = 0;
    double barBpm = 120.0;
    double barBeatsPerBar = 4.0;
    double expectedBarFrames = 96000.0;
    std::uint8_t barProcedure = 0;
    std::uint16_t barSeed = 1;
    // Latest host/engine metadata used when push() begins recording mid-bar before beginBar().
    std::int64_t fallbackHostBar = 0;
    double fallbackBpm = 120.0;
    double fallbackBeatsPerBar = 4.0;
    std::uint8_t fallbackProcedure = 0;
    std::uint16_t fallbackSeed = 1;
    double duration = 0, lastStep = 0;
    std::array<float, lc::kBarPeakBins> currentPeaks{};
    std::uint32_t framesSincePublish = 0;
    std::atomic<bool> anyCaptured{false};

    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    static_assert(std::atomic<bool>::is_always_lock_free);
};

namespace {

void applyEdgeDeclick(CapturedPhrase& phrase) {
    const std::size_t n = phrase.size();
    if (n < 8 || !(phrase.sampleRate > 0.0))
        return;
    const std::size_t fade = std::min<std::size_t>(
        n / 4, std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(0.001 * phrase.sampleRate))));
    const float startPeak = std::max(std::abs(phrase.channels[0][0]), std::abs(phrase.channels[1][0]));
    if (startPeak > 0.001f) {
        for (std::size_t i = 0; i < fade; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(fade);
            const float w = 0.5f - 0.5f * std::cos(std::numbers::pi_v<float> * u);
            phrase.channels[0][i] *= w;
            phrase.channels[1][i] *= w;
        }
    }
    const float endPeak = std::max(std::abs(phrase.channels[0][n - 1]), std::abs(phrase.channels[1][n - 1]));
    if (endPeak > 0.001f) {
        for (std::size_t i = 0; i < fade; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(fade);
            const float w = 0.5f - 0.5f * std::cos(std::numbers::pi_v<float> * u);
            const std::size_t idx = n - 1 - i;
            phrase.channels[0][idx] *= w;
            phrase.channels[1][idx] *= w;
        }
    }
}

struct ReadSlot {
    std::uint64_t serial = 0;
    std::uint64_t startFrame = 0;
    std::uint32_t frameCount = 0;
    std::int64_t hostBar = 0;
    std::uint64_t take = 0;
    double bpm = 120.0;
    float beatsPerBar = 4.0f;
    std::uint8_t procedure = 0;
    std::uint16_t seed = 1;
    bool complete = false;
    bool recording = false;
    bool spectralWarmup = false;
    std::array<float, lc::kBarPeakBins> peaks{};
};

template <typename SlotT> bool readSlotConsistent(const SlotT& slot, ReadSlot& out) noexcept {
    for (int tries = 0; tries < 6; ++tries) {
        const std::uint32_t s1 = slot.seq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u)
            continue;
        out.serial = slot.serial;
        out.startFrame = slot.startFrame;
        out.frameCount = slot.frameCount;
        out.hostBar = slot.hostBar;
        out.take = slot.take;
        out.bpm = slot.bpm;
        out.beatsPerBar = slot.beatsPerBar;
        out.procedure = slot.procedure;
        out.seed = slot.seed;
        out.complete = slot.complete;
        out.recording = slot.recording;
        out.spectralWarmup = slot.spectralWarmup;
        out.peaks = slot.peaks;
        std::atomic_thread_fence(std::memory_order_acquire);
        const std::uint32_t s2 = slot.seq.load(std::memory_order_acquire);
        if (s1 == s2)
            return out.serial != 0 && out.frameCount > 0;
    }
    return false;
}

bool rangeIntact(std::uint64_t writePos, std::uint64_t startFrame, std::uint64_t frameCount, std::size_t capacity,
                 std::size_t margin) noexcept {
    if (frameCount == 0 || frameCount > capacity || writePos < startFrame + frameCount)
        return false;
    const std::uint64_t age = writePos - startFrame;
    const std::uint64_t safeCap = capacity > margin ? static_cast<std::uint64_t>(capacity - margin) : capacity;
    return age <= safeCap;
}

} // namespace

RollingBarCapture::Prepared RollingBarCapture::prepareStorage(double sampleRate, std::size_t capacityFrames) {
    assert(std::isfinite(sampleRate) && sampleRate > 0.0);
    auto prepared = std::make_shared<Storage>();
    prepared->sampleRate = sampleRate;
    const std::size_t desired = capacityFrames != 0
                                    ? std::min(capacityFrames, kMaxBufferFrames)
                                    : static_cast<std::size_t>(std::min(std::ceil(kTargetSeconds * sampleRate),
                                                                        static_cast<double>(kMaxBufferFrames)));
    prepared->capacity = std::max<std::size_t>(desired, 64u);
    prepared->overwriteMargin = std::min<std::size_t>(kOverwriteMargin, prepared->capacity / 8u);
    prepared->expectedBarFrames = std::max(1.0, 4.0 * 60.0 / 120.0 * sampleRate);
    prepared->audio[0].assign(prepared->capacity, 0.0f);
    prepared->audio[1].assign(prepared->capacity, 0.0f);
    Prepared result;
    result.storage = std::move(prepared);
    return result;
}

RollingBarCapture::Prepared RollingBarCapture::installPrepared(Prepared prepared) {
    assert(prepared.storage != nullptr);
    const std::lock_guard lock(preparationMutex);
    storage.swap(prepared.storage);
    active = storage.get();
    revisionCounter.fetch_add(1, std::memory_order_release);
    return prepared;
}

void RollingBarCapture::prepare(double sampleRate, std::size_t capacityFrames) {
    auto retired = installPrepared(prepareStorage(sampleRate, capacityFrames));
    (void)retired;
}

void RollingBarCapture::publishLiveRecording() noexcept HBA_NONBLOCKING {
    if (active == nullptr || !active->recording || active->barWritten == 0)
        return;
    auto& s = *active;
    auto& slot = s.slots[static_cast<std::size_t>(s.currentSlot)];
    const std::uint32_t before = slot.seq.load(std::memory_order_relaxed);
    slot.seq.store(before + 1u, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    slot.serial = serialCounter.load(std::memory_order_relaxed);
    slot.startFrame = s.barStartFrame;
    slot.frameCount = s.barWritten;
    slot.hostBar = s.barHostIndex;
    slot.take = s.take;
    slot.bpm = s.barBpm;
    slot.beatsPerBar = static_cast<float>(s.barBeatsPerBar);
    slot.procedure = s.barProcedure;
    slot.seed = s.barSeed;
    slot.complete = false;
    slot.recording = true;
    slot.spectralWarmup = s.currentWarmup;
    slot.peaks = s.currentPeaks;
    slot.seq.store(before + 2u, std::memory_order_release);
    s.barPublished = true;
    s.framesSincePublish = 0;
    revisionCounter.fetch_add(1, std::memory_order_release);
}

void RollingBarCapture::commitCurrentBar(bool completeBar) noexcept HBA_NONBLOCKING {
    if (active == nullptr || !active->recording)
        return;
    auto& s = *active;
    s.recording = false;
    const double oneBeatFrames = s.expectedBarFrames / std::max(1.0, s.barBeatsPerBar);
    completeBar |= s.lastStep > 0 && std::abs(s.duration - s.barBeatsPerBar) <= s.lastStep * 1.00001;
    const bool keep = completeBar ? (s.barWritten > 0) : (static_cast<double>(s.barWritten) >= oneBeatFrames);
    auto& slot = s.slots[static_cast<std::size_t>(s.currentSlot)];
    if (keep) {
        const std::uint32_t before = slot.seq.load(std::memory_order_relaxed);
        slot.seq.store(before + 1u, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        slot.serial = serialCounter.fetch_add(1u, std::memory_order_relaxed);
        slot.startFrame = s.barStartFrame;
        slot.frameCount = s.barWritten;
        slot.hostBar = s.barHostIndex;
        slot.take = s.take;
        slot.bpm = s.barBpm;
        slot.beatsPerBar = static_cast<float>(s.barBeatsPerBar);
        slot.procedure = s.barProcedure;
        slot.seed = s.barSeed;
        slot.complete = completeBar && s.startedOnBarLine && !s.barCut;
        slot.recording = false;
        slot.spectralWarmup = s.currentWarmup;
        slot.peaks = s.currentPeaks;
        slot.seq.store(before + 2u, std::memory_order_release);
        s.currentSlot = (s.currentSlot + 1) % lc::kBarHistorySlots;
        s.anyCaptured.store(true, std::memory_order_release);
    } else if (s.barPublished) {
        // Clear only when this tiny fragment already overwrote the slot during live publishing;
        // otherwise preserve the older completed bar still sitting in `slots[currentSlot]`.
        const std::uint32_t before = slot.seq.load(std::memory_order_relaxed);
        slot.seq.store(before + 1u, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        slot.serial = 0;
        slot.frameCount = 0;
        slot.recording = false;
        slot.complete = false;
        slot.seq.store(before + 2u, std::memory_order_release);
    }
    s.barPublished = false;
    s.duration = s.lastStep = 0;
    s.barWritten = 0;
    s.barCut = false;
    revisionCounter.fetch_add(1, std::memory_order_release);
}

void RollingBarCapture::beginBar(std::int64_t hostBar, double bpm, double beatsPerBar, std::uint8_t procedure,
                                 std::uint16_t seed) noexcept HBA_NONBLOCKING {
    if (active == nullptr)
        return;
    auto& s = *active;
    if (s.recording)
        commitCurrentBar(true);
    const double safeBpm = (std::isfinite(bpm) && bpm > 10.0) ? bpm : 120.0;
    const double safeBeats = (std::isfinite(beatsPerBar) && beatsPerBar > 0.0) ? beatsPerBar : 4.0;
    s.recording = true;
    s.startedOnBarLine = true;
    s.barPublished = false;
    s.currentWarmup = false;
    s.barStartFrame = s.writePos.load(std::memory_order_relaxed);
    s.duration = s.lastStep = 0;
    s.barWritten = 0;
    s.barCut = false;
    s.barHostIndex = hostBar;
    s.barBpm = safeBpm;
    s.barBeatsPerBar = safeBeats;
    s.expectedBarFrames = std::max(1.0, safeBeats * 60.0 / safeBpm * s.sampleRate);
    s.barProcedure = procedure;
    s.barSeed = seed;
    s.fallbackHostBar = hostBar;
    s.fallbackBpm = safeBpm;
    s.fallbackBeatsPerBar = safeBeats;
    s.fallbackProcedure = procedure;
    s.fallbackSeed = seed;
    for (auto& x : s.currentPeaks)
        x = 0.0f;
    s.framesSincePublish = 0;
}

void RollingBarCapture::setFallbackMeta(std::int64_t hostBar, double bpm, double beatsPerBar, std::uint8_t procedure,
                                        std::uint16_t seed) noexcept HBA_NONBLOCKING {
    if (active == nullptr)
        return;
    auto& s = *active;
    s.fallbackHostBar = hostBar;
    s.fallbackBpm = (std::isfinite(bpm) && bpm > 10.0) ? bpm : 120.0;
    s.fallbackBeatsPerBar = (std::isfinite(beatsPerBar) && beatsPerBar > 0.0) ? beatsPerBar : 4.0;
    s.fallbackProcedure = procedure;
    s.fallbackSeed = seed;
}

void RollingBarCapture::updateLiveMeta(std::uint8_t procedure, std::uint16_t seed) noexcept HBA_NONBLOCKING {
    if (active == nullptr)
        return;
    active->fallbackProcedure = procedure;
    active->fallbackSeed = seed;
    if (!active->recording)
        return;
    active->barProcedure = procedure;
    active->barSeed = seed;
}

void RollingBarCapture::push(float left, float right, bool spectralWarmup, double step) noexcept HBA_NONBLOCKING {
    if (active == nullptr)
        return;
    auto& s = *active;
    if (!s.recording) {
        s.recording = true;
        s.startedOnBarLine = false;
        s.barPublished = false;
        s.currentWarmup = false;
        s.barStartFrame = s.writePos.load(std::memory_order_relaxed);
        s.duration = s.lastStep = 0;
        s.barWritten = 0;
        s.barCut = false;
        s.barHostIndex = s.fallbackHostBar;
        s.barBpm = s.fallbackBpm;
        s.barBeatsPerBar = s.fallbackBeatsPerBar;
        s.expectedBarFrames = std::max(1.0, s.barBeatsPerBar * 60.0 / s.barBpm * s.sampleRate);
        s.barProcedure = s.fallbackProcedure;
        s.barSeed = s.fallbackSeed;
        for (auto& x : s.currentPeaks)
            x = 0.0f;
        s.framesSincePublish = 0;
    }
    // Cap any single bar to half the ring capacity so one stuck transport never overwrites its own start.
    const std::uint32_t maxSingleBar = static_cast<std::uint32_t>(std::max<std::size_t>(1u, s.capacity / 2u));
    if (s.barWritten >= maxSingleBar) {
        s.barCut = true;
        return;
    }
    const std::uint64_t pos = s.writePos.load(std::memory_order_relaxed);
    const std::size_t idx = static_cast<std::size_t>(pos % s.capacity);
    s.audio[0][idx] = left;
    s.audio[1][idx] = right;
    s.writePos.store(pos + 1u, std::memory_order_release);
    s.currentWarmup |= spectralWarmup;
    const int bin = std::clamp(static_cast<int>(static_cast<double>(s.barWritten) *
                                                static_cast<double>(lc::kBarPeakBins) / s.expectedBarFrames),
                               0, lc::kBarPeakBins - 1);
    const float peak = std::max(std::abs(left), std::abs(right));
    if (peak > s.currentPeaks[static_cast<std::size_t>(bin)])
        s.currentPeaks[static_cast<std::size_t>(bin)] = peak;
    ++s.barWritten;
    if (!(step > 0.0))
        step = s.barBeatsPerBar / s.expectedBarFrames;
    s.duration += step;
    s.lastStep = step;
    if (++s.framesSincePublish >= 1024u)
        publishLiveRecording();
}

void RollingBarCapture::transportStopped() noexcept HBA_NONBLOCKING {
    if (active == nullptr || !active->recording)
        return;
    // Retain partial bar if >= 1 beat; NEVER erase previously completed bars!
    commitCurrentBar(false);
    ++active->take;
}

void RollingBarCapture::discontinuity() noexcept HBA_NONBLOCKING {
    if (active == nullptr || !active->recording)
        return;
    commitCurrentBar(false);
    ++active->take;
}

std::uint64_t RollingBarCapture::revision() const noexcept { return revisionCounter.load(std::memory_order_acquire); }

bool RollingBarCapture::hasAnyBar() const noexcept {
    std::shared_ptr<Storage> src;
    {
        const std::lock_guard lock(preparationMutex);
        src = storage;
    }
    return src != nullptr && src->anyCaptured.load(std::memory_order_acquire);
}

std::vector<lc::BarSummary> RollingBarCapture::snapshotBars() const {
    std::shared_ptr<Storage> src;
    {
        const std::lock_guard lock(preparationMutex);
        src = storage;
    }
    if (src == nullptr)
        return {};
    // Scan slots BEFORE reading writePos so bars published mid-scan satisfy startFrame + frameCount <= wp.
    std::vector<ReadSlot> scanned;
    scanned.reserve(lc::kBarHistorySlots);
    for (int i = 0; i < lc::kBarHistorySlots; ++i) {
        ReadSlot r;
        if (readSlotConsistent(src->slots[static_cast<std::size_t>(i)], r))
            scanned.push_back(r);
    }
    const std::uint64_t wp = src->writePos.load(std::memory_order_acquire);
    std::vector<ReadSlot> valid;
    valid.reserve(scanned.size());
    for (const auto& r : scanned) {
        if (rangeIntact(wp, r.startFrame, r.frameCount, src->capacity, src->overwriteMargin))
            valid.push_back(r);
    }
    std::sort(valid.begin(), valid.end(), [](const ReadSlot& a, const ReadSlot& b) { return a.serial < b.serial; });
    std::vector<lc::BarSummary> out;
    out.reserve(valid.size());
    for (const auto& r : valid) {
        lc::BarSummary s;
        s.serial = r.serial;
        s.hostBar = r.hostBar;
        s.take = r.take;
        s.bpm = r.bpm;
        s.beatsPerBar = r.beatsPerBar;
        s.frameCount = r.frameCount;
        s.procedure = r.procedure;
        s.seed = r.seed;
        s.complete = r.complete;
        s.recording = r.recording;
        s.peaks = r.peaks;
        out.push_back(s);
    }
    return out;
}

bool RollingBarCapture::copyRange(std::uint64_t fromSerial, std::uint64_t toSerial, CapturedPhrase& out,
                                  lc::BarSummary& outMeta, int& outBarCount, bool declickEdges) const {
    out = {};
    outMeta = {};
    outBarCount = 0;
    if (fromSerial == 0 || toSerial < fromSerial)
        return false;
    std::shared_ptr<Storage> src;
    {
        const std::lock_guard lock(preparationMutex);
        src = storage;
    }
    if (src == nullptr)
        return false;

    const std::size_t postMargin = std::max<std::size_t>(1u, std::min<std::size_t>(64u, src->overwriteMargin));
    for (int attempt = 0; attempt < 3; ++attempt) {
        std::vector<ReadSlot> scanned;
        scanned.reserve(lc::kBarHistorySlots);
        for (int i = 0; i < lc::kBarHistorySlots; ++i) {
            ReadSlot r;
            if (!readSlotConsistent(src->slots[static_cast<std::size_t>(i)], r))
                continue;
            if (r.serial < fromSerial || r.serial > toSerial)
                continue;
            scanned.push_back(r);
        }
        const std::uint64_t wpBefore = src->writePos.load(std::memory_order_acquire);
        std::vector<ReadSlot> picked;
        picked.reserve(scanned.size());
        for (const auto& r : scanned) {
            if (rangeIntact(wpBefore, r.startFrame, r.frameCount, src->capacity, src->overwriteMargin))
                picked.push_back(r);
        }
        if (picked.empty())
            return false;
        std::sort(picked.begin(), picked.end(),
                  [](const ReadSlot& a, const ReadSlot& b) { return a.serial < b.serial; });

        std::size_t totalFrames = 0;
        bool warmup = false;
        bool allComplete = true;
        for (const auto& r : picked) {
            totalFrames += r.frameCount;
            warmup |= r.spectralWarmup;
            allComplete &= r.complete;
        }
        if (totalFrames == 0 || totalFrames > src->capacity)
            return false;

        CapturedPhrase candidate;
        candidate.sampleRate = src->sampleRate;
        candidate.spectralWarmup = warmup;
        candidate.channels[0].resize(totalFrames);
        candidate.channels[1].resize(totalFrames);

        std::size_t dst = 0;
        for (const auto& r : picked) {
            const std::size_t startIdx = static_cast<std::size_t>(r.startFrame % src->capacity);
            const std::size_t firstChunk = std::min<std::size_t>(r.frameCount, src->capacity - startIdx);
            const std::size_t secondChunk = static_cast<std::size_t>(r.frameCount) - firstChunk;
            std::copy_n(src->audio[0].data() + startIdx, firstChunk, candidate.channels[0].data() + dst);
            std::copy_n(src->audio[1].data() + startIdx, firstChunk, candidate.channels[1].data() + dst);
            if (secondChunk > 0) {
                std::copy_n(src->audio[0].data(), secondChunk, candidate.channels[0].data() + dst + firstChunk);
                std::copy_n(src->audio[1].data(), secondChunk, candidate.channels[1].data() + dst + firstChunk);
            }
            dst += r.frameCount;
        }

        // Verify audio thread did not approach or lap any copied bar during the copy.
        std::atomic_thread_fence(std::memory_order_acquire);
        const std::uint64_t wpAfter = src->writePos.load(std::memory_order_acquire);
        bool stillIntact = true;
        for (const auto& r : picked) {
            if (!rangeIntact(wpAfter, r.startFrame, r.frameCount, src->capacity, postMargin)) {
                stillIntact = false;
                break;
            }
        }
        if (!stillIntact)
            continue;

        if (declickEdges)
            applyEdgeDeclick(candidate);

        const auto& last = picked.back();
        out = std::move(candidate);
        outMeta.serial = picked.front().serial;
        outMeta.hostBar = picked.front().hostBar;
        outMeta.bpm = last.bpm;
        outMeta.beatsPerBar = last.beatsPerBar;
        outMeta.frameCount = static_cast<std::uint32_t>(totalFrames);
        outMeta.procedure = last.procedure;
        outMeta.seed = last.seed;
        outMeta.complete = allComplete;
        outMeta.peaks = last.peaks;
        outBarCount = static_cast<int>(picked.size());
        return true;
    }
    return false;
}

bool RollingBarCapture::copyLatestBars(int barCount, CapturedPhrase& out, lc::BarSummary& outMeta, int& outBarCount,
                                       bool declickEdges) const {
    const auto span = lc::latestBars(snapshotBars(), barCount);
    return span && copyRange(span->first, span->second, out, outMeta, outBarCount, declickEdges) &&
           outBarCount == barCount && outMeta.complete;
}

} // namespace livecut
