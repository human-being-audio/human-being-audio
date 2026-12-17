// SPDX-License-Identifier: GPL-3.0-or-later
// The modulation matrix every product shares: routes {source, destination, amount, response map, via}, the
// scales routes move parameters in, and the destination table derived from a product's parameter table.
// A product keeps only its own source enum and source table (names, polarity) and its parameter table;
// the engine that applies a route and the editor that draws it then read one definition.
//
// What a product provides:
// - a source enum with `off` (= 0) first and `count` last, and a table indexable by source with a
//   `bipolar` member (-1..1 when true, otherwise 0..1);
// - a parameter id enum, and a parameter table (std::array of specs, in id order) whose specs have
//   `kind` (an enum with `continuous`), `min`, `max`, `skew` (0 = logarithmic), `unit` (an enum with
//   `degrees`), `mod` (ModScale) and `modReach` (float; 0 = the default reach), and optionally
//   `timing` (ModTiming; block when absent).
//
// Header-only; everything an engine calls on the audio thread allocates nothing and is HBA_NONBLOCKING.
#pragma once

#include <hba/dsp/curve.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace hba::core {

// How a route moves a parameter. `automatic` decides from the parameter: a continuous one on a
// logarithmic scale moves by octaves, one in degrees wraps round, any other moves in its own units; a
// choice or toggle is not a destination. `none` keeps a continuous parameter out of reach.
enum class ModScale : std::uint8_t { automatic, none, linear, octaves, wrap };

// When the engine reads a destination, which decides what modulating it means:
// - `block`: once per processing block (or control period), shared by every voice: a bus effect follows
//   the newest voice's sources;
// - `sample`: every sample, per voice (pitch, a filter's frequency, a level);
// - `hit`: once, when a voice starts (a drum's modal shell, its strike position, its start phase): a
//   route to it is sampled at the hit, and the value the last hit took is what plays until the next.
enum class ModTiming : std::uint8_t { block, sample, hit };

// How far a full-depth route moves a logarithmic parameter when its table gives no reach.
inline constexpr double kDefaultOctaveReach = 2.0;

// A destination: what a route at amount 1 and a source at 1 moves, and how far. `reach` is in octaves
// when `scale` is octaves, in degrees (wrapping round) when it is wrap, otherwise in the parameter's own
// units. `min`/`max` are the parameter's range.
template <typename ParamId> struct ModDestInfo {
    ParamId param{};
    ModScale scale = ModScale::none;
    double reach = 0.0;
    double min = 0.0;
    double max = 1.0;
    ModTiming timing = ModTiming::block;
};

// A parameter's scale, resolved: never `automatic`.
template <typename Spec> constexpr ModScale modScaleOf(const Spec& s) {
    using Kind = decltype(s.kind);
    using UnitT = decltype(s.unit);
    // A stepped destination (grain tap count, for example) rounds the sum once, at the point of use.
    if constexpr (requires { s.steppedDestination; })
        if (s.steppedDestination)
            return ModScale::linear;
    if (s.kind != Kind::continuous || s.mod == ModScale::none)
        return ModScale::none;
    if (s.mod != ModScale::automatic)
        return s.mod;
    if (s.skew == 0.0f)
        return ModScale::octaves;
    return s.unit == UnitT::degrees ? ModScale::wrap : ModScale::linear;
}

template <typename Spec> constexpr ModTiming modTimingOf(const Spec& s) {
    if constexpr (requires { s.timing; })
        return s.timing;
    else
        return ModTiming::block;
}

// How far a full-depth route moves a parameter: its table's reach, else kDefaultOctaveReach on a
// logarithmic scale, else half its range.
template <typename Spec> constexpr double modReachOf(const Spec& s) {
    const ModScale scale = modScaleOf(s);
    if (s.modReach > 0.0f)
        return static_cast<double>(s.modReach);
    if (scale == ModScale::octaves)
        return kDefaultOctaveReach;
    return 0.5 * (static_cast<double>(s.max) - static_cast<double>(s.min));
}

