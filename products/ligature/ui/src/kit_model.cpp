// SPDX-License-Identifier: AGPL-3.0-or-later
// The studio kit's view of Ligature: one parameter table (lg/params.h) whose first values are the host's and the
// rest the song's, the modulation matrix and the Motion modulators the song carries, and the macros. A song value
// changes through the document, one undo step per gesture; a value the engine plays live publishes without
// writing the song again.
#include "lg/ui/model.h"

#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

namespace lg::ui {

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

const std::array<hba::kit::ParamInfo, kParamCount>& kitTable() {
    static const auto table = [] {
        std::array<hba::kit::ParamInfo, kParamCount> t{};
        const auto specs = paramTable();
        for (std::size_t i = 0; i < t.size() && i < specs.size(); ++i) {
            const ParamSpec& s = specs[i];
            auto& p = t[i];
            p.key = s.key;
            p.name = s.name;
            p.kind = kindOf(s.kind);
            p.min = s.min;
            p.max = s.max;
            p.def = s.def;
            p.skew = s.skew;
            p.unit = hba::core::unitSymbol(s.unit);
            p.choices = s.choices;
        }
        // Scales whose ticks are information: velocity and length in tenths of the written, octaves whole.
        const auto engrave = [&t](ParamId id, float major, float minor) {
            auto& p = t[static_cast<std::size_t>(id)];
            p.major = major;
            p.minor = minor;
        };
        for (int part = 0; part < kPartCount; ++part) {
            engrave(partParam(part, PartField::velocity), 50.0f, 10.0f);
            engrave(partParam(part, PartField::length), 50.0f, 10.0f);
            engrave(partParam(part, PartField::octave), 1.0f, 1.0f);
        }
        engrave(ParamId::swing, 5.0f, 1.0f);
        engrave(ParamId::strum, 50.0f, 10.0f);
        return t;
    }();
    return table;
}

double nowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

ParamId pid(int id) { return static_cast<ParamId>(std::clamp(id, 0, kParamCount - 1)); }

} // namespace

// ---- Parameters ---------------------------------------------------------------------------------------

const hba::kit::ParamInfo& Model::param(int id) const {
    return kitTable()[static_cast<std::size_t>(std::clamp(id, 0, kParamCount - 1))];
}

float Model::get(int id) const {
    const ParamId p = pid(id);
    return isHostParam(p) ? hostValue(p) : songParam(song(), p);
}

void Model::closeCurveGroup() {
    if (!curveGroupOpen_)
        return;
    curveGroupOpen_ = false;
    document().endGroup();
}

void Model::beginCurveEdit() {
    closeCurveGroup();
    document().beginGroup();
    curveGroupOpen_ = true;
    curveGesture_ = true;
}

void Model::beginPair(int a, int b) {
    closeCurveGroup();
    const ParamId pa = pid(a), pb = pid(b);
    if (isHostParam(pa) || isHostParam(pb)) {
        begin(a);
        beginJoined(b);
        return;
    }
    document().beginGroup();
    pairOpen_ = true;
    gestureStart_[static_cast<std::size_t>(pa)] = false;
    gestureStart_[static_cast<std::size_t>(pb)] = false;
}

void Model::endPair(int a, int b) {
    if (!pairOpen_) {
        end(a);
        end(b);
        return;
    }
    pairOpen_ = false;
    document().endGroup();
}

void Model::begin(int id) {
    closeCurveGroup();
    const ParamId p = pid(id);
    if (isHostParam(p))
        hostBegin(p);
    else
        gestureStart_[static_cast<std::size_t>(p)] = true;
}

// A burst of wheel notches or arrow keys on one song value is one undo step.
void Model::beginNudge(int id) {
    closeCurveGroup();
    const ParamId p = pid(id);
    if (isHostParam(p)) {
        hostBegin(p);
        return;
    }
    const auto i = static_cast<std::size_t>(p);
    const double now = nowSeconds();
    gestureStart_[i] = now - lastNudge_[i] > 0.6;
    lastNudge_[i] = now;
}

