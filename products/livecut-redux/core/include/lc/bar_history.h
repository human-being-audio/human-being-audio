// SPDX-License-Identifier: GPL-3.0-or-later
// Lightweight metadata snapshot of Livecut Redux's retrospective rolling bar capture and pinned bar slots,
// shared between the host capture service and the Visage editor.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace lc {

inline constexpr int kBarHistorySlots = 16;
inline constexpr int kBarPeakBins = 48;
inline constexpr int kMaxPinnedBars = 4;

struct BarSummary {
    std::uint64_t serial = 0; // monotonic rolling bar ID (0 when only a standalone pin)
    std::uint64_t pinId = 0;  // non-zero when pinned into a protected slot
    std::int64_t hostBar = 0;
    double bpm = 120.0;
    float beatsPerBar = 4.0f;
    std::uint32_t frameCount = 0;
    std::uint8_t procedure = 0; // lc::Procedure (0..7)
    std::uint16_t seed = 1;
    bool complete = false;
    bool recording = false;
    bool pinned = false;
    std::array<float, kBarPeakBins> peaks{};
    bool operator==(const BarSummary&) const = default;
};

struct BarHistoryView {
    std::uint64_t revision = 0;
    std::vector<BarSummary> pinned;  // up to kMaxPinnedBars protected clips
    std::vector<BarSummary> rolling; // up to kBarHistorySlots recent bars, oldest to newest
    std::uint64_t auditionId = 0;    // serial or pinId currently auditioning (0 = none)
    bool auditionIsPin = false;
    float auditionProgress = 0.0f; // 0..1 playhead across the auditioned bar
    bool operator==(const BarHistoryView&) const = default;
};

} // namespace lc
