#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""The eight macros of every Datum factory preset, written for that kick.

TABLE holds them, keyed by preset file name: one line per macro, "Name: destination amount [response], ...", where
a destination is a parameter key from core/include/dt/params.h (every continuous parameter the table does not keep
out of reach) and each amount is the route's depth at full travel (-1..+1). How far that moves the destination is
its reach (params.h `modReach`; half the range where none is given, two octaves on a logarithmic parameter): one
octave of Tune, two octaves of Length and of every decay, 0.5 of Punch, Click, Drive, Glue, Tension, Pitch depth,
Noise and the Disperser, 0.625 of Sub, 1.0 of the envelope's Body and Tail regions (6.5 and 7 dB). Two routes to
one destination add. An amount may be followed by a response from RESPONSES, the shape the route reads the macro
through.

A loose convention so a player finds their way around any kick fast:

  1      the top: Click (the impact layer up with its noise, which rings longer), Air (the noise alone, longer) on a
         kick whose top is its noise, or Bite / Grit on a kick whose click is a whisper under its sub
  2      the pitch: Pitch (up a fourth) or Deep (down a fourth)
  3..6   what suits that kick: Knock (the envelope's body region), Punch (the sweep), Sweep (its depth), Boom and
         Short (the length both ways), Bite (the sub into the shaper), Drive, Grit (both), Skin (a Membrane's
         tension), Chirp (the disperser)
  7      Weight: the sub up
  8      Tail: the envelope's tail region up, the kick's own room (Boom, Skin, Sweep or Phase, its start phase,
         where the tail is already the kick's length)

Every macro rests at 0 and every preset keeps its own velocity routes ahead of the macros', so each kick plays
exactly as it did until a macro is turned up. The macros take at most 10 of the matrix's 16 slots (with the three
velocity routes, 13), so the player always has three free. Each was measured across its travel with the
hba-preset-macros skill's audit (dt-render, one hit at velocity 0.96, 1.5 s at 16x): it audibly changes the kick all
the way up without moving its level more than 3 dB past the preset's own, nor its RMS more than 2.5 dB under. The
click sits 35-65 dB under a kick's sub, so Click opens the noise with it (an early response on both, so its first
half is heard too); where even that stays under the sub (the long 808s, the clean reference kick) macro 1 is Bite or
Grit. Tight and Length moves end the hit on a different zero crossing of the sub (Zero-X), so they are not monotonic
over a macro's travel: Short and Boom move Length far enough that every step is heard, and no macro moves Tight.

Usage: tools/assign_macros.py [--check | --rewrite] [--presets DIR]   (from products/datum)
  --check     every preset carries the table's macros: eight named and routed, at rest, leaving 3 slots free
  --rewrite   write the table's macros into the presets