void Model::beginJoined(int id) {
    const ParamId p = pid(id);
    if (isHostParam(p))
        hostBegin(p);
    else
        gestureStart_[static_cast<std::size_t>(p)] = false;
}

void Model::set(int id, float real) {
    const ParamId p = pid(id);
    const auto& s = spec(p);
    const float v = std::clamp(real, s.min, s.max);
    if (isHostParam(p)) {
        hostSet(p, v);
        return;
    }
    // Nothing changes, nothing is recorded: the gesture's undo step begins with its first real change.
    if (songParam(song(), p) == v)
        return;
    auto& start = gestureStart_[static_cast<std::size_t>(p)];
    const bool first = start;
    start = false;
    editLive([p, v, first](Document& d) { d.setParam(p, v, first); });
}

void Model::end(int id) {
    const ParamId p = pid(id);
    if (isHostParam(p))
        hostEnd(p);
    else
        gestureStart_[static_cast<std::size_t>(p)] = false;
}

std::string Model::format(int id, float real) const { return formatValue(pid(id), real); }

std::optional<float> Model::parse(int id, std::string_view text) const { return parseValueText(pid(id), text); }

// ---- Modulation -----------------------------------------------------------------------------------------

hba::kit::SourceInfo Model::source(int s) const {
    const auto src = static_cast<ModSource>(std::clamp(s, 0, kModSourceCount - 1));
    const auto& info = modSourceInfo(src);
    hba::kit::SourceInfo out;
    out.name = info.name;
    out.tag = info.tag;
    out.bipolar = info.bipolar;
    const int k = s - static_cast<int>(ModSource::macro1);
    out.macro = k >= 0 && k < kMacroCount ? k : -1;
    return out;
}

bool Model::sourceLevel(int s, float& value) const {
    if (s <= 0 || s >= kModSourceCount || isMacro(s))
        return false;
    const auto& t = telemetry();
    value = t.source[static_cast<std::size_t>(s)];
    return t.playing;
}

// How far a full-depth route moves a destination, as a share of its whole range (of its octaves for a log one).
float Model::reach(int param) const {
    const auto& s = spec(pid(param));
    double span = s.max - s.min;
    switch (s.mod) {
    case ModScale::none:
        return 0.0f;
    case ModScale::octaves:
        span = s.min > 0.0f ? std::log2(static_cast<double>(s.max) / static_cast<double>(s.min)) : 0.0;
        break;
    default:
        break;
    }
    return span > 0.0 ? std::max(1.0e-6f, static_cast<float>(s.reach / span)) : 1.0e-6f;
}

// A log destination moves in octaves; the rest are linear on their rails.
std::optional<float> Model::moved(int param, float base, float sum) const {
    const auto& s = spec(pid(param));
    if (s.mod == ModScale::wrap) { // a phase goes round the circle, as the engine wraps it
        const float span = s.max - s.min;
        const float v = std::fmod(base - s.min + sum * s.reach, span);
        return s.min + (v < 0.0f ? v + span : v);
    }
    if (s.mod != ModScale::octaves)
        return std::nullopt;
    return std::clamp(base * std::exp2(sum * s.reach), s.min, s.max);
}

std::string_view Model::destGroup(int param) const { return spec(pid(param)).group; }

std::vector<std::string> Model::destGroupOrder() const {
    return {"Chords", "Bass", "Melody", "Arp", "Feel", "Motion 1", "Motion 2"};
}

hba::kit::Route Model::route(int slot) const {
    if (slot < 0 || slot >= kModSlotCount)
        return {};
    const ModRoute& r = song().play.matrix[static_cast<std::size_t>(slot)];
    if (r.source == ModSource::off)
        return {hba::kit::kNoSource, -1, 0.0f, r.map};
    return {static_cast<int>(r.source), static_cast<int>(r.dest), r.amount, r.map};
}

void Model::beginMatrixEdit() {
    closeCurveGroup();
    if (modEditOpen_)
        return;
    modEditOpen_ = true;
    editLive([](Document& d) { d.beginModEdit(); });
}

