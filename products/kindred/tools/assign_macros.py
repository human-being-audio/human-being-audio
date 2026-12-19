#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Single source of truth for the eight macros of Kindred's factory kits.

Each kit's macros move what that kit is built on: its pads' pitch, speed and region, their envelopes, the engines'
own controls, the Motion lanes it opens, the swing. Init keeps the routes and names a new kit starts with
(kd::defaultRoutes and kd::defaultMacroNames), which the plug-in's own test holds it to.

Usage:
  python3 products/kindred/tools/assign_macros.py --rewrite
  python3 products/kindred/tools/assign_macros.py --check
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import line_routes, names_of, own_routes, rest, set_macros, values_of
from macros_lib import main as run_macros_main

ROOT = Path(__file__).resolve().parent.parent
PRESETS_DIR = ROOT / "presets"
SLOTS, FREE = 32, 4

# Per kit, by file stem: 'Name: destination amount, ...' for Macro 1 to Macro 8. An amount is a share of the
# destination's reach (kd::Matrix): 24 dB for a level, 24 semitones for a tune, 1 for a speed, the whole region for
# Start, Loop and End, 1.5 s for a decay, two octaves for a release, a grain's size, a band edge or the partials.
MACROS: dict[str, list[str]] = {
    "01-dusty-bap": [
        "Weight: pad1Tune -0.125, pad1Decay 0.15",
        "Snap: pad2Start 0.04, pad3Start 0.04",
        "Swing: swing 0.3",
        "Tape: speed -0.12",
        "Tight: pad4Decay -0.03, pad5Decay -0.15",
        "Chop: pad7End -0.6, pad8End -0.6",
        "Keys: pad7Tune 0.208, pad9Tune 0.208",
        "Wide: pad4Pan -0.4, pad5Pan 0.4, pad3Pan 0.3",
    ],
    "02-garage-shuffle": [
        "Shuffle: swing 0.35",
        "Bass: pad7Tune -0.125, pad7Decay 0.2",
        "Skip: pad2Start 0.05, pad3Start 0.05",
        "Open: pad4Decay 0.05, pad5Decay 0.2",
        "Stab: pad8End -0.5, pad8Decay -0.03",
        "Lift: tune 0.083",
        "Stop: speed -0.25",
        "Wide: pad4Pan 0.5, pad5Pan -0.5, pad9Pan 0.6",
    ],
    "03-trap-room": [
        "Slide: pad1Tune -0.25",
        "Boom: pad1Decay 0.6, pad1Release 0.5",
        "Tick: pad4Decay -0.02, pad4Tune 0.25",
        "Swing: swing 0.2",
        "Crack: pad2Start 0.04, pad2Tune 0.083",
        "Octave: pad9Tune 0.5",
        "Slow: speed -0.5",
        "Wide: pad4Pan 0.5, pad5Pan -0.5",
    ],
    "04-electro-gate": [
        "Zap: pad6Tune 0.5, pad6Decay -0.03",
        "Bend: pad7Tune -0.125, pad8Tune 0.125",
        "Gate: pad7Sustain -0.8, pad8Sustain -0.8",
        "Clap: pad3Start 0.05, pad3Decay 0.1",
        "Robot: pad8Speed 0.5",
        "Swing: swing 0.25",
        "Drop: tune -0.25",
        "Wide: pad4Pan 0.6, pad9Pan -0.6",
    ],
    "05-tape-stop": [
        "Stop: speed -1.0",
        "Wow: mod1Depth 1.0",
        "Brake: mod2Depth 1.0",
        "Drop: tune -0.5",
        "Flutter: mod1Speed 0.5",
        "Drag: swing 0.4",
        "Smear: pad1Fade 1.0, pad2Fade 1.0, pad4Fade 1.0",
        "Chop: pad2End -0.5, pad5End -0.6",
    ],
    "06-loop-scrub": [
        "Stretch: pad7Speed -0.4, pad8Speed -0.2",
        "Window: pad7End -0.3, pad8End -0.3",
        "Wander: mod1Speed 0.5",
        "Grain: pad7Size 0.5, pad8Size 0.5",
        "Smear: pad7Jitter 0.5, pad8Jitter 0.5",
        "Loop: pad7Loop 0.3, pad8Loop 0.3",
        "Pitch: pad7Tune 0.29, pad8Tune 0.208",
        "Breathe: mod2Depth 1.0",
    ],
    "07-chopped-break": [
        "Chop: mod1Depth 1.0",
        "Scatter: mod2Depth 1.0",
        "Rate: mod1Speed 0.5",
        "Snare: pad2Tune 0.125, pad2Decay -0.03",
        "Kick: pad1Tune -0.083, pad1Start 0.02",
        "Swing: swing 0.3",
        "Pitch: tune 0.125",
        "Wide: pad4Pan 0.5, pad5Pan -0.5",
    ],
    "08-grain-cloud": [
        "Density: pad7Density 0.6, pad8Density 0.6, pad9Density 0.6",
        "Grain: pad7Size 0.5, pad8Size 0.5, pad9Size 0.5",
        "Scatter: pad7Jitter 0.5, pad8Jitter 0.5, pad9Jitter 0.5",
        "Stretch: pad7Speed -0.3, pad8Speed -0.3, pad9Speed -0.3",
        "Swell: pad7Attack 0.6, pad8Attack 0.6",
        "Spacing: pad7Spacing 0.5, pad8Spacing 0.5",
        "Drift: mod1Depth 1.0",
        "Width: pad7Spread 0.2, pad8Spread 0.2, pad9Spread 0.2",
    ],
    "09-spectral-metal": [
        "Ring: pad4Comb 0.4, pad5Comb 0.4, pad7Comb 0.4",
        "Sift: pad4Sift 0.5, pad5Sift 0.5, pad7Sift 0.5",
        "Smear: pad3Blur 0.6, pad7Blur 0.6",
        "Hiss: pad4Fill 0.6, pad5Fill 0.6",
        "Narrow: pad7Low 0.5, pad7High -0.5",
        "Formant: pad3Formant 0.25, pad7Formant 0.25",
        "Pitch: tune 0.125",
        "Swing: swing 0.25",
    ],
    "10-frozen-air": [
        "Freeze: pad7Speed -0.1, pad8Speed -0.1",
        "Blur: pad7Blur 0.15, pad8Blur 0.15",
        "Noise: pad7Fill 0.5, pad8Fill 0.5",
        "Band: pad7Low 0.5, pad8High -0.5",
        "Formant: pad7Formant 0.25, pad8Formant -0.25",
        "Shimmer: pad9Tune 0.5",
        "Drift: mod1Depth 1.0",
        "Width: pad7Pan -0.6, pad8Pan 0.6",
    ],
    "11-additive-bells": [
        "Stretch: pad7Inharmonic 0.4, pad8Inharmonic 0.4, pad9Inharmonic 0.4",
        "Odd: pad7OddEven -0.7, pad8OddEven -0.7",
        "Partials: pad7Partials -0.5, pad8Partials -0.5, pad9Partials -0.5",
        "Shift: pad7Shift 0.15, pad8Shift 0.15",
        "Steady: pad7Wobble -0.3, pad8Wobble -0.3, pad9Wobble -0.3",
        "Breath: pad7Noise 0.4, pad9Noise 0.4",
        "Formant: pad7Formant 0.25, pad8Formant 0.25",
        "Octave: pad9Tune 0.5",
    ],
    "12-partial-bass": [
        "Hollow: pad7OddEven -0.6, pad8OddEven -0.6",
        "Bright: pad7Partials 0.5, pad8Partials 0.5",
        "Growl: pad7Inharmonic 0.2, pad8Inharmonic 0.2",
        "Shift: pad7Shift 0.05",
        "Formant: pad7Formant -0.25, pad8Formant -0.25",
        "Sub: pad7Tune -0.5",
        "Noise: pad7Noise 0.5, pad8Noise 0.5",
        "Lead: pad9Tune 0.29, pad9Partials 0.5",
    ],
    "13-formant-toms": [
        "Formant: pad6Formant 0.4, pad8Formant 0.4",
        "Tune: pad6Tune -0.25, pad7Tune -0.25, pad8Tune -0.25",
        "Partials: pad6Partials -0.5, pad7Partials -0.5",
        "Ring: pad8Comb 0.5",
        "Decay: pad6Decay 0.4, pad7Decay 0.4",
        "Swing: swing 0.3",
        "Kick: pad1Tune -0.125, pad1Decay 0.2",
        "Wide: pad6Pan -0.5, pad7Pan 0.5",
    ],
    "14-glass-current": [
        "Drift: mod1Depth 1.0",
        "Glass: pad9Partials 0.34, pad9Inharmonic 0.13",
        "Bloom: pad8Blur 0.38, pad8Fill 0.2",
        "Hollow: pad9OddEven -0.56, pad8Sift 0.21",
        "Freeze: pad7Speed -0.12, pad8Speed -0.19, pad9Speed -0.22",
        "Wide: pad7Spread 0.38, pad8Pan -0.48, pad9Pan 0.48",
        "Shine: pad8Formant 0.18, pad9Formant 0.18",
        "Tail: pad7Release 0.31, pad8Release 0.46, pad9Release 0.32",
    ],
    "15-pressure-breaks": [
        "Sub: pad7Tune -0.5",
        "Rattle: pad8Jitter 0.35, pad8Size -0.36",
        "Rush: mod1Depth 1.0",
        "Throw: pad8Release 0.71, pad9Release 0.44",
        "Hiss: pad9Fill 0.18, pad9Blur 0.23",
        "Pull: pad2Tune -0.12, pad1Tune -0.08",
        "Scatter: pad8Spread 0.44, pad4Pan -0.32, pad5Pan 0.32",
        "Brake: pad7Speed -0.31, pad8Speed -0.39, pad9Speed -0.32",
    ],
}
KEPT = {"00-init"}


def design(stem: str, preset: dict) -> dict:
    """The kit with its macros as designed: its own routes (the Motion lanes it plays) first, then the macros'."""
    if stem in KEPT:
        return preset
    rest(values_of(preset))
    lines = MACROS[stem]
    return set_macros(preset, names_of(lines), own_routes(preset) + line_routes(lines))


if __name__ == "__main__":
    sys.exit(run_macros_main(PRESETS_DIR, design, slots=SLOTS, free=FREE, table=[*KEPT, *MACROS], exact=True))