"""

import argparse
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
PARAMS_H = ROOT / "core" / "include" / "dt" / "params.h"
SLOTS = 16  # the matrix (dt/modulation.h: kModSlotCount)
FREE = 3  # slots every factory preset leaves for the player
MACROS = 8
NAME = re.compile(r"[A-Z][a-z]{0,8}$")  # one word, title case, at most nine letters

# What a route reads the macro through: [x, y, tension, segment] points, x the macro's travel, y what it sends.
RESPONSES = {
    # Most of the move over the first half.
    "early": [[0, 0, 0, "smooth"], [0.45, 0.64, 0, "smooth"], [1, 1, 0, "line"]],
    # Most of the move over the second half.
    "late": [[0, 0, 0, "smooth"], [0.55, 0.32, 0, "smooth"], [1, 1, 0, "line"]],
}

CLICK = "Click: clickAmt 1 early, noiseLevel 1 early, noiseDecayMs 0.5"
AIR = "Air: noiseLevel 1 early, noiseDecayMs 0.7"
BITE = "Bite: shaperGlue 0.8"
GRIT = "Grit: drive 0.6, shaperGlue 0.4"
DRIVE = "Drive: drive 0.9"
PITCH = "Pitch: tuneHz 0.42"
DEEP = "Deep: tuneHz -0.42"
KNOCK = "Knock: envPunch 0.8"
PUNCH = "Punch: punchAmt 1"
SWEEP = "Sweep: pitchDepth 0.6"
BOOM = "Boom: lengthMs 0.35"
SHORT = "Short: lengthMs -0.35"
SKIN = "Skin: tension 0.6"
CHIRP = "Chirp: disperseAmt 0.5"
# The disperser mixes its chirped copy with the dry kick, which costs 2-4 dB: Output makes it up where a route is free.
CHIRP_UP = "Chirp: disperseAmt 0.5, outputDb 0.3"
WEIGHT = "Weight: subLevel 0.5"
TAIL = "Tail: envTail 0.6"
PHASE = "Phase: startPhase 0.25"

# Preset file name -> its eight macros, "Name: destination amount [response], ...".
TABLE = {
    # ---- Neurofunk ----
    "01-neuro-core-52": [CLICK, PITCH, KNOCK, BOOM, BITE, SHORT, WEIGHT, TAIL],
    "02-scalpel-f1": [CLICK, DEEP, KNOCK, SHORT, BITE, SWEEP, WEIGHT, TAIL],
    "03-chest-knock-58": [CLICK, PITCH, KNOCK, BOOM, BITE, SKIN, WEIGHT, TAIL],
    "04-sub-zero-spine": [CLICK, PITCH, KNOCK, BOOM, BITE, PUNCH, WEIGHT, TAIL],
    "05-roller-piston": [CLICK, PITCH, KNOCK, SHORT, BITE, SWEEP, WEIGHT, BOOM],
    "06-asym-bitten": [CLICK, PITCH, KNOCK, BOOM, BITE, DRIVE, WEIGHT, TAIL],
    "07-liquid-velvet": [CLICK, DEEP, KNOCK, BOOM, BITE, PUNCH, WEIGHT, TAIL],
    "08-techstep-anvil": [AIR, PITCH, KNOCK, SHORT, BITE, CHIRP_UP, WEIGHT, SKIN],
    "36-asym-tube-neuro-thump": [AIR, DEEP, KNOCK, BOOM, BITE, SHORT, WEIGHT, TAIL],
    # ---- Analog Twin-T ----
    "09-twin-t-808-sub": [BITE, PITCH, KNOCK, SHORT, DRIVE, PUNCH, WEIGHT, TAIL],
    "10-twin-t-909-club": [CLICK, PITCH, KNOCK, BOOM, BITE, SWEEP, WEIGHT, TAIL],
    "11-bridged-t-acid": [CLICK, PITCH, KNOCK, BOOM, BITE, CHIRP, WEIGHT, TAIL],
    "12-tape-808-long": [BITE, PITCH, PUNCH, SHORT, DRIVE, SWEEP, WEIGHT, TAIL],
    "13-electro-zap-kick": [AIR, PITCH, KNOCK, BOOM, BITE, DRIVE, WEIGHT, TAIL],
    "14-warm-console-t": [CLICK, DEEP, KNOCK, BOOM, BITE, DRIVE, WEIGHT, TAIL],
    "15-overdriven-909": [AIR, PITCH, KNOCK, BOOM, BITE, CHIRP_UP, WEIGHT, TAIL],
    # ---- Halftime and UKG ----
    "16-halftime-weight-41": [AIR, PITCH, KNOCK, BOOM, BITE, PUNCH, WEIGHT, TAIL],
    "17-ukg-skipper": [CLICK, PITCH, KNOCK, SHORT, BITE, PUNCH, WEIGHT, TAIL],
    "18-dubstep-cavern": [CLICK, DEEP, KNOCK, BOOM, BITE, SKIN, WEIGHT, TAIL],
    "19-garage-thump": [CLICK, PITCH, KNOCK, SHORT, BITE, SWEEP, WEIGHT, TAIL],
    "20-deep-sub-drop": [BITE, PITCH, KNOCK, SHORT, DRIVE, SWEEP, WEIGHT, TAIL],
    "21-broken-beat-snap": [CLICK, PITCH, KNOCK, SHORT, BITE, PUNCH, WEIGHT, PHASE],
    # ---- Techno and industrial ----
    "22-warehouse-piston": [BITE, PITCH, PUNCH, BOOM, DRIVE, SKIN, WEIGHT, TAIL],
    "23-berlin-sub-lock": [CLICK, PITCH, PUNCH, BOOM, BITE, CHIRP, WEIGHT, TAIL],
    "24-industrial-fold": [AIR, PITCH, KNOCK, BOOM, "Bite: shaperGlue 0.8, outputDb 0.3", SKIN, WEIGHT, TAIL],
    "25-minimal-micro": [CLICK, PITCH, KNOCK, BOOM, BITE, PUNCH, WEIGHT, SWEEP],
    "26-hard-schranz": [AIR, PITCH, KNOCK, BOOM, GRIT, SHORT, WEIGHT, TAIL],
    "27-hypnotic-rumble": [BITE, PITCH, PUNCH, SHORT, DRIVE, CHIRP_UP, WEIGHT, TAIL],
    "33-rectifier-octave-stomp": [CLICK, PITCH, CHIRP, BOOM, BITE, DRIVE, WEIGHT, TAIL],
    "34-soft-bounce-gabber-punch": [AIR, PITCH, SHORT, BOOM, BITE, CHIRP_UP, WEIGHT, TAIL],
    "35-digital-wrap-industrial-kick": [CLICK, PITCH, DRIVE, BOOM, BITE, SHORT, WEIGHT, TAIL],
    # ---- Acoustic and reference ----
    "28-birch-22-studio": [CLICK, PITCH, KNOCK, BOOM, SWEEP, SKIN, WEIGHT, TAIL],
    "29-maple-punch-20": [CLICK, PITCH, PUNCH, BOOM, BITE, SKIN, WEIGHT, TAIL],
    "30-damped-felt-jazz": [CLICK, PITCH, KNOCK, BOOM, DRIVE, SKIN, WEIGHT, TAIL],
    "31-datum-reference-50": [GRIT, PITCH, KNOCK, BOOM, PUNCH, SWEEP, WEIGHT, TAIL],
    "32-phase-calibration": [CLICK, PITCH, KNOCK, BOOM, DRIVE, SWEEP, WEIGHT, TAIL],
}


def destinations():
    """Every key a route may name: the continuous parameters of params.h's table that are not kept out of reach."""
    text = re.sub(r"\s+", " ", re.sub(r"//[^\n]*", "", PARAMS_H.read_text()))
    table = text[text.index("makeParamTable()"):]
    keys = set()
    for m in re.finditer(r'detail::(?:amount|ranged|bipolar)\( ?P::\w+, "(\w+)"', table):
        before = table[max(0, m.start() - 24):m.start()]
        if "unrouted(" not in before and "setup(" not in before:
            keys.add(m.group(1))
    return keys


