// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/model.h>

#include <algorithm>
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

} // namespace hba::kit
