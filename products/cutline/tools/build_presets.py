#!/usr/bin/env python3
"""Builds the factory presets from the factory patterns, and reports how busy every scene is.

Usage, from products/cutline:
    python3 tools/build_presets.py           # rewrite presets/ and print the density report
    python3 tools/build_presets.py --report  # print the report only

Every drum preset fills all four scenes from patterns/ (A main groove, B a variation, C a breakdown, D the
peak) and leaves Fill Off. The MIDI Slicer presets keep one scene. The manifest below is the only place
that says which pattern goes where; tests/core/FactoryPresetTests.cpp fails if presets/ and patterns/ drift
apart, so run this again whenever a pattern changes. Every preset is written with its eight macros from
tools/assign_macros.py (the table there is the only place that says what they do), so this and
`assign_macros.py --rewrite` write the same files.

The report prints note-ons per bar for every scene at
Density 0%, 50% and 100%, and flags scenes that are empty or busier than the factory targets.
"""

import argparse
import json
from pathlib import Path

from assign_macros import dumps, with_macros

ROOT = Path(__file__).resolve().parent.parent
PATTERNS = ROOT / "patterns"
PRESETS = ROOT / "presets"

DEFAULT_GATE = "x..x..x...x...x."

# The first bar of each style's slicer mask: accents are X, other stabs x. Keyed by the pattern in scene A.
SLICER_GATE = {
    "Jungle Break": "X..x..x...X...x.",
    "Funk Break": "X.....x...X...x.",
    "Neuro": "X..x...x..X.x...",
    "Halftime": "X.....x....X....",
    "UKG": "X..x..X...x...X.",
    "Footwork": "X..x..X...x.X...",
    "Electro": "X..x..X...X.x...",
    "Drill": "X.xx..X..x.X..x.",
    "Afro": "X..x..X...x.X...",
    "Trap": "X......x..X...x.",
    "Steppers": "X.......X.....x.",
    "Half-Step": "X..x..x...x..x..",
    "Pirate Reply": "X..x..x..X.x..x.",
    "Pressure Drop": "X..x.X.x..x..X..",
    "Dub Siren": "X.....x....X..x.",
    "Stolen Bell": "X.x..x.x.X..xx.x",
    "Crossfire": "X...x..x..x.X..x",
    "Switchyard": "X.xx..X..xx...x.",
    "Rain Check": "X..x....X..x.x..",
    "Steel Parrot": "X..xx.x.x.X..xx.",
    "Cinderblock": "X..x...xX.....x.",
    "Last Train": "X.x...x.X..x..x.",
    "Three Lamps": "X..x..x..X..x.x.",
    "Bare Wire": "X.x..x.X...x..X.",
    "Dogfight": "X..X.....xX..x..",
    "High Wire": "X.x..xX...Xx....",
    "Copperhead": "X..X......Xx.x..",
    "Brake Dust": "X..X......Xx.x..",
    "Wild Pitch": "X.....X..xXx.xx.",
    "Siren Exit": "X..........Xxx..",
    "Trap Door": "X..X..X....x.x..",
    "Roundhouse": "X...X...Xx.xX..x",
    "Splice Point": "X.....Xx.X...x..",
    "Floor Tom Fall": "X.....X..x.xx.x.",
    "Flashbulb": "X..X.x....Xx....",
    "Razor Fade": "X....xX....X.x..",
    "Torque Wrench": "X..xX...Xx..X...",
    "Hot Mic": "X.........Xx.Xx.",
    "No Witness": "X..x......Xx....",
    "Cardboard Crown": "X..xX...X..xX...",
    "Cold Storage": "X..x......xX....",
    "Tin Roof": "X..X......Xx.x..",
    "Moth Wing": "X..x......Xx....",
    "Pocket Change": "X.....Xx..x.....",
}

