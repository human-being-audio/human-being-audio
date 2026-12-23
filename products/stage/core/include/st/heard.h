// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the ear makes of a track's sound (engine/include/st/ear.h), about every 11 ms: plain data, sent to the Screen as
// it is and read by the matrix as sources. Everything is 0..1 but the pitch.
#pragma once

#include <array>
#include <cstdint>
#include <type_traits>

namespace st {

inline constexpr int kSpectrumBands = 64;
inline constexpr int kBands = 8;
// The spectrum's bands are evenly spaced in pitch across this range; the eight bands are eight of them each.
inline constexpr float kSpectrumLowHz = 30.0f;
inline constexpr float kSpectrumHighHz = 16000.0f;
// A band's level in dB from here up to a full-scale sine maps to 0..1.
inline constexpr float kHeardFloorDb = -72.0f;
// What `pitch` holds when nothing pitched is heard.
inline constexpr float kNoPitch = -1.0f;

struct Heard {
    std::uint32_t frame = 0; // counts analysis frames, so a reader knows a new one
    float level = 0.0f;
    float low = 0.0f;
    float mid = 0.0f;
    float high = 0.0f;
    float onset = 0.0f;     // 1 at an attack, then falling
    float bright = 0.0f;    // where the spectrum's weight sits, 100 Hz to 10 kHz on a log scale
    float noise = 0.0f;     // spectral flatness: 0 a tone, 1 white noise
    float pitch = kNoPitch; // a MIDI note number, fractions included
    std::array<float, kBands> bands{};
    std::array<float, kSpectrumBands> spectrum{};
};
static_assert(std::is_trivially_copyable_v<Heard>, "Heard crosses to the pump thread and the editor by copy");

} // namespace st
