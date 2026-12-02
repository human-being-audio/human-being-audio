#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""One-off: converts Livecut Redux 2.1 presets to the studio kit's format (core/include/lc/preset.h, version 3).

Kept for the record of how each old preset became its new one. Run from anywhere:

  python3 products/livecut-redux/tools/migrate_presets.py [--from DIR] [--to DIR]

Classic presets map key by key (the old IDs in src/Parameters.h at Livecut Redux 2.1, the new keys in lc/params.h);
Swing's 50..75 becomes 0.5..0.75, and a seed above 16 becomes the 16 that 2.1 held it to (it played that one). Pad presets ("surface": "Pad") become ordinary presets that play what their pad
program played at their saved X/Y, as engine::mapPad (src/engine/PadPrograms.cpp) set it: the procedure, grid,
seed, cut settings, crusher, Impact filter, tape stops and phrases of one or two bars; Suction is the filter type of
that name, its squeeze 0.85 * Y and its cutoff the band's centre 120 * (5000 / 120)^X; Filter is Sweep with its
tail. They play Always (cutting as soon as the host plays) rather than waiting for a touch; their category is
Perform. Every preset gets its eight macros at 0, no macro names and no routes (a later step assigns macros).

A file already in the new format is left as it is.
"""

import argparse
import json
import math
import pathlib
import struct
import sys

HERE = pathlib.Path(__file__).resolve().parent
PRESETS = HERE.parent / "presets"


def f32(v):
    """The float32 nearest v, as a Python float."""
    return struct.unpack("f", struct.pack("f", float(v)))[0]


def clean(v):
    """A float as the shortest decimal that reads back as the same float32 (the C++ serialiser's cleanFloat)."""
    f = f32(v)
    text = "%.9g" % f
    for digits in range(1, 10):
        text = "%.*g" % (digits, f)
        if f32(float(text)) == f:
            break
    return float(text)


# Old Classic key -> new key, value transform. In the new table's order.
CLASSIC = [
    ("procedure", "procedure", None),
    ("subdivision", "grid", None),
    ("wet", "mix", clean),
    ("outputTrim", "output", clean),
    ("minPhraseBars", "phraseMin", clean),
    ("maxPhraseBars", "phraseMax", clean),
    ("seed", "seed", lambda v: clean(min(max(v, 1), 16))),  # 2.1 held its seed to 1..16
    ("fade", "fade", clean),
    ("duty", "gate", clean),
    ("fillDuty", "fillGate", clean),
    ("swing", "swing", lambda v: clean(v / 100.0)),
    ("accent", "accent", clean),
    ("stutterChance", "stutter", clean),
    ("stutterArea", "stutterArea", clean),
    ("minRepeats", "repeatsMin", clean),
    ("maxRepeats", "repeatsMax", clean),
    ("straightChance", "warpSlices", clean),
    ("regularChance", "warpEven", clean),
    ("ritardChance", "warpRitard", clean),
    ("accel", "warpAccel", clean),
    ("activity", "activity", clean),
    ("bounceChance", "bounce", clean),
    ("ratchetChance", "ratchet", clean),
    ("climb", "climb", clean),
    ("halftimeChance", "halftime", clean),
    ("minAmp", "ampMin", clean),
    ("maxAmp", "ampMax", clean),
    ("minPan", "panMin", clean),
    ("maxPan", "panMax", clean),
    ("minPitch", "pitchMin", clean),
    ("maxPitch", "pitchMax", clean),
    ("impactFilterCutoff", "filterCutoff", clean),
    ("impactFilterQ", "filterQ", clean),
    ("impactDriveDb", "driveDb", clean),
    ("fractureFrequencyHz", "shiftHz", clean),
    ("resonanceMix", "resonatorMix", clean),
    ("resonanceFreeze", "freeze", None),
    ("hold", "hold", None),
    ("subAnchor", "subAnchor", clean),
    ("limiter", "limiter", None),
    ("reverseChance", "reverse", clean),
    ("crusher", "crusher", None),
    ("comb", "comb", None),
    ("mode", "mode", None),
    ("attackAlign", "attackAlign", None),
    ("attackThreshold", "attackThreshold", clean),
    ("minBits", "bitsMin", clean),
    ("maxBits", "bitsMax", clean),
    ("minRate", "rateMin", clean),
    ("maxRate", "rateMax", clean),
    ("combType", "combType", None),
    ("combFeedback", "combFeedback", clean),
    ("minDelay", "delayMin", clean),
    ("maxDelay", "delayMax", clean),
    ("impactFilterEnabled", "filterOn", None),
    ("impactFilterType", "filterType", None),
    ("impactFilterChance", "filterChance", clean),
    ("impactFilterEnvOctaves", "filterEnv", clean),
    ("impactFilterRepeatOctaves", "filterRepeat", clean),
    ("impactFilterMix", "filterMix", clean),
    ("impactDriveEnabled", "driveOn", None),
    ("impactDriveMode", "driveMode", None),
    ("impactDriveChance", "driveChance", clean),
    ("impactDriveEnvDb", "driveEnv", clean),
    ("impactDriveRepeatDb", "driveRepeat", clean),
    ("impactDriveMix", "driveMix", clean),
    ("impactTransientEnabled", "transientOn", None),
    ("impactTransientChance", "transientChance", clean),
    ("impactTransientAttackDb", "transientAttack", clean),
    ("impactTransientSustainDb", "transientSustain", clean),
    ("impactTransientTimeMs", "transientTime", clean),
    ("impactTransientMix", "transientMix", clean),
    ("impactAttackMs", "impactAttack", clean),
    ("impactDecayMs", "impactDecay", clean),
    ("fractureProcedure", "reader", lambda v: {"Classic": "Cut", "GrainCut": "Grain", "TapeCut": "Tape"}[v]),
    ("fractureActivity", "grainActivity", clean),
    ("fractureGrainSizeMs", "grainSize", clean),
    ("fractureGrainDensity", "grainDensity", clean),
    ("fractureGrainPositionSpreadMs", "grainSpread", clean),
    ("fractureGrainPitchSpreadCents", "grainPitch", clean),
    ("fractureGrainPanSpread", "grainPan", clean),
    ("fractureTapeStartSpeed", "tapeStart", clean),
    ("fractureTapeEndSpeed", "tapeEnd", clean),
    ("fractureTapeCurve", "tapeCurve", None),
    ("fractureTapeCycle", "tapeCycle", None),
    ("fractureTapeAlternate", "tapeAlternate", None),
    ("fractureFrequencyEnabled", "shiftOn", None),
    ("fractureFrequencyMode", "shiftMode", lambda v: {"Ring": "Ring", "Frequency Shift": "Shift"}[v]),
    ("fractureFrequencyChance", "shiftChance", clean),
    ("fractureFrequencyEnvHz", "shiftEnv", clean),
    ("fractureFrequencyRepeatHz", "shiftRepeat", clean),
    ("fractureFrequencyMix", "shiftMix", clean),
    ("resonanceEnabled", "resonatorOn", None),
    ("resonanceRootHz", "resonatorRoot", clean),
    ("resonanceDecayMs", "resonatorDecay", clean),
    ("resonanceExcitationDb", "resonatorExcite", clean),
    ("resonanceInterval1", "interval1", clean),
    ("resonanceInterval2", "interval2", clean),
    ("resonanceInterval3", "interval3", clean),
    ("resonanceInterval4", "interval4", clean),
    ("resonanceWeight1", "weight1", clean),
    ("resonanceWeight2", "weight2", clean),
    ("resonanceWeight3", "weight3", clean),
    ("resonanceWeight4", "weight4", clean),
    (
        "resonanceOrder",
        "effectOrder",
        lambda v: {
            "Impact > Resonator > Frequency": "Impact, Resonator, Shift",
            "Resonator > Impact > Frequency": "Resonator, Impact, Shift",
            "Impact > Frequency > Resonator": "Impact, Shift, Resonator",
        }[v],
    ),
    ("resonanceSpectralEnabled", "spectral", None),
    ("resonanceSmearMs", "smear", clean),
    ("resonanceSpectralMix", "spectralMix", clean),
]
# Old keys with no new home in a Classic preset: the pad's, and the surface itself.
PAD_ONLY = {"surface", "padProgram", "padX", "padY", "padTouch", "padHold", "padQuantize", "padStraight"}

GRID = {6: "6", 8: "8", 12: "12", 16: "16", 18: "18", 24: "24", 32: "32"}
BEATS = {0.5: "1/2 beat", 1.0: "1 beat", 2.0: "2 beats", 4.0: "4 beats"}
LOOPS = ["1 bar", "1/2 bar", "1/4 bar"]


def lerp(a, b, t):
    return a + (b - a) * t


def pad_zone(value, zones):
    if zones <= 1:
        return 0
    return min(int(min(max(value, 0.0), 1.0) * zones), zones - 1)


def map_pad(program, x, y):
    """engine::mapPad(program, x, y, {}) as new parameters (src/engine/PadPrograms.cpp). x and y are float32."""
    p = {"phraseMin": 1.0, "phraseMax": 2.0}
    if program == "Cut":
        units = [8, 16, 32][pad_zone(x, 3)]
        p.update(procedure="CutProc11", seed=101.0, grid=GRID[units])
        p.update(stutter=clean(lerp(0.05, 0.9, y)), stutterArea=clean(lerp(0.2, 0.8, y)))
        p.update(repeatsMin=0.0, repeatsMax=float(round_half_away(lerp(0, 3, y))))
    elif program == "Bounce":
        p.update(procedure="Bounce", seed=202.0, grid=GRID[16])
        p.update(bounce=clean(min(x / 0.85, 1.0)), halftime=clean(0.5 if x >= 0.85 else 0.0))
        p.update(ratchet=clean(y), climb=float(round_half_away(lerp(0, 12, y))))
    elif program == "Glitch":
        units = [16, 32][pad_zone(x, 2)]
        p.update(procedure="SQPusher", seed=303.0, grid=GRID[units], activity=clean(lerp(0.3, 0.95, x)))
        bits = f32(lerp(24, 6, x))
        p.update(crusher=True, bitsMin=clean(bits), bitsMax=clean(bits))
        # Float arithmetic, as the engine's: -2400.f * (.5f - y), 2400.f * (y - .5f).
        p.update(pitchMin=clean(f32(-2400.0 * f32(0.5 - y))) if y < 0.5 else 0.0)
        p.update(pitchMax=clean(f32(2400.0 * f32(y - 0.5))) if y >= 0.5 else 0.0)
    elif program == "Suction":
        p.update(procedure="CutProc11", seed=404.0, grid=GRID[16], stutter=0.25, stutterArea=0.5)
        p.update(repeatsMin=0.0, repeatsMax=1.0)
        centre = 120.0 * math.pow(5000.0 / 120.0, x)
        p.update(filterOn=True, filterType="Suction", filterChance=1.0, filterMix=1.0)
        p.update(filterCutoff=clean(centre), squeeze=clean(0.85 * y), filterQ=clean(0.707 + 1.8 * y))
        p.update(filterEnv=1.5, impactAttack=1.0, impactDecay=180.0)
    elif program == "Filter":
        p.update(procedure="CutProc11", seed=505.0, grid=GRID[16], stutter=0.5, stutterArea=0.5)
        p.update(repeatsMin=0.0, repeatsMax=0.0)
        bass = min(1.0, 0.15 + 0.85 * x / 0.4)
        p.update(filterOn=True, filterType="Sweep", filterChance=1.0, filterMix=1.0)
        p.update(filterCutoff=clean(200.0 * math.pow(90.0, x)))
        p.update(filterQ=clean(0.707 + 2.3 * y * (1.0 - 0.5 * x) * bass))
        p.update(tailLevel=clean(y), tailDecay=clean(200.0 + 1000.0 * y))
    elif program == "Tape":
        lengths = [0.5, 1.0, 2.0, 4.0]
        p.update(procedure="CutProc11", seed=606.0, grid=GRID[16], reader="Tape", tapeLayout="Stops")
        p.update(tapeStop=BEATS[lengths[min(int(f32(4.0 * x)), 3)]], tapeDensity=clean(f32(4.0 * y)))
    elif program == "Rush":
        lengths = [1.0, 2.0, 3.0, 4.0]
        curve = 2.0 * x - 1.0
        p.update(procedure="Rush", seed=808.0, grid=GRID[16])
        p.update(rollBeats=lengths[min(int(f32(4.0 * y)), 3)], rollCurve=clean(curve), rollPitch=clean(500.0 * curve))
    elif program == "Loops":
        p.update(procedure="Loops", seed=707.0, grid=GRID[16])
        p.update(loopLength=LOOPS[pad_zone(x, 3)], loopDepth=float(min(int(f32(4.0 * y)), 3)))
    else:
        raise ValueError(f"unknown pad program {program!r}")
    return p


def round_half_away(v):
    return int(math.floor(v + 0.5)) if v >= 0 else -int(math.floor(-v + 0.5))


def migrate(old):
    params = {f"macro{k}": 0.0 for k in range(1, 9)}
    params["play"] = "Always"
    if old.get("surface", "Pad") == "Pad":
        x = f32(old.get("padX", 0.5))
        y = f32(old.get("padY", 0.5))
        params.update(map_pad(old.get("padProgram", "Cut"), x, y))
        params["quantize"] = old.get("padQuantize", "Beat")
        params["straight"] = bool(old.get("padStraight", False))
        # The pad kept the session's output, Sub Anchor, Limiter and processing configuration.
        for key, new, transform in CLASSIC:
            if key in ("wet", "outputTrim", "subAnchor", "limiter", "mode", "resonanceSpectralEnabled") and key in old:
                params[new] = transform(old[key]) if transform else old[key]
        if params.get("spectral"):
            params["spectralMix"] = 0.0  # the pad kept the stream's Spectral but played none of its wet
        category = "Perform"
    else:
        unknown = set(old) - {"name", "category"} - PAD_ONLY - {k for k, _, _ in CLASSIC}
        if unknown:
            raise ValueError(f"{old.get('name')}: unmapped keys {sorted(unknown)}")
        for key, new, transform in CLASSIC:
            if key in old:
                params[new] = transform(old[key]) if transform else old[key]
        category = old.get("category", "General")
    return {
        "format": "livecut-redux-preset",
        "version": 3,
        "name": old["name"],
        "category": category,
        "params": params,
        "macroNames": [""] * 8,
        "modMatrix": [],
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--from", dest="source", default=str(PRESETS), help="the old presets")
    ap.add_argument("--to", dest="target", default=str(PRESETS), help="where the new ones go")
    args = ap.parse_args()
    source, target = pathlib.Path(args.source), pathlib.Path(args.target)
    target.mkdir(parents=True, exist_ok=True)
    for path in sorted(source.glob("*.json")):
        old = json.loads(path.read_text())
        if old.get("format") == "livecut-redux-preset":
            print(f"{path.name}: already migrated")
            continue
        new = migrate(old)
        (target / path.name).write_text(json.dumps(new, indent=4) + "\n")
        print(f"{path.name}: {old.get('surface', 'Pad')} -> {new['category']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
