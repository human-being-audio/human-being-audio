#!/usr/bin/env python3
"""Writes Continuum's factory presets: each one the Init preset (presets/init.json, as the plug-in saves it) with its
own settings, Motion and expressive routes. The eight macros of each are written afterwards by assign_macros.py.

Usage:
  python3 products/continuum/tools/generate_presets.py
"""

from __future__ import annotations

import copy
import json
import subprocess
import sys
from pathlib import Path

PRESETS = Path(__file__).resolve().parent.parent / "presets"
INIT = PRESETS / "init.json"

# Every preset keeps the wheel and pressure moves the Init preset plays.
EXPRESSIVE = [
    {"source": "Wheel", "dest": "morph", "amount": -0.6},
    {"source": "Pressure", "dest": "reach", "amount": 0.5},
]


def route(source: str, dest: str, amount: float) -> dict:
    return {"source": source, "dest": dest, "amount": amount}


def lane(mod: int, **fields) -> dict:
    return {f"mod{mod}{key[0].upper()}{key[1:]}": value for key, value in fields.items()}


# (file stem, name, category, settings, own routes). Categories: Tune puts a track in key and keeps its hits; Glide
# slides it between chords; Echo repeats it into the harmony; Harmonics gathers it on one note's overtones; Sidechain
# moves it toward another track; Colour reshapes its partials alone; Stack sings every partial as a chord; Bus works
# under a whole mix.
BANK: list[tuple[str, str, str, dict, list[dict]]] = [
    # Tune: everything tonal lands in key, while the noise and the hits of drums play on untouched.
    (
        "tune-key-lock",
        "Key Lock",
        "Tune",
        {"root": "A", "notes": "Minor Scale", "reach": 0.6, "glide": 25.0, "focus": 0.45},
        [],
    ),
    (
        "tune-tuned-break",
        "Tuned Break",
        "Tune",
        {"root": "D", "notes": "Pent Minor", "morph": 0.9, "reach": 1.0, "glide": 0.0, "focus": 0.55, "guardHz": 90.0},
        [],
    ),
    (
        "tune-chord-snap",
        "Chord Snap",
        "Tune",
        {"root": "F", "notes": "Maj7", "reach": 1.4, "glide": 40.0, "focus": 0.4},
        [],
    ),
    (
        "tune-soft-correct",
        "Soft Correct",
        "Tune",
        {
            "root": "G",
            "notes": "Major Scale",
            "morph": 0.5,
            "reach": 0.6,
            "glide": 320.0,
            "focus": 0.45,
            "guardHz": 60.0,
        },
        [],
    ),
    (
        "tune-dorian-low-end",
        "Dorian Low End",
        "Tune",
        {"root": "D", "notes": "Dorian", "reach": 0.8, "glide": 30.0, "focus": 0.35, "guardHz": 55.0},
        [],
    ),
    (
        "tune-phrygian-edge",
        "Phrygian Edge",
        "Tune",
        {"root": "E", "notes": "Phrygian", "reach": 0.9, "glide": 15.0, "focus": 0.5, "tilt": 1.5},
        [],
    ),
    (
        "tune-whole-tone-tilt",
        "Whole Tone Tilt",
        "Tune",
        {"root": "C", "notes": "Whole Tone", "reach": 1.0, "glide": 60.0, "focus": 0.45, "detune": 6.0, "width": 1.15},
        [],
    ),
    # Glide: the partials slide into each chord (play one, or let Motion move them).
    (
        "glide-slow-gravity",
        "Slow Gravity",
        "Glide",
        {
            "root": "C",
            "notes": "Min9",
            "morph": 0.75,
            "reach": 1.8,
            "glide": 900.0,
            "focus": 0.35,
            **lane(2, rate="2 bars", shape="Triangle", depth=0.6),
        },
        [route("Mod 2", "morph", 0.45)],
    ),
    (
        "glide-liquid-fifths",
        "Liquid Fifths",
        "Glide",
        {"root": "G", "notes": "Fifths", "reach": 2.5, "glide": 600.0, "focus": 0.3, "width": 1.2},
        [],
    ),
    (
        "glide-sus-drift",
        "Sus Drift",
        "Glide",
        {
            "root": "A",
            "notes": "Sus2",
            "reach": 1.6,
            "glide": 320.0,
            "detune": 14.0,
            "width": 1.35,
            **lane(3, on=True, rate="4 bars", shape="Drift", depth=0.5),
        },
        [route("Mod 3", "detune", 0.4)],
    ),
    (
        "glide-bend-into-key",
        "Bend Into Key",
        "Glide",
        {
            "root": "B",
            "notes": "Minor",
            "morph": 0.5,
            "reach": 1.5,
            "glide": 380.0,
            "focus": 0.4,
            **lane(1, rate="1 bar", shape="Ramp Up", depth=1.0),
        },
        [route("Mod 1", "morph", 1.0)],
    ),
    (
        "glide-octave-fold",
        "Octave Fold",
        "Glide",
        {"root": "E", "notes": "Octaves", "reach": 4.0, "glide": 250.0, "focus": 0.3, "texture": 0.7},
        [],
    ),
    (
        "glide-lydian-float",
        "Lydian Float",
        "Glide",
        {
            "root": "F",
            "notes": "Lydian",
            "reach": 1.2,
            "glide": 700.0,
            "shift": 12.0,
            "mix": 0.55,
            "tilt": -1.0,
            "width": 1.3,
        },
        [],
    ),
    (
        "glide-mixolydian-sway",
        "Mixolydian Sway",
        "Glide",
        {
            "root": "G",
            "notes": "Mixolydian",
            "reach": 1.0,
            "glide": 450.0,
            "focus": 0.4,
            **lane(1, rate="2 bars", shape="Sine", depth=0.5),
        },
        [route("Mod 1", "stretch", 0.12)],
    ),
    # Echo: the first sound plays as it is; each repeat moves further into the harmony, or climbs.
    (
        "echo-chord-echo",
        "Chord Echo",
        "Echo",
        {
            "root": "C",
            "notes": "Maj9",
            "morph": 0.0,
            "echo": 0.55,
            "echoTime": "1/4.",
            "echoFeedback": 0.55,
            "resolve": 1.0,
            "echoTilt": -3.0,
            "pingPong": 0.4,
            "duck": 0.1,
        },
        [],
    ),
    (
        "echo-resolving-dub",
        "Resolving Dub",
        "Echo",
        {
            "root": "G",
            "notes": "Min7",
            "morph": 0.3,
            "echo": 0.6,
            "echoTime": "1/4.",
            "echoFeedback": 0.62,
            "resolve": 0.8,
            "echoTilt": -5.0,
            "pingPong": 0.3,
            "duck": 0.55,
            "guardHz": 140.0,
        },
        [],
    ),
    (
        "echo-fourth-stairs",
        "Fourth Stairs",
        "Echo",
        {
            "root": "D",
            "notes": "Pent Minor",
            "morph": 0.5,
            "echo": 0.5,
            "echoTime": "1/8.",
            "echoFeedback": 0.55,
            "resolve": 0.6,
            "climb": 5.0,
            "echoTilt": -2.0,
            "pingPong": 0.7,
            "duck": 0.3,
        },
        [],
    ),
    (
        "echo-falling-fifths",
        "Falling Fifths",
        "Echo",
        {
            "root": "A",
            "notes": "Minor",
            "morph": 0.4,
            "echo": 0.5,
            "echoTime": "1/4",
            "echoFeedback": 0.5,
            "resolve": 0.7,
            "climb": -7.0,
            "echoTilt": -3.0,
            "pingPong": 0.5,
            "duck": 0.2,
            "guardHz": 80.0,
        },
        [],
    ),
    (
        "echo-octave-ladder",
        "Octave Ladder",
        "Echo",
        {
            "root": "E",
            "notes": "Sus4",
            "morph": 0.5,
            "echo": 0.45,
            "echoTime": "1/8T",
            "echoFeedback": 0.45,
            "resolve": 0.6,
            "climb": 12.0,
            "echoTilt": 2.0,
            "pingPong": 0.8,
            "duck": 0.25,
            "guardHz": 180.0,
        },
        [],
    ),
    (
        "echo-ping-resolve",
        "Ping Resolve",
        "Echo",
        {
            "root": "F",
            "notes": "Pent Major",
            "morph": 0.6,
            "echo": 0.5,
            "echoTime": "1/8",
            "echoFeedback": 0.5,
            "resolve": 0.7,
            "echoTilt": -2.5,
            "pingPong": 1.0,
            "duck": 0.3,
        },
        [],
    ),
    (
        "echo-dark-steps",
        "Dark Steps",
        "Echo",
        {
            "root": "C",
            "notes": "Harm Minor",
            "morph": 0.45,
            "echo": 0.55,
            "echoTime": "1/4",
            "echoFeedback": 0.7,
            "resolve": 0.5,
            "echoTilt": -8.0,
            "pingPong": 0.2,
            "duck": 0.7,
            "guardHz": 160.0,
        },
        [],
    ),
    (
        "echo-triplet-bloom",
        "Triplet Bloom",
        "Echo",
        {
            "root": "E",
            "notes": "Min9",
            "morph": 0.0,
            "echo": 0.5,
            "echoTime": "1/4T",
            "echoFeedback": 0.5,
            "resolve": 0.9,
            "climb": 7.0,
            "echoTilt": -3.0,
            "pingPong": 0.6,
            "duck": 0.3,
        },
        [],
    ),
    # Harmonics: every partial gathers on the overtones of one note.
    (
        "harmonics-harmonic-lens",
        "Harmonic Lens",
        "Harmonics",
        {"target": "Harmonics", "root": "A", "octave": "2", "reach": 1.0, "glide": 30.0, "focus": 0.4},
        [],
    ),
    (
        "harmonics-hollow-reed",
        "Hollow Reed",
        "Harmonics",
        {
            "target": "Harmonics",
            "root": "D",
            "octave": "2",
            "odd": 1.0,
            "reach": 1.2,
            "glide": 60.0,
            "texture": 0.55,
            "tilt": -1.0,
        },
        [],
    ),
    (
        "harmonics-overtone-drone",
        "Overtone Drone",
        "Harmonics",
        {
            "target": "Harmonics",
            "root": "C",
            "octave": "1",
            "reach": 3.0,
            "glide": 400.0,
            "focus": 0.3,
            "texture": 0.25,
            "width": 1.3,
            **lane(2, rate="4 bars", shape="Sine", depth=0.5),
        },
        [route("Mod 2", "odd", 0.5)],
    ),
    (
        "harmonics-bright-series",
        "Bright Series",
        "Harmonics",
        {"target": "Harmonics", "root": "E", "octave": "3", "reach": 1.5, "glide": 20.0, "tilt": 1.5, "mix": 0.7},
        [],
    ),
    # Sidechain: the input's partials move toward the partials of the track on the sidechain.
    (
        "sidechain-borrowed-chord",
        "Borrowed Chord",
        "Sidechain",
        {"target": "Sidechain", "reach": 2.0, "glide": 60.0, "focus": 0.4},
        [],
    ),
    (
        "sidechain-cross-glide",
        "Cross Glide",
        "Sidechain",
        {"target": "Sidechain", "reach": 1.5, "glide": 300.0, "focus": 0.35, "width": 1.2},
        [],
    ),
    # Colour: the partials alone move; what is not a partial stays where it was.
    (
        "colour-upper-partials",
        "Upper Partials",
        "Colour",
        {"morph": 0.0, "shift": 12.0, "mix": 0.5, "width": 1.2, "tilt": -0.5},
        [],
    ),
    (
        "colour-stretched-bell",
        "Stretched Bell",
        "Colour",
        {
            "target": "Harmonics",
            "root": "G",
            "octave": "2",
            "morph": 0.7,
            "reach": 1.0,
            "stretch": 0.35,
            "glide": 40.0,
            "mix": 0.8,
        },
        [],
    ),
    (
        "colour-spectral-squeeze",
        "Spectral Squeeze",
        "Colour",
        {"root": "D", "notes": "Minor", "morph": 0.5, "stretch": -0.4, "glide": 60.0},
        [],
    ),
    (
        "colour-vowel-keeper",
        "Vowel Keeper",
        "Colour",
        {"root": "A", "notes": "Minor", "shift": -5.0, "formant": 1.0, "reach": 1.0, "glide": 40.0},
        [],
    ),
    (
        "colour-partial-chorus",
        "Partial Chorus",
        "Colour",
        {"morph": 0.0, "detune": 22.0, "width": 1.5, **lane(1, rate="2 bars", shape="Sine", depth=0.5)},
        [route("Mod 1", "detune", 0.3)],
    ),
    (
        "colour-tonal-skeleton",
        "Tonal Skeleton",
        "Colour",
        {"root": "C", "notes": "Min7", "morph": 0.9, "reach": 1.5, "glide": 80.0, "texture": 0.0, "mix": 0.85},
        [],
    ),
    # Last in the host's list, as they came after the first release's bank.
    (
        "harmonics-odd-pulse",
        "Odd Pulse",
        "Harmonics",
        {
            "target": "Harmonics",
            "root": "F",
            "octave": "2",
            "reach": 1.4,
            "glide": 15.0,
            "odd": 0.5,
            **lane(1, rate="1/8", shape="Square", depth=1.0),
        },
        [route("Mod 1", "odd", 1.0)],
    ),
    (
        "colour-tidal-rise",
        "Tidal Rise",
        "Colour",
        {"morph": 0.0, "glide": 250.0, "shift": 12.0, "mix": 0.8, **lane(1, rate="4 bars", shape="Ramp Up", depth=1.0)},
        [route("Mod 1", "shift", 0.5)],
    ),
    # Stack: each partial is sung again at the chord's other tones, so one line becomes a voiced chord.
    (
        "stack-choir-of-one",
        "Choir of One",
        "Stack",
        {
            "root": "A",
            "notes": "Minor",
            "morph": 0.85,
            "reach": 1.2,
            "glide": 60.0,
            "focus": 0.4,
            "stack": 0.7,
            "voicing": "Triad",
            "spread": 0.7,
            "bloom": 250.0,
            "drift": 8.0,
            "shade": -2.0,
        },
        [],
    ),
    (
        "stack-strummed-glass",
        "Strummed Glass",
        "Stack",
        {
            "root": "E",
            "notes": "Min7",
            "morph": 0.9,
            "reach": 1.0,
            "glide": 20.0,
            "focus": 0.45,
            "stack": 0.6,
            "voicing": "Seventh",
            "stackRegister": "+1 Oct",
            "spread": 0.85,
            "bloom": 40.0,
            "strum": 90.0,
            "shade": -3.0,
            "echo": 0.25,
            "echoTime": "1/8.",
            "echoFeedback": 0.35,
            "resolve": 0.8,
            "pingPong": 0.7,
        },
        [],
    ),
    (
        "stack-slow-bloom",
        "Slow Bloom",
        "Stack",
        {
            "root": "D",
            "notes": "Maj9",
            "morph": 0.8,
            "reach": 1.6,
            "glide": 400.0,
            "focus": 0.35,
            "stack": 0.8,
            "voicing": "Open",
            "spread": 0.6,
            "bloom": 1800.0,
            "drift": 12.0,
            "shade": -1.5,
            "echo": 0.3,
            "echoTime": "1/4.",
            "echoFeedback": 0.5,
            "resolve": 0.9,
            "echoTilt": -4.0,
            "width": 1.2,
        },
        [],
    ),
    (
        "stack-power-stack",
        "Power Stack",
        "Stack",
        {
            "root": "E",
            "notes": "Fifths",
            "morph": 0.9,
            "reach": 0.8,
            "glide": 15.0,
            "focus": 0.5,
            "stack": 0.5,
            "voicing": "Octaves",
            "spread": 0.3,
            "bloom": 0.0,
            "shade": 2.0,
            "guardHz": 120.0,
        },
        [],
    ),
    (
        "stack-sus-halo",
        "Sus Halo",
        "Stack",
        {
            "root": "F",
            "notes": "Sus4",
            "morph": 0.7,
            "reach": 1.5,
            "glide": 300.0,
            "focus": 0.35,
            "stack": 0.45,
            "voicing": "Sus",
            "stackRegister": "+1 Oct",
            "spread": 1.0,
            "bloom": 600.0,
            "drift": 20.0,
            "shade": -4.0,
            "echo": 0.4,
            "echoTime": "1/4",
            "echoFeedback": 0.55,
            "resolve": 0.8,
            "climb": 12.0,
            "echoTilt": 1.0,
            "pingPong": 0.6,
        },
        [],
    ),
    (
        "stack-tuned-drum-chord",
        "Tuned Drum Chord",
        "Stack",
        {
            "root": "C",
            "notes": "Min7",
            "morph": 0.9,
            "reach": 1.0,
            "glide": 0.0,
            "focus": 0.55,
            "stack": 0.5,
            "voicing": "Triad",
            "spread": 0.5,
            "bloom": 0.0,
            "strum": 30.0,
            "shade": -2.0,
            "guardHz": 100.0,
        },
        [],
    ),
    (
        "stack-ensemble-drift",
        "Ensemble Drift",
        "Stack",
        {
            "root": "G",
            "notes": "Major",
            "morph": 0.75,
            "reach": 1.4,
            "glide": 120.0,
            "focus": 0.4,
            "stack": 0.55,
            "voicing": "Wide",
            "spread": 1.0,
            "bloom": 120.0,
            "drift": 35.0,
            "shade": -1.0,
            "width": 1.15,
        },
        [],
    ),
    (
        "stack-overtone-choir",
        "Overtone Choir",
        "Stack",
        {
            "target": "Harmonics",
            "root": "A",
            "octave": "2",
            "morph": 0.8,
            "reach": 1.0,
            "glide": 80.0,
            "focus": 0.4,
            "stack": 0.6,
            "voicing": "Open",
            "spread": 0.8,
            "bloom": 350.0,
            "drift": 6.0,
            "shade": -3.0,
            **lane(2, rate="4 bars", shape="Sine", depth=0.5),
        },
        [route("Mod 2", "stack", 0.3)],
    ),
]


def main() -> int:
    init = json.loads(INIT.read_text(encoding="utf-8"))
    known = set(init["params"])
    for old in PRESETS.glob("*.json"):
        if old != INIT:
            old.unlink()
    for stem, name, category, settings, routes in BANK:
        preset = copy.deepcopy(init)
        preset["name"], preset["category"] = name, category
        unknown = set(settings) - known
        if unknown:
            sys.exit(f"{stem}: no parameters {sorted(unknown)}")
        preset["params"].update(settings)
        preset["modMatrix"] = EXPRESSIVE + routes
        (PRESETS / f"{stem}.json").write_text(json.dumps(preset, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")
    listing = ["init.json"] + [f"{stem}.json" for stem, *_ in BANK]
    (PRESETS / "programs.txt").write_text("\n".join(listing) + "\n", encoding="utf-8")
    print(f"Wrote {len(BANK)} factory presets beside Init to {PRESETS}")
    return subprocess.run(
        [sys.executable, str(Path(__file__).with_name("assign_macros.py")), "--rewrite"], check=False
    ).returncode


if __name__ == "__main__":
    sys.exit(main())
