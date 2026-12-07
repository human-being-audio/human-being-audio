#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""The eight macros of every factory preset, written for that groove.

Cutline's macros move how the grid plays, not what is drawn in it: Density (which layers sound: 0% Core,
50% Core and Groove, 100% everything), Swing, Dynamics, Velocity, Gate, Shift (the whole pattern earlier or
later), Strum (the MIDI Slicer's chords), and the two Motion modulators (core/include/cl/modulation.h). TABLE
below holds them, keyed by preset file name: one line per macro, "Name: destination amount, destination
amount", where a destination is a parameter key from core/include/cl/params.h and each amount is the route's
depth at full travel (-1..+1; how far that moves the destination is its reach there: 1.0 of Density, Swing,
Dynamics, Velocity and Gate, 25 ms of Shift, 45 ms of Strum). An amount may be followed by a response from
RESPONSES, the shape the route reads its source through.

A macro can also open a Motion modulator. MOTION sets one up for a preset ("Shape | Length [| Feel]: its own
routes"), with its depth at 0 so it sends nothing, and the macro routes to that modulator's depth: turning
the macro up fades the movement in. This is how a macro builds (a Ramp up over 8 bars: sparse to busy across
the phrase), trades a busy bar for a bare one, chops beats 2 and 4 bare, bounces or swells the
velocity, or loosens the timing (Steps: a fixed nudge and weight per eighth, the same every bar, like a
player's hand). The modulators' own routes only ever see their source at 0 at rest, so a response on one of
them must send 0 at its middle.

A loose convention so a player finds their way around any preset fast:

  1         the main move: Density up (Busy, Ghosts, Shaker...: what the Detail layer brings in), or on the
            MIDI Slicer the stab length or the strum
  2..7      what suits that groove: Density down, a build or a fill, a trade, swing, accents, a looser hand
  8         the feel: laid back with Shift

Every macro rests at 0 and every route only adds to what the preset already plays, so each preset plays
exactly as built until a macro is turned up. The macros' routes and the modulators' take at most 13 of the
matrix's 16 slots, so the player always has three free. Each macro was measured across its travel with the
hba-preset-macros skill's audit (cutline-render, 8 bars at 172 BPM: the audition kit, a held chord for the
MIDI Slicer): it audibly changes what plays all the way up without pushing the level more than 3 dB past the
preset's own. Timing moves can measure weaker than they sound: UK Garage's Straight (its offbeat sixteenths
18 ms earlier at 172 BPM) passes the ear but not the audit, and the Clip Re-Slicer replays what the player
plays, which the render's held chord (beat 1 of two bars) cannot show, so only its Shift moves measure. Gate
moves only the MIDI note lengths of a drum preset (the audition kit's drums are one-shots), so no drum preset
uses it.

tools/build_presets.py writes the presets through with_macros(), so rebuilding them keeps these macros.

Usage: tools/assign_macros.py [--check | --rewrite]   (from products/cutline)
  --check     the presets carry exactly the table's macros, eight named and routed, leaving 3 slots free,
              written byte for byte as the rewrite writes them
  --rewrite   write the table's macros into the presets
"""

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
PARAMS_H = ROOT / "core" / "include" / "cl" / "params.h"
SLOTS = 16  # the matrix
FREE = 3  # slots every factory preset leaves for the player
MACROS = 8
NAME = re.compile(r"[A-Z][a-z]{0,8}$")  # one word, title case, at most nine letters

# What a route may move: the matrix's destinations (params.h: every parameter with a modulation scale).
DESTS = ["density", "swing", "dynamics", "velocity", "gateLen", "shiftMs", "strumMs"] + [
    f"motion{m}{f}" for m in (1, 2) for f in ("Speed", "Phase", "Swing", "Depth")
]

# What a route reads its source through: [x, y, tension, segment] points, x the source's position (a Motion
# modulator's -1..1 spread over 0..1), y what it sends.
RESPONSES = {
    "slow": [[0, 0, 0, "line"], [0.4, 0.15, 0, "line"], [1, 1, 0, "line"]],  # a little early, most of it late
}

# The Motion modulators' settings, as params.h names their choices.
SHAPES = ("Sine", "Triangle", "Ramp up", "Ramp down", "Square", "Steps", "Custom")
LENGTHS = ("32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32")
FEELS = ("Straight", "Dotted", "Triplet")

# Preset file name -> its eight macros, "Name: destination amount [response], ...".
TABLE = {
    # Drum & Bass
    "rollers": [
        "Rolling: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "neuro": [
        "Busy: density 0.5",
        "Bare: density -0.5",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.2",
        "Tight: dynamics -0.5, shiftMs -0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Drag: shiftMs 1",
    ],
    "jump-up": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Swagger: swing 0.4, shiftMs 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "liquid": [
        "Hats: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.4",
        "Lazy: shiftMs 1",
    ],
    "techstep": [
        "Busy: density 0.5",
        "Bare: density -0.5",
        "Build: motion1Depth 1",
        "Call: motion2Depth 1",
        "Shuffle: swing 0.5",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Drag: shiftMs 1",
    ],
    # Halftime
    "halftime": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    # Jungle
    "jungle-break": [
        "Ghosts: density 0.5 slow",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Call: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "funk-break": [
        "Ghosts: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    # Breaks
    "breaks": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    # Club
    "ukg": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Straight: swing -0.41",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "afro": [
        "Shaker: density 0.5, swing 0.4",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Swagger: swing 0.3, shiftMs 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "footwork": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Call: motion2Depth 1",
        "Shuffle: swing 0.5",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    # Bass Music
    "bass-140": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    # Strike Body: one voice per instance
    "strike-body-neuro-snare": [
        "Ghosts: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.5",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "strike-body-jungle-ghosts": [
        "Ghosts: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.5",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "strike-body-kick-engine": [
        "Kicks: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "strike-body-metallic-poly": [
        "Busy: density 0.5",
        "Bare: density -0.5",
        "Build: motion1Depth 1",
        "Call: motion2Depth 1",
        "Shuffle: swing 0.4",
        "Tight: dynamics -0.5, shiftMs -0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Lazy: shiftMs 0.8",
    ],
    # MIDI Slicer
    "slicer-ukg-chord-stabs": [
        "Long: gateLen 0.5",
        "Chop: gateLen -0.3",
        "Straight: swing -0.41",
        "Shuffle: swing 0.45",
        "Swell: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
    "slicer-liquid-strum": [
        "Strum: strumMs 0.5",
        "Block: strumMs -0.45",
        "Pluck: gateLen -0.5",
        "Long: gateLen 0.26",
        "Swell: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
    "slicer-break-arp": [
        "Long: gateLen 0.5",
        "Chop: gateLen -0.35",
        "Shuffle: swing 0.5",
        "Bounce: motion1Depth 1",
        "Swell: motion2Depth 1",
        "Flatten: dynamics -0.5",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
    "slicer-neuro-bass-stab": [
        "Long: gateLen 0.45",
        "Stab: gateLen -0.4",
        "Strum: strumMs 0.6",
        "Shuffle: swing 0.5",
        "Hand: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
    "slicer-live-clip-mangler": [
        "Shuffle: swing 0.55",
        "Straight: swing -0.23",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
        "Hand: motion1Depth 1",
        "Sway: motion2Depth 1",
        "Swagger: swing 0.4, shiftMs 0.5",
        "Rush: shiftMs -0.4, swing -0.23",
    ],
    # Drum & Bass
    "steppers": [
        "Busy: density 0.5",
        "Bare: density -0.5",
        "Build: motion1Depth 1",
        "Stutter: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "skip-step": [
        "Ghosts: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Trade: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "rim-roller": [
        "Hats: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "tom-roller": [
        "Toms: density 0.5",
        "Strip: density -0.5",
        "Wave: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "ride-roller": [
        "Ghosts: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Swell: motion2Depth 1",
        "Shuffle: swing 0.6, density 0.3 slow",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "shuffler": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Lope: swing 0.5",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "stutter": [
        "Busy: density 0.5",
        "Bare: density -0.5",
        "Call: motion1Depth 1",
        "Stutter: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Tight: dynamics -0.5, shiftMs -0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Drag: shiftMs 1",
    ],
    "deep-roller": [
        "Hats: density 0.5",
        "Strip: density -0.5",
        "Fall: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.6, density 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "neurofunk": [
        "Busy: density 0.5",
        "Bare: density -0.5",
        "Build: motion1Depth 1",
        "Cross: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Drag: shiftMs 1",
    ],
    "darkstep": [
        "Busy: density 0.5",
        "Bare: density -0.5",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.6, density 0.2",
        "Tight: dynamics -0.5, shiftMs -0.3",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "bounce": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Swagger: swing 0.4, shiftMs 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "clockwork": [
        "Busy: density 0.5",
        "Bare: density -0.5",
        "Build: motion1Depth 1",
        "Cross: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    # Halftime
    "half-step": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Trade: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "halftime-swing": [
        "Ghosts: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Sway: motion2Depth 1",
        "Lope: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "halftime-dub": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Wave: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    # Jungle
    "chopped-break": [
        "Ghosts: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.25",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "ragga": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Trade: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Swagger: swing 0.4, shiftMs 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "drumfunk": [
        "Ghosts: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Sway: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "hardstep": [
        "Busy: density 0.5",
        "Bare: density -0.5",
        "Build: motion1Depth 1",
        "Call: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Drag: shiftMs 1",
    ],
    "darkside": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Fall: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    # Breaks
    "nu-skool-breaks": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "broken-beat": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Lope: swing 0.4, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    # Club
    "speed-garage": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Swell: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "rolling-techno": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Triplets: motion2Depth 1",
        "Shuffle: swing 0.45",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    # Bass Music
    "grime": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Stutter: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "riddim": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    # MIDI Slicer
    "slicer-steppers-bass": [
        "Long: gateLen 0.45",
        "Stab: gateLen -0.4",
        "Strum: strumMs 1",
        "Push: shiftMs -0.6",
        "Hand: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
    "slicer-half-step-chops": [
        "Long: gateLen 0.5",
        "Chop: gateLen -0.25",
        "Shuffle: swing 0.6",
        "Swell: motion1Depth 1",
        "Cross: motion2Depth 1",
        "Flatten: dynamics -0.5",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
}

# Preset file name -> its Motion modulators, {modulator: "Shape | Length [| Feel]: destination amount
# [response], ..."}. Each is set up at depth 0; a macro in TABLE opens it.
BUILD = "Ramp up | 8 bars: density 0.5"  # sparse to busy across eight bars
CALL = "Square | 2 bars: density 0.5"  # a busy bar, then a bare one
CHOP = "Square | 1/2: density 0.5"  # beats 1 and 3 busy, 2 and 4 bare
HAND = "Steps | 1 bar: shiftMs 0.5, velocity 0.15"  # each eighth of the bar its own nudge and weight
BOUNCE = "Square | 1/4: velocity 0.3"  # the first eighth of every beat leans in, the second sits back
SWELL = "Ramp up | 1 bar: velocity 0.3"  # every bar grows from soft to loud
BUILD_FULL = "Ramp up | 8 bars: density 0.8"  # the same build, reaching every Detail step by its end
STUTTER = "Square | 1/4: density 0.5"  # the first eighth of every beat busy, the second bare
TRADE = "Square | 1 bar: density 0.5"  # the first half of every bar busy, the second bare
WAVE = "Triangle | 2 bars: density 0.5"  # busy and bare in a slow tide across two bars
FALL = "Ramp down | 4 bars: density 0.5"  # busy to bare across four bars
CROSS = "Square | 1/4 | Dotted: velocity 0.4"  # three sixteenths accented, three soft: a dotted pulse across the beat
TRIPLETS = "Square | 1/8 | Triplet: velocity 0.4"  # accents in triplet time against the straight grid
SWAY = "Sine | 1 bar: shiftMs 0.6"  # the bar leans early, then late
MOTION = {
    "rollers": {1: "Ramp up | 8 bars: density 0.6", 2: HAND},
    "neuro": {1: "Ramp up | 8 bars: density 0.6", 2: CHOP},
    "jump-up": {1: BUILD, 2: "Square | 1/4: velocity 0.45"},
    "liquid": {1: BUILD, 2: HAND},
    "techstep": {1: BUILD, 2: CALL},
    "halftime": {1: BUILD, 2: HAND},
    "jungle-break": {1: BUILD, 2: CALL},
    "funk-break": {1: BUILD, 2: CHOP},
    "breaks": {1: BUILD, 2: HAND},
    "ukg": {1: "Ramp up | 8 bars: density 0.8", 2: HAND},
    "afro": {1: BUILD, 2: BOUNCE},
    "footwork": {1: BUILD, 2: CALL},
    "bass-140": {1: BUILD, 2: CHOP},
    "strike-body-neuro-snare": {1: BUILD, 2: HAND},
    "strike-body-jungle-ghosts": {1: BUILD, 2: HAND},
    "strike-body-kick-engine": {1: BUILD, 2: CHOP},
    "strike-body-metallic-poly": {1: BUILD, 2: CALL},
    "slicer-ukg-chord-stabs": {1: SWELL, 2: HAND},
    "slicer-liquid-strum": {1: SWELL, 2: HAND},
    "slicer-break-arp": {1: BOUNCE, 2: SWELL},
    "slicer-neuro-bass-stab": {1: HAND, 2: BOUNCE},
    "slicer-live-clip-mangler": {1: "Steps | 1 bar: shiftMs 0.4", 2: "Sine | 2 bars: shiftMs 0.8"},
    "steppers": {1: BUILD, 2: STUTTER},
    "skip-step": {1: BUILD_FULL, 2: TRADE},
    "rim-roller": {1: BUILD, 2: HAND},
    "tom-roller": {1: "Triangle | 2 bars: density 0.8", 2: "Square | 1/4: velocity 0.45"},
    "ride-roller": {1: BUILD, 2: SWELL},
    "shuffler": {1: BUILD_FULL, 2: HAND},
    "stutter": {1: CALL, 2: STUTTER},
    "deep-roller": {1: "Ramp down | 8 bars: density 0.8", 2: HAND},
    "neurofunk": {1: BUILD_FULL, 2: CROSS},
    "darkstep": {1: BUILD_FULL, 2: CHOP},
    "bounce": {1: BUILD_FULL, 2: "Square | 1/4: velocity 0.45"},
    "clockwork": {1: BUILD_FULL, 2: CROSS},
    "half-step": {1: BUILD, 2: TRADE},
    "halftime-swing": {1: BUILD_FULL, 2: SWAY},
    "halftime-dub": {1: WAVE, 2: HAND},
    "chopped-break": {1: BUILD_FULL, 2: CHOP},
    "ragga": {1: TRADE, 2: BOUNCE},
    "drumfunk": {1: BUILD, 2: SWAY},
    "hardstep": {1: BUILD, 2: CALL},
    "darkside": {1: FALL, 2: CHOP},
    "nu-skool-breaks": {1: BUILD_FULL, 2: BOUNCE},
    "broken-beat": {1: BUILD, 2: HAND},
    "speed-garage": {1: BUILD_FULL, 2: SWELL},
    "rolling-techno": {1: BUILD, 2: TRIPLETS},
    "grime": {1: BUILD_FULL, 2: STUTTER},
    "riddim": {1: BUILD_FULL, 2: CHOP},
    "slicer-steppers-bass": {1: HAND, 2: BOUNCE},
    "slicer-half-step-chops": {1: SWELL, 2: CROSS},
}

# The keys the table writes: a preset's own values for these are replaced by the table's.
MANAGED = re.compile(r"macro[1-8]|macroNames|modMatrix|motion[12](Shape|Length|Feel|Depth)")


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
    """'Shape | Length [| Feel]: routes' -> (settings, routes)."""
    head, _, routes = text.partition(":")
    fields = [f.strip() for f in head.split("|")]
    settings = {"shape": fields[0], "length": fields[1], "feel": fields[2] if len(fields) > 2 else "Straight"}
    return settings, parse_routes(routes)


def entry(source, dest, amount, response):
    out = {"source": source, "dest": dest, "amount": amount}
    if response:
        out["map"] = RESPONSES[response]
    return out


def build(preset, lines, motions=None):
    """The preset with these macros: its own values, each modulator set up at depth 0, the macros' names, then
    each macro's routes in turn with a modulator's own routes after the macro that opens it, and the bank last
    (the order serialisePreset writes). The macros themselves rest at 0, their default, so are not written."""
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

    out = {k: v for k, v in preset.items() if k != "bank" and not MANAGED.fullmatch(k)}
    for m in sorted(parsed):
        settings = parsed[m][0]
        out[f"motion{m}Shape"] = settings["shape"]
        out[f"motion{m}Length"] = settings["length"]
        if settings["feel"] != "Straight":
            out[f"motion{m}Feel"] = settings["feel"]
        out[f"motion{m}Depth"] = 0.0
    out["macroNames"] = [name for name, _ in macros]
    out["modMatrix"] = matrix
    if "bank" in preset:
        out["bank"] = preset["bank"]
    return out


def with_macros(slug, preset):
    """`preset` (a factory preset named `slug`) with its macros from the table."""
    if slug not in TABLE:
        raise SystemExit(f"{slug}: not in the macro table (tools/assign_macros.py)")
    return build(preset, TABLE[slug], MOTION.get(slug))


def dumps(preset):
    """A preset as the factory files hold it: the layout clang-format gives JSON."""
    return json.dumps(preset, indent=4, ensure_ascii=False) + "\n"


def problems(path, lines, motions):
    text = path.read_text()
    preset = json.loads(text)
    if len(lines) != MACROS:
        return [f"{len(lines)} macros, not {MACROS}"]
    out = []
    opened = set()
    routes_of = [(f"macro {k} ({name})", routes, 0.0) for k, (name, routes) in enumerate(map(parse, lines), 1)]
    for m, text_m in (motions or {}).items():
        settings, routes = parse_motion(text_m)
        routes_of.append((f"Motion {m}", routes, 0.5))  # a bipolar source at 0 sits at the middle of a map
        for key, choices in (("shape", SHAPES), ("length", LENGTHS), ("feel", FEELS)):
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
    for k in range(1, MACROS + 1):
        if float(preset.get(f"macro{k}", 0.0)) != 0.0:
            out.append(f"macro {k} does not rest at 0")
    built = build(preset, lines, motions)
    if len(built["modMatrix"]) > SLOTS - FREE:
        out.append(f"{len(built['modMatrix'])} routes: leaves fewer than {FREE} of the matrix's {SLOTS} slots free")
    if built != preset:
        out.append("macros differ from the table (run tools/assign_macros.py --rewrite)")
    elif dumps(built) != text:
        out.append("not written as the rewrite writes it (run tools/assign_macros.py --rewrite)")
    return out


def main():
    rewrite = "--rewrite" in sys.argv
    paths = {p.stem: p for p in sorted(PRESETS.glob("*.json"))}
    errors = [f"{stem}: no preset file" for stem in TABLE if stem not in paths]
    errors += [f"{stem}: not in the table" for stem in paths if stem not in TABLE]
    errors += [f"{stem}: Motion for a preset not in the table" for stem in MOTION if stem not in TABLE]
    params = PARAMS_H.read_text()
    for dest in DESTS:
        key = re.sub(r"motion[12]", 'motion" #n "', dest)
        if f'"{key}"' not in params:
            errors.append(f"destination {dest!r} is not in {PARAMS_H.relative_to(ROOT)}")
    for stem, path in paths.items():
        if stem not in TABLE:
            continue
        if rewrite:
            path.write_text(dumps(with_macros(stem, json.loads(path.read_text()))))
        errors += [f"{stem}: {p}" for p in problems(path, TABLE[stem], MOTION.get(stem))]
    if errors:
        raise SystemExit("\n".join(errors))
    print(f"{len(paths)} presets {'rewritten' if rewrite else 'checked'}: eight macros each, as the table has them")


if __name__ == "__main__":
    main()
