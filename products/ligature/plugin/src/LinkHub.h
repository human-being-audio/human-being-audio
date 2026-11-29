// SPDX-License-Identifier: AGPL-3.0-or-later
// Cross-process, lock-free shared-memory LinkHub connecting Ligature (Lead) and Ligature Link satellites
// across separate VST3/AU binaries and sandboxed DAW host processes, with 4 independent Link Groups (A–D),
// smart auto-role assignment, wait-free audio-thread seqlock performance sync, and bidirectional remote edits.
#pragma once

#include "lg/engine.h"

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lg {

inline constexpr int kLinkGroupCount = 4; // Group A, B, C, D

enum class RemoteAction : std::uint8_t {
    none = 0,
    stepStyle,
    mutate,
    toggleLock,
    toggleMute,
    toggleSolo,
    stepRegister,
    launchSection,
    fireBridge,
    globalMutate,
};

struct RemoteCommand {
    RemoteAction action = RemoteAction::none;
    std::uint8_t role = 0; // Role index 0..3
    std::int16_t arg = 0;  // delta (+1/-1), section/bridge index, or Mutation enum
    float farg = 0.0f;
};

struct LinkGroupStatus {
    bool hasLeader = false;
    std::uint64_t leaderId = 0;
    std::uint64_t songGeneration = 0;
    std::string songName;
    int activeSatellites = 0;
};

class LinkHub {
  public:
    static LinkHub& instance();

    // Unique non-zero instance ID safe across separate processes.
    static std::uint64_t makeInstanceId();

    // Message thread — Leader management per group (0..3).
    bool claimLeader(int group, std::uint64_t instanceId);
    void releaseLeader(int group, std::uint64_t instanceId);
    void releaseLeaderAllGroups(std::uint64_t instanceId);
    bool isLeader(int group, std::uint64_t instanceId) const;
    bool hasLeader(int group) const;
    void leaderHeartbeat(int group, std::uint64_t instanceId);
    LinkGroupStatus groupStatus(int group) const;

    // Message thread — Song snapshot broadcast (Leader -> Satellites).
    void publishSong(int group, std::uint64_t instanceId, const std::string& json, const std::string& songName,
                     std::uint64_t revision = 0);
    std::optional<std::string> songIfNewer(int group, std::uint64_t& seenGeneration) const;

    // Message thread — Smart Auto-Assign role leases for Satellites (Chords -> Bass -> Melody -> Arp).
    int claimNextFreeRole(int group, std::uint64_t instanceId);
    void satelliteHeartbeat(int group, int role, std::uint64_t instanceId);
    void releaseSatellite(int group, std::uint64_t instanceId);
    void releaseSatelliteAllGroups(std::uint64_t instanceId);

    // Message thread — Bidirectional remote control (Satellites -> Leader).
    bool pushRemote(int group, const RemoteCommand& cmd);
    std::vector<RemoteCommand> drainRemote(int group, std::uint64_t leaderId);

    // Audio threads — Strictly lock-free, wait-free, zero-allocation seqlock sync.
    void publishPerformance(int group, std::uint64_t instanceId, const Performance& p) noexcept;
    bool pullPerformance(int group, Performance& out) const noexcept;

    // Test helper: clears all groups cleanly without unmapping.
    void resetForTests();

  private:
    struct SharedMemory;
    LinkHub();
    ~LinkHub();
    LinkHub(const LinkHub&) = delete;
    LinkHub& operator=(const LinkHub&) = delete;

    static int clampGroup(int group) noexcept;
    static std::int64_t nowMs() noexcept;

    SharedMemory* mem_ = nullptr;
    bool ownedFallback_ = false;
#if defined(_WIN32)
    void* winHandle_ = nullptr;
#else
    int shmFd_ = -1;
#endif
};

} // namespace lg
