// SPDX-License-Identifier: AGPL-3.0-or-later
#include "LinkHub.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <random>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace lg {

namespace {
constexpr std::uint32_t kShmMagic = 0x48424C47u; // "HBLG"
constexpr std::uint32_t kShmVersion = 2u;
constexpr std::size_t kMaxSongBytes = 65536u;
constexpr std::size_t kMaxNameBytes = 64u;
constexpr std::size_t kRemoteRingSize = 32u;
constexpr std::int64_t kStaleMs = 3000; // expire dead/crashed instances after 3 s
#if !defined(_WIN32)
constexpr const char* kShmName = "/hba_lg_link_v2"; // <= 31 chars for macOS Darwin shm_open
#else
constexpr const char* kShmName = "Local\\hba_lg_link_v2";
#endif

// Trivially copyable wire representation of Performance for cross-process seqlock transfer.
struct WirePerformance {
    std::uint8_t itemKind = 0;
    std::int32_t itemIndex = 0;
    double anchor = 0.0;
    std::int32_t fit = 0;
    std::int32_t target = -1;
    std::uint8_t hold = 0;
    std::int32_t holdPass = 0;
    std::uint8_t planActive = 0;
    std::int32_t planBridge = -1;
    std::int32_t planTarget = -1;
    double planStart = 0.0;
    std::int32_t planFit = 0;
    std::uint8_t started = 0;
    std::uint8_t previewing = 0;
    double previewBeat = 0.0;
    std::uint64_t generation = 0;
};

WirePerformance toWire(const Performance& p, std::uint64_t epoch) noexcept {
    WirePerformance w;
    w.itemKind = static_cast<std::uint8_t>(p.item.kind);
    w.itemIndex = p.item.index;
    w.anchor = p.anchor;
    w.fit = p.fit;
    w.target = p.target;
    w.hold = p.hold ? 1u : 0u;
    w.holdPass = p.holdPass;
    w.planActive = p.planActive ? 1u : 0u;
    w.planBridge = p.planBridge;
    w.planTarget = p.planTarget;
    w.planStart = p.planStart;
    w.planFit = p.planFit;
    w.started = p.started ? 1u : 0u;
    w.previewing = p.previewing ? 1u : 0u;
    w.previewBeat = p.previewBeat;
    constexpr std::uint64_t kLow = (std::uint64_t{1} << 40) - 1u;
    w.generation = (epoch << 40) | (p.generation & kLow);
    return w;
}

Performance fromWire(const WirePerformance& w) noexcept {
    Performance p;
    p.item.kind = static_cast<ItemRef::Kind>(w.itemKind);
    p.item.index = w.itemIndex;
    p.anchor = w.anchor;
    p.fit = w.fit;
    p.target = w.target;
    p.hold = w.hold != 0u;
    p.holdPass = w.holdPass;
    p.planActive = w.planActive != 0u;
    p.planBridge = w.planBridge;
    p.planTarget = w.planTarget;
    p.planStart = w.planStart;
    p.planFit = w.planFit;
    p.started = w.started != 0u;
    p.previewing = w.previewing != 0u;
    p.previewBeat = w.previewBeat;
    p.generation = w.generation;
    return p;
}

struct RemoteSlot {
    std::atomic<std::uint64_t> seq{0};
    RemoteCommand cmd{};
};

struct RoleLease {
    std::atomic<std::uint64_t> ownerId{0};
    std::atomic<std::int64_t> heartbeatMs{0};
};

struct SharedGroup {
    std::atomic<std::uint64_t> leaderId{0};
    std::atomic<std::int64_t> leaderHeartbeatMs{0};
    std::atomic<std::uint64_t> epoch{1};

    // Wait-free seqlock for real-time audio-thread performance sync
    std::atomic<std::uint64_t> perfSeq{0};
    std::atomic<std::uint8_t> hasPerf{0};
    WirePerformance perf{};

