// SPDX-License-Identifier: AGPL-3.0-or-later
// The studio kit's view of Valence: its parameter table, modulation sources and matrix, and the
// routes its LFO and envelope pages wire in on their own.
#include "vl/ui/model.h"

#include "kit_model.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace vl::ui {

namespace {

hba::kit::Kind kindOf(ParamKind k) {
    switch (k) {
    case ParamKind::toggle:
        return hba::kit::Kind::toggle;
    case ParamKind::choice:
        return hba::kit::Kind::choice;
    default:
        return hba::kit::Kind::continuous;
    }
}

const std::array<hba::kit::ParamInfo, kParamCount>& paramTable() {
    static const auto table = [] {
        std::array<hba::kit::ParamInfo, kParamCount> t{};
        for (std::size_t i = 0; i < kParamCount; ++i) {
            const ParamSpec& s = kParams[i];
            auto& p = t[i];
            p.key = s.key;
            p.name = s.name;
            p.kind = kindOf(s.kind);
            p.min = s.min;
            p.max = s.max;
            p.def = s.def;
            p.skew = s.skew;
            p.unit = s.unit;
            p.choices = s.choices;
        }
        // Scales read in their own terms rather than in tenths of the range.
        const auto engrave = [&t](ParamId id, float major, float minor, float pxPerUnit = 0.0f) {
            auto& p = t[static_cast<std::size_t>(id)];
            p.major = major;
            p.minor = minor;
            p.pxPerUnit = pxPerUnit;
        };
        engrave(ParamId::osc2Semi, 12.0f, 1.0f, 9.0f); // octaves of semitones
        engrave(ParamId::outputGain, 6.0f, 1.0f);
        engrave(ParamId::hyperDensity, 1.0f, 0.25f);
        engrave(ParamId::osc2Fine, 25.0f, 5.0f);
        return t;
    }();
    return table;
}

int choice(const Model& model, ParamId id) { return static_cast<int>(std::lround(model.get(id))); }

// The controls each LFO's own destination moves (its page sets these, not the matrix).
std::vector<ParamId> lfo1Targets(const Model& model) {
    switch (static_cast<Lfo1Dest>(choice(model, ParamId::lfo1Dest))) {
    case Lfo1Dest::cutoff1:
        return {ParamId::cutoff1};
    case Lfo1Dest::cutoffBoth:
        return {ParamId::cutoff1, ParamId::cutoff2};
    case Lfo1Dest::wtMorph:
        return {ParamId::wtMorph};
    case Lfo1Dest::hyperDetune:
        return {ParamId::hyperDetune};
    case Lfo1Dest::shapePw:
        return {ParamId::osc1Shape};
    case Lfo1Dest::filterBalance:
        return {ParamId::filterBalance};
    case Lfo1Dest::drive:
        return {ParamId::drive};
    default:
        return {};
    }
}

std::vector<ParamId> lfo2Targets(const Model& model) {
    switch (static_cast<Lfo2Dest>(choice(model, ParamId::lfo2Dest))) {
    case Lfo2Dest::wtMorph:
        return {ParamId::wtMorph};
    case Lfo2Dest::cutoff2:
        return {ParamId::cutoff2};
    case Lfo2Dest::osc2Pitch:
        return {ParamId::osc2Semi};
    case Lfo2Dest::shapePw:
        return {ParamId::osc1Shape};
    case Lfo2Dest::fmAmount:
        return {ParamId::fmAmount};
    case Lfo2Dest::res1:
        return {ParamId::res1};
    default:
        return {};
    }
}

bool contains(const std::vector<ParamId>& list, ParamId id) {
    return std::find(list.begin(), list.end(), id) != list.end();
}

// Some LFO destinations hand the LFO's depth control to the filter envelope instead.
bool lfo1FeedsEnvelope(const Model& model) {
    const auto dest = static_cast<Lfo1Dest>(choice(model, ParamId::lfo1Dest));
    return dest == Lfo1Dest::envMorph || dest == Lfo1Dest::envDrive;
}

bool lfo2FeedsEnvelope(const Model& model) {
    const auto dest = static_cast<Lfo2Dest>(choice(model, ParamId::lfo2Dest));
    return dest == Lfo2Dest::envFm || dest == Lfo2Dest::envSync || dest == Lfo2Dest::envPitch;
}

std::string_view tagOf(ModSource source) {
    switch (source) {
    case ModSource::velocity:
        return "Vel";
    case ModSource::modWheel:
        return "Wheel";
    case ModSource::aftertouch:
        return "AT";
    case ModSource::timbre:
        return "Slide";
    case ModSource::keyTrack:
        return "Key";
    case ModSource::envAmp:
        return "Env A";
    case ModSource::envFilt:
        return "Env F";
    case ModSource::lfo1:
        return "LFO 1";
    case ModSource::lfo2:
        return "LFO 2";
    case ModSource::macro1:
        return "M1";
    case ModSource::macro2:
        return "M2";
    case ModSource::macro3:
        return "M3";
    case ModSource::macro4:
        return "M4";
    case ModSource::macro5:
        return "M5";
    case ModSource::macro6:
        return "M6";
    case ModSource::macro7:
        return "M7";
    case ModSource::macro8:
        return "M8";
    default:
        return "Matrix";
    }
}

// Every destination has its own id: its control's parameter, or, for the few with no control of their
// own (Pan, Phaser Hz), an id past the parameters.
int destId(ModDest d) {
    const auto info = modDestInfo(d);
    return info.param == ParamId::count ? static_cast<int>(kParamCount) + static_cast<int>(d)
                                        : static_cast<int>(info.param);
}

std::optional<ModDest> destOf(int id) {
    if (id >= static_cast<int>(kParamCount)) {
        const int d = id - static_cast<int>(kParamCount);
        return d < static_cast<int>(ModDest::count) ? std::optional<ModDest>(static_cast<ModDest>(d)) : std::nullopt;
    }
    return id >= 0 ? modDestFor(static_cast<ParamId>(id)) : std::nullopt;
}

const TelemetrySnapshot& telemetry(const Model& model) {
    return const_cast<Model&>(model).visuals(); // reading the latest snapshot changes nothing
}

} // namespace

