// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hatflux 4-lane 32-step Micro-Groove Top-Loop pattern, club groove generators & multi-lane GM SMF MIDI export.
#pragma once

#include "ss/params.h"

#include <hba/core/smf.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <string_view>
#include <vector>

namespace ss {

enum class GrooveLane : std::uint8_t { hat = 0, shk = 1, cym = 2, met = 3, count = 4 };

inline constexpr std::array<std::string_view, kGrooveLanes> kGrooveLaneNames{"HAT", "SHK", "CYM", "MET"};
// Standard GM / Live Drum Rack MIDI output notes for each lane (HAT open uses 46, closed uses 42!)
inline constexpr std::array<int, kGrooveLanes> kGrooveLaneMidiNotes{42, 70, 51, 56};
// The tempos a host's transport can reach the engine with.
inline constexpr double kMinBpm = 20.0;
inline constexpr double kMaxBpm = 400.0;
// How far full Swing moves an off-beat, in steps.
inline constexpr double kGrooveSwingDepth = 0.36;
// How far Humanize at full moves a step's time, in milliseconds, and its velocity, as a share.
inline constexpr double kGrooveHumanMs = 9.5;
inline constexpr double kGrooveHumanVelocity = 0.14;
// A hat step this open or more plays, and exports, as the open hat.
inline constexpr float kGrooveOpenHat = 0.42f;

// The furthest a step can be set before or after its place, in milliseconds.
inline constexpr int kGrooveTimingMs = 35;

struct GrooveStep {
    bool active = false;
    std::uint8_t vel = 100;   // 1..127 hit velocity
    std::uint8_t open = 15;   // 0..100 clutch openness (HAT) or brightness/accent (SHK/CYM/MET)
    std::int8_t timing = 0;   // -kGrooveTimingMs (early) .. +kGrooveTimingMs (late)
    std::uint8_t ratchet = 1; // 1..4 sub-step ratchet burst
    std::uint8_t prob = 100;  // 0..100% probability

    constexpr bool operator==(const GrooveStep&) const noexcept = default;
    constexpr float openness() const noexcept { return static_cast<float>(open) * 0.01f; }
};

struct GroovePattern {
    std::array<std::array<GrooveStep, kGrooveSteps>, kGrooveLanes> lanes{};

