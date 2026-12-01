#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Give every factory preset its own eight macros, as MACROS below designs them.

Each preset's macros are written for that sound, the way a factory bank's are, rather than one set of jobs
for the whole bank. A loose layout keeps players oriented: Macro 1 is the preset's main tone move (the
filter opened or closed, the tilt and the voices brightened, the formants sharpened, a Sub preset's
warmth), Macro 8 its width or space, and the six between are what is most characterful about it: drive
and fold, the vowel and the throat, its movement (its modulators deepened, with what they move made more
pronounced), coupling, phase modulation and feedback, the notch bank (Bell notches swept down into the
body as they deepen and widen, the Phaser and Comb swept or made more resonant), and the sub. Plucks
trade the sub for Decay and get a Snap (their envelope modulators deeper, the pitch punch longer); the Sub
presets bring their quiet growl up around the sub (Growl, Halo) and most fade in a slow drift.

A name is one word of at most nine letters, in title case, and names repeat where the job is the same. A
macro may move several destinations and may move them down. Every route adds to what the preset already
does and every macro starts at zero, so a preset sounds exactly as it was designed until a macro is
turned up; the preset's own routes stay first. The amounts were set by rendering every preset with
tf-render at rest and with each macro at a half and at full, so that each macro changes the sound
audibly over its whole travel without raising the peak by more than a few dB. A preset keeps at least
four of the 32 matrix slots free for the player.

DRIFT gives a Sub preset's silent Modulator 6 (depth 0) something to move; its Drift macro raises the
depth. The default patch (Coupled Reese) keeps tf::defaultRoutes() in core/src/modulation.cpp.

Usage: tools/assign_macros.py [--check | --rewrite]   (from products/tract-form)
  (none)     give presets that have no macros theirs
  --rewrite  rewrite every preset's macros from MACROS (its own routes are kept)
  --check    fail unless every preset has its eight named, routed macros as MACROS has them