const hba::kit::ParamInfo& Model::param(int id) const {
    return paramTable()[static_cast<std::size_t>(std::clamp(id, 0, static_cast<int>(kParamCount) - 1))];
}

std::string Model::format(int id, float real) const { return formatValue(spec(static_cast<ParamId>(id)), real); }

std::optional<float> Model::parse(int id, std::string_view text) const {
    return parseValueText(spec(static_cast<ParamId>(id)), text);
}

hba::kit::SourceInfo Model::source(int s) const {
    const auto source = static_cast<ModSource>(std::clamp(s, 0, static_cast<int>(ModSource::count) - 1));
    hba::kit::SourceInfo info;
    info.name = modSourceName(source);
    info.tag = tagOf(source);
    info.bipolar = source == ModSource::lfo1 || source == ModSource::lfo2 || source == ModSource::timbre ||
                   source == ModSource::keyTrack;
    const int k = s - static_cast<int>(ModSource::macro1);
    info.macro = k >= 0 && k < kMacroCount ? k : -1;
    return info;
}

bool Model::sourceLevel(int s, float& value) const {
    const auto& tel = telemetry(*this);
    switch (static_cast<ModSource>(s)) {
    case ModSource::lfo1:
        value = tel.lfo1Value;
        return tel.sounding;
    case ModSource::lfo2:
        value = tel.lfo2Value;
        return tel.sounding;
    case ModSource::envAmp:
        value = tel.envAmpValue;
        return tel.sounding;
    case ModSource::envFilt:
        value = tel.envFiltValue;
        return tel.sounding;
    default:
        return false;
    }
}