# The kits the drum presets play (core/include/cl/kit.h): each lane's voice, in kit::Field order (engine, pitch Hz,
# decay ms, level dB, character, tone A, tone B, sweep st, sweep ms, pan, filter), then the bus. Lanes: kick, snare,
# ghost, clap, closed hat, open hat, perc A, perc B. A kit's trim (dB, every voice) holds the bank at one loudness: each
# preset rendered at rest (cutline-render, 8 bars at 172 BPM) has its loudest 100 ms within 1 dB of the Drum & Bass
# kit's, the hba-preset-macros audit's measure of a bank's level.
FIELDS = ("Engine", "Pitch", "Decay", "Level", "Character", "ToneA", "ToneB", "Sweep", "SweepTime", "Pan", "Filter")
KITS = {
    "Techno": (
        [
            ("Oscillator", 47, 420, 0.0, 0.35, 0.06, 0.55, 30, 11, 0.0, False),
            ("Noise", 200, 210, -4.0, 0.7, 0.35, 0.6, 8, 8, 0.0, True),
            ("Noise", 230, 110, -12.0, 0.72, 0.25, 0.7, 4, 6, -0.12, True),
            ("Clap", 1150, 380, -3.0, 0.45, 0.62, 0.6, 0, 10, 0.0, True),
            ("Metal", 440, 45, -9.0, 0.8, 0.3, 0.5, 0, 10, 0.18, True),
            ("Metal", 440, 380, -12.0, 0.78, 0.32, 0.55, 0, 10, 0.2, True),
            ("Resonator", 310, 150, -10.0, 0.35, 0.65, 0.6, 3, 10, -0.25, True),
            ("Metal", 300, 1500, -17.0, 0.88, 0.72, 0.5, 0, 10, 0.3, True),
        ],
        {"busDrive": 0.25, "busGlue": 0.35, "eqLowHz": 60.0, "eqLowDb": 2.0, "eqHighHz": 9000.0, "eqHighDb": 1.5},
    ),
    "House": (
        [
            ("Oscillator", 52, 330, 0.0, 0.15, 0.04, 0.42, 24, 14, 0.0, False),
            ("Noise", 210, 190, -5.0, 0.62, 0.45, 0.55, 8, 9, 0.0, True),
            ("Resonator", 850, 60, -14.0, 0.6, 0.9, 0.85, 0, 10, 0.1, True),
            ("Clap", 1200, 420, -2.0, 0.52, 0.68, 0.75, 0, 10, 0.0, True),
            ("Metal", 460, 55, -9.0, 0.76, 0.32, 0.45, 0, 10, 0.2, True),
            ("Metal", 460, 320, -11.0, 0.74, 0.34, 0.5, 0, 10, 0.22, True),
            ("Resonator", 260, 260, -8.0, 0.08, 0.35, 0.3, 2, 15, -0.3, True),
            ("Noise", 6000, 90, -16.0, 0.92, 0.0, 0.4, 0, 10, 0.35, True),
        ],
        {"busDrive": 0.1, "busGlue": 0.3, "eqHighHz": 8000.0, "eqHighDb": 2.0},
    ),
    "Garage": (
        [
            ("Oscillator", 55, 270, 0.0, 0.2, 0.05, 0.5, 28, 9, 0.0, False),
            ("Noise", 230, 160, -4.0, 0.72, 0.35, 0.7, 10, 7, 0.0, True),
            ("Resonator", 900, 55, -12.0, 0.62, 0.92, 0.9, 0, 10, -0.1, True),
            ("Clap", 1350, 260, -3.0, 0.38, 0.5, 0.55, 0, 10, 0.05, True),
            ("Metal", 500, 35, -9.0, 0.82, 0.28, 0.55, 0, 10, 0.2, True),
            ("Metal", 500, 260, -12.0, 0.8, 0.3, 0.55, 0, 10, 0.22, True),
            ("Resonator", 400, 200, -10.0, 0.12, 0.4, 0.45, 4, 20, -0.25, True),
            ("Noise", 7000, 70, -17.0, 0.95, 0.0, 0.45, 0, 10, 0.3, True),
        ],
        {"busDrive": 0.15, "busGlue": 0.4, "eqLowHz": 70.0, "eqLowDb": 1.5},
    ),
    "Afro": (
        [
            ("Oscillator", 54, 300, 0.0, 0.08, 0.02, 0.3, 20, 16, 0.0, False),
            ("Noise", 220, 170, -6.0, 0.6, 0.5, 0.5, 6, 9, 0.0, True),
            ("Resonator", 520, 120, -12.0, 0.05, 0.6, 0.5, 2, 10, -0.2, True),
            ("Clap", 1250, 340, -4.0, 0.5, 0.6, 0.7, 0, 10, 0.0, True),
            ("Noise", 6500, 60, -14.0, 0.9, 0.0, 0.55, 0, 10, 0.25, True),
            ("Metal", 470, 300, -13.0, 0.75, 0.35, 0.5, 0, 10, 0.22, True),
            ("Resonator", 230, 300, -7.0, 0.04, 0.3, 0.25, 2, 15, -0.3, True),
            ("Resonator", 340, 240, -9.0, 0.06, 0.35, 0.3, 2, 15, 0.3, True),
        ],
        {"busDrive": 0.05, "busGlue": 0.3},
    ),
    "Drum & Bass": (
        [
            ("Oscillator", 50, 320, 0.0, 0.3, 0.06, 0.6, 36, 10, 0.0, False),
            ("Noise", 190, 250, -2.0, 0.66, 0.5, 0.7, 12, 9, 0.0, True),
            ("Noise", 220, 110, -10.0, 0.68, 0.3, 0.65, 5, 6, -0.15, True),
            ("Clap", 1300, 260, -4.0, 0.4, 0.55, 0.5, 0, 10, 0.05, True),
            ("Metal", 420, 40, -8.0, 0.75, 0.38, 0.45, 0, 10, 0.2, True),
            ("Metal", 420, 300, -12.0, 0.72, 0.38, 0.5, 0, 10, 0.22, True),
            ("Resonator", 150, 380, -8.0, 0.08, 0.3, 0.5, 5, 25, -0.3, True),
            ("Metal", 320, 1600, -18.0, 0.85, 0.7, 0.55, 0, 10, 0.3, True),
        ],
        {"busDrive": 0.3, "busGlue": 0.45, "eqHighHz": 9000.0, "eqHighDb": 2.0},
    ),
    "Neuro": (
        [
            ("Oscillator", 48, 280, 0.0, 0.45, 0.1, 0.7, 40, 8, 0.0, False),
            ("Noise", 180, 230, -2.0, 0.58, 0.55, 0.85, 16, 7, 0.0, True),
            ("Noise", 210, 90, -10.0, 0.6, 0.35, 0.8, 6, 5, -0.15, True),
            ("Clap", 1400, 220, -5.0, 0.3, 0.45, 0.4, 0, 10, 0.05, True),
            ("Metal", 520, 30, -9.0, 0.85, 0.25, 0.6, 0, 10, 0.2, True),
            ("Metal", 520, 260, -13.0, 0.82, 0.28, 0.6, 0, 10, 0.22, True),
            ("Resonator", 120, 300, -8.0, 0.25, 0.5, 0.7, 8, 20, -0.3, True),
            ("Metal", 280, 1200, -18.0, 0.9, 0.8, 0.6, 0, 10, 0.3, True),
        ],
        {"busDrive": 0.45, "busGlue": 0.5, "eqLowHz": 55.0, "eqLowDb": 1.5, "eqHighHz": 10000.0, "eqHighDb": 1.0},
    ),
    "Jungle": (
        [
            ("Oscillator", 58, 260, 0.0, 0.1, 0.04, 0.32, 18, 14, 0.0, False),
            ("Noise", 205, 300, -3.0, 0.55, 0.58, 0.55, 7, 12, 0.0, True),
            ("Noise", 240, 140, -9.0, 0.6, 0.45, 0.55, 4, 8, -0.15, True),
            ("Clap", 1150, 300, -6.0, 0.45, 0.5, 0.6, 0, 10, 0.05, True),
            ("Metal", 380, 70, -9.0, 0.62, 0.5, 0.6, 0, 10, 0.2, True),
            ("Metal", 380, 520, -13.0, 0.6, 0.5, 0.6, 0, 10, 0.22, True),
            ("Resonator", 180, 340, -9.0, 0.12, 0.35, 0.45, 4, 25, -0.3, True),
            ("Metal", 340, 1800, -19.0, 0.82, 0.65, 0.6, 0, 10, 0.3, True),
        ],
        {"busDrive": 0.35, "busGlue": 0.5, "eqLowHz": 80.0, "eqLowDb": 1.0, "eqHighHz": 9000.0, "eqHighDb": -2.0},
    ),
    "Halftime": (
        [
            ("Oscillator", 46, 480, 0.0, 0.35, 0.06, 0.5, 38, 13, 0.0, False),
            ("Noise", 180, 360, -2.0, 0.56, 0.55, 0.8, 14, 10, 0.0, True),
            ("Noise", 210, 130, -10.0, 0.6, 0.35, 0.7, 5, 6, -0.15, True),
            ("Clap", 1050, 460, -4.0, 0.55, 0.75, 0.8, 0, 10, 0.0, True),
            ("Metal", 410, 50, -9.0, 0.76, 0.36, 0.5, 0, 10, 0.2, True),
            ("Metal", 410, 420, -13.0, 0.74, 0.36, 0.55, 0, 10, 0.22, True),
            ("Resonator", 120, 420, -8.0, 0.15, 0.35, 0.55, 6, 25, -0.3, True),
            ("Metal", 280, 2200, -18.0, 0.9, 0.62, 0.65, 0, 10, 0.3, True),
        ],
        {"busDrive": 0.3, "busGlue": 0.5, "eqLowHz": 60.0, "eqLowDb": 2.0},
    ),
    "Dubstep": (
        [
            ("Oscillator", 44, 560, 0.0, 0.4, 0.08, 0.55, 40, 12, 0.0, False),
            ("Noise", 175, 400, -2.0, 0.6, 0.6, 0.9, 16, 9, 0.0, True),
            ("Noise", 205, 120, -11.0, 0.62, 0.4, 0.75, 6, 6, -0.15, True),
            ("Clap", 1000, 500, -4.0, 0.6, 0.8, 0.85, 0, 10, 0.0, True),
            ("Metal", 430, 45, -9.0, 0.8, 0.32, 0.55, 0, 10, 0.2, True),
            ("Metal", 430, 380, -13.0, 0.78, 0.34, 0.55, 0, 10, 0.22, True),
            ("Resonator", 110, 450, -8.0, 0.2, 0.4, 0.6, 7, 25, -0.3, True),
            ("Metal", 260, 2400, -17.0, 0.92, 0.6, 0.7, 0, 10, 0.3, True),
        ],
        {"busDrive": 0.35, "busGlue": 0.5, "eqLowHz": 55.0, "eqLowDb": 2.5},
    ),
    "Trap": (
        [
            ("Oscillator", 42, 1300, 0.0, 0.22, 0.0, 0.25, 14, 30, 0.0, False),
            ("Noise", 210, 200, -4.0, 0.76, 0.35, 0.75, 9, 7, 0.0, True),
            ("Noise", 260, 90, -12.0, 0.78, 0.25, 0.75, 4, 5, -0.15, True),
            ("Clap", 1500, 320, -3.0, 0.42, 0.55, 0.5, 0, 10, 0.0, True),
            ("Metal", 520, 30, -10.0, 0.86, 0.25, 0.55, 0, 10, 0.18, True),
            ("Metal", 520, 220, -13.0, 0.84, 0.28, 0.55, 0, 10, 0.2, True),
            ("Resonator", 700, 70, -11.0, 0.55, 0.9, 0.9, 0, 10, -0.25, True),
            ("Metal", 560, 260, -14.0, 0.2, 0.8, 0.1, 0, 10, 0.25, True),
        ],
        {"busDrive": 0.2, "busGlue": 0.3, "eqLowHz": 50.0, "eqLowDb": 3.0},
    ),
    "Breaks": (
        [
            ("Oscillator", 56, 300, 0.0, 0.25, 0.05, 0.45, 24, 11, 0.0, False),
            ("Noise", 200, 240, -3.0, 0.68, 0.45, 0.62, 9, 9, 0.0, True),
            ("Noise", 230, 120, -10.0, 0.68, 0.35, 0.62, 4, 6, -0.15, True),
            ("Clap", 1250, 300, -4.0, 0.42, 0.58, 0.55, 0, 10, 0.05, True),
            ("Metal", 450, 45, -9.0, 0.74, 0.38, 0.5, 0, 10, 0.2, True),
            ("Metal", 450, 340, -12.0, 0.72, 0.38, 0.55, 0, 10, 0.22, True),
            ("Resonator", 210, 300, -9.0, 0.1, 0.35, 0.45, 5, 25, -0.3, True),
            ("Metal", 330, 1500, -18.0, 0.84, 0.68, 0.55, 0, 10, 0.3, True),
        ],
        {"busDrive": 0.3, "busGlue": 0.45, "eqHighHz": 8000.0, "eqHighDb": 1.0},
    ),
    "Electro": (
        [
            ("Oscillator", 52, 380, 0.0, 0.55, 0.08, 0.65, 30, 8, 0.0, False),
            ("Noise", 195, 220, -3.0, 0.72, 0.4, 0.7, 10, 8, 0.0, True),
            ("Noise", 230, 100, -11.0, 0.72, 0.3, 0.7, 4, 6, -0.15, True),
            ("Clap", 1300, 300, -4.0, 0.42, 0.6, 0.6, 0, 10, 0.05, True),
            ("Metal", 480, 35, -10.0, 0.82, 0.28, 0.5, 0, 10, 0.2, True),
            ("Metal", 480, 300, -13.0, 0.8, 0.3, 0.5, 0, 10, 0.22, True),
            ("Oscillator", 180, 240, -9.0, 0.2, 0.25, 0.2, 18, 30, -0.3, True),
            ("Metal", 560, 240, -13.0, 0.18, 0.82, 0.1, 0, 10, 0.25, True),
        ],
        {"busDrive": 0.35, "busGlue": 0.4, "eqLowHz": 70.0, "eqLowDb": 1.5},
    ),
}
KIT_TRIM = {
    "Trap": -6.5,
    "Techno": -3.8,
    "Dubstep": -5.5,
    "Halftime": -3.8,
    "Electro": -2.5,
    "Garage": -1.4,
    "House": -0.4,
    "Neuro": 0.5,
    "Jungle": 0.8,
    "Breaks": 0.3,
}

