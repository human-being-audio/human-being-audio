// SPDX-License-Identifier: AGPL-3.0-or-later
// What the studio kit reads of Continuum beyond its tables: its units and source tags, the scales with ticks of their
// own, the matrix's groups and the engine's telemetry.
#include "cn/ui/model.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace cn::ui {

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
    case Unit::cycles:
        return "div";
    default:
        return {};
    }
}

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::transportShift, 12.0f, 1.0f, 8.0f);
    engrave(ParamId::toneTilt, 6.0f, 1.0f);
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::echoRate, 4.0f, 1.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

std::string_view Model::destGroup(int param) const {
    const auto id = static_cast<ParamId>(param);
    switch (id) {
    case ParamId::morph:
    case ParamId::transportShift:
    case ParamId::phaseCoherence:
    case ParamId::otSharpness:
    case ParamId::ampLock:
    case ParamId::otFormant:
    case ParamId::feedback:
    case ParamId::cascadeBalance:
        return "Transport";
    case ParamId::corpusX:
    case ParamId::corpusY:
    case ParamId::corpusFollow:
    case ParamId::kernelLen:
    case ParamId::corpusDamp:
        return "Corpus";
    case ParamId::delayWarp:
    case ParamId::echoRate:
    case ParamId::sculptSpread:
    case ParamId::sculptAmpWeight:
    case ParamId::sculptPos:
        return "Sculpt";
    case ParamId::subSplit:
    case ParamId::transientBypass:
    case ParamId::transientSens:
    case ParamId::mix:
    case ParamId::outputGain:
        return "Guard";
    case ParamId::filterHz:
    case ParamId::filterRes:
    case ParamId::toneTilt:
    case ParamId::width:
    case ParamId::stereoDecor:
        return "Filter";
    default:
        return "Motion";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Transport", "Corpus", "Sculpt", "Guard", "Filter", "Motion"};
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

} // namespace cn::ui
