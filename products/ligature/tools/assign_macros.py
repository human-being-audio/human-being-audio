#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""The eight macros of every factory song, written for that song.

Ligature's macros move how the song's notes are played, live and per note: each part's velocity, length and
octave, the strum and the swing, and the two Motion modulators (core/include/lg/perform.h). TABLE below holds
them, keyed by preset file name: one line per macro, "Name: destination amount, destination amount", where a
destination is a parameter key from core/src/param_table.h and each amount is the route's depth at full travel
(-1..+1; how far that moves the destination is the parameter's reach: 1.0 of velocity or length per full route,
2 octaves, 150 ms of strum, 0.25 of swing). An amount may be followed by a response from RESPONSES, the shape
the route reads the macro through: "top" steps in past 60% of the travel (an octave lift on the top of the
macro), "late" comes in over the second half, "early" is all there by half way.

A macro can also open a Motion modulator. MOTION sets one up for a song (its shape, length, clock and feel,
with its depth at 0, so it moves nothing) with its own routes, and the macro routes to that modulator's depth:
turning the macro up fades the movement in. This is how a macro pulses, swells or builds (a Ramp up on the
Retrig clock climbs across each pass of a section or bridge, as Phrase does) and how it loosens a part (Drift
at a sixteenth draws a new level for every note, as Random does). Phrase, Bridge and Random themselves are
never routed by a factory song: they move with every macro at 0, and a factory song plays as written at rest.

A loose convention so a player finds their way around any song fast:

  1         the song's main move (Lift, Bloom, Glow...: a part up an octave on the top half, the chords opening)
  2..7      what suits that song: staccato or legato per part, strum, bounce, drop, a pulse, swell or build,
            a looser hand, one part stepping forward while another steps back
  8         the feel: swing or shuffle (or a straight, tight push where the song already swings)

Every macro rests at zero and every route only adds to what the song already plays, so each song plays
exactly as written until a macro is turned up. The macros' routes take at most 13 of the matrix's 16 slots,
so the player always has three free. Each macro was measured across its travel (rendered at 0, half and full
with tools/lg-render, a section, its bridge and the next section): it audibly changes what plays all the way
up without pushing the level more than about 3 dB past the song's own.

Usage: tools/assign_macros.py [--check | --rewrite]   (from products/ligature)
  --check     the presets carry exactly the table's macros, eight named and routed, leaving 3 slots free
  --rewrite   write the table's macros into the presets
"""

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
SLOTS = 16  # the matrix
FREE = 3  # slots every factory preset leaves for the player
MACROS = 8
NAME = re.compile(r"[A-Z][a-z]{0,8}$")  # one word, title case, at most nine letters

PARTS = ("chords", "bass", "melody", "arp")
DESTS = (
    [f"{p}{f}" for f in ("Velocity", "Length", "Octave") for p in PARTS]
    + ["strum", "swing"]
    + [f"motion{m}{f}" for m in (1, 2) for f in ("Speed", "Phase", "Swing", "Depth")]
)

# What a route reads its source through: [x, y, tension, segment] points, x the source's position (0..1; a
# Motion modulator's -1..1 spread over it), y what it sends. Each sends 0 where its source rests.
RESPONSES = {
    "top": [[0, 0, 0, "hold"], [0.6, 1, 0, "hold"]],  # nothing, then all of it past 60% of the travel
    "late": [[0, 0, 0, "line"], [0.5, 0, 0, "line"], [1, 1, 0, "line"]],  # over the second half
    "early": [[0, 0, 0, "line"], [0.5, 1, 0, "line"]],  # all there by half way
    "up": [[0.5, 0, 0, "line"], [1, 1, 0, "line"]],  # a modulator's upper half only
}

# The Motion modulators' settings, as the song's "play" object names them (core/include/lg/params.h).
SHAPES = ("Sine", "Triangle", "Ramp up", "Ramp down", "Square", "Steps", "Custom", "Drift", "ADSR")
LENGTHS = ("32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32")
MODES = ("Sync", "Retrig")
FEELS = ("Straight", "Dotted", "Triplet")

# Preset file name -> its eight macros, "Name: destination amount [response], ...".
TABLE = {}

# Preset file name -> {modulator: "Shape | Length | Mode [| Feel]: destination amount [response], ..."}. The
# modulator rests at depth 0; a macro in TABLE routes to its depth ("motion1Depth 1").
MOTION = {}


def evaluate(points, x):
    """A response's value at x, as hba::dsp::evaluateMap reads it (enough of it to check where it rests)."""
    if x <= points[0][0]:
        return points[0][1]
    if x >= points[-1][0]:
        return points[-1][1]
    for a, b in zip(points, points[1:]):
        if a[0] <= x < b[0]:
            if a[3] == "hold":
                return a[1]
            return a[1] + (b[1] - a[1]) * (x - a[0]) / (b[0] - a[0])
    return points[-1][1]


def parse_routes(text):
    """'dest amount [response], ...' -> [(dest, amount, response or None), ...]."""
    out = []
    for route in filter(None, (r.strip() for r in text.split(","))):
        words = route.split()
        response = words.pop() if len(words) == 3 else None
        dest, amount = words
        out.append((dest, float(amount), response))
    return out


def parse(line):
    """'Name: dest amount [response], ...' -> (name, routes)."""
    name, _, routes = line.partition(":")
    return name.strip(), parse_routes(routes)