void Model::endMatrixEdit() {
    if (!modEditOpen_)
        return;
    modEditOpen_ = false;
    edit([](Document& d) { d.endModEdit(); });
}

void Model::setRoute(int slot, const hba::kit::Route& route) {
    if (slot < 0 || slot >= kModSlotCount)
        return;
    ModRoute r;
    if (route.source == hba::kit::kNoSource && route.dest < 0) {
        r.map = route.map;
    } else {
        if (route.dest < 0 || !isDestination(pid(route.dest)))
            return;
        r.source = static_cast<ModSource>(std::clamp(route.source, 0, kModSourceCount - 1));
        r.dest = pid(route.dest);
        r.amount = std::clamp(route.amount, -1.0f, 1.0f);
        r.map = route.map;
    }
    if (song().play.matrix[static_cast<std::size_t>(slot)] == r)
        return;
    const bool alone = !modEditOpen_; // a change outside an edit is an edit of its own
    editLive([slot, r, alone](Document& d) {
        if (alone)
            d.beginModEdit();
        d.setModRoute(slot, r);
        if (alone)
            d.endModEdit();
    });
}

bool Model::routeLevel(int slot, float& value) const {
    if (slot < 0 || slot >= kModSlotCount)
        return false;
    const auto& t = telemetry();
    value = t.route[static_cast<std::size_t>(slot)];
    return t.playing;
}

// While the song plays, what the last note took; silent, what is set.
float Model::played(int id) {
    const ParamId p = pid(id);
    const auto& t = telemetry();
    if (!t.playing || !isDestination(p))
        return get(id);
    return t.played[static_cast<std::size_t>(p)];
}

// ---- Macros -------------------------------------------------------------------------------------------

std::string Model::macroName(int k) const {
    if (k < 0 || k >= kMacroCount)
        return {};
    return song().macroNames[static_cast<std::size_t>(k)];
}

void Model::setMacroName(int k, const std::string& name) {
    if (k < 0 || k >= kMacroCount || macroName(k) == name)
        return;
    edit([k, name](Document& d) { d.setMacroName(k, name); });
}

// ---- Motion -------------------------------------------------------------------------------------------

namespace {
int motionIndex(int index) { return std::clamp(index, 0, kMotionCount - 1); }
const Motion& motionOf(const Song& song, int index) {
    return song.play.motion[static_cast<std::size_t>(motionIndex(index))];
}
constexpr int kCustomShape = static_cast<int>(hba::dsp::LaneWaveform::custom);
} // namespace

std::string Model::curveName(int index) const { return "Motion " + std::to_string(motionIndex(index) + 1); }

hba::dsp::Curve Model::curve(int index) const { return motionOf(song(), index).curve; }

bool Model::curvePlayed(int index) const { return motionOf(song(), index).shape == kCustomShape; }

void Model::playCurve(int index) {
    if (curvePlayed(index))
        return;
    const ParamId shape = motionParam(motionIndex(index), MotionField::shape);
    beginJoined(static_cast<int>(shape));
    set(static_cast<int>(shape), static_cast<float>(kCustomShape));
    end(static_cast<int>(shape));
}

float Model::curvePhase(int index) const {
    const auto& t = telemetry();
    if (!t.playing)
        return -1.0f;
    const auto i = static_cast<std::size_t>(motionIndex(index));
    return static_cast<float>(hba::dsp::laneTimePhaseAt(t.motionTime[i], t.motionClock[i]));
}

void Model::setCurve(int index, const hba::dsp::Curve& c) {
    const int m = motionIndex(index);
    const bool first = curveGesture_;
    curveGesture_ = false;
    editLive([m, c, first](Document& d) { d.setMotionCurve(m, c, first); });
}

std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    const auto& t = telemetry();
    if (t.playing)
        return t.motionTime[static_cast<std::size_t>(motionIndex(index))];
    return motionTime(song().play, motionIndex(index));
}

