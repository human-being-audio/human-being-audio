#!/usr/bin/env python3
"""Write Vernier's factory presets and programs.txt, then give each its macros with assign_macros.py.

Run it from anywhere: python3 products/vernier/tools/build_presets.py
"""

from __future__ import annotations

import json
import re
import subprocess
import sys
from collections.abc import Sequence
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PRESETS_DIR = ROOT / "presets"

MOTION_FIELDS = (
    "On",
    "Rate",
    "Phase",
    "Depth",
    "Shape",
    "Follow",
    "Ratio",
    "Mode",
    "Hz",
    "Sustain",
    "Loop",
    "Feel",
    "Swing",
)
# Each modulator's defaults, as params.h's detail::lane calls give them: on, length, shape, mode, sustain, loop.
MOTION_DEFAULTS = {
    1: (True, "1 bar", "Sine", "Sync", 1.0, False),
    2: (False, "1/4", "Triangle", "Sync", 1.0, False),
    3: (False, "1/2", "Drift", "Free", 1.0, False),
    4: (False, "1/8", "Steps", "Sync", 1.0, False),
    5: (True, "1/2", "Custom", "Envelope", 0.55, True),
    6: (False, "1/4", "Custom", "Envelope", 1.0, False),
}


def motion_defaults(n: int) -> dict:
    on, rate, shape, mode, sustain, loop = MOTION_DEFAULTS[n]
    values = (on, rate, 0.0, 1.0, shape, "Own", "×1", mode, 0.5, sustain, loop, "Straight", 0.5)
    return {f"mod{n}{field}": value for field, value in zip(MOTION_FIELDS, values)}


# Every parameter a preset carries, in params.h's order, at its default (Quality and Touch Play stay with the session).
BASE = {
    **{f"macro{k}": 0.0 for k in range(1, 9)},
    "source": "Minor 9 Stab",
    "playMode": "Chromatic",
    "start": 0.0,
    "loopLength": 1.0,
    "loopXfade": 0.1,
    "direction": "Forward",
    "freeze": False,
    "tune": 0.0,
    "dacClock": 32000.0,
    "interp": "Cubic",
    "bits": 16.0,
    "muLaw": False,
    "recon": "Butterworth",
    "preamp": 0.12,
    "fine": 0.0,
    "subLevel": 0.0,
    "zModel": "Warm Tape LP",
    "zMorph": 0.0,
    "zFreq": 0.75,
    "zTransform": 0.5,
    "zDrive": 0.0,
    "zKeytrack": 0.5,
    "zPoles": "6-Pole",
    "zEnvAmt": 0.0,
    "ampAttack": 1.5,
    "ampDecay": 600.0,
    "ampSustain": 1.0,
    "ampRelease": 220.0,
    "fltAttack": 1.0,
    "fltDecay": 480.0,
    "fltSustain": 0.0,
    "fltRelease": 300.0,
    "busDrive": 0.1,
    "chorusMix": 0.0,
    "chorusDepth": 0.4,
    "chorusRate": 0.5,
    "delayMix": 0.0,
    "delayDiv": "1/8D",
    "delayFeedback": 0.4,
    "delayTone": 0.45,
    "roomMix": 0.0,
    "roomSize": 0.55,
    "roomShimmer": 0.0,
    "roomDamp": 0.4,
    "spread": 0.3,
    "drift": 0.1,
    "velToAmp": 0.6,
    "outputGain": 0.0,
    "timeMode": "Varispeed",
    "timeSpeed": 1.0,
    "timeGrain": 60.0,
    "timeSmooth": 0.7,
    "motion": 1.0,
    "mod1Speed": 1.0,
    "mod2Speed": 1.0,
    "startRnd": 0.0,
    "voiceMode": "Poly",
    "glideMode": "Legato",
    "glideMs": 15.0,
    "bendRange": "±2 st",
    "octave": 0.0,
    "subOctave": "-1 oct",
    "zeroLock": True,
    "scanMode": "Smooth",
    "delayPingPong": True,
    "limit": True,
    "ceiling": -0.5,
    "mod3Speed": 1.0,
    "mod4Speed": 1.0,
    "mod5Speed": 1.0,
    "mod6Speed": 1.0,
    "velToFilt": 0.25,
    "velToStart": 0.0,
    "timeFit": "Off",
    "sliceTrigger": "Gate",
    "sliceChoke": False,
    "endFade": 4.0,
    **{key: value for n in range(1, 7) for key, value in motion_defaults(n).items()},
}

LFO_CURVE = [[0.0, 1.0, 0.0, "smooth"], [0.5, -1.0, 0.0, "smooth"]]
# modulation.h's defaultModCurves(): Func 1 strikes, dips and rises to its loop point; Func 2 is four held steps.
CURVES = {
    "lane1Curve": LFO_CURVE,
    "lane2Curve": LFO_CURVE,
    "lane3Curve": LFO_CURVE,
    "lane4Curve": LFO_CURVE,
    "lane5Curve": [
        [0.0, -1.0, 0.0, "line"],
        [0.06, 1.0, -0.4, "line"],
        [0.22, -0.2, 0.3, "line"],
        [0.55, 0.5, 0.0, "smooth"],
        [0.8, -1.0, 0.0, "line"],
    ],
    "lane6Curve": [
        [0.0, 1.0, 0.0, "hold"],
        [0.25, -0.4, 0.0, "hold"],
        [0.5, 0.6, 0.0, "hold"],
        [0.75, -1.0, 0.0, "hold"],
    ],
}


