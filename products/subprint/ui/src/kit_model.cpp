// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Subprint beyond its tables: its units and source tags, the scales with ticks of their
// own, the matrix's groups and the engine's telemetry.
#include "ln/dsp_law.h"
#include "ln/ui/model.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace ln::ui {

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
    case Unit::multiplier:
        return "\xc3\x97";
    default:
        return {};
    }
}

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::strataPitch, 12.0f, 1.0f, 8.0f);
    engrave(ParamId::strataFine, 50.0f, 10.0f);
    engrave(ParamId::grainStretch, 1.0f, 0.25f);
    engrave(ParamId::detune, 20.0f, 5.0f);
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::subPhase, 90.0f, 15.0f, 1.2f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

std::string_view Model::destGroup(int param) const {
    const auto id = static_cast<ParamId>(param);
    switch (id) {
    case ParamId::unison:
    case ParamId::detune:
    case ParamId::tone:
        return "Core";
    case ParamId::filt1Hz:
    case ParamId::filt1Res:
    case ParamId::filt1Keytrack:
        return "Filter 1";
    case ParamId::drive:
    case ParamId::asym:
        return "Drive";
    case ParamId::filt2Hz:
    case ParamId::filt2Res:
        return "Filter 2";
    case ParamId::genMix:
    case ParamId::strataPos:
    case ParamId::strataSpan:
    case ParamId::strataPitch:
    case ParamId::strataFine:
    case ParamId::strataFade:
    case ParamId::strataSplit:
    case ParamId::postDrive:
    case ParamId::postTone:
        return "Strata";
    case ParamId::grainLen:
    case ParamId::grainOverlap:
    case ParamId::grainStretch:
    case ParamId::grainShape:
    case ParamId::grainSpray:
    case ParamId::grainReverse:
    case ParamId::grainSpread:
        return "Grain";
    case ParamId::subLevel:
    case ParamId::subWarmth:
    case ParamId::subSplit:
    case ParamId::subPhase:
        return "Sub";
    case ParamId::disperse:
    case ParamId::density:
    case ParamId::width:
    case ParamId::outputGain:
    case ParamId::glide:
    case ParamId::attack:
    case ParamId::decay:
    case ParamId::sustain:
    case ParamId::release:
    case ParamId::ampVelocity:
        return "Space & Amp";
    default:
        return "Motion";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Core", "Filter 1", "Drive", "Filter 2", "Strata", "Grain", "Sub", "Space & Amp", "Motion"};
}

const std::vector<PrintTile>& Model::prints() const {
    static const std::vector<PrintTile> none;
    return none;
}

const PrintTile* Model::printRead() const {
    const auto& tiles = prints();
    if (tiles.empty())
        return nullptr;
    const int read = openPrint() > 0 ? openPrint() - 1 : tiles.back().generation;
    return read >= tiles.front().generation ? &tiles[static_cast<std::size_t>(read - tiles.front().generation)]
                                            : nullptr;
}

void Model::showOpenPrint(Visuals& visuals, const PrintRecipe& recipe, int root) const {
    constexpr double kPrintVelocity = 0.95;
    visuals.mod = modulationAt(recipe.params, recipe.routes, recipe.curves, {}, kPrintVelocity, root);
    for (std::size_t i = 0; i < kParams.size(); ++i) // what a print does not hold stays the live sound's
        if (const auto id = static_cast<ParamId>(i); !printHolds(id))
            visuals.mod.effective[i] = get(id);
    const auto* read = printRead();
    const auto region = read != nullptr ? law::strataRegion(recipe.params, read->samples, read->sampleRate, recipe.bpm)
                                        : law::StrataRegion{};
    visuals.loopStartNorm = visuals.playheadNorm = region.start;
    visuals.loopEndNorm = region.end;
    visuals.activeGrainCount = 0;
}

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& v = seen().mod;
    const auto i = static_cast<std::size_t>(m);
    return {v.modPhase[i], v.modClock[i], v.modValue[i], v.modTime[i]};
}

} // namespace ln::ui