bool Model::curveClock(int index, double& clock) const {
    const auto& t = telemetry();
    if (!t.playing)
        return false;
    clock = t.motionClock[static_cast<std::size_t>(motionIndex(index))];
    return true;
}

bool Model::curveSend(int index, float& value) const {
    const auto& t = telemetry();
    if (!t.playing)
        return false;
    value = t.motionSend[static_cast<std::size_t>(motionIndex(index))];
    return true;
}

float Model::curveDepth(int index) const {
    return const_cast<Model&>(*this).played(static_cast<int>(motionParam(motionIndex(index), MotionField::depth)));
}

std::string Model::stockName(int index) const {
    const int shape = std::clamp(motionOf(song(), index).shape, 0, static_cast<int>(kMotionShapeChoices.size()) - 1);
    return std::string(kMotionShapeChoices[static_cast<std::size_t>(shape)]);
}

bool Model::stockValue(int index, double phase, float& value) const {
    const auto& m = motionOf(song(), index);
    if (m.shape == static_cast<int>(hba::dsp::LaneWaveform::drift))
        return false;
    value = static_cast<float>(motionShapeValue(song().play, motionIndex(index), phase));
    return true;
}

hba::dsp::Curve Model::stockCurve(int index) const {
    const auto& m = motionOf(song(), index);
    const auto shape = static_cast<hba::dsp::LaneWaveform>(std::clamp(m.shape, 0, 8));
    using hba::dsp::Segment;
    switch (shape) {
    case hba::dsp::LaneWaveform::adsr: // the shared ADSR cycle: up in a tenth, down to 0.6 by 0.3, held, released
        return hba::dsp::curves::make(
            {{0.0f, 0.0f}, {0.1f, 1.0f}, {0.3f, 0.6f}, {0.7f, 0.6f}, {0.9999f, 0.0f, 0.0f, Segment::line}});
    case hba::dsp::LaneWaveform::drift:
    case hba::dsp::LaneWaveform::custom:
        return m.curve;
    default:
        return hba::ui::edit::startingCurve(shape, motionIndex(index));
    }
}

// A shape made for a length sets the modulator to it, joining the edit already begun: the length and feel that
// make it exactly (four bars, or a bar dotted).
bool Model::setCurveQuarters(int index, double quarters) {
    const int m = motionIndex(index);
    if (!(quarters > 0.0))
        return false;
    for (int feel = 0; feel < static_cast<int>(hba::dsp::kLaneFeelFactors.size()); ++feel) {
        for (std::size_t i = 0; i < hba::dsp::kLaneLengthQuarters.size(); ++i) {
            const double q =
                hba::dsp::kLaneLengthQuarters[i] * hba::dsp::kLaneFeelFactors[static_cast<std::size_t>(feel)];
            if (std::abs(q - quarters) > 1.0e-9)
                continue;
            for (const auto [field, value] : {std::pair{MotionField::length, static_cast<float>(i)},
                                              std::pair{MotionField::feel, static_cast<float>(feel)}}) {
                const int id = static_cast<int>(motionParam(m, field));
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

// ---- Where the routes read the song -------------------------------------------------------------------------

PlayContext Model::playContext(ItemRef item) const {
    const auto& t = telemetry();
    const Song& s = song();
    PlayContext c;
    c.bpm = t.playing ? t.bpm : s.bpm;
    // The macros the engine plays with: while it plays, the ones it reports (a follower plays its leader's); stopped,
    // the host's.
    for (int k = 0; k < kMacroCount; ++k)
        c.macros[static_cast<std::size_t>(k)] =
            t.playing ? t.performance.macros[static_cast<std::size_t>(k)] : hostValue(lg::macroParam(k));
    c.bridge = item.isBridge();
    c.passBeats = static_cast<double>(itemBars(s, item)) * 4.0;
    if (t.playing && t.performance.item == item) {
        c.passStart = t.passStart;
        c.passBeats = t.passBeats;
        c.holdPass = t.performance.hold ? t.performance.holdPass : 0;
    }
    return c;
}

} // namespace lg::ui
