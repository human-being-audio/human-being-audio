// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/compiled.h"

#include "lg/document.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace lg {

const CompiledPattern& CompiledSong::pattern(ItemRef item, int fit) const noexcept HBA_NONBLOCKING {
    if (!item.isBridge())
        return sections[static_cast<std::size_t>(std::clamp(item.index, 0, kMaxSections - 1))];
    const auto& b = bridges[static_cast<std::size_t>(std::clamp(item.index, 0, kMaxBridges - 1))];
    if (fit <= 0 || fit >= b.bars)
        return b.full;
    const int f = std::clamp(fit, 1, std::min(b.bars, kMaxBridgeSqueezeBars));
    return b.fits[static_cast<std::size_t>(f - 1)];
}

int CompiledSong::barsOf(ItemRef item) const noexcept HBA_NONBLOCKING {
    if (!item.isBridge())
        return sections[static_cast<std::size_t>(std::clamp(item.index, 0, kMaxSections - 1))].bars;
    return bridges[static_cast<std::size_t>(std::clamp(item.index, 0, kMaxBridges - 1))].bars;
}

int CompiledSong::bridgeIndex(int from, int to) const noexcept HBA_NONBLOCKING {
    for (int i = 0; i < bridgeCount; ++i)
        if (bridges[static_cast<std::size_t>(i)].from == from && bridges[static_cast<std::size_t>(i)].to == to)
            return i;
    return -1;
}

void compilePattern(const Pattern& pattern, CompiledPattern& out) {
    out.bars = pattern.bars;
    out.count = 0;
    out.slamTail = pattern.bridge && (pattern.route == RouteId::slam || pattern.dropBreath);
    out.spanCount = std::min(static_cast<int>(pattern.spans.size()), static_cast<int>(out.spanStarts.size()));
    for (int i = 0; i < out.spanCount; ++i)
        out.spanStarts[static_cast<std::size_t>(i)] = pattern.spans[static_cast<std::size_t>(i)].start;
    for (const auto& n : pattern.notes) {
        if (out.count >= kMaxCompiledNotes)
            break;
        auto& c = out.notes[static_cast<std::size_t>(out.count++)];
        c = CompiledNote{};
        c.start = n.start;
        c.end = n.start + n.dur;
        c.pitch = static_cast<std::uint8_t>(std::clamp(n.pitch, 0, 127));
        c.velocity = static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(n.velocity * 127.0f)), 1, 127));
        c.role = static_cast<std::uint8_t>(n.role);
        c.span = static_cast<std::uint8_t>(std::clamp(n.span, 0, 255));
    }
    auto& notes = out.notes;
    const auto note = [&notes](int i) -> CompiledNote& { return notes[static_cast<std::size_t>(i)]; };
    // Chords: the notes that start together (within 1e-4 steps), numbered from the lowest, so Strum can spread them.
    std::vector<int> chord;
    for (int i = 0; i < out.count;) {
        if (note(i).role != static_cast<std::uint8_t>(Role::chords)) {
            ++i;
            continue;
        }
        chord.clear();
        const float first = note(i).start;
        int j = i;
        for (; j < out.count && note(j).start - first < 1e-4f; ++j)
            if (note(j).role == static_cast<std::uint8_t>(Role::chords))
                chord.push_back(j);
        std::stable_sort(chord.begin(), chord.end(), [&](int a, int b) { return note(a).pitch < note(b).pitch; });
        const auto voices = static_cast<std::uint8_t>(std::min<std::size_t>(chord.size(), 255));
        for (std::size_t k = 0; k < chord.size(); ++k) {
            note(chord[k]).chordVoice = static_cast<std::uint8_t>(std::min<std::size_t>(k, 255));
            note(chord[k]).chordVoices = voices;
        }
        i = j;
    }
    // Bass and melody: the note each plays into, so a longer length never rings over it. A section loops: its last
    // note leads into its first, one pattern later. A bridge's last note leads nowhere.
    const float total = static_cast<float>(out.bars * kStepsPerBar);
    for (const Role role : {Role::bass, Role::melody}) {
        int first = -1, previous = -1;
        for (int i = 0; i < out.count; ++i) {
            if (note(i).role != static_cast<std::uint8_t>(role))
                continue;
            if (previous >= 0) {
                note(previous).nextStart = note(i).start;
                note(previous).nextPitch = note(i).pitch;
            } else {
                first = i;
            }
            previous = i;
        }
        if (previous >= 0 && !pattern.bridge) {
            note(previous).nextStart = note(first).start + total;
            note(previous).nextPitch = note(first).pitch;
        }
    }
}

WrittenNote writtenNote(const CompiledPattern& pattern, int index, double itemStartBeat) noexcept HBA_NONBLOCKING {
    WrittenNote w;
    if (pattern.count <= 0)
        return w;
    const auto& n = pattern.notes[static_cast<std::size_t>(std::clamp(index, 0, pattern.count - 1))];
    w.onset = itemStartBeat + n.start / 4.0;
    w.end = itemStartBeat + n.end / 4.0;
    w.pitch = n.pitch;
    w.velocity = n.velocity;
    w.part = n.role;
    w.chordVoice = n.chordVoice;
    w.chordVoices = std::max<int>(1, n.chordVoices);
    w.nextOnset = n.nextStart >= 0.0f ? itemStartBeat + n.nextStart / 4.0 : -1.0;
    w.nextPitch = n.nextPitch;
    return w;
}