    constexpr bool operator==(const GroovePattern&) const noexcept = default;
};

// Where a step sits, in steps from the start of the song. Swing holds back every second one.
constexpr double grooveStepPlace(int songStep, double swing01) noexcept HBA_NONBLOCKING {
    return songStep + ((songStep & 1) != 0 ? std::clamp(swing01, 0.0, 1.0) * kGrooveSwingDepth : 0.0);
}

// What a step plays, decided by its number in the song alone: the sequencer, which can meet a step before its place,
// and the exported clip both read it here.
struct GrooveStepPlay {
    int hits = 0;          // none where the step is off or its chance doesn't come up
    double offsetMs = 0.0; // before its place where negative
    std::array<float, 4> velocity{};
};

inline GrooveStepPlay grooveStepPlay(const GrooveStep& st, int lane, int songStep,
                                     double human01) noexcept HBA_NONBLOCKING {
    GrooveStepPlay play{};
    if (!st.active || st.prob == 0)
        return play;
    std::uint32_t h =
        static_cast<std::uint32_t>(songStep) * 73856093u ^ static_cast<std::uint32_t>(lane) * 19349663u ^ 0x51730001u;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    if (st.prob < 100 && static_cast<int>(h % 100u) >= static_cast<int>(st.prob))
        return play;
    const double timing01 = static_cast<double>((h >> 8) & 0xffu) / 127.5 - 1.0;
    const double velocity01 = static_cast<double>((h >> 16) & 0xffu) / 127.5 - 1.0;
    play.hits = std::clamp(static_cast<int>(st.ratchet), 1, 4);
    play.offsetMs = static_cast<double>(st.timing) + timing01 * kGrooveHumanMs * human01;
    for (int r = 0; r < play.hits; ++r)
        play.velocity[static_cast<std::size_t>(r)] =
            std::clamp(static_cast<float>(st.vel) / 127.0f * (1.0f - 0.14f * static_cast<float>(r)) *
                           (1.0f + static_cast<float>(velocity01 * kGrooveHumanVelocity * human01)),
                       0.08f, 1.0f);
    return play;
}

// Built-in signature club top-loop generators (deterministic & immediately musical!)
inline GroovePattern makeUkgGroovePattern() noexcept {
    GroovePattern p{};
    // Lane 0 (HAT): classic shuffling 2-step UK garage closed/open hat pocket with micro-pushed ghosts
    constexpr std::array<int, 16> hOn{1, 0, 1, 1, 1, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 0};
    constexpr std::array<int, 16> hVel{112, 0, 96, 54, 108, 0, 104, 62, 114, 0, 98, 58, 106, 68, 110, 0};
    constexpr std::array<int, 16> hOpen{12, 0, 72, 8, 14, 0, 68, 10, 12, 0, 82, 8, 16, 12, 76, 0};
    constexpr std::array<int, 16> hTim{0, 0, 8, 14, 0, 0, 9, 12, 0, 0, 7, 15, 0, 11, 8, 0};
    for (int i = 0; i < 32; ++i) {
        const auto m = static_cast<std::size_t>(i % 16);
        auto& s = p.lanes[0][static_cast<std::size_t>(i)];
        s.active = hOn[m] != 0;
        s.vel = static_cast<std::uint8_t>(hVel[m] > 0 ? hVel[m] : 90);
        s.open = static_cast<std::uint8_t>(hOpen[m]);
        s.timing = static_cast<std::int8_t>(hTim[m]);
        s.ratchet = (i == 15 || i == 31) ? 2 : 1;
        s.prob = (m == 3 || m == 11) ? 85 : 100;
    }
    // Lane 1 (SHK): rolling 16th ghost shaker weaving around the open hats
    for (int i = 0; i < 32; ++i) {
        auto& s = p.lanes[1][static_cast<std::size_t>(i)];
        s.active = (i % 2 == 1) || (i % 4 == 0);
        s.vel = static_cast<std::uint8_t>((i % 4 == 2) ? 94 : ((i % 2 == 1) ? 64 : 78));
        s.open = static_cast<std::uint8_t>((i % 4 == 2) ? 70 : 35);
        s.timing = static_cast<std::int8_t>((i % 2 == 1) ? 10 : -2);
    }
    // Lane 2 (CYM): subtle ride bell punctuation on off-beats
    for (int i : {0, 6, 12, 16, 22, 28}) {
        auto& s = p.lanes[2][static_cast<std::size_t>(i)];
        s.active = true;
        s.vel = static_cast<std::uint8_t>(i % 16 == 0 ? 82 : 64);
        s.open = 45;
    }
    // Lane 3 (MET): syncopated metallic micro-tick on step 3, 11, 14
    for (int i : {3, 11, 14, 19, 27, 30}) {
        auto& s = p.lanes[3][static_cast<std::size_t>(i)];
        s.active = true;
        s.vel = static_cast<std::uint8_t>(i % 16 == 14 ? 92 : 66);
        s.open = 55;
        s.prob = 85;
    }
    return p;
}

inline GroovePattern makeTechnoGroovePattern() noexcept {
    GroovePattern p{};
    // Driving Berlin 16th hi-hat engine with pumping off-beat open hats & ratcheted fills
    for (int i = 0; i < 32; ++i) {
        const int m = i % 16;
        auto& h = p.lanes[0][static_cast<std::size_t>(i)];
        h.active = true;
        h.vel = static_cast<std::uint8_t>((m % 4 == 2) ? 122 : ((m % 2 == 0) ? 78 : 62));
        h.open = static_cast<std::uint8_t>((m % 4 == 2) ? 78 : ((m == 15) ? 45 : 10));
        h.timing = static_cast<std::int8_t>((m % 2 == 1) ? 4 : 0);
        h.ratchet = (i == 31) ? 3 : 1;

        auto& sh = p.lanes[1][static_cast<std::size_t>(i)];
        sh.active = (m % 2 == 1);
        sh.vel = static_cast<std::uint8_t>((m % 4 == 3) ? 84 : 58);
        sh.open = 40;

        auto& cy = p.lanes[2][static_cast<std::size_t>(i)];
        cy.active = (m % 4 == 2);
        cy.vel = 76;
        cy.open = 55;

        auto& mt = p.lanes[3][static_cast<std::size_t>(i)];
        mt.active = (m == 3 || m == 7 || m == 14);
        mt.vel = static_cast<std::uint8_t>(m == 14 ? 98 : 72);
        mt.open = 65;
    }
    return p;
}

inline GroovePattern makeDnbGroovePattern() noexcept {
    GroovePattern p{};
    // Tight 172 BPM rolling breakbeat top-loop with crisp shaker ghosting & ride splash
    constexpr std::array<int, 16> hVel{116, 62, 108, 72, 92, 66, 114, 58, 104, 68, 118, 60, 96, 74, 110, 64};
    constexpr std::array<int, 16> hOpen{14, 8, 52, 10, 12, 8, 64, 10, 16, 8, 74, 10, 12, 10, 48, 18};
    for (int i = 0; i < 32; ++i) {
        const auto m = static_cast<std::size_t>(i % 16);
        auto& h = p.lanes[0][static_cast<std::size_t>(i)];
        h.active = true;
        h.vel = static_cast<std::uint8_t>(hVel[m]);
        h.open = static_cast<std::uint8_t>(hOpen[m]);
        h.ratchet = (i == 15 || i == 31) ? 2 : 1;

        auto& sh = p.lanes[1][static_cast<std::size_t>(i)];
        sh.active = true;
        sh.vel = static_cast<std::uint8_t>((i % 2 == 0) ? 74 : 52);
        sh.open = static_cast<std::uint8_t>((i % 4 == 2) ? 68 : 30);

        auto& cy = p.lanes[2][static_cast<std::size_t>(i)];
        cy.active = (i == 0 || i == 10 || i == 16 || i == 26);
        cy.vel = static_cast<std::uint8_t>(i % 16 == 0 ? 104 : 84);
        cy.open = 70;

        auto& mt = p.lanes[3][static_cast<std::size_t>(i)];
        mt.active = (i % 16 == 7 || i % 16 == 13);
        mt.vel = 78;
        mt.open = 60;
    }
    return p;
}

inline GroovePattern makeHouseGroovePattern() noexcept {
    GroovePattern p{};
    // Classic 909/disco off-beat open hat + swung 16th tambourine/shaker top-loop
    for (int i = 0; i < 32; ++i) {
        const int m = i % 16;
        auto& h = p.lanes[0][static_cast<std::size_t>(i)];
        h.active = (m % 2 == 0) || (m == 7) || (m == 15);
        h.vel = static_cast<std::uint8_t>((m % 4 == 2) ? 120 : ((m % 4 == 0) ? 72 : 66));
        h.open = static_cast<std::uint8_t>((m % 4 == 2) ? 84 : 10);
        h.timing = static_cast<std::int8_t>((m % 2 == 1) ? 9 : 0);

        auto& sh = p.lanes[1][static_cast<std::size_t>(i)];
        sh.active = true;
        sh.vel = static_cast<std::uint8_t>((m % 4 == 2) ? 96 : ((m % 2 == 1) ? 58 : 74));
        sh.open = static_cast<std::uint8_t>((m % 4 == 2) ? 65 : 28);
        sh.timing = static_cast<std::int8_t>((m % 2 == 1) ? 8 : 0);

        auto& cy = p.lanes[2][static_cast<std::size_t>(i)];
        cy.active = (m == 0 || m == 8);
        cy.vel = 68;
        cy.open = 40;
    }
    return p;
}

inline GroovePattern defaultGroovePattern() noexcept { return makeTechnoGroovePattern(); }

// The groove's first `bars` bars from the start of the song, as a Standard MIDI File (Format 0, 480 TPQ) with each lane
// on its GM drum note. A hit due before the start plays at it, as it does when the song starts there.
inline std::vector<std::uint8_t> buildGrooveMidiBytes(const GroovePattern& pat, std::array<int, kGrooveLanes> laneLens,
                                                      int rateIdx, float swing01, float human01, double bpm,
                                                      int bars = 2) {
    constexpr int kTpq = 480;
    const double stepQ = kGrooveRateQuarters[static_cast<std::size_t>(std::clamp(rateIdx, 0, 5))];
    const double stepTicks = stepQ * static_cast<double>(kTpq);
    const double totalQ = std::max(1, bars) * 4.0;
    const int totalSteps = std::max(1, static_cast<int>(std::llround(totalQ / stepQ)));
    const double msToTicks = (std::clamp(bpm, kMinBpm, kMaxBpm) / 60000.0) * static_cast<double>(kTpq);

    struct MidiEv {
        int tick = 0;
        bool on = true;
        int note = 42;
        int vel = 100;
    };
    std::vector<MidiEv> evs;
    evs.reserve(static_cast<std::size_t>(totalSteps * 6));

    for (int lane = 0; lane < kGrooveLanes; ++lane) {
        const int len = std::clamp(laneLens[static_cast<std::size_t>(lane)], 1, kGrooveSteps);
        for (int s = 0; s < totalSteps; ++s) {
            const auto& st = pat.lanes[static_cast<std::size_t>(lane)][static_cast<std::size_t>(s % len)];
            const auto play = grooveStepPlay(st, lane, s, human01);
            if (play.hits == 0)
                continue;
            const int note = (lane == 0 && st.openness() >= kGrooveOpenHat)
                                 ? 46
                                 : kGrooveLaneMidiNotes[static_cast<std::size_t>(lane)];
            const double first = std::max(0.0, grooveStepPlace(s, swing01) * stepTicks + play.offsetMs * msToTicks);
            const double subTicks = stepTicks / static_cast<double>(play.hits);
            const int durTicks = std::max(12, static_cast<int>(std::llround(subTicks * 0.55)));
            for (int r = 0; r < play.hits; ++r) {
                const int tOn = static_cast<int>(std::llround(first + static_cast<double>(r) * subTicks));
                const int vel = static_cast<int>(std::lround(play.velocity[static_cast<std::size_t>(r)] * 127.0f));
                evs.push_back({tOn, true, note, vel});
                evs.push_back({tOn + durTicks, false, note, 0});
            }
        }
    }

    std::stable_sort(evs.begin(), evs.end(), [](const MidiEv& a, const MidiEv& b) {
        if (a.tick != b.tick)
            return a.tick < b.tick;
        if (a.on != b.on)
            return !a.on && b.on; // NoteOff before NoteOn on same tick!
        return a.note < b.note;
    });

    hba::core::SmfTrack track;
    track.name = "Hatflux Top-Loop";
    track.events.reserve(evs.size());
    for (const auto& e : evs) {
        const auto t = static_cast<std::uint32_t>(std::max(0, e.tick));
        if (e.on) {
            track.events.push_back(hba::core::SmfEvent::msg(t, 1, 0x99u,
                                                            static_cast<std::uint8_t>(std::clamp(e.note, 0, 127)),
                                                            static_cast<std::uint8_t>(std::clamp(e.vel, 1, 127))));
        } else {
            track.events.push_back(
                hba::core::SmfEvent::msg(t, 0, 0x89u, static_cast<std::uint8_t>(std::clamp(e.note, 0, 127)), 0u));
        }
    }
    const auto endTick = static_cast<std::uint32_t>(std::max(1, static_cast<int>(std::llround(totalQ * kTpq))));
    return hba::core::encodeSmf(std::array<hba::core::SmfTrack, 1>{std::move(track)}, static_cast<std::uint16_t>(kTpq),
                                bpm, endTick);
}

} // namespace ss