    // Seqlock for message-thread song JSON broadcast
    std::atomic<std::uint64_t> songSeq{0};
    std::atomic<std::uint64_t> songGen{0};
    std::uint32_t songLen = 0;
    char songName[kMaxNameBytes]{};
    char songJson[kMaxSongBytes]{};

    // Smart auto-assign role leases (Chords, Bass, Melody, Arp)
    std::array<RoleLease, kRoleCount> roleLeases{};

    // Lock-free multi-producer single-consumer bounded ring (Satellites -> Leader)
    std::atomic<std::uint64_t> remoteWrite{0};
    std::atomic<std::uint64_t> remoteRead{0};
    std::array<RemoteSlot, kRemoteRingSize> remoteSlots{};
};

void initGroup(SharedGroup& g) noexcept {
    g.leaderId.store(0, std::memory_order_relaxed);
    g.leaderHeartbeatMs.store(0, std::memory_order_relaxed);
    g.epoch.store(1, std::memory_order_relaxed);
    g.perfSeq.store(0, std::memory_order_relaxed);
    g.hasPerf.store(0, std::memory_order_relaxed);
    g.perf = WirePerformance{};
    g.songSeq.store(0, std::memory_order_relaxed);
    g.songGen.store(0, std::memory_order_relaxed);
    g.songLen = 0;
    std::memset(g.songName, 0, sizeof(g.songName));
    std::memset(g.songJson, 0, sizeof(g.songJson));
    for (auto& rl : g.roleLeases) {
        rl.ownerId.store(0, std::memory_order_relaxed);
        rl.heartbeatMs.store(0, std::memory_order_relaxed);
    }
    g.remoteWrite.store(0, std::memory_order_relaxed);
    g.remoteRead.store(0, std::memory_order_relaxed);
    for (std::size_t i = 0; i < kRemoteRingSize; ++i) {
        g.remoteSlots[i].seq.store(i, std::memory_order_relaxed);
        g.remoteSlots[i].cmd = RemoteCommand{};
    }
}

} // namespace

struct LinkHub::SharedMemory {
    std::atomic<std::uint32_t> magic{0};
    std::atomic<std::uint32_t> version{0};
    std::atomic<std::uint32_t> initState{0}; // 0 = uninit, 1 = initializing, 2 = ready
    std::array<SharedGroup, kLinkGroupCount> groups{};
};

LinkHub& LinkHub::instance() {
    static LinkHub hub;
    return hub;
}

std::uint64_t LinkHub::makeInstanceId() {
    static std::atomic<std::uint32_t> counter{1};
    const std::uint32_t c = counter.fetch_add(1, std::memory_order_relaxed);
    std::uint64_t pid = 0;
#if defined(_WIN32)
    pid = static_cast<std::uint64_t>(GetCurrentProcessId());
#else
    pid = static_cast<std::uint64_t>(getpid());
#endif
    static const std::uint64_t salt = [] {
        std::random_device rd;
        return (static_cast<std::uint64_t>(rd()) << 32) ^ static_cast<std::uint64_t>(rd());
    }();
    const std::uint64_t id = ((pid & 0xFFFFFFFFu) << 32) ^ (salt & 0xFFFF0000u) ^ static_cast<std::uint64_t>(c);
    return id == 0 ? 1u : id;
}

int LinkHub::clampGroup(int group) noexcept { return std::clamp(group, 0, kLinkGroupCount - 1); }

std::int64_t LinkHub::nowMs() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

LinkHub::LinkHub() {
    const std::size_t size = sizeof(SharedMemory);
    void* mapped = nullptr;

#if defined(_WIN32)
    HANDLE h = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                  static_cast<DWORD>((static_cast<std::uint64_t>(size) >> 32) & 0xFFFFFFFFu),
                                  static_cast<DWORD>(size & 0xFFFFFFFFu), kShmName);
    if (h != nullptr) {
        mapped = MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, size);
        if (mapped != nullptr)
            winHandle_ = h;
        else
            CloseHandle(h);
    }
