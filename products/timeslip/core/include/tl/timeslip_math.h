// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Single source of truth for Timeslip's causal time-offset math, cycle timing, 12-slot bank and the original move
// stamps.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

namespace tl {

inline constexpr int kSlotCount = 12;
inline constexpr int kBandCount = 3;
inline constexpr int kWaveBins = 128;
inline constexpr int kSlotNameCap = 16;
inline constexpr int kMidiBaseNote = 48; // C3..B3 (48..59) trigger Slots 1..12 when MIDI Notes is enabled

inline constexpr std::array<double, 10> kCycleLenQuarters{{
    0.5,  // 1/8 bar
    1.0,  // 1/4 bar
    2.0,  // 1/2 bar
    3.0,  // 3 beats
    4.0,  // 1 bar
    5.0,  // 5 beats
    6.0,  // 6 beats
    7.0,  // 7 beats
    8.0,  // 2 bars
    16.0, // 4 bars
}};

inline constexpr std::array<double, 6> kQuantQuarters{{
    0.0,  // Instant
    0.25, // 1/16
    0.5,  // 1/8
    1.0,  // 1/4
    2.0,  // 1/2
    4.0,  // 1 Bar
}};

enum class PlayMode : std::uint8_t { always, hold, latch, oneShot };
enum class ReadMode : std::uint8_t { tape, syncPitch, formant, freezeGrain };
enum class BandScale : std::uint8_t { bypass, half, unity, doubleRate, reverse };

enum class TimeMove : std::uint8_t {
    clean,
    halfTime,
    halfTimeBounce,
    vinylStop,
    tapeBrakeEnd,
    vinylSpinUp,
    reverseBeat,
    reverseHalf,
    reverseBar,
    quarterRepeat,
    eighthStutter,
    sixteenthRatchet,
    tripletChop,
    doubleTime,
    turntableChirp,
    babyScratch,
    backspin,
    slowMoFreeze,
    pendulum,
    staircase,
    tapeWobble,
    gallop,
    quarterDrop,
    octaveFlick,
    count
};
inline constexpr int kTimeMoveCount = static_cast<int>(TimeMove::count);

enum class GateMove : std::uint8_t {
    open,
    sidechainPump,
    trance16,
    syncopated,
    transformCut,
    offbeatSwell,
    halfBreath,
    tripletGate,
    beat4Drop,
    stutterChop,
    reverseRamp,
    dubStepper,
    count
};
inline constexpr int kGateMoveCount = static_cast<int>(GateMove::count);

inline constexpr std::array<std::string_view, kTimeMoveCount> kTimeMoveNames{{
    "Clean",        "Half-Time",   "Half Bounce", "Vinyl Stop",   "Tape Brake",   "Spin-Up",
    "Rev Beat",     "Rev Half",    "Rev Bar",     "1/4 Repeat",   "1/8 Stutter",  "1/16 Ratchet",
    "Triplet Chop", "Double-Time", "Chirp",       "Baby Scratch", "Backspin",     "Slow Freeze",
    "Pendulum",     "Staircase",   "Tape Wobble", "Gallop",       "Quarter Drop", "Octave Flick",
}};

inline constexpr std::array<std::string_view, kGateMoveCount> kGateMoveNames{{
    "Open",
    "Pump",
    "Trance 1/16",
    "Syncopated",
    "Transform",
    "Offbeat",
    "Half Breath",
    "Triplet",
    "Beat-4 Cut",
    "1/8 Chop",
    "Rev Ramp",
    "Dub Step",
}};

struct SlotName {
    std::array<char, kSlotNameCap> text{};

    constexpr std::string_view view() const noexcept HBA_NONBLOCKING {
        std::size_t n = 0;
        while (n < kSlotNameCap - 1 && text[n] != '\0')
            ++n;
        return {text.data(), n};
    }

    constexpr void assign(std::string_view src) noexcept HBA_NONBLOCKING {
        const std::size_t n = src.size() < (kSlotNameCap - 1) ? src.size() : (kSlotNameCap - 1);
        for (std::size_t i = 0; i < n; ++i)
            text[i] = src[i];
        for (std::size_t i = n; i < kSlotNameCap; ++i)
            text[i] = '\0';
    }

    friend constexpr bool operator==(const SlotName& a, const SlotName& b) noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < kSlotNameCap; ++i)
            if (a.text[i] != b.text[i])
                return false;
        return true;
    }
};

