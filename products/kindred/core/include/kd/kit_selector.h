// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "model.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <numeric>
#include <vector>
#include <utility>

namespace kd {
// Native v22.1 selector for the six drum pads, then three Flex pads drawn from the shortlist of
// their own family, or of the first that has a sound to give (source). Build on the library worker. All subsequent
// draws use only bounded, disjoint per-class shortlists and never access a file, allocate or run a model.
class KitSelector {
    static constexpr std::array<std::size_t, kRoles.size()> caps{20, 20, 18, 18, 16, 20, 16, 16, 16,
                                                                 16, 16, 16, 16, 16, 16, 16, 16};
    static constexpr std::size_t capacity = *std::max_element(caps.begin(), caps.end());
    using Mask = std::uint32_t;
    static_assert(capacity <= 32);
    static constexpr Mask bit(std::size_t i) { return Mask{1} << i; }

  public:
    static constexpr std::size_t kDrumPads = 6, kPadCount = 9;
    using Pads = std::array<std::size_t, kPadCount>;
    using Locks = std::array<bool, kPadCount>;
    // The class each pad draws from. The first six are always their own; a Flex pad's is chosen.
    using Families = std::array<std::uint8_t, kPadCount>;
    static constexpr Families kDefaultFamilies{0, 1, 2, 3, 4, 5, 6, 6, 6};
    struct Clip {
        const Scores& file;
        const Scores& library;
        const Tone& tone; // Unit length in Analysis.
        float oneShot = 1.f;
    };
    struct Cycle {
        std::array<Mask, kPadCount> seen{};
        // The family each mask was drawn in. A Flex pad that changes family, or falls back to another, starts a
        // fresh cycle.
        Families family = kDefaultFamilies;
        bool operator==(const Cycle&) const = default;
    };
    struct Config {
        float fileBlend = .55f;
        float firstAnchor = .22f, firstSupport = .46f;
        float absoluteAnchor = .50f, absoluteSupport = .46f;
        float relativeAnchor = .66f, relativeSupport = .55f;
        float nearDuplicate = .96f, duplicateWeight = .72f;
        float minOneShot = kOneShotThresholdDefault;
    };
    KitSelector() = default;
    explicit KitSelector(Config settings) : config(settings) {}

    void build(std::size_t count, auto get) {
        std::array<std::vector<Rank>, caps.size()> ranks;
        for (std::size_t id = 0; id < count; ++id) {
            const auto clip = get(id);
            if (config.minOneShot > 0.f && !(clip.oneShot >= config.minOneShot && clip.oneShot <= 1.f))
                continue;
            const auto [slot, score] = role(clip);
            if (slot >= caps.size())
                continue;
            // Keep earlier IDs on ties and defer copying tone vectors until ranking is final.
            auto& top = ranks[slot];
            if (top.size() == caps[slot]) {
                if (score <= top.back().score)
                    continue;
                top.pop_back();
            }
            auto at = std::upper_bound(top.begin(), top.end(), score, [](float s, Rank r) { return s > r.score; });
            top.insert(at, {id, score});
        }
        for (std::size_t slot = 0; slot < caps.size(); ++slot) {
            auto& pool = pools[slot];
            pool.clear();
            pool.reserve(ranks[slot].size());
            if (ranks[slot].empty())
                continue;
            const float floor =
                std::max(slot < 2 ? config.absoluteAnchor : config.absoluteSupport,
                         ranks[slot].front().score * (slot < 2 ? config.relativeAnchor : config.relativeSupport));
            const float support = std::max(config.absoluteSupport, ranks[slot].front().score * config.relativeSupport);
            for (auto r : ranks[slot])
                pool.push_back({r.id, r.score, get(r.id).tone, r.score >= floor, r.score >= support});
        }
    }

    void forEachCandidate(auto visit) const {
        for (const auto& pool : pools)
            for (const auto& candidate : pool)
                visit(candidate.id);
    }