// The engine's reach (octaves or units) as a share of the control's whole range.
float Model::reach(int param) const {
    const auto dest = destOf(param);
    if (!dest)
        return 0.0f;
    const auto info = modDestInfo(*dest);
    if (info.param == ParamId::count)
        return 0.5f;
    const auto& s = spec(info.param);
    const bool log = s.skew == 0.0f && s.min > 0.0f;
    const double span =
        log ? std::log2(static_cast<double>(s.max) / static_cast<double>(s.min)) : static_cast<double>(s.max - s.min);
    // A destination always reaches some way, so "is a destination" and "reach > 0" agree.
    return span > 0.0 ? std::max(1.0e-6f, static_cast<float>(info.reach / span)) : 1.0e-6f;
}

std::string_view Model::destGroup(int param) const {
    const auto dest = destOf(param);
    return dest ? std::string_view(vl::ui::destGroup(*dest)) : std::string_view{};
}

std::string Model::destName(int param) const {
    if (const auto dest = destOf(param))
        return std::string(modDestName(*dest));
    return param >= 0 && param < static_cast<int>(kParamCount) ? std::string(spec(static_cast<ParamId>(param)).name)
                                                               : std::string{};
}

// An empty slot keeps the destination it last had, as the matrix page shows it.
hba::kit::Route Model::route(int slot) const {
    const ModSlot s = modSlot(slot);
    return {static_cast<int>(s.source), destId(s.dest), s.amount};
}

void Model::setRoute(int slot, const hba::kit::Route& route) {
    const auto dest = destOf(route.dest);
    if (route.source == hba::kit::kNoSource && !dest) {
        setModSlot(slot, ModSlot{});
        return;
    }
    if (!dest)
        return; // not a destination: nothing to route to
    setModSlot(slot, ModSlot{static_cast<ModSource>(route.source), *dest, route.amount});
}

void Model::wiredRoutes(int param, std::vector<hba::kit::RouteView>& out) const {
    const auto id = static_cast<ParamId>(param);
    const float a1 = get(ParamId::lfo1Amt), a2 = get(ParamId::lfo2Amt);
    float envelope = 0.0f;
    if (id == ParamId::cutoff1 || id == ParamId::cutoff2)
        envelope = get(ParamId::filtEnvAmt);
    const auto d1 = static_cast<Lfo1Dest>(choice(*this, ParamId::lfo1Dest));
    const auto d2 = static_cast<Lfo2Dest>(choice(*this, ParamId::lfo2Dest));
    if ((id == ParamId::wtMorph && d1 == Lfo1Dest::envMorph) || (id == ParamId::drive && d1 == Lfo1Dest::envDrive))
        envelope = a1;
    if ((id == ParamId::fmAmount && d2 == Lfo2Dest::envFm) || (id == ParamId::syncAmount && d2 == Lfo2Dest::envSync))
        envelope = a2;
    if (std::abs(envelope) > 0.005f)
        out.push_back({static_cast<int>(ModSource::envFilt), std::clamp(envelope, -1.0f, 1.0f), -1});
    if (std::abs(a1) > 0.005f && contains(lfo1Targets(*this), id))
        out.push_back({static_cast<int>(ModSource::lfo1), std::clamp(a1, -1.0f, 1.0f), -1});
    if (std::abs(a2) > 0.005f && contains(lfo2Targets(*this), id))
        out.push_back({static_cast<int>(ModSource::lfo2), std::clamp(a2, -1.0f, 1.0f), -1});
}

int Model::wiredRouteCount(int s) const {
    const auto source = static_cast<ModSource>(s);
    const bool l1 = std::abs(get(ParamId::lfo1Amt)) > 0.005f, l2 = std::abs(get(ParamId::lfo2Amt)) > 0.005f;
    const bool env1 = lfo1FeedsEnvelope(*this), env2 = lfo2FeedsEnvelope(*this);
    int n = 0;
    if (source == ModSource::envFilt)
        n += (std::abs(get(ParamId::filtEnvAmt)) > 0.005f ? 1 : 0) + (l1 && env1 ? 1 : 0) + (l2 && env2 ? 1 : 0);
    if (source == ModSource::lfo1 && l1 && !env1)
        ++n;
    if (source == ModSource::lfo2 && l2 && !env2)
        ++n;
    return n;
}