# The kit each drum preset plays; Strike Body's presets keep the default kit (they drive Strike Body).
KIT_OF = {
    "rollers": "Drum & Bass",
    "neuro": "Neuro",
    "jump-up": "Drum & Bass",
    "liquid": "Drum & Bass",
    "techstep": "Neuro",
    "halftime": "Halftime",
    "jungle-break": "Jungle",
    "funk-break": "Jungle",
    "breaks": "Breaks",
    "ukg": "Garage",
    "afro": "Afro",
    "footwork": "Trap",
    "bass-140": "Dubstep",
    "steppers": "Neuro",
    "skip-step": "Drum & Bass",
    "rim-roller": "Drum & Bass",
    "tom-roller": "Drum & Bass",
    "ride-roller": "Drum & Bass",
    "shuffler": "Drum & Bass",
    "stutter": "Neuro",
    "deep-roller": "Drum & Bass",
    "neurofunk": "Neuro",
    "darkstep": "Neuro",
    "bounce": "Drum & Bass",
    "clockwork": "Neuro",
    "half-step": "Halftime",
    "halftime-swing": "Halftime",
    "halftime-dub": "Halftime",
    "chopped-break": "Jungle",
    "ragga": "Jungle",
    "drumfunk": "Jungle",
    "hardstep": "Jungle",
    "darkside": "Jungle",
    "nu-skool-breaks": "Breaks",
    "broken-beat": "Breaks",
    "speed-garage": "Garage",
    "rolling-techno": "Techno",
    "grime": "Dubstep",
    "riddim": "Dubstep",
    "techno": "Techno",
    "house": "House",
    "dubstep": "Dubstep",
    "trap": "Trap",
    "drill": "Trap",
    "electro": "Electro",
}