"""

import json
import pathlib
import sys

PRESETS = pathlib.Path(__file__).resolve().parent.parent / "presets"
SLOTS = 32
NAME_LENGTH = 9

# Preset file -> its eight macros, each (name, {destination: amount}).
MACROS = {
    "acid-snap.json": [
        ("Bite", {"weight": -0.64, "aShape": 0.6, "bShape": 0.6, "reach": 0.5}),
        ("Snarl", {"drive": 0.8}),
        ("Vowel", {"morph": 1.0, "tract": 0.8}),
        ("Snap", {"mod1Depth": 0.2, "mod2Depth": 0.33, "punchAmt": 0.667, "punchMs": 0.661}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Ring", {"sculpt": 0.661, "sculptDepth": 0.25, "sculptRes": 0.4}),
        ("Decay", {"ampDecay": 0.409, "ampSustain": 0.155}),
        ("Width", {"width": 1.0, "sideGain": 0.53}),
    ],
    "analog-glide-roller.json": [
        ("Edge", {"aShape": 0.7, "bShape": 0.7}),
        ("Heat", {"drive": 0.8}),
        ("Mouth", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Wobble", {
            "mod1Depth": 0.38, "mod2Depth": 0.52, "mod3Depth": 0.499, "motion": 0.28, "tract": 0.55,
            "sculptRes": 0.55
        }),
        ("Rasp", {"fbAmount": 0.6}),
        ("Phaser", {"sculptDepth": -0.3, "sculptRes": 0.6}),
        ("Body", {"subLevel": 0.4, "subWarmth": 0.64}),
        ("Wide", {"width": 0.64, "sideGain": 0.333}),
    ],
    "ballast.json": [
        ("Warmth", {"subWarmth": 1.0, "subSplit": -0.585}),
        ("Grit", {"drive": 0.8}),
        ("Throat", {"tract": 0.8, "morph": 0.6}),
        ("Drift", {"mod6Depth": 1.0, "growlLevel": 0.6}),
        ("Bond", {"coupling": 0.6}),
        ("Growl", {"growlLevel": 1.0}),
        ("Weight", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Halo", {"width": 1.0, "sideGain": 0.667, "growlLevel": 0.6}),
    ],
    "braided-cable.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Grit", {"filterDrive": 0.8, "drive": 0.3}),
        ("Vowel", {"morph": 1.0, "tractShift": -0.333}),
        ("Twist", {"mod2Depth": 0.32, "mod3Depth": 0.4, "motion": 0.4}),
        ("Bond", {"coupling": 1.0, "fbAmount": 1.0}),
        ("Phaser", {"sculptDepth": -0.3, "sculptRes": 0.6}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 1.0, "sideGain": 0.618}),
    ],
    "bristol-chest-reese.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Growl", {"filterDrive": 0.8, "drive": 0.3}),
        ("Throat", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Wobble", {"mod1Depth": 0.416, "mod3Depth": 0.336, "motion": 0.52, "tract": 0.3}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Notch", {"sculpt": -0.339, "sculptDepth": -0.3, "sculptRes": -0.74}),
        ("Chest", {"subLevel": 0.4, "subWarmth": 0.52}),
        ("Width", {"width": 0.64, "sideGain": 0.333}),
    ],
    "cellar-draft.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Grit", {"filterDrive": 0.8, "drive": 0.3}),
        ("Throat", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Churn", {"beat": 0.7, "mod2Depth": 0.4, "mod3Depth": 0.24, "motion": 0.6, "tract": 0.3}),
        ("Bond", {"coupling": 0.6}),
        ("Hollow", {"sculptDepth": -0.8, "sculptRes": -0.6, "sculpt": -0.339}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "chrome-rasp.json": [
        ("Shine", {"weight": -0.9, "aShape": 0.6, "bShape": 0.6}),
        ("Fold", {"drive": 0.8}),
        ("Mouth", {"tract": 0.8, "morph": -0.6}),
        ("Chatter", {"mod2Depth": -0.5, "mod3Depth": 0.52, "mod4Depth": 0.5}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Notch", {"sculpt": -0.609, "sculptRes": -1.0}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "clockwork.json": [
        ("Bite", {"weight": -0.9, "aShape": 0.6, "bShape": 0.6}),
        ("Fold", {"drive": 0.8}),
        ("Talk", {"morph": 1.0, "tractShift": -0.5}),
        ("Tick", {"mod1Depth": 0.4, "mod3Depth": 0.6}),
        ("Clang", {"fbAmount": 0.6, "coupling": 0.3}),
        ("Sculpt", {"sculpt": -0.678, "sculptRes": -1.0}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "coil-spit.json": [
        ("Spit", {"weight": -0.7, "aShape": 0.6, "bShape": 0.6}),
        ("Heat", {"drive": 0.8}),
        ("Throat", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Coil", {"mod2Depth": 0.4, "mod3Depth": 0.32, "tract": 0.3, "sculptRes": 0.3, "beat": 0.7}),
        ("Tangle", {"aPm": 0.15, "bPm": 0.3}),
        ("Clang", {"bRatio": 1.0}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.6, "sideGain": 0.333}),
    ],
    "comb-chisel.json": [
        ("Edge", {"coupling": 0.48, "weight": -0.8}),
        ("Crush", {"drive": 0.8, "squash": 0.9}),
        ("Vowel", {"morph": -1.0, "tract": 0.4}),
        ("Snap", {"mod1Depth": 0.372, "punchAmt": 0.667, "punchMs": 0.661}),
        ("Tangle", {"aPm": 0.38, "bPm": -0.4}),
        ("Comb", {"sculpt": 0.792, "sculptRes": 0.6, "sculptDepth": 0.2, "fbAmount": 0.6}),
        ("Decay", {"ampDecay": 0.432, "ampSustain": 0.164}),
        ("Width", {"sideGain": 0.65}),
    ],
    "coupled-reese.json": [
        ("Reach", {"reach": 0.5}),
        ("Growl", {"drive": 0.8}),
        ("Talk", {"morph": -0.8, "tractShift": 0.3333}),
        ("Motion", {"mod1Depth": 0.5, "mod2Depth": 0.5}),
        ("Coupling", {"coupling": 0.6}),
        ("Sculpt", {"sculpt": 0.5}),
        ("Sub", {"subLevel": 0.6, "subWarmth": 0.8}),
        ("Width", {"width": 0.8}),
    ],
    "dark-techstep-roller.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Snarl", {"drive": 0.8, "filterDrive": 0.8}),
        ("Talk", {"morph": -1.0, "tractShift": -0.666}),
        ("Roll", {"mod1Depth": 0.44, "mod2Depth": 0.58, "motion": 0.32}),
        ("Bond", {"coupling": 0.6}),
        ("Comb", {"sculpt": 1.0, "sculptRes": 0.84, "sculptDepth": -0.42}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.56, "sideGain": 0.333}),
    ],
    "digital-wrap-cyber-vowel.json": [
        ("Bright", {"weight": -0.9, "bShape": 0.6, "reach": 0.5}),
        ("Wrap", {"drive": 0.8}),
        ("Vowel", {"morph": -1.0, "tractShift": -0.602}),
        ("Glitch", {"mod1Depth": 0.44, "mod2Depth": 0.537, "motion": 0.44}),
        ("Tangle", {"aPm": 0.18, "bPm": -0.4}),
        ("Notch", {"sculpt": 0.8, "sculptDepth": -0.4, "sculptRes": -1.0}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "donk-punch.json": [
        ("Dark", {"reach": -1.0, "weight": 0.4}),
        ("Fold", {"drive": 0.8}),
        ("Vowel", {"tract": 0.8, "morph": 0.52, "tractShift": -0.5, "tractQ": 0.3}),
        ("Donk", {"mod1Depth": 0.32, "punchAmt": 0.667, "punchMs": 0.661}),
        ("Tangle", {"aPm": 0.22, "bPm": -0.4}),
        ("Ring", {"fbAmount": 1.0}),
        ("Decay", {"ampDecay": 0.099, "ampSustain": 0.037}),
        ("Width", {"width": 1.0, "sideGain": 0.65}),
    ],
    "estuary.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Grit", {"filterDrive": 0.8, "drive": 0.3}),
        ("Vowel", {"morph": 1.0, "tractShift": -0.333}),
        ("Tide", {"mod1Depth": 0.32, "mod2Depth": 0.4, "mod3Depth": 0.32, "tract": 0.3}),
        ("Bond", {"coupling": 0.6}),
        ("Phaser", {"sculptDepth": -0.3, "sculptRes": 0.6}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Space", {"sideGain": 0.5, "xover": -0.585}),
    ],
    "floor-weight.json": [
        ("Glow", {"subWarmth": 0.96, "subSplit": -0.585}),
        ("Heat", {"drive": 0.8, "warp": 0.7}),
        ("Mouth", {"tract": 0.8, "morph": 0.5}),
        ("Drift", {"mod6Depth": 1.0, "growlLevel": 0.6}),
        ("Clang", {"bRatio": 1.0}),
        ("Growl", {"growlLevel": 1.0}),
        ("Floor", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Air", {"width": 1.0, "sideGain": 0.667, "growlLevel": 0.6}),
    ],
    "free-choir-reese.json": [
        ("Bright", {"weight": -0.9, "aShape": 0.6, "bShape": 0.6}),
        ("Heat", {"drive": 0.8}),
        ("Choir", {"morph": 1.0, "tract": 0.4, "tractQ": 0.54}),
        ("Swell", {"mod1Depth": 0.28, "motion": 0.4, "tract": 0.3}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Notch", {"sculpt": -0.339, "sculptRes": -0.7}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.56, "sideGain": 0.333}),
    ],
    "gear-train.json": [
        ("Bright", {"weight": -0.9, "aShape": 0.6, "bShape": 0.6}),
        ("Fold", {"drive": 0.8}),
        ("Squeal", {"tractShift": 0.5, "tractQ": 0.3}),
        ("Gears", {"mod1Depth": -0.693, "mod3Depth": 0.6, "mod4Depth": 0.4}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Carve", {"sculptDepth": -0.8, "sculptRes": -0.6, "sculpt": -0.339}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "gossip-box.json": [
        ("Focus", {"tractQ": 0.46, "tract": 0.2}),
        ("Fold", {"drive": 0.8}),
        ("Chatter", {"morph": 1.0, "tractShift": -0.333}),
        ("Yap", {"mod1Depth": 0.621, "mod2Depth": 0.2, "mod3Depth": 0.518, "tract": 0.3}),
        ("Bond", {"coupling": 0.6}),
        ("Peak", {"sculptDepth": 0.35, "sculpt": 0.5}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "grinder.json": [
        ("Bright", {"weight": -0.9, "aShape": 0.6, "bShape": 0.6}),
        ("Grind", {"drive": 0.8}),
        ("Talk", {"morph": 1.0, "tractShift": -0.545}),
        ("Chew", {"mod1Depth": 0.65, "mod2Depth": 0.75, "mod3Depth": 0.5}),
        ("Tangle", {"aPm": 0.25, "bPm": -0.25}),
        ("Notch", {"sculpt": -0.708, "sculptDepth": -0.2, "sculptRes": -1.0}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "hollow-ladder.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Grit", {"filterDrive": 0.8, "drive": 0.3}),
        ("Mouth", {"tract": 0.8, "morph": 0.5}),
        ("Churn", {"beat": 0.8, "mod2Depth": 0.6, "mod4Depth": 0.5, "motion": 0.5, "tract": 0.576}),
        ("Rasp", {"fbAmount": 0.9}),
        ("Hollow", {"sculptDepth": -0.4, "sculptRes": 0.952}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "iron-clip.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Clip", {"drive": 0.8, "filterDrive": 0.8}),
        ("Vowel", {"morph": 1.0, "tractShift": -0.333}),
        ("Churn", {"beat": 0.7, "mod1Depth": 0.32, "mod2Depth": 0.28, "motion": 0.5, "tract": 0.3}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Notch", {"sculpt": -0.339, "sculptDepth": -0.3, "sculptRes": -0.7}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "liquid-phaser-roller.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Grit", {"filterDrive": 0.8, "drive": 0.3}),
        ("Throat", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Flow", {"mod1Depth": 0.4, "mod2Depth": 0.52, "motion": 0.4, "tract": 0.781, "sculptRes": 0.72}),
        ("Bond", {"coupling": 0.919}),
        ("Phaser", {"sculpt": 0.792, "sculptRes": 0.6, "sculptDepth": -0.2}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"sideGain": 0.5}),
    ],
    "liquid-velvet-roller.json": [
        ("Open", {"reach": 0.483, "weight": -0.244}),
        ("Heat", {"filterDrive": 0.8, "drive": 0.3}),
        ("Throat", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Swirl", {"mod2Depth": 0.56, "motion": 0.48, "tract": 1.0, "sculptRes": 0.88, "beat": 1.0}),
        ("Bond", {"coupling": 0.6}),
        ("Phaser", {"sculptDepth": -0.3, "sculptRes": 0.6}),
        ("Sub", {"subLevel": 0.2, "subSplit": 0.8}),
        ("Wide", {"sideGain": 0.5}),
    ],
    "long-slide.json": [
        ("Warmth", {"subWarmth": 1.0, "subSplit": -0.585}),
        ("Fuzz", {"asym": 0.7, "drive": 0.5}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Drift", {"mod6Depth": 1.0, "growlLevel": 1.0}),
        ("Tangle", {"aPm": 0.4, "bPm": 0.4}),
        ("Growl", {"growlLevel": 1.0}),
        ("Weight", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Halo", {"width": 1.0, "sideGain": 0.667, "growlLevel": 0.6}),
    ],
    "low-drift.json": [
        ("Glow", {"subWarmth": 1.0, "subSplit": -0.585}),
        ("Grit", {"drive": 0.8, "warp": 0.7}),
        ("Mouth", {"tract": 0.8, "morph": 0.5}),
        ("Drift", {"mod4Depth": 0.2, "motion": 0.4, "beat": 1.0}),
        ("Bond", {"coupling": 0.6}),
        ("Growl", {"growlLevel": 1.0}),
        ("Weight", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Wide", {"width": 1.0, "sideGain": 0.667, "growlLevel": 0.6}),
    ],
    "metal-comb-neuro.json": [
        ("Edge", {"aShape": 0.7, "bShape": 0.7}),
        ("Fold", {"drive": 0.8}),
        ("Mouth", {"tract": 0.8, "morph": -0.52}),
        ("Scrape", {"mod1Depth": 0.36, "mod2Depth": 0.4, "motion": 0.28, "tract": 0.3, "sculptRes": 0.3}),
        ("Tangle", {"aPm": 0.38, "bPm": -0.4}),
        ("Metal", {"bRatio": 1.0}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.52, "sideGain": 0.333}),
    ],
    "midnight-drift-roller.json": [
        ("Open", {"reach": 0.503, "weight": -0.254}),
        ("Grit", {"filterDrive": 0.8, "drive": 0.3}),
        ("Throat", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Drift", {
            "mod2Depth": 0.48, "mod3Depth": 0.361, "motion": 0.36, "tract": 0.452, "sculptRes": 0.452, "beat": 1.0
        }),
        ("Bond", {"coupling": 1.0}),
        ("Phaser", {"sculptDepth": -0.3, "sculptRes": 0.6}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"sideGain": 0.5}),
    ],
    "molten-cog.json": [
        ("Bright", {"weight": -0.82, "aShape": 0.6, "bShape": 0.6}),
        ("Melt", {"drive": 0.8}),
        ("Mouth", {"tract": 0.8, "morph": 0.5}),
        ("Grind", {"mod2Depth": 0.4, "mod3Depth": 0.24, "motion": 0.3, "tract": 0.3}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Notch", {"sculpt": -0.339, "sculptDepth": -0.3, "sculptRes": -0.5}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "mutter.json": [
        ("Clarity", {"tractQ": 0.64, "tract": 0.302, "weight": -1.0, "aShape": 0.906, "bShape": 0.906}),
        ("Grit", {"drive": 1.0}),
        ("Mumble", {"morph": 1.0, "tractShift": -0.333}),
        ("Yap", {"mod2Depth": 0.3, "mod3Depth": 0.48, "tract": 0.6}),
        ("Bond", {"coupling": 0.6}),
        ("Carve", {"sculptDepth": -0.8, "sculptRes": -0.6, "sculpt": -0.339}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "neuro-whip.json": [
        ("Bright", {"weight": -0.76, "aShape": 0.6, "bShape": 0.6}),
        ("Fold", {"drive": 0.8}),
        ("Vowel", {"morph": -1.0, "tractShift": -0.589}),
        ("Whip", {"mod1Depth": 0.348, "mod2Depth": 0.28, "punchAmt": 0.667, "punchMs": 0.661}),
        ("Bond", {"coupling": 0.44}),
        ("Phaser", {"sculptDepth": -0.22, "sculptRes": 0.6}),
        ("Decay", {"ampDecay": 0.792, "ampSustain": 0.3}),
        ("Width", {"sideGain": 0.65}),
    ],
    "phase-comb-reese.json": [
        ("Dark", {"reach": -1.0, "weight": 0.64}),
        ("Grit", {"filterDrive": 0.8, "drive": 0.3}),
        ("Throat", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Swirl", {"mod1Depth": 0.44, "mod2Depth": 0.384, "motion": 0.4, "sculptRes": 0.3, "beat": 0.7}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Phaser", {"sculpt": 0.792, "sculptRes": 0.6, "sculptDepth": -0.2}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Space", {"sideGain": 0.6, "xover": -0.737}),
    ],
    "post-p1-acid-tract.json": [
        ("Squelch", {"reach": 1.0, "filterRes": 0.64}),
        ("Fuzz", {"asym": 1.0, "drive": 1.0, "filterDrive": 0.88}),
        ("Vowel", {"morph": 1.0, "tractShift": -0.333}),
        ("Wobble", {"mod1Depth": 0.416, "mod2Depth": 0.352, "motion": 0.52}),
        ("Bond", {"coupling": 0.56}),
        ("Notch", {"sculpt": -0.339, "sculptDepth": -0.3, "sculptRes": -0.8}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "ratchet-loop.json": [
        ("Bright", {"weight": -0.9, "aShape": 0.6, "bShape": 0.6}),
        ("Growl", {"growlLevel": 0.62, "drive": 0.8}),
        ("Vowel", {"morph": 1.0, "tractShift": -0.333}),
        ("Ratchet", {"mod1Depth": 0.6, "mod4Depth": 0.7}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Peak", {"sculptDepth": 0.35, "sculpt": 0.5}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "rectifier-octave-growl.json": [
        ("Squelch", {"reach": 0.792, "filterRes": 0.6}),
        ("Rectify", {"drive": 0.8}),
        ("Mouth", {"tract": 0.8, "morph": 0.56}),
        ("Wobble", {"mod2Depth": 0.54, "mod3Depth": 0.65, "motion": 0.56, "tract": 0.741}),
        ("Tangle", {"aPm": 0.28, "bPm": -0.4}),
        ("Notch", {"sculpt": -1.0, "sculptDepth": -0.4, "sculptRes": -1.0}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "reese-stab.json": [
        ("Bright", {"weight": -0.84, "aShape": 0.6, "bShape": 0.6, "reach": 0.5}),
        ("Snarl", {"drive": 1.0}),
        ("Vowel", {"morph": 1.0, "tractShift": -0.333}),
        ("Snap", {"mod1Depth": 0.28, "mod2Depth": 0.35, "punchAmt": 0.667, "punchMs": 0.661}),
        ("Bond", {"coupling": 0.4}),
        ("Notch", {"sculpt": -0.339, "sculptDepth": -0.3, "sculptRes": -0.7}),
        ("Decay", {"ampDecay": 0.482, "ampSustain": 0.183}),
        ("Width", {"width": 0.56, "sideGain": 0.523}),
    ],
    "resonant-pd-reese.json": [
        ("Reso", {"aShape": 0.7, "bShape": 0.7}),
        ("Heat", {"drive": 0.8}),
        ("Mouth", {"tract": 0.8, "morph": 0.6, "tractShift": -0.5, "tractQ": 0.3}),
        ("Drift", {"mod1Depth": 0.36, "motion": 0.4, "tract": 0.3}),
        ("Bond", {"coupling": 0.6}),
        ("Grit", {"filterDrive": 0.8, "drive": 0.3}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.68, "sideGain": 0.333}),
    ],
    "retrig-phaser.json": [
        ("Bright", {"weight": -0.9, "aShape": 0.6, "bShape": 0.6}),
        ("Fold", {"drive": 0.8}),
        ("Throat", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Stutter", {"mod1Depth": 0.32, "mod2Depth": 0.58, "mod3Depth": 0.5, "sculptRes": 0.64}),
        ("Tangle", {"aPm": 0.38, "bPm": -0.4}),
        ("Phaser", {"sculpt": 0.792, "sculptRes": 0.6, "sculptDepth": -0.18}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Wide", {"sideGain": 0.65}),
    ],
    "rivet-gun.json": [
        ("Bright", {"weight": -0.9, "aShape": 0.6, "bShape": 0.6}),
        ("Fold", {"drive": 0.8}),
        ("Mouth", {"tract": 0.8, "morph": 0.5, "tractShift": 0.5}),
        ("Rattle", {"mod1Depth": 0.5, "mod2Depth": 0.5, "mod3Depth": 0.48}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Smash", {"squash": 0.9}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "scrapyard-jaw.json": [
        ("Bright", {"weight": -0.6, "aShape": 1.0, "bShape": 1.0}),
        ("Scrape", {"drive": 0.8}),
        ("Jaw", {"morph": 1.0, "tractShift": -0.333}),
        ("Chew", {"mod1Depth": 0.383, "mod2Depth": 0.4, "mod3Depth": 0.511, "tract": 0.479}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Tangle", {"aPm": -0.2, "bPm": 0.35}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "seven-saw-wall.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Grit", {"filterDrive": 0.8, "drive": 0.3}),
        ("Vowel", {"tract": 0.8, "morph": 0.6}),
        ("Swarm", {"beat": 0.7, "mod1Depth": 0.24, "mod2Depth": 0.2, "mod3Depth": 0.2, "motion": 0.5}),
        ("Bond", {"coupling": 0.6}),
        ("Reso", {"filterRes": 1.0}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"sideGain": 0.708}),
    ],
    "shear-pin.json": [
        ("Bright", {"weight": -1.0, "aShape": 0.7, "bShape": 0.7}),
        ("Shear", {"drive": 0.8}),
        ("Vowel", {"morph": 1.0, "tract": 0.654, "tractShift": 0.818}),
        ("Chatter", {"mod1Depth": 0.32, "mod3Depth": 0.32, "motion": 0.3}),
        ("Bond", {"coupling": 0.4}),
        ("Carve", {"sculptDepth": -0.8, "sculptRes": -0.6, "sculpt": -0.339}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "soft-bounce-neuro-reese.json": [
        ("Squelch", {"reach": 0.792, "filterRes": 0.6}),
        ("Bounce", {"drive": 1.0, "filterDrive": 1.0}),
        ("Vowel", {"morph": 1.0, "tractShift": -0.333, "tract": 0.8}),
        ("Wobble", {"mod1Depth": 0.52, "motion": 0.48, "tract": 0.66}),
        ("Bond", {"coupling": 0.6}),
        ("Notch", {"sculpt": -0.339, "sculptDepth": -0.3, "sculptRes": -0.8}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.64, "sideGain": 0.333}),
    ],
    "speaker-ready-reese.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Heat", {"drive": 0.8, "filterDrive": 0.8}),
        ("Throat", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Roll", {"mod1Depth": 0.368, "mod2Depth": 0.4, "motion": 0.56}),
        ("Bond", {"coupling": 0.6}),
        ("Notch", {"sculpt": -0.339, "sculptDepth": -0.3, "sculptRes": -0.7}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.4}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "speaking-pipe.json": [
        ("Pipe", {"tractQ": 0.42, "tractShift": -0.1}),
        ("Grit", {"drive": 0.8}),
        ("Speak", {"morph": 1.0, "tractShift": -0.333}),
        ("Yap", {"mod2Depth": 0.2, "mod3Depth": -0.451}),
        ("Tangle", {"aPm": 0.05, "bPm": 0.4}),
        ("Whistle", {"sculptDepth": 0.35, "sculpt": 0.5}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "squelch-ladder.json": [
        ("Squelch", {"reach": 0.792, "filterRes": 0.34}),
        ("Fold", {"drive": 0.8}),
        ("Vowel", {"morph": 1.0, "tractShift": -0.333}),
        ("Wobble", {"mod1Depth": 0.36, "motion": 0.3, "tract": 0.3}),
        ("Bond", {"coupling": 0.6, "fbAmount": 0.6}),
        ("Notch", {"sculpt": -0.339, "sculptDepth": -0.3, "sculptRes": -0.7}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "stair-climb.json": [
        ("Bright", {"weight": -0.64, "aShape": 1.0, "bShape": 1.0}),
        ("Fold", {"drive": 0.496}),
        ("Throat", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Climb", {"mod1Depth": 0.399, "mod3Depth": 0.532}),
        ("Bond", {"coupling": 0.6}),
        ("Carve", {"sculptDepth": -0.8, "sculptRes": -0.6, "sculpt": -0.339}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "static-maw.json": [
        ("Edge", {"aShape": 0.7, "bShape": 0.7, "weight": -0.9}),
        ("Fizz", {"asym": 0.7, "drive": 0.5}),
        ("Maw", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Churn", {"mod2Depth": 0.4, "mod4Depth": 0.24, "tract": 0.3, "beat": 0.7}),
        ("Clang", {"bRatio": 1.0}),
        ("Carve", {"sculptDepth": -0.8, "sculptRes": -0.6, "sculpt": -0.339}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "sub-808-hammer.json": [
        ("Tone", {"subWarmth": 0.84, "subSplit": -0.585, "growlLevel": 0.6}),
        ("Drive", {"drive": 0.8, "warp": 0.7, "growlLevel": 0.6}),
        ("Knock", {"punchAmt": 0.5, "punchMs": 0.792}),
        ("Rasp", {"fbAmount": 0.6, "growlLevel": 0.6}),
        ("Bond", {"coupling": 0.6, "growlLevel": 0.6}),
        ("Growl", {"growlLevel": 1.0, "weight": -0.9, "aShape": 0.6, "bShape": 0.6}),
        ("Boom", {"ampDecay": 0.792, "ampSustain": 0.3}),
        ("Halo", {"width": 1.0, "sideGain": 0.65, "growlLevel": 0.6}),
    ],
    "throat-formant-post.json": [
        ("Edge", {"aShape": 0.7, "bShape": 0.7, "weight": -0.9}),
        ("Snarl", {"drive": 0.8}),
        ("Throat", {"tractShift": -0.5, "tractQ": 0.3}),
        ("Wobble", {"mod1Depth": 0.22, "mod2Depth": 0.272, "motion": 0.32, "tract": 0.3}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Notch", {"sculpt": -0.339, "sculptDepth": -0.3, "sculptRes": -0.8}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "throat-wobble.json": [
        ("Focus", {"tractQ": 0.5}),
        ("Fold", {"drive": 0.8}),
        ("Vowel", {"morph": 1.0, "tractShift": -0.333}),
        ("Gargle", {"fbAmount": 0.6, "beat": 0.7}),
        ("Bond", {"coupling": 0.5}),
        ("Carve", {"sculptDepth": -0.8, "sculptRes": -0.6, "sculpt": -0.339}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "twin-filament.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Grit", {"filterDrive": 0.8, "drive": 0.3}),
        ("Mouth", {"tract": 0.8, "morph": 0.5}),
        ("Drift", {"mod6Depth": 1.0}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Phaser", {"sculptDepth": -0.5, "sculptRes": 1.0}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "two-saw-roller.json": [
        ("Open", {"reach": 0.792, "weight": -0.4}),
        ("Grit", {"filterDrive": 1.0, "drive": 0.467}),
        ("Mouth", {"tract": 0.8, "morph": 0.65}),
        ("Roll", {"mod1Depth": 0.24, "mod2Depth": 0.2, "mod3Depth": 0.28, "motion": 0.4, "tract": 0.3}),
        ("Bond", {"coupling": 1.0}),
        ("Reso", {"filterRes": 1.0}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "vowel-pump.json": [
        ("Clarity", {"tractQ": 0.64, "tract": 0.2}),
        ("Fold", {"drive": 0.8}),
        ("Vowel", {"morph": 1.0, "tractShift": -0.333}),
        ("Pump", {"mod2Depth": 0.2, "mod3Depth": 0.7}),
        ("Tangle", {"aPm": 0.066, "bPm": 0.199}),
        ("Carve", {"sculptDepth": -0.8, "sculptRes": -0.6, "sculpt": -0.339}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "vowel-slap.json": [
        ("Bright", {"weight": -0.88, "aShape": 0.6, "bShape": 0.6, "reach": 0.5}),
        ("Fold", {"drive": 0.8}),
        ("Vowel", {"tractShift": 0.5, "tractQ": 0.3}),
        ("Slap", {"mod2Depth": 0.252, "punchAmt": 0.667, "punchMs": 0.661}),
        ("Tangle", {"aPm": 0.38, "bPm": -0.4}),
        ("Notch", {"sculpt": -0.339, "sculptDepth": -0.3, "sculptRes": -0.7}),
        ("Decay", {"ampDecay": 0.51, "ampSustain": 0.193}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "warm-analog-sub.json": [
        ("Warmth", {"subWarmth": 0.7, "subSplit": -0.585}),
        ("Heat", {"drive": 0.8, "warp": 0.7}),
        ("Mouth", {"tract": 1.0, "morph": -1.0}),
        ("Pulse", {"mod1Depth": 0.2, "motion": 0.6, "growlLevel": 0.6}),
        ("Tangle", {"aPm": 0.709, "bPm": -0.709}),
        ("Growl", {"growlLevel": 1.0}),
        ("Weight", {"subLevel": 0.1, "subSplit": 0.8}),
        ("Width", {"width": 1.0, "sideGain": 0.65, "growlLevel": 0.6}),
    ],
    "west-coast-reese.json": [
        ("Bright", {"weight": -0.9, "aShape": 0.6, "bShape": 0.6, "reach": 0.5}),
        ("Wavefold", {"drive": 0.8}),
        ("Vowel", {"morph": 1.0, "tractShift": -0.333}),
        ("Wobble", {"mod1Depth": 0.55, "mod2Depth": 0.536, "tract": 0.502}),
        ("Rasp", {"fbAmount": 0.6}),
        ("Notch", {"sculpt": -1.0, "sculptDepth": -0.4, "sculptRes": -1.0}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
    "yawn-gate.json": [
        ("Focus", {"tractQ": 0.6}),
        ("Fold", {"drive": 1.0}),
        ("Yawn", {"tractShift": -0.5, "tractQ": 0.3, "morph": 1.0}),
        ("Gate", {"mod1Depth": 0.617, "mod2Depth": 0.2}),
        ("Bond", {"coupling": 0.5}),
        ("Peak", {"sculptDepth": 0.35, "sculpt": 0.5}),
        ("Sub", {"subLevel": 0.4, "subWarmth": 0.7}),
        ("Width", {"width": 0.7, "sideGain": 0.333}),
    ],
}

# Preset file -> what its silent Modulator 6 moves ((destination, amount), ...), faded in by its Drift macro.
DRIFT = {
    "ballast.json": [("coupling", 1.0)],
    "floor-weight.json": [("coupling", 1.0)],
    "long-slide.json": [("drive", 1.0), ("coupling", 1.0)],
    "twin-filament.json": [("beat", 1.0)],
}


def own_routes(preset):
    """The preset's own routes: not the macros', nor those of a silent Modulator 6 (the Drift macro's)."""
    return [
        e for e in preset["modMatrix"]
        if not e["source"].startswith("Macro ") and not (e["source"] == "Mod 6" and preset["mod6Depth"] == 0)
    ]


def macro_routes(name, preset=None):
    """The routes the design adds to a preset: its Modulator 6 drift, then each macro's. A response curve
    drawn on one of them in the preset ("map") is kept, matched by source and destination."""
    drawn = {(e["source"], e["dest"]): e["map"] for e in (preset or {}).get("modMatrix", []) if "map" in e}

    def route(source, dest, amount):
        r = {"source": source, "dest": dest, "amount": amount}
        if (source, dest) in drawn:
            r["map"] = drawn[(source, dest)]
        return r

    routes = [route("Mod 6", dest, amount) for dest, amount in DRIFT.get(name, [])]
    for k, (_, moves) in enumerate(MACROS[name], start=1):
        routes += [route(f"Macro {k}", dest, amount) for dest, amount in moves.items()]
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
    used = {e["source"] for e in preset["modMatrix"] if e.get("amount", 0) != 0}
    missing = [str(k) for k in range(1, 9) if f"Macro {k}" not in used]
    if missing:
        return f"macros {', '.join(missing)} move nothing"
    if len(preset["modMatrix"]) > SLOTS:
        return f"{len(preset['modMatrix'])} routes do not fit {SLOTS} slots"
    if names != [n for n, _ in MACROS[name]] or preset["modMatrix"] != own_routes(preset) + macro_routes(name, preset):
        return "its macros are not the ones designed for it (run --rewrite)"
    return None


def assign(path, mode):
    preset = json.loads(path.read_text(encoding="utf-8"))
    if mode == "check":
        return problems(path.name, preset)
    if "macroNames" in preset and mode != "rewrite":
        return None
    if path.name not in MACROS:
        raise SystemExit(f"{path.name}: no macros designed for it")
    matrix = own_routes(preset) + macro_routes(path.name, preset)
    if len(matrix) > SLOTS:
        raise SystemExit(f"{path.name}: {len(matrix)} routes do not fit {SLOTS} slots")
    preset.pop("modMatrix")
    preset.pop("macroNames", None)
    preset["macroNames"] = [n for n, _ in MACROS[path.name]]
    preset["modMatrix"] = matrix
    # The layout clang-format gives JSON (one element per line), which CI checks.
    path.write_text(json.dumps(preset, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")
    return path.name


def main():
    mode = "check" if "--check" in sys.argv else "rewrite" if "--rewrite" in sys.argv else "assign"
    results = [(p.name, assign(p, mode)) for p in sorted(PRESETS.glob("*.json"))]
    if mode == "check":
        bad = [f"{name}: {why}" for name, why in results if why]
        if bad:
            raise SystemExit("presets without their macros:\n  " + "\n  ".join(bad))
        print(f"{len(results)} presets have their eight macros named and routed")
    else:
        print(f"{sum(1 for _, done in results if done)} presets given macros")


if __name__ == "__main__":
    main()
