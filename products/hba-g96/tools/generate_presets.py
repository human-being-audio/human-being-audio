#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Append HBA-G96 programs 61–100. The first sixty are the original JSON instruments."""

import argparse
import json
from typing import NamedTuple

from assign_macros import PRESETS, TABLE, rewritten


class Terrain(NamedTuple):
    source: str
    projection: str
    x: float
    y: float
    radius: float
    shape: str
    period: str
    depth: float


class Grains(NamedTuple):
    mode: str
    ms: float
    density: float
    smoothness: float
    pitch_lock: float
    shift: int
    shimmer: float
    harmony: str
    spread: float
    jitter: float
    reverse: float


class Voice(NamedTuple):
    filter: str
    cutoff: int
    resonance: float
    shape: float
    envelope: float
    warmth: float
    sub: float
    split: int
    gain: float


class Envelope(NamedTuple):
    attack: int
    decay: int
    sustain: float
    release: int
    sweep: int
    glide: int = 0


class Halo(NamedTuple):
    mix: float
    decay: int
    damping: int
    shimmer: float
    width: float


class Pulse(NamedTuple):
    shape: str
    rate: str
    depth: float
    target: str
    amount: float
    accent: str
    accent_depth: float


class Sound(NamedTuple):
    name: str
    terrain: Terrain
    grains: Grains
    voice: Voice
    envelope: Envelope
    halo: Halo
    pulse: Pulse


