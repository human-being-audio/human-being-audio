// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace kd {

struct Point {
    float x{}, y{};
    bool operator==(const Point&) const = default;
};

inline constexpr Point kMapBounds{475, 331};

struct Neighbor {
    std::uint32_t index{};
    float distance{};
};

using Neighbors = std::vector<std::vector<Neighbor>>;

// Offline projection into [-475,475] x [-331,331]. Each row is sorted by increasing
// cosine distance, with no repeats or self edge. Existing coordinates stay fixed.
// Use a short prefix or pairs of NaNs for sounds that still need placing.
// Returns {} on cancellation. Malformed inputs throw std::invalid_argument.
std::vector<Point> layout(std::span<const std::vector<Neighbor>> graph, const std::function<bool()>& cancelled = {},
                          std::span<const Point> previous = {});

} // namespace kd
