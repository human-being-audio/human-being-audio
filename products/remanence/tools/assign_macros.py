#!/usr/bin/env python3
"""Canonical macro & route author for Remanence's factory presets.

Each preset's eight macros are chosen by name in DESIGN from the moves below, written for that sound: the tone move
first, width or space last, and between them what is most characterful about it (its spring, smear, loop pitch,
motor, wow, wear or duck). Non-macro expressive routes (Mod 1..4, Env, Key, Bend, Wheel, Slide, Pressure) are kept,
and at least 4 of the 32 matrix slots stay free.

Usage:
  python3 products/remanence/tools/assign_macros.py --rewrite
  python3 products/remanence/tools/assign_macros.py --check
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import main, own_routes, rounded_route as route, set_macros  # noqa: E402  # standalone CLI bootstrap

PRESETS = Path(__file__).resolve().parent.parent / "presets"
SLOTS = 32
FREE = 4

# The eight moves of every factory preset, by file stem. Tape Bus presets (dry, mix near 0) use DRY_BUS.
DRY_BUS = ["tone", "throw", "body", "air", "age", "colour", "slap", "cloud"]
DESIGN: dict[str, list[str]] = {
    "init": ["oxide", "dub", "darken", "shimmer", "drift", "spring", "haze", "echo"],
    "berlin-chord-echo": ["oxide", "dub", "haze", "shimmer", "drift", "wear", "duck", "wide"],
    "broken-dictaphone": ["clean", "stretch", "open", "steady", "fresh", "dive", "duck", "echo"],
    "cassette-75-print": DRY_BUS,
    "choke-gate-echo": ["oxide", "tame", "haze", "spiral", "drift", "bump", "duck", "echo"],
    "chrome-drum-crush": DRY_BUS,
    "dark-analog-hall-dub": ["open", "dub", "wear", "splash", "drift", "dive", "duck", "echo"],
    "dotted-synth-ribbon": ["oxide", "dub", "darken", "fifth", "drift", "haze", "duck", "wide"],
    "dusty-reel-pad": ["oxide", "tame", "darken", "shimmer", "drift", "wear", "haze", "echo"],
    "ferric-bus-glue": DRY_BUS,
    "flutter-chorus-tape": ["oxide", "dub", "darken", "drift", "stretch", "wear", "duck", "wide"],
    "golden-ratio-cascade": ["oxide", "dub", "darken", "shimmer", "drift", "haze", "duck", "echo"],
    "guitar-studio-slap": ["oxide", "dub", "darken", "stretch", "spring", "bump", "duck", "echo"],
    "halftime-sub-step": ["oxide", "dub", "darken", "dive", "drift", "bump", "duck", "echo"],
    "hot-bias-bass-sat": DRY_BUS,
    "kingston-space-dub": ["oxide", "tame", "siren", "splash", "drift", "dive", "duck", "echo"],
    "kronecker-dub-cloud": ["oxide", "tame", "darken", "shimmer", "drift", "haze", "duck", "echo"],
    "kronecker-shimmer-bed": ["oxide", "tame", "darken", "octave", "drift", "haze", "duck", "echo"],
    "midi-dub-throw": ["oxide", "tame", "darken", "spring", "drift", "dive", "duck", "echo"],
    "mono-booth-echo": ["darken", "dub", "wear", "stretch", "splash", "bump", "duck", "wide"],
    "polyrhythmic-triplets": ["oxide", "dub", "darken", "fifth", "drift", "haze", "duck", "wide"],
    "quarter-note-dub-send": ["oxide", "dub", "darken", "spring", "drift", "sink", "duck", "stage"],
    "re201-four-head-wash": ["oxide", "dub", "darken", "spring", "drift", "wear", "duck", "echo"],
    "resonant-oxide-comb": ["darken", "tame", "tune", "shimmer", "drift", "wear", "duck", "echo"],
    "seasick-capstan": ["oxide", "dub", "open", "steady", "haze", "stretch", "duck", "echo"],
    "snare-plate-smear": ["darken", "dub", "stretch", "splash", "haze", "bump", "duck", "wide"],
    "sound-on-sound-loop": ["oxide", "tame", "darken", "octave", "drift", "haze", "duck", "echo"],
    "studio-master-30": DRY_BUS,
    "sub-safe-dub-siren": ["open", "tame", "siren", "spring", "drift", "dive", "duck", "echo"],
    "sub-safe-oxide-warmth": DRY_BUS,
    "sun-tape-slap": ["oxide", "dub", "darken", "stretch", "drift", "spring", "duck", "wide"],
    "supercritical-runaway": ["open", "tame", "siren", "sink", "drift", "haze", "duck", "echo"],
    "tight-16th-perc-slap": ["oxide", "dub", "darken", "haze", "drift", "spring", "duck", "wide"],
    "vocal-doubler-30ips": ["oxide", "stretch", "darken", "drift", "wear", "spring", "duck", "echo"],
    "wide-stereo-arpeggio": ["oxide", "dub", "darken", "shimmer", "drift", "haze", "duck", "echo"],
    "worn-375-memory": ["clean", "dub", "open", "steady", "fresh", "dive", "duck", "echo"],
    "spring-dub-chamber": ["oxide", "dub", "siren", "splash", "drift", "sink", "duck", "echo"],
    "spring-kick-throw": ["oxide", "dub", "darken", "splash", "drift", "dive", "duck", "echo"],
    "fourth-below-dub": ["oxide", "dub", "darken", "interval", "spring", "bump", "duck", "echo"],
    "octave-cascade": ["oxide", "tame", "darken", "interval", "drift", "haze", "duck", "wide"],
    "abyss-fall": ["oxide", "dub", "darken", "interval", "drift", "haze", "duck", "wide"],
    "fifth-ladder": ["oxide", "dub", "darken", "interval", "drift", "haze", "duck", "wide"],
    "falling-repeats": ["oxide", "tame", "darken", "spiral", "drift", "haze", "duck", "wide"],
    "tape-hall-smear": ["oxide", "tame", "darken", "shimmer", "drift", "size", "duck", "wide"],
    "reverse-ghosts": ["oxide", "dub", "darken", "shimmer", "drift", "haze", "duck", "echo"],
    "reverse-spring-swell": ["open", "dub", "darken", "splash", "drift", "haze", "duck", "echo"],
    "motor-dive-echo": ["oxide", "dub", "darken", "dive", "rise", "drift", "duck", "echo"],
    "spring-snare-splash": ["oxide", "dub", "darken", "splash", "haze", "bump", "duck", "wide"],
}

# Loop Shift moves 12 semitones per unit of route; where a preset already shifts its loop, Interval sweeps it to the
# next interval that sounds like a move: an octave up from a fifth, a fifth up from an octave, and so on.
INTERVAL_TARGET = {12.0: 5.0, -12.0: -5.0, 7.0: 12.0, -5.0: -12.0}


def wet(p: dict) -> bool:
    return float(p["mix"]) >= 0.85


# Feedback is the loop's strongest mode in every routing (rm/tape.h's loopMode), so 100% is where the loop grows. A
# macro that adds repeats takes the loop to just under that edge; a preset already past it is left to run.
LOOP_EDGE = 0.97


def more_feedback(p: dict, amount: float) -> float:
    fb = float(p["feedback"])
    if fb >= 1.0:
        return amount
    return round(max(0.04, min(amount, LOOP_EDGE - fb)), 2)


def move(key: str, p: dict) -> tuple[str, list[tuple[str, float]]]:
    """A macro's name and its routes (destination, amount) for one preset's values."""
    fb = float(p["feedback"])
    mix_trim = -0.24 if wet(p) else -0.05
    width = float(p["width"])
    shield = float(p["shield"])
    if key == "oxide":
        return "Oxide", [("drive", 0.72), ("tilt", -0.92), ("outputGain", mix_trim)]
    if key == "clean":
        return "Clean", [("drive", -0.72), ("tilt", 0.58), ("outputGain", -0.06)]
    if key == "darken":
        return "Darken", [("dubCutoff", -0.9), ("tilt", -0.95), ("outputGain", -0.18 if wet(p) else -0.04)]
    if key == "open":
        return "Open", [("dubCutoff", 0.32), ("tilt", 0.35), ("outputGain", -0.26)]
    if key == "dub":
        if wet(p):
            return "Dub", [("feedback", more_feedback(p, 0.30)), ("dubCutoff", -0.65), ("head2Level", 0.65)]
        return "Dub", [
            ("feedback", more_feedback(p, min(0.42, max(0.30, 0.88 - fb)))),
            ("mix", 0.42),
            ("dubCutoff", -0.52),
        ]
    if key == "tame":
        return "Tame", [("feedback", -0.65), ("mix", -0.36), ("dubHpf", 0.58)]
    if key == "siren":
        return "Siren", [("dubRes", 0.9), ("dubCutoff", -0.55), ("outputGain", -0.2)]
    if key == "spring":
        return "Spring", [("spring", 1.0), ("springDecay", 0.4), ("mix", 0.12), ("outputGain", -0.06)]
    if key == "splash":
        return "Splash", [("spring", 1.0), ("springDecay", 0.7), ("mix", 0.2), ("tilt", 0.3), ("outputGain", -0.08)]
    if key == "haze":
        # Smear blurs each pass of the loop, so it is heard as the repeats it thickens.
        return "Haze", [
            ("smear", 1.0),
            ("feedback", more_feedback(p, 0.22)),
            ("mix", 0.25),
            ("width", 0.3),
            ("outputGain", -0.06),
        ]
    if key in ("shimmer", "octave"):
        return key.capitalize(), [("shift", 1.0), ("dubHpf", 0.5), ("outputGain", -0.08)]
    if key == "sink":
        # Loop Shift pitches what returns into the loop: the first repeat plays as recorded, the next ones fall.
        return "Sink", [("shift", -1.0), ("feedback", more_feedback(p, 0.2)), ("mix", 0.12), ("dubCutoff", -0.3)]
    if key == "fifth":
        return "Fifth", [("shift", round(7.0 / 12.0, 3)), ("feedback", more_feedback(p, 0.2)), ("mix", 0.12)]
    if key == "spiral":
        return "Spiral", [("shift", -0.5), ("feedback", more_feedback(p, 0.15)), ("mix", 0.1)]
    if key == "interval":
        now = float(p["shift"])
        return "Interval", [
            ("shift", round((INTERVAL_TARGET[now] - now) / 12.0, 3)),
            ("feedback", more_feedback(p, 0.28)),
            ("mix", 0.22),
        ]
    if key == "dive":
        return "Dive", [("varispeed", -1.0)]
    if key == "rise":
        return "Rise", [("varispeed", round(7.0 / 12.0, 3))]
    if key == "drift":
        return "Drift", [("wow", 0.96), ("tilt", -0.85), ("outputGain", -0.28 if wet(p) else -0.15)]
    if key == "steady":
        return "Steady", [("wow", -0.92), ("flutter", -0.88), ("tilt", 0.82)]
    if key == "wear":
        return "Wear", [("wear", 0.95), ("gapLoss", max(0.32, round(1.0 - float(p["gapLoss"]), 2))), ("tilt", -0.88)]
    if key == "fresh":
        return "Fresh", [("wear", -0.65), ("tilt", 0.48), ("outputGain", -0.16)]
    if key == "bump":
        return "Bump", [("headBump", 0.76), ("tilt", -0.58), ("outputGain", -0.28 if wet(p) else -0.20)]
    if key == "duck":
        return "Duck", [
            ("duck", 0.52 if wet(p) else 0.88),
            ("envSens", 0.35 if wet(p) else 0.58),
            ("shield", 0.55 if shield < 0.55 else -0.45),
        ]
    if key == "shield":
        return "Shield", [("duck", -0.58), ("shield", 0.65 if shield < 0.55 else -0.55), ("dubHpf", 0.45)]
    if key == "echo":
        return "Echo", [("mix", 0.42), ("width", 0.62 if width < 1.35 else -0.62), ("outputGain", -0.10)]
    if key == "wide":
        return "Wide", [
            ("width", 0.85 if width < 1.2 else 0.5),
            ("crossFeed", 0.6),
            ("mix", 0.2),
            ("outputGain", -0.06),
        ]
    if key == "stage":
        return "Stage", [("width", -0.75 if width > 1.0 else 0.75), ("dubHpf", 0.55), ("tilt", 0.45)]
    if key in ("stretch", "size", "tune"):
        assert not p["headSync"], f"{key} moves Tap Time, which plays only with Sync off"
        if key == "stretch":
            return "Stretch", [("head1Time", 1.0), ("outputGain", -0.04)]
        if key == "size":
            return "Size", [("head1Time", 0.6), ("smear", -0.3)]
        return "Tune", [("head1Time", 0.5)]
    raise KeyError(key)


def dry_move(key: str, p: dict) -> tuple[str, list[tuple[str, float]]]:
    """The Tape Bus moves: every macro sculpts the dry tape path or opens a distinct echo onto it."""
    if key == "tone":
        if float(p["drive"]) >= 0.65:
            return "Clean", [("drive", -0.82), ("tilt", 0.55), ("bias", -0.40)]
        return "Oxide", [("drive", 0.85), ("tilt", -0.55), ("bias", 0.45)]
    if key == "throw":
        return "Throw", [("mix", 0.42), ("feedback", more_feedback(p, 0.45)), ("dubCutoff", -0.35)]
    if key == "body":
        if float(p["headBump"]) >= 0.52:
            return "Tight", [("headBump", -0.78), ("tilt", 0.68)]
        return "Bump", [("headBump", 0.88), ("tilt", -0.68), ("outputGain", -0.24)]
    if key == "air":
        if float(p["gapLoss"]) >= 0.45:
            return "Air", [("gapLoss", -0.48), ("tilt", 0.48), ("outputGain", -0.18)]
        return "Warmth", [("gapLoss", 0.82), ("tilt", -0.72), ("outputGain", -0.12)]
    if key == "age":
        if float(p["wear"]) >= 0.40:
            return "Fresh", [("wear", -0.68), ("gapLoss", -0.42), ("tilt", 0.42), ("outputGain", -0.18)]
        return "Wear", [("wear", 0.85), ("gapLoss", 0.78), ("tilt", -0.65), ("outputGain", -0.12)]
    if key == "colour":
        if float(p["tilt"]) <= -1.0:
            return "Bright", [("tilt", 0.72), ("headBump", -0.45), ("outputGain", -0.10)]
        return "Darken", [("tilt", -0.85), ("gapLoss", 0.55), ("outputGain", -0.14)]
    if key == "slap":
        return "Slap", [("mix", 0.34), ("wow", 0.55), ("width", 0.45)]
    if key == "cloud":
        return "Cloud", [("mix", 0.52), ("smear", 1.0), ("width", 0.55)]
    raise KeyError(key)


def build_macros(stem: str, preset: dict) -> tuple[list[str], list[dict]]:
    p = preset["params"]
    moves = DESIGN[stem]
    pick = dry_move if moves is DRY_BUS else move
    names: list[str] = []
    routes: list[dict] = []
    for slot, key in enumerate(moves, start=1):
        name, sends = pick(key, p)
        names.append(name)
        routes += [route(f"Macro {slot}", dest, amount) for dest, amount in sends]
    return names, routes


def rewritten(stem: str, preset: dict) -> dict:
    kept = own_routes(preset)
    names, macro_routes = build_macros(stem, preset)
    return set_macros(preset, names, kept + macro_routes[: max(0, SLOTS - FREE - len(kept))])


if __name__ == "__main__":
    sys.exit(main(PRESETS, rewritten, slots=SLOTS, free=FREE, table=DESIGN))