# The paired tuned voices that answer each other across the bar. Kit, snare Hz, left and right Hz, left material.
PAIRS = {
    "pirate-reply": ("Jungle", 208, 265, 391, 0.08),
    "dogfight": ("Neuro", 166, 124, 230, 0.73),
    "dub-siren": ("Halftime", 156, 392, 587, 0.62),
    "crossfire": ("Breaks", 199, 247, 370, 0.31),
    "stolen-bell": ("Drum & Bass", 240, 523, 784, 0.94),
    "pressure-drop": ("Garage", 235, 440, 554, 0.19),
    "steel-parrot": ("Electro", 195, 392, 494, 0.67),
    "rain-check": ("Jungle", 176, 349, 523, 0.25),
    "switchyard": ("Techno", 188, 185, 277, 0.48),
    "high-wire": ("Afro", 214, 196, 294, 0.11),
    "cinderblock": ("Dubstep", 162, 98, 147, 0.41),
    "copperhead": ("Trap", 243, 622, 466, 0.79),
    "last-train": ("Drum & Bass", 196, 233, 349, 0.24),
    "brake-dust": ("Neuro", 172, 146, 220, 0.47),
    "wild-pitch": ("Jungle", 225, 165, 247, 0.13),
    "siren-exit": ("Dubstep", 156, 370, 554, 0.57),
    "trap-door": ("Trap", 209, 880, 660, 0.88),
    "roundhouse": ("House", 237, 330, 494, 0.26),
    "splice-point": ("Breaks", 221, 293, 440, 0.08),
    "floor-tom-fall": ("Halftime", 161, 175, 116, 0.03),
    "flashbulb": ("Electro", 237, 554, 831, 0.85),
    "razor-fade": ("Garage", 242, 392, 588, 0.39),
    "torque-wrench": ("Techno", 180, 165, 247, 0.65),
    "hot-mic": ("Jungle", 224, 262, 392, 0.15),
    "no-witness": ("Halftime", 142, 110, 165, 0.02),
    "cardboard-crown": ("House", 189, 247, 370, 0.21),
    "bare-wire": ("Garage", 248, 784, 523, 0.92),
    "cold-storage": ("Neuro", 155, 174, 261, 0.58),
    "three-lamps": ("Afro", 207, 294, 440, 0.17),
    "tin-roof": ("Electro", 221, 698, 1046, 0.71),
    "moth-wing": ("Jungle", 201, 349, 466, 0.34),
    "pocket-change": ("Breaks", 198, 220, 330, 0.28),
}


def kit_params(name):
    voices, bus = KITS[name]
    trim = KIT_TRIM.get(name, 0.0)
    params = {}
    for lane, voice in enumerate(voices):
        for field, value in zip(FIELDS, voice):
            if field == "Level" and isinstance(value, (int, float)):
                value = round(value + trim, 2)
            params[f"voice{lane + 1}{field}"] = float(value) if isinstance(value, int) else value
    params.update(bus)
    return params


def paired_kit(slug):
    kit, snare, left, right, material = PAIRS[slug]
    params = kit_params(kit)
    params["voice2Pitch"] = float(snare)
    for lane, pitch, colour, pan, decay, level, strike, mallet in (
        (7, left, material, -0.34, 345.0, -5.0, 0.50, 0.65),
        (8, right, round(1 - material, 2), 0.34, 245.0, -6.0, 0.73, 0.78),
    ):
        voice = ("Resonator", float(pitch), decay, level, colour, strike, mallet, 0.0, 10.0, pan, True)
        for field, value in zip(FIELDS, voice):
            params[f"voice{lane}{field}"] = float(value) if isinstance(value, int) else value
    return params