#else
    int fd = shm_open(kShmName, O_CREAT | O_RDWR, 0666);
    if (fd >= 0) {
        struct stat st{};
        const bool okSize = (fstat(fd, &st) == 0 && static_cast<std::size_t>(st.st_size) >= size) ||
                            (ftruncate(fd, static_cast<off_t>(size)) == 0);
        if (okSize) {
            void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (p != MAP_FAILED) {
                mapped = p;
                shmFd_ = fd;
            }
        }
        if (mapped == nullptr)
            close(fd);
    }
#endif

    if (mapped == nullptr) {
        mem_ = new SharedMemory();
        ownedFallback_ = true;
    } else {
        mem_ = static_cast<SharedMemory*>(mapped);
        ownedFallback_ = false;
    }

    // One-time atomic initialization of the shared segment if fresh or version-mismatched.
    const bool valid = mem_->magic.load(std::memory_order_acquire) == kShmMagic &&
                       mem_->version.load(std::memory_order_acquire) == kShmVersion &&
                       mem_->initState.load(std::memory_order_acquire) == 2u;
    if (!valid) {
        std::uint32_t expected = 0u;
        if (mem_->initState.compare_exchange_strong(expected, 1u, std::memory_order_acq_rel) ||
            mem_->version.load(std::memory_order_acquire) != kShmVersion) {
            mem_->initState.store(1u, std::memory_order_release);
            for (auto& g : mem_->groups)
                initGroup(g);
            mem_->magic.store(kShmMagic, std::memory_order_release);
            mem_->version.store(kShmVersion, std::memory_order_release);
            mem_->initState.store(2u, std::memory_order_release);
        } else {
            // Wait briefly for concurrent creator to finish zeroing.
            for (int spin = 0; spin < 1000 && mem_->initState.load(std::memory_order_acquire) != 2u; ++spin) {
            }
        }
    }
}

LinkHub::~LinkHub() {
    if (ownedFallback_) {
        delete mem_;
        mem_ = nullptr;
        return;
    }
#if defined(_WIN32)
    if (mem_ != nullptr)
        UnmapViewOfFile(mem_);
    if (winHandle_ != nullptr)
        CloseHandle(static_cast<HANDLE>(winHandle_));
#else
    if (mem_ != nullptr)
        munmap(mem_, sizeof(SharedMemory));
    if (shmFd_ >= 0)
        close(shmFd_);
#endif
    mem_ = nullptr;
}

bool LinkHub::claimLeader(int group, std::uint64_t instanceId) {
    if (mem_ == nullptr || instanceId == 0)
        return false;
    auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    const std::int64_t now = nowMs();
    std::uint64_t cur = g.leaderId.load(std::memory_order_acquire);
    if (cur == instanceId) {
        g.leaderHeartbeatMs.store(now, std::memory_order_release);
        return true;
    }
    const bool stale = (cur != 0) && (now - g.leaderHeartbeatMs.load(std::memory_order_acquire) > kStaleMs);
    if (cur == 0 || stale) {
        if (g.leaderId.compare_exchange_strong(cur, instanceId, std::memory_order_acq_rel)) {
            g.leaderHeartbeatMs.store(now, std::memory_order_release);
            g.epoch.fetch_add(1, std::memory_order_acq_rel);
            g.hasPerf.store(0, std::memory_order_release);
            return true;
        }
    }
    return g.leaderId.load(std::memory_order_acquire) == instanceId;
}

void LinkHub::releaseLeader(int group, std::uint64_t instanceId) {
    if (mem_ == nullptr || instanceId == 0)
        return;
    auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    std::uint64_t expected = instanceId;
    if (g.leaderId.compare_exchange_strong(expected, 0u, std::memory_order_acq_rel)) {
        g.leaderHeartbeatMs.store(0, std::memory_order_release);
        g.hasPerf.store(0, std::memory_order_release);
    }
}

void LinkHub::releaseLeaderAllGroups(std::uint64_t instanceId) {
    for (int g = 0; g < kLinkGroupCount; ++g)
        releaseLeader(g, instanceId);
}