bool heldDouble(const CompiledNote& note, int holdPass) noexcept HBA_NONBLOCKING {
    return holdPass >= 2 &&
           (note.role == static_cast<std::uint8_t>(Role::chords) ||
            note.role == static_cast<std::uint8_t>(Role::arp)) &&
           (note.end - note.start) >= 2.0f;
}

float heldSecondStep(const CompiledNote& note) noexcept HBA_NONBLOCKING {
    return note.start + (note.end - note.start) * 0.5f;
}

WrittenNote heldFirst(const CompiledPattern& pattern, int index, double itemStartBeat) noexcept HBA_NONBLOCKING {
    WrittenNote w = writtenNote(pattern, index, itemStartBeat);
    if (pattern.count <= 0)
        return w;
    const auto& n = pattern.notes[static_cast<std::size_t>(std::clamp(index, 0, pattern.count - 1))];
    w.end = itemStartBeat + (n.start + (n.end - n.start) * 0.48f) / 4.0;
    return w;
}

WrittenNote heldSecond(const CompiledPattern& pattern, int index, double itemStartBeat) noexcept HBA_NONBLOCKING {
    WrittenNote w = writtenNote(pattern, index, itemStartBeat);
    if (pattern.count <= 0)
        return w;
    const auto& n = pattern.notes[static_cast<std::size_t>(std::clamp(index, 0, pattern.count - 1))];
    w.onset = itemStartBeat + heldSecondStep(n) / 4.0;
    w.velocity = std::clamp(static_cast<int>(std::lround(static_cast<float>(n.velocity) * 0.95f)), 1, 127);
    return w;
}

namespace {

// `patternOf(item, bars)` gives the item's pattern at `bars` (0 for a section, the full length or a squeeze for a
// bridge), either freshly built or from the document's cache.
template <typename PatternOf>
void compileWith(const Song& song, CompiledSong& out, std::uint64_t revision, PatternOf&& patternOf) {
    out.revision = revision;
    out.bpm = static_cast<float>(song.bpm);
    out.sectionCount = std::min(static_cast<int>(song.sections.size()), kMaxSections);
    for (int s = 0; s < out.sectionCount; ++s)
        out.sectionUid[static_cast<std::size_t>(s)] = song.sections[static_cast<std::size_t>(s)].uid;
    out.bridgeCount = std::min(static_cast<int>(song.bridges.size()), kMaxBridges);
    bool anySolo = false;
    for (const auto& p : song.parts)
        anySolo = anySolo || p.solo;
    for (int r = 0; r < kRoleCount; ++r) {
        const auto role = static_cast<Role>(r);
        const auto& p = song.parts[static_cast<std::size_t>(r)];
        out.audible[static_cast<std::size_t>(r)] = !p.mute && (!anySolo || p.solo);
        out.midiChannels[static_cast<std::size_t>(r)] =
            static_cast<std::uint8_t>(std::clamp(song.channelFor(role) - 1, 0, 15));
    }
    for (int s = 0; s < out.sectionCount; ++s) {
        compilePattern(patternOf(ItemRef::section(s), 0), out.sections[static_cast<std::size_t>(s)]);
        auto& kc = out.keyChords[static_cast<std::size_t>(s)];
        std::vector<int> lead;
        for (int d = 0; d < 7; ++d) {
            const auto v = voiceChord(diatonic(song.sections[static_cast<std::size_t>(s)].key, d, 2),
                                      lead.empty() ? nullptr : &lead, true);
            lead = v.lead;
            const int n = std::min(static_cast<int>(v.notes.size()), 5);
            const int bass = bassPitch(diatonic(song.sections[static_cast<std::size_t>(s)].key, d, 0).root);
            kc.notes[static_cast<std::size_t>(d)][0] = static_cast<std::uint8_t>(bass);
            for (int i = 0; i < n; ++i)
                kc.notes[static_cast<std::size_t>(d)][static_cast<std::size_t>(i + 1)] =
                    static_cast<std::uint8_t>(std::clamp(v.notes[static_cast<std::size_t>(i)], 0, 127));
            kc.count[static_cast<std::size_t>(d)] = static_cast<std::uint8_t>(n + 1);
        }
    }
    for (int b = 0; b < out.bridgeCount; ++b) {
        const auto& src = song.bridges[static_cast<std::size_t>(b)];
        auto& dst = out.bridges[static_cast<std::size_t>(b)];
        dst.from = src.from;
        dst.to = src.to;
        dst.bars = src.bars;
        compilePattern(patternOf(ItemRef::bridge(b), src.bars), dst.full);
        const int maxFit = std::min(src.bars, kMaxBridgeSqueezeBars);
        for (int fit = 1; fit <= maxFit; ++fit)
            compilePattern(patternOf(ItemRef::bridge(b), fit), dst.fits[static_cast<std::size_t>(fit - 1)]);
    }
}

} // namespace

void compileSong(const Song& song, CompiledSong& out, std::uint64_t revision) {
    compileWith(song, out, revision, [&song](ItemRef item, int bars) { return buildPattern(song, item, bars); });
}

// Document::pattern(bridge, its full length) is the cached full pattern, which buildPattern builds identically with
// barsOverride 0 or the bridge's own length; every other squeeze is cached under its own length.
void compileSong(Document& document, CompiledSong& out) {
    compileWith(document.song(), out, document.revision(),
                [&document](ItemRef item, int bars) -> const Pattern& { return document.pattern(item, bars); });
}

} // namespace lg
