// SPDX-License-Identifier: AGPL-3.0-or-later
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
// Native v22.1 selector. Build on the library worker. All subsequent draws use only
// bounded, disjoint shortlists and never access a file, allocate or run a model.
class KitSelector {
    static constexpr std::array<std::size_t, 6> caps{20, 20, 18, 18, 16, 20};
    static constexpr std::size_t capacity = *std::max_element(caps.begin(), caps.end());
    using Mask = std::uint32_t;
    static_assert(capacity <= 32);
    static constexpr Mask bit(std::size_t i) { return Mask{1} << i; }

  public:
    using Pads = std::array<std::size_t, caps.size()>;
    using Locks = std::array<bool, caps.size()>;
    struct Clip {
        const Scores& file;
        const Scores& library;
        const Tone& tone; // Unit length in Analysis.
        float oneShot = 1.f;
    };
    struct Cycle {
        std::array<Mask, caps.size()> seen{};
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
            for (auto r : ranks[slot])
                pool.push_back({r.id, r.score, get(r.id).tone, r.score >= floor});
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

    Pads first(const Pads& current, const Locks& fixed) const {
        Pads next = current;
        for (std::size_t slot = 0; slot < next.size(); ++slot) {
            if (fixed[slot] || current[slot] != SIZE_MAX)
                continue;
            const float minimum = slot < 2 ? config.firstAnchor : config.firstSupport;
            for (const auto& c : pools[slot]) {
                if (c.score < minimum)
                    break;
                if (std::find(current.begin(), current.end(), c.id) == current.end()) {
                    next[slot] = c.id;
                    break;
                }
            }
        }
        return next;
    }

    bool canChange(const Pads& current, std::size_t slot) const {
        return slot < current.size() && choices(current, slot).available != 0;
    }

    Pads reroll(const Pads& current, const Locks& fixed, Cycle& cycle, std::uint64_t& rng) const {
        Pads next = current;
        for (std::size_t slot = 0; slot < next.size(); ++slot) {
            if (fixed[slot])
                continue;
            const auto options = choices(current, slot);
            if (!options.available)
                continue;
            auto& seen = cycle.seen[slot];
            seen |= options.previous;
            if (!(options.available & ~seen))
                seen = options.previous;
            const auto pick = draw(pools[slot], options.available & ~seen, options, rng);
            next[slot] = pools[slot][pick].id;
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
        bool reliable;
    };
    struct Choices {
        Mask available{}, previous{};
    };
    Config config{};
    std::array<std::vector<Candidate>, caps.size()> pools;

    // A hand-assigned clip may live on any pad. Reserve all of them before
    // making any draw, including those that cannot move on this roll.
    Choices choices(const Pads& current, std::size_t slot) const {
        Choices out;
        if (current[slot] == SIZE_MAX)
            return out;
        const auto& pool = pools[slot];
        for (std::size_t i = 0; i < pool.size(); ++i) {
            const auto& c = pool[i];
            if (c.id == current[slot])
                out.previous = bit(i);
            else if (c.reliable && std::find(current.begin(), current.end(), c.id) == current.end())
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