def route(source: str, dest: str, amount: float) -> dict:
    return {"source": source, "dest": dest, "amount": amount}


PRESETS: list[dict] = []
# Where every factory preset starts, when it differs from a new instance. Bus drive sits after the DC blocker, so
# any amount of it leaves the output off centre.
HOUSE = {"busDrive": 0.0}
# Each preset's output trim in dB, measured with vn-render so the bank plays at one level.
LEVELS: dict[str, float] = {
    "Init": 1.1,
    "Midnight Reese": 0.7,
    "Dark Writhe": -5.2,
    "Steel Snarl": 4.9,
    "Halftime Vowel": -0.4,
    "Sub Pressure": 3.4,
    "Notch Squelch": -8.7,
    "Speaker Bounce": 5.0,
    "Rave Swoop": -1.3,
    "Jungle Rinse": 5.8,
    "Twelve Bit Rollers": 7.1,
    "Juke Stutter": 3.2,
    "Halftime Dust": -1.4,
    "Dub Break": 3.6,
    "Foundry Loop": 6.7,
    "Rust Machine": 9.3,
    "Reverse Roller": 3.7,
    "Sunrise Organ": 4.5,
    "Warehouse Stab": 2.6,
    "Basement Dub": 5.3,
    "Glass Tines": -2.0,
    "Club Organ": -3.5,
    "Whirl Stab": -0.6,
    "Vinyl Stab": 10.5,
    "Velvet Brass": -2.3,
    "Vowel Drift": -3.6,
    "Crystal Field": -5.4,
    "Bowed Haze": -3.8,
    "Velvet Strings": -4.7,
    "Metal Bloom": 6.2,
    "Hollow Mist": 1.7,
    "Glass Horizon": -3.9,
    "Ember Dusk": -1.7,
    "Siren Vowel": 0.5,
    "Buzz Window": -2.3,
    "Organ Cycle": 5.7,
    "Acid Cycle": 0.1,
    "Steel Scream": 9.2,
    "Bell Cycle": -0.3,
    "Choir Ghost": 3.6,
    "Pixel Reed": 2.2,
    "Frost Bells": -1.6,
    "Anvil Hit": -1.6,
    "Garage Chop": 4.3,
    "Glass Pluck": 3.8,
    "Notch Pluck": 5.4,
    "Wood Mallet": 8.4,
    "Crystal Ping": 3.1,
    "Rubber Pluck": -4.1,
    "Frozen Choir": -4.1,
    "Ice Cathedral": -4.1,
    "Broken Radio": -6.1,
    "Dust Grains": -4.6,
    "Rust Rain": 7.7,
    "Stepped Prism": -6.4,
    "Reverse Ghost": -4.8,
    "Abyss Drone": -7.0,
    "Glacier Stretch": -1.0,
    "Halftime Roller": -0.8,
    "Machine Stretch": -1.0,
}


def preset(
    name: str,
    category: str,
    params: dict,
    routes: Sequence[tuple[str, str, float]] = (),
    curves: dict | None = None,
) -> None:
    unknown = sorted(set(params) - set(BASE))
    if unknown:
        raise KeyError(f"{name}: no parameter {unknown}")
    level = {"outputGain": LEVELS[name]} if name in LEVELS else {}
    PRESETS.append(
        {
            "name": name,
            "category": category,
            "params": {**BASE, **HOUSE, **params, **level},
            "routes": [route(*r) for r in routes],
            "curves": {**CURVES, **(curves or {})},
        }
    )


# Shared shapes of a part of the bank: a voice's envelope and its space, written once.
MONO = {"voiceMode": "Mono", "glideMode": "Legato", "glideMs": 40.0}
LEGATO = {"voiceMode": "Legato", "glideMode": "Legato", "glideMs": 70.0}
SLICE = {
    "playMode": "Slice",
    "direction": "One Shot",
    "ampAttack": 0.5,
    "ampDecay": 600.0,
    "ampSustain": 1.0,
    "ampRelease": 60.0,
    "velToAmp": 0.45,
    "velToFilt": 0.0,
    "zKeytrack": 0.0,
    "spread": 0.0,
    "drift": 0.0,
}
PAD = {
    "playMode": "Wavescan",
    "ampAttack": 600.0,
    "ampDecay": 2000.0,
    "ampSustain": 0.85,
    "ampRelease": 1600.0,
    "velToAmp": 0.3,
    "chorusMix": 0.3,
    "roomMix": 0.3,
    "roomSize": 0.7,
    "spread": 0.6,
    "drift": 0.25,
}
PLUCK = {"ampAttack": 0.8, "ampSustain": 0.0, "ampRelease": 260.0, "fltSustain": 0.0}


