#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Give every Pole Field factory preset its own eight macros.

Each preset's macros are written for its cube and its sound. Macro 1 is its main tone move: a turn through the
cube toward the corner that changes this preset most, named for that corner (Bite, Radio, Vowel, Rip, Clang,
Marimba...). Macro 8 is its width (Spread, with a little Mix where Spread alone barely moves it; Narrow on the
presets already spread wide, Dry where the filterbank works on the mid alone). Between them the moves that are
Pole Field's own: a second turn through the cube, Freq (Sink, Lift, Throat, Size), Transform (Hollow and Carve
pull each zero onto its pole; Edge and Twist push it away), the drive through the preset's own shaper (Fold, Heat,
Crunch, Wrap, Shred, Bounce), audio-rate FM (Grit, Buzz, Robot, Shimmer), the Motion modulators' speed and depth
(Rush, Churn, Tide, Drift), the sub split (Weight), the sub's phase against the body (Phase), and resonance
(Damp, Smooth, Ring).

Every macro rests at 0 so the preset sounds as designed until moved, leaves at least 4 of the 32 matrix slots
free, and is trimmed (outputGain) so it stays within +3 dB of rest (.claude/skills/hba-preset-macros).

Usage: tools/assign_macros.py [--check | --rewrite]   (from products/pole-field)
"""

import json
import pathlib
import sys

PRESETS = pathlib.Path(__file__).resolve().parent.parent / "presets"
SLOTS = 32
FREE = 4
NAME_LENGTH = 9

# Opens over the first half and keeps going in the second (a response map: x, y, tension, segment).
EARLY = [[0.0, 0.0, 0.0, "smooth"], [0.45, 0.64, 0.0, "smooth"], [1.0, 1.0, 0.0, "line"]]
# Holds back over the first half, then arrives.
LATE = [[0.0, 0.0, 0.0, "smooth"], [0.55, 0.32, 0.0, "smooth"], [1.0, 1.0, 0.0, "line"]]

# The destinations a route may name (products/pole-field/core/include/pf/params.h: every continuous parameter but
# the macros; the cube, topology, poles, routing, shaper, drive position, sub lock, limit, quality, glide and every
# on/shape/length choice are not destinations).
VALID_DESTS = {
    "morphX", "morphY", "morphZ", "freq", "res", "transform", "spread", "mix", "drive", "asym", "fmAmount",
    "subSplit", "fit", "inputGain", "outputGain", "ceiling", "motion", "envSens", "envAttack", "envRelease",
    *(f"mod{m}{f}" for m in range(1, 5) for f in ("Speed", "Phase", "Depth", "Hz", "Sustain", "Swing")),
}


def m(name, **moves):
    return (name, moves)


# Preset file -> its eight macros, each (name, {dest: amount | (amount, map)}).
MACROS = {
    # ---- Neuro ----
    "acid-hollow.json": [
        m("Bite", morphX=0.8, morphY=0.8, outputGain=0.15),
        m("Scream", morphZ=1.0, morphX=(0.4, LATE)),
        m("Fold", drive=1.0, outputGain=-0.2),
        m("Hollow", transform=-0.8, outputGain=0.08),
        m("Sink", freq=-0.125),
        m("Rush", mod1Speed=0.5, mod2Speed=0.5),
        m("Grit", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "asym-tube-subterranean.json": [
        m("Bore", morphY=1.0, morphZ=1.0),
        m("Edge", transform=0.8),
        m("Sink", freq=-0.125),
        m("Grit", drive=1.0, asym=(1.0, LATE), outputGain=-0.15),
        m("Rush", mod1Speed=0.5, mod2Speed=0.5),
        m("Smooth", res=-1.0),
        m("Weight", subSplit=1.0, outputGain=0.06),
        m("Width", spread=1.0),
    ],
    "async-neuro-chew.json": [
        m("Razor", morphY=1.0, morphZ=1.0),
        m("Notch", morphX=1.0, morphZ=1.0),
        m("Fold", drive=1.0, outputGain=-0.2),
        m("Twist", transform=0.8),
        m("Churn", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE), mod3Speed=(0.5, LATE)),
        m("Sink", freq=-0.125),
        m("Grit", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "buchla-serpent.json": [
        m("Scream", morphY=1.0, morphZ=0.6),
        m("Throat", morphX=-1.0, morphZ=0.6),
        m("Fold", drive=1.0, outputGain=-0.2),
        m("Carve", transform=-0.8, outputGain=0.12),
        m("Churn", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE), mod3Speed=(0.5, LATE)),
        m("Sink", freq=-0.125),
        m("Weight", subSplit=1.0),
        m("Width", spread=1.0),
    ],
    "mid-only-growl.json": [
        m("Bite", morphX=0.7, morphY=0.7, outputGain=0.1),
        m("Scream", morphZ=1.0),
        m("Growl", drive=1.0, outputGain=-0.2),
        m("Hollow", transform=-0.8, outputGain=0.12),
        m("Churn", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE)),
        m("Sink", freq=-0.125, outputGain=-0.08),
        m("Smooth", res=-1.0),
        m("Width", spread=1.0),
    ],
    "neuro-chew.json": [
        m("Comb", morphX=1.0, morphY=-1.0),
        m("Razor", morphY=1.0, morphZ=1.0),
        m("Hollow", transform=-0.8, outputGain=0.15),
        m("Sink", freq=-0.125),
        m("Snarl", drive=1.0, res=(0.3, LATE), outputGain=-0.2),
        m("Smooth", res=-1.0),
        m("Grit", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "reese-jaw-split.json": [
        m("Hollow", morphX=-1.0, morphZ=-1.0),
        m("Scream", morphX=1.0, morphZ=1.0, morphY=(0.4, LATE)),
        m("Twist", transform=0.8),
        m("Fold", drive=1.0, outputGain=-0.2),
        m("Sink", freq=-0.125),
        m("Churn", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE), mod3Speed=(0.5, LATE)),
        m("Weight", subSplit=1.0, outputGain=0.08),
        m("Width", spread=1.0),
    ],
    "sine-fold-reese.json": [
        m("Chest", morphY=-1.0, morphZ=-1.0),
        m("Notch", morphX=1.0, morphZ=-0.6),
        m("Twist", transform=0.8),
        m("Fold", drive=1.0, outputGain=-0.2),
        m("Sink", freq=-0.125),
        m("Smooth", res=-1.0),
        m("Weight", subSplit=1.0, outputGain=0.08),
        m("Width", spread=1.0),
    ],
    "subterranean-drift.json": [
        m("Chest", morphY=-1.0, morphZ=-1.0),
        m("Notch", morphX=1.0, morphZ=-1.0),
        m("Hollow", transform=-0.8, outputGain=0.18),
        m("Sink", freq=-0.125),
        m("Heat", drive=1.0, outputGain=-0.15),
        m("Smooth", res=-1.0),
        m("Grit", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    # ---- Breaks ----
    "amen-mangler.json": [
        m("Radio", morphX=1.0, morphY=-0.6),
        m("Lofi", morphZ=1.0, morphX=0.5),
        m("Fold", drive=1.0, outputGain=-0.1),
        m("Carve", transform=-0.8, outputGain=0.2),
        m("Tune", freq=-0.125),
        m("Damp", res=-1.0),
        m("Thump", subSplit=-1.0, outputGain=-0.1),
        m("Width", spread=1.0),
    ],
    "break-mid-punch.json": [
        m("Radio", morphX=1.0, morphY=-0.6),
        m("Crisp", morphY=1.0, morphX=0.6),
        m("Punch", transform=0.8),
        m("Heat", drive=1.0, outputGain=-0.25),
        m("Tune", freq=0.125),
        m("Phase", fit=(1.0, EARLY), outputGain=(0.15, EARLY)),
        m("Lofi", morphZ=1.0, morphX=0.8),
        m("Dry", mix=-1.0),
    ],
    "halftime-stomp.json": [
        m("Reveal", morphX=-1.0, morphZ=1.0),
        m("Mud", morphX=1.0, morphY=1.0),
        m("Crush", drive=1.0, outputGain=-0.2),
        m("Hollow", transform=-0.8, outputGain=0.12),
        m("Sink", freq=-0.125),
        m("Ring", res=1.0),
        m("Weight", subSplit=1.0, outputGain=0.05),
        m("Width", spread=1.0),
    ],
    "jungle-snare-ring.json": [
        m("Dub", morphX=-1.0, morphY=-1.0),
        m("Rim", morphX=-1.0, morphY=1.0),
        m("Crunch", drive=1.0, outputGain=-0.2),
        m("Carve", transform=-0.8),
        m("Tune", freq=-0.125),
        m("Phase", fit=(1.0, EARLY), outputGain=(0.16, EARLY)),
        m("Damp", res=-1.0),
        m("Width", spread=1.0, mix=-0.3),
    ],
    "techstep-chopper.json": [
        m("Barber", morphX=1.0, morphY=-1.0),
        m("Invert", morphZ=1.0),
        m("Carve", transform=-0.8, outputGain=0.18),
        m("Crunch", drive=1.0, outputGain=-0.2),
        m("Bounce", envSens=1.0),
        m("Lift", freq=0.125),
        m("Weight", subSplit=1.0, outputGain=0.12),
        m("Width", spread=1.0),
    ],
    "perc-side-scatter.json": [
        m("Jet", morphX=1.0, morphZ=1.0),
        m("Comb", morphX=-1.0, morphY=-1.0, morphZ=-1.0),
        m("Lift", freq=0.125),
        m("Heat", drive=1.0, outputGain=-0.2),
        m("Spark", fmAmount=1.0),
        m("Rip", morphX=1.0, morphY=-1.0),
        m("Dry", mix=-1.0),
        m("Width", spread=1.0, mix=-0.3),
    ],
    # ---- Env & FM ----
    "audio-fm-shredder.json": [
        m("Bite", morphX=0.8, morphY=0.8, outputGain=0.1),
        m("Scream", morphZ=1.0, morphX=(0.4, LATE)),
        m("Shred", fmAmount=(1.0, EARLY), drive=(0.5, LATE), outputGain=-0.1),
        m("Edge", transform=0.8),
        m("Rush", mod2Speed=1.0),
        m("Lift", freq=0.125),
        m("Smooth", res=-1.0),
        m("Width", spread=1.0),
    ],
    "env-acid-snap.json": [
        m("Bite", morphX=0.7, morphY=0.7, outputGain=0.15),
        m("Open", morphZ=1.0),
        m("Snap", envSens=1.0),
        m("Hollow", transform=-0.8, outputGain=0.08),
        m("Fold", drive=1.0, outputGain=-0.2),
        m("Sink", freq=-0.125),
        m("Smooth", res=-1.0),
        m("Width", spread=1.0),
    ],
    "env-chew-wah.json": [
        m("Comb", morphX=1.0, morphY=-1.0),
        m("Razor", morphY=1.0, morphZ=1.0),
        m("Quack", transform=0.8),
        m("Lift", freq=0.125),
        m("Heat", drive=1.0, outputGain=-0.2),
        m("Smooth", res=-1.0),
        m("Grit", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "free-retrig-snarl.json": [
        m("Clang", morphX=1.0, morphY=1.0),
        m("Iron", morphX=-1.0, morphZ=1.0),
        m("Snarl", drive=1.0, outputGain=-0.2),
        m("Twist", transform=0.8),
        m("Rush", mod1Speed=0.5, mod2Speed=0.5, mod4Speed=0.5),
        m("Lift", freq=0.125),
        m("Damp", res=-1.0),
        m("Width", spread=1.0),
    ],
    "pitch-fm-vocaloid.json": [
        m("Vowel", morphX=1.0, morphZ=1.0),
        m("Nasal", morphY=1.0, morphZ=1.0),
        m("Robot", fmAmount=1.0),
        m("Hollow", transform=-0.8, outputGain=0.15),
        m("Throat", freq=-0.125),
        m("Glow", drive=1.0, outputGain=-0.2),
        m("Smooth", res=-1.0),
        m("Width", spread=1.0),
    ],
    "sidechain-fm-grit.json": [
        m("Iron", morphX=-1.0, morphZ=1.0),
        m("Spring", morphY=1.0),
        m("Edge", transform=0.8),
        m("Grit", drive=1.0, outputGain=-0.2),
        m("Sink", freq=-0.125),
        m("Phase", fit=(1.0, EARLY), outputGain=(0.14, EARLY)),
        m("Damp", res=-1.0),
        m("Width", spread=1.0, mix=-0.3),
    ],
    "sidechain-pump-jaw.json": [
        m("Vowel", morphX=1.0, morphZ=-1.0),
        m("Round", morphX=1.0, morphY=1.0),
        m("Edge", transform=0.8),
        m("Lift", freq=0.125),
        m("Heat", drive=1.0, outputGain=-0.2),
        m("Smooth", res=-1.0),
        m("Grit", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    # ---- Phase ----
    "barberpole-jet.json": [
        m("Invert", morphY=-1.0, morphZ=1.0),
        m("Liquid", morphY=1.0, morphZ=-1.0),
        m("Twist", transform=0.8),
        m("Phase", fit=(1.0, EARLY), outputGain=(0.12, EARLY)),
        m("Rush", mod1Speed=1.0, mod2Speed=1.0),
        m("Heat", drive=1.0, outputGain=-0.2),
        m("Lift", freq=0.125),
        m("Width", spread=1.0),
    ],
    "liquid-jaw.json": [
        m("Barber", morphX=1.0, morphY=-1.0),
        m("Hollow", morphY=1.0, morphZ=1.0),
        m("Carve", transform=-0.8, outputGain=0.08),
        m("Lift", freq=0.125),
        m("Heat", drive=1.0, outputGain=-0.3),
        m("Churn", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE), mod3Speed=(0.5, LATE)),
        m("Grit", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "ocean-phase-halo.json": [
        m("Rip", morphX=1.0, morphY=-1.0),
        m("Sweep", morphY=1.0, morphZ=1.0),
        m("Carve", transform=-0.8),
        m("Lift", freq=0.125),
        m("Heat", drive=1.0, outputGain=-0.2),
        m("Tide", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE), mod3Speed=(0.5, LATE),
          mod4Speed=(0.5, LATE)),
        m("Fizz", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "razor-comb.json": [
        m("Rip", morphX=1.0, morphY=-1.0),
        m("Jet", morphZ=1.0, morphX=0.5),
        m("Carve", transform=-0.8, outputGain=0.18),
        m("Lift", freq=0.125),
        m("Crunch", drive=1.0, outputGain=-0.2),
        m("Rush", mod1Speed=0.5, mod2Speed=0.5),
        m("Weight", subSplit=1.0, outputGain=0.12),
        m("Width", spread=1.0),
    ],
    "side-phase-halo.json": [
        m("Spiral", morphX=(1.0, EARLY), morphY=(1.0, EARLY), morphZ=(1.0, EARLY)),
        m("Carve", transform=-0.8),
        m("Heat", drive=1.0, outputGain=-0.1),
        m("Phase", fit=(1.0, EARLY), outputGain=(0.15, EARLY)),
        m("Edge", transform=0.8),
        m("Fuzz", fmAmount=1.0, drive=0.5, outputGain=-0.1),
        m("Dry", mix=-1.0),
        m("Width", spread=1.0, mix=-0.5),
    ],
    "soft-bounce-phase-razor.json": [
        m("Rip", morphX=1.0, morphY=-1.0),
        m("Jet", morphZ=1.0, morphX=0.5),
        m("Bounce", drive=1.0, outputGain=-0.2),
        m("Carve", transform=-0.8, outputGain=0.08),
        m("Sink", freq=-0.125),
        m("Smooth", res=-1.0),
        m("Grit", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "stereo-ripper.json": [
        m("Rip", morphX=1.0, morphY=-1.0),
        m("Pipe", morphY=1.0, morphZ=1.0),
        m("Twist", transform=0.8),
        m("Fold", drive=1.0, outputGain=-0.2),
        m("Lift", freq=0.125),
        m("Grit", fmAmount=1.0),
        m("Weight", subSplit=1.0, outputGain=0.08),
        m("Narrow", spread=-1.0),
    ],
    "sub-phase-sculpt.json": [
        m("Rip", morphX=1.0, morphY=-1.0),
        m("Sweep", morphY=1.0, morphZ=1.0),
        m("Twist", transform=0.8),
        m("Heat", drive=1.0, outputGain=-0.3),
        m("Phase", fit=1.0),
        m("Lift", freq=0.125),
        m("Sway", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE)),
        m("Width", spread=1.0, mix=-0.3),
    ],
    # ---- Metal ----
    "chrome-reactor.json": [
        m("Clang", morphX=1.0, morphY=1.0),
        m("Iron", morphX=-1.0, morphZ=1.0),
        m("Fold", drive=1.0, outputGain=-0.12),
        m("Carve", transform=-0.8, outputGain=0.18),
        m("Pitch", freq=0.125),
        m("Churn", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE)),
        m("Grit", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "clang-forge.json": [
        m("Anvil", morphX=1.0, morphY=1.0, morphZ=0.5),
        m("Iron", morphX=-1.0, morphZ=1.0),
        m("Heat", drive=1.0, outputGain=-0.2),
        m("Twist", transform=0.8),
        m("Sink", freq=-0.125),
        m("Phase", fit=(1.0, EARLY), outputGain=(0.15, EARLY)),
        m("Coil", morphX=-1.0, morphY=1.0),
        m("Width", spread=1.0),
    ],
    "coil-spring.json": [
        m("Chime", morphX=1.0, morphY=-1.0),
        m("Anvil", morphX=1.0, morphY=1.0),
        m("Tension", freq=0.125),
        m("Twang", transform=0.8),
        m("Crunch", drive=1.0, outputGain=-0.25),
        m("Wobble", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE)),
        m("Grit", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "cyber-gong.json": [
        m("Glass", morphX=1.0, morphZ=-1.0),
        m("Iron", morphX=-1.0),
        m("Size", freq=-0.125),
        m("Glow", drive=1.0, outputGain=-0.3),
        m("Shimmer", fmAmount=1.0),
        m("Damp", res=-1.0),
        m("Phase", fit=(1.0, EARLY), outputGain=(0.08, EARLY)),
        m("Width", spread=1.0),
    ],
    "digital-wrap-metal-reactor.json": [
        m("Glass", morphX=1.0, morphZ=-1.0),
        m("Coil", morphX=-1.0, morphY=1.0),
        m("Wrap", drive=1.0, outputGain=-0.2),
        m("Sink", freq=-0.125),
        m("Grit", fmAmount=1.0),
        m("Dry", mix=-1.0),
        m("Thin", subSplit=-1.0),
        m("Width", spread=1.0),
    ],
    "titanium-bell.json": [
        m("Iron", morphX=-1.0, morphZ=1.0),
        m("Coil", morphX=-1.0, morphY=1.0),
        m("Size", freq=-0.125),
        m("Glow", drive=1.0, outputGain=-0.3),
        m("Shimmer", fmAmount=1.0),
        m("Dry", mix=-1.0),
        m("Phase", fit=(1.0, EARLY), outputGain=(0.2, EARLY)),
        m("Width", spread=1.0),
    ],
    # ---- Talk ----
    "cyber-throat.json": [
        m("Mouth", morphX=-1.0, morphY=-1.0),
        m("Round", morphZ=-1.0),
        m("Throat", freq=-0.125),
        m("Hollow", transform=-0.8),
        m("Fold", drive=1.0, outputGain=-0.2),
        m("Damp", res=-1.0),
        m("Robot", fmAmount=1.0, drive=0.3, outputGain=-0.05),
        m("Narrow", spread=-1.0),
    ],
    "free-drift-choir.json": [
        m("Soprano", morphX=-1.0, morphY=-1.0),
        m("Chant", morphX=1.0, morphZ=1.0),
        m("Shimmer", fmAmount=1.0),
        m("Lift", freq=0.125),
        m("Warmth", drive=1.0, outputGain=-0.25),
        m("Drift", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE), mod3Speed=(0.5, LATE),
          mod4Speed=(0.5, LATE)),
        m("Soft", res=-1.0),
        m("Width", spread=1.0),
    ],
    "imprint-talkbox.json": [
        m("Talk", morphX=1.0, morphY=-1.0),
        m("Shadow", morphY=-1.0, morphZ=1.0),
        m("Hollow", transform=-0.8, outputGain=0.12),
        m("Throat", freq=-0.125),
        m("Heat", drive=1.0, outputGain=-0.2),
        m("Smooth", res=-1.0),
        m("Churn", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE)),
        m("Width", spread=1.0),
    ],
    "midi-formant-track.json": [
        m("Vowel", morphX=1.0, morphZ=-1.0),
        m("Mouth", morphY=-1.0, morphZ=1.0),
        m("Hollow", transform=-0.8, outputGain=0.12),
        m("Throat", freq=-0.125),
        m("Heat", drive=1.0, outputGain=-0.2),
        m("Smooth", res=-1.0),
        m("Buzz", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "parallel-choir.json": [
        m("Soprano", morphX=-1.0, morphY=-1.0),
        m("Chant", morphX=1.0, morphZ=1.0),
        m("Lift", freq=0.125),
        m("Warmth", drive=1.0, outputGain=-0.3),
        m("Shimmer", fmAmount=1.0),
        m("Soft", res=-1.0),
        m("Drift", motion=(1.0, EARLY), mod1Speed=(1.0, LATE), mod2Speed=(1.0, LATE)),
        m("Width", spread=1.0),
    ],
    "rectifier-vowel-shred.json": [
        m("Vowel", morphX=-1.0, morphY=-1.0),
        m("Nasal", morphY=1.0, morphZ=1.0),
        m("Shred", drive=1.0, asym=(1.0, LATE), outputGain=-0.2),
        m("Carve", transform=-0.8),
        m("Throat", freq=-0.125),
        m("Churn", motion=(1.0, EARLY), mod1Speed=(0.5, LATE), mod2Speed=(0.5, LATE), mod3Speed=(0.5, LATE)),
        m("Weight", subSplit=1.0),
        m("Width", spread=1.0),
    ],
    "vowel-stalker.json": [
        m("Vowel", morphX=1.0, morphZ=-1.0),
        m("Round", morphY=1.0, morphZ=-1.0),
        m("Hollow", transform=-0.8, outputGain=0.12),
        m("Throat", freq=-0.125),
        m("Snarl", drive=1.0, outputGain=-0.2),
        m("Rush", mod1Speed=0.5, mod2Speed=0.5, mod3Speed=0.5),
        m("Buzz", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "whisper-formant.json": [
        m("Chant", morphX=1.0, morphY=-1.0),
        m("Angel", morphX=-1.0, morphY=-1.0),
        m("Hollow", transform=-0.8),
        m("Throat", freq=-0.125),
        m("Warmth", drive=1.0, outputGain=-0.3),
        m("Soft", res=-1.0),
        m("Rasp", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    # ---- Acoustic ----
    "brass-growl.json": [
        m("Mute", morphX=1.0, morphY=-1.0),
        m("Blare", transform=0.8),
        m("Growl", drive=1.0, outputGain=-0.2),
        m("Throat", freq=-0.125),
        m("Breath", res=-1.0),
        m("Grit", fmAmount=1.0),
        m("Weight", subSplit=1.0),
        m("Width", spread=1.0),
    ],
    "cello-chamber.json": [
        m("Marimba", morphY=1.0, morphX=-0.6),
        m("Upright", morphZ=1.0, morphY=-1.0),
        m("Size", freq=-0.125),
        m("Edge", transform=0.8),
        m("Warmth", drive=1.0, outputGain=-0.3),
        m("Damp", res=-1.0),
        m("Rasp", fmAmount=1.0),
        m("Width", spread=1.0),
    ],
    "gentle-sculpt.json": [
        m("Marimba", morphY=1.0, morphX=-1.0),
        m("Bamboo", morphY=1.0, morphZ=1.0),
        m("Lift", freq=0.125),
        m("Edge", transform=0.8),
        m("Glow", drive=1.0, outputGain=-0.25),
        m("Ring", res=1.0, mix=0.6),
        m("Phase", fit=(1.0, EARLY), outputGain=(0.2, EARLY)),
        m("Width", spread=1.0),
    ],
    "resonator-box.json": [
        m("Upright", morphX=-1.0, morphY=-1.0),
        m("Taiko", morphX=1.0, morphZ=-1.0),
        m("Size", freq=-0.125),
        m("Warmth", drive=1.0, outputGain=-0.35),
        m("Rasp", fmAmount=1.0),
        m("Phase", fit=(1.0, EARLY), outputGain=(0.2, EARLY)),
        m("Ring", mix=1.0, res=0.6),
        m("Width", spread=1.0),
    ],
    "woodwind-reed.json": [
        m("Mute", morphX=1.0, morphY=-1.0),
        m("Honk", morphX=1.0, morphY=1.0),
        m("Edge", transform=0.8),
        m("Heat", drive=1.0, outputGain=-0.3),
        m("Throat", freq=-0.125),
        m("Soft", res=-1.0),
        m("Clarinet", morphY=1.0, morphZ=-1.0),
        m("Width", spread=1.0),
    ],
    # ---- Imprint ----
    "imprint-glass-harp.json": [
        m("Imprint", morphX=-1.0, morphY=1.0),
        m("Shadow", morphZ=1.0),
        m("Glow", drive=1.0, outputGain=-0.3),
        m("Size", freq=-0.125),
        m("Shimmer", fmAmount=1.0),
        m("Phase", fit=(1.0, EARLY), outputGain=(0.18, EARLY)),
        m("Dry", mix=-1.0),
        m("Width", spread=1.0),
    ],
}


def own_routes(preset):
    return [e for e in preset.get("modMatrix", []) if not e["source"].startswith("Macro ")]


def macro_routes(name):
    routes = []
    for k, (_, moves) in enumerate(MACROS[name], start=1):
        for dest, val in moves.items():
            amount, curve = val if isinstance(val, tuple) else (val, None)
            entry = {"source": f"Macro {k}", "dest": dest, "amount": amount}
            if curve is not None:
                entry["map"] = curve
            routes.append(entry)
    return routes


def problems(name, preset):
    if name not in MACROS:
        return "no macros designed for it"
    names = preset.get("macroNames", [])
    if len(names) != 8:
        return "not eight macros"
    for n in names:
        if not n or len(n) > NAME_LENGTH or not n.isalpha() or n != n[0].upper() + n[1:].lower():
            return f'"{n}" is not one title-case word of at most {NAME_LENGTH} letters'
    params = preset.get("params", {})
    for k in range(1, 9):
        if params.get(f"macro{k}", 0.0) != 0.0:
            return f"macro{k} does not rest at 0.0"
    matrix = preset.get("modMatrix", [])
    for e in matrix:
        if e.get("dest", "") not in VALID_DESTS:
            return f'unknown modulation destination "{e.get("dest")}"'
        if not -1.0 <= e.get("amount", 0.0) <= 1.0:
            return f'route {e.get("source")} -> {e.get("dest")} amount {e.get("amount")} is outside -1..1'
    used = {e["source"] for e in matrix if e.get("amount", 0) != 0}
    missing = [str(k) for k in range(1, 9) if f"Macro {k}" not in used]
    if missing:
        return f"macros {', '.join(missing)} move nothing"
    if len(matrix) > SLOTS - FREE:
        return f"{len(matrix)} routes leave fewer than {FREE} free slots of {SLOTS}"
    if names != [n for n, _ in MACROS[name]] or matrix != own_routes(preset) + macro_routes(name):
        return "its macros are not the ones designed for it (run --rewrite)"
    return None


def assign(path, mode):
    preset = json.loads(path.read_text(encoding="utf-8"))
    if mode == "check":
        return problems(path.name, preset)
    if path.name not in MACROS:
        raise SystemExit(f"{path.name}: no macros designed for it")
    matrix = own_routes(preset) + macro_routes(path.name)
    if len(matrix) > SLOTS - FREE:
        raise SystemExit(f"{path.name}: {len(matrix)} routes leave fewer than {FREE} free slots of {SLOTS}")
    preset["macroNames"] = [n for n, _ in MACROS[path.name]]
    preset["modMatrix"] = matrix
    path.write_text(json.dumps(preset, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")
    return path.name


def main():
    mode = "check" if "--check" in sys.argv else "rewrite"
    files = sorted(PRESETS.glob("*.json"))
    if mode == "check":
        orphans = sorted(set(MACROS) - {p.name for p in files})
        if orphans:
            raise SystemExit("orphan entries in assign_macros.py:\n  " + "\n  ".join(orphans))
    results = [(p.name, assign(p, mode)) for p in files]
    if mode == "check":
        bad = [f"{name}: {why}" for name, why in results if why]
        if bad:
            raise SystemExit("presets without their macros:\n  " + "\n  ".join(bad))
        print(f"{len(results)} presets have their eight macros named and routed")
    else:
        print(f"{sum(1 for _, done in results if done)} presets given macros")


if __name__ == "__main__":
    main()
