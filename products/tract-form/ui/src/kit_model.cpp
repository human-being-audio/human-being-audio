// What the studio kit reads of Tract Form beyond its tables: its units and source tags, the scales with ticks of their
// own, the matrix's groups and the engine's telemetry.
#include "tf/ui/model.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace tf::ui {

std::string_view Kit::unit(Unit unit) {
    switch (unit) {
    case Unit::percent:
        return "%";
    case Unit::ms:
        return "ms";
    case Unit::cents:
        return "ct";
    case Unit::degrees:
        return "\xc2\xb0";
    case Unit::dB:
        return "dB";
    case Unit::hz:
        return "Hz";
    case Unit::semitones:
        return "st";
    default:
        return {};
    }
}

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::tractShift, 12.0f, 1.0f, 9.0f); // octaves of semitones
    engrave(ParamId::punchAmt, 12.0f, 1.0f, 9.0f);
    engrave(ParamId::aDetune, 25.0f, 5.0f);
    engrave(ParamId::bDetune, 25.0f, 5.0f);
    engrave(ParamId::midGain, 6.0f, 1.0f);
    engrave(ParamId::sideGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::crossFm, 0.5f, 0.25f);
    engrave(ParamId::glideCurve, 0.5f, 0.25f);
    engrave(ParamId::fEnvCutoff, 0.5f, 0.25f);
    engrave(ParamId::fEnvTract, 0.5f, 0.25f);
    for (ParamId id : {ParamId::aPhase, ParamId::bPhase, ParamId::fit})
        engrave(id, 90.0f, 15.0f, 1.2f);
}

std::string_view Model::destGroup(int param) const {
    const auto id = static_cast<ParamId>(param);
    switch (id) {
    case ParamId::coupling:
    case ParamId::aDetune:
    case ParamId::bDetune:
    case ParamId::aRatio:
    case ParamId::bRatio:
    case ParamId::aPhase:
    case ParamId::bPhase:
    case ParamId::aPm:
    case ParamId::bPm:
    case ParamId::aShape:
    case ParamId::bShape:
    case ParamId::oscBalance:
    case ParamId::spread:
    case ParamId::fbAmount:
    case ParamId::beat:
    case ParamId::punchAmt:
    case ParamId::punchMs:
    case ParamId::reeseCross:
    case ParamId::crossFm:
    case ParamId::drift:
        return "Voices";
    case ParamId::glide:
    case ParamId::glideCurve:
    case ParamId::ampAttack:
    case ParamId::ampDecay:
    case ParamId::ampSustain:
    case ParamId::ampRelease:
    case ParamId::ampVelocity:
    case ParamId::fEnvAttack:
    case ParamId::fEnvDecay:
    case ParamId::fEnvSustain:
    case ParamId::fEnvRelease:
    case ParamId::fEnvCutoff:
    case ParamId::fEnvTract:
    case ParamId::fEnvVel:
        return "Play";
    case ParamId::tract:
    case ParamId::vowelA:
    case ParamId::vowelB:
    case ParamId::morphX:
    case ParamId::morphY:
    case ParamId::tractShift:
    case ParamId::tractQ:
    case ParamId::unvoiced:
        return "Tract";
    case ParamId::warp:
    case ParamId::drive:
    case ParamId::asym:
    case ParamId::weight:
        return "Fold";
    case ParamId::cutoff:
    case ParamId::filterKeytrack:
    case ParamId::filterRes:
    case ParamId::filterDrive:
    case ParamId::filter2Cutoff:
    case ParamId::filter2Res:
    case ParamId::filterMix:
        return "Filter";
    case ParamId::sculpt:
    case ParamId::sculptDepth:
    case ParamId::sculptSpread:
    case ParamId::sculptRes:
    case ParamId::chorus:
    case ParamId::chorusRate:
    case ParamId::air:
        return "Sculpt";
    case ParamId::subSplit:
    case ParamId::fit:
    case ParamId::subWarmth:
    case ParamId::subLevel:
    case ParamId::subFuse:
    case ParamId::growlLevel:
    case ParamId::xover:
        return "Sub";
    case ParamId::width:
    case ParamId::midGain:
    case ParamId::sideGain:
    case ParamId::squash:
    case ParamId::ceiling:
        return "Output";
    default:
        return "Movement";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Play", "Voices", "Tract", "Fold", "Filter", "Sculpt", "Sub", "Output", "Movement"};
}

float Model::curveDepth(int index) const {
    auto& model = const_cast<Model&>(*this);
    return model.played(static_cast<int>(modParam(index, ModField::depth))) *
           model.played(static_cast<int>(ParamId::motion));
}

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& v = seen().mod;
    const auto i = static_cast<std::size_t>(m);
    return {v.modPhase[i], v.modClock[i], v.modValue[i], v.modTime[i]};
}

} // namespace tf::ui