float Model::wiredKey() const {
    return get(ParamId::lfo1Dest) * 1.7f + get(ParamId::lfo1Amt) * 5.1f + get(ParamId::lfo2Dest) * 2.3f +
           get(ParamId::lfo2Amt) * 6.7f + get(ParamId::filtEnvAmt) * 9.1f;
}

bool Model::sounding() const { return telemetry(*this).sounding; }

std::vector<int> Model::destinations() const {
    std::vector<int> out;
    for (int d = 0; d < static_cast<int>(ModDest::count); ++d)
        out.push_back(destId(static_cast<ModDest>(d)));
    return out;
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Oscillators", "Filters", "Envelopes", "LFOs", "Effects", "Voice"};
}

namespace {
ParamId lfoShapeParam(int index) { return index == 0 ? ParamId::lfo1Shape : ParamId::lfo2Shape; }
} // namespace

bool Model::curvePlayed(int index) const {
    return isLfoCustom(static_cast<int>(std::lround(get(lfoShapeParam(index)))));
}

// Switches the LFO to its drawn shape inside the edit already begun, so one Undo takes back both.
void Model::playCurve(int index) {
    if (curvePlayed(index))
        return;
    const ParamId id = lfoShapeParam(index);
    beginJoined(id);
    set(id, static_cast<float>(LfoShape::syncCustom));
    end(id);
}

float Model::curvePhase(int index) const {
    const auto& tel = telemetry(*this);
    return index == 0 ? tel.lfo1Phase : tel.lfo2Phase;
}

std::vector<hba::kit::Shape> Model::userShapes() const { return userCurves(); }
bool Model::setUserShapes(const std::vector<hba::kit::Shape>& shapes) { return setUserCurves(shapes); }

const char* destGroup(ModDest dest) {
    switch (dest) {
    case ModDest::hyperDetune:
    case ModDest::hyperDensity:
    case ModDest::hyperSpread:
    case ModDest::wtMorph:
    case ModDest::osc1Shape:
    case ModDest::osc2Pitch:
    case ModDest::osc2Fine:
    case ModDest::fmAmount:
    case ModDest::syncAmount:
    case ModDest::ringMod:
    case ModDest::oscBalance:
    case ModDest::subLevel:
    case ModDest::noiseLevel:
        return "Oscillators";
    case ModDest::cutoff1:
    case ModDest::cutoff2:
    case ModDest::res1:
    case ModDest::res2:
    case ModDest::drive:
    case ModDest::filterBalance:
    case ModDest::keyTrack:
    case ModDest::filtEnvAmt:
        return "Filters";
    case ModDest::ampAttack:
    case ModDest::ampDecay:
    case ModDest::ampSustain:
    case ModDest::ampRelease:
    case ModDest::filtAttack:
    case ModDest::filtDecay:
    case ModDest::filtSustain:
    case ModDest::filtRelease:
        return "Envelopes";
    case ModDest::lfo1Rate:
    case ModDest::lfo1Amt:
    case ModDest::lfo2Rate:
    case ModDest::lfo2Amt:
        return "LFOs";
    case ModDest::phaserMix:
    case ModDest::phaserRate:
    case ModDest::phaserFreq:
    case ModDest::chorusMix:
    case ModDest::delayMix:
    case ModDest::delayTime:
    case ModDest::reverbMix:
    case ModDest::reverbDecay:
        return "Effects";
    default:
        return "Voice";
    }
}

MotionTab sourcePage(int source) {
    switch (static_cast<ModSource>(source)) {
    case ModSource::envAmp:
        return MotionTab::ampEnv;
    case ModSource::envFilt:
        return MotionTab::filtEnv;
    case ModSource::lfo1:
        return MotionTab::lfo1;
    case ModSource::lfo2:
        return MotionTab::lfo2;
    default:
        return MotionTab::matrix;
    }
}

} // namespace vl::ui