def parse_motion(text):
    """'Shape | Length | Mode [| Feel]: routes' -> (settings, routes)."""
    head, _, routes = text.partition(":")
    fields = [f.strip() for f in head.split("|")]
    settings = {"shape": fields[0], "mode": fields[2], "length": fields[1],
                "feel": fields[3] if len(fields) > 3 else "Straight", "depth": 0.0}
    return settings, parse_routes(routes)


def entry(source, dest, amount, response):
    out = {"source": source, "dest": dest, "amount": amount}
    if response:
        out["map"] = RESPONSES[response]
    return out


def build(preset, lines, motions=None):
    """The preset with these macros: each macro's routes in turn, a modulator's own routes after the macro that
    opens it, the modulators set up at depth 0 in "play", the macros' names, and every macro at 0."""
    motions = motions or {}
    macros = [parse(line) for line in lines]
    parsed = {m: parse_motion(text) for m, text in motions.items()}
    matrix, placed = [], set()
    for k, (_, routes) in enumerate(macros, 1):
        for dest, amount, response in routes:
            matrix.append(entry(f"Macro {k}", dest, amount, response))
        for dest, _, _ in routes:
            m = int(dest[6]) if dest.startswith("motion") and dest.endswith("Depth") else 0
            if m in parsed and m not in placed:
                placed.add(m)
                matrix += [entry(f"Motion {m}", d, a, r) for d, a, r in parsed[m][1]]
    for m in sorted(set(parsed) - placed):  # a modulator no macro opens: the check reports it
        matrix += [entry(f"Motion {m}", d, a, r) for d, a, r in parsed[m][1]]

    out = {k: v for k, v in preset.items() if not re.fullmatch(r"macro[1-8]", k)}
    play = dict(out.get("play", {}))
    play.pop("motion", None)
    if parsed:
        play["motion"] = [parsed[m][0] if m in parsed else {} for m in (1, 2)]
    if play:
        out["play"] = play
    else:
        out.pop("play", None)
    out["modMatrix"] = matrix
    out["macroNames"] = [name for name, _ in macros]
    return out


def problems(path, lines, motions):
    preset = json.loads(path.read_text())
    if len(lines) != MACROS:
        return [f"{len(lines)} macros, not {MACROS}"]
    out = []
    opened = set()
    routes_of = [(f"macro {k} ({name})", routes, 0.0) for k, (name, routes) in enumerate(map(parse, lines), 1)]
    for m, text in (motions or {}).items():
        settings, routes = parse_motion(text)
        routes_of.append((f"Motion {m}", routes, 0.5))
        for key, choices in (("shape", SHAPES), ("length", LENGTHS), ("mode", MODES), ("feel", FEELS)):
            if settings[key] not in choices:
                out.append(f"Motion {m}: no {key} {settings[key]!r}")
    for k, (name, _) in enumerate(map(parse, lines), 1):
        if not NAME.match(name):
            out.append(f"macro {k} name {name!r} is not one title-case word of at most nine letters")
    for label, routes, rest in routes_of:
        if not routes:
            out.append(f"{label} moves nothing")
        for dest, amount, response in routes:
            if dest not in DESTS:
                out.append(f"{label}: no destination {dest!r}")
            if not 1e-4 < abs(amount) <= 1.0:
                out.append(f"{label}: amount {amount} for {dest}")
            if response and response not in RESPONSES:
                out.append(f"{label}: no response {response!r}")
            elif response and evaluate(RESPONSES[response], rest) != 0:
                out.append(f"{label}: response {response!r} sends something at rest")
            if label.startswith("macro") and dest.startswith("motion") and dest.endswith("Depth"):
                opened.add(int(dest[6]))
    for m in motions or {}:
        if m not in opened:
            out.append(f"Motion {m} is set up but no macro opens its depth")
    built = build(preset, lines, motions)
    if len(built["modMatrix"]) > SLOTS - FREE:
        out.append(f"{len(built['modMatrix'])} routes: leaves fewer than {FREE} of the matrix's {SLOTS} slots free")
    if built != preset:
        out.append("macros differ from the table (run --rewrite)")
    return out


def main():
    rewrite = "--rewrite" in sys.argv
    paths = {p.stem: p for p in sorted(PRESETS.glob("*.json"))}
    errors = [f"{stem}: no preset file" for stem in TABLE if stem not in paths]
    errors += [f"{stem}: not in the table" for stem in paths if stem not in TABLE]
    errors += [f"{stem}: Motion for a preset not in the table" for stem in MOTION if stem not in TABLE]
    params = (ROOT / "core" / "src" / "param_table.h").read_text()
    errors += [f"destination {d!r} is not in core/src/param_table.h" for d in DESTS if f'"{d}"' not in params]
    for stem, path in paths.items():
        if stem not in TABLE:
            continue
        if rewrite:
            built = build(json.loads(path.read_text()), TABLE[stem], MOTION.get(stem))
            path.write_text(json.dumps(built, indent=4) + "\n")  # the layout clang-format gives JSON
        errors += [f"{stem}: {p}" for p in problems(path, TABLE[stem], MOTION.get(stem))]
    if errors:
        raise SystemExit("\n".join(errors))
    print(f"{len(paths)} presets {'rewritten' if rewrite else 'checked'}: eight macros each, as the table has them")


if __name__ == "__main__":
    main()