struct SlotData {
    SlotName name{};
    hba::dsp::Curve timeCurve{};
    hba::dsp::Curve gateCurve{};
    float pitchOffsetSt = 0.0f;
    int cycleOverride = -1; // -1 follows global cycleLen, 0..9 overrides

    friend bool operator==(const SlotData& a, const SlotData& b) noexcept HBA_NONBLOCKING {
        return a.name == b.name && a.timeCurve == b.timeCurve && a.gateCurve == b.gateCurve &&
               a.pitchOffsetSt == b.pitchOffsetSt && a.cycleOverride == b.cycleOverride;
    }
};
static_assert(std::is_trivially_copyable_v<SlotData>, "SlotData crosses StateMailbox by copy");

using SlotBank = std::array<SlotData, kSlotCount>;

hba::dsp::Curve makeTimeMove(TimeMove move) noexcept HBA_NONBLOCKING;
hba::dsp::Curve makeGateMove(GateMove move) noexcept HBA_NONBLOCKING;
SlotData makeSlot(std::string_view label, TimeMove timeMove, GateMove gateMove = GateMove::open,
                  float pitchOffsetSt = 0.0f, int cycleOverride = -1) noexcept HBA_NONBLOCKING;
SlotBank defaultSlotBank() noexcept HBA_NONBLOCKING;

// Effective cycle length in quarter notes, applying feel (Straight/Dotted/Triplet) and stepped musical Speed.
inline double effectiveCycleQuarters(int cycleLenIndex, int feelIndex, double speedRaw) noexcept HBA_NONBLOCKING {
    const int li = std::clamp(cycleLenIndex, 0, static_cast<int>(kCycleLenQuarters.size()) - 1);
    const double base = kCycleLenQuarters[static_cast<std::size_t>(li)];
    const double feel = hba::dsp::laneFeelFactor(feelIndex);
    const double speed = hba::dsp::laneSpeedStep(speedRaw);
    const double quarters = (base * feel) / (speed > 1.0e-6 ? speed : 1.0);
    return quarters > 1.0e-4 ? quarters : 1.0e-4;
}

// Beat-locked, swung cycle phase in [0, 1). Shared by Engine and Editor so the playhead matches audio to the sample.
inline double resolveCyclePhase(double ppq, double cycleQuarters, double swing,
                                double phaseDeg) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(ppq) || !(cycleQuarters > 1.0e-6))
        return 0.0;
    const double swungPpq = hba::dsp::laneSwingWarp(ppq, swing);
    const double raw = swungPpq / cycleQuarters + phaseDeg / 360.0;
    const double wrapped = raw - std::floor(raw);
    return wrapped >= 0.0 && wrapped < 1.0 ? wrapped : 0.0;
}

// Normalised causal delay in [0, 1] from a Time Curve value y in [-1, 1] (top +1 = 0 delay, bottom -1 = full cycle).
inline double curveYToDelayNorm(double curveY) noexcept HBA_NONBLOCKING {
    const double y = std::clamp(std::isfinite(curveY) ? curveY : 1.0, -1.0, 1.0);
    return 0.5 * (1.0 - y);
}

// Causal delay in beats for one channel/band. Always >= 0 (never reads future samples).
inline double evalBandDelayBeats(const hba::dsp::Curve& timeCurve, double phase, double cycleQuarters,
                                 double masterDepth, double bandDepth, BandScale scale,
                                 double scrubOffset) noexcept HBA_NONBLOCKING {
    if (scale == BandScale::bypass)
        return 0.0;

    double evalPhase = phase;
    double scaleMul = 1.0;
    if (scale == BandScale::half) {
        scaleMul = 0.5;
    } else if (scale == BandScale::doubleRate) {
        const double p2 = phase * 2.0;
        evalPhase = p2 - std::floor(p2);
        scaleMul = 0.5;
    } else if (scale == BandScale::reverse) {
        const double inv = 1.0 - (phase - std::floor(phase));
        evalPhase = inv >= 1.0 ? 0.0 : inv;
    }

    const double rawY = static_cast<double>(hba::dsp::evaluate(timeCurve, evalPhase));
    const double effDepth = masterDepth * bandDepth * scaleMul;
    double delayNorm = 0.0;
    if (effDepth >= 0.0) {
        delayNorm = curveYToDelayNorm(rawY) * effDepth;
    } else {
        // Negative depth inverts the time trajectory around mid-travel while keeping causal bounds.
        delayNorm = (1.0 - curveYToDelayNorm(rawY)) * (-effDepth);
    }

    // Manual platter scrub adds a causal delay bias (0 at 0, up to 0.5 cycle deeper on negative pull or
    // pushing toward 0 delay on positive push).
    const double scrubNorm = -0.5 * std::clamp(scrubOffset, -1.0, 1.0);
    const double totalNorm = std::clamp(delayNorm + scrubNorm, 0.0, 1.0);
    return totalNorm * cycleQuarters;
}

