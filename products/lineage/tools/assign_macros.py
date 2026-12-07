#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Give every Lineage 2.0 factory preset its own eight musical macros.

Each preset's macros are written for its sound: Macro 1 is its main tonal move (Open, Bloom, Vowel,
Comb, Helix, Mellow), Macro 8 is its width or space, and the six between are what is most characterful
about that preset: its drive, its notch or phaser, its modulator's depth and speed, its core's sync,
FM or fold, its detune, its Strata print (blend, window, grains), its sub.

Every macro rests at 0 so the preset sounds exactly as designed until moved, leaves at least 4 of
the 32 matrix slots free for the player, avoids dead Strata-only targets on non-Strata presets, and
keeps peak/RMS within +3 dB of rest (drive and sub moves carry a small Output trim).
Audit: .claude/skills/hba-preset-macros/scripts/macro_audit.py with build/engine/tools/ln-render.

Usage: tools/assign_macros.py [--check | --rewrite]   (from products/lineage)
"""

import json
import pathlib
import re
import sys

PRESETS = pathlib.Path(__file__).resolve().parent.parent / "presets"
PARAMS_HEADER = pathlib.Path(__file__).resolve().parent.parent / "core" / "include" / "ln" / "params.h"
SLOTS = 32
NAME_LENGTH = 9

# Expressive convex response curve: opens early in first half, keeps pushing smoothly in second half
MAP_EARLY = [[0.0, 0.0, 0.0, "smooth"], [0.45, 0.64, 0.0, "smooth"], [1.0, 1.0, 0.0, "line"]]

# Modulation destinations a factory preset may use; --check confirms each is a key in params.h.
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
        ("Open", {"filt1Hz": 0.45, "outputGain": -0.10}),
        ("Print", {"genMix": 0.50, "postDrive": 0.30}),
        ("Growl", {"drive": 0.50, "asym": 0.30, "outputGain": -0.15}),
        ("Detune", {"detune": 0.50, "unison": 0.20}),
        ("Churn", {"mod1Depth": 0.80, "mod1Speed": 0.90}),
        ("Scrub", {"strataPos": 1.00, "strataSpan": -0.60, "genMix": 0.30}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Space", {"width": 0.50, "disperse": 0.40}),
    ],
    "02-strata-velvet-horizon.json": [
        ("Bloom", {"filt1Hz": 0.45, "outputGain": -0.10}),
        ("Phase", {"filt2Hz": -0.60, "filt2Res": 0.60}),
        ("Heat", {"drive": 0.55, "outputGain": -0.12}),
        ("Sweep", {"mod2Speed": 0.60, "mod2Depth": 0.30}),
        ("Crunch", {"postDrive": 1.00, "drive": 0.30, "outputGain": -0.10}),
        ("Window", {"strataSpan": -0.60, "strataPos": 0.50}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Width", {"width": 0.60, "detune": 0.40}),
    ],
    "03-strata-reverse-riptide.json": [
        ("Bite", {"filt1Hz": 0.40, "filt1Res": 0.20, "outputGain": -0.10}),
        ("Sync", {"tone": 0.50}),
        ("Fold", {"drive": 0.50, "outputGain": -0.15}),
        ("Rewind", {"strataPos": 0.70, "strataSpan": -0.50}),
        ("Tide", {"mod1Depth": 0.70, "mod1Speed": 0.90}),
        ("Crunch", {"postDrive": 1.00, "drive": 0.30, "outputGain": -0.10}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Wash", {"disperse": 0.60, "width": 0.40}),
    ],
    "04-strata-glass-freeze.json": [
        ("Vowel", {"filt1Hz": 0.50}),
        ("Stretch", {"grainStretch": 0.60, "strataPos": 0.40}),
        ("Glitch", {"grainLen": -0.60, "grainOverlap": -0.40}),
        ("Cloud", {"grainOverlap": 0.50, "grainSpray": 0.50, "grainSpread": 0.50}),
        ("Drift", {"mod2Depth": 0.40, "mod3Depth": 0.40}),
        ("Freeze", {"genMix": 0.50}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Glass", {"width": 0.40, "disperse": 0.50}),
    ],
    "05-strata-poly-cathedral.json": [
        ("Open", {"filt1Hz": 0.45, "outputGain": -0.10}),
        ("Choir", {"genMix": (1.00, MAP_EARLY), "strataSplit": -0.60}),
        ("Warmth", {"drive": 0.60, "outputGain": -0.12}),
        ("Detune", {"detune": 0.60, "unison": 0.30}),
        ("Breathe", {"mod1Depth": 0.70, "mod1Speed": 0.90}),
        ("Crunch", {"postDrive": 1.00, "drive": 0.30, "outputGain": -0.10}),
        ("Swell", {"attack": 0.50}),
        ("Focus", {"width": -0.90}),
    ],
    "06-strata-octave-shimmer.json": [
        ("Open", {"filt1Hz": 0.70, "outputGain": -0.12}),
        ("Shimmer", {"genMix": 0.70}),
        ("Heat", {"drive": 0.80, "outputGain": -0.15}),
        ("Crunch", {"postDrive": 1.00, "drive": 0.30, "outputGain": -0.10}),
        ("Swell", {"attack": 0.60}),
        ("Detune", {"detune": 0.50, "unison": 0.25}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Halo", {"width": 1.00, "disperse": 0.50, "detune": 0.30}),
    ],
    "07-strata-tape-scrub.json": [
        ("Edge", {"filt1Hz": 0.80, "outputGain": -0.15}),
        ("Scrub", {"mod4Depth": 0.40, "mod4Speed": 0.50}),
        ("Chili", {"drive": 0.55, "outputGain": -0.15}),
        ("Sync", {"tone": 0.50}),
        ("Print", {"genMix": 0.45}),
        ("Live", {"genMix": -0.80}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Space", {"width": 0.50, "disperse": 0.50}),
    ],
    "08-strata-neuro-stack.json": [
        ("Snarl", {"filt1Hz": (0.60, MAP_EARLY), "filt1Res": (0.40, MAP_EARLY), "outputGain": -0.12}),
        ("Notch", {"filt2Hz": (-1.00, MAP_EARLY), "filt2Res": (-0.80, MAP_EARLY)}),
        ("Curry", {"drive": 0.45, "postDrive": 0.50, "outputGain": -0.15}),
        ("Detune", {"detune": 0.60, "unison": 0.20}),
        ("Stack", {"genMix": 0.55, "postDrive": 0.50}),
        ("Slice", {"strataSpan": -0.60, "strataPos": 0.50}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Width", {"width": 0.50, "disperse": 0.50}),
    ],
    "09-strata-stutter-slice.json": [
        ("Focus", {"filt1Hz": 0.40, "outputGain": -0.10}),
        ("Stutter", {"strataSpan": -0.28}),
        ("Clip", {"drive": 0.55, "outputGain": -0.15}),
        ("Pulse", {"tone": 0.50}),
        ("Rate", {"mod1Depth": 0.70, "mod1Speed": 0.90}),
        ("Crunch", {"postDrive": 1.00, "drive": 0.30, "outputGain": -0.10}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Space", {"width": 0.50, "disperse": 0.50}),
    ],
    "10-strata-lo-sub-engine.json": [
        ("Open", {"filt1Hz": 0.45, "outputGain": -0.10}),
        ("Fold", {"tone": 0.50}),
        ("Heat", {"drive": 0.55, "outputGain": -0.12}),
        ("Cavern", {"strataSplit": 1.00, "genMix": 0.50}),
        ("Pulse", {"mod1Depth": 0.50, "mod1Speed": 0.50}),
        ("Detune", {"detune": 0.50, "unison": 0.30}),
        ("Weight", {"subLevel": 0.50, "subWarmth": 0.50, "outputGain": -0.06}),
        ("Width", {"width": 0.50}),
    ],
    "11-strata-bode-warp.json": [
        ("Warp", {"filt1Hz": 0.02}),
        ("Metal", {"tone": 0.50}),
        ("Bounce", {"drive": 0.55, "outputGain": -0.12}),
        ("Dark", {"filt2Hz": -1.00, "postTone": -0.80}),
        ("Print", {"genMix": 0.90}),
        ("Scrub", {"strataPos": 1.00, "strataSpan": -0.60, "genMix": 0.30}),
        ("Weight", {"subLevel": 0.50, "outputGain": -0.05}),
        ("Focus", {"width": -0.90}),
    ],
    "12-strata-abyss-mirror.json": [
        ("Throat", {"tone": 0.50}),
        ("Crunch", {"postDrive": 1.00, "drive": 0.30, "outputGain": -0.10}),
        ("Rectify", {"drive": 0.60, "outputGain": -0.15}),
        ("Live", {"genMix": -1.00}),
        ("Grit", {"asym": 1.00, "drive": 0.35, "outputGain": -0.10}),
        ("Detune", {"strataFine": -0.50, "detune": 0.40}),
        ("Abyss", {"subLevel": 0.50, "subWarmth": 0.50, "outputGain": -0.06}),
        ("Space", {"width": 0.50, "disperse": 0.50}),
    ],
    # ---- Reese (7) ----
    "13-velvet-analog-reese.json": [
        ("Open", {"filt1Hz": 0.50, "outputGain": -0.12}),
        ("Squelch", {"filt1Res": 0.60}),
        ("Tube", {"drive": 0.60, "outputGain": -0.12}),
        ("Detune", {"detune": 0.50, "unison": 0.30}),
        ("Roll", {"mod1Depth": 0.60, "mod1Speed": 0.60}),
        ("Grit", {"asym": 1.00, "drive": 0.35, "outputGain": -0.10}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Width", {"width": 0.60}),
    ],
    "14-bristol-chest-roller.json": [
        ("Open", {"filt1Hz": 0.40, "outputGain": -0.10}),
        ("Notch", {"filt2Hz": 1.00, "filt2Res": -0.70}),
        ("Growl", {"drive": 0.50, "asym": 0.40, "outputGain": -0.15}),
        ("Squelch", {"filt1Res": 0.70}),
        ("Grit", {"asym": 1.00, "drive": 0.35, "outputGain": -0.10}),
        ("Detune", {"detune": 0.50, "unison": 0.30}),
        ("Weight", {"subLevel": 0.50, "outputGain": -0.05}),
        ("Width", {"width": 0.60}),
    ],
    "15-liquid-silk-drift.json": [
        ("Silk", {"filt1Hz": 0.45, "outputGain": -0.10}),
        ("Phase", {"filt2Hz": -0.60, "filt2Res": 0.60}),
        ("Warmth", {"drive": 0.60, "outputGain": -0.12}),
        ("Drift", {"mod2Speed": 0.60, "mod2Depth": 0.30}),
        ("Pulse", {"tone": 0.50}),
        ("Detune", {"detune": 0.50}),
        ("Weight", {"subLevel": 0.50, "outputGain": -0.05}),
        ("Focus", {"width": -0.90}),
    ],
    "16-heavy-detune-wall.json": [
        ("Mellow", {"filt1Hz": -0.50}),
        ("Wall", {"detune": 0.60}),
        ("Heat", {"drive": 0.50, "outputGain": -0.12}),
        ("Grit", {"asym": 1.00, "drive": 0.35, "outputGain": -0.10}),
        ("Bite", {"filt1Res": 0.90, "filt1Hz": -0.20}),
        ("Swell", {"attack": 0.60}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Focus", {"width": -0.80}),
    ],
    "17-poly-reese-pad.json": [
        ("Open", {"filt1Hz": 0.45, "outputGain": -0.10}),
        ("Detune", {"detune": 0.60, "unison": 0.30}),
        ("Warmth", {"drive": 0.60, "outputGain": -0.12}),
        ("Breathe", {"mod1Depth": 0.70, "mod1Speed": 0.90}),
        ("Slope", {"tone": 0.60}),
        ("Swell", {"attack": 0.60}),
        ("Weight", {"subLevel": 0.50, "outputGain": -0.05}),
        ("Focus", {"width": -0.90}),
    ],
    "18-reese-stab-snap.json": [
        ("Open", {"filt1Hz": 0.45, "outputGain": -0.10}),
        ("Snap", {"mod5Depth": 0.25, "filt1Res": 0.30}),
        ("Clip", {"drive": 0.55, "outputGain": -0.12}),
        ("Decay", {"decay": 0.50, "sustain": 0.30}),
        ("Nasal", {"filt2Res": 0.50, "filt2Hz": 0.30}),
        ("Detune", {"detune": 0.50}),
        ("Weight", {"subLevel": 0.50, "outputGain": -0.05}),
        ("Width", {"width": 0.60}),
    ],
    "19-midnight-glide-reese.json": [
        ("Open", {"filt1Hz": 0.45, "outputGain": -0.10}),
        ("Grit", {"asym": 1.00, "drive": 0.35, "outputGain": -0.10}),
        ("Heat", {"drive": 0.55, "outputGain": -0.12}),
        ("Notch", {"filt2Hz": -0.55, "filt2Res": -0.50}),
        ("Drift", {"mod2Depth": 0.70, "mod2Speed": 0.90}),
        ("Detune", {"detune": 0.50, "unison": 0.30}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Width", {"width": 0.60}),
    ],
    # ---- Neuro (7) ----
    "20-neuro-formant-crawler.json": [
        ("Vowel", {"filt1Hz": 0.45}),
        ("Crawl", {"mod1Depth": 0.50, "mod1Speed": 0.90}),
        ("Fold", {"drive": 0.50, "outputGain": -0.12}),
        ("Dark", {"filt2Hz": -0.80}),
        ("Detune", {"detune": 0.50, "unison": 0.30}),
        ("Grit", {"asym": 0.90, "drive": 0.25, "outputGain": -0.08}),
        ("Weight", {"subLevel": 0.50, "outputGain": -0.05}),
        ("Width", {"width": 0.60}),
    ],
    "21-comb-resin-roller.json": [
        ("Comb", {"filt1Hz": 0.40}),
        ("Resin", {"filt1Res": (1.00, MAP_EARLY)}),
        ("Growl", {"drive": 0.50, "outputGain": -0.12}),
        ("Roll", {"mod1Speed": 0.60, "mod1Depth": 0.30}),
        ("Sync", {"tone": 0.50}),
        ("Dark", {"filt2Hz": -0.80}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Width", {"width": 0.60}),
    ],
    "22-phaser-canyon-mid.json": [
        ("Open", {"filt1Hz": 0.40, "outputGain": -0.10}),
        ("Canyon", {"filt2Hz": -0.60, "filt2Res": 0.60}),
        ("Curry", {"drive": 0.50, "outputGain": -0.12}),
        ("Sweep", {"mod2Speed": 0.60, "mod2Depth": 0.30}),
        ("Detune", {"detune": 0.50, "unison": 0.30}),
        ("Bite", {"filt1Res": 0.60}),
        ("Weight", {"subLevel": 0.50, "outputGain": -0.05}),
        ("Focus", {"width": -0.90}),
    ],
    "23-speaker-safe-warm-sub.json": [
        ("Open", {"filt1Hz": 0.50}),
        ("Glow", {"subWarmth": (1.00, MAP_EARLY), "subSplit": 0.80}),
        ("Fold", {"tone": 0.60}),
        ("Heat", {"drive": 0.60, "outputGain": -0.10}),
        ("Pluck", {"sustain": -0.70, "decay": -0.25}),
        ("Detune", {"detune": 0.60, "unison": 0.40}),
        ("Grit", {"asym": 0.90, "drive": 0.30}),
        ("Width", {"width": 0.60}),
    ],
    "24-west-fold-iron-fang.json": [
        ("Open", {"filt1Hz": 0.60, "outputGain": -0.12}),
        ("Sync", {"tone": 0.40}),
        ("Fang", {"mod5Depth": 0.30, "drive": 0.30, "outputGain": -0.12}),
        ("Peak", {"filt2Res": 0.50, "filt2Hz": 0.30}),
        ("Detune", {"detune": 0.50, "unison": 0.30}),
        ("Grit", {"asym": 0.90, "drive": 0.25, "outputGain": -0.08}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Width", {"width": 0.60}),
    ],
    "25-bode-helical-neuro.json": [
        ("Helix", {"filt1Hz": 0.015}),
        ("Bright", {"filt2Hz": 0.50}),
        ("Bounce", {"drive": 0.55, "outputGain": -0.12}),
        ("Swirl", {"filt1Res": 0.90}),
        ("Grit", {"asym": 1.00, "drive": 0.35, "outputGain": -0.10}),
        ("Detune", {"detune": 0.50, "unison": 0.30}),
        ("Weight", {"subLevel": 0.50, "outputGain": -0.05}),
        ("Focus", {"width": -0.60}),
    ],
    "26-stagger5-rectifier-fang.json": [
        ("Open", {"filt1Hz": 1.00, "filt1Res": 0.20, "outputGain": -0.15}),
        ("Notch", {"filt2Hz": -0.40, "filt2Res": 0.30}),
        ("Rectify", {"drive": 0.55, "outputGain": -0.12}),
        ("Sync", {"tone": 0.40}),
        ("Rate", {"mod1Speed": 0.60, "mod1Depth": 0.30}),
        ("Detune", {"detune": 0.50}),
        ("Weight", {"subLevel": 0.50, "outputGain": -0.05}),
        ("Width", {"width": 0.60}),
    ],
    "27-varislope-postp1-growl.json": [
        ("Open", {"filt1Hz": 0.40, "outputGain": -0.10}),
        ("Wobble", {"mod1Depth": 0.40, "mod1Speed": 0.50}),
        ("Wrap", {"drive": 0.50, "outputGain": -0.12}),
        ("Notch", {"filt2Hz": -0.40, "filt2Res": 0.30}),
        ("Squelch", {"filt1Res": 0.50}),
        ("Grit", {"asym": 1.00, "drive": 0.35, "outputGain": -0.10}),
        ("Weight", {"subLevel": 0.50, "outputGain": -0.05}),
        ("Width", {"width": 0.60}),
    ],
    # ---- Digital (6) ----
    "28-digital-hypersaw-chili.json": [
        ("Open", {"filt1Hz": 0.40, "outputGain": -0.10}),
        ("Notch", {"filt2Hz": -0.55, "filt2Res": -0.50}),
        ("Chili", {"drive": 0.50, "outputGain": -0.12}),
        ("Sweep", {"mod2Depth": 0.70, "mod2Speed": 0.90}),
        ("Detune", {"detune": 0.50, "unison": 0.10}),
        ("Grit", {"asym": 0.90, "drive": 0.25, "outputGain": -0.08}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Focus", {"width": -0.70}),
    ],
    "29-digital-grain-throat.json": [
        ("Vowel", {"filt1Hz": 0.45}),
        ("Throat", {"tone": 0.50}),
        ("Curry", {"drive": 0.50, "outputGain": -0.12}),
        ("Talk", {"mod1Speed": 0.60, "mod1Depth": 0.30}),
        ("Snarl", {"asym": 0.90, "drive": 0.25, "outputGain": -0.08}),
        ("Detune", {"detune": 0.50}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Width", {"width": 0.60}),
    ],
    "30-digital-tzfm-mercury.json": [
        ("Open", {"filt1Hz": 0.40, "outputGain": -0.10}),
        ("Metal", {"tone": 0.50}),
        ("Fold", {"drive": 0.55, "outputGain": -0.12}),
        ("Bark", {"mod5Depth": 0.30}),
        ("Peak", {"filt2Res": 0.50, "filt2Hz": 0.30}),
        ("Detune", {"detune": 0.50}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Width", {"width": 0.60}),
    ],
    "31-digital-rate-crusher.json": [
        ("Mellow", {"filt1Hz": -0.50}),
        ("Crush", {"drive": 0.55, "outputGain": -0.10}),
        ("Sync", {"tone": 0.50}),
        ("Rate", {"mod1Speed": 0.60, "mod1Depth": 0.30}),
        ("Detune", {"detune": 0.50}),
        ("Grit", {"asym": 0.90, "drive": 0.25, "outputGain": -0.08}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Width", {"width": 0.60}),
    ],
    "32-digital-soft-sync-velvet.json": [
        ("Open", {"filt1Hz": 0.45, "outputGain": -0.10}),
        ("Phase", {"filt2Hz": -0.60, "filt2Res": 0.60}),
        ("Heat", {"drive": 0.55, "outputGain": -0.12}),
        ("Sweep", {"mod2Speed": 0.90, "mod2Depth": 0.40, "outputGain": -0.20}),
        ("Sync", {"tone": 0.50}),
        ("Detune", {"detune": 0.50}),
        ("Weight", {"subLevel": 0.50, "outputGain": -0.05}),
        ("Focus", {"width": -0.90}),
    ],
    "33-digital-grain-chords.json": [
        ("Open", {"filt1Hz": 0.45, "outputGain": -0.10}),
        ("Throat", {"tone": 0.50}),
        ("Warmth", {"drive": 0.60, "outputGain": -0.12}),
        ("Phase", {"filt2Hz": -0.60, "filt2Res": 0.60}),
        ("Sweep", {"mod2Speed": 0.60, "mod2Depth": 0.30}),
        ("Detune", {"detune": 0.50}),
        ("Swell", {"attack": 0.60}),
        ("Focus", {"width": -0.90}),
    ],
    # ---- Halftime (4) ----
    "34-halftime-obsidian-fog.json": [
        ("Open", {"filt1Hz": 0.45, "outputGain": -0.10}),
        ("Notch", {"filt2Hz": -0.55, "filt2Res": -0.50}),
        ("Heat", {"drive": 0.55, "outputGain": -0.12}),
        ("Grit", {"asym": 1.00, "drive": 0.35, "outputGain": -0.10}),
        ("Warp", {"tone": 0.60}),
        ("Detune", {"detune": 0.50}),
        ("Abyss", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Width", {"width": 0.60}),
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
        ("Open", {"filt1Hz": 0.40, "outputGain": -0.10}),
        ("Drop", {"mod5Depth": 0.25, "filt1Hz": -0.40}),
        ("Chili", {"drive": 0.55, "outputGain": -0.12}),
        ("Fold", {"tone": 0.50}),
        ("Squelch", {"filt1Res": 0.50}),
        ("Detune", {"detune": 0.50}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Width", {"width": 0.60}),
    ],
    "37-halftime-freeze-monolith.json": [
        ("Comb", {"filt1Hz": 0.40}),
        ("Freeze", {"genMix": (0.60, MAP_EARLY)}),
        ("Heat", {"drive": 0.55, "outputGain": -0.12}),
        ("Grit", {"asym": 1.00, "drive": 0.35, "outputGain": -0.10}),
        ("Cloud", {"grainSpray": 0.90, "grainSpread": 0.90}),
        ("Resin", {"filt1Res": (1.00, MAP_EARLY)}),
        ("Weight", {"subLevel": 0.90, "subWarmth": (0.90, MAP_EARLY), "subSplit": 0.60, "outputGain": -0.12}),
        ("Focus", {"width": -0.90}),
    ],
    # ---- Sub (3) ----
    "38-pure-obsidian-anchor.json": [
        ("Open", {"filt1Hz": 0.50}),
        ("Glow", {"subWarmth": (1.00, MAP_EARLY), "subSplit": 0.60}),
        ("Fold", {"tone": 0.60}),
        ("Heat", {"drive": 0.60, "outputGain": -0.10}),
        ("Pluck", {"sustain": -0.70, "decay": -0.25}),
        ("Reese", {"unison": 0.60, "detune": 0.60}),
        ("Grit", {"asym": 0.60, "drive": 0.30}),
        ("Width", {"width": 0.60}),
    ],
    "39-sub-fold-boiler.json": [
        ("Open", {"filt1Hz": 0.45}),
        ("Boil", {"mod1Depth": 0.70, "mod1Speed": 0.90}),
        ("Fold", {"drive": 0.55, "outputGain": -0.10}),
        ("Harmonic", {"tone": 0.50}),
        ("Glow", {"subWarmth": (1.00, MAP_EARLY), "subSplit": 0.60}),
        ("Pluck", {"sustain": -0.70, "decay": -0.25}),
        ("Detune", {"detune": 0.60, "unison": 0.30}),
        ("Width", {"width": 0.60}),
    ],
    "40-strata-sub-harmonics.json": [
        ("Open", {"filt1Hz": 0.90}),
        ("Halo", {"genMix": 0.50}),
        ("Warmth", {"drive": 0.60, "outputGain": -0.10}),
        ("Fold", {"tone": 0.50}),
        ("Crunch", {"postDrive": 1.00, "drive": 0.30, "outputGain": -0.10}),
        ("Glow", {"subWarmth": (1.00, MAP_EARLY), "subSplit": 0.80, "subLevel": 0.20}),
        ("Detune", {"detune": 0.50, "strataFine": 0.40}),
        ("Width", {"width": 0.60}),
    ],
}


def own_routes(preset):
    """Keep the preset's own non-macro routes."""
    return [e for e in preset.get("modMatrix", []) if not e["source"].startswith("Macro ")]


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

    routes = []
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
    strata_dests = {"genMix", "postDrive", "postTone", "strataPos", "strataSpan", "strataPitch", "strataFine",
                    "strataFade", "strataSplit"}
    for e in matrix:
        dest = e.get("dest", "")
        if dest not in VALID_DESTS:
            return f'unknown modulation destination "{dest}"'
        if not has_strata and dest in strata_dests:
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
    if preset.get("macroNames") and mode != "rewrite":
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


def unknown_destinations():
    """VALID_DESTS keys that params.h does not declare. Each modulator's keys are built from "mod" #N "Suffix"."""
    header = PARAMS_HEADER.read_text(encoding="utf-8")
    mod_count = int(re.search(r"kModCount\s*=\s*(\d+)", header).group(1))
    unknown = []
    for dest in sorted(VALID_DESTS):
        per_mod = re.fullmatch(r"mod(\d+)(\w+)", dest)
        declared = (
            1 <= int(per_mod.group(1)) <= mod_count and f'"{per_mod.group(2)}"' in header
            if per_mod
            else f'"{dest}"' in header
        )
        if not declared:
            unknown.append(dest)
    return unknown


def main():
    mode = "check" if "--check" in sys.argv else "rewrite" if "--rewrite" in sys.argv else "assign"
    files = sorted(PRESETS.glob("*.json"))
    file_names = {p.name for p in files}
    if mode == "check":
        unknown = unknown_destinations()
        if unknown:
            raise SystemExit("VALID_DESTS keys that params.h does not declare:\n  " + "\n  ".join(unknown))
        orphans = sorted(set(MACROS) - file_names)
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