def evaluate(points, x):
    """A response's value at x (hba::dsp::evaluateMap, enough of it to check where it rests)."""
    if x <= points[0][0]:
        return points[0][1]
    if x >= points[-1][0]:
        return points[-1][1]
    for a, b in zip(points, points[1:]):
        if a[0] <= x < b[0]:
            return a[1] if a[3] == "hold" else a[1] + (b[1] - a[1]) * (x - a[0]) / (b[0] - a[0])
    return points[-1][1]


def parse(line):
    """'Name: dest amount [response], ...' -> (name, [(dest, amount, response or None), ...])."""
    name, _, text = line.partition(":")
    routes = []
    for route in filter(None, (r.strip() for r in text.split(","))):
        words = route.split()
        response = words.pop() if len(words) == 3 else None
        dest, amount = words
        routes.append((dest, float(amount), response))
    return name.strip(), routes


def macro_routes(lines):
    out = []
    for k, (_, routes) in enumerate(map(parse, lines), 1):
        for dest, amount, response in routes:
            entry = {"source": f"Macro {k}", "dest": dest, "amount": amount}
            if response:
                entry["map"] = RESPONSES[response]
            out.append(entry)
    return out


def own_routes(preset):
    """Routes the preset carries for itself (its velocity laws): kept, ahead of the macros'."""
    return [r for r in preset.get("modMatrix", []) if not r.get("source", "").startswith("Macro ")]


