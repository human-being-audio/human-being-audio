// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Listing.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace kd {
namespace {
// Distance along a Hilbert curve over a 65536-square grid.
std::uint64_t hilbert(std::uint32_t x, std::uint32_t y) {
    constexpr std::uint32_t side = 1u << 16;
    std::uint64_t d = 0;
    for (std::uint32_t s = side / 2; s > 0; s /= 2) {
        const std::uint32_t rx = (x & s) ? 1 : 0, ry = (y & s) ? 1 : 0;
        d += static_cast<std::uint64_t>(s) * s * ((3 * rx) ^ ry);
        if (ry == 0) {
            if (rx == 1) {
                x = side - 1 - x;
                y = side - 1 - y;
            }
            std::swap(x, y);
        }
    }
    return d;
}
struct Bounds {
    float x, y;
};
bool cancelled(const Cancel& cancel) { return cancel && cancel(); }
} // namespace

std::shared_ptr<Orders> orders(const Library& lib, const Cancel& cancel) {
    const auto n = lib.sounds.size();
    auto out = std::make_shared<Orders>();
    std::vector<std::size_t> base(n);
    std::iota(base.begin(), base.end(), std::size_t{0});

    auto lo = Bounds{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    auto hi = Bounds{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    for (const auto& s : lib.sounds) {
        lo = {std::min(lo.x, s.point.x), std::min(lo.y, s.point.y)};
        hi = {std::max(hi.x, s.point.x), std::max(hi.y, s.point.y)};
    }
    const float span = std::max({hi.x - lo.x, hi.y - lo.y, 1e-6f});
    std::vector<std::uint64_t> curve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& p = lib.sounds[i].point;
        const auto cell = [&](float v, float from) {
            return static_cast<std::uint32_t>(std::clamp((v - from) / span, 0.f, 1.f) * 65535.f);
        };
        curve[i] = hilbert(cell(p.x, lo.x), cell(p.y, lo.y));
    }
    auto& map = out->by[static_cast<std::size_t>(Sort::map)];
    map = base;
    std::ranges::stable_sort(map, [&](std::size_t a, std::size_t b) { return curve[a] < curve[b]; });
    if (cancelled(cancel))
        return {};

    std::vector<juce::String> names(n);
    for (std::size_t i = 0; i < n; ++i)
        names[i] = lib.sounds[i].caption();
    auto& name = out->by[static_cast<std::size_t>(Sort::name)];
    name = base;
    std::ranges::stable_sort(name, [&](std::size_t a, std::size_t b) { return names[a].compareNatural(names[b]) < 0; });
    if (cancelled(cancel))
        return {};
    std::vector<std::size_t> rank(n);
    for (std::size_t i = 0; i < n; ++i)
        rank[name[i]] = i;

    auto& families = out->by[static_cast<std::size_t>(Sort::family)];
    families = name;
    std::ranges::stable_sort(
        families, [&](std::size_t a, std::size_t b) { return family(lib.sounds[a]) < family(lib.sounds[b]); });
    auto& length = out->by[static_cast<std::size_t>(Sort::length)];
    length = name;
    const auto seconds = [&](std::size_t i) {
        const auto& clip = lib.sounds[i].clip;
        return clip.rate > 0 ? static_cast<double>(clip.frames) / clip.rate : 0.0;
    };
    std::ranges::stable_sort(length, [&](std::size_t a, std::size_t b) { return seconds(a) < seconds(b); });
    return cancelled(cancel) ? nullptr : out;
}

Shown show(const Library& lib, std::span<const std::uint8_t> search, std::uint32_t families, bool starredOnly,
           std::span<const std::uint8_t> stars) {
    Shown out;
    const auto n = lib.sounds.size();
    const auto starredAt = [&](std::size_t i) { return i < stars.size() && stars[i] != 0; };
    const bool everything = search.empty() && (families & kAllFamilies) == kAllFamilies && !starredOnly;
    if (!everything)
        out.mask.assign(n, 0);
    for (std::size_t i = 0; i < n; ++i) {
        if (!search.empty() && (i >= search.size() || !search[i]))
            continue;
        const auto f = family(lib.sounds[i]);
        const bool inFamily = (families & familyBit(f)) != 0;
        const bool star = starredAt(i);
        if (!starredOnly || star)
            ++out.perFamily[static_cast<std::size_t>(f)];
        if (inFamily && star)
            ++out.starred;
        if (!inFamily || (starredOnly && !star))
            continue;
        ++out.count;
        if (!everything)
            out.mask[i] = 1;
    }
    return out;
}

std::vector<std::size_t> listed(std::span<const std::size_t> order, std::span<const std::uint8_t> mask,
                                std::span<const std::uint8_t> stars) {
    std::vector<std::size_t> out;
    out.reserve(mask.empty() && stars.empty() ? order.size() : 256);
    for (const auto i : order)
        if ((mask.empty() || (i < mask.size() && mask[i])) && (stars.empty() || (i < stars.size() && stars[i])))
            out.push_back(i);
    return out;
}
} // namespace kd