# slug, name, category, parameters, scenes A (main), B (variation), C (breakdown), D (peak).
DRUM_PRESETS = [
    ("rollers", "Rollers", "Drum & Bass", {"swing": 0.1}, ["Roller", "Two-Step", "Halftime", "Roller Peak"]),
    ("neuro", "Neuro", "Drum & Bass", {}, ["Neuro", "Neuro Var", "Halftime Var", "Neuro Peak"]),
    ("jump-up", "Jump Up", "Drum & Bass", {}, ["Jump Up", "Dancefloor", "Halftime", "Jump Up Peak"]),
    ("liquid", "Liquid", "Drum & Bass", {"swing": 0.18}, ["Liquid", "Funk Break", "Minimal", "Roller Peak"]),
    ("techstep", "Techstep", "Drum & Bass", {}, ["Techstep", "Two-Step", "Minimal", "Neuro Peak"]),
    ("halftime", "Halftime", "Halftime", {"swing": 0.2}, ["Halftime", "Halftime Var", "Dubstep", "Neuro Peak"]),
    (
        "jungle-break",
        "Jungle Break",
        "Jungle",
        {"swing": 0.08},
        ["Jungle Break", "Jungle Break Var", "Jungle Dub", "Jungle Break Rinse"],
    ),
    (
        "funk-break",
        "Funk Break",
        "Jungle",
        {"swing": 0.12},
        ["Funk Break", "Funk Break Var", "Jungle Dub", "Jungle Break"],
    ),
    ("breaks", "Breaks", "Breaks", {"swing": 0.12}, ["Breaks", "Electro", "Minimal", "Jungle Break Var"]),
    ("ukg", "UK Garage", "Club", {"swing": 0.41}, ["UKG", "UKG Var", "Minimal", "House"]),
    ("afro", "Afro House", "Club", {"swing": 0.2}, ["Afro", "House", "Stepper", "Techno"]),
    ("footwork", "Footwork", "Club", {}, ["Footwork", "Footwork Var", "Dubstep", "Jungle Break Var"]),
    ("bass-140", "Bass 140", "Bass Music", {"swing": 0.1}, ["Dubstep", "Trap", "Stepper", "Drill"]),
    # Strike Body is one voice per instance: these patterns mute the lane that would retrigger the wrong drum.
    (
        "strike-body-neuro-snare",
        "Strike Body: Neuro Snare",
        "Strike Body",
        {"noteMap": "Strike Body"},
        ["SB Neuro Snare", "SB Neuro Snare Var", "SB Snare Halftime", "SB Snare Rush"],
    ),
    (
        "strike-body-jungle-ghosts",
        "Strike Body: Jungle Ghosts",
        "Strike Body",
        {"noteMap": "Strike Body", "swing": 0.08},
        ["SB Jungle Ghosts", "SB Jungle Ghosts Var", "SB Snare Halftime", "SB Snare Rush"],
    ),
    (
        "strike-body-kick-engine",
        "Strike Body: Kick Engine",
        "Strike Body",
        {"noteMap": "Strike Body"},
        ["SB Kick", "SB Kick Var", "SB Kick Halftime", "SB Kick Peak"],
    ),
    (
        "strike-body-metallic-poly",
        "Strike Body: Metallic Poly",
        "Strike Body",
        {"noteMap": "Strike Body"},
        ["SB Metal Poly", "SB Metal Poly Var", "SB Snare Halftime", "SB Metal Peak"],
    ),
    ("steppers", "Steppers", "Drum & Bass", {}, ["Steppers", "Steppers Var", "Halftime Var", "Neuro Peak"]),
    ("skip-step", "Skip Step", "Drum & Bass", {"swing": 0.22}, ["Skip Step", "Two-Step", "Minimal", "Roller Peak"]),
    ("rim-roller", "Rim Roller", "Drum & Bass", {"swing": 0.12}, ["Rim Roller", "Roller", "Jungle Dub", "Roller Peak"]),
    ("tom-roller", "Tom Roller", "Drum & Bass", {"swing": 0.1}, ["Tom Roller", "Techstep", "Minimal", "Neuro Peak"]),
    ("ride-roller", "Ride Roller", "Drum & Bass", {"swing": 0.15}, ["Ride Roller", "Liquid", "Minimal", "Roller Peak"]),
    (
        "shuffler",
        "Shuffler",
        "Drum & Bass",
        {"swing": 0.33},
        ["Shuffler", "Funk Break", "Halftime", "Jungle Break Var"],
    ),
    ("stutter", "Stutter", "Drum & Bass", {}, ["Stutter", "Neuro Var", "Halftime Var", "Darkstep Peak"]),
    (
        "deep-roller",
        "Deep Roller",
        "Drum & Bass",
        {"swing": 0.15},
        ["Deep Roller", "Two-Step", "Jungle Dub", "Roller Peak"],
    ),
    (
        "neurofunk",
        "Neurofunk",
        "Drum & Bass",
        {"swing": 0.08},
        ["Neurofunk", "Neurofunk Var", "Halftime Var", "Neuro Peak"],
    ),
    ("darkstep", "Darkstep", "Drum & Bass", {}, ["Darkstep", "Neuro Var", "Minimal", "Darkstep Peak"]),
    ("bounce", "Bounce", "Drum & Bass", {}, ["Bounce", "Dancefloor", "Halftime", "Jump Up Peak"]),
    ("clockwork", "Clockwork", "Drum & Bass", {}, ["Clockwork", "Clockwork Var", "Halftime Var", "Neuro Peak"]),
    ("half-step", "Half-Step", "Halftime", {}, ["Half-Step", "Half-Step Var", "Dubstep", "Neuro Peak"]),
    (
        "halftime-swing",
        "Halftime Swing",
        "Halftime",
        {"swing": 0.35},
        ["Halftime Swing", "Halftime", "Jungle Dub", "Roller Peak"],
    ),
    (
        "halftime-dub",
        "Halftime Dub",
        "Halftime",
        {"swing": 0.1},
        ["Halftime Dub", "Halftime Var", "Dubstep", "Half-Step Var"],
    ),
    (
        "chopped-break",
        "Chopped Break",
        "Jungle",
        {"swing": 0.08},
        ["Chopped Break", "Chopped Break Var", "Jungle Dub", "Jungle Break Rinse"],
    ),
    ("ragga", "Ragga", "Jungle", {"swing": 0.1}, ["Ragga", "Jungle Break", "Jungle Dub", "Jungle Break Var"]),
    (
        "drumfunk",
        "Drumfunk",
        "Jungle",
        {"swing": 0.14},
        ["Drumfunk", "Drumfunk Var", "Jungle Dub", "Jungle Break Rinse"],
    ),
    (
        "hardstep",
        "Hardstep",
        "Jungle",
        {"swing": 0.06},
        ["Hardstep", "Funk Break Var", "Minimal", "Jungle Break Rinse"],
    ),
    ("darkside", "Darkside", "Jungle", {}, ["Darkside", "Jungle Break Var", "Jungle Dub", "Darkstep Peak"]),
    (
        "nu-skool-breaks",
        "Nu Skool Breaks",
        "Breaks",
        {"swing": 0.08},
        ["Nu Skool Breaks", "Breaks", "Minimal", "Electro"],
    ),
    ("broken-beat", "Broken Beat", "Breaks", {"swing": 0.25}, ["Broken Beat", "UKG Var", "Minimal", "Breaks"]),
    ("speed-garage", "Speed Garage", "Club", {"swing": 0.3}, ["Speed Garage", "UKG", "Minimal", "House"]),
    ("rolling-techno", "Rolling Techno", "Club", {}, ["Rolling Techno", "Techno", "Stepper", "House"]),
    ("grime", "Grime", "Bass Music", {"swing": 0.1}, ["Grime", "Trap", "Dubstep", "Drill"]),
    ("riddim", "Riddim", "Bass Music", {}, ["Riddim", "Dubstep", "Stepper", "Trap"]),
    ("techno", "Techno", "Club", {}, ["Techno", "Techno Var", "Minimal", "Techno Peak"]),
    ("house", "House", "Club", {"swing": 0.12}, ["House", "House Var", "Minimal", "Speed Garage"]),
    ("dubstep", "Dubstep", "Bass Music", {}, ["Dubstep", "Dubstep Var", "Halftime Dub", "Dubstep Peak"]),
    ("trap", "Trap", "Bass Music", {"swing": 0.06}, ["Trap", "Trap Var", "Minimal", "Trap Rolls"]),
    ("drill", "Drill", "Bass Music", {"swing": 0.15}, ["Drill", "Drill Var", "Trap", "Trap Rolls"]),
    ("electro", "Electro", "Breaks", {}, ["Electro", "Electro Var", "Minimal", "Breaks"]),
    (
        "pirate-reply",
        "Pirate Reply",
        "Call & Response",
        {"swing": 0.11, "padProgram": "Repeat"},
        ["Pirate Reply", "Chopped Break", "Jungle Dub", "Hot Mic"],
    ),
    (
        "dogfight",
        "Dogfight",
        "Call & Response",
        {"swing": 0.03, "padProgram": "Rate"},
        ["Dogfight", "Neurofunk", "Minimal", "Brake Dust"],
    ),
    (
        "dub-siren",
        "Dub Siren",
        "Call & Response",
        {"swing": 0.19, "padProgram": "Drop"},
        ["Dub Siren", "Halftime Dub", "No Witness", "Siren Exit"],
    ),
    (
        "crossfire",
        "Crossfire",
        "Call & Response",
        {"swing": 0.09, "padProgram": "Roll"},
        ["Crossfire", "Funk Break", "Moth Wing", "Splice Point"],
    ),
    (
        "stolen-bell",
        "Stolen Bell",
        "Call & Response",
        {"swing": 0.13, "padProgram": "Density"},
        ["Stolen Bell", "Roller", "Cold Storage", "Last Train"],
    ),
    (
        "pressure-drop",
        "Pressure Drop",
        "Call & Response",
        {"swing": 0.36, "padProgram": "Fill"},
        ["Pressure Drop", "UKG Var", "Bare Wire", "Razor Fade"],
    ),
    (
        "steel-parrot",
        "Steel Parrot",
        "Call & Response",
        {"swing": 0.06, "padProgram": "Rate"},
        ["Steel Parrot", "Electro", "Tin Roof", "Flashbulb"],
    ),
    (
        "rain-check",
        "Rain Check",
        "Call & Response",
        {"swing": 0.17, "padProgram": "Repeat"},
        ["Rain Check", "Jungle Break Var", "Three Lamps", "Wild Pitch"],
    ),
    (
        "switchyard",
        "Switchyard",
        "Call & Response",
        {"swing": 0.04, "padProgram": "Roll"},
        ["Switchyard", "Rolling Techno", "Cardboard Crown", "Torque Wrench"],
    ),
    (
        "high-wire",
        "High Wire",
        "Call & Response",
        {"swing": 0.23, "padProgram": "Density"},
        ["High Wire", "Afro", "Pocket Change", "Floor Tom Fall"],
    ),
    (
        "cinderblock",
        "Cinderblock",
        "Call & Response",
        {"swing": 0.1, "padProgram": "Drop"},
        ["Cinderblock", "Grime", "Half-Step", "Siren Exit"],
    ),
    (
        "copperhead",
        "Copperhead",
        "Call & Response",
        {"swing": 0.15, "padProgram": "Rate"},
        ["Copperhead", "Drill", "Halftime Dub", "Trap Door"],
    ),
    (
        "last-train",
        "Last Train",
        "Turnarounds",
        {"swing": 0.06, "padProgram": "Roll"},
        ["Last Train", "Two-Step", "Jungle Dub", "Roller Peak"],
    ),
    (
        "brake-dust",
        "Brake Dust",
        "Turnarounds",
        {"swing": 0.03, "padProgram": "Rate"},
        ["Brake Dust", "Neuro Var", "Minimal", "Neuro Peak"],
    ),
    (
        "wild-pitch",
        "Wild Pitch",
        "Turnarounds",
        {"swing": 0.12, "padProgram": "Repeat"},
        ["Wild Pitch", "Jungle Break", "No Witness", "Jungle Break Rinse"],
    ),
    (
        "siren-exit",
        "Siren Exit",
        "Turnarounds",
        {"swing": 0.14, "padProgram": "Roll"},
        ["Siren Exit", "Dubstep", "Moth Wing", "Cinderblock"],
    ),
    (
        "trap-door",
        "Trap Door",
        "Turnarounds",
        {"swing": 0.07, "padProgram": "Drop"},
        ["Trap Door", "Trap", "Cold Storage", "Copperhead"],
    ),
    (
        "roundhouse",
        "Roundhouse",
        "Turnarounds",
        {"swing": 0.24, "padProgram": "Fill"},
        ["Roundhouse", "House", "Bare Wire", "Cardboard Crown"],
    ),
    (
        "splice-point",
        "Splice Point",
        "Turnarounds",
        {"swing": 0.15, "padProgram": "Repeat"},
        ["Splice Point", "Broken Beat", "Tin Roof", "Crossfire"],
    ),
    (
        "floor-tom-fall",
        "Floor Tom Fall",
        "Turnarounds",
        {"swing": 0.08, "padProgram": "Roll"},
        ["Floor Tom Fall", "Half-Step", "Three Lamps", "Dub Siren"],
    ),
    (
        "flashbulb",
        "Flashbulb",
        "Turnarounds",
        {"swing": 0.02, "padProgram": "Rate"},
        ["Flashbulb", "Electro", "Cardboard Crown", "Steel Parrot"],
    ),
    (
        "razor-fade",
        "Razor Fade",
        "Turnarounds",
        {"swing": 0.41, "padProgram": "Drop"},
        ["Razor Fade", "UKG", "Pocket Change", "Pressure Drop"],
    ),
    (
        "torque-wrench",
        "Torque Wrench",
        "Turnarounds",
        {"swing": 0.11, "padProgram": "Roll"},
        ["Torque Wrench", "Techno", "Half-Step", "Switchyard"],
    ),
    (
        "hot-mic",
        "Hot Mic",
        "Turnarounds",
        {"swing": 0.1, "padProgram": "Repeat"},
        ["Hot Mic", "Ragga", "Halftime Dub", "Pirate Reply"],
    ),
    (
        "no-witness",
        "No Witness",
        "Minimal",
        {"swing": 0.05, "padProgram": "Density"},
        ["No Witness", "Halftime", "Jungle Dub", "Floor Tom Fall"],
    ),
    (
        "cardboard-crown",
        "Cardboard Crown",
        "Minimal",
        {"swing": 0.28, "padProgram": "Drop"},
        ["Cardboard Crown", "House", "Minimal", "Roundhouse"],
    ),
    (
        "bare-wire",
        "Bare Wire",
        "Minimal",
        {"swing": 0.38, "padProgram": "Rate"},
        ["Bare Wire", "Speed Garage", "No Witness", "Razor Fade"],
    ),
    (
        "cold-storage",
        "Cold Storage",
        "Minimal",
        {"swing": 0.02, "padProgram": "Repeat"},
        ["Cold Storage", "Neuro", "Moth Wing", "Brake Dust"],
    ),
    (
        "three-lamps",
        "Three Lamps",
        "Minimal",
        {"swing": 0.18, "padProgram": "Roll"},
        ["Three Lamps", "Afro", "Cold Storage", "Roundhouse"],
    ),
    (
        "tin-roof",
        "Tin Roof",
        "Minimal",
        {"swing": 0.09, "padProgram": "Fill"},
        ["Tin Roof", "Electro", "Bare Wire", "Flashbulb"],
    ),
    (
        "moth-wing",
        "Moth Wing",
        "Minimal",
        {"swing": 0.22, "padProgram": "Repeat"},
        ["Moth Wing", "Jungle Dub", "Tin Roof", "Hot Mic"],
    ),
    (
        "pocket-change",
        "Pocket Change",
        "Minimal",
        {"swing": 0.33, "padProgram": "Density"},
        ["Pocket Change", "Funk Break", "Three Lamps", "Splice Point"],
    ),
]

