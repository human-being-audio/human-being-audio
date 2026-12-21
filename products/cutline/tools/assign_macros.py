#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""The eight macros of every factory preset, written for that groove.

Cutline's macros move how the grid plays, not what is drawn in it: Density (which layers sound: 0% Core,
50% Core and Groove, 100% everything), Swing, Dynamics, Velocity, Gate, Shift (the whole pattern earlier or
later), Strum (the MIDI Slicer's chords), and the two Motion modulators (core/include/cl/modulation.h). The
genre presets play kits of their own (tools/build_presets.py), so a few of their macros move the kit: its bus
(Cutoff in octaves, Drive, Pump) or a lane's voice (Pitch and Decay in octaves, Sweep in semitones). TABLE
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

The first macro is the signature of the beat. The eighth holds its timing or space. Motion and kit
controls in between follow the preset. Four of the 32 matrix slots stay free for the player.
The mod wheel opens the lead Motion lane where WHEEL names a preset. That lane rests at zero,
so the depth added by the wheel and by a macro shares the same range.

tools/build_presets.py writes the presets through with_macros(), so rebuilding them keeps these macros.

Usage: tools/assign_macros.py [--check | --rewrite]   (from products/cutline)
  --check     the presets carry exactly the table's macros, eight named and routed, leaving 4 slots free,
              written byte for byte as the rewrite writes them
  --rewrite   write the table's macros into the presets
"""

import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import dumps as dumps
from macros_lib import main, motion_matrix, motion_problems, parse, parse_routes, route

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
PARAMS_H = ROOT / "core" / "include" / "cl" / "params.h"
SLOTS = 32  # the matrix: kModSlotCount
FREE = 4  # slots every factory preset leaves for the player

# What a route may move: the matrix's destinations (params.h: every parameter with a modulation scale).
DESTS = (
    ["density", "swing", "dynamics", "velocity", "gateLen", "shiftMs", "strumMs"]
    + [f"motion{m}{f}" for m in (1, 2) for f in ("Speed", "Phase", "Swing", "Depth")]
    + ["busCutoff", "busResonance", "busDrive", "busGlue", "busPump", "eqLowHz", "eqLowDb", "eqHighHz", "eqHighDb"]
    + [
        f"voice{n}{f}"
        for n in range(1, 9)
        for f in ("Pitch", "Decay", "Level", "Character", "ToneA", "ToneB", "Sweep", "SweepTime", "Pan")
    ]
)

# What a route reads its source through: [x, y, tension, segment] points, x the source's position (a Motion
# modulator's -1..1 spread over 0..1), y what it sends.
RESPONSES = {
    "slow": [[0, 0, 0, "line"], [0.4, 0.15, 0, "line"], [1, 1, 0, "line"]],  # a little early, most of it late
    "early": [[0, 0, 0, "line"], [0.5, 0.78, 0, "line"], [1, 1, 0, "line"]],  # most of it in the first half
}

# The Motion modulators' settings, as params.h names their choices.
SHAPES = ("Sine", "Triangle", "Ramp up", "Ramp down", "Square", "Steps", "Custom")
LENGTHS = ("32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32")
FEELS = ("Straight", "Dotted", "Triplet")

# Preset file name -> its eight macros, "Name: destination amount [response], ...".
TABLE = {
    # Drum & Bass
    "rollers": [
        "Rolling: density 0.5, voice5Decay 0.56 slow, voice2Pitch 0.15",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "neuro": [
        "Snarl: density 0.5, voice2ToneA 0.34, voice1Character 0.3 slow",
        "Bare: density -0.5",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.2",
        "Tight: dynamics -0.5, shiftMs -0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Drag: shiftMs 1",
    ],
    "jump-up": [
        "Leap: density 0.5, voice1Pitch 0.24, voice1Decay -0.25 slow",
        "Strip: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Bounce: motion2Depth 1, voice1Sweep 0.28, voice2Pitch 0.23 slow",
        "Swagger: swing 0.4, shiftMs 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "liquid": [
        "Rain: density 0.5, voice5Pan -0.65, voice5Character -0.28 slow",
        "Strip: density -0.5, busCutoff -0.55 slow",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.4",
        "Lazy: shiftMs 1",
    ],
    "techstep": [
        "Piston: density 0.5, voice1SweepTime 0.46, voice2Decay -0.4 slow",
        "Bare: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Call: motion2Depth 1",
        "Shuffle: swing 0.5",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Drag: shiftMs 1",
    ],
    # Halftime
    "halftime": [
        "Lurch: density 0.5, voice1Pitch -0.17, voice2Pan 0.42 slow",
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
        "Ghosts: density 0.5 slow, voice3Level 0.21, voice3Pitch 0.42",
        "Strip: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Call: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "funk-break": [
        "Skitter: density 0.5, voice2Pan -0.25, voice5Pitch -0.3 slow",
        "Strip: density -0.5, busCutoff -0.55 slow",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    # Breaks
    "breaks": [
        "Breakout: density 0.5, voice2Character 0.23, voice1Sweep 0.27 slow",
        "Strip: density -0.5, busCutoff -0.55 slow",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    # Club
    "ukg": [
        "Strut: density 0.5, voice2Pitch 0.31, voice2ToneB 0.25 slow",
        "Strip: density -0.5, busCutoff -0.55 slow",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Straight: swing -0.41, shiftMs -0.43",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "afro": [
        "Shaker: density 0.5 slow, swing 0.4, voice5Pan 0.55",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Swagger: swing 0.3, shiftMs 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "footwork": [
        "Sprint: density 0.5, voice1Decay -0.58, voice5Decay -0.45 slow",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Call: motion2Depth 1",
        "Shuffle: swing 0.5, shiftMs 0.53",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    # Bass Music
    "bass-140": [
        "Recoil: density 0.5, voice1Sweep 0.27, voice1Decay -0.33 slow",
        "Strip: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.7 early, density 0.3 early",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    # Strike Body: one voice per instance
    "strike-body-neuro-snare": [
        "Whip: density 0.5, dynamics 0.28 slow, shiftMs -0.22",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.5",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "strike-body-jungle-ghosts": [
        "Rushes: density 0.5, swing 0.28, velocity -0.08 slow",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.5",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "strike-body-kick-engine": [
        "Volley: density 0.5, shiftMs -0.5, dynamics -0.32 slow, velocity -0.08",
        "Strip: density -0.5",
        "Build: motion1Depth 1, shiftMs -0.48 slow",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.4, shiftMs 0.53",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "strike-body-metallic-poly": [
        "Scatter: density 0.5, dynamics 0.38, swing 0.34 slow",
        "Bare: density -0.5",
        "Build: motion1Depth 1",
        "Call: motion2Depth 1",
        "Shuffle: swing 0.4, shiftMs 0.53",
        "Tight: dynamics -0.5, shiftMs -0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Lazy: shiftMs 0.8",
    ],
    # MIDI Slicer
    "slicer-ukg-chord-stabs": [
        "Sustain: gateLen 0.55, swing 0.2 slow",
        "Chop: gateLen -0.3",
        "Straight: swing -0.41",
        "Shuffle: swing 0.45",
        "Swell: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
    "slicer-liquid-strum": [
        "Fan: strumMs 0.5, gateLen -0.31 slow, velocity -0.08",
        "Block: strumMs -0.45",
        "Pluck: gateLen -0.5",
        "Long: gateLen 0.26",
        "Swell: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
    "slicer-break-arp": [
        "Ribbon: gateLen 0.49, dynamics -0.32 slow, velocity -0.09",
        "Chop: gateLen -0.35",
        "Shuffle: swing 0.5",
        "Bounce: motion1Depth 1, shiftMs 0.47",
        "Swell: motion2Depth 1",
        "Flatten: dynamics -0.5",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
    "slicer-neuro-bass-stab": [
        "Stomp: gateLen 0.43, strumMs 0.54 slow",
        "Stab: gateLen -0.4",
        "Strum: strumMs 0.6",
        "Shuffle: swing 0.5",
        "Hand: motion1Depth 1",
        "Bounce: motion2Depth 1, shiftMs 0.47",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
    "slicer-live-clip-mangler": [
        "Shuffle: swing 0.55, shiftMs 0.81 slow",
        "Straight: swing -0.23, shiftMs -0.66",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
        "Hand: motion1Depth 1, shiftMs -0.45",
        "Sway: motion2Depth 1, shiftMs 0.44",
        "Swagger: swing 0.4, shiftMs 0.5",
        "Rush: shiftMs -0.4, swing -0.23",
    ],
    # Drum & Bass
    "steppers": [
        "March: density 0.5, voice1Pitch -0.18, voice2Character -0.2 slow",
        "Bare: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Stutter: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "skip-step": [
        "Trip: density 0.5, voice1Sweep 0.31, swing 0.25 slow",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Trade: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "rim-roller": [
        "Rims: density 0.5, voice2Pitch 0.46, voice2Decay -0.41 slow",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "tom-roller": [
        "Toms: density 0.5, voice7Pitch -0.27, voice7Decay 0.38 slow",
        "Strip: density -0.5, voice1Decay -0.35 slow",
        "Wave: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "ride-roller": [
        "Ride: density 0.5, voice8Level 0.17, voice8Pitch -0.23 slow",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Swell: motion2Depth 1",
        "Shuffle: swing 0.6, density 0.3 slow",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "shuffler": [
        "Flurry: density 0.5, voice5Sweep 0.34, voice5Decay 0.4 slow",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Lope: swing 0.5",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "stutter": [
        "Ratchet: density 0.5, voice2Pitch 0.23, voice2ToneA 0.33 slow",
        "Bare: density -0.5",
        "Call: motion1Depth 1",
        "Stutter: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Tight: dynamics -0.5, shiftMs -0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Drag: shiftMs 1",
    ],
    "deep-roller": [
        "Deepen: density 0.5, voice5Pitch -0.47, voice1Pitch -0.14 slow",
        "Strip: density -0.5, busCutoff -0.55 slow",
        "Fall: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.6, density 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "neurofunk": [
        "Clench: density 0.5, voice1ToneA 0.24, voice1Decay -0.5 slow",
        "Bare: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Cross: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Drag: shiftMs 1",
    ],
    "darkstep": [
        "Crawler: density 0.5, voice2Character -0.37, voice2Pitch -0.15 slow",
        "Bare: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.6, density 0.2",
        "Tight: dynamics -0.5, shiftMs -0.3",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "bounce": [
        "Pogo: density 0.5, voice1Pitch 0.14, voice1Sweep 0.36 slow",
        "Strip: density -0.5 early, voice1Decay -0.35 slow",
        "Build: motion1Depth 1, voice1Sweep 0.28, voice2Pitch 0.23 slow",
        "Bounce: motion2Depth 1",
        "Swagger: swing 0.4, shiftMs 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "clockwork": [
        "Gears: density 0.5, voice5Pitch 0.32, voice2Pitch -0.19 slow",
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
        "Lumber: density 0.5, voice1Decay 0.3, voice1Pitch -0.15 slow, voice2Pan 0.37",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Trade: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "halftime-swing": [
        "Smoke: density 0.5, voice3Pan 0.7, voice2Decay 0.45 slow",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Sway: motion2Depth 1",
        "Lope: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "halftime-dub": [
        "Dub: density 0.5, voice2Pitch -0.22, voice2Decay 0.5 slow, voice2Pan 0.33",
        "Strip: density -0.5, busCutoff -0.55 slow",
        "Wave: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    # Jungle
    "chopped-break": [
        "Slice: density 0.5, voice2Decay -0.65, voice5Decay -0.45 slow",
        "Strip: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.25",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    "ragga": [
        "Rock: density 0.5, voice1Pitch 0.22, voice3Pan 0.6 slow",
        "Strip: density -0.5, voice1Decay -0.35 slow",
        "Trade: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Swagger: swing 0.4, shiftMs 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "drumfunk": [
        "Chatter: density 0.5, voice3Level 0.18, voice2Pitch -0.17 slow",
        "Strip: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Sway: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "hardstep": [
        "Assault: density 0.5, voice1Character 0.55, voice2Decay -0.54 slow",
        "Bare: density -0.5",
        "Build: motion1Depth 1",
        "Call: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Rush: shiftMs -0.5, density 0.2",
        "Drag: shiftMs 1",
    ],
    "darkside": [
        "Abyss: density 0.5, voice2Pitch -0.25, voice1SweepTime 0.38 slow",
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
        "Smash: density 0.5, voice2ToneB 0.25, voice2Pitch 0.29 slow, voice1ToneA 0.14",
        "Strip: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "broken-beat": [
        "Stumble: density 0.5, voice5Pitch 0.21, voice1Pitch -0.15 slow, swing 0.23",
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
        "Skip: density 0.5, voice1Decay -0.42, voice5Pan -0.75 slow",
        "Strip: density -0.5, busCutoff -0.55 slow",
        "Build: motion1Depth 1, voice1Sweep 0.28, voice2Pitch 0.23 slow",
        "Swell: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    "rolling-techno": [
        "Chug: density 0.5, voice1SweepTime 0.43, voice5Character -0.35 slow",
        "Strip: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Triplets: motion2Depth 1",
        "Shuffle: swing 0.45",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Lazy: shiftMs 0.8",
    ],
    # Bass Music
    "grime": [
        "Swerve: density 0.5, voice1ToneB -0.33, voice2Pitch 0.38 slow",
        "Strip: density -0.5, voice1Decay -0.35 slow",
        "Build: motion1Depth 1",
        "Stutter: motion2Depth 1",
        "Shuffle: swing 0.45, density 0.2",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    "riddim": [
        "Saw: density 0.5, voice1ToneA 0.33, voice1SweepTime 0.54 slow",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Chop: motion2Depth 1",
        "Shuffle: swing 0.5, density 0.3",
        "Soft: dynamics -0.5, velocity -0.15",
        "Push: shiftMs -0.6",
        "Drag: shiftMs 1",
    ],
    # The genre bank: each plays its own kit, so a few macros move the kit too.
    "techno": [
        "Pound: density 0.5, voice1Character 0.35, voice1Sweep 0.38 slow",
        "Boom: voice1Decay 0.46, voice1Pitch -0.15, voice1Level -0.07",
        "Rise: motion1Depth 1",
        "Triplets: motion2Depth 1",
        "Pump: busPump 1 early, voice5Level 0.3, voice5Decay 0.5, voice1Decay -0.35",
        "Dark: busCutoff -0.55",
        "Drive: busDrive 0.6",
        "Lazy: shiftMs 0.8",
    ],
    "house": [
        "Hiss: density 0.5, voice5ToneA 0.58, voice6Pan -0.64 slow",
        "Open: voice6Decay 1, voice5Decay 1",
        "Rise: motion1Depth 1",
        "Swell: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Filter: busCutoff -0.6",
        "Pump: busPump 1 early, busGlue 0.4",
        "Lazy: shiftMs 0.8",
    ],
    "dubstep": [
        "Growl: density 0.5, voice1ToneA 0.32, voice2Pitch -0.27 slow",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Stutter: motion2Depth 1, voice1Sweep 0.28, voice2Pitch 0.23 slow",
        "Boom: voice1Decay 0.5, voice1Pitch -0.1, voice1Level -0.07",
        "Sizzle: voice5Decay 1, voice5ToneA 0.4, voice5Level 0.15",
        "Drive: busDrive 0.6",
        "Lazy: shiftMs 0.8",
    ],
    "trap": [
        "Rolls: density 0.5, voice5Pitch -0.35, voice1Pitch 0.21 slow, voice5Pan 0.54",
        "Strip: density -0.5, voice5Level -0.45, busCutoff -0.55 slow",
        "Build: motion1Depth 1, voice1Sweep 0.28, voice2Pitch 0.23 slow",
        "Bounce: motion2Depth 1",
        "Tune: voice1Pitch -0.25",
        "Boom: voice1Decay 0.4",
        "Rattle: voice5Decay 1, voice5ToneA 0.4",
        "Lazy: shiftMs 0.8",
    ],
    "drill": [
        "Slide: density 0.5, voice1SweepTime 0.71, voice1Pitch -0.16 slow",
        "Strip: density -0.5 early, busCutoff -0.55 slow",
        "Rise: motion1Depth 1",
        "Call: motion2Depth 1 early",
        "Tune: voice1Pitch 0.25",
        "Shuffle: swing 0.4, shiftMs 0.53",
        "Soft: dynamics -0.5, velocity -0.15",
        "Lazy: shiftMs 0.8",
    ],
    "electro": [
        "Robot: density 0.5, voice2Sweep 0.45, voice2Pitch 0.25 slow",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Zap: voice1SweepTime 1, voice1Sweep 0.3",
        "Drive: busDrive 0.6",
        "Shuffle: swing 0.4, density 0.2",
        "Lazy: shiftMs 0.8",
    ],
    # MIDI Slicer
    "slicer-steppers-bass": [
        "Stagger: gateLen 0.44, strumMs 0.48, swing 0.31 slow",
        "Stab: gateLen -0.4",
        "Strum: strumMs 1",
        "Push: shiftMs -0.6",
        "Hand: motion1Depth 1",
        "Bounce: motion2Depth 1, shiftMs 0.47",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
    "slicer-half-step-chops": [
        "Spread: gateLen 0.53, shiftMs -0.55 slow",
        "Chop: gateLen -0.25",
        "Shuffle: swing 0.6",
        "Swell: motion1Depth 1",
        "Cross: motion2Depth 1, shiftMs 0.47",
        "Flatten: dynamics -0.5",
        "Soft: velocity -0.3",
        "Lazy: shiftMs 0.8",
    ],
    "pirate-reply": [
        "Raid: density 0.5, voice8Level 0.32, voice7Level -0.49 slow, voice8Pitch -0.25",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Surge: motion1Depth 1",
        "Tumble: motion2Depth 1",
        "Stalk: swing 0.36, voice1Pitch -0.21 slow",
        "Kick: voice1Pitch 0.25, voice1ToneA 0.23 slow",
        "Crack: voice2Pitch 0.33, voice2Decay -0.29 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Tunnel: busCutoff -0.88, busResonance 0.27 slow",
    ],
    "dogfight": [
        "Dogfight: voice7Pan 1, voice8Pan -1, voice1Sweep 0.55 slow, density 0.45",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Skips: motion1Depth 1, shiftMs -0.58",
        "Tilt: motion2Depth 1, voice1Pitch 0.21",
        "Rush: shiftMs -0.76, density 0.24 slow",
        "Boom: voice1Decay 0.46, voice1Pitch -0.14, voice1Level -0.06 slow",
        "Rim: voice2Pitch 0.47, voice2ToneA 0.26 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Velvet: busCutoff -0.61, voice2Decay 0.33 slow",
    ],
    "dub-siren": [
        "Beacon: voice7Pitch 0.5, voice7Decay 0.85, voice8Pitch 0.5 slow, density 0.42",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Corkscrew: motion1Depth 1, voice1SweepTime 0.51, voice1Pitch 0.12 slow",
        "Orbit: motion2Depth 1",
        "Drag: shiftMs 0.82, swing 0.3 slow",
        "Thud: voice1Sweep -0.33, voice1Decay -0.42 slow",
        "Thwack: voice2Sweep 0.43, voice2ToneA 0.31 slow, voice2Character -0.4, voice5Decay 0.68, voice5Pitch -0.46",
        "Tunnel: busCutoff -0.88, busResonance 0.27 slow",
    ],
    "crossfire": [
        "Trade: voice7Level -0.8, voice8Level 0.34, density 0.48, voice2Pitch 0.22 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Divide: motion1Depth 1",
        "Tide: motion2Depth 1, busCutoff -0.48",
        "Skid: swing 0.5, voice2Pitch 0.21 slow",
        "Bounce: voice1Pitch -0.19, voice1SweepTime 0.65 slow",
        "Crack: voice2Pitch 0.33, voice2Decay -0.29 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Space: voice5Pan -0.8, voice2Pan 0.58, voice8Decay 0.65 slow",
    ],
    "stolen-bell": [
        "Carillon: voice8Decay 0.94, voice7Decay 0.77, voice7Level 0.23, density 0.5 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Climb: motion1Depth 1",
        "Limbo: motion2Depth 1",
        "Sway: shiftMs 0.66, voice5Pan -0.63 slow",
        "Zap: voice1Sweep 0.41, voice1Decay -0.49 slow",
        "Drag: voice2Decay 0.68, voice2Pan 0.54, voice2Level -0.05 slow",
        "Depth: busPump 0.68, voice5Pitch -0.31 slow, voice1Decay -0.46",
    ],
    "pressure-drop": [
        "Duck: busPump 0.87, voice1Decay 0.25, voice2Decay -0.45 slow, voice8Pan 0.53",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Surge: motion1Depth 1",
        "Pace: motion2Depth 1",
        "Limp: swing 0.47, shiftMs -0.5 slow",
        "Dust: voice1Character 0.54, voice1Pitch 0.18 slow",
        "Shake: voice2ToneB -0.5, voice2Pitch 0.24 slow, voice2Character -0.4, voice5Decay 0.68, voice5Pitch -0.46",
        "Space: voice5Pan -0.8, voice2Pan 0.58, voice8Decay 0.65 slow",
    ],
    "steel-parrot": [
        "Mimic: voice8Pitch 0.21, voice7Pitch -0.21, voice8Level 0.26, density 0.5 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Divide: motion1Depth 1",
        "Tumble: motion2Depth 1",
        "Stalk: swing 0.36, voice1Pitch -0.21 slow",
        "Boom: voice1Decay 0.46, voice1Pitch -0.14, voice1Level -0.06 slow",
        "Rust: voice2Character -0.39, voice2Pitch -0.18 slow, voice2Pan 0.6, voice5Character -0.45, voice5Decay -0.55",
        "Wide: voice2Pan -0.6, voice5Pan 0.65, voice7Pan -0.48 slow",
    ],
    "rain-check": [
        "Drizzle: voice5Decay 0.8, voice5Character -0.35, voice5Pan 0.5 slow, density 0.46",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Skips: motion1Depth 1, shiftMs -0.58",
        "Orbit: motion2Depth 1",
        "Rush: shiftMs -0.76, density 0.24 slow",
        "Thud: voice1Sweep -0.33, voice1Decay -0.42 slow",
        "Drag: voice2Decay 0.68, voice2Pan 0.54, voice2Level -0.05 slow",
        "Shade: busCutoff -0.59, eqHighDb -0.38 slow",
    ],
    "switchyard": [
        "Furnace: voice1ToneA 0.35, busDrive 0.4 slow, voice1Decay -0.38, density 0.4",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Yawn: motion1Depth 1",
        "Pace: motion2Depth 1",
        "Drag: shiftMs 0.82, swing 0.3 slow",
        "Bounce: voice1Pitch -0.19, voice1SweepTime 0.65 slow",
        "Crack: voice2Pitch 0.33, voice2Decay -0.29 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Wide: voice2Pan -0.6, voice5Pan 0.65, voice7Pan -0.48 slow",
    ],
    "high-wire": [
        "Rope: voice7Character 0.81, voice8Character -0.62, voice7Pitch 0.5 slow, density 0.49",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Corkscrew: motion1Depth 1, voice1SweepTime 0.51, voice1Pitch 0.12 slow",
        "Limbo: motion2Depth 1",
        "Skid: swing 0.5, voice2Pitch 0.21 slow",
        "Zap: voice1Sweep 0.41, voice1Decay -0.49 slow",
        "Rim: voice2Pitch 0.47, voice2ToneA 0.26 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Tunnel: busCutoff -0.88, busResonance 0.27 slow",
    ],
    "cinderblock": [
        "Breach: voice1Pitch 0.27, voice1Decay -0.4, voice2Character 0.4 slow, density 0.5",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Surge: motion1Depth 1",
        "Tide: motion2Depth 1, busCutoff -0.48",
        "Sway: shiftMs 0.66, voice5Pan -0.63 slow",
        "Dust: voice1Character 0.54, voice1Pitch 0.18 slow",
        "Thwack: voice2Sweep 0.43, voice2ToneA 0.31 slow, voice2Character -0.4, voice5Decay 0.68, voice5Pitch -0.46",
        "Velvet: busCutoff -0.61, voice2Decay 0.33 slow",
    ],
    "copperhead": [
        "Rattle: voice5Pitch -0.34, voice8Level 0.25, voice8Decay -0.55 slow, density 0.48",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Climb: motion1Depth 1",
        "Tilt: motion2Depth 1, voice1Pitch 0.21",
        "Limp: swing 0.47, shiftMs -0.5 slow",
        "Kick: voice1Pitch 0.25, voice1ToneA 0.23 slow",
        "Crack: voice2Pitch 0.33, voice2Decay -0.29 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Tunnel: busCutoff -0.88, busResonance 0.27 slow",
    ],
    "last-train": [
        "Whistle: voice7Pitch 0.5, voice7Decay 0.52, voice7Level 0.34, density 0.5 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Corkscrew: motion1Depth 1, voice1SweepTime 0.51, voice1Pitch 0.12 slow",
        "Orbit: motion2Depth 1",
        "Stalk: swing 0.36, voice1Pitch -0.21 slow",
        "Thud: voice1Sweep -0.33, voice1Decay -0.42 slow",
        "Drag: voice2Decay 0.68, voice2Pan 0.54, voice2Level -0.05 slow",
        "Space: voice5Pan -0.8, voice2Pan 0.58, voice8Decay 0.65 slow",
    ],
    "brake-dust": [
        "Brake: voice5Pitch -0.7, busCutoff -0.62 slow, voice1SweepTime 0.62",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Climb: motion1Depth 1",
        "Tumble: motion2Depth 1",
        "Rush: shiftMs -0.76, density 0.24 slow",
        "Bounce: voice1Pitch -0.19, voice1SweepTime 0.65 slow",
        "Shake: voice2ToneB -0.5, voice2Pitch 0.24 slow, voice2Character -0.4, voice5Decay 0.68, voice5Pitch -0.46",
        "Depth: busPump 0.68, voice5Pitch -0.31 slow, voice1Decay -0.46",
    ],
    "wild-pitch": [
        "Slingshot: voice8Sweep 0.57, voice8SweepTime 0.96, voice8Level 0.25, density 0.5 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Skips: motion1Depth 1, shiftMs -0.58",
        "Tide: motion2Depth 1, busCutoff -0.48",
        "Drag: shiftMs 0.82, swing 0.3 slow",
        "Zap: voice1Sweep 0.41, voice1Decay -0.49 slow",
        "Rust: voice2Character -0.39, voice2Pitch -0.18 slow, voice2Pan 0.6, voice5Character -0.45, voice5Decay -0.55",
        "Space: voice5Pan -0.8, voice2Pan 0.58, voice8Decay 0.65 slow",
    ],
    "siren-exit": [
        "Wail: voice7Pitch 0.5, voice7Sweep 0.36, voice7Level 0.25, density 0.4 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Surge: motion1Depth 1",
        "Tilt: motion2Depth 1, voice1Pitch 0.21",
        "Skid: swing 0.5, voice2Pitch 0.21 slow",
        "Dust: voice1Character 0.54, voice1Pitch 0.18 slow",
        "Drag: voice2Decay 0.68, voice2Pan 0.54, voice2Level -0.05 slow",
        "Wide: voice2Pan -0.6, voice5Pan 0.65, voice7Pan -0.48 slow",
    ],
    "trap-door": [
        "Latch: voice5Decay -0.65, voice5Level 0.32, voice5ToneA 0.55 slow, density 0.5",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Yawn: motion1Depth 1",
        "Pace: motion2Depth 1",
        "Sway: shiftMs 0.66, voice5Pan -0.63 slow",
        "Kick: voice1Pitch 0.25, voice1ToneA 0.23 slow",
        "Crack: voice2Pitch 0.33, voice2Decay -0.29 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Shade: busCutoff -0.59, eqHighDb -0.38 slow",
    ],
    "roundhouse": [
        "Spiral: voice8Pitch -0.5, voice8Pan -1, voice8Level 0.24, swing 0.41 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Divide: motion1Depth 1",
        "Limbo: motion2Depth 1",
        "Limp: swing 0.47, shiftMs -0.5 slow",
        "Boom: voice1Decay 0.46, voice1Pitch -0.14, voice1Level -0.06 slow",
        "Rim: voice2Pitch 0.47, voice2ToneA 0.26 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Wide: voice2Pan -0.6, voice5Pan 0.65, voice7Pan -0.48 slow",
    ],
    "splice-point": [
        "Edit: density 0.5, voice1Decay -0.6, voice2Decay -0.42 slow, voice3Level 0.25",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Skips: motion1Depth 1, shiftMs -0.58",
        "Tumble: motion2Depth 1",
        "Stalk: swing 0.36, voice1Pitch -0.21 slow",
        "Bounce: voice1Pitch -0.19, voice1SweepTime 0.65 slow",
        "Thwack: voice2Sweep 0.43, voice2ToneA 0.31 slow, voice2Character -0.4, voice5Decay 0.68, voice5Pitch -0.46",
        "Tunnel: busCutoff -0.88, busResonance 0.27 slow",
    ],
    "floor-tom-fall": [
        "Plunge: density 0.5, voice8Pitch -0.35, voice7Pitch -0.32, voice8Decay 0.79 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Surge: motion1Depth 1",
        "Orbit: motion2Depth 1",
        "Rush: shiftMs -0.76, density 0.24 slow",
        "Zap: voice1Sweep 0.41, voice1Decay -0.49 slow",
        "Crack: voice2Pitch 0.33, voice2Decay -0.29 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Velvet: busCutoff -0.61, voice2Decay 0.33 slow",
    ],
    "flashbulb": [
        "Strobe: density 0.48, voice5Decay 0.48, voice5Sweep 0.5, voice5Pan -0.55 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Climb: motion1Depth 1",
        "Limbo: motion2Depth 1",
        "Limp: swing 0.47, shiftMs -0.5 slow",
        "Dust: voice1Character 0.54, voice1Pitch 0.18 slow",
        "Drag: voice2Decay 0.68, voice2Pan 0.54, voice2Level -0.05 slow",
        "Tunnel: busCutoff -0.88, busResonance 0.27 slow",
    ],
    "razor-fade": [
        "Choke: voice7Decay -0.65, voice7Level 0.21, busCutoff -0.8 slow, voice2Decay -0.65",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Corkscrew: motion1Depth 1, voice1SweepTime 0.51, voice1Pitch 0.12 slow",
        "Tide: motion2Depth 1, busCutoff -0.48",
        "Skid: swing 0.5, voice2Pitch 0.21 slow",
        "Kick: voice1Pitch 0.25, voice1ToneA 0.23 slow",
        "Shake: voice2ToneB -0.5, voice2Pitch 0.24 slow, voice2Character -0.4, voice5Decay 0.68, voice5Pitch -0.46",
        "Space: voice5Pan -0.8, voice2Pan 0.58, voice8Decay 0.65 slow",
    ],
    "torque-wrench": [
        "Rev: voice1Pitch 0.32, voice1SweepTime 0.85, voice1Decay -0.56 slow, voice7Pan -0.5",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Skips: motion1Depth 1, shiftMs -0.58",
        "Pace: motion2Depth 1",
        "Sway: shiftMs 0.66, voice5Pan -0.63 slow",
        "Boom: voice1Decay 0.46, voice1Pitch -0.14, voice1Level -0.06 slow",
        "Rust: voice2Character -0.39, voice2Pitch -0.18 slow, voice2Pan 0.6, voice5Character -0.45, voice5Decay -0.55",
        "Depth: busPump 0.68, voice5Pitch -0.31 slow, voice1Decay -0.46",
    ],
    "hot-mic": [
        "Feedback: voice8Pitch 0.48, voice8Level 0.28, voice8Character 0.14, density 0.45 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Divide: motion1Depth 1",
        "Tilt: motion2Depth 1, voice1Pitch 0.21",
        "Limp: swing 0.47, shiftMs -0.5 slow",
        "Thud: voice1Sweep -0.33, voice1Decay -0.42 slow",
        "Drag: voice2Decay 0.68, voice2Pan 0.54, voice2Level -0.05 slow",
        "Space: voice5Pan -0.8, voice2Pan 0.58, voice8Decay 0.65 slow",
    ],
    "no-witness": [
        "Disappear: density -0.46, voice5Decay -0.54, voice2Character -0.23 slow",
        "Reveal: density 0.5, voice8Level 0.25 slow",
        "Yawn: motion1Depth 1",
        "Tide: motion2Depth 1, busCutoff -0.48",
        "Stalk: swing 0.36, voice1Pitch -0.21 slow",
        "Zap: voice1Sweep 0.41, voice1Decay -0.49 slow",
        "Crack: voice2Pitch 0.33, voice2Decay -0.29 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Wide: voice2Pan -0.6, voice5Pan 0.65, voice7Pan -0.48 slow",
    ],
    "cardboard-crown": [
        "Hollow: voice1Sweep -0.31, eqLowDb -0.48, voice2ToneA -0.36 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Climb: motion1Depth 1",
        "Orbit: motion2Depth 1",
        "Rush: shiftMs -0.76, density 0.24 slow",
        "Dust: voice1Character 0.54, voice1Pitch 0.18 slow",
        "Rim: voice2Pitch 0.47, voice2ToneA 0.26 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Shade: busCutoff -0.59, eqHighDb -0.38 slow",
    ],
    "bare-wire": [
        "Spark: voice7Pitch 0.5, voice7Level 0.34, voice5Pitch 0.31 slow, density 0.47",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Skips: motion1Depth 1, shiftMs -0.58",
        "Tumble: motion2Depth 1",
        "Drag: shiftMs 0.82, swing 0.3 slow",
        "Kick: voice1Pitch 0.25, voice1ToneA 0.23 slow",
        "Thwack: voice2Sweep 0.43, voice2ToneA 0.31 slow, voice2Character -0.4, voice5Decay 0.68, voice5Pitch -0.46",
        "Wide: voice2Pan -0.6, voice5Pan 0.65, voice7Pan -0.48 slow",
    ],
    "cold-storage": [
        "Frost: voice2Pitch 0.39, voice2Decay 0.5, voice2ToneA -0.24 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Divide: motion1Depth 1",
        "Pace: motion2Depth 1",
        "Skid: swing 0.5, voice2Pitch 0.21 slow",
        "Boom: voice1Decay 0.46, voice1Pitch -0.14, voice1Level -0.06 slow",
        "Crack: voice2Pitch 0.33, voice2Decay -0.29 slow, voice2Character -0.4, voice5Character -0.45, voice5Decay -0.55",
        "Tunnel: busCutoff -0.88, busResonance 0.27 slow",
    ],
    "three-lamps": [
        "Chime: voice7Character 0.74, voice8Decay 0.65, density 0.5 slow, voice8Level 0.24",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Corkscrew: motion1Depth 1, voice1SweepTime 0.51, voice1Pitch 0.12 slow",
        "Limbo: motion2Depth 1",
        "Sway: shiftMs 0.66, voice5Pan -0.63 slow",
        "Thud: voice1Sweep -0.33, voice1Decay -0.42 slow",
        "Drag: voice2Decay 0.68, voice2Pan 0.54, voice2Level -0.05 slow",
        "Velvet: busCutoff -0.61, voice2Decay 0.33 slow",
    ],
    "tin-roof": [
        "Dents: voice2Sweep 0.42, voice2SweepTime 0.95, voice7Pitch -0.5 slow, swing 0.33",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Climb: motion1Depth 1",
        "Orbit: motion2Depth 1",
        "Limp: swing 0.47, shiftMs -0.5 slow",
        "Bounce: voice1Pitch -0.19, voice1SweepTime 0.65 slow",
        "Shake: voice2ToneB -0.5, voice2Pitch 0.24 slow, voice2Character -0.4, voice5Decay 0.68, voice5Pitch -0.46",
        "Tunnel: busCutoff -0.88, busResonance 0.27 slow",
    ],
    "moth-wing": [
        "Flutter: voice5Pan -0.8, voice5Decay 0.48, density 0.5, voice8Pan 0.42 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Surge: motion1Depth 1",
        "Tilt: motion2Depth 1, voice1Pitch 0.21",
        "Stalk: swing 0.36, voice1Pitch -0.21 slow",
        "Dust: voice1Character 0.54, voice1Pitch 0.18 slow",
        "Rust: voice2Character -0.39, voice2Pitch -0.18 slow, voice2Pan 0.6, voice5Character -0.45, voice5Decay -0.55",
        "Space: voice5Pan -0.8, voice2Pan 0.58, voice8Decay 0.65 slow",
    ],
    "pocket-change": [
        "Pocket: swing 0.42, voice3Level 0.32, voice3Decay 0.6, density 0.42 slow",
        "Strip: density -0.5, voice5Level -0.22 slow",
        "Yawn: motion1Depth 1",
        "Tide: motion2Depth 1, busCutoff -0.48",
        "Rush: shiftMs -0.76, density 0.24 slow",
        "Kick: voice1Pitch 0.25, voice1ToneA 0.23 slow",
        "Drag: voice2Decay 0.68, voice2Pan 0.54, voice2Level -0.05 slow",
        "Depth: busPump 0.68, voice5Pitch -0.31 slow, voice1Decay -0.46",
    ],
    "slicer-ferry-horn": [
        "Foghorn: gateLen 0.43, strumMs 0.58 slow, density 0.5",
        "Chop: gateLen -0.41, swing 0.27 slow",
        "Wind: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.54, shiftMs 0.52 slow",
        "Kick: density -0.48, shiftMs -0.43 slow",
        "Velvet: velocity -0.34, gateLen 0.14 slow",
        "Lazy: shiftMs 0.76",
    ],
    "slicer-glass-shuffle": [
        "Sparks: gateLen 0.52, swing 0.3 slow, dynamics 0.23",
        "Pluck: gateLen -0.28, shiftMs -0.44 slow",
        "Gate: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Swerve: swing 0.42, gateLen -0.28 slow",
        "Accent: dynamics 0.5, shiftMs -0.47 slow",
        "Soft: velocity -0.29, dynamics -0.38 slow",
        "Lazy: shiftMs 0.76, gateLen 0.23 slow, swing 0.12",
    ],
    "slicer-sunken-keys": [
        "Swell: strumMs 0.39, gateLen -0.34 slow, shiftMs 0.36",
        "Chop: gateLen -0.41, swing 0.27 slow",
        "Flow: motion1Depth 1, shiftMs 0.45",
        "Hand: motion2Depth 1",
        "Trip: swing 0.47, dynamics 0.27, shiftMs -0.45 slow",
        "Sweep: strumMs 0.45, shiftMs -0.48",
        "Velvet: velocity -0.34, gateLen 0.14 slow",
        "Lazy: shiftMs 0.76",
    ],
    "slicer-signal-fires": [
        "Flare: gateLen -0.5, swing 0.39 slow, shiftMs -0.45",
        "Chop: gateLen -0.41, swing 0.27 slow",
        "Wind: motion1Depth 1",
        "Hand: motion2Depth 1",
        "Shuffle: swing 0.54, shiftMs 0.52 slow",
        "Accent: dynamics 0.5, shiftMs -0.47 slow",
        "Soft: velocity -0.29, dynamics -0.38 slow",
        "Lazy: shiftMs 0.76",
    ],
    "slicer-back-alley": [
        "Answer: strumMs 0.49, density -0.49 slow, gateLen 0.33, swing 0.29",
        "Pluck: gateLen -0.28, shiftMs -0.44 slow",
        "Gate: motion1Depth 1",
        "Breathe: motion2Depth 1",
        "Swerve: swing 0.42, gateLen -0.28 slow",
        "Kick: density 0.48, shiftMs -0.43 slow",
        "Velvet: velocity -0.34, gateLen 0.14 slow",
        "Lazy: shiftMs 0.76, gateLen 0.23 slow, swing 0.12",
    ],
    "slicer-horsepower": [
        "Gallop: swing 0.54, gateLen -0.39 slow, shiftMs 0.21, dynamics -0.3",
        "Chop: gateLen -0.41, swing 0.27 slow",
        "Flow: motion1Depth 1",
        "Breathe: motion2Depth 1",
        "Trip: swing 0.47, dynamics 0.27, shiftMs -0.45 slow",
        "Accent: dynamics 0.5, shiftMs -0.47 slow",
        "Soft: velocity -0.29, dynamics -0.38 slow",
        "Lazy: shiftMs 0.76, swing 0.12",
    ],
    "slicer-folding-fan": [
        "Cascade: strumMs 0.5, gateLen 0.33 slow, velocity -0.08, swing 0.27",
        "Chop: gateLen -0.41, swing 0.27 slow",
        "Wind: motion1Depth 1",
        "Breathe: motion2Depth 1",
        "Shuffle: swing 0.54, shiftMs 0.52 slow",
        "Block: strumMs -0.37, shiftMs 0.25",
        "Velvet: velocity -0.34, gateLen 0.14 slow",
        "Lazy: shiftMs 0.76",
    ],
    "slicer-bottle-rocket": [
        "Launch: gateLen 0.61, shiftMs -0.4 slow, dynamics 0.39",
        "Pluck: gateLen -0.28, shiftMs -0.44 slow",
        "Gate: motion1Depth 1",
        "Breathe: motion2Depth 1",
        "Swerve: swing 0.42, gateLen -0.28 slow",
        "Accent: dynamics 0.5, shiftMs -0.47 slow",
        "Soft: velocity -0.29, dynamics -0.38 slow",
        "Lazy: shiftMs 0.76, gateLen 0.23 slow, swing 0.12",
    ],
    "slicer-call-waiting": [
        "Pickup: shiftMs -0.84, swing 0.31 slow, gateLen 0.27, velocity -0.08",
        "Chop: gateLen -0.41, swing 0.27 slow",
        "Flow: motion1Depth 1",
        "Fade: motion2Depth 1",
        "Trip: swing 0.47, dynamics 0.27, shiftMs -0.45 slow",
        "Accent: dynamics 0.5, shiftMs -0.47 slow",
        "Velvet: velocity -0.34, gateLen 0.14 slow",
        "Lazy: shiftMs 0.76",
    ],
    "slicer-curtain-call": [
        "Bow: strumMs -0.45, gateLen -0.4 slow, shiftMs -0.38, dynamics -0.32",
        "Open: gateLen 0.34, swing 0.29 slow",
        "Wind: motion1Depth 1",
        "Fade: motion2Depth 1",
        "Shuffle: swing 0.54, shiftMs 0.52 slow",
        "Sweep: strumMs 0.45, shiftMs -0.48",
        "Soft: velocity -0.29, dynamics -0.38 slow",
        "Lazy: shiftMs 0.76",
    ],
    "slicer-clock-tower": [
        "Chimes: gateLen -0.62, dynamics 0.44, swing 0.34 slow, velocity -0.08",
        "Chop: gateLen -0.41, swing 0.27 slow",
        "Gate: motion1Depth 1",
        "Fade: motion2Depth 1",
        "Swerve: swing 0.42, gateLen -0.28 slow, velocity -0.14",
        "Accent: dynamics 0.5, shiftMs -0.47 slow",
        "Velvet: velocity -0.34, gateLen 0.14 slow",
        "Lazy: shiftMs 0.76, gateLen 0.23 slow, swing 0.12",
    ],
    "slicer-bass-courier": [
        "Courier: density 0.5, gateLen 0.51, shiftMs 0.48 slow",
        "Pluck: gateLen -0.28, shiftMs -0.44 slow",
        "Flow: motion1Depth 1",
        "Fade: motion2Depth 1",
        "Trip: swing 0.47, dynamics 0.27, shiftMs -0.45 slow",
        "Sweep: strumMs 0.45, shiftMs -0.48",
        "Soft: velocity -0.29, dynamics -0.38 slow",
        "Lazy: shiftMs 0.76",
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
RISE = "Ramp up | 8 bars: busCutoff 0.5, density 0.4"  # the kit's filter opens from dark across eight bars, busier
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
    "techno": {1: RISE, 2: TRIPLETS},
    "house": {1: "Ramp up | 8 bars: busCutoff 0.5", 2: SWELL},
    "dubstep": {1: BUILD, 2: STUTTER},
    "trap": {1: BUILD_FULL, 2: BOUNCE},
    "drill": {1: RISE, 2: CALL},
    "electro": {1: BUILD_FULL, 2: BOUNCE},
    "pirate-reply": {
        1: "Ramp up | 1 bar: density 0.5, voice7Pitch 0.38",
        2: "Steps | 2 bars: voice7Pitch 0.52, voice8Pitch -0.5, shiftMs 0.48",
    },
    "dogfight": {
        1: "Steps | 1 bar: shiftMs 0.52, density 0.45",
        2: "Ramp down | 1 bar: voice5Pitch 0.48, voice2Pitch 0.21",
    },
    "dub-siren": {
        1: "Triangle | 2 bars: voice8Pitch 0.25, swing 0.53",
        2: "Sine | 1 bar: voice5Pan 0.8, voice7Pan -0.68, shiftMs 0.45",
    },
    "crossfire": {
        1: "Square | 2 bars: density 0.5, voice2Level 0.07",
        2: "Triangle | 1 bar: busCutoff 0.74, voice1Sweep 0.22",
    },
    "stolen-bell": {
        1: "Ramp up | 2 bars: voice1Pitch 0.24, density 0.45",
        2: "Steps | 1 bar: shiftMs 0.69, velocity 0.24",
    },
    "pressure-drop": {
        1: "Ramp up | 1 bar: density 0.5, voice7Pitch 0.38",
        2: "Square | 1/4: velocity 0.24, shiftMs 0.42",
    },
    "steel-parrot": {
        1: "Square | 2 bars: density 0.5, voice2Level 0.07",
        2: "Steps | 2 bars: voice7Pitch 0.52, voice8Pitch -0.5, shiftMs 0.48",
    },
    "rain-check": {
        1: "Steps | 1 bar: shiftMs 0.52, density 0.45",
        2: "Sine | 1 bar: voice5Pan 0.8, voice7Pan -0.68, shiftMs 0.45",
    },
    "switchyard": {1: "Sine | 1/2: voice2Decay 0.52, shiftMs 0.66", 2: "Square | 1/4: velocity 0.24, shiftMs 0.42"},
    "high-wire": {
        1: "Triangle | 2 bars: voice8Pitch 0.25, swing 0.53",
        2: "Steps | 1 bar: shiftMs 0.69, velocity 0.24",
    },
    "cinderblock": {
        1: "Ramp up | 1 bar: density 0.5, voice7Pitch 0.38",
        2: "Triangle | 1 bar: busCutoff 0.74, voice1Sweep 0.22",
    },
    "copperhead": {
        1: "Ramp up | 2 bars: voice1Pitch 0.24, density 0.45",
        2: "Ramp down | 1 bar: voice5Pitch 0.48, voice2Pitch 0.21",
    },
    "last-train": {
        1: "Triangle | 2 bars: voice8Pitch 0.25, swing 0.53",
        2: "Sine | 1 bar: voice5Pan 0.8, voice7Pan -0.68, shiftMs 0.45",
    },
    "brake-dust": {
        1: "Ramp up | 2 bars: voice1Pitch 0.24, density 0.45",
        2: "Steps | 2 bars: voice7Pitch 0.52, voice8Pitch -0.5, shiftMs 0.48",
    },
    "wild-pitch": {
        1: "Steps | 1 bar: shiftMs 0.52, density 0.45",
        2: "Triangle | 1 bar: busCutoff 0.74, voice1Sweep 0.22",
    },
    "siren-exit": {
        1: "Ramp up | 1 bar: density 0.5, voice7Pitch 0.38",
        2: "Ramp down | 1 bar: voice5Pitch 0.48, voice2Pitch 0.21",
    },
    "trap-door": {1: "Sine | 1/2: voice2Decay 0.52, shiftMs 0.66", 2: "Square | 1/4: velocity 0.24, shiftMs 0.42"},
    "roundhouse": {
        1: "Square | 2 bars: density 0.5, voice2Level 0.07",
        2: "Steps | 1 bar: shiftMs 0.69, velocity 0.24",
    },
    "splice-point": {
        1: "Steps | 1 bar: shiftMs 0.52, density 0.45",
        2: "Steps | 2 bars: voice7Pitch 0.52, voice8Pitch -0.5, shiftMs 0.48",
    },
    "floor-tom-fall": {
        1: "Ramp up | 1 bar: density 0.5, voice7Pitch 0.38",
        2: "Sine | 1 bar: voice5Pan 0.8, voice7Pan -0.68, shiftMs 0.45",
    },
    "flashbulb": {
        1: "Ramp up | 2 bars: voice1Pitch 0.24, density 0.45",
        2: "Steps | 1 bar: shiftMs 0.69, velocity 0.24",
    },
    "razor-fade": {
        1: "Triangle | 2 bars: voice8Pitch 0.25, swing 0.53",
        2: "Triangle | 1 bar: busCutoff 0.74, voice1Sweep 0.22",
    },
    "torque-wrench": {1: "Steps | 1 bar: shiftMs 0.52, density 0.45", 2: "Square | 1/4: velocity 0.24, shiftMs 0.42"},
    "hot-mic": {
        1: "Square | 2 bars: density 0.5, voice2Level 0.07",
        2: "Ramp down | 1 bar: voice5Pitch 0.48, voice2Pitch 0.21",
    },
    "no-witness": {
        1: "Sine | 1/2: voice2Decay 0.52, shiftMs 0.66",
        2: "Triangle | 1 bar: busCutoff 0.74, voice1Sweep 0.22",
    },
    "cardboard-crown": {
        1: "Ramp up | 2 bars: voice1Pitch 0.24, density 0.45",
        2: "Sine | 1 bar: voice5Pan 0.8, voice7Pan -0.68, shiftMs 0.45",
    },
    "bare-wire": {
        1: "Steps | 1 bar: shiftMs 0.52, density 0.45",
        2: "Steps | 2 bars: voice7Pitch 0.52, voice8Pitch -0.5, shiftMs 0.48",
    },
    "cold-storage": {
        1: "Square | 2 bars: density 0.5, voice2Level 0.07",
        2: "Square | 1/4: velocity 0.24, shiftMs 0.42",
    },
    "three-lamps": {
        1: "Triangle | 2 bars: voice8Pitch 0.25, swing 0.53",
        2: "Steps | 1 bar: shiftMs 0.69, velocity 0.24",
    },
    "tin-roof": {
        1: "Ramp up | 2 bars: voice1Pitch 0.24, density 0.45",
        2: "Sine | 1 bar: voice5Pan 0.8, voice7Pan -0.68, shiftMs 0.45",
    },
    "moth-wing": {
        1: "Ramp up | 1 bar: density 0.5, voice7Pitch 0.38",
        2: "Ramp down | 1 bar: voice5Pitch 0.48, voice2Pitch 0.21",
    },
    "pocket-change": {
        1: "Sine | 1/2: voice2Decay 0.52, shiftMs 0.66",
        2: "Triangle | 1 bar: busCutoff 0.74, voice1Sweep 0.22",
    },
    "slicer-ferry-horn": {
        1: "Ramp up | 1 bar: gateLen 0.49, shiftMs 0.42",
        2: "Steps | 1 bar: shiftMs 0.67, velocity 0.23",
    },
    "slicer-glass-shuffle": {
        1: "Square | 1/2: gateLen 0.43, swing 0.3",
        2: "Steps | 1 bar: shiftMs 0.67, velocity 0.23",
    },
    "slicer-sunken-keys": {
        1: "Triangle | 2 bars: shiftMs 0.62, gateLen 0.43",
        2: "Steps | 1 bar: shiftMs 0.67, velocity 0.23",
    },
    "slicer-signal-fires": {
        1: "Ramp up | 1 bar: gateLen 0.49, shiftMs 0.42",
        2: "Steps | 1 bar: shiftMs 0.67, velocity 0.23",
    },
    "slicer-back-alley": {1: "Square | 1/2: gateLen 0.43, swing 0.3", 2: "Sine | 1 bar: shiftMs 0.62, velocity 0.15"},
    "slicer-horsepower": {
        1: "Triangle | 2 bars: shiftMs 0.62, gateLen 0.43",
        2: "Sine | 1 bar: shiftMs 0.62, velocity 0.15",
    },
    "slicer-folding-fan": {
        1: "Ramp up | 1 bar: gateLen 0.49, shiftMs 0.42",
        2: "Sine | 1 bar: shiftMs 0.62, velocity 0.15",
    },
    "slicer-bottle-rocket": {
        1: "Square | 1/2: gateLen 0.43, swing 0.3",
        2: "Sine | 1 bar: shiftMs 0.62, velocity 0.15",
    },
    "slicer-call-waiting": {
        1: "Triangle | 2 bars: shiftMs 0.62, gateLen 0.43",
        2: "Ramp down | 2 bars: velocity 0.18, shiftMs 0.66",
    },
    "slicer-curtain-call": {
        1: "Ramp up | 1 bar: gateLen 0.49, shiftMs 0.42",
        2: "Ramp down | 2 bars: velocity 0.18, shiftMs 0.66",
    },
    "slicer-clock-tower": {
        1: "Square | 1/2: gateLen 0.43, swing 0.3",
        2: "Ramp down | 2 bars: velocity 0.18, shiftMs 0.66",
    },
    "slicer-bass-courier": {
        1: "Triangle | 2 bars: shiftMs 0.62, gateLen 0.43",
        2: "Ramp down | 2 bars: velocity 0.18, shiftMs 0.66",
    },
}

WHEEL = {
    "pirate-reply": 2,
    "dogfight": 1,
    "dub-siren": 1,
    "crossfire": 1,
    "stolen-bell": 2,
    "pressure-drop": 2,
    "steel-parrot": 2,
    "rain-check": 1,
    "switchyard": 2,
    "high-wire": 1,
    "cinderblock": 1,
    "copperhead": 1,
    "last-train": 2,
    "brake-dust": 2,
    "wild-pitch": 1,
    "siren-exit": 1,
    "trap-door": 1,
    "roundhouse": 2,
    "splice-point": 2,
    "floor-tom-fall": 1,
    "flashbulb": 2,
    "razor-fade": 2,
    "torque-wrench": 2,
    "hot-mic": 2,
    "no-witness": 1,
    "cardboard-crown": 2,
    "bare-wire": 2,
    "cold-storage": 2,
    "three-lamps": 2,
    "tin-roof": 1,
    "moth-wing": 2,
    "pocket-change": 1,
    "slicer-ferry-horn": 1,
    "slicer-glass-shuffle": 1,
    "slicer-sunken-keys": 2,
    "slicer-signal-fires": 2,
    "slicer-back-alley": 1,
    "slicer-horsepower": 2,
    "slicer-folding-fan": 2,
    "slicer-bottle-rocket": 1,
    "slicer-call-waiting": 2,
    "slicer-curtain-call": 1,
    "slicer-clock-tower": 2,
    "slicer-bass-courier": 1,
}


# The keys the table writes: a preset's own values for these are replaced by the table's.
MANAGED = re.compile(r"macro[1-8]|macroNames|modMatrix|motion[12](Shape|Length|Feel|Depth)")


def parse_motion(text):
    """'Shape | Length [| Feel]: routes' -> (settings, routes)."""
    head, _, routes = text.partition(":")
    fields = [f.strip() for f in head.split("|")]
    settings = {"shape": fields[0], "length": fields[1], "feel": fields[2] if len(fields) > 2 else "Straight"}
    return settings, parse_routes(routes)


def build(preset, lines, motions=None):
    """The preset with these macros: its own values, each modulator set up at depth 0, the macros' names, then
    each macro's routes in turn with a modulator's own routes after the macro that opens it, and the bank last
    (the order serialisePreset writes). The macros themselves rest at 0, their default, so are not written."""
    macros = [parse(line) for line in lines]
    parsed = {m: parse_motion(text) for m, text in (motions or {}).items()}
    matrix = motion_matrix(macros, {m: routes for m, (_, routes) in parsed.items()}, RESPONSES)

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
    out = build(preset, TABLE[slug], MOTION.get(slug))
    if slug in WHEEL:
        out["modMatrix"].append(route("Mod wheel", f"motion{WHEEL[slug]}Depth", 1.0))
    return out


def problems(stem, _):
    out = []
    parsed = {m: parse_motion(text) for m, text in MOTION.get(stem, {}).items()}
    for m, (settings, _) in parsed.items():
        for key, choices in (("shape", SHAPES), ("length", LENGTHS), ("feel", FEELS)):
            if settings[key] not in choices:
                out.append(f"Motion {m}: no {key} {settings[key]!r}")
    macros = [parse(line) for line in TABLE[stem]]
    return out + motion_problems(macros, {m: routes for m, (_, routes) in parsed.items()}, RESPONSES)


def unknown_destinations():
    """DESTS keys params.h does not declare; a Motion modulator's are built from "motion" #n "Suffix"."""
    params = PARAMS_H.read_text()
    keys = {dest: re.sub(r"(motion|voice)[1-8]", r'\1" #n "', dest) for dest in DESTS}
    return [dest for dest, key in keys.items() if f'"{key}"' not in params]


if __name__ == "__main__":
    errors = [f"{stem}: Motion for a preset not in the table" for stem in MOTION if stem not in TABLE]
    errors += [f"destination {dest!r} is not in {PARAMS_H.relative_to(ROOT)}" for dest in unknown_destinations()]
    sys.exit(
        main(
            PRESETS,
            with_macros,
            slots=SLOTS,
            free=FREE,
            table=TABLE,
            problems=problems,
            dests=DESTS,
            exact=True,
            errors=errors,
        )
    )
