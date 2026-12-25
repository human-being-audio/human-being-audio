// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Pole Field beyond its tables: the scales with ticks of their own, the matrix's groups,
// what plays at rest and the engine's telemetry.
#include "pf/ui/model.h"

#include <hba/core/hash.h>

#include <cstddef>
#include <cstdint>

namespace pf::ui {

namespace {

// The MIDI sources the engine holds (the last note, the bend, the wheel, slide and pressure), as it last reported.
ModSourceValues heldMidi(const Visuals& visuals) {
    ModSourceValues held{};
    for (const ModSource source : kHeldMidiSources)
        held[static_cast<std::size_t>(source)] =
            static_cast<double>(visuals.engine.source[static_cast<std::size_t>(source)]);
    return held;
}

} // namespace

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::freq, 12.0f, 1.0f, 3.0f);
    engrave(ParamId::fit, 90.0f, 15.0f, 1.2f);
    engrave(ParamId::inputGain, 6.0f, 1.0f);
    engrave(ParamId::outputGain, 6.0f, 1.0f);
    engrave(ParamId::ceiling, 3.0f, 0.5f);
    engrave(ParamId::envSens, 6.0f, 1.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

// What the routes play at rest from `set`: the modulators and the follower at rest, the MIDI sources where the engine
// holds them (pf::restingSources), held to the ranges, phases wrapped and speeds on their steps, as the engine
// reports them.
Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    Params rest = applySums(set, modSums(routes, sources));
    for (const auto& info : kModDests)
        if (info.scale == ModScale::wrap)
            rest[info.param] = static_cast<float>(hba::core::displayValue(info, static_cast<double>(rest[info.param])));
    for (int m = 0; m < kModCount; ++m) {
        const ParamId speed = modParam(m, ModField::speed);
        rest[speed] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(rest[speed])));
    }
    return rest;
}

ModSourceValues Model::sourcesAtRest(const Params& set) const { return restingSources(set, heldMidi(visuals())); }

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& e = visuals().engine;
    const auto i = static_cast<std::size_t>(m);
    return {e.modPhase[i], e.modClock[i], e.modValue[i], e.modTime[i]};
}

std::string_view Model::destGroup(int param) const {
    switch (spec(static_cast<ParamId>(param)).section) {
    case Section::morph:
        return "Morph";
    case Section::filter:
        return "Filter";
    case Section::drive:
        return "Drive";
    case Section::fm:
        return "FM";
    case Section::sub:
        return "Sub";
    case Section::follow:
        return "Follower";
    case Section::output:
        return "Output";
    case Section::motion:
        return "Motion";
    default:
        return "Output";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Morph", "Filter", "Drive", "FM", "Sub", "Follower", "Output", "Motion"};
}

std::uint64_t Model::imprintKey() const {
    const ImprintData data = imprint();
    hba::core::Fnv1a h;
    const auto mix = [&h](float v) { h.add(v); };
    for (int s = 0; s < kNumImprintSlots; ++s) {
        if (!data.slotEnabled(s)) {
            mix(-1.0f);
            continue;
        }
        const auto& corner = data.slotCorner(s);
        for (const auto& st : corner.stages) {
            mix(st.poleHz);
            mix(st.poleQ);
            mix(st.zeroHz);
            mix(st.zeroQ);
        }
        mix(corner.makeupDb);
    }
    return h.value();
}

// The rest's key, the Imprint corners, and the rates the filters run at: a picture redraws when any moves what it
// shows.
float Model::wiredKey() const {
    hba::core::Fnv1a key;
    key(restHash())(imprintKey())(sampleRate())(oversampling());
    return static_cast<float>(key.value() % 1000003ull); // small enough for a picture to add a half of its own
}

} // namespace pf::ui