# Slug, name, scene A (the kick the bass voice follows), slicer settings.
SLICER_PRESETS = [
    (
        "slicer-ukg-chord-stabs",
        "Slicer: UKG Chord Stabs",
        "UKG",
        {"slicerStyle": "Stab Chop", "swing": 0.41, "gateLen": 0.38, "strumMs": 10.0, "slicerLatch": True},
    ),
    (
        "slicer-liquid-strum",
        "Slicer: Liquid Strum",
        "Funk Break",
        {"slicerStyle": "Strum / Flam", "swing": 0.24, "gateLen": 0.74, "strumMs": 22.0, "slicerLatch": True},
    ),
    (
        "slicer-break-arp",
        "Slicer: Break Arp",
        "Jungle Break",
        {"slicerStyle": "Break Arp", "swing": 0.20, "gateLen": 0.44, "strumMs": 8.0, "slicerLatch": True},
    ),
    (
        "slicer-neuro-bass-stab",
        "Slicer: Neuro Bass + Stab",
        "Neuro",
        {"slicerStyle": "Bass / Stab", "gateLen": 0.52, "strumMs": 12.0, "slicerLatch": True},
    ),
    (
        "slicer-live-clip-mangler",
        "Slicer: Live Clip Re-Slicer",
        "Drill",
        {"slicerStyle": "Clip Slice", "swing": 0.23, "gateLen": 0.62, "strumMs": 10.0},
    ),
    (
        "slicer-steppers-bass",
        "Slicer: Steppers Bass",
        "Steppers",
        {"slicerStyle": "Bass / Stab", "gateLen": 0.48, "strumMs": 10.0, "slicerLatch": True},
    ),
    (
        "slicer-half-step-chops",
        "Slicer: Half-Step Chops",
        "Half-Step",
        {"slicerStyle": "Stab Chop", "swing": 0.12, "gateLen": 0.34, "strumMs": 8.0, "slicerLatch": True},
    ),
    (
        "slicer-ferry-horn",
        "Slicer: Ferry Horn",
        "Pirate Reply",
        {"slicerStyle": "Bass / Stab", "swing": 0.16, "gateLen": 0.49, "strumMs": 12.0, "slicerLatch": True},
    ),
    (
        "slicer-glass-shuffle",
        "Slicer: Glass Shuffle",
        "Pressure Drop",
        {"slicerStyle": "Stab Chop", "swing": 0.38, "gateLen": 0.32, "strumMs": 0.0, "slicerLatch": True},
    ),
    (
        "slicer-sunken-keys",
        "Slicer: Sunken Keys",
        "Dub Siren",
        {"slicerStyle": "Strum / Flam", "swing": 0.15, "gateLen": 0.75, "strumMs": 25.0, "slicerLatch": True},
    ),
    (
        "slicer-signal-fires",
        "Slicer: Signal Fires",
        "Stolen Bell",
        {"slicerStyle": "Break Arp", "swing": 0.08, "gateLen": 0.58, "strumMs": 0.0, "slicerLatch": True},
    ),
    (
        "slicer-back-alley",
        "Slicer: Back Alley",
        "Crossfire",
        {"slicerStyle": "Bass / Stab", "swing": 0.24, "gateLen": 0.42, "strumMs": 18.0, "slicerLatch": True},
    ),
    (
        "slicer-horsepower",
        "Slicer: Horsepower",
        "Switchyard",
        {"slicerStyle": "Stab Chop", "swing": 0.09, "gateLen": 0.58, "strumMs": 0.0, "slicerLatch": True},
    ),
    (
        "slicer-folding-fan",
        "Slicer: Folding Fan",
        "Rain Check",
        {"slicerStyle": "Strum / Flam", "swing": 0.29, "gateLen": 0.55, "strumMs": 17.0, "slicerLatch": True},
    ),
    (
        "slicer-bottle-rocket",
        "Slicer: Bottle Rocket",
        "Steel Parrot",
        {"slicerStyle": "Break Arp", "swing": 0.05, "gateLen": 0.33, "strumMs": 0.0, "slicerLatch": True},
    ),
    (
        "slicer-call-waiting",
        "Slicer: Call Waiting",
        "Cinderblock",
        {"slicerStyle": "Stab Chop", "swing": 0.27, "gateLen": 0.46, "strumMs": 0.0, "slicerLatch": True},
    ),
    (
        "slicer-curtain-call",
        "Slicer: Curtain Call",
        "Last Train",
        {"slicerStyle": "Strum / Flam", "swing": 0.12, "gateLen": 0.62, "strumMs": 21.0, "slicerLatch": True},
    ),
    (
        "slicer-clock-tower",
        "Slicer: Clock Tower",
        "Three Lamps",
        {"slicerStyle": "Break Arp", "swing": 0.22, "gateLen": 0.74, "strumMs": 0.0, "slicerLatch": True},
    ),
    (
        "slicer-bass-courier",
        "Slicer: Bass Courier",
        "Bare Wire",
        {"slicerStyle": "Bass / Stab", "swing": 0.33, "gateLen": 0.4, "strumMs": 8.0, "slicerLatch": True},
    ),
]

