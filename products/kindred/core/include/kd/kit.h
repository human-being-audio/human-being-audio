// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A kit's document beside its parameters: each pad's sound, lock and label, and the beat. A kit preset carries it
// (kd/preset.h), the session keeps it, and an undo step restores it.
#pragma once
#include "kd/params.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace kd {
// Kick, snare, clap, closed hat, open hat and tom, then three Flex pads that hold any family.
inline constexpr std::size_t kPads = kPadCount, kFlex = 6, kSteps = 16, kLabels = 17;
inline constexpr std::uint8_t kOtherDrum = 6;
// A step's velocity is 1 to 127. Zero is a rest.
struct Pattern {
    std::array<std::array<std::uint8_t, kSteps>, kPads> steps{};
    bool operator==(const Pattern&) const = default;
};
enum class Chain : std::uint8_t { a, b, ab, aaab };
constexpr std::size_t chainBars(Chain c) noexcept HBA_NONBLOCKING {
    return c == Chain::aaab ? 4 : c == Chain::ab ? 2 : 1;
}
// 0 plays A and 1 plays B in this bar of the chain.
constexpr std::size_t variationAt(Chain c, std::size_t bar) noexcept HBA_NONBLOCKING {
    return c == Chain::b ? 1 : c == Chain::ab ? bar % 2 : c == Chain::aaab ? (bar % 4 == 3 ? 1 : 0) : 0;
}
// Swing delays every off sixteenth, from straight at 0 to a 75 % shuffle at 1.
constexpr double stepBeats(std::size_t step, float swing) noexcept HBA_NONBLOCKING {
    const double share = .5 + .25 * static_cast<double>(swing);
    return .5 * (step % 2 ? 1 - share : share);
}
Pattern defaultPattern(bool b);
// The kit's beat: what the sampler plays besides its parameters.
struct Beat {
    std::array<Pattern, 2> patterns{defaultPattern(false), defaultPattern(true)};
    Chain chain = Chain::a;
    bool operator==(const Beat&) const = default;
};
bool validBeat(const Beat&);
// Each pad's model label (kd/model.h's kRoles): the first six pads their own, a Flex pad that of the sound it holds.
// Level matching aims each hit at its label's loudness.
using Labels = std::array<std::uint8_t, kPads>;
Labels defaultLabels();
bool validLabels(const Labels&);

// A pad's sound as a kit names it: by the SHA-256 of its audio, with the reference the browser recalls a sound outside
// the map by and the name a missing sound is reported by. A recipe's pad names no sound: it is filled from the
// player's library, from the pad's label, when the kit loads.
struct KitPad {
    std::string sha256, reference, sound; // `sound` as soundName cuts it
    bool locked = false, fill = false;
    bool operator==(const KitPad&) const = default;
};
// A sound's name as a kit holds it: at most 256 bytes of UTF-8, never cut inside a character.
std::string soundName(std::string name);
struct Kit {
    std::array<KitPad, kPads> pads{};
    Labels labels = defaultLabels();
    Beat beat{};
    // What the pads a recipe leaves to fill are drawn with: the same seed fills them alike from the same map, after a
    // load, an undo, A/B or a recall.
    std::uint64_t seed = 0;
    bool operator==(const Kit&) const = default;
};
} // namespace kd
