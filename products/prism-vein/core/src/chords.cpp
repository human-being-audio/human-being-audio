// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pv/chords.h"

#include <hba/core/preset_json.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace pv {

namespace {

constexpr std::array<std::string_view, 12> kPitchNames{"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};

// Just intervals from the root, by semitone.
constexpr std::array<double, 12> kJustRatios{1.0,         16.0 / 15.0, 9.0 / 8.0, 6.0 / 5.0, 5.0 / 4.0, 4.0 / 3.0,
                                             45.0 / 32.0, 3.0 / 2.0,   8.0 / 5.0, 5.0 / 3.0, 9.0 / 5.0, 15.0 / 8.0};

struct Quality {
    std::uint16_t intervals; // bit n: n semitones above the root
    std::string_view suffix;
};

constexpr std::uint16_t bits(std::initializer_list<int> list) {
    std::uint16_t m = 0;
    for (int i : list)
        m = static_cast<std::uint16_t>(m | (1u << i));
    return m;
}

// The names a producer reads, most specific first.
constexpr std::array<Quality, 30> kQualities{{
    {bits({0, 4, 7}), ""},
    {bits({0, 3, 7}), " m"},
    {bits({0, 4, 7, 11}), " maj7"},
    {bits({0, 3, 7, 10}), " m7"},
    {bits({0, 4, 7, 10}), " 7"},
    {bits({0, 4, 7, 11, 2}), " maj9"},
    {bits({0, 3, 7, 10, 2}), " m9"},
    {bits({0, 4, 7, 10, 2}), " 9"},
    {bits({0, 3, 7, 10, 2, 5}), " m11"},
    {bits({0, 3, 7, 10, 5}), " m11"},
    {bits({0, 4, 7, 11, 2, 6}), " maj9#11"},
    {bits({0, 4, 7, 11, 6}), " maj7#11"},
    {bits({0, 2, 7}), " sus2"},
    {bits({0, 5, 7}), " sus4"},
    {bits({0, 2, 5, 7}), " sus2/4"},
    {bits({0, 5, 7, 10}), " 7sus4"},
    {bits({0, 7}), "5"},
    {bits({0, 7, 2}), "5 add9"},
    {bits({0, 3, 6}), " dim"},
    {bits({0, 3, 6, 9}), " dim7"},
    {bits({0, 3, 6, 10}), " m7b5"},
    {bits({0, 4, 8}), " aug"},
    {bits({0, 4, 7, 2}), " add9"},
    {bits({0, 3, 7, 2}), " m add9"},
    {bits({0, 4, 7, 9}), " 6"},
    {bits({0, 3, 7, 9}), " m6"},
    {bits({0, 4, 7, 9, 2}), " 6/9"},
    {bits({0, 3, 7, 11}), " m maj7"},
    {bits({0, 1, 3, 7}), " m b9"},
    {bits({0, 5, 10}), " quartal"},
}};

std::uint16_t relativeMask(const Chord& chord) {
    std::uint16_t rel = 0;
    for (int pc = 0; pc < 12; ++pc)
        if ((chord.mask & (1u << pc)) != 0u)
            rel = static_cast<std::uint16_t>(rel | (1u << ((pc - chord.root + 12) % 12)));
    return rel;
}

double midiToHz(double note) noexcept PV_NONBLOCKING { return 440.0 * std::exp2((note - 69.0) / 12.0); }

int parsePitchClass(std::string name) {
    std::string t;
    for (char c : name)
        if (c != ' ')
            t.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (t.empty() || t[0] < 'a' || t[0] > 'g')
        return -1;
    static constexpr std::array<int, 7> kSemis{9, 11, 0, 2, 4, 5, 7}; // a b c d e f g
    int pc = kSemis[static_cast<std::size_t>(t[0] - 'a')];
    for (std::size_t i = 1; i < t.size(); ++i) {
        if (t[i] == '#')
            ++pc;
        else if (t[i] == 'b')
            --pc;
        else
            return -1;
    }
    return (pc % 12 + 12) % 12;
}

} // namespace

Chord makeChord(int rootPc, std::initializer_list<int> intervals) noexcept PV_NONBLOCKING {
    Chord c;
    c.root = static_cast<std::uint8_t>((rootPc % 12 + 12) % 12);
    c.mask = static_cast<std::uint16_t>(1u << c.root);
    for (int i : intervals)
        c.mask = static_cast<std::uint16_t>(c.mask | (1u << ((c.root + i) % 12 + 12) % 12));
    return c;
}

Chord sanitised(Chord chord) noexcept PV_NONBLOCKING {
    chord.root = static_cast<std::uint8_t>(chord.root % 12);
    chord.mask = static_cast<std::uint16_t>(chord.mask & 0x0FFFu);
    if (chord.mask != 0u)
        chord.mask = static_cast<std::uint16_t>(chord.mask | (1u << chord.root));
    return chord;
}

Chords defaultChords() noexcept PV_NONBLOCKING {
    return {makeChord(5, {3, 7, 10, 14}), makeChord(1, {4, 7, 11}), makeChord(8, {4, 7}), makeChord(3, {2, 7})};
}

std::string_view pitchClassName(int pc) noexcept { return kPitchNames[static_cast<std::size_t>((pc % 12 + 12) % 12)]; }

std::string chordName(const Chord& chord) {
    if (chord.empty())
        return "-";
    const std::uint16_t rel = relativeMask(chord);
    const std::string root(pitchClassName(chord.root));
    for (const auto& q : kQualities)
        if (q.intervals == rel)
            return root + std::string(q.suffix);
    if (rel == 1u)
        return root;
    std::string rest;
    for (int i = 1; i < 12; ++i)
        if ((rel & (1u << i)) != 0u) {
            if (!rest.empty())
                rest += ' ';
            rest += pitchClassName(chord.root + i);
        }
    return root + " (" + rest + ")";
}

int chordNotes(const Chord& chord, int octave, std::array<int, kMaxVoices>& notes) noexcept PV_NONBLOCKING {
    if (chord.empty())
        return 0;
    const int root = 45 + ((chord.root - 9 + 12) % 12) + 12 * octave;
    int count = 0;
    for (int i = 0; i < 12 && count < kMaxVoices; ++i)
        if ((chord.mask & (1u << ((chord.root + i) % 12))) != 0u)
            notes[static_cast<std::size_t>(count++)] = root + i;
    return count;
}

ProgressionPlace progressionAt(const Chords& chords, int progression, int chordParam,
                               double ppq) noexcept PV_NONBLOCKING {
    std::array<int, kChordSlots> order{};
    int count = 0;
    for (int s = 0; s < kChordSlots; ++s)
        if (!chords[static_cast<std::size_t>(s)].empty())
            order[static_cast<std::size_t>(count++)] = s;
    ProgressionPlace place;
    const int start = std::clamp(chordParam, 0, kChordSlots - 1);
    if (count == 0) {
        place.slot = place.next = start;
        return place;
    }
    // The first non-empty slot at or after the chord parameter starts the progression.
    int first = 0;
    for (int i = 0; i < count; ++i)
        if (order[static_cast<std::size_t>(i)] >= start) {
            first = i;
            break;
        }
    const int p = std::clamp(progression, 0, static_cast<int>(kProgressionQuarters.size()) - 1);
    const double length = kProgressionQuarters[static_cast<std::size_t>(p)];
    if (length <= 0.0 || count == 1) {
        place.slot = order[static_cast<std::size_t>(first)];
        place.next = place.slot;
        place.phase = length > 0.0 ? ppq / length - std::floor(ppq / length) : 0.0;
        return place;
    }
    const double steps = std::floor(ppq / length);
    place.step = static_cast<std::int64_t>(steps);
    place.phase = ppq / length - steps;
    const auto wrap = [count](std::int64_t i) { return static_cast<int>(((i % count) + count) % count); };
    place.slot = order[static_cast<std::size_t>(wrap(first + place.step))];
    place.next = order[static_cast<std::size_t>(wrap(first + place.step + 1))];
    return place;
}

Voices chordVoices(const std::array<int, kMaxVoices>& notes, int count, double shiftSt, Tuning tuning, double detuneCt,
                   double sampleRate) noexcept PV_NONBLOCKING {
    Voices v;
    v.count = std::clamp(count, 0, kMaxVoices);
    if (v.count == 0)
        return v;
    const int root = notes[0];
    v.rootNote = root;
    const double rootHz = midiToHz(static_cast<double>(root) + shiftSt);
    const double top = 0.42 * std::max(sampleRate, 8000.0);
    for (int i = 0; i < v.count; ++i) {
        const int n = notes[static_cast<std::size_t>(i)];
        // Every voice above the root is pulled half the detune up or down, alternately.
        const double micro = i == 0 ? 0.0 : ((i % 2 == 1) ? 0.5 : -0.5) * detuneCt * 0.01;
        double hz = 0.0;
        switch (tuning) {
        case Tuning::just: {
            const int rel = n - root;
            const int oct = rel >= 0 ? rel / 12 : -((11 - rel) / 12);
            const int step = rel - 12 * oct;
            hz = rootHz * kJustRatios[static_cast<std::size_t>(step)] * std::exp2(static_cast<double>(oct)) *
                 std::exp2(micro / 12.0);
            break;
        }
        case Tuning::neuro:
            hz = rootHz * std::pow(2.0045, (static_cast<double>(n - root) + micro) / 12.0);
            break;
        case Tuning::equal:
            hz = midiToHz(static_cast<double>(n) + shiftSt + micro);
            break;
        }
        auto& voice = v.voice[static_cast<std::size_t>(i)];
        voice.hz = std::clamp(hz, 24.0, top);
        // The root in the middle; the others alternately right and left, further out as they climb.
        voice.side = i == 0 ? 0.0f
                            : ((i % 2 == 1) ? 1.0f : -1.0f) *
                                  (0.4f + 0.6f * static_cast<float>(i) / static_cast<float>(std::max(1, v.count - 1)));
    }
    return v;
}

std::optional<Chords> parseChordsJson(std::string_view json) {
    const auto value = hba::core::Json::parse(json, nullptr, false);
    if (!value.is_array() || value.size() > static_cast<std::size_t>(kChordSlots))
        return std::nullopt;
    Chords chords{};
    for (auto& c : chords)
        c = Chord{0, 0};
    for (std::size_t s = 0; s < value.size(); ++s) {
        const auto& list = value[s];
        if (!list.is_array() || list.size() > 12)
            return std::nullopt;
        Chord c{0, 0};
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (!list[i].is_string())
                return std::nullopt;
            const int pc = parsePitchClass(list[i].get<std::string>());
            if (pc < 0)
                return std::nullopt;
            if (i == 0)
                c.root = static_cast<std::uint8_t>(pc);
            c.mask = static_cast<std::uint16_t>(c.mask | (1u << pc));
        }
        chords[s] = c;
    }
    return chords;
}

std::string serialiseChordsJson(const Chords& chords) {
    hba::core::Json list = hba::core::Json::array();
    for (const auto& c : chords) {
        hba::core::Json notes = hba::core::Json::array();
        if (!c.empty()) {
            notes.push_back(std::string(pitchClassName(c.root)));
            for (int i = 1; i < 12; ++i)
                if ((c.mask & (1u << ((c.root + i) % 12))) != 0u)
                    notes.push_back(std::string(pitchClassName(c.root + i)));
        }
        list.push_back(std::move(notes));
    }
    return list.dump();
}

} // namespace pv