def lfo(n: int, rate: str, shape: str = "Sine", mode: str = "Sync", **more) -> dict:
    return {
        f"mod{n}On": True,
        f"mod{n}Rate": rate,
        f"mod{n}Shape": shape,
        f"mod{n}Mode": mode,
        **{f"mod{n}{key[0].upper()}{key[1:]}": value for key, value in more.items()},
    }


# LFO 2 rests at depth 0, so it plays nothing until the preset's Wobble or Vibrato macro opens it.
def wobble(rate: str) -> dict:
    return lfo(2, rate, "Sine", depth=0.0)


VIBRATO = lfo(2, "1/4", "Sine", "Free", hz=5.5, depth=0.0)


preset("Init", "Init", {})

# ---- Bass: Reese, sub, neuro, acid and halftime weight, played F1..C2 and up -----------------------------------
preset(
    "Midnight Reese",
    "Bass",
    {
        **LEGATO,
        "source": "Reese Sub",
        "start": 0.1,
        "loopLength": 0.8,
        "loopXfade": 0.5,
        "dacClock": 24000.0,
        "bits": 14.0,
        "preamp": 0.25,
        "subLevel": 0.25,
        "subOctave": "0 oct",
        "zFreq": 0.5,
        "zEnvAmt": 0.12,
        "fltDecay": 300.0,
        "zKeytrack": 0.3,
        "ampRelease": 120.0,
        "chorusMix": 0.15,
        "spread": 0.0,
        **wobble("1/8"),
    },
    [("Wheel", "zFreq", 0.3), ("LFO 2", "zFreq", 0.3)],
)
preset(
    "Dark Writhe",
    "Bass",
    {
        **MONO,
        "source": "Dark Reese",
        "playMode": "Wavescan",
        "start": 0.2,
        "zModel": "Liquid LP-HP",
        "zFreq": 0.5,
        "zKeytrack": 0.4,
        "subLevel": 0.3,
        "subOctave": "0 oct",
        "ampRelease": 140.0,
        "chorusMix": 0.3,
        "chorusDepth": 0.5,
        "chorusRate": 0.3,
        **lfo(1, "2 bars"),
        **wobble("1/8"),
    },
    [("LFO 1", "zFreq", 0.12), ("Wheel", "zMorph", 0.4), ("LFO 2", "zFreq", 0.3)],
)
preset(
    "Steel Snarl",
    "Bass",
    {
        **MONO,
        "source": "Acid Harmonic",
        "playMode": "Wavescan",
        "start": 0.5,
        "dacClock": 22050.0,
        "bits": 10.0,
        "muLaw": True,
        "zModel": "Neuro Snarl",
        "zMorph": 0.3,
        "zFreq": 0.45,
        "zDrive": 0.35,
        "zPoles": "12-Pole",
        "zKeytrack": 0.5,
        "subLevel": 0.35,
        "subOctave": "0 oct",
        "ampRelease": 100.0,
        **lfo(5, "1/4", "Custom", "Envelope", loop=True, sustain=0.55),
        **wobble("1/8"),
    },
    [("Func 1", "zMorph", 0.35), ("Wheel", "zFreq", 0.3), ("LFO 2", "zFreq", 0.3)],
)
preset(
    "Halftime Vowel",
    "Bass",
    {
        **MONO,
        "source": "Formant Choir",
        "playMode": "Wavescan",
        "start": 0.0,
        "bits": 12.0,
        "zModel": "Talkbox",
        "zMorph": 0.2,
        "zFreq": 0.5,
        "zKeytrack": 0.6,
        "subLevel": 0.4,
        "subOctave": "0 oct",
        "ampRelease": 140.0,
        **lfo(1, "1/4", "Triangle"),
        **wobble("1/8"),
    },
    [("LFO 1", "zMorph", 0.35), ("Wheel", "start", 0.5), ("LFO 2", "zFreq", 0.3)],
)
preset(
    "Sub Pressure",
    "Bass",
    {
        **MONO,
        "source": "Sub Fold",
        "playMode": "Wavescan",
        "start": 0.06,
        "preamp": 0.25,
        "zFreq": 0.45,
        "zKeytrack": 0.4,
        "subLevel": 0.3,
        "subOctave": "0 oct",
        "ampRelease": 90.0,
        "spread": 0.0,
        "drift": 0.05,
        **wobble("1/8"),
    },
    [("Wheel", "start", 0.4), ("LFO 2", "start", 0.3)],
)
preset(
    "Notch Squelch",
    "Bass",
    {
        **LEGATO,
        "source": "Acid Harmonic",
        "playMode": "Wavescan",
        "start": 0.25,
        "zModel": "Acid 24-Notch",
        "zFreq": 0.35,
        "zTransform": 0.6,
        "zEnvAmt": 0.4,
        "zKeytrack": 0.6,
        "fltDecay": 220.0,
        "fltSustain": 0.1,
        "velToFilt": 0.5,
        "subLevel": 0.2,
        "subOctave": "0 oct",
        "ampRelease": 90.0,
        "delayMix": 0.12,
        "delayDiv": "1/8D",
        "delayFeedback": 0.35,
        **wobble("1/8"),
    },
    [("Wheel", "zMorph", 0.5), ("LFO 2", "zFreq", 0.25)],
)
preset(
    "Speaker Bounce",
    "Bass",
    {
        **MONO,
        "source": "Digital Organ",
        "playMode": "Wavescan",
        "start": 0.15,
        "zModel": "Sub Scoop",
        "zFreq": 0.5,
        "ampDecay": 350.0,
        "ampSustain": 0.35,
        "ampRelease": 80.0,
        "subLevel": 0.3,
        "subOctave": "0 oct",
        **wobble("1/8"),
    },
    [("Wheel", "start", 0.4), ("LFO 2", "zFreq", 0.3)],
)
preset(
    "Rave Swoop",
    "Bass",
    {
        **MONO,
        "source": "Rave Whirl",
        "loopXfade": 0.3,
        "dacClock": 20000.0,
        "bits": 12.0,
        "zFreq": 0.55,
        "zKeytrack": 0.5,
        "subLevel": 0.25,
        "subOctave": "0 oct",
        "ampRelease": 110.0,
        "chorusMix": 0.2,
        **wobble("1/8"),
    },
    [("Wheel", "tune", 0.5), ("LFO 2", "zFreq", 0.3)],
)

