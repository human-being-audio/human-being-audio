// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Kindred beyond its tables (kd/params.h, kd/modulation.h): the scales with ticks of
// their own, the matrix's groups, what plays at rest and the engine's report.
#include "kd/ui/model.h"

#include <hba/core/modulation.h>

#include <algorithm>
#include <cstddef>
#include <string>

namespace kd::ui {

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    for (int p = 0; p < kPadCount; ++p) {
        engrave(padParam(p, PadField::tune), 12.0f, 1.0f);
        engrave(padParam(p, PadField::level), 6.0f, 1.0f);
    }
    engrave(ParamId::tune, 12.0f, 1.0f);
    engrave(ParamId::bodyLevel, 6.0f, 1.0f);
    engrave(ParamId::airLevel, 6.0f, 1.0f);
    engrave(ParamId::level, 6.0f, 1.0f);
    engrave(ParamId::tempo, 10.0f, 1.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

// The routes applied with the sources at rest, held to the ranges, phases wrapped and speeds on their steps, as the
// engine plays them.
Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    Params rest = Matrix::apply(set, Matrix::sums(routes, sources));
    for (const auto& info : Matrix::kDests)
        if (info.scale == ModScale::wrap)
            rest[info.param] = static_cast<float>(hba::core::displayValue(info, static_cast<double>(rest[info.param])));
    for (int m = 0; m < kModCount; ++m) {
        const ParamId speed = modParam(m, ModField::speed);
        rest[speed] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(rest[speed])));
    }
    return rest;
}

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& v = visuals();
    const auto i = static_cast<std::size_t>(std::clamp(m, 0, kModCount - 1));
    return {v.modPhase[i], v.modClock[i], v.modSend[i], v.modTime[i]};
}

std::string Model::destName(int param) const {
    if (param < 0 || param >= kParamCount)
        return {};
    std::string name(spec(static_cast<ParamId>(param)).name);
    constexpr std::string_view kClosed = "Closed hat";
    if (name.starts_with(kClosed))
        name = "Hat" + name.substr(kClosed.size());
    return name;
}

std::string_view Model::destGroup(int param) const {
    const auto id = static_cast<ParamId>(param);
    if (const int pad = padOf(id); pad >= 0)
        return kPadNames[static_cast<std::size_t>(pad)];
    switch (spec(id).section) {
    case Section::motion:
        return "Motion";
    case Section::pattern:
    case Section::output:
        return "Output";
    default:
        return "Kit";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    std::vector<std::string> order{"Kit"};
    for (const auto name : kPadNames)
        order.emplace_back(name);
    order.emplace_back("Output");
    order.emplace_back("Motion");
    return order;
}

Region Model::playedRegion(int pad) const {
    const PadSound s = padSound(pad);
    return padRegion(playedParams(), pad, s.frames > 0.0 ? s.frames : 48000.0);
}
FileRegion Model::playedFileRegion(int pad) const { return fileRegion(playedRegion(pad), reversed(pad)); }

} // namespace kd::ui
