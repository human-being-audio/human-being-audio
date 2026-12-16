// SPDX-License-Identifier: GPL-3.0-or-later
// A product's whole modulation matrix from two tables: ModMatrix<ParamId, Source, kParams, kSources, slots>
// derives the destinations from the parameter table (hba/core/modulation.h says what each table needs), names
// the route and value types, and gives the engine and the editor the same sums. A product is left with what is
// its own: the source enum, the source table, and the routes it starts with.
//
//   using Matrix = hba::core::ModMatrix<ParamId, ModSource, kParams, kModSources, 32>;
//   using ModRoute = Matrix::Route;
//   Matrix::Routes routes{};
//   routes[0] = Matrix::route(ModSource::mod1, ParamId::cutoff, 0.5f);
//   const Params played = Matrix::apply(params, Matrix::sums(routes, sourceValues));
//
// A destination is a byte unless the product names a wider index: a table with more than 256 destinations passes
// std::uint16_t last (ModMatrix<ParamId, ModSource, kParams, kModSources, 16, KeepDests, std::uint16_t>).
//
// Header-only; what an engine calls on the audio thread allocates nothing and is HBA_NONBLOCKING.
#pragma once

#include <hba/core/modulation.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>

namespace hba::core {

// Changes nothing: the default for ModMatrix's `Adjust`.
struct KeepDests {
    template <typename Dests> constexpr void operator()(Dests&) const noexcept {}
};

// `Adjust` may edit the derived destinations (a parameter that plays past its set range, say): a default-
// constructible type with a constexpr operator()(std::array<ModDestInfo<ParamId>, N>&). `DestIndex` is the unsigned
// type a destination is stored in, a route's size with it.
template <typename ParamIdT, typename SourceT, const auto& kParamTable, const auto& kSourceTable, std::size_t kSlots,
          typename Adjust = KeepDests, typename DestIndex = std::uint8_t>
struct ModMatrix {
    using ParamId = ParamIdT;
    using Source = SourceT;
    static_assert(std::is_integral_v<DestIndex> && std::is_unsigned_v<DestIndex>,
                  "ModMatrix's DestIndex is an unsigned integer type: std::uint8_t, or std::uint16_t for a larger "
                  "table");
    // A destination: an index into kDests.
    enum class Dest : DestIndex {};
    using DestInfo = ModDestInfo<ParamId>;
    using Route = ModRoute<Source, Dest>;

    static constexpr int kDestCount = countModDests(kParamTable);
    static_assert(static_cast<unsigned long long>(kDestCount) <=
                      static_cast<unsigned long long>(std::numeric_limits<DestIndex>::max()) + 1ULL,
                  "the parameter table has more modulation destinations than ModMatrix's Dest index holds: pass a "
                  "wider index as ModMatrix's last template argument (Adjust first, KeepDests if the product has "
                  "none), e.g. ModMatrix<ParamId, ModSource, kParams, kModSources, kSlots, hba::core::KeepDests, "
                  "std::uint16_t>");
    static constexpr auto kDests = [] {
        auto dests = makeModDests<kDestCount, ParamId>(kParamTable);
        Adjust{}(dests);
        return dests;
    }();
    static constexpr auto kDestIndex = makeModDestIndex(kParamTable);

    using Routes = std::array<Route, kSlots>;
    using Sends = std::array<float, kSlots>;
    // Every source's value now, by source: -1..1 for a bipolar one, 0..1 otherwise.
    using SourceValues = std::array<double, static_cast<std::size_t>(Source::count)>;
    // Every destination's route sum, by destination.
    using Sums = std::array<double, static_cast<std::size_t>(kDestCount)>;

    static constexpr const DestInfo& destInfo(Dest dest) noexcept {
        return kDests[std::min(static_cast<std::size_t>(dest), kDests.size() - 1)];
    }
    static constexpr std::optional<Dest> destFor(ParamId id) noexcept {
        const auto index = static_cast<std::size_t>(id);
        if (index >= kDestIndex.size() || kDestIndex[index] < 0)
            return std::nullopt;
        return static_cast<Dest>(kDestIndex[index]);
    }
    static constexpr bool bipolar(Source source) noexcept {
        const auto index = static_cast<std::size_t>(source);
        return index < static_cast<std::size_t>(Source::count) && kSourceTable[index].bipolar;
    }

    // A route from `source` to `param`. A parameter that is not a destination gives an empty slot.
    static constexpr Route route(Source source, ParamId param, float amount, hba::dsp::MapCurve map = {},
                                 Source via = Source::off) noexcept {
        const auto dest = destFor(param);
        if (!dest)
            return {};
        Route out{source, *dest, amount, map};
        out.via = via;
        return out;
    }

    // Every destination's route sum for `values`, each route's send in `sends`.
    static Sums sums(const Routes& routes, const SourceValues& values, Sends& sends) noexcept HBA_NONBLOCKING {
        return modSums<static_cast<std::size_t>(kDestCount)>(routes, values, kSourceTable, sends);
    }
    static Sums sums(const Routes& routes, const SourceValues& values) noexcept HBA_NONBLOCKING {
        return modSums<static_cast<std::size_t>(kDestCount)>(routes, values, kSourceTable);
    }

    // One parameter as `sums` move it, as an engine plays it (kept in range; a wrapping one left unwrapped). A
    // parameter that is not a destination is itself.
    template <typename Params>
    static double moved(const Params& params, const Sums& sums, ParamId id) noexcept HBA_NONBLOCKING {
        const auto dest = destFor(id);
        if (!dest)
            return static_cast<double>(params[id]);
        return applyModulation(destInfo(*dest), static_cast<double>(params[id]), sums[static_cast<std::size_t>(*dest)]);
    }

    // `params` with every destination moved by `sums`, as an engine plays them.
    template <typename Params> static Params apply(const Params& params, const Sums& sums) noexcept HBA_NONBLOCKING {
        Params out = params;
        for (std::size_t d = 0; d < kDests.size(); ++d) {
            const auto& info = kDests[d];
            out[info.param] =
                static_cast<float>(applyModulation(info, static_cast<double>(params[info.param]), sums[d]));
        }
        return out;
    }

    // The same as a control shows them: wrapping destinations back in their range.
    template <typename Params> static Params shown(const Params& params, const Sums& sums) noexcept {
        return modulatedParams(params, kDests, sums);
    }

    // The range of a destination's route sum over every source's whole travel.
    static constexpr std::pair<double, double> bounds(const Routes& routes, Dest dest) noexcept {
        return modSumBounds(routes, dest, kSourceTable);
    }

    // `params` with every route at the low end of its travel, and at the high end, as an engine plays them: what a
    // reported tail must cover however the sources move. A parameter a route moves lies between the two.
    template <typename Params>
    static std::pair<Params, Params> ends(const Params& params, const Routes& routes) noexcept {
        Sums lowest{}, highest{};
        for (std::size_t d = 0; d < lowest.size(); ++d) {
            const auto [lo, hi] = bounds(routes, static_cast<Dest>(d));
            lowest[d] = lo;
            highest[d] = hi;
        }
        return {apply(params, lowest), apply(params, highest)};
    }
};

} // namespace hba::core