template <typename Spec, std::size_t N> constexpr int countModDests(const std::array<Spec, N>& table) {
    int n = 0;
    for (const auto& s : table)
        n += modScaleOf(s) != ModScale::none ? 1 : 0;
    return n;
}

// The destinations, in table order: `Count` must be countModDests(table).
template <int Count, typename ParamId, typename Spec, std::size_t N>
constexpr std::array<ModDestInfo<ParamId>, static_cast<std::size_t>(Count)>
makeModDests(const std::array<Spec, N>& table) {
    std::array<ModDestInfo<ParamId>, static_cast<std::size_t>(Count)> out{};
    std::size_t n = 0;
    for (std::size_t i = 0; i < N; ++i) {
        const auto& s = table[i];
        const ModScale scale = modScaleOf(s);
        if (scale == ModScale::none)
            continue;
        out[n++] = {static_cast<ParamId>(i),    scale,         modReachOf(s), static_cast<double>(s.min),
                    static_cast<double>(s.max), modTimingOf(s)};
    }
    return out;
}

// Each parameter's destination index, or -1 for a parameter routes cannot reach.
template <typename Spec, std::size_t N>
constexpr std::array<int, N> makeModDestIndex(const std::array<Spec, N>& table) {
    std::array<int, N> out{};
    out.fill(-1);
    int n = 0;
    for (std::size_t i = 0; i < N; ++i)
        if (modScaleOf(table[i]) != ModScale::none)
            out[i] = n++;
    return out;
}

// A destination's base value (clamped to its range) in the domain routes add in: log2 of it for octaves,
// otherwise itself. An engine that smooths a destination smooths it in this domain.
template <typename ParamId>
inline double modDomain(const ModDestInfo<ParamId>& info, double base) noexcept HBA_NONBLOCKING {
    const double value = std::clamp(base, info.min, info.max);
    return info.scale == ModScale::octaves ? std::log2(value) : value;
}

// A destination's value from its base in that domain moved by `sum` (its routes' sends), in the
// parameter's units. Kept in range, except that a wrapping one is not wrapped: an engine plays the
// unwrapped phase so it never jumps (see displayValue).
template <typename ParamId>
inline double fromModDomain(const ModDestInfo<ParamId>& info, double domain, double sum) noexcept HBA_NONBLOCKING {
    const double moved = domain + info.reach * sum;
    switch (info.scale) {
    case ModScale::octaves:
        return std::clamp(std::exp2(moved), info.min, info.max);
    case ModScale::wrap:
        return moved;
    case ModScale::linear:
    case ModScale::automatic:
    case ModScale::none:
        break;
    }
    return std::clamp(moved, info.min, info.max);
}

// `base` moved by `sum`: fromModDomain(info, modDomain(info, base), sum). A destination nothing moves
// (`sum` exactly 0) plays exactly its base, clamped to its range: exp2(log2(x)) is not always x.
template <typename ParamId>
inline double applyModulation(const ModDestInfo<ParamId>& info, double base, double sum) noexcept HBA_NONBLOCKING {
    if (sum == 0.0)
        return std::clamp(base, info.min, info.max);
    return fromModDomain(info, modDomain(info, base), sum);
}

// A moved value as a parameter shows it: a wrapping destination back in its range.
template <typename ParamId>
inline double displayValue(const ModDestInfo<ParamId>& info, double value) noexcept HBA_NONBLOCKING {
    if (info.scale != ModScale::wrap)
        return value;
    const double range = info.max - info.min;
    return info.min + (value - info.min) - range * std::floor((value - info.min) / range);
}

// How much of a route its `via` source lets through, 0..1: a unipolar source (a macro, the wheel, an envelope)
// by its value; a bipolar one (an LFO, the bend) by its value brought into 0..1, so the route swells and fades
// with it and never turns over.
constexpr double viaGain(double value, bool bipolar) noexcept {
    const double gain = bipolar ? 0.5 + 0.5 * value : value;
    return gain < 0.0 ? 0.0 : gain > 1.0 ? 1.0 : gain;
}