# ---- Breaks: the vault's loops sliced, C4 the first slice and each key the next -------------------------------
preset(
    "Jungle Rinse",
    "Breaks",
    {
        **SLICE,
        "source": "Jungle Break",
        "zFreq": 0.85,
        "preamp": 0.3,
        "roomMix": 0.08,
    },
    [("Velocity", "zFreq", 0.15)],
)
preset(
    "Twelve Bit Rollers",
    "Breaks",
    {
        **SLICE,
        "source": "Jungle Break",
        "dacClock": 26040.0,
        "bits": 12.0,
        "interp": "Hold",
        "recon": "Raw",
        "preamp": 0.35,
        "zFreq": 0.7,
    },
)
preset(
    "Juke Stutter",
    "Breaks",
    {
        **SLICE,
        "source": "Jungle Break",
        "direction": "Step",
        "loopLength": 0.35,
        "loopXfade": 0.05,
        "tune": 2.0,
        "dacClock": 20000.0,
        "bits": 12.0,
        "zFreq": 0.75,
        "delayMix": 0.12,
        "delayDiv": "1/16",
        "delayFeedback": 0.3,
    },
)
preset(
    "Halftime Dust",
    "Breaks",
    {
        **SLICE,
        "source": "Jungle Break",
        "tune": -5.0,
        "dacClock": 11025.0,
        "bits": 10.0,
        "muLaw": True,
        "recon": "Warm 12 dB",
        "zModel": "Liquid LP-HP",
        "zFreq": 0.6,
        "roomMix": 0.12,
        "timeMode": "Beats",
        "timeSpeed": 0.5,
        "timeSmooth": 0.85,
        "sliceTrigger": "One Shot",
        "sliceChoke": True,
    },
)
preset(
    "Dub Break",
    "Breaks",
    {
        **SLICE,
        "source": "Jungle Break",
        "dacClock": 24000.0,
        "bits": 14.0,
        "zFreq": 0.7,
        "delayMix": 0.3,
        "delayDiv": "1/8D",
        "delayFeedback": 0.45,
        "delayTone": 0.35,
        "roomMix": 0.15,
    },
)
preset(
    "Foundry Loop",
    "Breaks",
    {
        **SLICE,
        "source": "Industrial Loop",
        "zModel": "Peak Morph",
        "zMorph": 0.5,
        "zFreq": 0.5,
        "zTransform": 0.75,
        "preamp": 0.4,
    },
)
preset(
    "Rust Machine",
    "Breaks",
    {
        **SLICE,
        "source": "Industrial Loop",
        "dacClock": 8000.0,
        "bits": 8.0,
        "interp": "Hold",
        "recon": "Raw",
        "preamp": 0.5,
        "zFreq": 0.6,
    },
)
preset(
    "Reverse Roller",
    "Breaks",
    {
        **SLICE,
        "source": "Jungle Break",
        "direction": "Reverse",
        "loopXfade": 0.0,
        "dacClock": 28000.0,
        "zFreq": 0.75,
        "delayMix": 0.15,
        "delayDiv": "1/4",
        "delayFeedback": 0.3,
    },
)

