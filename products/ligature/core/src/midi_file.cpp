// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/midi_file.h"

#include "lg/compiled.h"

#include <hba/core/smf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace lg {

namespace {

bool audible(const Song& song, Role r) {
    bool anySolo = false;
    for (const auto& p : song.parts)
        anySolo = anySolo || p.solo;
    const auto& p = song.part(r);
    return !p.mute && (!anySolo || p.solo);
}

std::uint32_t ticks(double beats) {
    return static_cast<std::uint32_t>(std::max(0.0, std::round(beats * static_cast<double>(kMidiFilePpq))));
}

std::vector<std::uint8_t> encode(const std::vector<TimedNote>& notes, std::optional<Role> role, double bpm,
                                 double endBeats, const std::string& name, const Song* song = nullptr) {
    const auto toEvents = [&](Role r, std::vector<hba::core::SmfEvent>& events) {
        const int chNum = song != nullptr ? song->channelFor(r) : midiChannel(r);
        const auto ch = static_cast<std::uint8_t>(role ? 0 : std::clamp(chNum - 1, 0, 15));
        for (const auto& n : notes) {
            if (n.role != r)
                continue;
            const auto pitch = static_cast<std::uint8_t>(std::clamp(n.pitch, 0, 127));
            const auto vel = static_cast<std::uint8_t>(std::clamp(n.velocity, 1, 127));
            // Note-offs sort before note-ons at the same tick so a repeated note retriggers.
            events.push_back(
                hba::core::SmfEvent::msg(ticks(n.startBeats), 1, static_cast<std::uint8_t>(0x90u | ch), pitch, vel));
            events.push_back(hba::core::SmfEvent::msg(ticks(std::max(n.endBeats, n.startBeats + 1.0 / 64.0)), 0,
                                                      static_cast<std::uint8_t>(0x80u | ch), pitch, 0));
        }
    };
    const auto end = ticks(endBeats);
    if (role) {
        std::array<hba::core::SmfTrack, 1> tracks;
        tracks[0].name = name + " " + std::string(roleName(*role));
        toEvents(*role, tracks[0].events);
        return hba::core::encodeSmf(tracks, kMidiFilePpq, bpm, end);
    }
    std::array<hba::core::SmfTrack, kRoleCount> tracks;
    for (int r = 0; r < kRoleCount; ++r) {
        tracks[static_cast<std::size_t>(r)].name = name + " " + std::string(roleName(static_cast<Role>(r)));
        toEvents(static_cast<Role>(r), tracks[static_cast<std::size_t>(r)].events);
    }
    return hba::core::encodeSmf(tracks, kMidiFilePpq, bpm, end);
}

// The notes of one pass of `p` starting at `offsetBeats`, as the engine plays them: each written note through
// lg::playNote with the song's Play and its own macro values (velocity, length, octave, strum, swing and routes).
void appendPattern(std::vector<TimedNote>& out, const Song& song, const Pattern& p, double offsetBeats,
                   std::optional<Role> role, double bpm, const MacroValues* macros) {
    auto compiled = std::make_unique<CompiledPattern>();
    compilePattern(p, *compiled);
    PlayContext context;
    context.passStart = offsetBeats;
    context.passBeats = p.bars * 4.0;
    context.bridge = p.bridge;
    context.bpm = bpm;
    context.macros = macros != nullptr ? *macros : song.macros;
    for (int i = 0; i < compiled->count; ++i) {
        const auto written = writtenNote(*compiled, i, offsetBeats);
        const auto r = static_cast<Role>(written.part);
        if ((role && r != *role) || !audible(song, r))
            continue;
        const auto played = playNote(song.play, written, context);
        if (played.velocity > 0)
            out.push_back({played.on, played.off, played.pitch, played.velocity, r});
    }
}

} // namespace

std::vector<std::uint8_t> itemMidiFile(Document& doc, ItemRef item, std::optional<Role> role, double bpm,
                                       const MacroValues* macros) {
    const auto& p = doc.pattern(item);
    std::vector<TimedNote> notes;
    appendPattern(notes, doc.song(), p, 0.0, role, bpm, macros);
    return encode(notes, role, bpm, p.bars * 4.0, doc.song().name + " " + itemKey(doc.song(), item), &doc.song());
}

std::vector<std::uint8_t> songMidiFile(Document& doc, std::optional<Role> role, double bpm, int passes,
                                       const MacroValues* macros) {
    std::vector<TimedNote> notes;
    double at = 0.0;
    const auto& song = doc.song();
    for (int s = 0; s < static_cast<int>(song.sections.size()); ++s) {
        const auto& sp = doc.pattern(ItemRef::section(s));
        for (int k = 0; k < std::max(1, passes); ++k) {
            appendPattern(notes, song, sp, at, role, bpm, macros);
            at += sp.bars * 4.0;
        }
        if (s < static_cast<int>(song.bridges.size()) && s + 1 < static_cast<int>(song.sections.size())) {
            const auto& bp = doc.pattern(ItemRef::bridge(s));
            appendPattern(notes, song, bp, at, role, bpm, macros);
            at += bp.bars * 4.0;
        }
    }
    return encode(notes, role, bpm, at, song.name, &song);
}

std::vector<std::uint8_t> notesMidiFile(const std::vector<TimedNote>& notes, std::optional<Role> role, double bpm) {
    double end = 0.0;
    std::vector<TimedNote> kept;
    for (const auto& n : notes)
        if (!role || n.role == *role) {
            kept.push_back(n);
            end = std::max(end, n.endBeats);
        }
    return encode(kept, role, bpm, std::ceil(end / 4.0) * 4.0, "Ligature performance");
}

} // namespace lg