BANK = {
    "Sound Systems": [
        Sound(
            "Dockside Fog Horn",
            Terrain("Reese Morph", "Timbre", 0.22, 0.53, 0.11, "Pendulum", "2 Bars", 0.16),
            Grains("Cloud", 107, 4.6, 0.48, 0.94, 0, 0.12, "Fifth +7", 1.02, 0.17, 0),
            Voice("Ladder 18", 1280, 0.32, 0, 0.32, 0.46, 0.46, 104, 1.0),
            Envelope(42, 390, 0.76, 260, 650, 86),
            Halo(0.18, 1600, 3800, 0.12, 1.34),
            Pulse("Sine", "1/2", 0.44, "filterCutoff", 0.33, "cursorX", 0.51),
        ),
        Sound(
            "Jawbreaker",
            Terrain("Bowed Metal", "Pitch", 0.58, 0.31, 0.071, "Figure-8", "1 Bar", 0.17),
            Grains("Prism", 57, 3.7, 0.21, 0.86, -12, 0.23, "Oct +12", 0.78, 0.12, 0.1),
            Voice("Vowel", 870, 0.38, 0.18, -0.23, 0.56, 0.37, 118, 5.5),
            Envelope(6, 215, 0.6, 135, 145, 26),
            Halo(0.09, 750, 6100, 0.22, 1.1),
            Pulse("Ramp Down", "1/4", 0.51, "filterShape", 0.42, "filterCutoff", 0.43),
        ),
        Sound(
            "Subway Teeth",
            Terrain("Reese Morph", "Time", 0.7, 0.45, 0.14, "Spiral", "1/2 Bar", 0.29),
            Grains("Silk", 42, 6.1, 0.83, 1, 0, 0.16, "Sub -12", 1.38, 0.08, 0.19),
            Voice("Stagger 5", 950, 0.31, 0.42, 0.45, 0.32, 0.44, 128, 3.0),
            Envelope(3, 380, 0.51, 170, 206, 32),
            Halo(0.13, 680, 7500, 0.17, 1.35),
            Pulse("Triangle", "1/8", 0.55, "cursorY", 0.48, "orbitDepth", 0.49),
        ),
        Sound(
            "Rubber Lung",
            Terrain("Glass Choir", "Timbre", 0.44, 0.68, 0.18, "Circle", "2 Bars", 0.31),
            Grains("Cloud", 91, 4, 0.69, 0.93, -12, 0.14, "Choir ±12", 0.88, 0.15, 0),
            Voice("Vari LP", 1520, 0.47, 0.34, 0.31, 0.47, 0.35, 95, 2.0),
            Envelope(25, 730, 0.65, 390, 690, 112),
            Halo(0.21, 1350, 3150, 0.08, 1.12),
            Pulse("Sine", "1 bar", 0.48, "cursorX", 0.38, "filterCutoff", 0.55),
        ),
        Sound(
            "Railway Arcs",
            Terrain("Bowed Metal", "Time", 0.24, 0.44, 0.13, "Pendulum", "1 Bar", 0.15),
            Grains("Prism", 35, 5.3, 0.33, 0.97, 0, 0.18, "Fifth +7", 1.45, 0.09, 0.08),
            Voice("Comb+", 1260, 0.21, 0.18, -0.13, 0.34, 0.39, 109, 1.0),
            Envelope(8, 340, 0.5, 280, 335),
            Halo(0.26, 1800, 6700, 0.24, 1.38),
            Pulse("Steps", "1/2", 0.32, "filterCutoff", 0.28, "cursorY", 0.53),
        ),
        Sound(
            "Black Rubber Dub",
            Terrain("Tape Keys", "Pitch", 0.41, 0.26, 0.08, "Still", "4 Bars", 0),
            Grains("Silk", 157, 3.3, 0.78, 1, -12, 0.1, "Oct +12", 0.67, 0.08, 0),
            Voice("LP 24", 710, 0.22, 0, 0.39, 0.42, 0.33, 87, 7.0),
            Envelope(7, 290, 0.34, 185, 156, 93),
            Halo(0.3, 1090, 2400, 0.07, 1.14),
            Pulse("Triangle", "1/2", 0.24, "cursorX", 0.36, "filterCutoff", 0.48),
        ),
        Sound(
            "Circuit Breaker",
            Terrain("Reese Morph", "Timbre", 0.61, 0.53, 0.22, "Drift", "1 Bar", 0.32),
            Grains("Prism", 48, 6, 0.34, 0.87, 0, 0.3, "Oct + 5th", 1.54, 0.28, 0.38),
            Voice("Notch", 1130, 0.54, 0.1, 0.63, 0.57, 0.32, 137, -1.5),
            Envelope(4, 240, 0.85, 142, 335, 56),
            Halo(0.14, 830, 6700, 0.12, 1.35),
            Pulse("Ramp Up", "1/4", 0.54, "filterCutoff", 0.58, "cursorX", 0.48),
        ),
        Sound(
            "Tide Siren",
            Terrain("Glass Choir", "Pitch", 0.37, 0.78, 0.09, "Spiral", "4 Bars", 0.41),
            Grains("Cloud", 166, 4.8, 0.59, 0.91, 0, 0.16, "Sub -12", 1.16, 0.13, 0.56),
            Voice("BP 12", 900, 0.22, 0, -0.44, 0.35, 0.32, 114, 1.0),
            Envelope(111, 510, 0.91, 430, 880, 159),
            Halo(0.35, 2380, 6800, 0.33, 1.48),
            Pulse("Sine", "1 bar", 0.41, "cursorY", 0.39, "filterCutoff", 0.48),
        ),
        Sound(
            "Bare Wire Bass",
            Terrain("Pluck Harp", "Time", 0.33, 0.25, 0.13, "Figure-8", "1 Bar", 0.13),
            Grains("Silk", 84, 5.4, 0.66, 0.96, -12, 0.21, "Fifth +7", 0.7, 0.08, 0.06),
            Voice("Ladder 24", 1560, 0.32, 0.2, 0.62, 0.42, 0.36, 98, 7.0),
            Envelope(2, 150, 0.18, 110, 110),
            Halo(0.11, 720, 4950, 0.19, 1.09),
            Pulse("Ramp Down", "1/8", 0.34, "cursorX", 0.27, "cursorY", 0.41),
        ),
        Sound(
            "Concrete Steam",
            Terrain("Rain & Foley", "Timbre", 0.66, 0.47, 0.25, "Circle", "2 Bars", 0.34),
            Grains("Cloud", 72, 3.8, 0.39, 0.77, -12, 0.23, "Oct +12", 1.2, 0.22, 0.13),
            Voice("Sallen-Key", 1540, 0.32, 0.2, 0.33, 0.55, 0.38, 110, 2.0),
            Envelope(26, 665, 0.67, 350, 510),
            Halo(0.23, 1340, 3840, 0.07, 1.26),
            Pulse("Triangle", "1/4", 0.46, "filterCutoff", 0.42, "cursorX", 0.59),
        ),
    ],
    "After Hours": [
        Sound(
            "Split Level Piano",
            Terrain("Tape Keys", "Time", 0.2, 0.52, 0.08, "Pendulum", "2 Bars", 0.11),
            Grains("Silk", 136, 4, 0.76, 1, 0, 0.09, "Oct +12", 1.04, 0.05, 0),
            Voice("LP 12", 3750, 0.11, 0, 0.37, 0.23, 0.16, 80, 3.0),
            Envelope(4, 680, 0.24, 590, 380),
            Halo(0.25, 1760, 3700, 0.14, 1.2),
            Pulse("Sine", "1/4", 0.18, "cursorY", 0.25, "filterCutoff", 0.42),
        ),
        Sound(
            "Night Bus Organ",
            Terrain("Glass Choir", "Pitch", 0.44, 0.27, 0.12, "Still", "1 Bar", 0),
            Grains("Prism", 107, 6, 0.83, 1, 0, 0.37, "Oct + 5th", 0.86, 0.04, 0),
            Voice("Ladder 12", 2600, 0.19, 0, 0.24, 0.43, 0.23, 115, -1.5),
            Envelope(6, 245, 0.87, 90, 147),
            Halo(0.18, 885, 3800, 0.16, 1.43),
            Pulse("Triangle", "1/8", 0.22, "cursorX", 0.31, "cursorY", 0.45),
        ),
        Sound(
            "Warehouse Fanfare",
            Terrain("Reese Morph", "Timbre", 0.66, 0.48, 0.17, "Circle", "1 Bar", 0.18),
            Grains("Cloud", 66, 4.5, 0.34, 0.94, 0, 0.25, "Fifth +7", 1.46, 0.16, 0.06),
            Voice("Vari LP", 2600, 0.47, 0.31, 0.51, 0.41, 0.17, 110, 0.0),
            Envelope(18, 265, 0.42, 260, 215),
            Halo(0.29, 1510, 7900, 0.14, 1.32),
            Pulse("Ramp Down", "1/4", 0.37, "filterCutoff", 0.36, "cursorX", 0.41),
        ),
        Sound(
            "Pirate Radio Dub",
            Terrain("Tape Keys", "Pitch", 0.65, 0.61, 0.14, "Figure-8", "2 Bars", 0.22),
            Grains("Cloud", 84, 3.8, 0.68, 0.88, 0, 0.13, "Sub -12", 1.4, 0.18, 0.32),
            Voice("Comb-", 1850, 0.22, 0.33, -0.38, 0.38, 0.15, 98, 3.5),
            Envelope(11, 345, 0.23, 510, 310),
            Halo(0.48, 3400, 2980, 0.32, 1.56),
            Pulse("Steps", "1/2", 0.41, "cursorY", 0.46, "filterCutoff", 0.34),
        ),
        Sound(
            "Glasshouse Strings",
            Terrain("Bowed Metal", "Pitch", 0.36, 0.74, 0.2, "Spiral", "4 Bars", 0.2),
            Grains("Silk", 191, 5.5, 0.85, 0.98, 0, 0.22, "Choir ±12", 1.37, 0.11, 0.18),
            Voice("LP 24", 5900, 0.16, 0, 0.13, 0.16, 0.12, 90, -4.0),
            Envelope(135, 510, 0.77, 925, 720),
            Halo(0.39, 3360, 6200, 0.27, 1.5),
            Pulse("Triangle", "1 bar", 0.27, "cursorX", 0.33, "cursorY", 0.43),
        ),
        Sound(
            "Sugar Bell Skank",
            Terrain("Pluck Harp", "Timbre", 0.73, 0.28, 0.075, "Drift", "1 Bar", 0.15),
            Grains("Prism", 41, 3.4, 0.37, 1, 12, 0.26, "Fifth +7", 0.94, 0.12, 0.06),
            Voice("Sallen-Key", 4210, 0.26, 0.2, 0.47, 0.32, 0.13, 95, 1.0),
            Envelope(2, 180, 0.12, 210, 132),
            Halo(0.21, 1150, 5600, 0.19, 1.24),
            Pulse("Sine", "1/4", 0.27, "cursorX", 0.29, "filterCutoff", 0.45),
        ),
        Sound(
            "Plastic Trumpets",
            Terrain("Reese Morph", "Time", 0.37, 0.61, 0.11, "Pendulum", "1 Bar", 0.21),
            Grains("Prism", 95, 4.2, 0.53, 0.98, 0, 0.13, "Oct +12", 1.17, 0.06, 0.12),
            Voice("Vowel", 1610, 0.37, 0.37, 0.39, 0.42, 0.19, 112, 6.0),
            Envelope(32, 365, 0.57, 245, 275),
            Halo(0.26, 1720, 7400, 0.21, 1.32),
            Pulse("Ramp Up", "1/2", 0.32, "filterShape", 0.39, "cursorY", 0.56),
        ),
        Sound(
            "Basement Clav",
            Terrain("Tape Keys", "Timbre", 0.49, 0.32, 0.11, "Spiral", "1/2 Bar", 0.17),
            Grains("Cloud", 53, 5.6, 0.27, 0.96, 0, 0.14, "Oct +12", 1.12, 0.15, 0.07),
            Voice("Ladder 18", 1180, 0.31, 0.1, 0.54, 0.48, 0.21, 122, 5.0),
            Envelope(2, 195, 0.28, 130, 175),
            Halo(0.09, 540, 3270, 0.05, 0.96),
            Pulse("Triangle", "1/8", 0.4, "filterCutoff", 0.35, "cursorX", 0.49),
        ),
        Sound(
            "Arcade Choir",
            Terrain("Glass Choir", "Time", 0.52, 0.56, 0.17, "Figure-8", "1 Bar", 0.27),
            Grains("Silk", 138, 6.4, 0.72, 0.99, 0, 0.36, "Oct +12", 1.08, 0.06, 0.21),
            Voice("Morph", 3620, 0.29, 0.27, 0.19, 0.31, 0.14, 106, -0.5),
            Envelope(54, 390, 0.71, 520, 265),
            Halo(0.32, 2140, 5500, 0.27, 1.43),
            Pulse("Steps", "1 bar", 0.35, "cursorY", 0.29, "filterCutoff", 0.4),
        ),
        Sound(
            "Steel Drum Relay",
            Terrain("Bowed Metal", "Timbre", 0.7, 0.42, 0.1, "Pendulum", "1 Bar", 0.19),
            Grains("Cloud", 42, 4.1, 0.21, 0.96, 0, 0.2, "Oct + 5th", 0.95, 0.15, 0.05),
            Voice("Stagger 5", 3510, 0.26, 0.43, 0.45, 0.32, 0.18, 117, 5.5),
            Envelope(3, 284, 0.21, 249, 155),
            Halo(0.25, 1240, 6500, 0.17, 1.2),
            Pulse("Ramp Down", "1/4", 0.32, "cursorY", 0.28, "filterCutoff", 0.47),
        ),
    ],
    "Toy Box": [
        Sound(
            "Rain Typewriter",
            Terrain("Rain & Foley", "Time", 0.24, 0.35, 0.09, "Still", "1 Bar", 0),
            Grains("Prism", 29, 3.1, 0.21, 0.93, 0, 0.13, "Oct +12", 0.73, 0.22, 0),
            Voice("Comb+", 2150, 0.22, 0.12, 0.25, 0.23, 0.14, 104, 10.5),
            Envelope(1, 123, 0.07, 130, 90),
            Halo(0.21, 830, 6800, 0.07, 1.17),
            Pulse("Steps", "1 bar", 0.46, "cursorX", 0.47, "filterCutoff", 0.33),
        ),
        Sound(
            "Pinball Waltz",
            Terrain("Pluck Harp", "Pitch", 0.42, 0.72, 0.11, "Pendulum", "2 Bars", 0.24),
            Grains("Silk", 72, 4.2, 0.52, 0.98, 0, 0.23, "Oct + 5th", 1.29, 0.08, 0.11),
            Voice("Comb-", 2910, 0.29, 0.2, -0.34, 0.23, 0.16, 90, 5.5),
            Envelope(3, 225, 0.27, 280, 220),
            Halo(0.31, 1650, 5100, 0.22, 1.43),
            Pulse("Triangle", "1/4", 0.37, "filterCutoff", 0.28, "cursorY", 0.54),
        ),
        Sound(
            "Glass Hexagons",
            Terrain("Glass Choir", "Timbre", 0.66, 0.46, 0.15, "Figure-8", "1/2 Bar", 0.25),
            Grains("Prism", 49, 3.4, 0.35, 0.96, 12, 0.17, "Fifth +7", 0.94, 0.15, 0.13),
            Voice("BP 12", 1780, 0.24, 0, 0.38, 0.28, 0.12, 92, 11.0),
            Envelope(4, 180, 0.24, 185, 115),
            Halo(0.39, 2210, 8200, 0.32, 1.4),
            Pulse("Ramp Up", "1/8", 0.28, "cursorX", 0.44, "cursorY", 0.33),
        ),
        Sound(
            "Broken Film Reel",
            Terrain("Tape Keys", "Time", 0.29, 0.43, 0.17, "Spiral", "1 Bar", 0.34),
            Grains("Cloud", 66, 4.3, 0.26, 0.77, 0, 0.17, "Sub -12", 1.37, 0.32, 0.61),
            Voice("Vari BP", 2650, 0.27, 0.22, -0.31, 0.29, 0.18, 107, 9.5),
            Envelope(24, 280, 0.16, 420, 290),
            Halo(0.42, 1870, 3900, 0.19, 1.46),
            Pulse("Ramp Down", "1/2", 0.42, "cursorY", 0.31, "filterCutoff", 0.37),
        ),
        Sound(
            "Pocket Gamelan",
            Terrain("Bowed Metal", "Pitch", 0.59, 0.33, 0.096, "Circle", "2 Bars", 0.22),
            Grains("Silk", 83, 4.1, 0.41, 0.97, 0, 0.22, "Fifth +7", 1.19, 0.12, 0.04),
            Voice("FreqShift", 1410, 0.15, 0.33, 0.14, 0.19, 0.13, 87, 0.0),
            Envelope(3, 614, 0.17, 680, 230),
            Halo(0.29, 1770, 4800, 0.21, 1.53),
            Pulse("Triangle", "1/4", 0.31, "cursorX", 0.21, "cursorY", 0.42),
        ),
        Sound(
            "Copper Cricket",
            Terrain("Rain & Foley", "Pitch", 0.38, 0.76, 0.17, "Drift", "1 Bar", 0.21),
            Grains("Cloud", 37, 6.1, 0.61, 0.73, 12, 0.17, "Oct +12", 1.23, 0.21, 0.37),
            Voice("Sallen-Key", 6350, 0.32, 0.21, 0.22, 0.34, 0.12, 90, 3.0),
            Envelope(1, 157, 0.11, 94, 155),
            Halo(0.17, 630, 7100, 0.28, 1.16),
            Pulse("Sine", "1/16", 0.32, "filterCutoff", 0.47, "cursorX", 0.53),
        ),
        Sound(
            "Woodblock Robot",
            Terrain("Reese Morph", "Time", 0.64, 0.47, 0.1, "Still", "1 Bar", 0),
            Grains("Prism", 31, 5.6, 0.16, 0.96, 12, 0.12, "Sub -12", 0.84, 0.11, 0),
            Voice("Vowel", 1760, 0.42, 0.23, -0.33, 0.45, 0.18, 125, 11.5),
            Envelope(2, 145, 0.11, 90, 125),
            Halo(0.14, 740, 3180, 0.23, 1.24),
            Pulse("Steps", "1/2", 0.49, "filterShape", 0.52, "cursorY", 0.36),
        ),
        Sound(
            "Ghost Music Box",
            Terrain("Pluck Harp", "Timbre", 0.67, 0.48, 0.21, "Spiral", "2 Bars", 0.33),
            Grains("Cloud", 164, 3.7, 0.8, 0.96, 0, 0.29, "Oct +12", 1.49, 0.19, 0.63),
            Voice("LP 12", 4150, 0.17, 0, -0.24, 0.18, 0.12, 110, -1.0),
            Envelope(71, 410, 0.41, 960, 580),
            Halo(0.47, 3330, 6300, 0.36, 1.66),
            Pulse("Sine", "1 bar", 0.18, "cursorY", 0.34, "cursorX", 0.46),
        ),
        Sound(
            "Doorbell Morse",
            Terrain("Bowed Metal", "Timbre", 0.32, 0.58, 0.081, "Pendulum", "1 Bar", 0.19),
            Grains("Prism", 102, 3.2, 0.56, 0.99, 0, 0.17, "Oct + 5th", 0.91, 0.07, 0.14),
            Voice("LP 24", 2510, 0.24, 0, 0.52, 0.32, 0.18, 98, -1.0),
            Envelope(4, 244, 0.26, 325, 164),
            Halo(0.26, 1390, 5250, 0.19, 1.31),
            Pulse("Ramp Down", "1/8", 0.35, "filterCutoff", 0.35, "cursorX", 0.55),
        ),
        Sound(
            "Satellite Drip",
            Terrain("Rain & Foley", "Timbre", 0.75, 0.26, 0.12, "Circle", "1 Bar", 0.27),
            Grains("Silk", 49, 3.6, 0.67, 0.82, 0, 0.27, "Fifth +7", 1.41, 0.36, 0.19),
            Voice("Comb-", 1230, 0.34, 0.13, 0.33, 0.24, 0.14, 92, 7.5),
            Envelope(13, 480, 0.21, 760, 335),
            Halo(0.45, 2640, 8160, 0.34, 1.63),
            Pulse("Triangle", "1/2", 0.33, "cursorX", 0.41, "filterCutoff", 0.33),
        ),
    ],
    "Cathedrals": [
        Sound(
            "Choir of Satellites",
            Terrain("Glass Choir", "Timbre", 0.41, 0.66, 0.23, "Spiral", "4 Bars", 0.36),
            Grains("Cloud", 245, 5.1, 0.87, 0.99, 0, 0.32, "Choir ±12", 1.47, 0.13, 0.36),
            Voice("LP 12", 5200, 0.24, 0, 0.2, 0.22, 0.14, 96, -7.5),
            Envelope(462, 1260, 0.75, 2330, 1380),
            Halo(0.49, 5740, 7100, 0.46, 1.66),
            Pulse("Sine", "2 bars", 0.23, "cursorY", 0.24, "filterCutoff", 0.38),
        ),
        Sound(
            "Stone Orchestra",
            Terrain("Bowed Metal", "Time", 0.62, 0.45, 0.17, "Pendulum", "2 Bars", 0.28),
            Grains("Prism", 171, 4.3, 0.68, 0.92, -12, 0.21, "Fifth +7", 1.31, 0.18, 0.12),
            Voice("Ladder 18", 1950, 0.34, 0.3, 0.35, 0.39, 0.25, 98, 1.5),
            Envelope(193, 820, 0.78, 1620, 740),
            Halo(0.36, 3240, 4770, 0.24, 1.38),
            Pulse("Ramp Up", "1 bar", 0.22, "filterCutoff", 0.3, "cursorX", 0.41),
        ),
        Sound(
            "Drowned Piano",
            Terrain("Tape Keys", "Time", 0.58, 0.38, 0.15, "Drift", "4 Bars", 0.27),
            Grains("Silk", 188, 3.5, 0.73, 0.91, 0, 0.17, "Sub -12", 1.22, 0.23, 0.74),
            Voice("Vari LP", 1750, 0.36, 0.17, -0.26, 0.26, 0.16, 96, 1.5),
            Envelope(120, 730, 0.41, 1650, 650),
            Halo(0.48, 4350, 2760, 0.16, 1.45),
            Pulse("Triangle", "2 bars", 0.37, "cursorX", 0.26, "cursorY", 0.34),
        ),
        Sound(
            "Ribbon of Lightning",
            Terrain("Reese Morph", "Pitch", 0.31, 0.68, 0.16, "Figure-8", "1 Bar", 0.44),
            Grains("Cloud", 89, 5.5, 0.36, 0.83, 0, 0.24, "Oct + 5th", 1.44, 0.22, 0.22),
            Voice("Stagger 5", 2790, 0.29, 0.22, 0.34, 0.42, 0.14, 110, 0.0),
            Envelope(47, 720, 0.83, 1250, 970),
            Halo(0.33, 3170, 8900, 0.28, 1.38),
            Pulse("Steps", "1 bar", 0.47, "cursorY", 0.41, "filterCutoff", 0.39),
        ),
        Sound(
            "Harp in the Rafters",
            Terrain("Pluck Harp", "Pitch", 0.33, 0.66, 0.22, "Circle", "4 Bars", 0.21),
            Grains("Silk", 229, 4.6, 0.69, 0.98, 0, 0.25, "Fifth +7", 1.23, 0.11, 0.44),
            Voice("LP 24", 6600, 0.16, 0, 0.25, 0.14, 0.13, 97, 0.5),
            Envelope(257, 910, 0.56, 1750, 870),
            Halo(0.47, 4450, 7660, 0.29, 1.68),
            Pulse("Sine", "2 bars", 0.21, "cursorX", 0.28, "cursorY", 0.48),
        ),
        Sound(
            "Weather Station",
            Terrain("Rain & Foley", "Time", 0.44, 0.59, 0.33, "Spiral", "8 Bars", 0.39),
            Grains("Cloud", 214, 5.6, 0.83, 0.79, -12, 0.29, "Oct +12", 1.58, 0.34, 0.6),
            Voice("Morph", 2870, 0.31, 0.31, -0.22, 0.33, 0.19, 117, 2.5),
            Envelope(700, 1310, 0.73, 2610, 2100),
            Halo(0.5, 6340, 6400, 0.31, 1.58),
            Pulse("Triangle", "4 bars", 0.34, "filterShape", 0.35, "cursorX", 0.36),
        ),
        Sound(
            "Ashen Hymn",
            Terrain("Glass Choir", "Pitch", 0.39, 0.21, 0.13, "Still", "2 Bars", 0),
            Grains("Silk", 175, 4.6, 0.84, 1, -12, 0.17, "Fifth +7", 1.03, 0.09, 0.07),
            Voice("Vowel", 1240, 0.23, 0.29, 0.19, 0.25, 0.27, 88, 6.0),
            Envelope(403, 1150, 0.85, 1720, 990),
            Halo(0.39, 3560, 3250, 0.18, 1.21),
            Pulse("Sine", "1 bar", 0.28, "filterShape", 0.29, "cursorY", 0.34),
        ),
        Sound(
            "Brass from Below",
            Terrain("Reese Morph", "Timbre", 0.51, 0.35, 0.18, "Pendulum", "2 Bars", 0.24),
            Grains("Prism", 142, 4.5, 0.58, 0.94, 0, 0.18, "Oct +12", 1.18, 0.15, 0.11),
            Voice("Ladder 24", 1790, 0.28, 0.27, 0.43, 0.37, 0.29, 104, 0.5),
            Envelope(172, 740, 0.77, 1110, 730),
            Halo(0.26, 2600, 4420, 0.24, 1.44),
            Pulse("Ramp Up", "1 bar", 0.38, "filterCutoff", 0.31, "cursorY", 0.45),
        ),
        Sound(
            "Mirror Lake",
            Terrain("Tape Keys", "Pitch", 0.67, 0.57, 0.17, "Figure-8", "4 Bars", 0.29),
            Grains("Cloud", 259, 5.1, 0.81, 0.97, 0, 0.31, "Choir ±12", 1.41, 0.18, 0.2),
            Voice("Notch", 3460, 0.34, 0, -0.32, 0.16, 0.17, 89, -1.5),
            Envelope(340, 1120, 0.64, 2220, 1400),
            Halo(0.48, 5140, 7590, 0.45, 1.56),
            Pulse("Triangle", "2 bars", 0.29, "cursorY", 0.34, "filterCutoff", 0.32),
        ),
        Sound(
            "Last Light on Earth",
            Terrain("Bowed Metal", "Timbre", 0.27, 0.49, 0.22, "Spiral", "8 Bars", 0.44),
            Grains("Silk", 272, 6, 0.81, 0.94, 0, 0.24, "Sub -12", 1.38, 0.23, 0.54),
            Voice("LP 12", 3840, 0.22, 0, -0.17, 0.2, 0.23, 120, -7.5),
            Envelope(520, 1890, 0.91, 3350, 1750),
            Halo(0.56, 7170, 6630, 0.38, 1.72),
            Pulse("Sine", "4 bars", 0.27, "cursorX", 0.41, "cursorY", 0.46),
        ),
    ],
}