# ---- Keys & Stabs: house and garage chords from one key, and keys to play as chords -----------------------------
preset(
    "Sunrise Organ",
    "Keys & Stabs",
    {
        "source": "Garage Organ",
        "direction": "One Shot",
        "dacClock": 30000.0,
        "bits": 14.0,
        "zFreq": 0.7,
        "ampDecay": 500.0,
        "ampSustain": 0.4,
        "ampRelease": 150.0,
        "chorusMix": 0.2,
        "roomMix": 0.12,
    },
)
preset(
    "Warehouse Stab",
    "Keys & Stabs",
    {
        "source": "Minor 9 Stab",
        "direction": "One Shot",
        "dacClock": 22050.0,
        "bits": 12.0,
        "zFreq": 0.55,
        "zEnvAmt": 0.3,
        "fltDecay": 250.0,
        "ampRelease": 160.0,
        "delayMix": 0.18,
        "delayDiv": "1/8D",
    },
)
preset(
    "Basement Dub",
    "Keys & Stabs",
    {
        "source": "Tine Dub Chord",
        "direction": "One Shot",
        "zFreq": 0.5,
        "ampDecay": 900.0,
        "ampSustain": 0.3,
        "ampRelease": 400.0,
        "chorusMix": 0.25,
        "delayMix": 0.4,
        "delayDiv": "1/4D",
        "delayFeedback": 0.6,
        "delayTone": 0.3,
        "roomMix": 0.25,
    },
)
preset(
    "Glass Tines",
    "Keys & Stabs",
    {
        "source": "Bell Glass",
        "playMode": "Wavescan",
        "start": 0.15,
        "ampDecay": 1200.0,
        "ampSustain": 0.25,
        "ampRelease": 400.0,
        "chorusMix": 0.3,
        **lfo(1, "1/8", "Sine"),
    },
    [("LFO 1", "outputGain", 0.06)],
)
preset(
    "Club Organ",
    "Keys & Stabs",
    {
        "source": "Digital Organ",
        "playMode": "Wavescan",
        "start": 0.55,
        "zEnvAmt": 0.25,
        "fltDecay": 60.0,
        "ampDecay": 300.0,
        "ampSustain": 0.6,
        "ampRelease": 120.0,
        "roomMix": 0.1,
    },
)
preset(
    "Whirl Stab",
    "Keys & Stabs",
    {
        "source": "Rave Whirl",
        "direction": "One Shot",
        "ampDecay": 300.0,
        "ampSustain": 0.0,
        "ampRelease": 200.0,
        "dacClock": 24000.0,
        "bits": 12.0,
        "roomMix": 0.2,
    },
)
preset(
    "Vinyl Stab",
    "Keys & Stabs",
    {
        "source": "Dusty Pad",
        "direction": "One Shot",
        "start": 0.15,
        "ampDecay": 450.0,
        "ampSustain": 0.0,
        "ampRelease": 250.0,
        "dacClock": 16000.0,
        "bits": 12.0,
        "recon": "Warm 12 dB",
    },
)
preset(
    "Velvet Brass",
    "Keys & Stabs",
    {
        "source": "Brass Sweep",
        "playMode": "Wavescan",
        "start": 0.35,
        "zFreq": 0.45,
        "zEnvAmt": 0.35,
        "fltDecay": 350.0,
        "ampAttack": 8.0,
        "ampDecay": 500.0,
        "ampSustain": 0.6,
        "ampRelease": 250.0,
        "chorusMix": 0.25,
    },
)

# ---- Pads: scan tables, Start scanning their frames --------------------------------------------------------------
preset(
    "Vowel Drift",
    "Pads",
    {
        **PAD,
        "source": "Formant Choir",
        "start": 0.2,
        "zFreq": 0.6,
        **lfo(1, "4 bars"),
    },
    [("LFO 1", "start", 0.3)],
)
preset(
    "Crystal Field",
    "Pads",
    {
        **PAD,
        "source": "Crystal Pad",
        "start": 0.4,
        "ampAttack": 400.0,
        "ampRelease": 2000.0,
        "roomMix": 0.4,
        "roomShimmer": 0.2,
        "roomSize": 0.75,
        **lfo(1, "2 bars"),
    },
    [("LFO 1", "start", 0.15)],
)
preset(
    "Bowed Haze",
    "Pads",
    {
        **PAD,
        "source": "Bowed Formant",
        "start": 0.3,
        "dacClock": 20000.0,
        "bits": 12.0,
        "zFreq": 0.55,
        **lfo(1, "4 bars", "Triangle", depth=0.5),
        **VIBRATO,
    },
    [("LFO 1", "zFreq", 0.3), ("LFO 2", "fine", 0.25)],
)
preset(
    "Velvet Strings",
    "Pads",
    {
        **PAD,
        "source": "Synth String",
        "start": 0.25,
        "ampAttack": 300.0,
        "ampRelease": 1200.0,
        "chorusMix": 0.6,
        "chorusDepth": 0.6,
        "chorusRate": 0.35,
        **VIBRATO,
    },
    [("LFO 2", "fine", 0.25)],
)
preset(
    "Metal Bloom",
    "Pads",
    {
        **PAD,
        "source": "Spectral Metal",
        "start": 0.5,
        "zModel": "Phase Shift",
        "ampAttack": 800.0,
        **lfo(1, "2 bars"),
    },
    [("LFO 1", "zFreq", 0.25)],
)
preset(
    "Hollow Mist",
    "Pads",
    {
        **PAD,
        "source": "Hollow Reed",
        "start": 0.6,
        "zModel": "Hollow Tube",
        "dacClock": 16000.0,
        "bits": 10.0,
        "muLaw": True,
        "ampAttack": 500.0,
        "roomMix": 0.35,
        "roomDamp": 0.6,
        **lfo(1, "2 bars"),
    },
    [("LFO 1", "start", 0.2)],
)
preset(
    "Glass Horizon",
    "Pads",
    {
        **PAD,
        "source": "Bell Glass",
        "start": 0.3,
        "zModel": "Swept Formant",
        "zFreq": 0.55,
        "delayMix": 0.1,
        "delayDiv": "1/4D",
        "roomShimmer": 0.2,
        **lfo(1, "2 bars"),
    },
    [("LFO 1", "zFreq", 0.15)],
)
preset(
    "Ember Dusk",
    "Pads",
    {
        **PAD,
        "source": "Brass Sweep",
        "start": 0.2,
        "dacClock": 9000.0,
        "bits": 10.0,
        "recon": "Warm 12 dB",
        "zFreq": 0.5,
        "ampAttack": 700.0,
        **lfo(1, "4 bars"),
        **VIBRATO,
    },
    [("LFO 1", "start", 0.35), ("LFO 2", "fine", 0.25)],
)

