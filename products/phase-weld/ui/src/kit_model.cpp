// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Phase Weld beyond its tables: its units and source tags, the scales with ticks of their
// own, the matrix's groups and the engine's telemetry.
#include "cd/ui/model.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace cd::ui {

std::string_view Kit::unit(Unit unit) {
    switch (unit) {
    case Unit::percent:
        return "%";
    case Unit::ms:
        return "ms";
    case Unit::degrees:
        return "\xc2\xb0";
    case Unit::dB:
        return "dB";
    case Unit::hz:
        return "Hz";
    case Unit::semitones:
        return "st";
    case Unit::speed:
        return "x";
    default:
        return {};
    }
}

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::sensitivity, 12.0f, 3.0f);
    engrave(ParamId::keyTilt, 3.0f, 1.0f);
    engrave(ParamId::subPhaseDeg, 90.0f, 15.0f, 1.1f);
    engrave(ParamId::subGain, 6.0f, 1.0f);
    engrave(ParamId::duckFloorDb, 6.0f, 3.0f);
    engrave(ParamId::attractCeilDb, 3.0f, 1.0f);
    engrave(ParamId::toneTilt, 6.0f, 1.0f);
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::sineGain, 6.0f, 1.0f);
    engrave(ParamId::transGain, 6.0f, 1.0f);
    engrave(ParamId::noiseGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

std::string_view Model::destGroup(int param) const {
    const auto id = static_cast<ParamId>(param);
    switch (id) {
    case ParamId::force:
    case ParamId::sensitivity:
    case ParamId::attackMs:
    case ParamId::releaseMs:
    case ParamId::spread:
    case ParamId::focusLowHz:
    case ParamId::focusHighHz:
    case ParamId::keyTilt:
    case ParamId::duckFloorDb:
    case ParamId::attractCeilDb:
    case ParamId::stereoLink:
        return "Force-Field";
    case ParamId::parting:
    case ParamId::partWidth:
    case ParamId::partFreqHz:
    case ParamId::partSlope:
    case ParamId::magnetHarm:
    case ParamId::magnetGlue:
    case ParamId::perfX:
    case ParamId::perfY:
        return "Parting & Magnet";
    case ParamId::subLock:
    case ParamId::subFreq:
    case ParamId::subPhaseDeg:
    case ParamId::phaseSpeed:
    case ParamId::phaseConf:
    case ParamId::subDuck:
    case ParamId::subDuckRelMs:
    case ParamId::subGain:
        return "Sub Phase";
    case ParamId::stnFocus:
    case ParamId::sineWeight:
    case ParamId::transWeight:
    case ParamId::noiseWeight:
    case ParamId::sineGain:
    case ParamId::transGain:
    case ParamId::noiseGain:
    case ParamId::transPunch:
    case ParamId::bodyGlue:
    case ParamId::drive:
    case ParamId::driveTone:
        return "STN & Glue";
    case ParamId::filterHz:
    case ParamId::filterRes:
    case ParamId::toneTilt:
    case ParamId::width:
    case ParamId::mix:
    case ParamId::outputGain:
    case ParamId::autoGain:
        return "Master";
    default:
        return "Motion";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Force-Field", "Parting & Magnet", "Sub Phase", "STN & Glue", "Master", "Motion"};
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

float Model::played(int id) {
    const float value = TypedModel::played(id);
    if (sounding())
        return value;
    if (id == static_cast<int>(ParamId::force))
        return std::clamp(value + 0.45f * get(ParamId::perfX), -1.0f, 1.0f);
    if (id == static_cast<int>(ParamId::parting))
        return std::clamp(value + 0.45f * get(ParamId::perfY), 0.0f, 1.0f);
    return value;
}

} // namespace cd::ui