bool LinkHub::isLeader(int group, std::uint64_t instanceId) const {
    if (mem_ == nullptr || instanceId == 0)
        return false;
    const auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    return g.leaderId.load(std::memory_order_acquire) == instanceId;
}

bool LinkHub::hasLeader(int group) const {
    if (mem_ == nullptr)
        return false;
    const auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    const std::uint64_t id = g.leaderId.load(std::memory_order_acquire);
    if (id == 0)
        return false;
    return (nowMs() - g.leaderHeartbeatMs.load(std::memory_order_acquire)) <= kStaleMs;
}

void LinkHub::leaderHeartbeat(int group, std::uint64_t instanceId) {
    if (mem_ == nullptr || instanceId == 0)
        return;
    auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    if (g.leaderId.load(std::memory_order_acquire) == instanceId)
        g.leaderHeartbeatMs.store(nowMs(), std::memory_order_release);
}

LinkGroupStatus LinkHub::groupStatus(int group) const {
    LinkGroupStatus st;
    if (mem_ == nullptr)
        return st;
    const auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    const std::int64_t now = nowMs();
    const std::uint64_t id = g.leaderId.load(std::memory_order_acquire);
    st.hasLeader = id != 0 && (now - g.leaderHeartbeatMs.load(std::memory_order_acquire) <= kStaleMs);
    st.leaderId = st.hasLeader ? id : 0;
    st.songGeneration = g.songGen.load(std::memory_order_acquire);
    for (int tries = 0; tries < 4; ++tries) {
        const auto s1 = g.songSeq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u)
            continue;
        char buf[kMaxNameBytes]{};
        std::memcpy(buf, g.songName, kMaxNameBytes);
        buf[kMaxNameBytes - 1] = '\0';
        std::atomic_thread_fence(std::memory_order_acquire);
        if (g.songSeq.load(std::memory_order_acquire) == s1) {
            st.songName = buf;
            break;
        }
    }
    for (const auto& rl : g.roleLeases)
        if (rl.ownerId.load(std::memory_order_acquire) != 0 &&
            (now - rl.heartbeatMs.load(std::memory_order_acquire)) <= kStaleMs)
            ++st.activeSatellites;
    return st;
}

void LinkHub::publishSong(int group, std::uint64_t instanceId, const std::string& json, const std::string& songName,
                          std::uint64_t /*revision*/) {
    if (mem_ == nullptr || instanceId == 0 || json.empty() || json.size() >= kMaxSongBytes)
        return;
    auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    if (g.leaderId.load(std::memory_order_acquire) != instanceId)
        return;
    g.leaderHeartbeatMs.store(nowMs(), std::memory_order_release);

    const auto seq = g.songSeq.load(std::memory_order_relaxed);
    g.songSeq.store(seq + 1u, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_release);

    g.songLen = static_cast<std::uint32_t>(json.size());
    std::memcpy(g.songJson, json.data(), json.size());
    g.songJson[json.size()] = '\0';
    const std::size_t nLen = std::min(songName.size(), kMaxNameBytes - 1u);
    std::memcpy(g.songName, songName.data(), nLen);
    g.songName[nLen] = '\0';

    std::atomic_thread_fence(std::memory_order_release);
    g.songSeq.store(seq + 2u, std::memory_order_release);
    g.songGen.fetch_add(1u, std::memory_order_release);
}

std::optional<std::string> LinkHub::songIfNewer(int group, std::uint64_t& seenGeneration) const {
    if (mem_ == nullptr || !hasLeader(group))
        return std::nullopt;
    const auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    const auto gen = g.songGen.load(std::memory_order_acquire);
    if (gen == 0 || gen == seenGeneration)
        return std::nullopt;

    for (int tries = 0; tries < 6; ++tries) {
        const auto s1 = g.songSeq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u)
            continue;
        const std::uint32_t len = g.songLen;
        if (len == 0 || len >= kMaxSongBytes)
            return std::nullopt;
        std::string copy(len, '\0');
        std::memcpy(copy.data(), g.songJson, len);
        std::atomic_thread_fence(std::memory_order_acquire);
        const auto s2 = g.songSeq.load(std::memory_order_acquire);
        if (s1 == s2) {
            seenGeneration = g.songGen.load(std::memory_order_acquire);
            return copy;
        }
    }
    return std::nullopt;
}

