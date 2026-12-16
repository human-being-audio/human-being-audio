#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""The eight macros of every Datum factory preset, written for that kick.

TABLE holds them, keyed by preset file name: one line per macro, "Name: destination amount [response], ...", where
a destination is a parameter key from core/include/dt/params.h (every continuous parameter the table does not keep
out of reach) and each amount is the route's depth at full travel (-1..+1). How far that moves the destination is
its reach (params.h `modReach`; half the range where none is given, two octaves on a logarithmic parameter): one
octave of Tune, two octaves of Length and of every decay, 0.5 of Punch, Click, Drive, Glue, Tension, Pitch depth,
Noise and the Disperser, 0.625 of Sub, 1.0 of the envelope's Body and Tail regions (5.5 and 7 dB). Two routes to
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
velocity routes, 13), so the player always has three free. No macro goes flat on the way up: on every one some
route still moves at 98% of the travel (Punch, Drive, Knock and Skin sized to a kick's own headroom where it sits near
the end of its range), which --check computes from params.h. Each was measured across its travel with the
hba-preset-macros skill's audit (dt-render, one hit at velocity 0.96, 1.5 s at 16x): it audibly changes the kick all
the way up without moving its level more than 3 dB past the preset's own, nor its RMS more than 2.5 dB under. The
click sits 35-65 dB under a kick's sub, so Click opens the noise with it (an early response on both, so its first
half is heard too); where even that stays under the sub (the long 808s, the clean reference kick) macro 1 is Bite or
Grit. Tight and Length moves end the hit on a different zero crossing of the sub (Zero-X), so they are not monotonic
over a macro's travel: Short and Boom move Length far enough that every step is heard, and no macro moves Tight.

Usage: tools/assign_macros.py [--check | --rewrite] [--presets DIR]   (from products/datum)
  --check     every preset carries the table's macros: eight named and routed, at rest, leaving 3 slots free, and
              none whose every route reaches the end of its range before 98% of the travel
  --rewrite   write the table's macros into the presets
