#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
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

A loose convention so a player finds their way around any preset fast:

  1         the main move: Density up (Busy, Ghosts, Shaker...: what the Detail layer brings in), or on the
            MIDI Slicer the stab length or the strum
  2..7      what suits that groove: Density down, a build or a fill, a trade, swing, accents, a looser hand
  8         the feel: laid back with Shift

Every macro rests at 0 and every route only adds to what the preset already plays, so each preset plays
exactly as built until a macro is turned up. The macros' routes and the modulators' take at most 28 of the
matrix's 32 slots, so the player always has four free. Each macro was measured across its travel with the
hba-preset-macros skill's audit (cutline-render, 8 bars at 172 BPM: the audition kit, a held chord for the
MIDI Slicer): it audibly changes what plays all the way up without pushing the level more than 3 dB past the
preset's own. Timing moves can measure weaker than they sound: UK Garage's Straight (its offbeat sixteenths
18 ms earlier at 172 BPM) passes the ear but not the audit, and the Clip Re-Slicer replays what the player
plays, which the render's held chord (beat 1 of two bars) cannot show, so only its Shift moves measure. Gate
moves only the MIDI note lengths of a drum preset (the audition kit's drums are one-shots), so no drum preset
uses it.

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
from macros_lib import dumps as dumps, main, motion_matrix, motion_problems, parse, parse_routes  # noqa: E402  # standalone CLI bootstrap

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
        "Shuffle: swing 0.7 early, density 0.3 early",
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
        "Strip: density -0.5 early",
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
    # The genre bank: each plays its own kit, so a few macros move the kit too.
    "techno": [
        "Busy: density 0.5",
        "Boom: voice1Decay 0.6",
        "Rise: motion1Depth 1",
        "Triplets: motion2Depth 1",
        "Pump: busPump 1 early, voice5Level 0.3, voice5Decay 0.5",
        "Dark: busCutoff -0.55",
        "Drive: busDrive 0.6",
        "Lazy: shiftMs 0.8",
    ],
    "house": [
        "Busy: density 0.5",
        "Open: voice6Decay 1, voice5Decay 1",
        "Rise: motion1Depth 1",
        "Swell: motion2Depth 1",
        "Shuffle: swing 0.4, density 0.2",
        "Filter: busCutoff -0.6",
        "Pump: busPump 1 early, busGlue 0.4",
        "Lazy: shiftMs 0.8",
    ],
    "dubstep": [
        "Busy: density 0.5",
        "Strip: density -0.5",
        "Build: motion1Depth 1",
        "Stutter: motion2Depth 1",
        "Boom: voice1Decay 0.5, voice1Pitch -0.1",
        "Sizzle: voice5Decay 1, voice5ToneA 0.4, voice5Level 0.15",
        "Drive: busDrive 0.6",
        "Lazy: shiftMs 0.8",
    ],
    "trap": [
        "Rolls: density 0.5",
        "Strip: density -0.5, voice5Level -0.45",
        "Build: motion1Depth 1",
        "Bounce: motion2Depth 1",
        "Tune: voice1Pitch -0.25",
        "Boom: voice1Decay 0.4",
        "Rattle: voice5Decay 1, voice5ToneA 0.4",
        "Lazy: shiftMs 0.8",
    ],
    "drill": [
        "Busy: density 0.5",
        "Strip: density -0.5 early",
        "Rise: motion1Depth 1",
        "Call: motion2Depth 1 early",
        "Tune: voice1Pitch 0.25",
        "Shuffle: swing 0.4",
        "Soft: dynamics -0.5, velocity -0.15",
        "Lazy: shiftMs 0.8",
    ],
    "electro": [
        "Busy: density 0.5",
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
    return build(preset, TABLE[slug], MOTION.get(slug))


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