int LinkHub::claimNextFreeRole(int group, std::uint64_t instanceId) {
    if (mem_ == nullptr || instanceId == 0)
        return static_cast<int>(Role::chords);
    auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    const std::int64_t now = nowMs();
    // Preferred studio drop order: Chords -> Bass -> Melody -> Arp.
    static constexpr std::array<int, 4> kOrder{static_cast<int>(Role::chords), static_cast<int>(Role::bass),
                                               static_cast<int>(Role::melody), static_cast<int>(Role::arp)};
    for (const int r : kOrder) {
        auto& rl = g.roleLeases[static_cast<std::size_t>(r)];
        std::uint64_t cur = rl.ownerId.load(std::memory_order_acquire);
        const bool stale = (cur != 0) && (now - rl.heartbeatMs.load(std::memory_order_acquire) > kStaleMs);
        if (cur == 0 || stale || cur == instanceId) {
            if (rl.ownerId.compare_exchange_strong(cur, instanceId, std::memory_order_acq_rel)) {
                rl.heartbeatMs.store(now, std::memory_order_release);
                return r;
            }
        }
    }
    return static_cast<int>(Role::chords);
}

void LinkHub::satelliteHeartbeat(int group, int role, std::uint64_t instanceId) {
    if (mem_ == nullptr || instanceId == 0 || role < 0 || role >= kRoleCount)
        return;
    auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    const std::int64_t now = nowMs();
    // Release any other role slot previously held by this satellite in this group.
    for (int r = 0; r < kRoleCount; ++r) {
        if (r == role)
            continue;
        auto& rl = g.roleLeases[static_cast<std::size_t>(r)];
        std::uint64_t expected = instanceId;
        if (rl.ownerId.compare_exchange_strong(expected, 0u, std::memory_order_acq_rel))
            rl.heartbeatMs.store(0, std::memory_order_release);
    }
    auto& target = g.roleLeases[static_cast<std::size_t>(role)];
    std::uint64_t cur = target.ownerId.load(std::memory_order_acquire);
    const bool stale = (cur != 0) && (now - target.heartbeatMs.load(std::memory_order_acquire) > kStaleMs);
    if (cur == instanceId) {
        target.heartbeatMs.store(now, std::memory_order_release);
    } else if (cur == 0 || stale) {
        if (target.ownerId.compare_exchange_strong(cur, instanceId, std::memory_order_acq_rel))
            target.heartbeatMs.store(now, std::memory_order_release);
    }
}

void LinkHub::releaseSatellite(int group, std::uint64_t instanceId) {
    if (mem_ == nullptr || instanceId == 0)
        return;
    auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    for (auto& rl : g.roleLeases) {
        std::uint64_t expected = instanceId;
        if (rl.ownerId.compare_exchange_strong(expected, 0u, std::memory_order_acq_rel))
            rl.heartbeatMs.store(0, std::memory_order_release);
    }
}

void LinkHub::releaseSatelliteAllGroups(std::uint64_t instanceId) {
    for (int g = 0; g < kLinkGroupCount; ++g)
        releaseSatellite(g, instanceId);
}

bool LinkHub::pushRemote(int group, const RemoteCommand& cmd) {
    if (mem_ == nullptr || cmd.action == RemoteAction::none)
        return false;
    auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    for (int attempts = 0; attempts < 8; ++attempts) {
        std::uint64_t pos = g.remoteWrite.load(std::memory_order_relaxed);
        auto& slot = g.remoteSlots[pos % kRemoteRingSize];
        const std::uint64_t seq = slot.seq.load(std::memory_order_acquire);
        const std::int64_t diff = static_cast<std::int64_t>(seq) - static_cast<std::int64_t>(pos);
        if (diff == 0) {
            if (g.remoteWrite.compare_exchange_weak(pos, pos + 1u, std::memory_order_relaxed)) {
                slot.cmd = cmd;
                slot.seq.store(pos + 1u, std::memory_order_release);
                return true;
            }
        } else if (diff < 0) {
            return false; // ring full
        }
    }
    return false;
}