// One matrix slot. A slot whose source is `off` (or whose amount is 0) does nothing.
template <typename Source, typename Dest> struct ModRoute {
    Source source = Source::off;
    Dest dest{};
    float amount = 0.0f; // -1..1
    // How the route bends its source before the amount scales it: empty, as every route starts, reads
    // the source as it is (bit-identical to a route without a map).
    hba::dsp::MapCurve map{};
    // A second source that scales what the route sends (viaGain): the wheel bringing an LFO's vibrato in, a
    // macro opening an envelope's reach. `off`, as every route starts, sends the route whole (bit-identical
    // to a route without one).
    Source via = Source::off;

    constexpr bool active() const { return source != Source::off && source < Source::count && amount != 0.0f; }
    constexpr bool scaled() const { return via != Source::off && via < Source::count; }
    bool operator==(const ModRoute&) const = default;
};

// What a route sends its destination for `values` (every source's value, indexed by source): its source
// through its map, times its amount, times what its via source lets through. Zero when the route is inactive;
// with an empty map and no via, exactly the source times the amount. `sources` is the product's source table
// (`sources[i].bipolar`).
template <typename Route, std::size_t NS, typename SourceTable>
inline double routeSend(const Route& route, const std::array<double, NS>& values,
                        const SourceTable& sources) noexcept HBA_NONBLOCKING {
    if (!route.active())
        return 0.0;
    const auto source = static_cast<std::size_t>(route.source);
    if (source >= NS)
        return 0.0;
    const double send =
        hba::dsp::mapSource(route.map, values[source], sources[source].bipolar) * static_cast<double>(route.amount);
    if (!route.scaled())
        return send;
    const auto via = static_cast<std::size_t>(route.via);
    return via < NS ? send * viaGain(values[via], sources[via].bipolar) : 0.0;
}

// The same send through a map baked into `table` (built from the route's map with the source's polarity;
// see ModMapTables), for routes read every sample. An empty map's table is straight through, so this is
// bit-identical to routeSend for it. This one does not know the via source's value: an engine whose routes
// carry one multiplies by viaGain itself, or calls the overload below.
template <typename Route>
inline double routeSendTable(const Route& route, const hba::dsp::MapTable& table,
                             double sourceValue) noexcept HBA_NONBLOCKING {
    return route.active() ? table(sourceValue) * static_cast<double>(route.amount) : 0.0;
}

template <typename Route, std::size_t NS, typename SourceTable>
inline double routeSendTable(const Route& route, const hba::dsp::MapTable& table, const std::array<double, NS>& values,
                             const SourceTable& sources) noexcept HBA_NONBLOCKING {
    const auto source = static_cast<std::size_t>(route.source);
    if (!route.active() || source >= NS)
        return 0.0;
    const double send = table(values[source]) * static_cast<double>(route.amount);
    if (!route.scaled())
        return send;
    const auto via = static_cast<std::size_t>(route.via);
    return via < NS ? send * viaGain(values[via], sources[via].bipolar) : 0.0;
}

// Every destination's route sum for `values`, and each route's send in `sends`. A route whose destination
// is out of range (a corrupt or old preset) sends nothing, as one whose source is out of range does.
template <std::size_t ND, typename Route, std::size_t NR, std::size_t NS, typename SourceTable>
inline std::array<double, ND> modSums(const std::array<Route, NR>& routes, const std::array<double, NS>& values,
                                      const SourceTable& sources,
                                      std::array<float, NR>& sends) noexcept HBA_NONBLOCKING {
    std::array<double, ND> sum{};
    for (std::size_t r = 0; r < NR; ++r) {
        const auto& route = routes[r];
        const auto dest = static_cast<std::size_t>(route.dest);
        const double send = dest < ND ? routeSend(route, values, sources) : 0.0;
        sends[r] = static_cast<float>(send);
        if (route.active() && dest < ND)
            sum[dest] += send;
    }
    return sum;
}