# Report targets, in note-ons per bar. Strike Body drives a single drum, so it is only checked for silence and
# for excess.
BUSY_AT_HALF = 22
BUSY_AT_FULL = 30
SPARSE_AT_HALF = 8

LAYERS = ("core", "groove", "detail")


def load_patterns():
    patterns = {}
    for path in sorted(PATTERNS.glob("*.json")):
        data = json.loads(path.read_text())
        if data["name"] in patterns:
            raise SystemExit(f"two patterns are called {data['name']!r}")
        patterns[data["name"]] = data
    return patterns


def scene(pattern):
    return {key: value for key, value in pattern.items() if key not in ("format", "name", "category")}


def bank(scenes, gate):
    return {"scenes": scenes, "slicer": {"length": 16, "steps": gate}}


def note_ons_per_bar(pattern):
    """Note-ons in each bar at Density 0%, 50% and 100%, the way resolveBar counts them.

    At those three values Density needs no ranking: 0% is Core, 50% adds every Groove step, 100% adds every
    Detail step. Ratchet hits and flams count; muted lanes, lanes silenced by a solo and steps hidden by a lane's
    loop length do not.
    """
    bars = pattern.get("bars", 1)
    steps = bars * 16
    cells = {}
    for key, lane in pattern.get("lanes", {}).items():
        for layer, name in enumerate(LAYERS):
            text = lane.get(name, "").replace("|", "").replace(" ", "")
            for step, char in enumerate(text):
                if char != ".":
                    cells[(key, step)] = [layer, 1]
    for edit in pattern.get("edits", []):
        if not edit.get("fill") and (edit["lane"], edit["step"]) in cells:
            cells[(edit["lane"], edit["step"])][1] = edit.get("ratchet", 1) + (1 if edit.get("flam") else 0)
    lanes = pattern.get("lanes", {})
    solo = any(lane.get("solo") for lane in lanes.values())
    rows = []
    for bar in range(bars):
        row = [0, 0, 0]
        for key, lane in lanes.items():
            if lane.get("muted") or (solo and not lane.get("solo")):
                continue
            length = lane.get("length", 0)
            for step in range(bar * 16, bar * 16 + 16):
                cell = cells.get((key, step % length if 1 <= length < steps else step))
                if cell is None:
                    continue
                for density in range(cell[0], 3):
                    row[density] += cell[1]
        rows.append(tuple(row))
    return rows