def build(stem, preset):
    out = json.loads(json.dumps(preset))
    for k in range(1, MACROS + 1):
        out[f"macro{k}"] = 0.0
    out["macroNames"] = [parse(line)[0] for line in TABLE[stem]]
    out["modMatrix"] = own_routes(preset) + macro_routes(TABLE[stem])
    return out


def problems(stem, preset, dests):
    lines = TABLE[stem]
    if len(lines) != MACROS:
        return [f"{len(lines)} macros, not {MACROS}"]
    out = []
    names = [parse(line)[0] for line in lines]
    if len(set(names)) != len(names):
        out.append(f"two macros share a name: {names}")
    for k, (name, routes) in enumerate(map(parse, lines), 1):
        if not NAME.match(name):
            out.append(f"macro {k} name {name!r} is not one title-case word of at most nine letters")
        if not routes:
            out.append(f"macro {k} ({name}) moves nothing")
        seen = set()
        for dest, amount, response in routes:
            if dest in seen:
                out.append(f"macro {k} ({name}) routes {dest} twice: one route, its amount, is enough")
            seen.add(dest)
            if dest not in dests:
                out.append(f"macro {k} ({name}): no destination {dest!r} in {PARAMS_H.name}")
            if not 0.0 < abs(amount) <= 1.0:
                out.append(f"macro {k} ({name}): amount {amount} for {dest} is outside -1..1 or zero")
            if response and response not in RESPONSES:
                out.append(f"macro {k} ({name}): no response {response!r}")
            elif response and evaluate(RESPONSES[response], 0.0) != 0:
                out.append(f"macro {k} ({name}): response {response!r} sends something at rest")
    for k in range(1, MACROS + 1):
        if float(preset.get(f"macro{k}", 0.0)) != 0.0:
            out.append(f"macro {k} does not rest at 0")
    matrix = preset.get("modMatrix", [])
    if len(matrix) > SLOTS - FREE:
        out.append(f"{len(matrix)} routes: leaves fewer than {FREE} of the matrix's {SLOTS} slots free")
    if preset.get("macroNames") != names or matrix != build(stem, preset)["modMatrix"]:
        out.append("macros differ from the table (run tools/assign_macros.py --rewrite)")
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--rewrite", action="store_true")
    ap.add_argument("--presets", type=pathlib.Path, default=PRESETS)
    args = ap.parse_args()
    paths = {p.stem: p for p in sorted(args.presets.glob("*.json"))}
    errors = [f"{stem}: no preset file" for stem in TABLE if stem not in paths]
    errors += [f"{stem}: not in the table" for stem in paths if stem not in TABLE]
    dests = destinations()
    for stem, path in paths.items():
        if stem not in TABLE:
            continue
        preset = json.loads(path.read_text(encoding="utf-8"))
        if args.rewrite:
            preset = build(stem, preset)
            path.write_text(json.dumps(preset, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")
        errors += [f"{stem}: {p}" for p in problems(stem, preset, dests)]
    if errors:
        raise SystemExit("\n".join(errors))
    done = "rewritten" if args.rewrite else "checked"
    print(f"{len(paths)} presets {done}: eight macros each, as the table has them")


if __name__ == "__main__":
    sys.exit(main())