"""

import functools
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import goes_flat, line_routes, main, names_of, num, own_routes, parse, rest, set_macros  # noqa: E402  # standalone CLI bootstrap

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
PARAMS_H = ROOT / "core" / "include" / "dt" / "params.h"
SLOTS = 16  # the matrix (dt/modulation.h: kModSlotCount)
FREE = 3  # slots every factory preset leaves for the player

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
    "04-sub-zero-spine": [CLICK, PITCH, KNOCK, BOOM, BITE, "Punch: punchAmt 0.76", WEIGHT, TAIL],
    "05-roller-piston": [CLICK, PITCH, KNOCK, SHORT, BITE, SWEEP, WEIGHT, BOOM],
    "06-asym-bitten": [CLICK, PITCH, KNOCK, BOOM, BITE, "Drive: drive 0.8", WEIGHT, TAIL],
    "07-liquid-velvet": [CLICK, DEEP, KNOCK, BOOM, BITE, PUNCH, WEIGHT, TAIL],
    "08-techstep-anvil": [AIR, PITCH, KNOCK, SHORT, BITE, CHIRP_UP, WEIGHT, SKIN],
    "36-asym-tube-neuro-thump": [AIR, DEEP, "Knock: envPunch 0.68", BOOM, BITE, SHORT, WEIGHT, TAIL],
    # ---- Analog Twin-T ----
    "09-twin-t-808-sub": [BITE, PITCH, KNOCK, SHORT, DRIVE, PUNCH, WEIGHT, TAIL],
    "10-twin-t-909-club": [CLICK, PITCH, KNOCK, BOOM, BITE, SWEEP, WEIGHT, TAIL],
    "11-bridged-t-acid": [CLICK, PITCH, KNOCK, BOOM, BITE, CHIRP, WEIGHT, TAIL],
    "12-tape-808-long": [BITE, PITCH, PUNCH, SHORT, DRIVE, SWEEP, WEIGHT, TAIL],
    "13-electro-zap-kick": [AIR, PITCH, KNOCK, BOOM, BITE, DRIVE, WEIGHT, TAIL],
    "14-warm-console-t": [CLICK, DEEP, KNOCK, BOOM, BITE, DRIVE, WEIGHT, TAIL],
    "15-overdriven-909": [AIR, PITCH, KNOCK, BOOM, BITE, CHIRP_UP, WEIGHT, TAIL],
    # ---- Halftime and UKG ----
    "16-halftime-weight-41": [AIR, PITCH, KNOCK, BOOM, BITE, "Punch: punchAmt 0.96", WEIGHT, TAIL],
    "17-ukg-skipper": [CLICK, PITCH, KNOCK, SHORT, BITE, "Punch: punchAmt 0.84", WEIGHT, TAIL],
    "18-dubstep-cavern": [CLICK, DEEP, KNOCK, BOOM, BITE, SKIN, WEIGHT, TAIL],
    "19-garage-thump": [CLICK, PITCH, KNOCK, SHORT, BITE, SWEEP, WEIGHT, TAIL],
    "20-deep-sub-drop": [BITE, PITCH, KNOCK, SHORT, DRIVE, SWEEP, WEIGHT, TAIL],
    "21-broken-beat-snap": [CLICK, PITCH, KNOCK, SHORT, BITE, "Punch: punchAmt 0.68", WEIGHT, PHASE],
    # ---- Techno and industrial ----
    "22-warehouse-piston": [BITE, PITCH, "Punch: punchAmt 0.52", BOOM, "Drive: drive 0.64", SKIN, WEIGHT, TAIL],
    "23-berlin-sub-lock": [CLICK, PITCH, "Punch: punchAmt 0.68", BOOM, BITE, CHIRP, WEIGHT, TAIL],
    "24-industrial-fold": [
        AIR,
        PITCH,
        KNOCK,
        BOOM,
        "Bite: shaperGlue 0.8, outputDb 0.3",
        "Skin: tension 0.56",
        WEIGHT,
        TAIL,
    ],
    "25-minimal-micro": [CLICK, PITCH, KNOCK, BOOM, BITE, "Punch: punchAmt 0.8", WEIGHT, SWEEP],
    "26-hard-schranz": [AIR, PITCH, KNOCK, BOOM, GRIT, SHORT, WEIGHT, TAIL],
    "27-hypnotic-rumble": [BITE, PITCH, "Punch: punchAmt 0.84", SHORT, "Drive: drive 0.76", CHIRP_UP, WEIGHT, TAIL],
    "33-rectifier-octave-stomp": [CLICK, PITCH, CHIRP, BOOM, BITE, "Drive: drive 0.84", WEIGHT, TAIL],
    "34-soft-bounce-gabber-punch": [AIR, PITCH, SHORT, BOOM, BITE, CHIRP_UP, WEIGHT, TAIL],
    "35-digital-wrap-industrial-kick": [CLICK, PITCH, "Drive: drive 0.64", BOOM, BITE, SHORT, WEIGHT, TAIL],
    # ---- Acoustic and reference ----
    "28-birch-22-studio": [CLICK, PITCH, KNOCK, BOOM, SWEEP, SKIN, WEIGHT, TAIL],
    "29-maple-punch-20": [CLICK, PITCH, "Punch: punchAmt 0.76", BOOM, BITE, SKIN, WEIGHT, TAIL],
    "30-damped-felt-jazz": [CLICK, PITCH, KNOCK, BOOM, DRIVE, SKIN, WEIGHT, TAIL],
    "31-datum-reference-50": [GRIT, PITCH, KNOCK, BOOM, PUNCH, SWEEP, WEIGHT, TAIL],
    "32-phase-calibration": [CLICK, PITCH, KNOCK, BOOM, DRIVE, SWEEP, WEIGHT, TAIL],
}


@functools.lru_cache(maxsize=None)
def destinations():
    """Every key a route may name, the continuous parameters of params.h's table that are not kept out of reach, with
    how a route moves it: {key: (min, max, default, scale, reach)}, scale "octaves", "wrap" or "linear" and reach in
    octaves, degrees or the parameter's units (hba::core::modReachOf)."""
    text = re.sub(r"\s+", " ", re.sub(r"//[^\n]*", "", PARAMS_H.read_text()))
    table = text[text.index("makeParamTable()") :]
    out = {}
    for m in re.finditer(r"detail::(amount|bipolar|ranged)\(", table):
        before = table[max(0, m.start() - 24) : m.start()]
        if "unrouted(" in before or "setup(" in before:
            continue
        depth, end = 1, m.end()
        while depth:
            depth += {"(": 1, ")": -1}.get(table[end], 0)
            end += 1
        args = [a.strip() for a in table[m.end() : end - 1].split(",")]
        key = args[1].strip('"')
        if m.group(1) in ("amount", "bipolar"):  # (id, key, name, def, section[, timing]): a percentage
            lo = -1.0 if m.group(1) == "bipolar" else 0.0
            out[key] = (lo, 1.0, num(args[3]), "linear", (1.0 - lo) / 2)
        else:  # (id, key, name, min, max, def, unit, skew, section[, timing[, reach]])
            lo, hi, skew = num(args[3]), num(args[4]), num(args[7])
            scale = "octaves" if skew == 0.0 else "wrap" if args[6] == "Unit::degrees" else "linear"
            reach = num(args[10]) if len(args) > 10 else 2.0 if scale == "octaves" else (hi - lo) / 2
            out[key] = (lo, hi, num(args[5]), scale, reach)
    return out


def rewritten(stem, preset):
    rest(preset)
    return set_macros(preset, names_of(TABLE[stem]), own_routes(preset) + line_routes(TABLE[stem], RESPONSES))


def problems(stem, preset):
    out = []
    for k, (name, routes) in enumerate(map(parse, TABLE[stem]), 1):
        flat = goes_flat(routes, preset, destinations(), RESPONSES)
        if flat is not None:
            out.append(
                f"macro {k} ({name}): every route reaches the end of its range by {flat:.0%} of the travel, "
                "so the rest does nothing"
            )
    return out


if __name__ == "__main__":
    sys.exit(main(PRESETS, rewritten, slots=SLOTS, free=FREE, table=TABLE, problems=problems, dests=destinations()))
