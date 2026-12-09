// SPDX-License-Identifier: GPL-3.0-or-later
// Mutate: a variation of the sound as it is. A product marks, beside each parameter in its own table, how far a
// Mutate may move it (a share of the control's travel at full amount; 0, the default, never), and the player sets how
// much of that one press uses. A choice or a switch with a share is picked anew with that probability. A variation
// that plays louder than the studio's level-jump limit, or drops away, is drawn back toward the sound it came from
// until it does not; one that cannot be is not made.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace hba::core {

// The amounts the editor offers (a share of each parameter's own reach), and where a new instance starts: half,
// a variation that still sounds like the patch.
inline constexpr std::array<float, 5> kMutateAmounts{0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
inline constexpr float kMutateDefaultAmount = 0.5f;

// The studio's limit on a level jump from one gesture, the one every factory macro is audited against
// (.claude/skills/hba-preset-macros): at most 3 dB louder in RMS, sample peak and the loudest 100 ms, which reads as
// the same sound a little louder rather than a jump to catch on the fader; and at most 9 dB quieter in RMS, so a
// variation never drops away to nothing.
inline constexpr float kMutateMaxRiseDb = 3.0f;
inline constexpr float kMutateMaxFallDb = 9.0f;

// A variation over the limit is drawn back toward the sound by half, this many times, before it is given up; a press
// then draws another, up to this many in all.
inline constexpr int kMutatePullBacks = 4;
inline constexpr int kMutateDrawsPerPress = 4;

// How a render plays, in dBFS: RMS over the whole of it, its sample peak, and the RMS of its loudest 100 ms.
struct Level {
    float rmsDb = -200.0f;
    float peakDb = -200.0f;
    float loudestDb = -200.0f;
};

inline float powerDb(double meanSquare) {
    if (!std::isfinite(meanSquare))
        return std::numeric_limits<float>::quiet_NaN();
    return meanSquare > 1.0e-20 ? static_cast<float>(10.0 * std::log10(meanSquare)) : -200.0f;
}

// Both channels, each sample counted once per channel; the loudest 100 ms is found on a 25 ms hop.
inline Level measureLevel(std::span<const float> left, std::span<const float> right, double sampleRate) {
    const std::size_t frames = std::min(left.size(), right.size());
    Level level;
    if (frames == 0 || !(sampleRate > 0.0))
        return level;
    std::vector<double> power(frames);
    double total = 0.0;
    float peak = 0.0f;
    for (std::size_t i = 0; i < frames; ++i) {
        if (!std::isfinite(left[i]) || !std::isfinite(right[i])) {
            const float nan = std::numeric_limits<float>::quiet_NaN();
            return {nan, nan, nan};
        }
        const double l = left[i], r = right[i];
        power[i] = 0.5 * (l * l + r * r);
        total += power[i];
        peak = std::max({peak, std::abs(left[i]), std::abs(right[i])});
    }
    level.rmsDb = powerDb(total / static_cast<double>(frames));
    level.peakDb = peak > 0.0f ? 20.0f * std::log10(peak) : -200.0f;
    const auto window = std::clamp<std::size_t>(static_cast<std::size_t>(std::lround(0.1 * sampleRate)), 1, frames);
    const auto hop = std::max<std::size_t>(1, window / 4);
    double loudest = 0.0;
    for (std::size_t start = 0; start + window <= frames; start += hop) {
        double sum = 0.0;
        for (std::size_t i = start; i < start + window; ++i)
            sum += power[i];
        loudest = std::max(loudest, sum / static_cast<double>(window));
    }
    level.loudestDb = powerDb(loudest);
    return level;
}

// Interleaved stereo.
inline Level measureLevel(std::span<const float> interleaved, double sampleRate) {
    const std::size_t frames = interleaved.size() / 2;
    std::vector<float> left(frames), right(frames);
    for (std::size_t i = 0; i < frames; ++i) {
        left[i] = interleaved[2 * i];
        right[i] = interleaved[2 * i + 1];
    }
    return measureLevel(left, right, sampleRate);
}

// Whether `after` keeps within the limit of `before`.
inline bool withinLevel(const Level& before, const Level& after) {
    if (!std::isfinite(after.rmsDb) || !std::isfinite(after.peakDb) || !std::isfinite(after.loudestDb))
        return false;
    return after.rmsDb <= before.rmsDb + kMutateMaxRiseDb && after.peakDb <= before.peakDb + kMutateMaxRiseDb &&
           after.loudestDb <= before.loudestDb + kMutateMaxRiseDb && after.rmsDb >= before.rmsDb - kMutateMaxFallDb;
}

// One parameter as Mutate sees it: where its control sits (0..1 of its travel; a choice's index over its last), how
// far it may move at full amount, and how many steps it has (0 for a continuous value, a switch's 2).
struct MutateSlot {
    float position = 0.0f;
    float share = 0.0f;
    int steps = 0;
};

// A seeded draw that is the same on every platform and standard library (splitmix64), so a seed is a variation.
class MutateRandom {
  public:
    explicit MutateRandom(std::uint32_t seed) : state_(0x243F6A8885A308D3ull ^ seed) {}
    std::uint64_t next() {
        std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    // [0, 1)
    float unit() { return static_cast<float>(next() >> 40) * (1.0f / 16777216.0f); }

  private:
    std::uint64_t state_;
};

inline int stepIndex(const MutateSlot& slot, float position) {
    return std::clamp(static_cast<int>(std::lround(position * static_cast<float>(slot.steps - 1))), 0, slot.steps - 1);
}

// A variation of `slots` at `amount` (0..1): each continuous value moves by up to share x amount of its travel,
// either way (folding back in at the ends rather than piling up there); each choice is picked anew, from its other
// steps, with probability share x amount.
inline std::vector<float> drawMutation(std::span<const MutateSlot> slots, float amount, std::uint32_t seed) {
    MutateRandom random(seed);
    std::vector<float> out(slots.size());
    const float a = std::clamp(std::isfinite(amount) ? amount : 0.0f, 0.0f, 1.0f);
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const MutateSlot& s = slots[i];
        const float reach = std::clamp(s.share * a, 0.0f, 1.0f);
        const float u = random.unit(), v = random.unit();
        out[i] = s.position;
        if (reach <= 0.0f)
            continue;
        if (s.steps >= 2) {
            if (u >= reach)
                continue;
            const int now = stepIndex(s, s.position);
            int pick = std::min(static_cast<int>(v * static_cast<float>(s.steps - 1)), s.steps - 2);
            if (pick >= now)
                ++pick;
            out[i] = static_cast<float>(pick) / static_cast<float>(s.steps - 1);
        } else {
            float moved = s.position + (2.0f * u - 1.0f) * reach;
            if (moved < 0.0f)
                moved = -moved;
            if (moved > 1.0f)
                moved = 2.0f - moved;
            out[i] = std::clamp(moved, 0.0f, 1.0f);
        }
    }
    return out;
}

// `drawn` taken `t` of the way from where the slots sit: continuous values part-way, choices only whole (t = 1).
inline std::vector<float> pullBack(std::span<const MutateSlot> slots, std::span<const float> drawn, float t) {
    std::vector<float> out(slots.size());
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const float from = slots[i].position;
        if (slots[i].steps >= 2)
            out[i] = t >= 1.0f ? drawn[i] : from;
        else
            out[i] = from + (drawn[i] - from) * t;
    }
    return out;
}

