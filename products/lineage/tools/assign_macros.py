#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Give every Lineage 2.0 factory preset its own eight musical macros.

Each preset's macros are written specifically for its sound: Macro 1 is its primary tonal move
(Filter, Open, Dark, Vowel, Comb, Shift, Warmth, Bright), Macro 8 is Width / Focus / Space / Halo,
and the six between are its signature character moves — Strata scrubbing/pitch/live-blend/window,
ADAA2 drive & Spice, filter 2 notch/phaser carving, motion depth/speed, harmonic tone/detune, and
phase-locked sub warmth.

Every macro rests at 0 so the preset sounds exactly as designed until moved, leaves at least 4 of
the 32 matrix slots free for the player, avoids dead Strata-only targets on non-Strata presets, and
keeps peak/RMS within +3 dB of rest.

Usage: tools/assign_macros.py [--check | --rewrite]   (from products/lineage)
"""

import json
import pathlib
import sys

PRESETS = pathlib.Path(__file__).resolve().parent.parent / "presets"
SLOTS = 32
NAME_LENGTH = 9

# Expressive convex response curve: opens early in first half, keeps pushing smoothly in second half
MAP_EARLY = [[0.0, 0.0, 0.0, "smooth"], [0.45, 0.64, 0.0, "smooth"], [1.0, 1.0, 0.0, "line"]]

# Valid modulation destination keys matching products/lineage/core/include/ln/params.h
VALID_DESTS = {
    "filt1Hz", "filt1Res", "drive", "tone", "filt2Hz", "filt2Res", "genMix", "subLevel",
    "unison", "detune", "subWarmth", "subSplit", "subPhase", "asym", "filt1Keytrack", "motion",
    "strataPos", "strataSpan", "strataPitch", "strataFine", "strataFade", "postDrive", "postTone", "strataSplit",
    "grainLen", "grainOverlap", "grainStretch", "grainShape", "grainSpray", "grainReverse", "grainSpread",
    "disperse", "density", "width", "glide", "attack", "decay", "sustain", "release",
    "outputGain", "ampVelocity",
    *(f"mod{m}Phase" for m in range(1, 7)),
    *(f"mod{m}Depth" for m in range(1, 7)),
    *(f"mod{m}Hz" for m in range(1, 7)),
    *(f"mod{m}Sustain" for m in range(1, 7)),
    *(f"mod{m}Speed" for m in range(1, 7)),
    *(f"mod{m}Swing" for m in range(1, 7)),
}

# Preset file -> its eight macros, each (name, {dest: amount | (amount, map_curve)}).
MACROS = {
    # ---- Strata (12) ----
    "01-strata-obsidian-crown.json": [
        ("Open", {"filt1Hz": 0.78, "outputGain": -0.18}),
        ("Live", {"genMix": (-0.82, MAP_EARLY), "postDrive": 0.46}),
        ("Growl", {"drive": 0.76, "asym": 0.45, "outputGain": -0.22}),
        ("Notch", {"filt2Hz": (-0.92, MAP_EARLY), "filt2Res": (-0.78, MAP_EARLY), "postTone": (-0.52, MAP_EARLY)}),
        ("Churn", {"mod1Depth": 0.92, "mod1Speed": 0.88, "motion": 0.84, "genMix": -0.42}),
        ("Scrub", {"strataPos": 0.85, "strataSpan": -0.58}),
        ("Weight", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.72, "outputGain": -0.16}),
        ("Space", {"disperse": 0.82, "width": 0.48, "density": 0.52}),
    ],
    "02-strata-velvet-horizon.json": [
        ("Bloom", {"filt1Hz": 0.82, "tone": 0.44, "outputGain": -0.20}),
        ("Live", {"genMix": -0.76, "strataPitch": 0.50}),
        ("Heat", {"drive": 0.76, "postDrive": 0.42, "outputGain": -0.24}),
        ("Carve", {"filt2Hz": (-0.92, MAP_EARLY), "filt2Res": (-0.78, MAP_EARLY), "postTone": (-0.54, MAP_EARLY)}),
        ("Swell", {"mod1Depth": (0.86, MAP_EARLY), "mod1Speed": 0.65, "motion": 0.60}),
        ("Window", {"strataSpan": -0.72, "strataPos": 0.65}),
        ("Body", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.68, "outputGain": -0.16}),
        ("Width", {"disperse": 0.78, "width": 0.44, "postTone": 0.48}),
    ],
    "03-strata-reverse-riptide.json": [
        ("Bite", {"filt1Hz": 0.76, "filt1Res": 0.30, "outputGain": -0.20}),
        ("Rewind", {"strataPos": 0.90, "strataSpan": -0.62}),
        ("Fold", {"drive": 0.74, "tone": 0.46, "outputGain": -0.22}),
        ("Phaser", {"filt2Hz": (-0.90, MAP_EARLY), "filt2Res": (0.58, MAP_EARLY), "postTone": (-0.64, MAP_EARLY)}),
        ("Tide", {"mod1Depth": 0.92, "mod2Depth": 0.86, "mod1Speed": 0.80, "motion": 0.84}),
        ("Pitch", {"strataPitch": 0.58, "strataFine": 0.40}),
        ("Anchor", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.72, "subLevel": 0.45, "outputGain": -0.16}),
        ("Wash", {"disperse": 0.80, "postTone": (-0.68, MAP_EARLY), "width": -0.56}),
    ],
    "04-strata-glass-freeze.json": [
        ("Vowel", {"filt1Hz": 0.82, "filt1Res": 0.36, "outputGain": -0.18}),
        ("Stretch", {"grainStretch": 0.72, "strataPos": 0.72, "grainSpray": 0.38}),
        ("Glitch", {"grainLen": -0.78, "grainOverlap": -0.72, "grainShape": -0.58}),
        ("Phaser", {"filt2Hz": -0.94, "filt2Res": -0.70, "postTone": (-0.66, MAP_EARLY)}),
        ("Drift", {"mod2Depth": 0.50, "mod3Depth": 0.50}),
        ("Cloud", {"grainOverlap": 0.58, "grainSpread": 0.54, "strataPitch": 0.50}),
        ("Weight", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Glass", {"disperse": 0.72, "postTone": 0.58, "width": -0.68}),
    ],
    "05-strata-poly-cathedral.json": [
        ("Open", {"filt1Hz": 0.78, "tone": 0.42, "outputGain": -0.22}),
        ("Choir", {"strataPitch": 0.58, "strataSplit": -0.55}),
        ("Warmth", {"drive": 0.76, "postDrive": 0.48, "outputGain": -0.24}),
        ("Carve", {"filt2Hz": -0.92, "filt2Res": -0.76, "postTone": (-0.86, MAP_EARLY)}),
        ("Breathe", {"mod1Depth": 0.92, "mod2Depth": 0.84, "mod1Speed": 0.76, "motion": 0.80}),
        ("Window", {"strataPos": 0.80, "strataSpan": -0.68}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.68, "outputGain": -0.16}),
        ("Spread", {"disperse": 0.80, "detune": 0.60, "postTone": 0.48}),
    ],
    "06-strata-octave-shimmer.json": [
        ("Comb", {"filt1Hz": 0.78, "filt1Res": 0.36, "outputGain": -0.18}),
        ("Shimmer", {"strataSplit": -0.72, "genMix": 0.44}),
        ("Metal", {"tone": 0.68, "drive": 0.68, "outputGain": -0.20}),
        ("Peak", {"filt2Hz": -0.92, "filt2Res": (0.78, MAP_EARLY), "postTone": (-0.86, MAP_EARLY)}),
        ("Motion", {"mod1Depth": (0.86, MAP_EARLY), "mod1Speed": 0.65, "motion": 0.62}),
        ("Detune", {"strataFine": -0.88, "detune": 0.58}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.68, "subLevel": 0.40, "outputGain": -0.16}),
        ("Halo", {"disperse": 0.76, "postTone": 0.54, "width": -0.64}),
    ],
    "07-strata-tape-scrub.json": [
        ("Edge", {"filt1Hz": 0.76, "filt1Res": 0.34, "outputGain": -0.20}),
        ("Scrub", {"strataPos": 0.82, "mod4Depth": -0.62}),
        ("Chili", {"drive": 0.76, "postDrive": 0.52, "outputGain": -0.24}),
        ("Notch", {"filt2Hz": (-0.92, MAP_EARLY), "filt2Res": (-0.78, MAP_EARLY), "postTone": (-0.54, MAP_EARLY)}),
        ("Whip", {"mod4Speed": 0.68, "mod1Depth": (0.72, MAP_EARLY)}),
        ("Live", {"genMix": -0.74, "strataFade": 0.72}),
        ("Sub", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.72, "outputGain": -0.16}),
        ("Space", {"disperse": 0.80, "postTone": (-0.68, MAP_EARLY), "width": -0.58}),
    ],
    "08-strata-neuro-stack.json": [
        ("Snarl", {"filt1Hz": 0.78, "filt1Res": 0.34, "outputGain": -0.20}),
        ("Live", {"genMix": -0.74, "strataPitch": 0.50}),
        ("Curry", {"drive": 0.84, "postDrive": 0.76, "postTone": 0.42, "outputGain": -0.22}),
        ("Phaser", {"filt2Hz": (-0.90, MAP_EARLY), "filt2Res": (-0.76, MAP_EARLY), "postTone": (-0.62, MAP_EARLY)}),
        ("Roll", {"mod1Depth": 0.94, "mod1Speed": 0.88, "motion": 0.86, "genMix": -0.48}),
        ("Slice", {"strataSpan": -0.70, "strataPos": 0.72}),
        ("Weight", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.72, "outputGain": -0.16}),
        ("Width", {"disperse": 0.76, "width": 0.44, "postTone": 0.52}),
    ],
    "09-strata-stutter-slice.json": [
        ("Focus", {"filt1Hz": 0.80, "filt1Res": 0.34, "outputGain": -0.18}),
        ("Slice", {"strataSpan": 0.82, "strataPos": 0.60}),
        ("Clip", {"drive": 0.76, "postDrive": 0.52, "outputGain": -0.24}),
        ("Notch", {"filt2Hz": (-0.94, MAP_EARLY), "filt2Res": (-0.88, MAP_EARLY), "postTone": (-0.90, MAP_EARLY)}),
        ("Rate", {"mod1Speed": 0.76, "mod1Depth": (0.78, MAP_EARLY), "motion": 0.58}),
        ("Shift", {"strataPitch": 0.64, "tone": 0.50}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.68, "outputGain": -0.16}),
        ("Space", {"disperse": 0.84, "width": 0.46, "postTone": 0.52}),
    ],
    "10-strata-lo-sub-engine.json": [
        ("Open", {"filt1Hz": 0.82, "tone": 0.52, "outputGain": -0.20}),
        ("Cavern", {"strataSplit": 0.78, "genMix": 0.44}),
        ("Heat", {"drive": 0.76, "postDrive": 0.46, "outputGain": -0.24}),
        ("Sweep", {"filt2Hz": -0.72, "filt2Res": 0.52}),
        ("Drift", {"mod1Depth": (0.84, MAP_EARLY), "mod1Speed": 0.65, "motion": 0.58}),
        ("Octave", {"strataPitch": 0.66, "strataPos": 0.65}),
        ("Weight", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Width", {"width": 0.62, "disperse": 0.82, "postTone": 0.50}),
    ],
    "11-strata-bode-warp.json": [
        ("Bode", {"filt1Hz": 0.82, "filt1Res": 0.34, "outputGain": -0.18}),
        ("Warp", {"strataPos": 0.82, "strataPitch": 0.56}),
        ("Bounce", {"drive": 0.72, "tone": 0.52, "outputGain": -0.22}),
        ("Notch", {"filt2Hz": (-0.94, MAP_EARLY), "filt2Res": (-0.82, MAP_EARLY), "postTone": (-0.58, MAP_EARLY)}),
        ("Spiral", {"mod1Depth": (0.76, MAP_EARLY), "mod1Speed": 0.62}),
        ("Window", {"strataSpan": -0.84, "strataSplit": -0.80, "postTone": -0.72}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.68, "outputGain": -0.16}),
        ("Tight", {"disperse": -0.68, "postTone": 0.56, "width": -0.60}),
    ],
    "12-strata-abyss-mirror.json": [
        ("Carve", {"filt1Hz": -0.84, "filt1Res": -0.64, "postTone": -0.82}),
        ("Mirror", {"strataPos": 0.82, "strataFine": 0.85}),
        ("Rectify", {"drive": 0.76, "postDrive": 0.48, "outputGain": -0.24}),
        ("Phaser", {"filt2Hz": (-0.92, MAP_EARLY), "filt2Res": (-0.78, MAP_EARLY), "postTone": (-0.68, MAP_EARLY)}),
        ("Swirl", {"mod2Depth": 0.94, "mod2Speed": 0.88, "motion": 0.86, "genMix": -0.48}),
        ("Live", {"genMix": -0.72, "strataPitch": 0.55}),
        ("Abyss", {"subWarmth": 0.96, "subSplit": 0.78, "filt1Hz": -0.24, "outputGain": -0.08}),
        ("Focus", {"disperse": 0.74, "postTone": 0.60, "width": -0.64}),
    ],

    # ---- Reese (7) ----
    "13-velvet-analog-reese.json": [
        ("Open", {"filt1Hz": 0.80, "filt1Res": 0.28, "outputGain": -0.20}),
        ("Tube", {"drive": 0.76, "asym": 0.46, "outputGain": -0.22}),
        ("Plasma", {"tone": 0.74, "detune": 0.62}),
        ("Notch", {"filt2Hz": -0.92, "filt2Res": -0.80, "mod2Depth": -0.46}),
        ("Roll", {"mod1Depth": (0.84, MAP_EARLY), "mod1Speed": 0.65, "motion": 0.56}),
        ("Smear", {"disperse": (0.88, MAP_EARLY), "density": 0.62, "filt2Hz": -0.56}),
        ("Weight", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Focus", {"width": -0.72, "density": 0.42}),
    ],
    "14-bristol-chest-roller.json": [
        ("Open", {"filt1Hz": 0.84, "filt1Res": 0.26, "outputGain": -0.22}),
        ("Grit", {"drive": 0.74, "asym": 0.44, "outputGain": -0.24}),
        ("Edge", {"tone": 0.76, "detune": 0.64}),
        ("Hollow", {"filt2Hz": -0.94, "filt2Res": -0.84, "mod2Depth": -0.46}),
        ("Swing", {"mod1Depth": 0.52, "mod1Speed": 0.58}),
        ("Glue", {"disperse": (0.88, MAP_EARLY), "density": (0.88, MAP_EARLY), "filt1Hz": 0.42, "outputGain": -0.14}),
        ("Chest", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Width", {"width": 0.62, "detune": 0.42}),
    ],
    "15-liquid-silk-drift.json": [
        ("Bright", {"filt1Hz": 0.84, "tone": 0.52, "outputGain": -0.20}),
        ("Warmth", {"drive": 0.78, "asym": 0.44, "outputGain": -0.24}),
        ("Pulse", {"tone": -0.72, "detune": 0.62}),
        ("Phaser", {"filt2Hz": -0.72, "filt2Res": 0.46}),
        ("Drift", {"mod1Depth": 0.54, "mod2Depth": 0.54, "motion": 0.42}),
        ("Phase", {"disperse": (0.86, MAP_EARLY), "density": 0.54, "filt2Hz": 0.58}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.14}),
        ("Focus", {"width": -0.68, "density": 0.44}),
    ],
    "16-heavy-detune-wall.json": [
        ("Dark", {"filt1Hz": -0.72, "filt1Res": 0.34, "outputGain": 0.14}),
        ("Heat", {"drive": 0.74, "asym": 0.44, "outputGain": -0.24}),
        ("Tight", {"detune": -0.76, "unison": -0.58}),
        ("Notch", {"filt2Hz": -0.92, "filt2Res": -0.82, "mod2Depth": -0.48}),
        ("Churn", {"mod1Depth": (0.84, MAP_EARLY), "mod1Speed": 0.65, "motion": 0.58}),
        ("Disperse", {"disperse": (0.88, MAP_EARLY), "density": 0.62, "filt2Hz": -0.68}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Mono", {"width": -0.84, "density": 0.44}),
    ],
    "17-poly-reese-pad.json": [
        ("Open", {"filt1Hz": 0.82, "tone": 0.46, "outputGain": -0.22}),
        ("Warmth", {"drive": 0.76, "asym": 0.42, "outputGain": -0.24}),
        ("Detune", {"detune": 0.72, "unison": 0.42}),
        ("Sweep", {"filt2Hz": -0.72, "filt2Res": 0.54, "outputGain": -0.28}),
        ("Breathe", {"mod1Depth": (0.86, MAP_EARLY), "mod1Speed": 0.65, "motion": 0.60}),
        ("Smear", {"disperse": (0.86, MAP_EARLY), "density": 0.56, "filt2Hz": -0.52}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.14}),
        ("Focus", {"width": -0.68, "density": 0.44}),
    ],
    "18-reese-stab-snap.json": [
        ("Bite", {"filt1Hz": 0.82, "filt1Res": 0.30, "outputGain": -0.22}),
        ("Snarl", {"drive": 0.76, "asym": 0.44, "outputGain": -0.24}),
        ("Tone", {"tone": -0.74, "detune": 0.62}),
        ("Peak", {"filt2Hz": -0.72, "filt2Res": 0.48}),
        ("Snap", {"mod5Depth": -0.68, "mod1Depth": 0.52}),
        ("Decay", {"decay": 0.72, "sustain": 0.56}),
        ("Sub", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.72, "subLevel": 0.45, "outputGain": -0.16}),
        ("Width", {"disperse": 0.82, "width": 0.46, "density": 0.40}),
    ],
    "19-midnight-glide-reese.json": [
        ("Open", {"filt1Hz": 0.86, "filt1Res": 0.28, "outputGain": -0.22}),
        ("Melt", {"drive": 0.76, "asym": 0.44, "outputGain": -0.24}),
        ("Edge", {"tone": 0.78, "detune": 0.58}),
        ("Notch", {"filt2Hz": -0.92, "filt2Res": -0.82, "mod2Depth": -0.46}),
        ("Swell", {"mod1Depth": (0.84, MAP_EARLY), "mod1Speed": 0.65, "motion": 0.58}),
        ("Glide", {"glide": 0.84, "disperse": (0.84, MAP_EARLY), "filt1Hz": 0.44, "outputGain": -0.14}),
        ("Abyss", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Focus", {"width": -0.66, "density": 0.46}),
    ],

    # ---- Neuro (7) ----
    "20-neuro-formant-crawler.json": [
        ("Vowel", {"filt1Hz": 0.80, "filt1Res": 0.34, "outputGain": -0.18}),
        ("Fold", {"drive": 0.74, "asym": 0.44, "outputGain": -0.22}),
        ("Throat", {"tone": 0.72, "detune": 0.58}),
        ("Notch", {"filt2Hz": -0.92, "filt2Res": -0.82, "mod2Depth": -0.46}),
        ("Talk", {"mod1Depth": 0.46, "mod1Speed": 0.58}),
        ("Phase", {"disperse": (0.86, MAP_EARLY), "density": 0.60, "filt2Hz": -0.58}),
        ("Sub", {"subWarmth": 0.96, "subSplit": 0.78, "filt1Hz": -0.24, "outputGain": -0.08}),
        ("Focus", {"width": -0.70, "density": 0.42}),
    ],
    "21-comb-resin-roller.json": [
        ("Comb", {"filt1Hz": 0.80, "filt1Res": 0.36, "outputGain": -0.18}),
        ("Grit", {"drive": 0.94, "asym": 0.85, "filt1Hz": 0.42, "outputGain": -0.22}),
        ("Sync", {"tone": -0.72, "detune": 0.60}),
        ("Notch", {"filt2Hz": -0.94, "filt2Res": -0.84, "mod2Depth": -0.48}),
        ("Roll", {"mod1Depth": 0.52, "mod2Speed": 0.56}),
        ("Smear", {"disperse": (0.86, MAP_EARLY), "density": 0.62, "filt1Hz": -0.48}),
        ("Sub", {"subWarmth": 0.96, "subSplit": 0.78, "filt1Hz": -0.24, "outputGain": -0.08}),
        ("Focus", {"width": -0.70, "density": 0.42}),
    ],
    "22-phaser-canyon-mid.json": [
        ("Open", {"filt1Hz": 0.78, "filt1Res": 0.32, "outputGain": -0.20}),
        ("Curry", {"drive": 0.72, "density": 0.38, "outputGain": -0.22}),
        ("Plasma", {"tone": 0.74, "detune": 0.60}),
        ("Canyon", {"filt2Hz": -0.90, "filt2Res": -0.76, "mod2Depth": -0.52}),
        ("Swirl", {"mod2Depth": 0.44, "mod2Speed": 0.58}),
        ("Tight", {"disperse": -0.68, "detune": -0.64, "width": -0.58}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Focus", {"width": -0.74, "density": 0.42}),
    ],
    "24-buchla-iron-fang.json": [
        ("Fang", {"filt1Hz": 0.78, "filt1Res": 0.34, "outputGain": -0.20}),
        ("Buchla", {"drive": 0.70, "asym": 0.44, "outputGain": -0.22}),
        ("Sync", {"tone": -0.74, "detune": 0.58}),
        ("Peak", {"filt2Hz": -0.72, "filt2Res": 0.40, "outputGain": -0.18}),
        ("Whip", {"mod5Depth": 0.52, "mod1Speed": 0.56}),
        ("Smear", {"disperse": (0.86, MAP_EARLY), "density": 0.60, "filt2Hz": 0.58}),
        ("Sub", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.72, "subLevel": 0.45, "outputGain": -0.16}),
        ("Focus", {"width": -0.70, "density": 0.42}),
    ],
    "25-bode-helical-neuro.json": [
        ("Shift", {"filt1Hz": 0.84, "filt1Res": 0.36, "outputGain": -0.18}),
        ("Bounce", {"drive": 0.74, "asym": 0.44, "outputGain": -0.22}),
        ("Ratio", {"tone": 0.72, "detune": 0.58}),
        ("Notch", {"filt2Hz": -0.94, "filt2Res": -0.84, "mod2Depth": -0.50}),
        ("Helix", {"mod1Depth": 0.48, "mod1Speed": 0.58}),
        ("Tight", {"disperse": -0.70, "detune": -0.64, "width": -0.56}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Focus", {"width": -0.74, "density": 0.44}),
    ],
    "26-stagger5-rectifier-fang.json": [
        ("Stagger", {"filt1Hz": 0.78, "filt1Res": 0.36, "outputGain": -0.20}),
        ("Rectify", {"drive": 0.74, "asym": 0.46, "outputGain": -0.22}),
        ("Sync", {"tone": -0.72, "detune": 0.60}),
        ("Notch", {"filt2Hz": -0.94, "filt2Res": -0.84, "mod2Depth": -0.46}),
        ("Chew", {"mod1Depth": (0.76, MAP_EARLY), "mod1Speed": 0.62}),
        ("Smear", {"disperse": (0.86, MAP_EARLY), "density": 0.62, "tone": 0.56}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.68, "outputGain": -0.16}),
        ("Focus", {"width": -0.70, "density": 0.44}),
    ],
    "27-varislope-postp1-growl.json": [
        ("Squelch", {"filt1Hz": 0.82, "filt1Res": 0.34, "outputGain": -0.20}),
        ("Wrap", {"drive": 0.76, "asym": 0.44, "outputGain": -0.24}),
        ("Pulse", {"tone": -0.72, "detune": 0.62}),
        ("Notch", {"filt2Hz": -0.94, "filt2Res": -0.82, "mod2Depth": -0.46}),
        ("Roll", {"mod1Depth": 0.48, "mod2Speed": 0.58}),
        ("Phase", {"disperse": (0.86, MAP_EARLY), "density": 0.62, "filt2Hz": -0.56}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Focus", {"width": -0.70, "density": 0.42}),
    ],

    # ---- Virus (6) ----
    "28-virus-hypersaw-chili.json": [
        ("Open", {"filt1Hz": 0.78, "filt1Res": 0.32, "outputGain": -0.20}),
        ("Chili", {"drive": 0.72, "density": 0.40, "outputGain": -0.24}),
        ("Swarm", {"detune": 0.66, "tone": -0.68}),
        ("Notch", {"filt2Hz": -0.92, "filt2Res": -0.80, "mod2Depth": -0.46}),
        ("Churn", {"mod1Depth": (0.84, MAP_EARLY), "mod1Speed": 0.65, "motion": 0.58}),
        ("Phase", {"disperse": (0.86, MAP_EARLY), "density": 0.62, "filt2Hz": -0.58}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Focus", {"width": -0.74, "density": 0.42}),
    ],
    "29-virus-grain-throat.json": [
        ("Vowel", {"filt1Hz": 0.80, "filt1Res": 0.34, "outputGain": -0.18}),
        ("Curry", {"drive": 0.74, "density": 0.38, "outputGain": -0.22}),
        ("Formant", {"tone": -0.74, "detune": 0.58}),
        ("Phaser", {"filt2Hz": -0.90, "filt2Res": -0.78, "mod2Depth": -0.46}),
        ("Speak", {"mod1Depth": 0.48, "mod1Speed": 0.58}),
        ("Smear", {"disperse": (0.86, MAP_EARLY), "density": 0.60, "filt2Hz": 0.62}),
        ("Sub", {"subWarmth": 0.96, "subSplit": 0.78, "filt1Hz": -0.24, "outputGain": -0.08}),
        ("Focus", {"width": -0.72, "density": 0.42}),
    ],
    "30-virus-tzfm-mercury.json": [
        ("Open", {"filt1Hz": 0.82, "filt1Res": 0.32, "outputGain": -0.20}),
        ("Fold", {"drive": 0.74, "asym": 0.44, "outputGain": -0.22}),
        ("Mercury", {"tone": 0.72, "detune": 0.58}),
        ("Peak", {"filt2Hz": -0.72, "filt2Res": 0.46}),
        ("Whip", {"mod5Depth": -0.62, "mod1Depth": 0.50}),
        ("Phase", {"disperse": (0.86, MAP_EARLY), "density": 0.62, "filt2Hz": 0.58}),
        ("Sub", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Focus", {"width": -0.70, "density": 0.42}),
    ],
    "31-virus-rate-crusher.json": [
        ("Dark", {"filt1Hz": -0.70, "filt1Res": 0.34, "outputGain": 0.14}),
        ("Crush", {"drive": 0.76, "asym": 0.42, "outputGain": -0.22}),
        ("Viper", {"tone": -0.72, "detune": 0.62}),
        ("Notch", {"filt2Hz": -0.94, "filt2Res": -0.84, "mod2Depth": -0.48}),
        ("Slew", {"mod1Depth": (0.76, MAP_EARLY), "mod1Speed": 0.62}),
        ("Smear", {"disperse": (0.90, MAP_EARLY), "density": 0.72, "filt1Res": 0.58, "filt2Hz": -0.54}),
        ("Sub", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.70, "outputGain": -0.16}),
        ("Focus", {"width": -0.70, "density": 0.42}),
    ],
    "32-virus-soft-sync-velvet.json": [
        ("Open", {"filt1Hz": 0.82, "filt1Res": 0.30, "outputGain": -0.20}),
        ("Tube", {"drive": 0.76, "asym": 0.46, "outputGain": -0.24}),
        ("Sync", {"tone": 0.74, "detune": 0.60, "outputGain": -0.28}),
        ("Phaser", {"filt2Hz": -0.84, "filt2Res": 0.52, "mod2Depth": -0.40}),
        ("Triplet", {"mod1Depth": 0.50, "mod1Speed": 0.58}),
        ("Phase", {"disperse": (0.86, MAP_EARLY), "density": 0.58, "filt2Hz": 0.60}),
        ("Sub", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.72, "subLevel": 0.45, "outputGain": -0.16}),
        ("Focus", {"width": -0.72, "density": 0.42}),
    ],
    "33-virus-grain-chords.json": [
        ("Open", {"filt1Hz": 0.80, "filt1Res": 0.30, "outputGain": -0.22}),
        ("Warmth", {"drive": 0.76, "asym": 0.42, "outputGain": -0.24}),
        ("Formant", {"tone": -0.72, "detune": 0.60}),
        ("Phaser", {"filt2Hz": -0.72, "filt2Res": 0.44}),
        ("Drift", {"mod1Depth": 0.50, "mod2Depth": 0.52}),
        ("Smear", {"disperse": (0.86, MAP_EARLY), "density": 0.58, "filt2Hz": 0.60}),
        ("Sub", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.72, "subLevel": 0.45, "outputGain": -0.16}),
        ("Focus", {"width": -0.68, "density": 0.44}),
    ],

    # ---- Halftime (4) ----
    "34-halftime-obsidian-fog.json": [
        ("Open", {"filt1Hz": 0.84, "filt1Res": 0.30, "outputGain": -0.22}),
        ("Heat", {"drive": 0.76, "asym": 0.44, "outputGain": -0.24}),
        ("Fog", {"tone": 0.76, "detune": 0.62}),
        ("Notch", {"filt2Hz": -0.92, "filt2Res": -0.82, "mod2Depth": -0.48}),
        ("Drift", {"mod1Depth": (0.84, MAP_EARLY), "mod1Speed": 0.65, "motion": 0.58}),
        ("Tight", {"disperse": -0.68, "detune": -0.64, "width": -0.58}),
        ("Weight", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Focus", {"width": -0.72, "density": 0.46}),
    ],
    "35-halftime-strata-ghost.json": [
        ("Carve", {"filt1Hz": -0.84, "filt1Res": -0.64, "postTone": -0.82}),
        ("Ghost", {"strataPos": 0.86, "strataSpan": -0.62}),
        ("Sine", {"drive": 0.74, "tone": 0.56, "outputGain": -0.22}),
        ("Phaser", {"filt2Hz": (-0.86, MAP_EARLY), "filt2Res": 0.48, "postTone": (-0.56, MAP_EARLY)}),
        ("Drift", {"mod1Depth": (0.84, MAP_EARLY), "mod1Speed": 0.65, "motion": 0.60}),
        ("Pitch", {"strataPitch": 0.58, "genMix": -0.52}),
        ("Abyss", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.72, "subLevel": 0.45, "outputGain": -0.16}),
        ("Focus", {"disperse": 0.72, "postTone": 0.56, "width": -0.64}),
    ],
    "36-halftime-tectonic-drop.json": [
        ("Open", {"filt1Hz": 0.86, "filt1Res": 0.30, "outputGain": -0.22}),
        ("Chili", {"drive": 0.74, "density": 0.40, "outputGain": -0.24}),
        ("Fold", {"tone": 0.76, "detune": 0.64}),
        ("Sweep", {"filt2Hz": -0.72, "filt2Res": 0.52}),
        ("Drop", {"mod5Depth": -0.58, "mod1Depth": 0.52}),
        ("Phase", {"disperse": (0.86, MAP_EARLY), "density": 0.62, "filt2Hz": 0.60}),
        ("Weight", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.66, "outputGain": -0.16}),
        ("Width", {"width": 0.58, "detune": 0.42}),
    ],
    "37-halftime-freeze-monolith.json": [
        ("Comb", {"filt1Hz": 0.80, "filt1Res": 0.36, "outputGain": -0.18}),
        ("Ratchet", {"grainLen": -0.84, "grainOverlap": -0.62, "grainShape": -0.45}),
        ("Heat", {"drive": 0.84, "postDrive": 0.78, "postTone": 0.44, "outputGain": -0.22}),
        ("Notch", {"filt2Hz": (-0.94, MAP_EARLY), "filt2Res": (-0.82, MAP_EARLY), "postTone": (-0.54, MAP_EARLY)}),
        ("Reverse", {"grainReverse": 0.85, "grainStretch": -0.68, "grainSpread": 0.45}),
        ("Live", {"genMix": -0.72, "tone": -0.52}),
        ("Sub", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.72, "subLevel": 0.45, "outputGain": -0.16}),
        ("Focus", {"disperse": 0.74, "postTone": 0.56, "width": -0.62}),
    ],

    # ---- Sub (4) ----
    "23-speaker-safe-warm-sub.json": [
        ("Growl", {"filt1Hz": 0.90, "tone": 0.65, "outputGain": -0.24}),
        ("Heat", {"drive": 0.85, "asym": 0.48, "outputGain": -0.26}),
        ("Fold", {"tone": 0.88, "filt1Hz": 0.48, "outputGain": -0.44}),
        ("Sweep", {"filt2Hz": 0.82, "filt1Hz": 0.56, "outputGain": -0.20}),
        ("Drift", {"mod6Depth": 0.92, "filt1Hz": 0.50}),
        ("Smear", {"disperse": 0.90, "filt1Hz": 0.44}),
        ("Warmth", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.74, "subLevel": 0.45, "outputGain": -0.18}),
        ("Halo", {"width": 0.88, "detune": 0.74, "filt1Hz": 0.54}),
    ],
    "38-pure-obsidian-anchor.json": [
        ("Open", {"filt1Hz": 0.92, "tone": 0.68, "outputGain": -0.24}),
        ("Heat", {"drive": 0.86, "asym": 0.52, "outputGain": -0.28}),
        ("Harm", {"tone": 0.90, "filt1Hz": 0.52, "outputGain": -0.46}),
        ("Body", {"filt2Hz": 0.84, "filt1Hz": 0.58, "outputGain": -0.22}),
        ("Drift", {"mod6Depth": 0.94, "filt1Hz": 0.54}),
        ("Glue", {"disperse": 0.90, "filt1Hz": 0.46}),
        ("Warmth", {"subWarmth": (0.94, MAP_EARLY), "subSplit": 0.68, "outputGain": -0.18}),
        ("Halo", {"width": 0.90, "detune": 0.78, "filt1Hz": 0.56}),
    ],
    "39-sub-fold-boiler.json": [
        ("Open", {"filt1Hz": 0.88, "filt1Res": 0.32, "outputGain": -0.22}),
        ("Boiler", {"drive": 0.80, "asym": 0.48, "outputGain": -0.24}),
        ("Fold", {"tone": 0.80, "detune": 0.64, "outputGain": -0.20}),
        ("Notch", {"filt2Hz": -0.68, "filt2Res": 0.54, "filt1Hz": 0.36}),
        ("Pulse", {"mod1Depth": 0.78, "mod2Depth": 0.72, "filt1Hz": 0.44, "mod1Speed": 0.56}),
        ("Phase", {"disperse": 0.86, "density": 0.50, "filt1Hz": 0.32}),
        ("Weight", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.72, "subLevel": 0.45, "outputGain": -0.18}),
        ("Width", {"width": 0.76, "detune": 0.44, "filt1Hz": 0.34}),
    ],
    "40-strata-sub-harmonics.json": [
        ("Open", {"filt1Hz": 0.96, "tone": 0.74, "outputGain": -0.22}),
        ("Halo", {"strataSplit": -0.66, "genMix": 0.48}),
        ("Warmth", {"drive": (0.86, MAP_EARLY), "postDrive": 0.54, "asym": 0.52, "outputGain": -0.24}),
        ("Phaser", {"filt2Hz": -0.92, "filt2Res": 0.58, "postTone": -0.52}),
        ("Swirl", {"mod1Depth": 0.92, "mod2Depth": 0.88, "mod1Speed": 0.82, "motion": 0.84}),
        ("Octave", {"strataPitch": -0.62, "strataFine": 0.72}),
        ("Sub", {"subWarmth": (0.96, MAP_EARLY), "subSplit": 0.74, "subLevel": 0.45, "outputGain": -0.18}),
        ("Space", {"disperse": 0.84, "width": 0.54, "postTone": 0.56}),
    ],
}

# Silent Modulator 6 drift routes for pure Sub presets (enabled by their Drift macro)
DRIFT = {
    "23-speaker-safe-warm-sub.json": [("filt1Hz", 0.55), ("tone", 0.45)],
    "38-pure-obsidian-anchor.json": [("filt1Hz", 0.58), ("tone", 0.48)],
}


def own_routes(preset):
    """Keep the preset's own non-macro routes (excluding silent Mod 6 drift routes)."""
    return [
        e
        for e in preset.get("modMatrix", [])
        if not e["source"].startswith("Macro ")
        and not (e["source"] == "Mod 6" and preset.get("mod6Depth", 0) == 0)
    ]


