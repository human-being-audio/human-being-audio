// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What a key does in each Keys mode: the engine plays from these and the PLAY page names them, so the two cannot
// disagree. Middle C (MIDI 60) plays the Keys lane as set in Pitch and RND.
#pragma once

#include "cl/kit.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace cl::keys {

inline constexpr int kMiddleC = 60;

// Pitch: one semitone a key from middle C, three octaves either way.
inline double semitones(int note) noexcept HBA_NONBLOCKING {
    return static_cast<double>(std::clamp(note - kMiddleC, -36, 36));
}

inline kit::Voice transposed(kit::Voice v, double st) noexcept HBA_NONBLOCKING {
    v.pitchHz = std::clamp(v.pitchHz * std::exp2(st / 12.0), kit::kPitchMinHz, kit::kPitchMaxHz);
    return v;
}

// Roll: the twelve keys of an octave are twelve rates, slow to fast, in beats: 1/4, 1/4T, 1/8, 1/8T, 1/16, 1/16T,
// 1/32, 1/32T, 1/64, 1/64T, 1/128 and 1/128T. Every octave repeats them.
inline constexpr std::array<double, 12> kRollBeats{1.0,   2.0 / 3.0,  0.5,        1.0 / 3.0,  0.25,       1.0 / 6.0,
                                                   0.125, 1.0 / 12.0, 1.0 / 16.0, 1.0 / 24.0, 1.0 / 32.0, 1.0 / 48.0};
inline constexpr std::array<const char*, 12> kRollNames{"1/4",  "1/4T",  "1/8",  "1/8T",  "1/16",  "1/16T",
                                                        "1/32", "1/32T", "1/64", "1/64T", "1/128", "1/128T"};

constexpr int pitchClass(int note) noexcept HBA_NONBLOCKING { return ((note % 12) + 12) % 12; }

inline double rollBeats(int note) noexcept HBA_NONBLOCKING {
    return kRollBeats[static_cast<std::size_t>(pitchClass(note))];
}

// Flam: a grace hit at 55% of the key's velocity, then the hit itself. C spaces them 50 ms apart, B 6 ms; every
// octave repeats them.
inline constexpr double kFlamWideMs = 50.0;
inline constexpr double kFlamTightMs = 6.0;
inline constexpr double kFlamGrace = 0.55;

inline double flamMs(int note) noexcept HBA_NONBLOCKING {
    return kFlamWideMs * std::pow(kFlamTightMs / kFlamWideMs, static_cast<double>(pitchClass(note)) / 11.0);
}

// RND: every key its own variation of the lane, the same each time it is played; middle C plays the lane as set.
// Pitch moves up to 5 semitones, decay by up to 0.8 octave, character, tone A and B by up to 0.3, sweep by up to 40%
// and pan by up to 0.3.
inline kit::Voice varied(kit::Voice v, int note) noexcept HBA_NONBLOCKING {
    if (note == kMiddleC)
        return v;
    auto seed = static_cast<std::uint32_t>(note) * 2654435761u + 0x9E3779B9u;
    const auto next = [&seed]() noexcept HBA_NONBLOCKING {
        seed = seed * 1664525u + 1013904223u;
        return static_cast<double>(seed >> 8) / static_cast<double>(1u << 24) * 2.0 - 1.0;
    };
    v.pitchHz = std::clamp(v.pitchHz * std::exp2(next() * 5.0 / 12.0), kit::kPitchMinHz, kit::kPitchMaxHz);
    v.decayMs = std::clamp(v.decayMs * std::exp2(next() * 0.8), kit::kDecayMinMs, kit::kDecayMaxMs);
    v.character = std::clamp(v.character + 0.3 * next(), 0.0, 1.0);
    v.toneA = std::clamp(v.toneA + 0.3 * next(), 0.0, 1.0);
    v.toneB = std::clamp(v.toneB + 0.3 * next(), 0.0, 1.0);
    v.sweepSt = std::clamp(v.sweepSt * (1.0 + 0.4 * next()), kit::kSweepMinSt, kit::kSweepMaxSt);
    v.pan = std::clamp(v.pan + 0.3 * next(), -1.0, 1.0);
    return v;
}

} // namespace cl::keys
