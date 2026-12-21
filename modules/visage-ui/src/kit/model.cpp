// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/model.h>

#include <hba/core/param_math.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace hba::kit {

bool Model::setRateAndFeel(double quarters, std::span<const double> rates, int rateId, int feelId) {
    if (!(quarters > 0.0))
        return false;
    for (std::size_t feel = 0; feel < dsp::kLaneFeelFactors.size(); ++feel) {
        for (std::size_t rate = 0; rate < rates.size(); ++rate) {
            if (std::abs(rates[rate] * dsp::kLaneFeelFactors[feel] - quarters) > 1.0e-9)
                continue;
            for (const auto [id, value] :
                 {std::pair{rateId, static_cast<float>(rate)}, std::pair{feelId, static_cast<float>(feel)}}) {
                if (get(id) != value) {
                    beginJoined(id);
                    set(id, value);
                    end(id);
                }
            }
            return true;
        }
    }
    return false;
}

int Model::findRoute(int src, int dest) const {
    for (int i = 0; i < routeSlots(); ++i) {
        const Route r = route(i);
        if (r.source == src && r.dest == dest)
            return i;
    }
    return -1;
}

int Model::ensureRoute(int src, int dest, float amount) {
    int free = -1;
    for (int i = 0; i < routeSlots(); ++i) {
        const Route r = route(i);
        if (r.source == src && r.dest == dest)
            return i;
        if (free < 0 && r.source == kNoSource)
            free = i;
    }
    if (free < 0)
        return -1;
    beginMatrixEdit();
    setRoute(free, Route{src, dest, amount});
    endMatrixEdit();
    return free;
}

std::vector<RouteView> Model::routesTo(int param) const {
    std::vector<RouteView> out;
    wiredRoutes(param, out);
    if (reach(param) > 0.0f) {
        for (int i = 0; i < routeSlots(); ++i) {
            const Route r = route(i);
            if (r.source != kNoSource && r.dest == param)
                out.push_back({r.source, r.amount, i});
        }
    }
    return out;
}

bool Model::sourceMoves(int src, int param) const {
    for (const RouteView& r : routesTo(param)) {
        if (r.source == src)
            return true;
    }
    return false;
}

int Model::routeCount(int src) const {
    int n = 0;
    for (int i = 0; i < routeSlots(); ++i) {
        const Route r = route(i);
        if (r.source == src && std::abs(r.amount) > 0.005f)
            ++n;
    }
    return n + wiredRouteCount(src);
}

bool Model::anyRoutes() const {
    for (int i = 0; i < routeSlots(); ++i) {
        if (route(i).source != kNoSource)
            return true;
    }
    return false;
}

std::vector<int> Model::destinations() const {
    std::vector<int> out;
    for (int p = 0; p < paramCount(); ++p) {
        if (reach(p) > 0.0f)
            out.push_back(p);
    }
    return out;
}

std::vector<std::string> Model::destGroupOrder() const {
    std::vector<std::string> out;
    for (int p : destinations()) {
        const std::string group(destGroup(p));
        if (std::find(out.begin(), out.end(), group) == out.end())
            out.push_back(group);
    }
    return out;
}

bool Model::liveLevel(int src, float& value) const {
    if (isMacro(src)) { // a macro is where its control is, sounding or not
        value = get(macroParam(source(src).macro));
        return true;
    }
    return sourceLevel(src, value);
}

bool Model::mutates() const {
    for (int p = 0; p < paramCount(); ++p) {
        if (param(p).mutate > 0.0f)
            return true;
    }
    return false;
}

void Model::setMutateAmount(float amount) {
    mutateAmount_ = std::clamp(std::isfinite(amount) ? amount : hba::core::kMutateDefaultAmount, 0.0f, 1.0f);
}

bool Model::mutate() {
    // Two instances on one preset vary it differently from their first press.
    if (mutateSeed_ == 0u)
        mutateSeed_ = static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()) | 1u;
    // A variation the level limit refuses is drawn again, so a press is heard.
    MutateBefore before;
    for (int draw = 0; draw < hba::core::kMutateDrawsPerPress; ++draw) {
        mutateSeed_ = mutateSeed_ * 1664525u + 1013904223u;
        if (mutate(mutateSeed_, before))
            return true;
    }
    return false;
}

bool Model::mutate(std::uint32_t seed) {
    MutateBefore before;
    return mutate(seed, before);
}

bool Model::mutate(std::uint32_t seed, MutateBefore& before) {
    const int count = paramCount();
    std::vector<float> now(static_cast<std::size_t>(count));
    std::vector<int> marked;
    std::vector<hba::core::MutateSlot> slots;
    for (int p = 0; p < count; ++p) {
        const ParamInfo& info = param(p);
        now[static_cast<std::size_t>(p)] = get(p);
        if (info.mutate <= 0.0f || !inPlay(p))
            continue;
        const bool continuous = info.kind == Kind::continuous;
        marked.push_back(p);
        slots.push_back({hba::core::toNormalisedLogSkew(now[static_cast<std::size_t>(p)], info.min, info.max, info.def,
                                                        info.skew, continuous),
                         info.mutate, continuous ? 0 : static_cast<int>(std::lround(info.max - info.min)) + 1});
    }
    if (marked.empty())
        return false;
    // Only the values a variation moves are read back from their place on the control, so the rest stay exactly.
    const auto valuesAt = [&](std::span<const float> positions) {
        std::vector<float> values = now;
        bool moved = false;
        for (std::size_t k = 0; k < marked.size(); ++k) {
            if (positions[k] == slots[k].position)
                continue;
            const ParamInfo& info = param(marked[k]);
            values[static_cast<std::size_t>(marked[k])] = hba::core::fromNormalisedLogSkew(
                positions[k], info.min, info.max, info.def, info.skew, info.kind == Kind::continuous);
            moved = true;
        }
        if (moved)
            finishMutation(values);
        return values;
    };
    const auto drawn = hba::core::mutateWithinLevel(
        slots, mutateAmount(), seed, [&](std::span<const float> positions) -> std::optional<hba::core::Level> {
            const bool asIs = std::ranges::equal(positions, slots, {}, {}, &hba::core::MutateSlot::position);
            if (asIs && before)
                return *before;
            auto level = mutateLevel(valuesAt(positions));
            if (asIs)
                before = level;
            return level;
        });
    if (!drawn)
        return false;
    const std::vector<float> next = valuesAt(*drawn);
    std::vector<int> changed;
    for (int p = 0; p < count; ++p) {
        if (next[static_cast<std::size_t>(p)] != now[static_cast<std::size_t>(p)])
            changed.push_back(p);
    }
    if (changed.empty())
        return false;
    begin(changed.front());
    for (std::size_t i = 1; i < changed.size(); ++i)
        beginJoined(changed[i]);
    for (const int p : changed)
        set(p, next[static_cast<std::size_t>(p)]);
    for (const int p : changed)
        end(p);
    mutated();
    return true;
}

} // namespace hba::kit
