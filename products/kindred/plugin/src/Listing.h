// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Family.h"
#include <span>
#include <vector>

namespace kd {
// Every order the results list offers, worked out once per map off the message thread. Ties fall back to the map's
// own index, so an order never changes between two calls.
struct Orders {
    std::array<std::vector<std::size_t>, sortNames.size()> by;
    const std::vector<std::size_t>& operator[](Sort s) const { return by[static_cast<std::size_t>(s)]; }
};
std::shared_ptr<Orders> orders(const Library& library, const Cancel& cancel = {});

// What the map, the top bar's count, keyboard steps and the results list show: search, families and stars together.
struct Shown {
    // Empty when every sound shows, as a search mask is.
    std::vector<std::uint8_t> mask;
    std::size_t count{};
    // For each family, the sounds its chip would show on its own: the search and the starred filter, not the others.
    std::array<std::size_t, kFamilies> perFamily{};
    // Starred sounds the search and families show.
    std::size_t starred{};
};
Shown show(const Library& library, std::span<const std::uint8_t> search, std::uint32_t families, bool starredOnly,
           std::span<const std::uint8_t> stars);
// The shown sounds in one order.
std::vector<std::size_t> listed(std::span<const std::size_t> order, std::span<const std::uint8_t> mask,
                                std::span<const std::uint8_t> stars = {});
} // namespace kd
