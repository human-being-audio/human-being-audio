// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Backplane beyond its tables: its units and source tags, the scales with ticks of their
// own, the matrix's groups and the engine's telemetry.
#include "bn/ui/model.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace bn::ui {

std::string_view Kit::unit(Unit unit) {
    switch (unit) {
    case Unit::percent:
        return "%";
    case Unit::degrees:
        return "\xc2\xb0";
    case Unit::dB:
        return "dB";
    case Unit::hz:
        return "Hz";
    default:
        return {};
    }
}

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::toneTilt, 6.0f, 1.0f);
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::laneAGain, 6.0f, 1.0f);
    engrave(ParamId::laneBGain, 6.0f, 1.0f);
    engrave(ParamId::laneCGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

std::string_view Model::destGroup(int param) const {
    const auto id = static_cast<ParamId>(param);
    switch (id) {
    case ParamId::splitFocus:
    case ParamId::splitLowHz:
    case ParamId::splitHighHz:
    case ParamId::perfX:
    case ParamId::perfY:
    case ParamId::busFeedback:
    case ParamId::curveDrive:
        return "Split & LUT";
    case ParamId::laneAAmt1:
    case ParamId::laneATone1:
    case ParamId::laneAChar1:
    case ParamId::laneAAmt2:
    case ParamId::laneATone2:
    case ParamId::laneAChar2:
    case ParamId::laneAGain:
    case ParamId::laneAWidth:
        return "Lane A";
    case ParamId::laneBAmt1:
    case ParamId::laneBTone1:
    case ParamId::laneBChar1:
    case ParamId::laneBAmt2:
    case ParamId::laneBTone2:
    case ParamId::laneBChar2:
    case ParamId::laneBGain:
    case ParamId::laneBWidth:
        return "Lane B";
    case ParamId::laneCAmt1:
    case ParamId::laneCTone1:
    case ParamId::laneCChar1:
    case ParamId::laneCAmt2:
    case ParamId::laneCTone2:
    case ParamId::laneCChar2:
    case ParamId::laneCGain:
    case ParamId::laneCWidth:
        return "Lane C";
    case ParamId::filterHz:
    case ParamId::filterRes:
    case ParamId::toneTilt:
    case ParamId::subSplit:
    case ParamId::width:
    case ParamId::mix:
    case ParamId::outputGain:
        return "Master";
    default:
        return "Motion";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Split & LUT", "Lane A", "Lane B", "Lane C", "Master", "Motion"};
}

float Model::reportedPlayed(ParamId id) const {
    const auto dest = modDestFor(id);
    return dest ? seen().playedDests[static_cast<std::size_t>(*dest)] : get(id);
}

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& v = seen();
    const auto i = static_cast<std::size_t>(m);
    return {v.modPhases[i], v.modClocks[i], v.sourceValues[static_cast<std::size_t>(modulatorSource(m))],
            v.modTimes[i]};
}

} // namespace bn::ui