def macro_routes(name):
    def route(source, dest, val):
        if isinstance(val, tuple):
            amt, m = val
        else:
            amt, m = val, None
        entry = {"source": source, "dest": dest, "amount": amt}
        if m is not None:
            entry["map"] = m
        return entry

    routes = [route("Mod 6", dest, amount) for dest, amount in DRIFT.get(name, [])]
    for k, (_, moves) in enumerate(MACROS[name], start=1):
        routes += [route(f"Macro {k}", dest, val) for dest, val in moves.items()]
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
    for k in range(1, 9):
        if preset.get(f"macro{k}", 0.0) != 0.0:
            return f"macro{k} does not rest at 0.0"
    matrix = preset.get("modMatrix", [])
    has_strata = bool(preset.get("autoPrint", False)) or preset.get("genMix", 0.0) > 0.01
    is_freeze = has_strata and preset.get("strataDir") == "Freeze"
    grain_dests = {"grainLen", "grainOverlap", "grainStretch", "grainShape", "grainSpray", "grainReverse", "grainSpread"}
    for e in matrix:
        dest = e.get("dest", "")
        if dest not in VALID_DESTS:
            return f'unknown modulation destination "{dest}"'
        if not has_strata and dest in ("postDrive", "postTone"):
            return f'dead Strata-only destination "{dest}" on non-Strata preset'
        if not is_freeze and dest in grain_dests:
            return f'dead Freeze-only destination "{dest}" on non-Freeze preset'
    used = {e["source"] for e in matrix if e.get("amount", 0) != 0}
    missing = [str(k) for k in range(1, 9) if f"Macro {k}" not in used]
    if missing:
        return f"macros {', '.join(missing)} move nothing"
    if len(matrix) > SLOTS - 4:
        return f"{len(matrix)} routes leave fewer than 4 free slots of {SLOTS}"
    if names != [n for n, _ in MACROS[name]] or matrix != own_routes(preset) + macro_routes(name):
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
    matrix = own_routes(preset) + macro_routes(path.name)
    if len(matrix) > SLOTS - 4:
        raise SystemExit(f"{path.name}: {len(matrix)} routes leave fewer than 4 free slots of {SLOTS}")
    preset.pop("modMatrix", None)
    preset.pop("macroNames", None)
    preset["macroNames"] = [n for n, _ in MACROS[path.name]]
    preset["modMatrix"] = matrix
    path.write_text(json.dumps(preset, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")
    return path.name


def main():
    mode = "check" if "--check" in sys.argv else "rewrite" if "--rewrite" in sys.argv else "assign"
    files = sorted(PRESETS.glob("*.json"))
    file_names = {p.name for p in files}
    if mode == "check":
        orphans = sorted((set(MACROS) | set(DRIFT)) - file_names)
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