def report(patterns):
    print(f"{'preset':<28} {'scene':<22} note-ons per bar at Density 0/50/100%")
    flagged = 0
    half = []
    for _, name, category, _, scenes in DRUM_PRESETS:
        for letter, pattern_name in zip("ABCD", scenes):
            rows = note_ons_per_bar(patterns[pattern_name])
            flags = []
            if any(r[1] == 0 for r in rows):
                flags.append("empty bar")
            if any(r[1] > BUSY_AT_HALF for r in rows) or any(r[2] > BUSY_AT_FULL for r in rows):
                flags.append("busy")
            if category != "Strike Body" and any(r[1] < SPARSE_AT_HALF for r in rows):
                flags.append("sparse")
            half.extend(r[1] for r in rows)
            flagged += bool(flags)
            bars = "  ".join(f"{a:>2}/{b:>2}/{c:>2}" for a, b, c in rows)
            note = f"  !! {', '.join(flags)}" if flags else ""
            print(f"{name:<28} {letter} {pattern_name:<20} {bars}{note}")
    print(f"at Density 50%: {min(half)} to {max(half)} note-ons per bar; {flagged} scene(s) flagged")
    return flagged


def write(slug, preset):
    (PRESETS / f"{slug}.json").write_text(dumps(with_macros(slug, preset)))


def build(patterns):
    used = {name for *_, scenes in DRUM_PRESETS for name in scenes}
    unknown = sorted(used - set(patterns))
    if unknown:
        raise SystemExit(f"manifest names missing pattern(s): {', '.join(unknown)}")
    unused = sorted(set(patterns) - used)
    if unused:
        raise SystemExit(f"pattern(s) used by no preset: {', '.join(unused)}")
    PRESETS.mkdir(exist_ok=True)
    for old in PRESETS.glob("*.json"):
        old.unlink()
    for slug, name, category, params, scenes in DRUM_PRESETS:
        preset = {"format": 3, "name": name, "category": category}
        preset.update(params)
        if slug in KIT_OF:
            preset.update(kit_params(KIT_OF[slug]))
        elif slug in PAIRS:
            preset.update(paired_kit(slug))
        gate = SLICER_GATE.get(scenes[0], DEFAULT_GATE)
        preset["bank"] = bank([scene(patterns[s]) for s in scenes], gate)
        write(slug, preset)
    for slug, name, source, params in SLICER_PRESETS:
        preset = {"format": 3, "name": name, "category": "MIDI Slicer", "engineMode": "MIDI Slicer"}
        preset.update(params)
        preset["bank"] = bank([scene(patterns[source]), {}, {}, {}], SLICER_GATE[source])
        write(slug, preset)
    print(f"wrote {len(DRUM_PRESETS) + len(SLICER_PRESETS)} presets to {PRESETS}")


def main():
    patterns = load_patterns()
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--report", action="store_true", help="print the density report and write nothing")
    if not parser.parse_args().report:
        build(patterns)
    report(patterns)


if __name__ == "__main__":
    main()
