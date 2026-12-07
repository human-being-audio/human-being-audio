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

import argparse
import json
import math
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
PARAMS_H = ROOT / "core" / "include" / "sb" / "params.h"
SLOTS = 16  # the matrix (sb/modulation.h: kModSlotCount)
FREE = 3  # slots every factory preset leaves for the player
MACROS = 8
NAME = re.compile(r"[A-Z][a-z]{0,8}$")  # one word, title case, at most nine letters
# A macro is heard across its whole travel only if some route still moves when it is nearly all the way up.
PINNED = 0.98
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
    "02 Mefjus Steel Snap": [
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
    "13 Hyperpop SOPHIE Slap": [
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


def num(literal):
    """A C++ float literal, or simple arithmetic on them ("4.0f / 3.0f"), as a number."""
    text = re.sub(r"(?<=\d)f\b", "", literal)
    if not re.fullmatch(r"[-+*/0-9.() ]+", text):
        raise ValueError(f"not a number: {literal!r}")
    return float(eval(text))  # digits and arithmetic only, checked above


def pinned_at(spec, base, amount, response):
    """How far into the macro's travel a route drives its destination to the edge of its range (1 or more: never);
    the response read as straight lines between its points."""
    lo, hi, _, scale, reach = spec
    if scale == "wrap":
        return 2.0
    edge = hi if amount > 0 else lo
    domain = (lambda v: math.log2(max(v, 1e-9))) if scale == "octaves" else (lambda v: v)
    room = (domain(edge) - domain(min(max(base, lo), hi))) / (amount * reach)  # the send that reaches the edge
    if room <= 0:
        return 0.0
    for i in range(1001):
        t = i / 1000
        if (evaluate(RESPONSES[response], t) if response else t) >= room:
            return t
    return 2.0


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
    """Routes the preset carries for itself (Velocity -> Force in every factory preset; an envelope, the LFO or the
    random value in the few built on one): kept, ahead of the macros'."""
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
        known = [(dests[d], preset.get(d, dests[d][2]), a, r) for d, a, r in routes if d in dests and a]
        if known and max(pinned_at(*route) for route in known) < PINNED:
            out.append(f"macro {k} ({name}): every route reaches the end of its range by "
                       f"{max(pinned_at(*route) for route in known):.0%} of the travel, so the rest does nothing")
    for k in range(1, MACROS + 1):
        if float(preset.get(f"macro{k}", 0.0)) != 0.0:
            out.append(f"macro {k} does not rest at 0")
    matrix = preset.get("modMatrix", [])
    if not matrix or matrix[0] != VELOCITY_FORCE:
        out.append("slot 0 is not the default Velocity -> Force route")
    if len(matrix) > SLOTS - FREE:
        out.append(f"{len(matrix)} routes: leaves fewer than {FREE} of the matrix's {SLOTS} slots free")
    if preset.get("macroNames") != [parse(line)[0] for line in lines] or matrix != build(stem, preset)["modMatrix"]:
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
