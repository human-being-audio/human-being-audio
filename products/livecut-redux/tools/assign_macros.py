#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The eight macros of every Livecut Redux factory preset, written for that preset.

TABLE holds them, keyed by preset file name: one line per macro, "Name: destination amount [response], ...",
where a destination is a parameter key from core/include/lc/params.h (every continuous parameter the table does
not keep out of reach) and each amount is the route's depth at full travel (-1..+1). How far that moves the
destination is its reach (params.h `modReach`; half the range where none is given, two octaves on a logarithmic
parameter): 0.5 of a chance or a mix, 2 repeats, 3.5 bars of phrase, 25 ms of Slice Attack, 12.5% of Swing, 1200 cents of
pitch, 3 octaves of cutoff, 15 dB of drive. Two routes to one destination add. An amount may be followed by a
response from RESPONSES, the shape the route reads the macro through.

A loose convention so a player finds their way around any preset fast:

  1      the main cut move: how hard it chops (stutter and repeats, rolls, bounce, fills, loop depth)
  2..7   what suits that preset: its effects (drive, filter, shift, comb, crusher, resonator), the gate, swing,
         reverse, gain spread, pitch spread, the procedure's own settings
  8      width (the cuts' pan spread) where the procedure pans its cuts, else Dry (the break blended back in);
         Room (the break's own tail brought up) on Loop Fold

The Perform presets (the old pad's programs) keep their pad's two axes on macros 1 and 2 where the axis is a
continuous parameter. Where an axis was a choice no route reaches (Cut's Density, Tape's Length, Loops' Loop), macro
1 takes another move.

Phrase Player drives the two pads directly on 1..4. Every matrix macro rests at 0, so a preset plays as designed until one is turned up. Loops, Rush and Tape cut no per-cut
gain, pan, pitch or gate and ship with every effect off, so SWITCHES turns on two effects in each at a mix of 0 (the
engine skips an effect at mix 0, so the render nulls exactly) for their macros to open. The macros take at most 13
of the matrix's 16 slots, so the player always has three free.

Usage: tools/assign_macros.py [--check | --rewrite] [--presets DIR]   (from products/livecut-redux)
  --check     every preset carries the table's macros: eight named, driving a pad or a route, leaving 3 slots free
  --rewrite   write the table's macros (and SWITCHES) into the presets
"""

import json
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import line_routes, main, names_of, own_routes, rest, set_macros

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
PARAMS_H = ROOT / "core" / "include" / "lc" / "params.h"
SLOTS = 16  # the matrix (lc/modulation.h: kModSlotCount)
FREE = 3  # slots every factory preset leaves for the player (kFreeSlotsInFactoryPresets)

# What a route reads the macro through: [x, y, tension, segment] points, x the macro's travel, y what it sends.
RESPONSES = {
    # Most of the move over the first half.
    "early": [[0, 0, 0, "smooth"], [0.45, 0.64, 0, "smooth"], [1, 1, 0, "line"]],
    # Most of the move over the second half.
    "late": [[0, 0, 0, "smooth"], [0.55, 0.32, 0, "smooth"], [1, 1, 0, "line"]],
    # Sub Anchor is off below 40 Hz: a route on this reaches 40 Hz at once and 100 Hz at the top.
    "anchor": [[0, 0, 0, "line"], [0.05, 0.4, 0, "line"], [1, 1, 0, "line"]],
}

# Effects turned on for a preset's macros, at a mix of 0 (the engine skips an effect at mix 0, so the preset nulls
# exactly at rest); their other settings are what the macros open them onto.
SWITCHES = {
    "pad-tape-stop": {
        "driveOn": True,
        "driveMode": "Drive",
        "driveDb": 6.0,
        "driveMix": 0.0,
        "shiftOn": True,
        "shiftMode": "Shift",
        "shiftHz": 2.0,
        "shiftMix": 0.0,
    },
    "pad-rush-drop": {
        "driveOn": True,
        "driveMode": "Digital Wrap",
        "driveDb": 12.0,
        "driveMix": 0.0,
        "shiftOn": True,
        "shiftMode": "Shift",
        "shiftHz": 0.0,
        "shiftRepeat": 600.0,
        "shiftMix": 0.0,
    },
    "pad-loop-fold": {
        "shiftOn": True,
        "shiftMode": "Shift",
        "shiftHz": 120.0,
        "shiftMix": 0.0,
        "transientOn": True,
        "transientSustain": 12.0,
        "transientTime": 120.0,
        "transientMix": 0.0,
    },
}

WIDTH = "Width: panMin -1, panMax 1"
DRY = "Dry: mix -1"
CHOKE = "Choke: gate -1"
SWING = "Swing: swing 1"

# Preset file name -> its eight macros, "Name: destination amount [response], ...".
PAD_AXES = json.loads(pathlib.Path(__file__).with_name("pad_axes.json").read_text())

TABLE = {
    "perform-phrase-player": [
        "Chance",
        "End",
        "Shape",
        "Depth",
        "Drive: driveMix 1",
        "Shift: shiftMix 1",
        "Punch: transientMix 1",
        DRY,
    ],
    "glitch-damped-comb-dub": [
        "Chop: repeatsMax 1, repeatsMin 0.5",
        "Tune: delayMax -1",
        "Damp: combFeedback -1",
        CHOKE,
        "Stutter: phraseMax -1, stutterArea 0.5",
        SWING,
        "Dub: delayMin 1, delayMax 1",
        DRY,
    ],
    "glitch-grain-cloud": [
        "Chance: flipChance 1",
        "Pattern: flipPattern 1",
        "Reach: flipReach 1",
        "Later: flipEnd 1",
        "Sampler: samplerMix 1",
        "Punch: transientMix 1",
        "Drive: driveMix 1",
        DRY,
    ],
    "glitch-rectifier-bode-shift": [
        "Bounce: bounce 1",
        "Shift: shiftHz 1",
        "Grit: driveDb 1",
        CHOKE,
        "Halftime: halftime 0.6 early",
        "Climb: shiftRepeat 1, shiftEnv 0.5",
        SWING,
        DRY,
    ],
    "glitch-ring-shift-metal": [
        "Drill: warpSlices -1",
        "Shift: shiftHz 1",
        "Dive: shiftEnv -1",
        "Soft: sliceAttack 0.6",
        "Warp: warpEven -1",
        "Climb: shiftRepeat 1",
        SWING,
        WIDTH,
    ],
    "glitch-vinyl-brake": [
        CHOKE,
        "Drag: tapeStart -1",
        "Ease: tapeEnd 1",
        "Reverse: reverse 1",
        "Ghost: ampMax -1",
        "Anchor: subAnchor 1 anchor",
        DRY,
        WIDTH,
    ],
    "glitch-warpcut-drill": [
        "Drill: warpEven 1, warpSlices -0.3",
        "Slices: warpSlices 1",
        "Soft: sliceAttack 0.6",
        "Warp: warpEven -1",
        "Rush: warpAccel -1",
        SWING,
        "Dive: pitchMin -1, pitchMax -0.5",
        DRY,
    ],
    "jungle-grain-octave-throw": [
        "Chance: flipChance 1",
        "Pattern: flipPattern -1",
        "Reach: flipReach -1",
        "Earlier: flipEnd -1",
        "Sampler: samplerMix 1",
        "Punch: transientMix 1",
        "Drive: driveMix 1",
        DRY,
    ],
    "jungle-break-chopper": [
        "Chop: stutterArea 1, repeatsMax 1 late",
        "Repeat: repeatsMin 1",
        CHOKE,
        SWING,
        "Ghost: ampMax -1, accent 1",
        "Reverse: reverse 1",
        "Plain: repeatsMax -1, stutter -0.5",
        DRY,
    ],
    "jungle-asym-tube-roller": [
        "Chop: repeatsMin 1, phraseMax -0.5",
        "Heat: driveDb 1",
        "Tight: transientSustain -1",
        CHOKE,
        "Snap: transientAttack 1, transientTime -1",
        SWING,
        "Ghost: ampMin -1, accent 1",
        DRY,
    ],
    "jungle-ghost-roll-16s": [
        "Roll: phraseMax -1",
        "Repeat: repeatsMin 1",
        CHOKE,
        SWING,
        "Ghost: ampMin -1, accent 1",
        "Plain: repeatsMax -1",
        "Reverse: reverse 1",
        DRY,
    ],
    "jungle-fill": [
        "Fills: phraseMax -1",
        "Busy: activity 0.44",
        CHOKE,
        SWING,
        "Pitch: pitchMin -1, pitchMax 1",
        "Soft: sliceAttack 0.6",
        "Ghost: ampMin -1, accent 1",
        "Width: panMin -0.65, panMax 0.65",
    ],
    "jungle-steppers-tight": [
        "Bounce: bounce 1",
        "Steady: bounce -1",
        "Halftime: halftime 1",
        CHOKE,
        SWING,
        "Ratchet: phraseMin -1, phraseMax -1, ratchet 0.7",
        "Soft: sliceAttack 0.6",
        DRY,
    ],
    "jungle-sub-safe-break": [
        "Bounce: bounce 1",
        "Steady: bounce -1",
        "Ratchet: phraseMax -1",
        CHOKE,
        SWING,
        "Halftime: halftime 0.5",
        "Ghost: ampMin -1, accent 1",
        DRY,
    ],
    "jungle-syncopated-reverse": [
        "Chop: repeatsMin 1, repeatsMax 0.5",
        "Stutter: phraseMax -1, stutterArea 0.5",
        CHOKE,
        SWING,
        "Soft: sliceAttack 0.6, gate -0.2",
        "Ghost: ampMin -1, accent 1",
        "Long: phraseMin 1, phraseMax 1",
        DRY,
    ],
    "neuro-grain-rivet-roll": [
        "Chance: flipChance 1",
        "Pattern: flipPattern -1",
        "Reach: flipReach -1",
        "Earlier: flipEnd -1",
        "Sampler: samplerMix 1",
        "Punch: transientMix 1",
        "Drive: driveMix 1",
        DRY,
    ],
    "neuro-crunch": [
        "Bounce: bounce 1",
        "Crunch: driveDb 1",
        "Nasal: filterMix 1",
        CHOKE,
        "Halftime: halftime 1",
        "Dark: filterCutoff -1",
        "Ratchet: phraseMax -1, ratchet 0.5",
        DRY,
    ],
    "neuro-digital-wrap-shred": [
        "Shred: activity 0.5, phraseMax -1",
        "Wrap: driveDb 1",
        "Tight: transientSustain -1",
        CHOKE,
        "Clean: driveChance -1",
        "Ghost: ampMax -1",
        SWING,
        WIDTH,
    ],
    "neuro-folded-break": [
        "Fills: phraseMax -1, activity 0.4",
        "Fold: driveDb 1",
        "Tight: transientSustain -1",
        CHOKE,
        "Clean: driveChance -1",
        SWING,
        "Ghost: ampMax -1",
        WIDTH,
    ],
    "neuro-resonant-sweep": [
        "Chop: repeatsMax 1, stutterArea 0.5",
        "Open: filterCutoff 1",
        "Sweep: filterRepeat 1",
        CHOKE,
        SWING,
        "Stutter: phraseMax -1",
        "Dark: filterCutoff -1",
        DRY,
    ],
    "neuro-soft-bounce-rail": [
        "Bounce: bounce 1",
        "Drive: driveDb 1",
        "Tight: transientSustain -1",
        CHOKE,
        "Halftime: halftime 1",
        "Dark: filterCutoff -1",
        "Ghost: ampMin -1",
        DRY,
    ],
    "neuro-sub-locked-filth": [
        "Drill: warpSlices -1",
        "Crush: bitsMax -1, bitsMin -0.3",
        "Thin: filterCutoff 1",
        "Warp: warpEven -1",
        "Soft: sliceAttack 0.6",
        "Alias: rateMax -1, rateMin -1",
        SWING,
        WIDTH,
    ],
    "neuro-transient-snap": [
        "Fills: phraseMax -1",
        "Drive: driveDb 1",
        "Tight: transientSustain -0.67",
        CHOKE,
        "Pitch: pitchMax 1",
        "Reverse: reverse 1",
        SWING,
        WIDTH,
    ],
    # More bounce changes nothing this preset plays, so macro 1 takes the Bounce axis the other way. Ratchet is the pad's
    # Y with every phrase a bar long, so each bar ends on a ratchet.
    "pad-bounce-climb": [
        "Steady: bounce -1",
        "Ratchet: phraseMax -1, ratchet 0.56, climb 0.5 late",
        CHOKE,
        "Reverse: reverse 1",
        SWING,
        "Long: phraseMin 1, phraseMax 1",
        "Soft: sliceAttack 0.6 late",
        WIDTH,
    ],
    "pad-cut-breaks": [
        "Chop: repeatsMin 1",
        "Edit: stutter 0.714, stutterArea 0.504, repeatsMax 0.5",
        CHOKE,
        SWING,
        "Soft: sliceAttack 0.6",
        "Reverse: reverse 1 late",
        "Ghost: ampMax -1",
        DRY,
    ],
    "pad-filter-sing": [
        "Open: filterCutoff 0.91, filterQ -0.2",
        "Ring: filterQ 0.6, tailLevel 0.52, tailDecay 0.5",
        CHOKE,
        "Repeat: repeatsMax 1",
        "Dark: filterCutoff -1",
        SWING,
        "Ghost: ampMin -1",
        DRY,
    ],
    "pad-glitch-stutter": [
        "Rate: activity 0.39 early, bitsMin -0.5 early, bitsMax -0.5 early",
        "Pitch: pitchMax 0.68",
        "Choke: fillGate -1",
        "Dive: pitchMin -1",
        SWING,
        "Long: phraseMin 1, phraseMax 1",
        DRY,
        WIDTH,
    ],
    "pad-loop-fold": [
        "Shift: shiftMix 1",
        "Unfold: loopDepth -1 early",
        "Metal: shiftMix 1, shiftHz 1",
        "Phaser: shiftMix 1, shiftHz -0.22",
        "Climb: shiftMix 1, shiftRepeat 1",
        "Loose: subAnchor -1",
        DRY,
        "Room: transientMix 1",
    ],
    # Short: at three beats of four the shortened roll has one step left up and two down.
    "pad-rush-drop": [
        "Push: rollCurve 0.44, rollPitch 1",
        "Short: rollBeats -1",
        "Drag: rollCurve -1, rollPitch -1",
        "Grit: driveMix 1",
        "Laser: shiftMix 1",
        SWING,
        "Crunch: driveMix 1, driveDb 1",
        DRY,
    ],
    "pad-suction-pump": [
        "Bright: filterCutoff 0.83",
        "Squeeze: squeeze 0.64, filterQ 0.25",
        CHOKE,
        "Repeat: repeatsMin 1",
        "Breathe: impactDecay 1 early",
        SWING,
        "Stutter: stutter 1",
        DRY,
    ],
    "pad-tape-stop": [
        "Sparse: tapeDensity -1",
        "Stops: tapeDensity 1",
        "Saturate: driveMix 1",
        "Wow: shiftMix 1, output 0.2",
        "Flutter: shiftMix 1, shiftHz 0.02",
        "Grind: driveMix 1, driveDb 1, output -0.3",
        "Anchor: subAnchor 1 anchor",
        DRY,
    ],
    "resonance-chordal": [
        "Bounce: bounce 1",
        "Chord: resonatorMix 1",
        "Halftime: halftime 1",
        CHOKE,
        "Ratchet: phraseMax -1",
        "Clear: resonatorMix -1",
        "Ghost: ampMax -1, accent 1",
        DRY,
    ],
    "resonance-dub-comb-ring": [
        "Chop: repeatsMax 1",
        "Ring: resonatorMix 1",
        "Tune: delayMax -1",
        "Choke: gate -1 early",
        "Damp: combFeedback -1",
        "Soft: sliceAttack 0.6 late",
        SWING,
        DRY,
    ],
    "resonance-phrygian-bell": [
        "Drill: warpSlices -1",
        "Bell: resonatorMix 1",
        "Dark: filterCutoff -1",
        "Soft: sliceAttack 0.6",
        "Warp: warpEven -1",
        SWING,
        "Reverse: reverse 1 early",
        WIDTH,
    ],
    "resonance-spectral-smear": [
        "Chop: repeatsMax 1, repeatsMin 0.5",
        "Ring: resonatorMix 1",
        "Smear: smear 1, spectralMix 0.5",
        CHOKE,
        "Clear: spectralMix -1",
        SWING,
        "Ghost: ampMin -1, accent 1",
        DRY,
    ],
}


# Variations on the same procedure keep its performance controls in familiar positions.
for variant, parent in {
    "manual-bass-relay": "pad-loop-fold",
    "manual-brake-lever": "pad-tape-stop",
    "manual-choke-chain": "pad-cut-breaks",
    "manual-finger-drills": "glitch-warpcut-drill",
    "manual-snare-button": "jungle-fill",
    "locked-box-step": "pad-cut-breaks",
    "locked-half-open": "pad-suction-pump",
    "locked-push-the-four": "pad-rush-drop",
    "breaks-jump-over-one": "jungle-fill",
    "breaks-folding-snare": "pad-loop-fold",
}.items():
    TABLE[variant] = TABLE[parent].copy()

# One-bar fills have no phrase length to shorten. Shape the fill itself.
for stem in ("manual-snare-button", "breaks-jump-over-one"):
    TABLE[stem][:3] = ["Space: phraseMax 1, phraseMin 0.55", "Reverse: reverse 1", "Choke: fillGate -1"]
TABLE["manual-choke-chain"][1] = "Open: stutter -1, stutterArea -1, repeatsMax -1"
TABLE["manual-finger-drills"][4] = "Fall: warpRitard 1, warpAccel -1, warpEven -0.75"
TABLE["locked-push-the-four"][1] = "Long: rollBeats 1"
TABLE["locked-push-the-four"][5] = "Fall: rollPitch -1, rollCurve -0.4"
TABLE["breaks-folding-snare"][5] = "Anchor: subAnchor 1 anchor"

for stem in PAD_AXES:
    TABLE[stem] = TABLE["perform-phrase-player"]


def pad_macros(params):
    """Keep the same hand positions across the live bank, with the right reach for each starting pitch."""
    lines = [
        f"Choke: padGate {-round(params['padGate'] * 0.82, 3)}",
        "Drop: padPitch -0.58",
        "Lift: padPitch 0.58",
        f"Fade: padDecay {1 - params['padDecay']:.2f}, sliceRelease 0.36",
        "Drive: driveMix 0.46",
        "Shift: shiftMix 0.92",
        "Punch: transientMix 1, transientAttack 0.4, driveMix 0.14",
        DRY,
    ]
    if params["padPitch"] <= -7:
        lines[1] = "Focus: padDepth 0.22, transientMix 0.65"
    if params["padPitch"] >= 7:
        lines[2] = "Octave: padPitch 0.42"
    if params["padMove1"] == "Quarter" and params["padMask1"] == 21845:
        lines[0] = "Soften: sliceAttack 1, padGate -0.85"
    if params["padMove1"] in ("Reverse", "Backspin"):
        lines[6] = "Brake: padPitch -0.38, shiftMix 0.6, shiftHz -0.6"
    if params["padMove1"] in ("Snare roll", "Kick roll"):
        lines[6] = "Smack: transientMix 1, driveMix 0.24, transientAttack 0.5"
    if params["padMove1"] in ("Stretch", "Scatter grains"):
        lines[6] = "Travel: padStretch -0.74"
    if params["padClock"] == "Groove":
        lines[5] = "Tight: padGroove -1, padGate -0.42, padDecay 0.55"
    if params["padDepth"] <= 0.65:
        lines[6] = "Bloom: padDepth 0.5"
    return lines


for path in PRESETS.glob("*.json"):
    params = json.loads(path.read_text())["params"]
    if params.get("padMode"):
        TABLE[path.stem] = pad_macros(params)


def destinations():
    """Every key a route may name: the continuous parameters of params.h's table that are not kept out of reach."""
    text = re.sub(r"//[^\n]*", "", PARAMS_H.read_text())
    table = text[text.index("makeParamTable()") :]
    keys = [
        m.group(1)
        for m in re.finditer(r'detail::(?:amount|ranged|whole|modSpeed)\(\s*P::\w+,\s*"(\w+)"', table)
        if "unrouted(" not in table[max(0, m.start() - 20) : m.start()]
    ]
    # A lane's rows (hba/core/lane_params.h): its continuous fields, in the order kLaneOrder names them.
    order = text[text.index("kLaneOrder{") :]
    order = order[: order.index("}")]
    continuous = {"phase": "Phase", "depth": "Depth", "hz": "Hz", "sustain": "Sustain", "swing": "Swing"}
    fields = [continuous[f] for f in re.findall(r"LaneField::(\w+)", order) if f in continuous]
    keys += [f"mod{n}{field}" for n in (1, 2) for field in fields]
    return set(keys)


def rewritten(stem, preset):
    preset["params"].update(SWITCHES.get(stem, {}))
    rest(preset["params"])
    for k, value in enumerate(PAD_AXES.get(stem, ()), 1):
        preset["params"][f"macro{k}"] = value
    return set_macros(preset, names_of(TABLE[stem]), own_routes(preset) + line_routes(TABLE[stem], RESPONSES))


if __name__ == "__main__":
    sys.exit(
        main(
            PRESETS,
            rewritten,
            slots=SLOTS,
            free=FREE,
            table=TABLE,
            pad_axes=PAD_AXES,
            dests=destinations(),
            errors=[f"{stem}: switches for a preset not in the table" for stem in SWITCHES if stem not in TABLE],
        )
    )