// A Mutate: the variation drawn, or as much of it as keeps within the level limit. `levelOf(positions)` is how the
// sound plays with the slots at `positions` (first called with where they sit now); when it cannot say (nothing),
// the variation is made unmeasured. Nothing when the variation changes nothing or every pull-back breaks the limit.
template <typename LevelOf>
std::optional<std::vector<float>> mutateWithinLevel(std::span<const MutateSlot> slots, float amount, std::uint32_t seed,
                                                    LevelOf&& levelOf) {
    std::vector<float> now(slots.size());
    for (std::size_t i = 0; i < slots.size(); ++i)
        now[i] = slots[i].position;
    const std::vector<float> drawn = drawMutation(slots, amount, seed);
    if (drawn == now)
        return std::nullopt;
    const std::optional<Level> before = levelOf(std::span<const float>(now));
    if (!before)
        return drawn;
    float t = 1.0f;
    for (int attempt = 0; attempt <= kMutatePullBacks; ++attempt, t *= 0.5f) {
        std::vector<float> candidate = pullBack(slots, drawn, t);
        if (candidate == now)
            break;
        const std::optional<Level> after = levelOf(std::span<const float>(candidate));
        if (after && withinLevel(*before, *after))
            return candidate;
    }
    return std::nullopt;
}

} // namespace hba::core
