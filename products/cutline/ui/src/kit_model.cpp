// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Cutline beyond its tables: the scales with ticks of their own, the matrix's groups, its
// macros' names, and its two Motion modulators, played at the host's position while the transport is stopped.
#include "cl/ui/model.h"

#include "cl/kit_render.h"

#include <hba/host/latest_render.h>
#include <hba/ui/movement_edit.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <bit>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace cl::ui {

namespace {

ParamId pid(int id) { return static_cast<ParamId>(std::clamp(id, 0, kParamCount - 1)); }
int motionIndex(int index) { return std::clamp(index, 0, kMotionCount - 1); }

constexpr double kHitRate = 48000.0;

struct HitRequest {
    kit::Voice voice;
    float seconds = 1.0f;
    std::uint64_t key = 0;
    int lane = -1;
};

std::shared_ptr<const HitPicture> renderPicture(const HitRequest& request) {
    const HitRender hit = renderHit(request.voice, 1.0, kHitRate, request.seconds);
    auto picture = std::make_shared<HitPicture>();
    picture->key = request.key;
    picture->lane = request.lane;
    picture->seconds = request.seconds;
    auto power = std::make_unique<hba::dsp::hit::Cells>();
    hba::dsp::hit::measure(hit.left, hit.right, hit.sampleRate, request.seconds, *power, nullptr);
    hba::dsp::hit::toDb(*power, static_cast<double>(*std::max_element(power->begin(), power->end())), picture->db);
    return picture;
}

} // namespace

// Scales whose ticks are information: Shift in milliseconds either side of the grid, the phases in quarters.
void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::shiftMs, 5.0f, 1.0f);
    engrave(ParamId::motion1Phase, 90.0f, 15.0f, 1.2f);
    engrave(ParamId::motion2Phase, 90.0f, 15.0f, 1.2f);
}

// Reach bars end where the engine's own apply function takes the value (octaves on the log Speed scale).
std::optional<float> Model::moved(int param, float base, float sum) const {
    const auto dest = modDestFor(pid(param));
    if (!dest)
        return std::nullopt;
    const auto& info = modDestInfo(*dest);
    return static_cast<float>(
        hba::core::displayValue(info, hba::core::applyModulation(info, static_cast<double>(base), sum)));
}

std::string_view Model::destGroup(int param) const { return destGroupName(pid(param)); }

std::vector<std::string> Model::destGroupOrder() const { return {"Groove", "MIDI Slicer", "Motion 1", "Motion 2"}; }

float Model::played(int id) {
    const auto& v = visuals();
    if (v.playing)
        return v.played[static_cast<std::size_t>(std::clamp(id, 0, kParamCount - 1))];
    return playedParams()[pid(id)];
}

std::string Model::macroName(int k) const {
    const auto names = macroNames();
    return names[static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1))];
}

void Model::setMacroName(int k, const std::string& name) {
    auto names = macroNames();
    auto& slot = names[static_cast<std::size_t>(std::clamp(k, 0, kMacroCount - 1))];
    if (slot == name)
        return;
    slot = name;
    setMacroNames(names);
}

std::string Model::curveName(int index) const { return "Motion " + std::to_string(motionIndex(index) + 1); }

bool Model::curvePlayed(int index) const {
    return std::lround(get(motionParam(motionIndex(index), MotionField::shape))) ==
           static_cast<long>(hba::dsp::LaneWaveform::custom);
}

// Switches the modulator to its drawn curve inside the edit already begun, so one Undo takes back both.
void Model::playCurve(int index) {
    if (curvePlayed(index))
        return;
    const ParamId shape = motionParam(motionIndex(index), MotionField::shape);
    beginJoined(shape);
    set(shape, static_cast<float>(hba::dsp::LaneWaveform::custom));
    end(shape);
}

