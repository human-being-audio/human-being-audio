#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""The eight macros of every Strike Body factory preset, written for that drum.

TABLE holds them, keyed by preset file name: one line per macro, "Name: destination amount [response], ...", where
a destination is a parameter key from core/include/sb/params.h (every continuous parameter the table does not keep
out of reach) and each amount is the route's depth at full travel (-1..+1). How far that moves the destination is
its reach (params.h `modReach`; half the range where none is given, two octaves on a logarithmic parameter): 0.5 of
Punch, Metal and Smack, 1.0 of Tight (x0.41 every decay at +100%, x2.45 at -100%), two octaves of Body Hz, Wire
Tone, Click Tone and every decay, 24 semitones of Shell Tune, 0.5 of Drive, 1.0 of Room, 12 dB of Output. Two
routes to one destination add. An amount may be followed by a response from RESPONSES, the shape the route reads
the macro through.

A loose convention so a player finds their way around any preset fast:

  1      the tone: Bright (wire and click tone up, the shell's damping off), Air, Dark or Mellow where that is the move
  2      the pitch: Body Hz and Shell Tune together, up to eight semitones
  3..7   what suits that drum: Snap and Tail (Tight both ways; Choke and Boom on metals and toms), Punch, Smack, Metal,
         Rattle (the wires ringing on), the shell's Ring, the body (Body, Thin, Boom), the pitch drop (Drop, Zap,
         Fall), the shaper (Drive, Grit, Warm, Fold, Rectify, Wrap, Bounce)
  8      the space: Room (the room up to its full amount, the drum's own tail a little longer with it, which also
         deepens the room's feedback), or Dry on a preset that is already roomy

The room is a small early-reflection room, so a Room macro needs the whole of its range: Room's reach is 1.0, a
full-depth route taking the driest preset all the way in (no preset routed Room before, so nothing else moved).
Every macro rests at 0 and slot 0 keeps the default Velocity -> Force route, so each preset plays exactly as it did
until a macro is turned up. The macros take at most 12 of the matrix's 16 slots (with Velocity -> Force, 13), so
the player always has three free. No macro goes flat on the way up: on every one some route still moves at 98% of the
travel (amounts sized to the preset's own headroom where a parameter sits near the end of its range, as the Room
macros are), which --check computes from params.h. Each was measured across its travel with the hba-preset-macros
skill's audit (sb-render, one hit on C4 at full velocity, 2 s at 8x; Open counted with the macros that lengthen the
hit): it audibly changes the hit all the way up without moving its level more than 3 dB past the preset's own.

Usage: tools/assign_macros.py [--check | --rewrite] [--presets DIR]   (from products/strike-body)
  --check     every preset carries the table's macros: eight named and routed, at rest, leaving 3 slots free, and
              none whose every route reaches the end of its range before 98% of the travel
  --rewrite   write the table's macros into the presets