# ---- Leads: Loop Synth, a sliver of the source repeated at the note's pitch -----------------------------------
preset(
    "Siren Vowel",
    "Leads",
    {
        **LEGATO,
        "source": "Vocal Chop",
        "playMode": "Loop Synth",
        "start": 0.35,
        "loopLength": 0.004,
        "glideMs": 80.0,
        "delayMix": 0.2,
        "delayDiv": "1/8D",
        **lfo(1, "1 bar"),
        **VIBRATO,
    },
    [("LFO 1", "start", 0.15), ("LFO 2", "fine", 0.25)],
)
preset(
    "Buzz Window",
    "Leads",
    {
        **MONO,
        "source": "Reese Sub",
        "playMode": "Loop Synth",
        "start": 0.3,
        "loopLength": 0.01,
        "chorusMix": 0.25,
        **VIBRATO,
    },
    [("LFO 2", "fine", 0.25)],
)
preset(
    "Organ Cycle",
    "Leads",
    {
        **MONO,
        "source": "Garage Organ",
        "playMode": "Loop Synth",
        "start": 0.3,
        "loopLength": 0.008,
        "roomMix": 0.15,
        **VIBRATO,
    },
    [("LFO 2", "fine", 0.25)],
)
preset(
    "Acid Cycle",
    "Leads",
    {
        **LEGATO,
        "source": "Acid Harmonic",
        "playMode": "Loop Synth",
        "start": 0.3,
        "loopLength": 0.03125,
        "zModel": "Acid 24-Notch",
        "zFreq": 0.5,
        "zEnvAmt": 0.35,
        "fltDecay": 250.0,
    },
)
preset(
    "Steel Scream",
    "Leads",
    {
        **MONO,
        "source": "Spectral Metal",
        "playMode": "Loop Synth",
        "start": 0.5,
        "loopLength": 0.023,
        "bits": 10.0,
        "preamp": 0.5,
        **lfo(5, "1/2", "Custom", "Envelope", loop=True, sustain=0.55),
        **VIBRATO,
    },
    [("Func 1", "loopLength", 0.1), ("LFO 2", "fine", 0.25)],
)
preset(
    "Bell Cycle",
    "Leads",
    {
        **LEGATO,
        "source": "FM Metal Hit",
        "playMode": "Loop Synth",
        "start": 0.05,
        "loopLength": 0.002,
        "delayMix": 0.15,
        **lfo(1, "2 bars"),
        **VIBRATO,
    },
    [("LFO 1", "start", 0.15), ("LFO 2", "fine", 0.25)],
)
preset(
    "Choir Ghost",
    "Leads",
    {
        **LEGATO,
        "source": "Tape Choir",
        "playMode": "Loop Synth",
        "start": 0.5,
        "loopLength": 0.005,
        "chorusMix": 0.4,
        "roomMix": 0.2,
        **VIBRATO,
    },
    [("LFO 2", "fine", 0.25)],
)
preset(
    "Pixel Reed",
    "Leads",
    {
        **MONO,
        "source": "Hollow Reed",
        "playMode": "Loop Synth",
        "start": 0.1,
        "loopLength": 0.015625,
        "dacClock": 11025.0,
        "bits": 8.0,
        "interp": "Hold",
        "recon": "Raw",
        "glideMs": 0.0,
        **VIBRATO,
    },
    [("LFO 2", "fine", 0.25)],
)

