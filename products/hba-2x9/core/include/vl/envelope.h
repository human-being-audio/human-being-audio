// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The envelopes' and the glide's curves, as the engine plays them: one formula, two readers. The engine's
// envelopes and glide follow these sample by sample (tests/engine holds them to it), so a time a control
// shows is the time the sound takes. The editor's glide graph draws glideProgressAt; its envelope graphs are
// the kit's schematic ADSR (node positions, not a time axis).
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vl {

// Each envelope stage is a one-pole curve (the analog RC shape), scaled so its time control is true:
//  - Attack rises from silence toward kEnvAttackAim (past full) and stops at full: it peaks at the attack
//    time exactly.
//  - Decay falls from full toward the sustain level and has closed 60 dB of the gap at the decay time.
//  - Release falls from wherever the note was toward silence and is 60 dB below where it started at the
//    release time (a voice frees itself at -100 dB).
// A stage that starts somewhere else (a retrigger in a release) follows the same curve from where it is, so
// it gets there sooner, as an analog envelope does.
enum class EnvStage : std::uint8_t { attack, decay, release };

inline constexpr double kEnvAttackAim = 1.2;
inline constexpr double kEnvStageDb = 60.0;
// The shortest times the engine runs (a matrix route can push a time below its control's range).
inline constexpr double kEnvMinAttack = 0.0005;
inline constexpr double kEnvMinDecay = 0.002;
inline constexpr double kEnvMinRelease = 0.003;

// The stage's time in seconds as the engine runs it: the control's time, held above the stage's floor.
inline double envStageSeconds(EnvStage stage, double seconds) noexcept HBA_NONBLOCKING {
    const double floor =
        stage == EnvStage::attack ? kEnvMinAttack : (stage == EnvStage::decay ? kEnvMinDecay : kEnvMinRelease);
    return std::max(std::isfinite(seconds) ? seconds : floor, floor);
}

// How many time constants each stage's time spans. Attack: from 0 to 1 on a curve aimed at 1.2 takes
// ln(1.2 / 0.2) = ln 6. Decay and release: 60 dB takes ln(1000). (Written out so the audio path takes no
// logarithm; the core tests check them.)
inline constexpr double kEnvAttackTimeConstants = 1.791759469228055;
inline constexpr double kEnvStageTimeConstants = 6.907755278982137;

// The stage's one-pole time constant in seconds for a time control of `seconds`.
inline double envTimeConstant(EnvStage stage, double seconds) noexcept HBA_NONBLOCKING {
    return envStageSeconds(stage, seconds) /
           (stage == EnvStage::attack ? kEnvAttackTimeConstants : kEnvStageTimeConstants);
}

// The level `t` seconds into a stage that started at `from`, with a time control of `seconds`. `sustain` is
// where a decay heads (attack and release ignore it). Attack stops at full and decay never passes the
// sustain level.
inline double envelopeLevelAt(EnvStage stage, double t, double seconds, double from,
                              double sustain = 0.0) noexcept HBA_NONBLOCKING {
    const double fall = std::exp(-std::max(t, 0.0) / envTimeConstant(stage, seconds));
    switch (stage) {
    case EnvStage::attack:
        return std::min(1.0, kEnvAttackAim - (kEnvAttackAim - from) * fall);
    case EnvStage::decay: {
        const double s = std::clamp(sustain, 0.0, 1.0);
        return s + (from - s) * fall;
    }
    case EnvStage::release:
        return from * fall;
    }
    return 0.0;
}

// How long an attack takes from `from` to full (the attack time from silence; sooner from higher up).
inline double envAttackSecondsFrom(double from, double attackSeconds) noexcept HBA_NONBLOCKING {
    if (from >= 1.0)
        return 0.0;
    return envTimeConstant(EnvStage::attack, attackSeconds) *
           std::log((kEnvAttackAim - std::max(from, 0.0)) / (kEnvAttackAim - 1.0));
}

// A whole note as an editor draws it: the key goes down at 0 and comes up at `gate` seconds. Level at `t`.
inline double adsrLevelAt(double t, double attack, double decay, double sustain, double release,
                          double gate) noexcept HBA_NONBLOCKING {
    const auto held = [&](double at) {
        const double peakAt = envAttackSecondsFrom(0.0, attack);
        if (at < peakAt)
            return envelopeLevelAt(EnvStage::attack, at, attack, 0.0);
        return envelopeLevelAt(EnvStage::decay, at - peakAt, decay, 1.0, sustain);
    };
    if (t < 0.0)
        return 0.0;
    if (t < gate)
        return held(t);
    return envelopeLevelAt(EnvStage::release, t - gate, release, held(std::max(gate, 0.0)));
}

// Glide: the pitch slides on the same exponential shape as an RC portamento (kGlideCurve time constants
// across the slide), scaled so it arrives at the glide time exactly. 0 at the start, 1 on arrival.
inline constexpr double kGlideCurve = 4.0;
inline constexpr double kGlideSpan = 0.9816843611112658; // 1 - e^-4: how far the unscaled curve gets
inline constexpr double kGlideMinSeconds = 0.0005;       // shorter is no glide

inline double glideProgressAt(double t, double seconds) noexcept HBA_NONBLOCKING {
    if (!(seconds > kGlideMinSeconds) || t >= seconds)
        return 1.0;
    if (t <= 0.0)
        return 0.0;
    return (1.0 - std::exp(-kGlideCurve * t / seconds)) / kGlideSpan;
}

} // namespace vl