    // Upgrade only. Visit each ranking in order, refilling rejected slots
    // without rescanning the library for every batch in a loops-only folder.
    // The callback supplies actual scores through get, or cancels the job.
    void qualify(std::size_t count, auto get, auto checkBatch) const {
        std::array<std::vector<Rank>, caps.size()> ranks;
        for (std::size_t i = 0; i < count; ++i) {
            const auto [slot, score] = role(get(i));
            if (slot < caps.size())
                ranks[slot].push_back({i, score});
        }
        for (auto& row : ranks)
            std::stable_sort(row.begin(), row.end(), [](const auto& a, const auto& b) { return a.score > b.score; });
        std::array<std::size_t, caps.size()> next{}, passed{};
        std::vector<std::size_t> batch;
        for (;;) {
            batch.clear();
            for (std::size_t slot = 0; slot < caps.size(); ++slot) {
                const auto& row = ranks[slot];
                // Consume all known scores up to the next gap.
                auto& cursor = next[slot];
                while (cursor < row.size() && passed[slot] < caps[slot]) {
                    const auto p = get(row[cursor].id).oneShot;
                    if (p == kUncheckedShot)
                        break;
                    if (p >= config.minOneShot && p <= 1.f)
                        ++passed[slot];
                    ++cursor;
                }
                // A full shortlist of potential passes is sufficient.
                auto free = caps[slot] - passed[slot];
                for (auto i = cursor; i < row.size() && free; ++i) {
                    const auto p = get(row[i].id).oneShot;
                    if (p == kUncheckedShot)
                        batch.push_back(row[i].id);
                    if (p == kUncheckedShot || (p >= config.minOneShot && p <= 1.f))
                        --free;
                }
            }
            if (batch.empty() || !checkBatch(batch))
                return;
        }
    }

    // Fills empty unlocked pads. The drum pads come first, so they draw exactly as they would alone.
    Pads first(const Pads& current, const Locks& fixed, const Families& families = kDefaultFamilies) const {
        Pads next = current;
        for (std::size_t slot = 0; slot < next.size(); ++slot) {
            if (fixed[slot] || current[slot] != SIZE_MAX || !valid(families, slot))
                continue;
            const float minimum = slot < 2 ? config.firstAnchor : config.firstSupport;
            for (const auto& c : pools[source(families, slot, next)]) {
                if (c.score < minimum)
                    break;
                if (std::find(current.begin(), current.end(), c.id) == current.end() &&
                    (slot < kDrumPads || std::find(next.begin(), next.end(), c.id) == next.end())) {
                    next[slot] = c.id;
                    break;
                }
            }
        }
        return next;
    }

    bool canChange(const Pads& current, std::size_t slot, const Families& families = kDefaultFamilies) const {
        return slot < current.size() && valid(families, slot) && choices(current, current, slot, families).available;
    }

    Pads reroll(const Pads& current, const Locks& fixed, Cycle& cycle, std::uint64_t& rng,
                const Families& families = kDefaultFamilies) const {
        Pads next = current;
        for (std::size_t slot = 0; slot < next.size(); ++slot) {
            if (fixed[slot] || !valid(families, slot))
                continue;
            const auto options = choices(current, next, slot, families);
            if (!options.available)
                continue;
            auto& seen = cycle.seen[slot];
            const auto from = static_cast<std::uint8_t>(source(families, slot, next));
            if (cycle.family[slot] != from) {
                cycle.family[slot] = from;
                seen = 0;
            }
            seen |= options.previous;
            if (!(options.available & ~seen))
                seen = options.previous;
            const auto& candidates = pools[from];
            const auto pick = draw(candidates, options.available & ~seen, options, rng);
            next[slot] = candidates[pick].id;
            seen |= bit(pick);
        }
        return next;
    }

  private:
    struct Rank {
        std::size_t id;
        float score;
    };
    std::pair<std::size_t, float> role(const Clip& clip) const {
        Scores p{};
        for (std::size_t k = 0; k < p.size(); ++k)
            p[k] = config.fileBlend * clip.file[k] + (1 - config.fileBlend) * clip.library[k];
        const auto best = std::max_element(p.begin(), p.end());
        const auto slot = static_cast<std::size_t>(best - p.begin());
        return {slot, *best};
    }
    struct Candidate {
        std::size_t id;
        float score;
        Tone tone;
        // Reliable at the pad's own threshold, and at the support threshold every Flex pad uses.
        bool reliable, support;
    };
    struct Choices {
        Mask available{}, previous{};
    };
    Config config{};
    std::array<std::vector<Candidate>, caps.size()> pools;

