// SPDX-License-Identifier: GPL-3.0-or-later
// Lightweight metadata snapshot of Livecut Redux's retrospective rolling bar capture and pinned bar slots,
// shared between the host capture service and the Visage editor.
#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <utility>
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
    std::uint64_t take = 0;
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

// A range may cross a seamless host loop, never a stopped or interrupted pass.
inline std::optional<std::pair<std::uint64_t, std::uint64_t>> latestBars(const std::vector<BarSummary>& bars,
                                                                         int count) {
    const auto end =
        std::find_if(bars.rbegin(), bars.rend(), [](const auto& bar) { return bar.complete && !bar.recording; });
    if (count < 1 || bars.rend() - end < count)
        return {};
    for (int i = 1; i < count; ++i)
        if (!end[i].complete || end[i].recording || end[i].take != end->take ||
            end[i].serial + 1 != end[i - 1].serial || end[i].beatsPerBar != end->beatsPerBar)
            return {};
    return std::pair{end[count - 1].serial, end->serial};
}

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
