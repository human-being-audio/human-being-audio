#!/usr/bin/env python3
"""Canonical macro & route author for Continuum's factory presets.

Each preset's eight macros are chosen by key in DESIGN from the moves below, written for that sound: how far the
partials move first, width or space last, and between them what is most characterful about it (its glide, spread,
echo, climb, overtones, stretch or blend). A move reads the preset's resting value and goes the way it has room to,
so no macro spends half its travel pinned. The preset's own routes (Motion and MIDI) are kept, and at least 4 of the
32 matrix slots stay free.

Usage:
  python3 products/continuum/tools/assign_macros.py --rewrite
  python3 products/continuum/tools/assign_macros.py --check
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import Route, main, own_routes, set_macros
from macros_lib import rounded_route as route

PRESETS = Path(__file__).resolve().parent.parent / "presets"
SLOTS = 32
FREE = 4

# What a route at amount 1 moves each destination by (the matrix's reach), and its range.
REACH = {
    "morph": (0.5, 0.0, 1.0),
    "glide": (1000.0, 0.0, 2000.0),
    "focus": (0.5, 0.0, 1.0),
    "shift": (24.0, -24.0, 24.0),
    "stretch": (1.0, -1.0, 1.0),
    "formant": (0.5, 0.0, 1.0),
    "detune": (25.0, 0.0, 50.0),
    "odd": (0.5, 0.0, 1.0),
    "texture": (0.5, 0.0, 1.0),
    "echo": (0.5, 0.0, 1.0),
    "echoFeedback": (0.45, 0.0, 0.9),
    "resolve": (0.5, 0.0, 1.0),
    "climb": (12.0, -12.0, 12.0),
    "echoTilt": (12.0, -12.0, 12.0),
    "pingPong": (0.5, 0.0, 1.0),
    "duck": (0.5, 0.0, 1.0),
    "tilt": (12.0, -12.0, 12.0),
    "width": (1.0, 0.0, 2.0),
    "mix": (0.5, 0.0, 1.0),
    "outputGain": (18.0, -24.0, 12.0),
    "stack": (0.5, 0.0, 1.0),
    "spread": (0.5, 0.0, 1.0),
    "bloom": (2000.0, 0.0, 4000.0),
    "strum": (250.0, 0.0, 500.0),
    "drift": (25.0, 0.0, 50.0),
    "shade": (9.0, -12.0, 6.0),
}
DESTS = set(REACH) | {"reach", "guardHz"}

# A response that does most of its work in the first half of the macro's travel: a send, a texture or a duck is
# heard in proportion to its level in dB, so a straight line would leave the first half nearly silent.
EARLY = [[0.0, 0.0, 0.0, "smooth"], [0.5, 0.75, 0.0, "smooth"], [1.0, 1.0, 0.0, "smooth"]]
# Between a straight line and EARLY: for a move heard about evenly across its travel once it starts.
EVEN = [[0.0, 0.0, 0.0, "smooth"], [0.5, 0.62, 0.0, "smooth"], [1.0, 1.0, 0.0, "smooth"]]
# A move whose first half already changes the most (a glide's time): it saves its larger steps for the second half.
LATE = [[0.0, 0.0, 0.0, "smooth"], [0.5, 0.2, 0.0, "smooth"], [1.0, 1.0, 0.0, "smooth"]]

DESIGN: dict[str, list[str]] = {
    "mpe-glass-keys": ["morph", "slide", "spread", "detune", "blend", "bells", "rise", "wide"],
    "mpe-string-pull": ["stack", "morph", "bloom", "spread", "detune", "slide", "echo", "pan"],
    "mpe-reese-choir": ["morph", "stack", "slide", "spread", "detune", "guard", "bells", "pan"],
    "init": ["morph", "slide", "spread", "detune", "echo", "climb", "rise", "wide"],
    "tune-key-lock": ["morph", "slide", "spread", "squeeze", "detune", "rise", "echo", "wide"],
    "tune-tuned-break": ["morph", "slide", "spread", "bells", "echo", "rise", "pure", "wide"],
    "tune-chord-snap": ["morph", "slide", "spread", "bells", "detune", "echo", "pure", "wide"],
    "tune-soft-correct": ["firm", "snap", "rise", "bells", "detune", "echo", "climb", "wide"],
    "tune-dorian-low-end": ["morph", "slide", "spread", "squeeze", "detune", "echo", "rise", "wide"],
    "tune-phrygian-edge": ["morph", "slide", "spread", "squeeze", "detune", "echo", "tone", "wide"],
    "tune-whole-tone-tilt": ["morph", "slide", "spread", "bells", "detune", "echo", "pure", "wide"],
    "glide-slow-gravity": ["morph", "slide", "spread", "detune", "echo", "climb", "bells", "wide"],
    "glide-liquid-fifths": ["morph", "slide", "spread", "detune", "echo", "climb", "bells", "wide"],
    "glide-sus-drift": ["morph", "slide", "spread", "detune", "bells", "climb", "focus", "space"],
    "glide-bend-into-key": ["morph", "slide", "spread", "detune", "echo", "climb", "bells", "wide"],
    "glide-octave-fold": ["morph", "slide", "spread", "detune", "echo", "climb", "bells", "wide"],
    "glide-lydian-float": ["morph", "slide", "spread", "detune", "echo", "rise", "blend", "wide"],
    "glide-mixolydian-sway": ["morph", "slide", "spread", "bells", "detune", "echo", "climb", "wide"],
    "echo-chord-echo": ["morph", "repeats", "spread", "climb", "dub", "bounce", "duck", "wide"],
    "echo-resolving-dub": ["morph", "repeats", "resolve", "climb", "rise", "bounce", "duck", "wide"],
    "echo-fourth-stairs": ["morph", "repeats", "resolve", "climb", "dub", "bounce", "duck", "wide"],
    "echo-falling-fifths": ["morph", "repeats", "resolve", "climb", "dub", "bounce", "duck", "wide"],
    "echo-octave-ladder": ["morph", "repeats", "resolve", "climb", "dub", "bounce", "duck", "wide"],
    "echo-ping-resolve": ["morph", "repeats", "resolve", "climb", "dub", "bounce", "duck", "wide"],
    "echo-dark-steps": ["morph", "repeats", "resolve", "climb", "dub", "bounce", "duck", "wide"],
    "echo-triplet-bloom": ["morph", "repeats", "resolve", "climb", "dub", "bounce", "duck", "wide"],
    "harmonics-harmonic-lens": ["morph", "slide", "spread", "hollow", "bells", "detune", "echo", "wide"],
    "harmonics-hollow-reed": ["morph", "slide", "spread", "hollow", "bells", "detune", "climb", "wide"],
    "harmonics-overtone-drone": ["morph", "slide", "spread", "hollow", "bells", "detune", "rise", "space"],
    "harmonics-bright-series": ["morph", "slide", "spread", "hollow", "bells", "echo", "climb", "wide"],
    "sidechain-borrowed-chord": ["morph", "slide", "spread", "focus", "detune", "echo", "rise", "wide"],
    "sidechain-cross-glide": ["spread", "space", "bells", "squeeze", "detune", "echo", "rise", "wide"],
    "colour-upper-partials": ["rise", "blend", "vowel", "bells", "detune", "squeeze", "guard", "wide"],
    "colour-stretched-bell": ["bells", "spread", "blend", "detune", "echo", "focus", "rise", "wide"],
    "colour-spectral-squeeze": ["squeeze", "blend", "rise", "detune", "echo", "climb", "pure", "wide"],
    "colour-vowel-keeper": ["morph", "slide", "spread", "rise", "detune", "echo", "pure", "wide"],
    "colour-partial-chorus": ["morph", "detune", "bells", "rise", "blend", "echo", "wide", "space"],
    "colour-tonal-skeleton": ["morph", "slide", "spread", "wide", "detune", "echo", "bells", "rise"],
    "harmonics-odd-pulse": ["morph", "slide", "spread", "bells", "detune", "echo", "rise", "wide"],
    "colour-tidal-rise": ["vowel", "blend", "bells", "squeeze", "detune", "echo", "guard", "wide"],
    "stack-choir-of-one": ["stack", "morph", "bloom", "drift", "shade", "strum", "echo", "pan"],
    "stack-strummed-glass": ["stack", "strum", "bloom", "shade", "morph", "echo", "climb", "pan"],
    "stack-slow-bloom": ["stack", "bloom", "morph", "drift", "shade", "echo", "climb", "pan"],
    "stack-power-stack": ["stack", "morph", "shade", "bloom", "strum", "detune", "echo", "pan"],
    "stack-sus-halo": ["stack", "bloom", "morph", "shade", "repeats", "climb", "duck", "pan"],
    "stack-tuned-drum-chord": ["stack", "morph", "strum", "tone", "bloom", "detune", "echo", "pan"],
    "stack-ensemble-drift": ["stack", "drift", "bloom", "detune", "strum", "morph", "echo", "pan"],
    "stack-overtone-choir": ["stack", "morph", "hollow", "bloom", "drift", "shade", "echo", "pan"],
}


def room(p: dict, key: str, want: float, cap: float = 1.0) -> float:
    """The amount that moves `key` by `want` (in its own units), shortened to what its range leaves room for."""
    reach, lo, hi = REACH[key]
    value = float(p[key])
    limit = (hi - value) if want > 0 else (value - lo)
    moved = min(abs(want), max(limit, 0.0))
    return round(min(cap, moved / reach) * (1 if want > 0 else -1), 3)


def toward(p: dict, key: str, size: float, cap: float = 1.0) -> float:
    """Moves `key` by `size` the way its range has more room."""
    _, lo, hi = REACH[key]
    value = float(p[key])
    return room(p, key, size if hi - value >= value - lo else -size, cap)


def move(key: str, p: dict) -> tuple[str, list[tuple]]:
    echoing = float(p["echo"]) > 0.0
    if key == "morph":
        if float(p["morph"]) >= 0.5:
            return "Loosen", [("morph", room(p, "morph", -0.8)), ("reach", -0.8)]
        return "Gravity", [("morph", room(p, "morph", 0.9)), ("reach", 0.3)]
    if key == "firm":
        return "Firm", [("morph", room(p, "morph", 1.0 - float(p["morph"]))), ("reach", 1.0)]
    if key == "snap":
        # Correction with no glide: each note lands on its tone at once.
        return "Snap", [("glide", room(p, "glide", -float(p["glide"])), EARLY), ("morph", room(p, "morph", 0.3), EARLY)]
    if key == "slide":
        if float(p["glide"]) >= 500.0:
            return "Quick", [("glide", room(p, "glide", -float(p["glide"]) * 0.9))]
        return "Slide", [("glide", room(p, "glide", 900.0), LATE)]
    if key == "spread":
        if float(p["reach"]) >= 2.5:
            return "Narrow", [("reach", -0.6)]
        return "Spread", [("reach", 1.0, EVEN)]
    if key == "focus":
        if float(p["focus"]) >= 0.5:
            return "Many", [("focus", room(p, "focus", -0.45))]
        return "Strongest", [("focus", room(p, "focus", 0.5))]
    if key == "detune":
        if float(p["detune"]) >= 14.0:
            return "Tighten", [("detune", room(p, "detune", -float(p["detune"]))), ("width", -0.15)]
        return "Detune", [("detune", room(p, "detune", 20.0)), ("width", 0.2)]
    if key == "echo":
        return "Echo", [
            ("echo", room(p, "echo", 0.6), EARLY),
            ("echoFeedback", room(p, "echoFeedback", 0.2)),
            ("resolve", room(p, "resolve", 0.3)),
        ]
    if key == "climb":
        sends = (
            [] if echoing else [("echo", room(p, "echo", 0.55), EARLY), ("echoFeedback", room(p, "echoFeedback", 0.15))]
        )
        if float(p["climb"]) == 0.0:
            return "Climb", [("climb", room(p, "climb", 7.0)), *sends]
        step = abs(float(p["climb"]))
        sign = 1.0 if float(p["climb"]) > 0.0 else -1.0
        if step <= 8.0:
            return ("Steeper" if sign > 0 else "Deeper"), [("climb", room(p, "climb", sign * (12.0 - step))), *sends]
        return "Gentler", [("climb", room(p, "climb", -sign * (step - 5.0))), *sends]
    if key == "rise":
        size = 12.0 if float(p["shift"]) <= 12.0 else -12.0
        return ("Rise" if size > 0 else "Fall"), [("shift", room(p, "shift", size))]
    if key == "pure":
        if float(p["texture"]) >= 0.5:
            return "Pure", [
                ("texture", room(p, "texture", -float(p["texture"])), EVEN),
                ("focus", room(p, "focus", -float(p["focus"]))),
            ]
        return "Breath", [("texture", room(p, "texture", 1.0 - float(p["texture"])))]
    if key == "wide":
        if float(p["width"]) >= 1.3:
            return "Narrow", [("width", room(p, "width", -0.8 * float(p["width"])))]
        return "Wide", [("width", room(p, "width", 0.6)), ("detune", room(p, "detune", 10.0)), ("outputGain", -0.08)]
    if key == "space":
        return "Space", [
            ("echo", room(p, "echo", 0.5), EARLY),
            ("pingPong", toward(p, "pingPong", 0.5)),
            ("echoFeedback", room(p, "echoFeedback", 0.25)),
        ]
    if key == "bells":
        size = 0.4 if float(p["stretch"]) >= 0.0 else -0.4
        return "Bells", [("stretch", room(p, "stretch", size))]
    if key == "squeeze":
        return "Squeeze", [("stretch", room(p, "stretch", -0.45))]
    if key == "hollow":
        if float(p["odd"]) >= 0.5:
            return "Full", [("odd", room(p, "odd", -float(p["odd"]))), ("reach", 0.5)]
        return "Hollow", [("odd", room(p, "odd", 1.0)), ("reach", 0.5)]
    if key == "vowel":
        return "Vowel", [("formant", toward(p, "formant", 0.6))]
    if key == "guard":
        if float(p["guardHz"]) >= 150.0:
            return "Lower", [("guardHz", -0.7)]
        return "Guard", [("guardHz", 0.7)]
    if key == "tone":
        if float(p["tilt"]) > 0.0:
            return "Warm", [("tilt", room(p, "tilt", -6.0))]
        return "Air", [("tilt", room(p, "tilt", 5.0)), ("outputGain", -0.04)]
    if key == "blend":
        if float(p["mix"]) < 0.6:
            return "Amount", [("mix", room(p, "mix", 1.0 - float(p["mix"]))), ("outputGain", -0.1)]
        return "Blend", [("mix", room(p, "mix", -0.6))]
    if key == "repeats":
        return "Repeats", [("echoFeedback", room(p, "echoFeedback", 0.3)), ("echo", room(p, "echo", 0.3))]
    if key == "resolve":
        if float(p["resolve"]) <= 0.5:
            return "Resolve", [
                ("resolve", room(p, "resolve", 1.0 - float(p["resolve"]))),
                ("morph", room(p, "morph", 0.3)),
            ]
        return "Wander", [("resolve", room(p, "resolve", -float(p["resolve"]))), ("morph", room(p, "morph", -0.3))]
    if key == "dub":
        if float(p["echoTilt"]) <= -6.0:
            return "Bright", [("echoTilt", room(p, "echoTilt", -float(p["echoTilt"])))]
        return "Dub", [("echoTilt", room(p, "echoTilt", -9.0), EVEN), ("echoFeedback", room(p, "echoFeedback", 0.25))]
    if key == "bounce":
        return ("Bounce" if float(p["pingPong"]) < 0.5 else "Centre"), [("pingPong", toward(p, "pingPong", 0.9))]
    if key == "stack":
        # The voices against the partial: how much of the sound is the chord.
        if float(p["stack"]) >= 0.65:
            return "Thin", [("stack", room(p, "stack", -0.6), EVEN)]
        return "Chord", [("stack", room(p, "stack", 1.0 - float(p["stack"])), EVEN)]
    if key == "bloom":
        if float(p["bloom"]) >= 800.0:
            return "Sudden", [("bloom", room(p, "bloom", -float(p["bloom"])), EARLY)]
        return "Bloom", [("bloom", room(p, "bloom", 1500.0), LATE)]
    if key == "strum":
        if float(p["strum"]) >= 100.0:
            return "Together", [("strum", room(p, "strum", -float(p["strum"])))]
        return "Strum", [("strum", room(p, "strum", 400.0), EVEN)]
    if key == "drift":
        if float(p["drift"]) >= 25.0:
            return "Steady", [("drift", room(p, "drift", -float(p["drift"])))]
        return "Drift", [("drift", room(p, "drift", 25.0), EVEN)]
    if key == "shade":
        # Darker upper voices: raising them instead would raise the level with them.
        if float(p["shade"]) > -6.0:
            return "Shade", [("shade", room(p, "shade", -8.0))]
        return "Lift", [("shade", room(p, "shade", 4.0)), ("outputGain", -0.06)]
    if key == "pan":
        if float(p["spread"]) >= 0.7:
            return "Close", [
                ("spread", room(p, "spread", -float(p["spread"]))),
                ("width", room(p, "width", -0.7 * float(p["width"]))),
            ]
        return "Stereo", [
            ("spread", room(p, "spread", 1.0 - float(p["spread"]))),
            ("width", room(p, "width", 0.6)),
            ("detune", room(p, "detune", 8.0)),
            ("outputGain", -0.06),
        ]
    if key == "duck":
        return "Duck", [
            ("duck", toward(p, "duck", 0.9), EARLY),
            ("echo", room(p, "echo", 0.5)),
            ("echoFeedback", room(p, "echoFeedback", 0.25)),
        ]
    raise KeyError(key)


def build_macros(stem: str, preset: dict) -> tuple[list[str], list[Route]]:
    p = preset["params"]
    names: list[str] = []
    routes: list[Route] = []
    for slot, key in enumerate(DESIGN[stem], start=1):
        name, sends = move(key, p)
        names.append(name)
        routes += [route(f"Macro {slot}", send[0], send[1], *send[2:]) for send in sends if send[1] != 0.0]
    return names, routes


def rewritten(stem: str, preset: dict) -> dict:
    kept = own_routes(preset)
    names, macro_routes = build_macros(stem, preset)
    return set_macros(preset, names, kept + macro_routes[: max(0, SLOTS - FREE - len(kept))])


if __name__ == "__main__":
    sys.exit(main(PRESETS, rewritten, slots=SLOTS, free=FREE, table=DESIGN, dests=DESTS))
