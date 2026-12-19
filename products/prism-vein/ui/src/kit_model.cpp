// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the studio kit reads of Prism Vein beyond its tables: the scales with ticks of their own, the matrix's groups,
// what plays at rest, the engine's telemetry and the chord's voices.
#include "pv/ui/model.h"

#include <hba/core/hash.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace pv::ui {

void Kit::engrave(const hba::kit::Engrave<ParamId>& engrave) {
    engrave(ParamId::shift, 12.0f, 1.0f);
    engrave(ParamId::tilt, 6.0f, 1.0f);
    engrave(ParamId::carrierTilt, 3.0f, 1.0f);
    engrave(ParamId::partials, 5.0f, 1.0f);
    engrave(ParamId::bands, 8.0f, 1.0f);
    engrave(ParamId::vowel, 1.0f, 0.25f);
    engrave(ParamId::size, 6.0f, 1.0f);
    engrave(ParamId::detune, 10.0f, 1.0f);
    engrave(ParamId::outputDb, 6.0f, 1.0f);
    engrave(ParamId::inputDb, 6.0f, 1.0f);
    for (int m = 0; m < kModCount; ++m)
        engrave(modParam(m, ModField::phase), 90.0f, 15.0f, 1.2f);
}

// Phases shown wrapped, as the telemetry reports them.
Params Kit::rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources) {
    Params rest = applySums(set, modSums(routes, sources));
    for (const auto& info : kModDests)
        if (info.scale == ModScale::wrap)
            rest[info.param] = static_cast<float>(hba::core::displayValue(info, static_cast<double>(rest[info.param])));
    return rest;
}

hba::kit::LaneReport Model::reportedLane(int m) const {
    const auto& v = visuals();
    const auto i = static_cast<std::size_t>(m);
    return {v.modPhase[i], v.modClock[i], v.modValue[i], v.modTime[i]};
}

Voices Model::playedVoices() const {
    const auto& v = visuals();
    if (v.voiceCount > 0) {
        Voices out;
        out.count = v.voiceCount;
        out.rootNote = v.rootNote;
        // The sides are the voicing's, from the notes' order.
        std::array<int, kMaxVoices> notes{};
        for (int i = 0; i < v.voiceCount; ++i)
            notes[static_cast<std::size_t>(i)] = v.rootNote + i;
        const Voices shape = chordVoices(notes, v.voiceCount, 0.0, Tuning::equal, 0.0, sampleRate());
        for (int i = 0; i < v.voiceCount; ++i) {
            out.voice[static_cast<std::size_t>(i)].hz = static_cast<double>(v.voiceHz[static_cast<std::size_t>(i)]);
            out.voice[static_cast<std::size_t>(i)].side = shape.voice[static_cast<std::size_t>(i)].side;
        }
        return out;
    }
    const Params p = playedParams();
    const auto all = chords();
    const auto slot = static_cast<std::size_t>(std::clamp(p.choice(ParamId::chord), 0, kChordSlots - 1));
    const Chord chord = all[slot].empty() ? defaultChords()[0] : all[slot];
    std::array<int, kMaxVoices> notes{};
    const int n = chordNotes(chord, p.choice(ParamId::octave) - 2, notes);
    return chordVoices(notes, n, static_cast<double>(p[ParamId::shift]), static_cast<Tuning>(p.choice(ParamId::tuning)),
                       static_cast<double>(p[ParamId::detune]), sampleRate());
}

float Model::wiredKey() const {
    hba::core::Fnv1a h;
    h.add(restHash());
    for (const auto& ch : chords())
        h.add(ch.mask).add(ch.root);
    const auto& v = visuals();
    h.add(v.slot).add(v.voiceCount);
    for (int i = 0; i < std::clamp(v.voiceCount, 0, kMaxVoices); ++i)
        h.add(v.voiceHz[static_cast<std::size_t>(i)]);
    return static_cast<float>(h.value() % 1000003ull);
}

std::string_view Model::destGroup(int param) const {
    switch (spec(static_cast<ParamId>(param)).section) {
    case Section::colour:
        return "Colour";
    case Section::engine:
        return "Engines";
    case Section::chords:
        return "Chords";
    case Section::space:
        return "Space";
    case Section::vowel:
        return "Vowel";
    case Section::shield:
        return "Shield";
    case Section::sub:
        return "Sub";
    case Section::tame:
        return "Tame";
    case Section::output:
        return "Output";
    case Section::motion:
        return "Motion";
    default:
        return "Colour";
    }
}

std::vector<std::string> Model::destGroupOrder() const {
    return {"Colour", "Engines", "Chords", "Space", "Vowel", "Shield", "Sub", "Tame", "Output", "Motion"};
}

} // namespace pv::ui