def preset(category: str, s: Sound) -> dict:
    t, g, v, e, h, p = s[1:]
    return {
        "schemaVersion": 1,
        "product": "hba-g96",
        "name": s.name,
        "category": category,
        "params": {
            "source": t.source,
            "mapMode": t.projection,
            "cursorX": t.x,
            "cursorY": t.y,
            "radius": t.radius,
            "orbitShape": t.shape,
            "orbitSync": "Sync",
            "orbitBars": t.period,
            "orbitDepth": t.depth,
            "grainMode": g.mode,
            "grainSizeMs": g.ms,
            "density": g.density,
            "smoothness": g.smoothness,
            "pitchLock": g.pitch_lock,
            "grainPitch": g.shift,
            "shimmer": g.shimmer,
            "shimmerMode": g.harmony,
            "stereoSpread": g.spread,
            "jitter": g.jitter,
            "reverseProb": g.reverse,
            "attackSnap": 0.76 if e.attack < 10 else 0.32,
            "filterModel": v.filter,
            "filterCutoff": v.cutoff,
            "filterRes": v.resonance,
            "filterShape": v.shape,
            "filterEnvAmt": v.envelope,
            "warmth": v.warmth,
            "subLevel": v.sub,
            "subSplitHz": v.split,
            "subOctave": "-1 Oct",
            "subLock": True,
            "ampAttack": e.attack,
            "ampDecay": e.decay,
            "ampSustain": e.sustain,
            "ampRelease": e.release,
            "envAttack": max(2, e.attack // 2),
            "envDecay": e.sweep,
            "envRelease": e.release,
            "envSustain": e.sustain * 0.5,
            "voiceMode": "Legato" if e.glide else "Poly",
            "glideMs": e.glide,
            "haloMix": h.mix,
            "haloDecay": h.decay,
            "haloDamp": h.damping,
            "haloShimmer": h.shimmer,
            "haloWidth": h.width,
            "outputGain": v.gain,
            "limit": True,
            "ceiling": -0.5,
            "mod1On": True,
            "mod1Rate": p.rate,
            "mod1Shape": p.shape,
            "mod1Depth": p.depth,
            "mod2On": True,
            "mod2Rate": "1/8" if e.attack < 60 else "1/2",
            "mod2Shape": "Triangle" if p.shape in ("Sine", "Steps") else "Sine",
            "mod2Depth": 1.0,
        },
        "modMatrix": [
            {"source": "Mod 1", "dest": p.target, "amount": p.amount},
            {
                "source": "Mod 2",
                "dest": p.accent,
                "amount": p.accent_depth,
                "via": "Macro 4",
            },
            {"source": "Wheel", "dest": "shimmer", "amount": 0.54},
            {"source": "Pressure", "dest": "filterCutoff", "amount": 0.32},
            {"source": "Slide", "dest": "cursorY", "amount": 0.41},
        ],
    }


def main() -> None:
    programs = PRESETS / "programs.txt"
    names = [stem + ".json" for stem in sorted(TABLE)[:60]]
    for category, sounds in BANK.items():
        for sound in sounds:
            stem = f"{len(names)}-{sound.name.lower().replace(' ', '-')}"
            data = rewritten(stem, preset(category, sound))
            names.append(stem + ".json")
            (PRESETS / names[-1]).write_text(json.dumps(data, indent=4) + "\n", encoding="utf-8")
    programs.write_text("".join(f + "\n" for f in names), encoding="utf-8")


if __name__ == "__main__":
    # It takes no options. Reading none is what keeps --help from rewriting the presets.
    argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter).parse_args()
    main()