float Model::curvePhase(int index) const {
    const auto& v = visuals();
    if (!v.playing)
        return -1.0f;
    const auto i = static_cast<std::size_t>(motionIndex(index));
    return static_cast<float>(hba::dsp::laneTimePhaseAt(v.motionTime[i], v.ppq));
}

std::optional<hba::dsp::LaneTime> Model::curveTime(int index) const {
    const auto& v = visuals();
    if (v.playing)
        return v.motionTime[static_cast<std::size_t>(motionIndex(index))];
    return motionTime(paramsAt(v.ppq), motionIndex(index));
}

bool Model::curveClock(int index, double& clock) const {
    (void)index;
    const auto& v = visuals();
    if (!v.playing)
        return false;
    clock = v.ppq;
    return true;
}

bool Model::curveSend(int index, float& value) const {
    const auto& v = visuals();
    if (!v.playing)
        return false;
    value = v.motionSend[static_cast<std::size_t>(motionIndex(index))];
    return true;
}

float Model::curveDepth(int index) const {
    return const_cast<Model&>(*this).played(static_cast<int>(motionParam(motionIndex(index), MotionField::depth)));
}

std::string Model::stockName(int index) const {
    const int shape =
        std::clamp(static_cast<int>(std::lround(get(motionParam(motionIndex(index), MotionField::shape)))), 0,
                   static_cast<int>(choices::motionShape.size()) - 1);
    return std::string(choices::motionShape[static_cast<std::size_t>(shape)]);
}

bool Model::stockValue(int index, double phase, float& value) const {
    value = static_cast<float>(motionShapeValue(setParams(), motionCurves(), motionIndex(index), phase));
    return true;
}

hba::dsp::Curve Model::stockCurve(int index) const {
    const int m = motionIndex(index);
    const auto shape = motionShape(setParams(), m);
    if (shape == hba::dsp::LaneWaveform::custom)
        return motionCurve(m);
    return hba::ui::edit::startingCurve(shape, m);
}

// A shape made for a length longer than a bar sets the modulator's length and feel to it, in the same undo step.
bool Model::setCurveQuarters(int index, double quarters) {
    const int m = motionIndex(index);
    return setRateAndFeel(quarters, hba::dsp::kLaneLengthQuarters,
                          static_cast<int>(motionParam(m, MotionField::length)),
                          static_cast<int>(motionParam(m, MotionField::feel)));
}

ModRoutes Model::routes() const {
    ModRoutes r{};
    for (int slot = 0; slot < kModSlotCount; ++slot)
        r[static_cast<std::size_t>(slot)] = modRoute(slot);
    return r;
}

MotionCurves Model::motionCurves() const {
    MotionCurves c;
    for (int m = 0; m < kMotionCount; ++m)
        c[static_cast<std::size_t>(m)] = motionCurve(m);
    return c;
}

void Model::readAt(double ppq, ModReading& reading) const {
    const auto& v = visuals();
    std::array<double, kMotionCount> previous{};
    for (int m = 0; m < kMotionCount; ++m)
        previous[static_cast<std::size_t>(m)] = static_cast<double>(v.motionSend[static_cast<std::size_t>(m)]);
    readModulation(setParams(), routes(), motionCurves(), ppq, previous, reading);
}

Params Model::paramsAt(double ppq) const {
    ModReading reading;
    readAt(ppq, reading);
    return reading.played;
}

kit::Voice Model::hitVoice(int lane) const {
    const auto& v = visuals();
    ModSourceValues sources{};
    if (v.playing) {
        for (std::size_t i = 0; i < sources.size() && i < v.source.size(); ++i)
            sources[i] = static_cast<double>(v.source[i]);
    } else {
        (void)playedParams();
        sources = played_.sources;
    }
    return voiceAtHit(setParams(), routes(), sources, lane, 1.0, 0.0);
}

