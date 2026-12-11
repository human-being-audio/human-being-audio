// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/perform.h"

#include "lg/song.h"
#include "param_table.h"

#include <algorithm>
#include <cmath>

namespace lg {

namespace {

using detail::index;

constexpr std::array<ModSourceInfo, kModSourceCount> kSources{{
    {"Off", "-", false},
    {"Macro 1", "M1", false},
    {"Macro 2", "M2", false},
    {"Macro 3", "M3", false},
    {"Macro 4", "M4", false},
    {"Macro 5", "M5", false},
    {"Macro 6", "M6", false},
    {"Macro 7", "M7", false},
    {"Macro 8", "M8", false},
    {"Motion 1", "MO1", true},
    {"Motion 2", "MO2", true},
    {"Phrase", "PHR", false},
    {"Bridge", "BRG", false},
    {"Random", "RND", true},
}};

constexpr std::size_t at(ParamId id) noexcept HBA_NONBLOCKING { return static_cast<std::size_t>(index(id)); }
constexpr std::size_t at(ModSource s) noexcept HBA_NONBLOCKING { return static_cast<std::size_t>(s); }

constexpr bool isMotionSource(ModSource s) noexcept HBA_NONBLOCKING {
    return s == ModSource::motion1 || s == ModSource::motion2;
}

// The float a Play parameter is held in, or null (the modulators' choices are ints).
template <typename P> auto floatField(P& p, ParamId id) noexcept HBA_NONBLOCKING -> decltype(&p.strum) {
    const int i = index(id);
    if (i >= index(ParamId::chordsVelocity) && i <= index(ParamId::arpVelocity))
        return &p.velocity[static_cast<std::size_t>(i - index(ParamId::chordsVelocity))];
    if (i >= index(ParamId::chordsLength) && i <= index(ParamId::arpLength))
        return &p.length[static_cast<std::size_t>(i - index(ParamId::chordsLength))];
    if (i >= index(ParamId::chordsOctave) && i <= index(ParamId::arpOctave))
        return &p.octave[static_cast<std::size_t>(i - index(ParamId::chordsOctave))];
    if (id == ParamId::strum)
        return &p.strum;
    if (id == ParamId::swing)
        return &p.swing;
    if (i >= index(ParamId::motion1Speed) && i <= index(ParamId::motion2Depth)) {
        auto& m = p.motion[static_cast<std::size_t>((i - index(ParamId::motion1Speed)) / 4)];
        switch ((i - index(ParamId::motion1Speed)) % 4) {
        case 0:
            return &m.speed;
        case 1:
            return &m.phase;
        case 2:
            return &m.swing;
        default:
            return &m.depth;
        }
    }
    return nullptr;
}

template <typename P> auto intField(P& p, ParamId id) noexcept HBA_NONBLOCKING -> decltype(&p.motion[0].shape) {
    const int i = index(id);
    if (i < index(ParamId::motion1Shape) || i > index(ParamId::motion2Feel))
        return nullptr;
    auto& m = p.motion[static_cast<std::size_t>((i - index(ParamId::motion1Shape)) / 4)];
    switch ((i - index(ParamId::motion1Shape)) % 4) {
    case 0:
        return &m.shape;
    case 1:
        return &m.mode;
    case 2:
        return &m.length;
    default:
        return &m.feel;
    }
}

// A destination as its routes leave it: `sum` is the routes' sends added up.
double moved(const ParamSpec& s, double base, double sum) noexcept HBA_NONBLOCKING {
    const double lo = s.min, hi = s.max;
    switch (s.mod) {
    case ModScale::linear:
        return std::clamp(base + sum * static_cast<double>(s.reach), lo, hi);
    case ModScale::octaves:
        return std::clamp(base * std::exp2(sum * static_cast<double>(s.reach)), lo, hi);
    case ModScale::wrap: {
        const double range = hi - lo;
        if (!(range > 0.0))
            return lo;
        const double v = base + sum * static_cast<double>(s.reach) - lo;
        const double w = v - std::floor(v / range) * range;
        return w >= range ? lo : lo + w;
    }
    case ModScale::none:
        break;
    }
    return base;
}

using Sends = std::array<double, kModSlotCount>;
using Sources = std::array<double, kModSourceCount>;

// Each route's send: its source through its map, times its amount. `withMotion` false leaves the routes from the
// Motion modulators out (the first pass, before they have a value).
void computeSends(const Play& play, const Sources& source, bool withMotion, Sends& send) noexcept HBA_NONBLOCKING {
    for (std::size_t slot = 0; slot < send.size(); ++slot) {
        const auto& r = play.matrix[slot];
        send[slot] = 0.0;
        const int s = static_cast<int>(r.source);
        if (!r.active() || s <= 0 || s >= kModSourceCount || !isDestination(detail::specOf(r.dest)))
            continue;
        if (!withMotion && isMotionSource(r.source))
            continue;
        send[slot] = hba::dsp::mapSource(r.map, source[at(r.source)], kSources[at(r.source)].bipolar) *
                     static_cast<double>(r.amount);
    }
}

double sumFor(const Play& play, const Sends& send, ParamId id) noexcept HBA_NONBLOCKING {
    double sum = 0.0;
    for (std::size_t slot = 0; slot < send.size(); ++slot)
        if (play.matrix[slot].dest == id)
            sum += send[slot];
    return sum;
}

double movedValue(const Play& play, const Sends& send, ParamId id) noexcept HBA_NONBLOCKING {
    return moved(detail::specOf(id), static_cast<double>(playValue(play, id)), sumFor(play, send, id));
}

// A modulator's speed, phase, swing and depth as routes leave them.
struct MotionValues {
    double speed = 1.0, phase = 0.0, swing = 0.5, depth = 1.0;
};

MotionValues motionValues(const Play& play, int m, const Sends& send) noexcept HBA_NONBLOCKING {
    return {movedValue(play, send, detail::motionParamOf(m, MotionField::speed)),
            movedValue(play, send, detail::motionParamOf(m, MotionField::phase)),
            movedValue(play, send, detail::motionParamOf(m, MotionField::swing)),
            movedValue(play, send, detail::motionParamOf(m, MotionField::depth))};
}

hba::dsp::LaneTime laneTime(const Motion& motion, double speed, double phase, double swing) noexcept HBA_NONBLOCKING {
    std::array<hba::dsp::LaneConfig, 1> lanes{};
    auto& c = lanes[0];
    c.on = true;
    c.rates = hba::dsp::kLaneLengthQuarters;
    c.rateIndex = std::clamp(motion.length, 0, static_cast<int>(hba::dsp::kLaneLengthQuarters.size()) - 1);
    c.phaseDeg = phase;
    c.depth = 1.0;
    c.shape = std::clamp(motion.shape, 0, static_cast<int>(hba::dsp::LaneWaveform::adsr));
    c.mode = motion.mode == 1 ? hba::dsp::LaneMode::retrig : hba::dsp::LaneMode::sync;
    c.feel = std::clamp(motion.feel, 0, static_cast<int>(hba::dsp::kLaneFeelFactors.size()) - 1);
    c.speed = speed;
    c.swing = swing;
    return hba::dsp::resolveLaneTime(lanes, 0);
}

// The modulator's value at `beat` with these values: its shape where its clock has it, times its depth.
double motionValue(const Play& play, int m, const MotionValues& v, const PlayContext& context,
                   double beat) noexcept HBA_NONBLOCKING {
    const auto& motion = play.motion[static_cast<std::size_t>(m)];
    const auto time = laneTime(motion, v.speed, v.phase, v.swing);
    const double clock = motionClock(play, m, context, beat);
    hba::dsp::LaneClock c;
    c.hostPpq = clock;
    c.notePpq = clock;
    const double phase = hba::dsp::laneTimePhase(time, c);
    // The same position counted in whole cycles too (Drift moves on at each), as resolveLanePosition counts it.
    const double ppq = time.mode == hba::dsp::LaneMode::retrig ? std::max(0.0, clock) : clock;
    const double cycles = hba::dsp::laneSwingWarp(ppq, time.swing) / time.quarters + time.phaseDeg / 360.0;
    const double position = std::isfinite(cycles) ? std::floor(cycles - phase + 0.5) + phase : phase;
    return motionShapeValue(play, m, position) * v.depth;
}

double randomValue(std::uint32_t seed) noexcept HBA_NONBLOCKING {
    // 24 bits: exact in a float, so the reading's -1..1 never rounds up to 1.
    return static_cast<double>(hba::dsp::laneHash(seed) >> 8u) / 8388608.0 - 1.0;
}

} // namespace

const ModSourceInfo& modSourceInfo(ModSource s) noexcept {
    const int i = std::clamp(static_cast<int>(s), 0, kModSourceCount - 1);
    return kSources[static_cast<std::size_t>(i)];
}

std::optional<ModSource> modSourceFromName(std::string_view name) noexcept {
    for (std::size_t i = 0; i < kSources.size(); ++i)
        if (kSources[i].name == name)
            return static_cast<ModSource>(i);
    return std::nullopt;
}

bool isPlayParam(ParamId id) noexcept HBA_NONBLOCKING { return detail::isPlayIndex(index(id)); }

float playValue(const Play& play, ParamId id) noexcept HBA_NONBLOCKING {
    if (const auto* f = floatField(play, id))
        return *f;
    if (const auto* i = intField(play, id))
        return static_cast<float>(*i);
    return detail::specOf(id).def;
}

void setPlayValue(Play& play, ParamId id, float value) noexcept HBA_NONBLOCKING {
    if (!isPlayParam(id))
        return;
    const auto& s = detail::specOf(id);
    const float v = std::isfinite(value) ? std::clamp(value, s.min, s.max) : s.def;
    if (auto* f = floatField(play, id))
        *f = v;
    else if (auto* i = intField(play, id))
        *i = static_cast<int>(std::lround(v));
}

std::uint32_t noteSeed(double onset, int pitch, int part) noexcept HBA_NONBLOCKING {
    // The onset to 1/3840 of a beat, so the same written note draws the same whatever arithmetic placed it.
    const double q = std::isfinite(onset) ? std::clamp(std::round(onset * 3840.0), -4.0e15, 4.0e15) : 0.0;
    const auto bits = static_cast<std::uint64_t>(static_cast<std::int64_t>(q));
    std::uint32_t h = hba::dsp::laneHash(static_cast<std::uint32_t>(bits & 0xffffffffu) ^ 0x9e3779b9u);
    h = hba::dsp::laneHash(h ^ static_cast<std::uint32_t>(bits >> 32u));
    const auto note = static_cast<std::uint32_t>(pitch & 0xff) | (static_cast<std::uint32_t>(part & 0xff) << 8u);
    return hba::dsp::laneHash(h ^ (note * 0x85ebca6bU));
}

PlayReading readAt(const Play& play, const PlayContext& context, double beat,
                   std::uint32_t randomSeed) noexcept HBA_NONBLOCKING {
    PlayReading r{};
    Sources source{};
    for (int k = 0; k < kMacroCount; ++k) {
        const float m = context.macros[static_cast<std::size_t>(k)];
        source[at(macroSource(k))] = std::isfinite(m) ? std::clamp(static_cast<double>(m), 0.0, 1.0) : 0.0;
    }
    const double phrase = context.passBeats > 0.0 && std::isfinite(beat) && std::isfinite(context.passStart)
                              ? std::clamp((beat - context.passStart) / context.passBeats, 0.0, 1.0)
                              : 0.0;
    source[at(ModSource::phrase)] = phrase;
    source[at(ModSource::bridge)] = context.bridge ? phrase : 0.0;
    source[at(ModSource::random)] = randomValue(randomSeed);

    // Pass 1: each modulator moved by the routes from the other sources.
    Sends send{};
    computeSends(play, source, false, send);
    for (int m = 0; m < kMotionCount; ++m)
        source[at(m == 0 ? ModSource::motion1 : ModSource::motion2)] =
            motionValue(play, m, motionValues(play, m, send), context, beat);

    // Pass 2: moved by every route, the modulators reading their pass-1 values; this gives their values at the note.
    computeSends(play, source, true, send);
    std::array<MotionValues, kMotionCount> motion{};
    std::array<double, kMotionCount> value{};
    for (int m = 0; m < kMotionCount; ++m) {
        motion[static_cast<std::size_t>(m)] = motionValues(play, m, send);
        value[static_cast<std::size_t>(m)] = motionValue(play, m, motion[static_cast<std::size_t>(m)], context, beat);
    }

    // Every other destination reads the modulators' final values. A route into a modulator keeps the send that
    // moved it.
    Sources finalSource = source;
    finalSource[at(ModSource::motion1)] = value[0];
    finalSource[at(ModSource::motion2)] = value[1];
    Sends finalSend{};
    computeSends(play, finalSource, true, finalSend);
    for (std::size_t slot = 0; slot < finalSend.size(); ++slot)
        if (detail::motionOfParam(play.matrix[slot].dest) >= 0)
            finalSend[slot] = send[slot];

    for (int i = 0; i < kParamCount; ++i) {
        const auto id = static_cast<ParamId>(i);
        if (isDestination(detail::specOf(id)))
            r.played[static_cast<std::size_t>(i)] = static_cast<float>(movedValue(play, finalSend, id));
    }
    for (std::size_t s = 0; s < finalSource.size(); ++s)
        r.source[s] = static_cast<float>(finalSource[s]);
    for (std::size_t slot = 0; slot < finalSend.size(); ++slot)
        r.route[slot] = static_cast<float>(finalSend[slot]);
    return r;
}

PlayedNote playNote(const Play& play, const WrittenNote& note, const PlayContext& context,
                    PlayReading* reading) noexcept HBA_NONBLOCKING {
    PlayedNote out;
    const int part = std::clamp(note.part, 0, kPartCount - 1);
    const PlayReading r = readAt(play, context, note.onset, noteSeed(note.onset, note.pitch, note.part));
    const auto played = [&r](ParamId id) noexcept HBA_NONBLOCKING { return static_cast<double>(r.played[at(id)]); };

    // Swing moves the written grid (absolute beats): an off-sixteenth plays at `swing` of its pair.
    const double swing = played(ParamId::swing);
    const double onW = hba::dsp::laneSwingUnwarp(note.onset, swing);
    const double endW = hba::dsp::laneSwingUnwarp(note.end, swing);
    double strum = 0.0;
    if (part == static_cast<int>(Role::chords) && note.chordVoices > 1)
        strum = static_cast<double>(std::clamp(note.chordVoice, 0, note.chordVoices - 1)) /
                static_cast<double>(note.chordVoices - 1) * played(ParamId::strum) / 1000.0 * context.bpm / 60.0;
    out.on = onW + strum;
    const double length = played(detail::partParamOf(part, PartField::length));
    out.off = length == 1.0 ? endW + strum : out.on + (endW - onW) * length;

    // Bass and melody stay one note at a time: a note never rings past where the next one plays.
    if ((part == static_cast<int>(Role::bass) || part == static_cast<int>(Role::melody)) && note.nextOnset >= 0.0) {
        PlayContext next = context;
        if (!context.bridge && context.passBeats > 0.0 && note.nextOnset >= context.passStart + context.passBeats)
            next.passStart += context.passBeats; // the first note of the next pass
        const PlayReading rn = readAt(play, next, note.nextOnset, noteSeed(note.nextOnset, note.nextPitch, note.part));
        const double nextOn =
            hba::dsp::laneSwingUnwarp(note.nextOnset, static_cast<double>(rn.played[at(ParamId::swing)]));
        if (nextOn > out.on)
            out.off = std::min(out.off, nextOn);
    }

    int pitch = note.pitch + 12 * static_cast<int>(std::lround(played(detail::partParamOf(part, PartField::octave))));
    if (context.holdPass >= 1 && part == static_cast<int>(Role::arp) && pitch + 12 <= 96)
        pitch += 12; // a held bridge's shimmer
    while (pitch < 0)
        pitch += 12;
    while (pitch > 127)
        pitch -= 12;
    out.pitch = pitch;

    const double hold = context.holdPass <= 0 ? 1.0 : (context.holdPass == 1 ? 1.12 : 1.24);
    const long velocity =
        std::lround(static_cast<double>(note.velocity) * played(detail::partParamOf(part, PartField::velocity)) * hold);
    out.velocity = velocity < 1 ? 0 : static_cast<int>(std::min(velocity, 127L));
    if (reading != nullptr)
        *reading = r;
    return out;
}

hba::dsp::LaneTime motionTime(const Play& play, int motion, const PlayReading* reading) noexcept HBA_NONBLOCKING {
    const int m = std::clamp(motion, 0, kMotionCount - 1);
    const auto value = [&](MotionField f) noexcept HBA_NONBLOCKING {
        const auto id = detail::motionParamOf(m, f);
        return static_cast<double>(reading != nullptr ? reading->played[at(id)] : playValue(play, id));
    };
    return laneTime(play.motion[static_cast<std::size_t>(m)], value(MotionField::speed), value(MotionField::phase),
                    value(MotionField::swing));
}

double motionClock(const Play& play, int motion, const PlayContext& context, double beat) noexcept HBA_NONBLOCKING {
    const int m = std::clamp(motion, 0, kMotionCount - 1);
    return play.motion[static_cast<std::size_t>(m)].mode == 1 ? beat - context.passStart : beat;
}

double motionShapeValue(const Play& play, int motion, double position) noexcept HBA_NONBLOCKING {
    const int m = std::clamp(motion, 0, kMotionCount - 1);
    const auto& mo = play.motion[static_cast<std::size_t>(m)];
    const auto shape =
        static_cast<hba::dsp::LaneWaveform>(std::clamp(mo.shape, 0, static_cast<int>(hba::dsp::LaneWaveform::adsr)));
    return hba::dsp::laneShapeValue(shape, mo.curve, position, m, 0);
}

} // namespace lg
