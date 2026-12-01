// SPDX-License-Identifier: AGPL-3.0-or-later
// Cross-process, lock-free shared-memory LinkHub connecting Ligature (Lead) and Ligature Link satellites
// across separate VST3/AU binaries and sandboxed DAW host processes, with 4 independent Link Groups (A–D),
// smart auto-role assignment, wait-free audio-thread seqlock performance sync, and bidirectional remote edits.
//
// On macOS and Linux the segment is per user and owner-only; on Windows the mapping is per logon session. Either way
// any of this user's processes can write it, so every value read from it is checked before use (see `link` below).
#pragma once

#include "lg/engine.h"
#include "lg/song.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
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

// The checks on everything read from the shared segment, exposed for the tests.
namespace link {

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
    std::array<float, kMacroCount> macros{}; // the leader's macros, so a follower's part plays as the leader's would
};

WirePerformance toWire(const Performance& p, std::uint64_t epoch) noexcept;

// A performance is taken only when every field is in range for some song: a known item kind, section and bridge
// indices, macros in 0..1,
// indices below kMaxSections / kMaxBridges (or -1 where "none" is allowed), fits up to kMaxBridgeBars, a hold pass up
// to kMaxHoldPass, flags of 0 or 1, and finite clocks. Otherwise `out` is left as it was and this returns false. The
// follower's engine then checks the indices against its own song (Engine::follow).
bool fromWire(const WirePerformance& w, Performance& out) noexcept;

// A satellite's command is used only with the values a satellite sends, and only when it fits the leader's song now:
// a known action, a role below kRoleCount, +1 or -1 for a step, a Mutation that exists, 0 for a toggle, a section or
// bridge index the song has, and a finite float.
bool validRemote(const RemoteCommand& cmd, const Song& song) noexcept;

// A shared song is taken only when it is short enough to have been published, parses without throwing, and is already
// in the normal form a leader publishes: parsing and re-serialising it gives back the same bytes. Anything a leader
// could not have sent (a value normalise() would clamp, an extra field, a different layout) is refused.
std::optional<Song> decodeSong(std::string_view json);

// The leader's song name for display: cut at the first NUL, keeping printable UTF-8 only.
std::string cleanSongName(std::string_view raw);

#if !defined(_WIN32)
// POSIX: one segment per user, "/hba_lg_link_v3_<uid>" (Darwin allows 31 characters; this is at most 26).
std::string segmentName(std::uint32_t uid);

// The segment is used only when this user owns it and no other user may read or write it.
bool segmentTrusted(std::uint32_t ownerUid, std::uint32_t mode, std::uint32_t selfUid) noexcept;

// Opens the named segment (creating it 0600 when it does not exist) and makes sure it holds `size` bytes. Returns the
// descriptor, or -1 when it cannot be opened or sized or is not trusted; the caller then links within its process.
int openSegment(const char* name, std::size_t size) noexcept;
#endif

} // namespace link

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