std::vector<RemoteCommand> LinkHub::drainRemote(int group, std::uint64_t leaderId) {
    std::vector<RemoteCommand> out;
    if (mem_ == nullptr || leaderId == 0)
        return out;
    auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    if (g.leaderId.load(std::memory_order_acquire) != leaderId)
        return out;

    for (std::size_t n = 0; n < kRemoteRingSize; ++n) {
        const std::uint64_t pos = g.remoteRead.load(std::memory_order_relaxed);
        auto& slot = g.remoteSlots[pos % kRemoteRingSize];
        const std::uint64_t seq = slot.seq.load(std::memory_order_acquire);
        const std::int64_t diff = static_cast<std::int64_t>(seq) - static_cast<std::int64_t>(pos + 1u);
        if (diff != 0)
            break;
        out.push_back(slot.cmd);
        g.remoteRead.store(pos + 1u, std::memory_order_relaxed);
        slot.seq.store(pos + kRemoteRingSize, std::memory_order_release);
    }
    return out;
}

void LinkHub::publishPerformance(int group, std::uint64_t instanceId, const Performance& p) noexcept {
    if (mem_ == nullptr || instanceId == 0)
        return;
    auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    if (g.leaderId.load(std::memory_order_acquire) != instanceId)
        return;
    const auto epoch = g.epoch.load(std::memory_order_acquire);
    const WirePerformance w = toWire(p, epoch);
    const auto s = g.perfSeq.load(std::memory_order_relaxed);
    g.perfSeq.store(s + 1u, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_release);
    g.perf = w;
    std::atomic_thread_fence(std::memory_order_release);
    g.perfSeq.store(s + 2u, std::memory_order_release);
    g.hasPerf.store(1u, std::memory_order_release);
}

bool LinkHub::pullPerformance(int group, Performance& out) const noexcept {
    if (mem_ == nullptr)
        return false;
    const auto& g = mem_->groups[static_cast<std::size_t>(clampGroup(group))];
    if (g.hasPerf.load(std::memory_order_acquire) == 0u)
        return false;
    for (int tries = 0; tries < 4; ++tries) {
        const auto s1 = g.perfSeq.load(std::memory_order_acquire);
        if ((s1 & 1u) != 0u || s1 == 0u)
            continue;
        const WirePerformance copy = g.perf;
        std::atomic_thread_fence(std::memory_order_acquire);
        const auto s2 = g.perfSeq.load(std::memory_order_acquire);
        if (s1 == s2) {
            out = fromWire(copy);
            return true;
        }
    }
    return false;
}

void LinkHub::resetForTests() {
    // Detach cleanly from the live OS shared memory segment (never disturbing an active DAW session!)
    // and run tests on an isolated process-private SharedMemory instance.
    if (!ownedFallback_) {
#if defined(_WIN32)
        if (mem_ != nullptr)
            UnmapViewOfFile(mem_);
        if (winHandle_ != nullptr) {
            CloseHandle(static_cast<HANDLE>(winHandle_));
            winHandle_ = nullptr;
        }
#else
        if (mem_ != nullptr)
            munmap(mem_, sizeof(SharedMemory));
        if (shmFd_ >= 0) {
            close(shmFd_);
            shmFd_ = -1;
        }
#endif
        mem_ = new SharedMemory();
        ownedFallback_ = true;
    }
    for (auto& g : mem_->groups)
        initGroup(g);
    mem_->magic.store(kShmMagic, std::memory_order_release);
    mem_->version.store(kShmVersion, std::memory_order_release);
    mem_->initState.store(2u, std::memory_order_release);
}

} // namespace lg