# ---- Plucks & Hits -------------------------------------------------------------------------------------------
preset(
    "Frost Bells",
    "Plucks & Hits",
    {
        "source": "Glass Bells",
        "direction": "One Shot",
        "ampRelease": 600.0,
        "roomMix": 0.3,
        "roomShimmer": 0.15,
    },
)
preset(
    "Anvil Hit",
    "Plucks & Hits",
    {
        "source": "FM Metal Hit",
        "direction": "One Shot",
        "zModel": "Peak Morph",
        "zMorph": 0.5,
        "zFreq": 0.5,
        "zTransform": 0.75,
        "dacClock": 18000.0,
        "bits": 10.0,
        "preamp": 0.4,
        "ampRelease": 300.0,
        "roomMix": 0.15,
    },
)
preset(
    "Garage Chop",
    "Plucks & Hits",
    {
        **PLUCK,
        "source": "Vocal Chop",
        "direction": "One Shot",
        "start": 0.1,
        "ampDecay": 250.0,
        "ampRelease": 80.0,
        "zModel": "Vocal Ah-Ee",
        "zMorph": 0.3,
        "delayMix": 0.15,
        "delayDiv": "1/8",
    },
)
preset(
    "Glass Pluck",
    "Plucks & Hits",
    {
        **PLUCK,
        "source": "Bell Glass",
        "playMode": "Wavescan",
        "start": 0.4,
        "ampDecay": 350.0,
        "zFreq": 0.45,
        "zEnvAmt": 0.4,
        "fltDecay": 150.0,
        "delayMix": 0.15,
    },
)
preset(
    "Notch Pluck",
    "Plucks & Hits",
    {
        **PLUCK,
        "source": "Acid Harmonic",
        "playMode": "Wavescan",
        "start": 0.6,
        "zModel": "Acid 24-Notch",
        "zMorph": 0.2,
        "zEnvAmt": 0.5,
        "fltDecay": 120.0,
        "ampDecay": 260.0,
    },
)
preset(
    "Wood Mallet",
    "Plucks & Hits",
    {
        **PLUCK,
        "source": "Hollow Reed",
        "playMode": "Wavescan",
        "start": 0.75,
        "zModel": "Hollow Tube",
        "ampDecay": 220.0,
        "roomMix": 0.12,
    },
)
preset(
    "Crystal Ping",
    "Plucks & Hits",
    {
        **PLUCK,
        "source": "Crystal Pad",
        "playMode": "Wavescan",
        "start": 0.2,
        "zModel": "Peak Morph",
        "zMorph": 0.3,
        "zTransform": 0.85,
        "ampDecay": 300.0,
        "delayMix": 0.12,
    },
)
preset(
    "Rubber Pluck",
    "Plucks & Hits",
    {
        **PLUCK,
        "source": "Sub Fold",
        "playMode": "Wavescan",
        "start": 0.55,
        "zModel": "Liquid LP-HP",
        "zFreq": 0.4,
        "zEnvAmt": 0.4,
        "fltDecay": 160.0,
        "ampDecay": 280.0,
        "delayMix": 0.12,
        "delayDiv": "1/16",
    },
)

# ---- Textures: frozen grains, stepped windows, shimmer and wrecked converters -----------------------------------
preset(
    "Frozen Choir",
    "Textures",
    {
        "source": "Tape Choir",
        "start": 0.4,
        "freeze": True,
        "loopXfade": 0.5,
        "ampAttack": 400.0,
        "ampRelease": 2000.0,
        "roomMix": 0.45,
        "roomSize": 0.85,
        "roomShimmer": 0.15,
        **lfo(1, "8 bars"),
    },
    [("LFO 1", "start", 0.2)],
)
preset(
    "Ice Cathedral",
    "Textures",
    {
        "source": "Glass Bells",
        "start": 0.1,
        "loopLength": 0.3,
        "direction": "Ping-Pong",
        "ampAttack": 30.0,
        "ampRelease": 2500.0,
        "roomMix": 0.55,
        "roomSize": 0.9,
        "roomShimmer": 0.2,
        "delayMix": 0.2,
        "delayDiv": "1/4D",
    },
)
preset(
    "Broken Radio",
    "Textures",
    {
        "source": "Vocal Chop",
        "direction": "Step",
        "loopLength": 0.2,
        "dacClock": 4000.0,
        "bits": 6.0,
        "muLaw": True,
        "interp": "Hold",
        "recon": "Raw",
        "zModel": "Talkbox",
        **lfo(4, "1/8", "Steps"),
    },
    [("LFO 4", "start", 0.3)],
)
preset(
    "Dust Grains",
    "Textures",
    {
        "source": "Dusty Pad",
        "start": 0.3,
        "loopLength": 0.03,
        "loopXfade": 0.5,
        "direction": "Step",
        "startRnd": 0.4,
        "ampAttack": 200.0,
        "ampRelease": 1500.0,
        "roomMix": 0.3,
        **lfo(1, "4 bars"),
    },
    [("LFO 1", "start", 0.2)],
)
preset(
    "Rust Rain",
    "Textures",
    {
        "source": "Industrial Loop",
        "loopLength": 0.12,
        "direction": "Step",
        "zModel": "Metal Cavity",
        "zMorph": 0.5,
        "delayMix": 0.3,
        "delayFeedback": 0.55,
        "roomMix": 0.25,
    },
)
preset(
    "Stepped Prism",
    "Textures",
    {
        "source": "Crystal Pad",
        "playMode": "Wavescan",
        "scanMode": "Stepped",
        "start": 0.2,
        "ampAttack": 20.0,
        "ampRelease": 900.0,
        "delayMix": 0.25,
        "delayDiv": "1/8D",
        "roomMix": 0.2,
        **lfo(4, "1/8", "Steps"),
    },
    [("LFO 4", "start", 0.4)],
)
preset(
    "Reverse Ghost",
    "Textures",
    {
        "source": "Tape Choir",
        "direction": "Reverse",
        "start": 0.2,
        "loopLength": 0.6,
        "ampAttack": 200.0,
        "ampRelease": 1800.0,
        "delayMix": 0.35,
        "delayDiv": "1/4",
        "delayFeedback": 0.65,
        "roomMix": 0.4,
    },
)
preset(
    "Abyss Drone",
    "Textures",
    {
        **PAD,
        "source": "Dark Reese",
        "start": 0.6,
        "zFreq": 0.45,
        "ampAttack": 1500.0,
        "subLevel": 0.3,
        "subOctave": "0 oct",
        "roomShimmer": 0.2,
        **lfo(1, "8 bars"),
    },
    [("LFO 1", "zFreq", 0.3)],
)

