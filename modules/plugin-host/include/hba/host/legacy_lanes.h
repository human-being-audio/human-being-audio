// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Sessions the studio's lanes saved before Motion: Tract Form 2 and Subprint 1 kept four `lane{n}` rows, each
// with a Target choice where Motion has routes. migrateLegacyLanes opens one as Motion: each lane as Mod n, what
// its Target moved as routes from Mod n.

#include <hba/core/lane_params.h>
#include <hba/dsp/lane_math.h>

#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

namespace hba::host {

inline constexpr int kLegacyLaneCount = 4;

// The Length (hba::dsp::kLaneLengthLabels) and Feel (kLaneFeelLabels) that play an old lane's Rate
// (kLaneRateLabels): "1/8T" is 1/8 as a triplet.
struct LaneLengthFeel {
    int length = -1;
    int feel = -1;
};
constexpr LaneLengthFeel lengthFeelOfLegacyRate(std::size_t rate) {
    const double quarters = hba::dsp::kLaneRateQuarters[rate];
    for (const auto feel : {hba::dsp::LaneFeel::straight, hba::dsp::LaneFeel::triplet})
        for (std::size_t length = 0; length < hba::dsp::kLaneLengthQuarters.size(); ++length) {
            const double played =
                hba::dsp::kLaneLengthQuarters[length] * hba::dsp::kLaneFeelFactors[static_cast<std::size_t>(feel)];
            if (played > quarters * (1.0 - 1.0e-12) && played < quarters * (1.0 + 1.0e-12))
                return {static_cast<int>(length), static_cast<int>(feel)};
        }
    return {};
}
constexpr bool everyLegacyRatePlays() {
    for (std::size_t rate = 0; rate < hba::dsp::kLaneRateQuarters.size(); ++rate)
        if (lengthFeelOfLegacyRate(rate).length < 0)
            return false;
    return true;
}
static_assert(everyLegacyRatePlays(), "every old lane rate must be a Length and a Feel that play it");

// One destination an old Target choice moved in a product's `Matrix` (an hba::core::ModMatrix), and the route
// amount that moves it as far as a full-depth lane did.
template <typename Matrix> struct LegacyLaneMove {
    typename Matrix::Dest dest{};
    float amount = 0.0f; // 0: no destination
};
// What one Target choice moved: one destination, or two (Tract Form's Phase turned its voices opposite ways).
template <typename Matrix> using LegacyLaneTarget = std::array<LegacyLaneMove<Matrix>, 2>;

// The move of `param`, which a full-depth lane moved by `span` in the units its reach is in (octaves, degrees or
// its own units): as far, within a route's -1..1. Nothing for a parameter routes cannot reach.
template <typename Matrix>
constexpr LegacyLaneMove<Matrix> legacyLaneMove(typename Matrix::ParamId param, double span) {
    const int dest = Matrix::kDestIndex[static_cast<std::size_t>(param)];
    if (dest < 0)
        return {};
    const double reach = Matrix::kDests[static_cast<std::size_t>(dest)].reach;
    return {static_cast<typename Matrix::Dest>(dest), static_cast<float>(std::clamp(span / reach, -1.0, 1.0))};
}

template <typename Matrix, std::size_t T>
constexpr bool everyLegacyTargetMoves(const std::array<LegacyLaneTarget<Matrix>, T>& targets) {
    for (const auto& target : targets)
        if (target[0].amount == 0.0f)
            return false;
    return true;
}

// Rewrites a session the lanes saved, which `lane1Target` marks, as Motion's, and returns the routes it opens
// with: `routes` (those it would open with) with every Mod's routes replaced by its lane's, since the old
// session moved nothing else from them. `targets[t]` is what Target choice t moved. Where Motion's Depth is
// not bipolar (`bipolarDepth` false), a lane's negative depth turns its routes over instead. A product whose
// sends no longer carry the old Motion amount gives it as `depthScale`, which each Depth takes in. Fields the
// lanes had not (Feel but for triplets, Sustain, Loop, Speed, Swing) open at their defaults, as a session without
// them does. Any other session is left as it is, and nothing is returned. A session saved since Motion came in
// (`mod1On`) and still carrying its lanes, which the parameter state keeps, was converted when it was first opened:
// only the lanes are dropped.
template <typename Matrix, std::size_t T>
std::optional<typename Matrix::Routes> migrateLegacyLanes(juce::ValueTree& session, typename Matrix::Routes routes,
                                                          const std::array<LegacyLaneTarget<Matrix>, T>& targets,
                                                          int modCount, bool bipolarDepth, double depthScale = 1.0) {
    using Source = typename Matrix::Source;
    using Route = typename Matrix::Route;
    const auto row = [&](const juce::String& id) { return session.getChildWithProperty("id", id); };
    if (!row("lane1Target").isValid())
        return std::nullopt;
    if (row("mod1On").isValid()) {
        for (int i = session.getNumChildren(); --i >= 0;)
            if (session.getChild(i).getProperty("id").toString().startsWith("lane"))
                session.removeChild(i, nullptr);
        return std::nullopt;
    }

    const int firstMod = static_cast<int>(Source::mod1);
    for (auto& route : routes)
        if (const int source = static_cast<int>(route.source); source >= firstMod && source < firstMod + modCount)
            route = {};

    std::size_t freeSlot = 0;
    const auto place = [&](const Route& route) {
        while (freeSlot < routes.size() && routes[freeSlot].source != Source::off)
            ++freeSlot;
        if (freeSlot < routes.size())
            routes[freeSlot++] = route;
    };

    for (int lane = 0; lane < std::min(kLegacyLaneCount, modCount); ++lane) {
        const juce::String from = "lane" + juce::String(lane + 1);
        const juce::String to = "mod" + juce::String(lane + 1);
        const auto value = [&](const char* field) -> std::optional<double> {
            const auto node = row(from + field);
            if (!node.isValid() || !node.hasProperty("value"))
                return std::nullopt;
            return static_cast<double>(node.getProperty("value"));
        };
        const auto set = [&](const char* field, double v) {
            auto node = row(to + field);
            if (!node.isValid()) {
                node = juce::ValueTree("PARAM");
                node.setProperty("id", to + field, nullptr);
                session.appendChild(node, nullptr);
            }
            node.setProperty("value", v, nullptr);
        };

        for (const char* field : {"On", "Phase", "Shape", "Follow", "Ratio", "Mode", "Hz"})
            if (const auto v = value(field))
                set(field, *v);
        float sign = 1.0f;
        if (const auto depth = value("Depth")) {
            const double scaled = *depth * depthScale;
            sign = !bipolarDepth && scaled < 0.0 ? -1.0f : 1.0f;
            set("Depth", static_cast<double>(sign) * scaled);
        }
        if (const auto rate = value("Rate")) {
            const auto last = static_cast<long>(hba::dsp::kLaneRateQuarters.size()) - 1;
            const auto played =
                lengthFeelOfLegacyRate(static_cast<std::size_t>(std::clamp(std::lround(*rate), 0L, last)));
            set("Rate", played.length);
            set("Feel", played.feel);
        }
        if (const auto target = value("Target"))
            for (const auto& move :
                 targets[static_cast<std::size_t>(std::clamp(std::lround(*target), 0L, static_cast<long>(T) - 1))])
                if (move.amount != 0.0f)
                    place({.source = static_cast<Source>(firstMod + lane),
                           .dest = move.dest,
                           .amount = sign * move.amount});

        for (int i = session.getNumChildren(); --i >= 0;)
            if (session.getChild(i).getProperty("id").toString().startsWith(from))
                session.removeChild(i, nullptr);
    }
    return routes;
}

} // namespace hba::host