// Instantaneous platter speed v = dr/dt = 1 - dD/dt estimated by finite difference along the causal time curve.
// Horizontal line => +1.0x, half-time => +0.5x, 45-deg freeze => 0.0x, steep drop => -1.0x reverse, rise => +2.0x.
inline double evalBandVelocity(const hba::dsp::Curve& timeCurve, double phase, double cycleQuarters, double masterDepth,
                               double bandDepth, BandScale scale, double scrubOffset) noexcept HBA_NONBLOCKING {
    constexpr double eps = 1.0e-3;
    const double p0 = phase - std::floor(phase);
    const double p1 = p0 + eps;
    if (p1 >= 1.0 || (scale == BandScale::doubleRate && p0 < 0.5 && p1 >= 0.5)) {
        const double dA =
            evalBandDelayBeats(timeCurve, p0 - eps, cycleQuarters, masterDepth, bandDepth, scale, scrubOffset);
        const double dB = evalBandDelayBeats(timeCurve, p0, cycleQuarters, masterDepth, bandDepth, scale, scrubOffset);
        const double dDdt = (dB - dA) / (eps * cycleQuarters);
        return std::clamp(1.0 - dDdt, -4.0, 4.0);
    }
    const double dA = evalBandDelayBeats(timeCurve, p0, cycleQuarters, masterDepth, bandDepth, scale, scrubOffset);
    const double dB = evalBandDelayBeats(timeCurve, p1, cycleQuarters, masterDepth, bandDepth, scale, scrubOffset);
    const double dDdt = (dB - dA) / (eps * cycleQuarters);
    return std::clamp(1.0 - dDdt, -4.0, 4.0);
}

// Linear amplitude gain in [0, 1] from a Gate curve y in [-1, 1] (+1 open, -1 muted) scaled by gateDepth.
inline double evalGateGain(const hba::dsp::Curve& gateCurve, double phase, double gateDepth) noexcept HBA_NONBLOCKING {
    const double depth = std::clamp(gateDepth, 0.0, 1.0);
    if (depth <= 1.0e-6)
        return 1.0;
    const double y = std::clamp(static_cast<double>(hba::dsp::evaluate(gateCurve, phase)), -1.0, 1.0);
    const double g = 0.5 * (y + 1.0);
    return (1.0 - depth) + depth * g;
}

// Maps platter speed deviation (v - 1.0) into a [-1, +1] modulation source for the matrix and velocity-coupled filter.
inline double platterModValue(double velocity) noexcept HBA_NONBLOCKING {
    return std::clamp(velocity - 1.0, -1.0, 1.0);
}

// Velocity-coupled filter cutoff multiplier in octaves: positive velTrack darkens when slowing/braking and brightens on
// double-time; negative velTrack opens on brake/reverse.
inline double velocityFilterCutoff(double baseCutoffHz, double velocity, double velTrack,
                                   double sampleRate) noexcept HBA_NONBLOCKING {
    const double octaves = std::clamp(velTrack, -1.0, 1.0) * std::clamp(velocity - 1.0, -2.0, 2.0) * 2.5;
    const double hz = baseCutoffHz * std::exp2(octaves);
    return std::clamp(hz, 20.0, 0.45 * sampleRate);
}

// Next quantized beat boundary >= currentPpq (or currentPpq when quantQuarters <= 0).
inline double nextQuantBoundary(double currentPpq, double quantQuarters) noexcept HBA_NONBLOCKING {
    if (!(quantQuarters > 1.0e-6) || !std::isfinite(currentPpq))
        return currentPpq;
    const double eps = 1.0e-5;
    const double step = std::ceil(currentPpq / quantQuarters - eps);
    return step * quantQuarters;
}

} // namespace tl