preset(
    "Glacier Stretch",
    "Textures",
    {
        "source": "Tape Choir",
        "timeMode": "Stretch",
        "timeSpeed": 0.08,
        "timeGrain": 140.0,
        "timeSmooth": 1.0,
        "start": 0.25,
        "loopLength": 0.6,
        "loopXfade": 0.4,
        "ampAttack": 900.0,
        "ampRelease": 2500.0,
        "chorusMix": 0.25,
        "roomMix": 0.4,
        "roomSize": 0.85,
        "spread": 0.6,
        "drift": 0.15,
        **lfo(1, "8 bars"),
    },
    [("LFO 1", "timeSpeed", 0.15)],
)


# ---- Time: the whole break on one key fitted to four bars of the tempo, and a sound stretched to a still texture --
preset(
    "Halftime Roller",
    "Loops",
    {
        "source": "Jungle Break",
        "timeMode": "Beats",
        "timeFit": "4 bars",
        "timeSmooth": 0.75,
        "loopXfade": 0.0,
        "ampAttack": 0.5,
        "ampRelease": 80.0,
        "velToAmp": 0.3,
        "zKeytrack": 0.0,
        "zFreq": 0.8,
        "dacClock": 26040.0,
        "bits": 12.0,
        "preamp": 0.3,
        "spread": 0.0,
        "drift": 0.0,
        "roomMix": 0.08,
        "voiceMode": "Mono",
    },
    [("Wheel", "timeSpeed", -0.25)],
)
# The 90s sampler's stretch: short grains spliced with almost no crossfade, so the loop rings at the grain's rate.
preset(
    "Machine Stretch",
    "Loops",
    {
        "source": "Industrial Loop",
        "timeMode": "Stretch",
        "timeFit": "2 bars",
        "timeGrain": 35.0,
        "timeSmooth": 0.1,
        "loopXfade": 0.0,
        "ampAttack": 0.5,
        "ampRelease": 80.0,
        "velToAmp": 0.3,
        "zKeytrack": 0.0,
        "zFreq": 0.8,
        "dacClock": 26040.0,
        "bits": 12.0,
        "preamp": 0.3,
        "spread": 0.0,
        "drift": 0.0,
        "voiceMode": "Mono",
    },
)


def stem(index: int, name: str) -> str:
    return f"{index:02d}-" + re.sub(r"[^a-z0-9]+", "-", name.lower()).strip("-")


def document(item: dict) -> dict:
    return {
        "schemaVersion": 1,
        "product": "vernier",
        "name": item["name"],
        "category": item["category"],
        "params": item["params"],
        "macroNames": [],
        "modMatrix": item["routes"],
        "curves": item["curves"],
    }


def main() -> int:
    PRESETS_DIR.mkdir(parents=True, exist_ok=True)
    files = []
    for index, item in enumerate(PRESETS):
        path = PRESETS_DIR / f"{stem(index, item['name'])}.json"
        path.write_text(json.dumps(document(item), indent=4, ensure_ascii=False) + "\n", encoding="utf-8")
        files.append(path.name)
    stale = sorted(p.name for p in PRESETS_DIR.glob("*.json") if p.name not in files)
    for name in stale:
        (PRESETS_DIR / name).unlink()
    (PRESETS_DIR / "programs.txt").write_text("\n".join(files) + "\n", encoding="utf-8")
    print(f"Wrote {len(files)} presets and programs.txt")
    rewrite = [sys.executable, str(ROOT / "tools" / "assign_macros.py"), "--rewrite"]
    return subprocess.run(rewrite, check=False).returncode


if __name__ == "__main__":
    sys.exit(main())
