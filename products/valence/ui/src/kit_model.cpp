// SPDX-License-Identifier: AGPL-3.0-or-later
// The studio kit's view of Valence: its parameter table, modulation sources and matrix, and the
// routes its LFO and envelope pages wire in on their own.
#include "vl/ui/model.h"

#include "kit_model.h"

#include <hba/dsp/lane_math.h>
#include <hba/ui/movement_edit.h>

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
    info.bipolar = modSourceBipolar(source); // the engine's own table, so the editor draws what it plays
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
    return {static_cast<int>(s.source), destId(s.dest), s.amount, s.map};
}

void Model::setRoute(int slot, const hba::kit::Route& route) {
    const auto dest = destOf(route.dest);
    if (route.source == hba::kit::kNoSource && !dest) {
        setModSlot(slot, ModSlot{});
        return;
    }
    if (!dest)
        return; // not a destination: nothing to route to
    setModSlot(slot, ModSlot{static_cast<ModSource>(route.source), *dest, route.amount, route.map});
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
// Each LFO's parameters, by lane.
struct LfoIds {
    ParamId shape, mode, length, feel, rate, speed, phase, swing, sustain, loop, dest, amt;
};
LfoIds lfoIds(int index) {
    if (index == 0)
        return {ParamId::lfo1Shape,   ParamId::lfo1Mode,  ParamId::lfo1Length, ParamId::lfo1Feel,
                ParamId::lfo1Rate,    ParamId::lfo1Speed, ParamId::lfo1Phase,  ParamId::lfo1Swing,
                ParamId::lfo1Sustain, ParamId::lfo1Loop,  ParamId::lfo1Dest,   ParamId::lfo1Amt};
    return {ParamId::lfo2Shape,   ParamId::lfo2Mode,  ParamId::lfo2Length, ParamId::lfo2Feel,
            ParamId::lfo2Rate,    ParamId::lfo2Speed, ParamId::lfo2Phase,  ParamId::lfo2Swing,
            ParamId::lfo2Sustain, ParamId::lfo2Loop,  ParamId::lfo2Dest,   ParamId::lfo2Amt};
}
std::size_t laneIndex(int index) { return static_cast<std::size_t>(std::clamp(index, 0, kLfoLaneCount - 1)); }
hba::dsp::LaneWaveform lfoShape(const Model& model, int index) {
    return static_cast<hba::dsp::LaneWaveform>(
        std::clamp(choice(model, lfoIds(index).shape), 0, static_cast<int>(hba::dsp::LaneWaveform::adsr)));
}
Params currentParams(const Model& model) {
    Params p;
    for (std::size_t i = 0; i < kParamCount; ++i)
        p.values[i] = model.get(static_cast<ParamId>(i));
    return p;
}
} // namespace

bool Model::curvePlayed(int index) const { return lfoShape(*this, index) == hba::dsp::LaneWaveform::custom; }

// Switches the LFO to its drawn shape inside the edit already begun, so one Undo takes back both.
void Model::playCurve(int index) {
    if (curvePlayed(index))
        return;
    const ParamId id = lfoIds(index).shape;
    beginJoined(id);
    set(id, static_cast<float>(hba::dsp::LaneWaveform::custom));
    end(id);
}

float Model::curvePhase(int index) const {
    const auto& tel = telemetry(*this);
    if (!tel.sounding)
        return -1.0f;
    return index == 0 ? tel.lfo1Phase : tel.lfo2Phase;
}

// While a note sounds, the time as the engine played it this block (routes moving its speed, phase and swing
// included); silent, the time the controls set. Both from lfoTime, which the engine plays.
std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    if (index < 0 || index >= kLfoLaneCount)
        return std::nullopt;
    const auto& tel = telemetry(*this);
    if (tel.sounding)
        return tel.lfoTime[laneIndex(index)];
    return lfoTime(currentParams(*this), index);
}

bool Model::curveClock(int index, double& clock) const {
    const auto& tel = telemetry(*this);
    if (!tel.sounding || index < 0 || index >= kLfoLaneCount)
        return false;
    clock = tel.lfoClock[laneIndex(index)];
    return true;
}

bool Model::curveSend(int index, float& value) const {
    const auto& tel = telemetry(*this);
    if (!tel.sounding || index < 0 || index >= kLfoLaneCount)
        return false;
    value = tel.lfoSend[laneIndex(index)];
    return true;
}

// The depth the engine applies while it sounds (routes to the depth included), as set otherwise.
float Model::curveDepth(int index) const {
    const auto& tel = telemetry(*this);
    return tel.sounding ? tel.lfoDepth[laneIndex(index)] : get(lfoIds(index).amt);
}

std::string Model::stockName(int index) const {
    const auto& s = spec(lfoIds(index).shape);
    return std::string(s.choices[static_cast<std::size_t>(lfoShape(*this, index))]);
}

// The built-in wave, from the shared formula the engine plays. Drift is new every cycle: no one picture.
bool Model::stockValue(int index, double phase, float& value) const {
    const auto shape = lfoShape(*this, index);
    if (shape == hba::dsp::LaneWaveform::drift)
        return false;
    value = static_cast<float>(hba::dsp::laneShapeValue(shape, customLfoCurve(index), phase, index));
    return true;
}

hba::dsp::Curve Model::stockCurve(int index) const {
    using hba::dsp::LaneWaveform;
    using hba::dsp::Segment;
    switch (lfoShape(*this, index)) {
    case LaneWaveform::adsr: // the shared ADSR cycle: up in a tenth, down to 0.6 by 0.3, held, released to 0
        return hba::dsp::curves::make(
            {{0.0f, 0.0f}, {0.1f, 1.0f}, {0.3f, 0.6f}, {0.7f, 0.6f}, {0.9999f, 0.0f, 0.0f, Segment::line}});
    case LaneWaveform::drift:
    case LaneWaveform::custom:
        return customLfoCurve(index);
    default:
        return hba::ui::edit::startingCurve(lfoShape(*this, index), index);
    }
}

// A shape made for a length sets the LFO to it, joining the edit already begun: the length and feel that make
// it exactly (four bars, or a bar dotted).
bool Model::setCurveQuarters(int index, double quarters) {
    if (index < 0 || index >= kLfoLaneCount || !(quarters > 0.0))
        return false;
    const auto ids = lfoIds(index);
    for (int feel = 0; feel < static_cast<int>(hba::dsp::kLaneFeelFactors.size()); ++feel) {
        for (std::size_t i = 0; i < hba::dsp::kLaneLengthQuarters.size(); ++i) {
            if (std::abs(hba::dsp::kLaneLengthQuarters[i] * hba::dsp::kLaneFeelFactors[static_cast<std::size_t>(feel)] -
                         quarters) > 1.0e-9)
                continue;
            for (const auto [id, value] :
                 {std::pair{ids.length, static_cast<float>(i)}, std::pair{ids.feel, static_cast<float>(feel)}}) {
                if (get(id) == value)
                    continue;
                beginJoined(id);
                set(id, value);
                end(id);
            }
            return true;
        }
    }
    return false;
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
    case ModDest::lfo1Speed:
    case ModDest::lfo1Phase:
    case ModDest::lfo1Swing:
    case ModDest::lfo2Speed:
    case ModDest::lfo2Phase:
    case ModDest::lfo2Swing:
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