"""

import functools
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import goes_flat, line_routes, main, names_of, num, own_routes, parse, rest, set_macros  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
PARAMS_H = ROOT / "core" / "include" / "sb" / "params.h"
SLOTS = 16  # the matrix (sb/modulation.h: kModSlotCount)
FREE = 3  # slots every factory preset leaves for the player
# Slot 0 of every preset: Velocity -> Force at full depth, "full velocity sends 0" (sb::velocityForceRoute).
VELOCITY_FORCE = {"source": "Velocity", "dest": "force", "amount": 1.0,
                  "map": [[0.0, -1.0, 0.0, "line"], [1.0, 0.0, 0.0, "line"]]}

# What a route reads the macro through: [x, y, tension, segment] points, x the macro's travel, y what it sends.
RESPONSES = {
    # Most of the move over the first half.
    "early": [[0, 0, 0, "smooth"], [0.45, 0.64, 0, "smooth"], [1, 1, 0, "line"]],
    # Most of the move over the second half.
    "late": [[0, 0, 0, "smooth"], [0.55, 0.32, 0, "smooth"], [1, 1, 0, "line"]],
}

# Preset file name -> its eight macros, "Name: destination amount [response], ...".
TABLE = {
    "01 Neuro Crack 185Hz": [
        "Bright: wireTone 0.6, clickTone 0.5",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Punch: punch 1, pitchDrop 0.55",
        "Rattle: wireDecay 0.25",
        "Smack: smack 1",
        "Tail: tight -0.4",
        "Room: roomAmt 0.84, tight -0.15",
    ],
    "02 Steel Snap": [
        "Bright: wireTone 0.48, clickTone 0.45",
        "Pitch: bodyHz 0.25, shellTune 0.2",
        "Snap: tight 0.4",
        "Steel: metal 1, shellDecay 0.6",
        "Grit: drive 0.6",
        "Smack: smack 1",
        "Tail: tight -0.4",
        "Room: roomAmt 0.86, tight -0.15",
    ],
    "03 Liquid Rim Snare": [
        "Air: wireTone 0.37, shellDamp -0.48",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Punch: punch 1, pitchDrop 0.4",
        "Rattle: wireDecay 0.25",
        "Warm: drive 0.6",
        "Tail: tight -0.4",
        "Room: roomAmt 0.78, tight -0.15",
    ],
    "04 Halftime Brick Snare": [
        "Bright: wireTone 0.6, clickTone 0.5",
        "Pitch: shellTune 0.3, bodyHz 0.2",
        "Snap: tight 0.45",
        "Ring: shellDecay 0.4",
        "Rattle: wireDecay 0.25",
        "Smack: smack 1",
        "Tail: tight -0.4",
        "Room: roomAmt 0.66, tight -0.15",
    ],
    "05 Studio Acoustic Brass": [
        "Bright: wireTone 0.6, shellDamp -0.4",
        "Pitch: shellTune 0.35, bodyHz 0.15",
        "Snap: tight 0.4",
        "Rattle: wireDecay 0.25",
        "Ring: shellDecay 0.45",
        "Brass: metal 1",
        "Drive: drive 0.5, outputDb -0.08",
        "Room: roomAmt 0.68, tight -0.15",
    ],
    "06 Hollow Clank Snare": [
        "Bright: wireTone 0.6, clickTone 0.5",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Clank: metal 1, shellDecay 0.25",
        "Rattle: wireDecay 0.25",
        "Smack: smack 1",
        "Tail: tight -0.4",
        "Room: roomAmt 0.82, tight -0.15",
    ],
    "25 Rectifier Neuro Snare": [
        "Bright: wireTone 0.6, clickTone 0.5",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Rectify: drive 0.7",
        "Rattle: wireDecay 0.25",
        "Punch: punch 1, pitchDrop 0.25",
        "Tail: tight -0.4",
        "Room: roomAmt 0.82, tight -0.15",
    ],
    "12 Layered Neuro Clap": [
        "Bright: wireTone 0.6",
        "Pitch: bodyHz 0.3, shellTune 0.3",
        "Snap: tight 0.4",
        "Body: bodyLevel 1, bodyDecay 0.25",
        "Smack: smack 1",
        "Grit: drive 0.5, outputDb -0.05",
        "Tail: wireDecay 0.35",
        "Room: roomAmt 0.62, tight -0.15",
    ],
    "13 Hyperpop Slap": [
        "Bright: wireTone 0.35, shellDamp -0.48",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Boom: bodyDecay 0.3",
        "Metal: metal 1",
        "Grit: drive 0.6, outputDb -0.05",
        "Ring: shellDecay 0.4",
        "Room: roomAmt 0.74, tight -0.15",
    ],
    "14 Warehouse Rim Clap": [
        "Bright: wireTone 0.6",
        "Pitch: bodyHz 0.3, shellTune 0.3",
        "Snap: tight 0.4",
        "Body: bodyLevel 1, bodyDecay 0.25",
        "Smack: smack 1",
        "Warm: drive 0.5, outputDb -0.05",
        "Tail: wireDecay 0.3",
        "Room: roomAmt 0.38, tight -0.2",
    ],
    "26 Soft Bounce Industrial Clap": [
        "Bright: wireTone 0.6",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Boom: bodyDecay 0.45",
        "Bounce: drive 0.64",
        "Smack: smack 1, scoopAmt 0.4",
        "Tail: wireDecay 0.3",
        "Room: roomAmt 0.72, tight -0.15",
    ],
    "15 Kirchhoff Anvil Hit": [
        "Bright: shellDamp -0.5, wireTone 0.4",
        "Pitch: shellTune 0.3, bodyHz 0.2",
        "Ring: shellDecay 0.5",
        "Choke: tight 0.45",
        "Metal: metal 1",
        "Thin: bodyLevel -0.6",
        "Grit: drive 0.6, outputDb -0.05",
        "Room: roomAmt 0.66, tight -0.15",
    ],
    "16 Metallic Bar Gong": [
        "Bright: wireTone 0.5, shellDamp -0.24, strikePos 0.8",
        "Pitch: shellTune 0.25, bodyHz 0.15",
        "Choke: tight 0.4",
        "Thin: bodyLevel -0.6",
        "Metal: metal 1",
        "Drive: drive 0.5",
        "Sizzle: wireLevel 1",
        "Room: roomAmt 0.52, tight -0.15",
    ],
    "17 Glass Bell Perc": [
        "Mellow: shellDamp 0.8",
        "Pitch: shellTune 0.3, bodyHz 0.3",
        "Choke: tight 0.4",
        "Thin: bodyLevel -0.5",
        "Metal: metal 1",
        "Drive: drive 0.4, outputDb -0.1",
        "Sizzle: wireLevel 1, wireBuzz 0.5",
        "Room: roomAmt 0.58, tight -0.15",
    ],
    "18 Cyber Pipe Cowbell": [
        "Bright: wireTone 0.5, shellDamp -0.4",
        "Pitch: shellTune 0.25, bodyHz 0.25",
        "Ring: shellDecay 0.45",
        "Choke: tight 0.45",
        "Thin: bodyLevel -0.6",
        "Fold: drive 0.6, outputDb -0.05",
        "Metal: metal 1",
        "Room: roomAmt 0.78, tight -0.15",
    ],
    "27 Digital Wrap Cyber Rim": [
        "Bright: wireTone 0.6, shellDamp -0.4",
        "Pitch: shellTune 0.3",
        "Snap: tight 0.4",
        "Ring: shellDecay 0.4",
        "Wrap: drive 0.5, outputDb -0.05",
        "Metal: metal 1",
        "Wires: wireLevel 0.6, wireBuzz 0.4",
        "Room: roomAmt 0.78, tight -0.15",
    ],
    "19 Tensioned Floor Tom": [
        "Bright: shellDamp -0.58, wireTone 0.6",
        "Pitch: bodyHz 0.25, shellTune 0.3",
        "Snap: tight 0.4",
        "Drop: pitchDrop 0.4, pitchTime 0.6",
        "Skin: shellDecay 0.4",
        "Drive: drive 0.5",
        "Boom: tight -0.4",
        "Room: roomAmt 0.72, tight -0.15",
    ],
    "20 Techno Jungle Tom": [
        "Bright: shellDamp -0.48, wireTone 0.6",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Drop: pitchDrop 0.6, pitchTime 0.8",
        "Smack: smack 1",
        "Drive: drive 0.5",
        "Boom: tight -0.4",
        "Room: roomAmt 0.8, tight -0.15",
    ],
    "21 Timpani Sub Roll": [
        "Bright: shellDamp -0.6, wireLevel 0.4",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Choke: tight 0.4",
        "Drop: pitchDrop 0.5, pitchTime 0.5",
        "Smack: smack 0.8",
        "Drive: drive 0.35",
        "Boom: tight -0.35",
        "Room: roomAmt 0.56, tight -0.15",
    ],
    "22 Razor Neuro Hat": [
        "Dark: wireTone -0.6",
        "Open: wireDecay 0.35",
        "Choke: tight 0.4",
        "Ring: shellDecay 0.7",
        "Grit: drive 0.4, outputDb -0.1",
        "Smack: smack 1",
        "Sizzle: wireBuzz 1",
        "Room: roomAmt 0.88, tight -0.15",
    ],
    "23 Laser Zap Perc": [
        "Bright: wireTone 0.36, shellDamp -0.52",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Zap: pitchTime 0.9",
        "Snap: tight 0.4",
        "Ring: shellDecay 0.45",
        "Metal: metal 1",
        "Drive: drive 0.5, outputDb -0.05",
        "Room: roomAmt 0.76, tight -0.15",
    ],
    "24 Pitch-Drop Impact Boom": [
        "Dark: wireLevel -0.6, wireTone -0.5",
        "Pitch: bodyHz 0.3, shellTune 0.25",
        "Fall: pitchTime 0.6, pitchDrop 0.3",
        "Choke: tight 0.4",
        "Boom: tight -0.4",
        "Grit: drive 0.5",
        "Smack: smack 1",
        "Dry: roomAmt -0.72, tight 0.15",
    ],
    "28 Roller Snap Snare": [
        "Bright: wireTone 0.5, clickTone 0.5",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Smack: smack 1",
        "Rattle: wireDecay 0.3",
        "Grit: drive 0.6",
        "Tail: tight -0.4",
        "Room: roomAmt 0.94, tight -0.15",
    ],
    "29 Crunch Neuro Snare": [
        "Bright: wireTone 0.5, clickTone 0.45",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Boom: bodyDecay 0.5",
        "Clean: drive -0.5",
        "Smear: disperserAmt 0.8",
        "Rattle: wireDecay 0.3",
        "Room: roomAmt 0.88, tight -0.15",
    ],
    "30 Soft Wire Snare": [
        "Bright: wireTone 0.6, shellDamp -0.4",
        "Pitch: shellTune 0.3, bodyHz 0.2",
        "Snap: tight 0.4",
        "Body: bodyLevel 0.9, bodyDecay 0.3",
        "Smack: smack 1",
        "Narrow: wireWidth -0.8",
        "Tail: wireDecay 0.35",
        "Room: roomAmt 0.88, tight -0.15",
    ],
    "31 Piccolo Ring Snare": [
        "Bright: wireTone 0.4, clickTone 0.4",
        "Pitch: bodyHz 0.08, shellTune 0.3",
        "Snap: tight 0.4",
        "Ring: shellDecay 0.45",
        "Rattle: wireDecay 0.3",
        "Metal: metal 1",
        "Drive: drive 0.5",
        "Room: roomAmt 0.8, tight -0.15",
    ],
    "32 Folded Grime Snare": [
        "Bright: wireTone 0.6, clickTone 0.5",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Fold: drive 0.6, outputDb -0.05",
        "Punch: punch 1",
        "Rattle: wireDecay 0.3",
        "Tail: tight -0.4",
        "Room: roomAmt 0.88, tight -0.15",
    ],
    "33 Rimshot Crack Snare": [
        "Bright: wireTone 0.5, clickTone 0.6",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Ring: shellDecay 0.4",
        "Metal: metal 1",
        "Rattle: wireDecay 0.3",
        "Smack: smack 1",
        "Room: roomAmt 0.82, tight -0.15",
    ],
    "34 Wide Air Snare": [
        "Air: wireTone 0.3, shellDamp -0.4",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Punch: punch 1, pitchDrop 0.4",
        "Rattle: wireDecay 0.3",
        "Ring: shellDecay 0.5",
        "Tail: tight -0.4",
        "Room: roomAmt 0.6, tight -0.15",
    ],
    "35 Side Stick Click": [
        "Bright: clickTone 0.5, shellDamp -0.4",
        "Pitch: shellTune 0.3, bodyHz 0.2",
        "Body: bodyDecay 0.35",
        "Ring: shellDecay 0.5",
        "Wires: wireLevel 0.8, wireBuzz 0.4",
        "Smack: smack 1",
        "Drive: drive 0.5",
        "Room: roomAmt 0.82, tight -0.15",
    ],
    "36 Tight Stack Clap": [
        "Bright: wireTone 0.6",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Width: wireWidth 0.8",
        "Smack: smack 1",
        "Grit: drive 0.5, outputDb -0.05",
        "Tail: wireDecay 0.4",
        "Room: roomAmt 0.95, tight -0.15",
    ],
    "37 Dirty Neuro Clap": [
        "Bright: wireTone 0.6",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Clean: drive -0.5",
        "Body: bodyDecay 0.5",
        "Thin: bodyLevel -0.8",
        "Tail: wireDecay 0.35",
        "Room: roomAmt 0.86, tight -0.15",
    ],
    "38 Finger Snap": [
        "Bright: clickTone 0.5, wireTone 0.5",
        "Width: wireWidth 0.8",
        "Snap: tight 0.4",
        "Smack: smack 1",
        "Thump: bodyLevel 1, bodyDecay 0.4",
        "Grit: drive 0.5, outputDb -0.05",
        "Tail: wireDecay 0.4",
        "Room: roomAmt 0.6, tight -0.15",
    ],
    "39 Hand Slap": [
        "Bright: shellDamp -1, scoopAmt 1",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Body: bodyDecay 0.3",
        "Skin: shellDecay 0.45",
        "Smack: smack 1",
        "Warm: drive 0.5",
        "Room: roomAmt 0.85, tight -0.15",
    ],
    "40 Thick Body Clap": [
        "Bright: wireTone 0.6",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Smack: smack 1",
        "Boom: bodyDecay 0.45",
        "Grit: drive 0.5, outputDb -0.05",
        "Tail: wireDecay 0.35",
        "Room: roomAmt 0.8, tight -0.15",
    ],
    "41 Ride Bell Ping": [
        "Dark: wireTone -0.6",
        "Pitch: shellTune 0.2",
        "Ring: shellDecay 0.4",
        "Choke: tight 0.45",
        "Metal: metal 1",
        "Wash: wireLevel 0.6",
        "Drive: drive 0.35, outputDb -0.05",
        "Room: roomAmt 0.7, tight -0.15",
    ],
    "42 Tuned Plate Ping": [
        "Bright: shellDamp -0.5, clickAmt 0.6",
        "Pitch: shellTune 0.3, bodyHz 0.3",
        "Ring: shellDecay 0.5",
        "Choke: tight 0.45",
        "Metal: metal 1",
        "Edge: strikePos 1",
        "Thin: bodyLevel -0.6",
        "Room: roomAmt 0.65, tight -0.15",
    ],
    "43 Scrap Metal Clang": [
        "Bright: wireTone 0.5, shellDamp -0.3",
        "Pitch: shellTune 0.3, bodyHz 0.25",
        "Ring: shellDecay 0.5",
        "Choke: tight 0.45",
        "Metal: metal 1",
        "Smack: smack 1",
        "Grit: drive 0.6, outputDb -0.05",
        "Room: roomAmt 0.76, tight -0.15",
    ],
    "44 Dark Bell Toll": [
        "Bright: shellDamp -0.6",
        "Pitch: shellTune 0.3, bodyHz 0.3",
        "Ring: shellDecay 0.25",
        "Choke: tight 0.45",
        "Metal: metal 1",
        "Thin: bodyLevel -0.5",
        "Drive: drive 0.3, outputDb -0.1",
        "Room: roomAmt 0.5, tight -0.15",
    ],
    "45 Neuro Metal Stab": [
        "Bright: wireTone 0.5, shellDamp -0.3",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Ring: shellDecay 0.5",
        "Clean: drive -0.5",
        "Thin: bodyLevel -0.8",
        "Smack: smack 1",
        "Room: roomAmt 0.9, tight -0.15",
    ],
    "46 High Rack Tom": [
        "Bright: shellDamp -1, scoopAmt 0.8",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Drop: pitchDrop 0.5, pitchTime 0.6",
        "Skin: shellDecay 0.4",
        "Smack: smack 1",
        "Buzz: wireLevel 0.8",
        "Boom: tight -0.4",
        "Room: roomAmt 0.75, tight -0.15",
    ],
    "47 Sine Drop Tom": [
        "Bright: bodyFm 0.5",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Drop: pitchDrop 0.4, pitchTime 0.5",
        "Snap: tight 0.4",
        "Skin: shellLevel 0.8",
        "Drive: drive 0.6",
        "Boom: tight -0.4",
        "Room: roomAmt 0.8, tight -0.15",
    ],
    "48 Driven Fill Tom": [
        "Dark: wireTone -0.6",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Drop: pitchDrop 0.5, pitchTime 0.6",
        "Clean: drive -0.5",
        "Wires: wireLevel 0.8",
        "Boom: tight -0.4",
        "Room: roomAmt 0.86, tight -0.15",
    ],
    "49 Low Hand Drum": [
        "Bright: shellDamp -1",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Slap: smack 1",
        "Skin: shellDecay 0.45",
        "Warm: drive 0.5",
        "Boom: tight -0.4",
        "Room: roomAmt 0.8, tight -0.15",
    ],
    "50 Tight Closed Hat": [
        "Dark: wireTone -0.6",
        "Open: wireDecay 0.5",
        "Choke: tight 0.4",
        "Smack: smack 1",
        "Clean: drive -0.5",
        "Tick: wireLevel -0.8",
        "Width: wireWidth 0.8",
        "Room: roomAmt 0.95, tight -0.15",
    ],
    "51 Open Trash Hat": [
        "Dark: wireTone -0.6",
        "Choke: tight 0.5",
        "Tail: wireDecay 0.4, shellDecay 0.3",
        "Clank: wireLevel -0.8",
        "Trash: wireBuzz 0.8",
        "Grit: drive 0.4, outputDb -0.1",
        "Smack: smack 1",
        "Room: roomAmt 0.9, tight -0.15",
    ],
    "52 Grain Shaker": [
        "Dark: wireTone -0.5",
        "Tail: wireDecay 0.5",
        "Snap: tight 0.4",
        "Grain: wireBuzz 1",
        "Smack: smack 1",
        "Width: wireWidth 0.8",
        "Grit: drive 0.4",
        "Room: roomAmt 0.88, tight -0.3",
    ],
    "53 Rising Pitch Zap": [
        "Bright: wireLevel 0.6, wireTone 0.5",
        "Pitch: bodyHz 0.2, shellTune 0.25",
        "Snap: tight 0.4",
        "Ring: shellDecay 0.5",
        "Metal: metal 1",
        "Smack: smack 1",
        "Tail: tight -0.4",
        "Room: roomAmt 0.75, tight -0.15",
    ],
    "54 Wood Block Knock": [
        "Bright: shellDamp -0.8",
        "Pitch: shellTune 0.2, bodyHz 0.1",
        "Snap: tight 0.4",
        "Ring: shellDecay 0.5",
        "Knock: bodyLevel 1",
        "Stretch: shellStretch 0.6",
        "Drive: drive 0.4",
        "Room: roomAmt 0.85, tight -0.15",
    ],
    "55 Stutter Blip": [
        "Metal: metal 1",
        "Pitch: bodyHz 0.25, shellTune 0.25",
        "Snap: tight 0.4",
        "Punch: punch 1",
        "Smack: smack 1",
        "Drive: drive 0.5",
        "Tail: tight -0.4",
        "Room: roomAmt 0.85, tight -0.15",
    ],
}


@functools.lru_cache(maxsize=None)
def destinations():
    """Every key a route may name, the continuous parameters of params.h's table that are not kept out of reach, with
    how a route moves it: {key: (min, max, default, scale, reach)}, scale "octaves", "wrap" or "linear" and reach in
    octaves, degrees or the parameter's units (hba::core::modReachOf)."""
    text = re.sub(r"\s+", " ", re.sub(r"//[^\n]*", "", PARAMS_H.read_text()))
    table = text[text.index("kParams{{"):]
    out = {}
    for m in re.finditer(r"detail::(amount|ranged)\(", table):
        if "unrouted(" in table[max(0, m.start() - 24):m.start()]:
            continue
        depth, end = 1, m.end()
        while depth:
            depth += {"(": 1, ")": -1}.get(table[end], 0)
            end += 1
        args = [a.strip() for a in table[m.end():end - 1].split(",")]
        key = args[1].strip('"')
        if m.group(1) == "amount":  # (id, key, name, def, timing, group[, min, max]): a percentage
            lo, hi = (num(args[6]), num(args[7])) if len(args) > 7 else (0.0, 1.0)
            out[key] = (lo, hi, num(args[3]), "linear", (hi - lo) / 2)
        else:  # (id, key, name, min, max, def, unit, skew, timing, group[, reach])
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
            out.append(f"macro {k} ({name}): every route reaches the end of its range by {flat:.0%} of the travel, "
                       "so the rest does nothing")
    if not preset["modMatrix"] or preset["modMatrix"][0] != VELOCITY_FORCE:
        out.append("slot 0 is not the default Velocity -> Force route")
    return out


if __name__ == "__main__":
    sys.exit(main(PRESETS, rewritten, slots=SLOTS, free=FREE, table=TABLE, problems=problems, dests=destinations()))