Params Model::playedParams() const {
    const auto& v = visuals();
    if (v.playing) {
        Params p;
        p.values = v.played;
        return p;
    }
    // Stopped: every picture and tape asks, every frame. The routes and curves are read once a frame; a value set
    // since is seen at once.
    const Params set = setParams();
    if (played_.frame != frame_ || played_.ppq != v.ppq || !(played_.set == set)) {
        played_.frame = frame_;
        played_.ppq = v.ppq;
        played_.set = set;
        ModReading reading;
        readAt(v.ppq, reading);
        played_.played = reading.played;
        played_.sources = reading.sources;
    }
    return played_.played;
}

void Model::writeKit(const Params& target) {
    std::vector<int> changed;
    for (int lane = 0; lane < kit::kVoiceCount; ++lane)
        for (int f = 0; f < kit::kFieldCount; ++f) {
            const ParamId id = voiceParam(lane, static_cast<kit::Field>(f));
            if (target[id] != get(id))
                changed.push_back(static_cast<int>(id));
        }
    if (changed.empty())
        return;
    begin(changed.front());
    for (std::size_t i = 1; i < changed.size(); ++i)
        beginJoined(changed[i]);
    for (const int id : changed)
        set(id, target[pid(id)]);
    for (const int id : changed)
        end(id);
}

void Model::newKit(std::uint32_t seed) {
    Params target = setParams();
    const auto voices = randomKit(seed);
    for (int lane = 0; lane < kit::kVoiceCount; ++lane)
        writeVoice(target, lane, voices[static_cast<std::size_t>(lane)]);
    writeKit(target);
}

void Model::newVoice(int lane, std::uint32_t seed) {
    if (lane < 0 || lane >= kit::kVoiceCount)
        return;
    Params target = setParams();
    writeVoice(target, lane, randomVoice(lane, seed));
    writeKit(target);
}

std::uint32_t Model::nextKitSeed() {
    if (kitSeed_ == 0)
        kitSeed_ = static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()) | 1u;
    kitSeed_ = kitSeed_ * 1664525u + 1013904223u;
    return kitSeed_;
}

struct Model::HitRenderer {
    // A drag or a modulator asks for a picture every frame: the renders leave the machine to the host's audio.
    hba::host::LatestRender<HitRequest, HitPicture> render{renderPicture, std::chrono::milliseconds(30)};
    std::uint64_t asked = 0;
};

std::uint64_t Model::hitKey(const kit::Voice& v, float seconds) {
    std::uint64_t h = 14695981039346656037ull;
    const auto mix = [&h](std::uint64_t bits) { h = (h ^ bits) * 1099511628211ull; };
    for (const double x : {v.pitchHz, v.decayMs, v.levelDb, v.character, v.toneA, v.toneB, v.sweepSt, v.sweepMs, v.pan})
        mix(std::bit_cast<std::uint64_t>(x));
    mix(static_cast<std::uint64_t>(v.engine) | (v.filter ? 256u : 0u));
    mix(std::bit_cast<std::uint32_t>(seconds));
    return h;
}

std::shared_ptr<const HitPicture> Model::hitPicture(const kit::Voice& voice, float seconds, int lane) const {
    const std::uint64_t key = hitKey(voice, seconds) ^ (static_cast<std::uint64_t>(lane + 1) * 0x9E3779B97F4A7C15ull);
    if (renderHitsInline) {
        if (!inlineHit_ || inlineHit_->key != key)
            inlineHit_ = renderPicture({voice, seconds, key, lane});
        return inlineHit_;
    }
    if (!hits_)
        hits_ = std::make_shared<HitRenderer>();
    if (hits_->asked != key) {
        hits_->asked = key;
        hits_->render.request({voice, seconds, key, lane});
    }
    return hits_->render.latest();
}

Params Model::setParams() const {
    Params p;
    for (int i = 0; i < kParamCount; ++i)
        p.values[static_cast<std::size_t>(i)] = get(static_cast<ParamId>(i));
    return p;
}

} // namespace cl::ui
