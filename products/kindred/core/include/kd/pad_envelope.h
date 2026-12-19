// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include <hba/dsp/nonblocking.h>

#include <algorithm>

// A pad's amplitude envelope: one law, which the engine plays (kd/envelope.h) and the Envelope page draws. Attack
// rises in a straight line to full, Hold stays there, Decay falls to Sustain and Release from where it starts to
// silence, both along (1 - x)^2 of the stage's progress x, and every stage ends on its time.
namespace kd::envelope {

inline double fall(double x) noexcept HBA_NONBLOCKING {
    const double u = 1 - std::clamp(x, 0.0, 1.0);
    return u * u;
}

// Stage times in one unit (seconds, or frames); Sustain a level 0..1.
struct Shape {
    double attack = 0, hold = 0, decay = 0, sustain = 1, release = 0;
};

// The level `t` into a hit that has not been let go.
inline double unreleased(const Shape& s, double t) noexcept HBA_NONBLOCKING {
    if (t < s.attack)
        return t / s.attack;
    t -= s.attack;
    if (t < s.hold)
        return 1;
    t -= s.hold;
    if (t < s.decay)
        return s.sustain + (1 - s.sustain) * fall(t / s.decay);
    return s.sustain;
}

// When a hit is let go and how long its release takes.
struct LetGo {
    double at = 0, over = 0;
};
// A Gate or Loop pad, and a one shot whose head does not move, is let go by its key, over Release.
inline LetGo byKey(const Shape& s, double at) noexcept HBA_NONBLOCKING { return {at, s.release}; }
// A one shot `played` long is let go so that its release ends at End, though never before its attack has risen: over
// Release, or what is left of a hit shorter than that, and cut at End if it ends while still rising.
inline LetGo oneShot(const Shape& s, double played) noexcept HBA_NONBLOCKING {
    const double at = std::max(played - s.release, std::min(s.attack, played));
    return {at, played - at};
}

// The level `t` into a hit let go as `go` says: silence once its release has ended.
inline double level(const Shape& s, LetGo go, double t) noexcept HBA_NONBLOCKING {
    if (t < go.at)
        return unreleased(s, t);
    if (!(go.over > 0))
        return 0;
    return unreleased(s, go.at) * fall((t - go.at) / go.over);
}

} // namespace kd::envelope
