// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// X/Y mappings of the six PLAY programs: Repeat, Roll, Density, Rate, Drop, Fill. The engine plays from these and
// the PLAY surface draws its zones from them, so the two cannot disagree.
#pragma once

#include "cl/groove.h"
#include "cl/resolve.h"

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>

namespace cl::pads {

inline constexpr double kPadQuantizeBeats = 0.25; // pads engage on the next 1/16, whatever the scene quantize is

// Repeat X: a window of 1, 1/2, 1/4 or 1/8 beat.
constexpr double repeatWindowBeats(float x) noexcept HBA_NONBLOCKING {
    return x < 0.25f ? 1.0 : (x < 0.5f ? 0.5 : (x < 0.75f ? 0.25 : 0.125));
}

// Repeat Y: how the repeats move over the bar after the pad engages. Below the middle they fall, softer and lower,
// to a quarter of their velocity and an octave down at the bottom; above it they rise, from a third of their velocity
// and an octave down at the top up to as played. At the middle they repeat as played. Pitch moves the onboard kit
// only; velocity moves MIDI out too.
struct RepeatShape {
    double velocity = 1.0;  // scales each repeat's velocity
    double semitones = 0.0; // moves each repeat's pitch
};

inline constexpr double kRepeatFallTo = 0.25;
inline constexpr double kRepeatRiseFrom = 0.35;
inline constexpr double kRepeatOctave = 12.0;

inline RepeatShape repeatShape(float y, double beatsSinceEngaged) noexcept HBA_NONBLOCKING {
    const double through = std::clamp(beatsSinceEngaged / 4.0, 0.0, 1.0);
    const double amount = std::clamp((static_cast<double>(y) - 0.5) * 2.0, -1.0, 1.0);
    if (amount < 0.0) {
        const double a = -amount * through;
        return {1.0 - (1.0 - kRepeatFallTo) * a, -kRepeatOctave * a};
    }
    const double a = amount * (1.0 - through);
    return {1.0 - (1.0 - kRepeatRiseFrom) * a, -kRepeatOctave * a};
}

inline int shapedVelocity(int velocity, double scale) noexcept HBA_NONBLOCKING {
    return std::clamp(static_cast<int>(std::lround(static_cast<double>(velocity) * scale)), 1, 127);
}

// Roll X: 1/8, 1/16, 1/16 triplet or 1/32, in pattern beats.
constexpr double rollStepBeats(float x) noexcept HBA_NONBLOCKING {
    return x < 0.25f ? 0.5 : (x < 0.5f ? 0.25 : (x < 0.75f ? 1.0 / 6.0 : 0.125));
}

// Roll Y: the lane it rolls. Bottom third kick, middle third snare, top third closed hat.
constexpr int rollLane(float y) noexcept HBA_NONBLOCKING { return y < 1.0f / 3.0f ? 0 : (y < 2.0f / 3.0f ? 1 : 4); }

inline constexpr int kRollVelocityFrom = 72;
inline constexpr int kRollVelocityTo = 120;

// Roll velocity rises across each bar: 72 on the bar's first roll note, 120 on its last. `beatInBar` is the note's
// place in its bar on the pattern's clock; `stepBeats` the roll's grid, so the last note of a bar is 4 - stepBeats.
inline int rollVelocity(double beatInBar, double stepBeats) noexcept HBA_NONBLOCKING {
    const double span = std::max(1.0e-9, 4.0 - stepBeats);
    const double t = std::clamp(beatInBar / span, 0.0, 1.0);
    return static_cast<int>(std::lround(static_cast<double>(kRollVelocityFrom) +
                                        static_cast<double>(kRollVelocityTo - kRollVelocityFrom) * t));
}

// Rate X: half time, dotted (2/3), triplet (3/2) or double time, on top of the Rate parameter. There is no 1x zone:
// the pattern at its own speed is what plays when the pad is let go.
constexpr double rateMultiplier(float x) noexcept HBA_NONBLOCKING {
    return x < 0.25f ? 0.5 : (x < 0.5f ? 2.0 / 3.0 : (x < 0.75f ? 1.5 : 2.0));
}

// Rate Y: below 30% kick and snare only; above 70% no kick.
constexpr bool rateKeepsLane(float y, int lane) noexcept HBA_NONBLOCKING {
    if (y < 0.30f)
        return lane <= 1;
    if (y > 0.70f)
        return lane != 0;
    return true;
}

// Drop X: four zones, left to right.
enum class DropZone { silence, kickOnly, kickAndSnare, noKick };

constexpr DropZone dropZone(float x) noexcept HBA_NONBLOCKING {
    return x < 0.25f ? DropZone::silence
                     : (x < 0.5f ? DropZone::kickOnly : (x < 0.75f ? DropZone::kickAndSnare : DropZone::noKick));
}

constexpr bool dropIsSilence(float x) noexcept HBA_NONBLOCKING { return dropZone(x) == DropZone::silence; }

// The lanes a Drop zone lets through: none; kick; kick and snare; everything except kick.
constexpr bool dropKeepsLane(float x, int lane) noexcept HBA_NONBLOCKING {
    switch (dropZone(x)) {
    case DropZone::silence:
        return false;
    case DropZone::kickOnly:
        return lane == 0;
    case DropZone::kickAndSnare:
        return lane <= 1;
    case DropZone::noKick:
        return lane != 0;
    }
    return true;
}

// Drop Y: a DJ filter on the onboard kit. Below the middle a low-pass closes, to 180 Hz at the bottom; above it a
// high-pass opens, to 3 kHz at the top; within 4% of the middle the kit is open. The position runs -1 (low-pass shut)
// through 0 (open) to 1 (high-pass at its highest).
inline constexpr double kDropOpenBand = 0.04;
inline constexpr double kDropLowHz = 180.0;
inline constexpr double kDropHighHz = 3000.0;
inline constexpr double kDropOpenLowHz = 20000.0;
inline constexpr double kDropOpenHighHz = 20.0;
inline constexpr double kDropQ = 0.9;

inline double dropFilterPosition(float y) noexcept HBA_NONBLOCKING {
    const double off = std::clamp(static_cast<double>(y), 0.0, 1.0) - 0.5;
    const double past = std::max(0.0, std::abs(off) - kDropOpenBand) / (0.5 - kDropOpenBand);
    return off < 0.0 ? -past : past;
}

// The filter's corner at a position: the low-pass's below 0, the high-pass's above.
inline double dropFilterHz(double position) noexcept HBA_NONBLOCKING {
    const double p = std::clamp(std::abs(position), 0.0, 1.0);
    return position < 0.0 ? kDropOpenLowHz * std::pow(kDropLowHz / kDropOpenLowHz, p)
                          : kDropOpenHighHz * std::pow(kDropHighHz / kDropOpenHighHz, p);
}

// Fill X: every hit in the fill window plays at least 1, 2, 3 or 4 ratchets. Fill Y: a crescendo through the window,
// none at the bottom; at the top the window starts at 30% of its velocity and reaches it on the bar's last step.
constexpr int fillRatchets(float x) noexcept HBA_NONBLOCKING {
    return x < 0.25f ? 1 : (x < 0.5f ? 2 : (x < 0.75f ? 3 : 4));
}

inline constexpr double kFillCrescendoFrom = 0.30;

inline double fillCrescendo(float y, double through) noexcept HBA_NONBLOCKING {
    const double a = static_cast<double>(std::clamp(y, 0.0f, 1.0f));
    return 1.0 - (1.0 - kFillCrescendoFrom) * a * (1.0 - std::clamp(through, 0.0, 1.0));
}

// The Fill pad's shape on one resolved bar whose fill window starts at `fromStep`.
inline void shapeFill(ResolvedBar& bar, int fromStep, float x, float y) noexcept HBA_NONBLOCKING {
    const int ratchets = fillRatchets(x);
    const double span = static_cast<double>(std::max(1, kStepsPerBar - 1 - fromStep));
    for (auto& lane : bar.lanes)
        for (int step = std::max(0, fromStep); step < kStepsPerBar; ++step) {
            ResolvedStep& s = lane[static_cast<std::size_t>(step)];
            if (s.velocity == 0)
                continue;
            s.ratchet = static_cast<std::uint8_t>(std::max<int>(s.ratchet, ratchets));
            s.velocity = static_cast<std::uint8_t>(
                shapedVelocity(s.velocity, fillCrescendo(y, static_cast<double>(step - fromStep) / span)));
        }
}

} // namespace cl::pads