template <std::size_t ND, typename Route, std::size_t NR, std::size_t NS, typename SourceTable>
inline std::array<double, ND> modSums(const std::array<Route, NR>& routes, const std::array<double, NS>& values,
                                      const SourceTable& sources) noexcept HBA_NONBLOCKING {
    std::array<float, NR> sends{};
    return modSums<ND>(routes, values, sources, sends);
}

// Every destination's value as `sums` move it from `params` (indexable by parameter id), wrapping ones
// shown wrapped: what a control's modulation ring shows.
template <typename Params, typename ParamId, std::size_t ND>
inline Params modulatedParams(const Params& params, const std::array<ModDestInfo<ParamId>, ND>& dests,
                              const std::array<double, ND>& sums) noexcept {
    Params out = params;
    for (std::size_t d = 0; d < ND; ++d) {
        const auto& info = dests[d];
        out[info.param] = static_cast<float>(
            displayValue(info, applyModulation(info, static_cast<double>(params[info.param]), sums[d])));
    }
    return out;
}

// The range a route's send can take over its source's whole travel: its map's lowest and highest point
// (every segment runs monotonically between its points), or the source's own range, times the amount; with a
// via source, which can close the route, that range and nothing.
template <typename Route>
constexpr std::pair<double, double> routeSendBounds(const Route& route, bool bipolar) noexcept {
    if (!route.active())
        return {0.0, 0.0};
    double lo = bipolar ? -1.0 : 0.0, hi = 1.0;
    const int n = std::clamp(route.map.count, 0, hba::dsp::kMaxMapPoints);
    if (n > 0) {
        lo = hi = static_cast<double>(route.map.points[0].y);
        for (int i = 1; i < n; ++i) {
            const double y = static_cast<double>(route.map.points[static_cast<std::size_t>(i)].y);
            lo = std::min(lo, y);
            hi = std::max(hi, y);
        }
    }
    const double a = static_cast<double>(route.amount);
    const auto [low, high] = a >= 0.0 ? std::pair{lo * a, hi * a} : std::pair{hi * a, lo * a};
    return route.scaled() ? std::pair{std::min(low, 0.0), std::max(high, 0.0)} : std::pair{low, high};
}

// The range of a destination's route sum: the routes to `dest` at their extremes, added.
template <typename Route, std::size_t NR, typename Dest, typename SourceTable>
constexpr std::pair<double, double> modSumBounds(const std::array<Route, NR>& routes, Dest dest,
                                                 const SourceTable& sources) noexcept {
    double lo = 0.0, hi = 0.0;
    for (const auto& route : routes) {
        if (!route.active() || route.dest != dest)
            continue;
        const auto [a, b] = routeSendBounds(route, sources[static_cast<std::size_t>(route.source)].bipolar);
        lo += a;
        hi += b;
    }
    return {lo, hi};
}

// One map table per matrix slot, for engines that read routes every sample: rebuild whenever the routes
// change (no allocation; the audio thread may build them).
template <std::size_t NR> class ModMapTables {
  public:
    template <typename Route, typename SourceTable>
    void build(const std::array<Route, NR>& routes, const SourceTable& sources) noexcept HBA_NONBLOCKING {
        for (std::size_t r = 0; r < NR; ++r) {
            const auto& route = routes[r];
            const bool bipolar = route.active() && sources[static_cast<std::size_t>(route.source)].bipolar;
            tables_[r].build(route.map, bipolar);
        }
    }
    const hba::dsp::MapTable& operator[](std::size_t slot) const noexcept HBA_NONBLOCKING {
        return tables_[std::min(slot, NR - 1)];
    }

  private:
    std::array<hba::dsp::MapTable, NR> tables_{};
};

} // namespace hba::core