    static bool valid(const Families& families, std::size_t slot) {
        return slot < kDrumPads ? families[slot] == slot : families[slot] < kRoles.size();
    }
    // The family a pad draws from. A drum pad draws only its own. A Flex pad whose family has no sound to give (none
    // above the support floor that another pad of `kit` does not hold) falls back to Percussion, then to a drum family
    // no other Flex pad holds a sound from (Kick first), then to any family that has one. Only a library with nothing
    // to give leaves it empty.
    std::size_t source(const Families& families, std::size_t slot, const Pads& kit) const {
        if (slot < kDrumPads)
            return slot;
        const auto gives = [&](std::size_t family) {
            return std::ranges::any_of(pools[family], [&](const Candidate& c) {
                if (!c.support)
                    return false;
                for (std::size_t other = 0; other < kit.size(); ++other)
                    if (other != slot && kit[other] == c.id)
                        return false;
                return true;
            });
        };
        const auto heldByFlex = [&](std::size_t family) {
            for (std::size_t other = kDrumPads; other < kit.size(); ++other)
                if (other != slot && kit[other] != SIZE_MAX &&
                    std::ranges::any_of(pools[family], [&](const Candidate& c) { return c.id == kit[other]; }))
                    return true;
            return false;
        };
        const std::size_t own = families[slot];
        if (gives(own))
            return own;
        if (gives(kPercussion))
            return kPercussion;
        for (std::size_t drum = 0; drum < kDrumPads; ++drum)
            if (!heldByFlex(drum) && gives(drum))
                return drum;
        for (std::size_t family = 0; family < pools.size(); ++family)
            if (gives(family))
                return family;
        return own;
    }
    static constexpr std::size_t kPercussion = 6; // "Other drum": what the player sees as Percussion
    // A hand-assigned clip may live on any pad. Reserve all of them before
    // making any draw, including those that cannot move on this roll. A Flex
    // pad can share its family with any pad, so it also avoids this roll's picks.
    Choices choices(const Pads& current, const Pads& next, std::size_t slot, const Families& families) const {
        Choices out;
        if (current[slot] == SIZE_MAX)
            return out;
        const auto& candidates = pools[source(families, slot, next)];
        const bool flex = slot >= kDrumPads;
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            const auto& c = candidates[i];
            if (c.id == current[slot])
                out.previous = bit(i);
            else if ((flex ? c.support : c.reliable) &&
                     std::find(current.begin(), current.end(), c.id) == current.end() &&
                     (!flex || std::find(next.begin(), next.end(), c.id) == next.end()))
                out.available |= bit(i);
        }
        return out;
    }

    std::size_t draw(const std::vector<Candidate>& pool, Mask unvisited, Choices options, std::uint64_t& rng) const {
        const auto& [available, previous] = options;
        if (!previous && std::has_single_bit(available))
            return static_cast<std::size_t>(std::countr_zero(available));
        std::array<double, capacity> cumulative{};
        double total = 0;
        for (std::size_t i = 0; i < pool.size(); ++i) {
            if (!(unvisited & bit(i)))
                continue;
            const auto& c = pool[i];
            double weight = static_cast<double>(c.score) * c.score;
            if (previous) {
                const auto& ref = pool[static_cast<std::size_t>(std::countr_zero(previous))].tone;
                if (std::inner_product(ref.begin(), ref.end(), c.tone.begin(), 0.f) >= config.nearDuplicate)
                    weight *= config.duplicateWeight;
            }
            total += weight;
            cumulative[i] = total;
        }
        // SplitMix64, using the high 53 bits exactly as in the native reference.
        rng += 0x9e3779b97f4a7c15ULL;
        auto z = rng;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        const auto target = static_cast<double>((z ^ (z >> 31)) >> 11) * 0x1p-53 * total;
        const auto last = static_cast<std::size_t>(std::bit_width(unvisited) - 1);
        for (std::size_t i = 0; i < last; ++i)
            if ((unvisited & bit(i)) && target <= cumulative[i])
                return i;
        return last;
    }
};
} // namespace kd
