#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Give every Torus Glide factory preset its own eight macros.

Each preset's macros are written for its sound and its mode. Macro 1 is its main tonal move (Open, Bright, Dark;
Notch where a Neuro Notch carves it, Shift on the Bode shifter), Macro 8 its space (Space, Halo, Air). Between them
the moves that are Torus Glide's own: Spiral's Shepard bell (Bell, Lift, Climb: up and narrower), Mobius' bell
(Focus), the Risset gate (Stutter, Pulse, or Smooth where the gate already plays), the chord scenes on Copedent
(Scene, Steel), a turn round the torus on Mobius (Turn), and drive, detune, sub weight and the Motion modulators'
speed (Rush).

Every macro rests at 0 so the preset sounds as designed until moved, leaves at least 4 of the 32 matrix slots
free, and is trimmed (outputDb) so it stays within +3 dB of rest (.claude/skills/hba-preset-macros).

Usage: tools/assign_macros.py [--check | --rewrite]   (from products/torus-glide)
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

# The destinations a route may name (products/torus-glide/core/include/tg/params.h: every continuous parameter but
# the macros, the pad's position and the loop's phase).
VALID_DESTS = {
    "filterHz", "filterRes", "drive", "space", "bellCenter", "bellWidth", "rissetGate", "morph", "gravity", "stagger",
    "detune", "width", "pulseWidth", "subAnchor", "subWarmth", "subCutoff", "glideMs", "attackMs", "releaseMs",
    "outputDb",
    *(f"mod{m}{f}" for m in range(1, 5) for f in ("Speed", "Phase", "Depth", "Hz", "Sustain", "Swing")),
}


def m(name, **moves):
    return (name, moves)


# Preset file -> its eight macros, each (name, {dest: amount | (amount, map)}).
MACROS = {
    # ---- Spiral: the Shepard bass and its bell ----
    "01 Sidewinder F Bass 4Bar.json": [
        m("Open", filterHz=0.52, outputDb=-0.10),
        m("Bell", bellCenter=(1.0, EARLY), bellWidth=-0.60),
        m("Snarl", drive=0.88, filterRes=0.30, outputDb=-0.14),
        m("Stutter", rissetGate=1.0),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Chorus", detune=1.0, width=0.30),
        m("Thin", subAnchor=-0.90, subCutoff=0.60, outputDb=0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "02 Sub Abyss Fall 4Bar.json": [
        m("Open", filterHz=0.55, outputDb=-0.10),
        m("Lift", bellCenter=(1.0, EARLY), bellWidth=-0.60),
        m("Fold", drive=0.70, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Chorus", detune=1.0, width=0.30),
        m("Thin", subAnchor=-0.90, subCutoff=0.60, outputDb=0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "03 Phrygian Riser 8Bar.json": [
        m("Dark", filterHz=-0.60),
        m("Lift", bellCenter=(1.0, EARLY), bellWidth=-0.60),
        m("Heat", drive=0.85, outputDb=-0.12),
        m("Pulse", rissetGate=1.0),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subWarmth=0.95, subAnchor=0.40, outputDb=-0.06),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "04 Tritone Tension 2Bar.json": [
        m("Open", filterHz=0.50, outputDb=-0.10),
        m("Bite", filterRes=1.0, filterHz=-0.20, outputDb=-0.06),
        m("Fold", drive=0.60, outputDb=-0.10),
        m("Stutter", rissetGate=1.0),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Chorus", detune=1.0, width=0.30),
        m("Growl", subWarmth=1.0, subCutoff=0.50, drive=0.30, outputDb=-0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "05 Risset Accelerando 8Bar.json": [
        m("Dark", filterHz=-0.60),
        m("Bell", bellCenter=(1.0, EARLY), bellWidth=-0.60),
        m("Heat", drive=0.80, outputDb=-0.12),
        m("Smooth", rissetGate=-1.0, outputDb=-0.10),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50, mod3Speed=0.50),
        m("Pulse", pulseWidth=0.80),
        m("Thin", subAnchor=-0.90, subCutoff=0.60, outputDb=0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "06 Pure Risset Glass 4Bar.json": [
        m("Mellow", filterHz=(-1.0, EARLY)),
        m("Climb", bellCenter=1.0, bellWidth=-0.70),
        m("Glow", drive=0.90, outputDb=-0.10),
        m("Stutter", rissetGate=1.0),
        m("Wide", width=0.70),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.30, subWarmth=1.0, subCutoff=0.60, outputDb=-0.12),
        m("Halo", space=1.0, width=0.60, detune=0.20),
    ],
    "07 Pendulum Sub Swell 2Bar.json": [
        m("Open", filterHz=0.55, outputDb=-0.10),
        m("Bite", filterRes=0.80, outputDb=-0.06),
        m("Fold", drive=0.84, filterRes=0.30, outputDb=-0.14),
        m("Stutter", rissetGate=1.0),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Chorus", detune=1.0, width=0.30),
        m("Thin", subAnchor=(-0.90, EARLY), subCutoff=0.60, outputDb=0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    # ---- Copedent: the five-voice chord scenes ----
    "08 Phrygian Slide Table.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Scene", morph=0.60),
        m("Steel", stagger=0.90),
        m("Heat", drive=0.85, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.40, subWarmth=0.95, outputDb=-0.06),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "09 Unison to Min9 Bloom.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Scene", morph=0.60),
        m("Steel", stagger=0.70),
        m("Heat", drive=0.90, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.50, subWarmth=0.95, outputDb=-0.06),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "10 Pedal Steel Sub Drone.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Scene", morph=0.60),
        m("Swell", attackMs=(1.0, EARLY)),
        m("Heat", drive=0.60, outputDb=-0.24),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Growl", subWarmth=(1.0, EARLY), drive=0.40, outputDb=-0.16),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "11 Just Intonation Glass.json": [
        m("Swell", attackMs=1.0),
        m("Scene", morph=0.60),
        m("Steel", stagger=0.90),
        m("Glow", drive=0.40, outputDb=-0.20),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.80, subWarmth=0.95, outputDb=-0.08),
        m("Halo", space=1.0, width=0.60, detune=0.20),
    ],
    "12 Neo-Riemannian Cinema.json": [
        m("Bright", filterHz=0.60, outputDb=-0.10),
        m("Scene", morph=0.60),
        m("Bite", filterRes=0.80, outputDb=-0.06),
        m("Heat", drive=0.85, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.40, subWarmth=0.95, outputDb=-0.06),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "13 Neuro Cluster Collapse.json": [
        m("Open", filterHz=0.60, outputDb=-0.10),
        m("Scene", morph=0.60),
        m("Steel", stagger=1.0),
        m("Snarl", drive=0.60, filterRes=0.40, outputDb=-0.10),
        m("Stutter", rissetGate=1.0),
        m("Smear", detune=0.90, width=0.20),
        m("Growl", subWarmth=1.0, subCutoff=0.50, drive=0.30, outputDb=-0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "14 Quartal Drift Pad.json": [
        m("Dark", filterHz=(-0.80, EARLY)),
        m("Scene", morph=0.60),
        m("Steel", stagger=0.64),
        m("Fold", drive=0.90, outputDb=-0.10),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.60, subWarmth=0.95, outputDb=-0.06),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "15 MPE Slide Manual.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Scene", morph=1.0),
        m("Rush", mod2Speed=1.0, mod3Speed=1.0),
        m("Heat", drive=0.90, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Pulse", pulseWidth=0.80),
        m("Weight", subAnchor=(0.60, EARLY), subWarmth=1.0, subCutoff=0.60, outputDb=-0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    # ---- Mobius: chords wrapped round the torus ----
    "16 Mobius Dim7 Rise 4Bar.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Pull", gravity=1.0, stagger=0.60),
        m("Turn", morph=0.50),
        m("Heat", drive=0.60, outputDb=-0.24),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.60, subWarmth=1.0, subCutoff=0.60, outputDb=-0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "17 Mobius Whole-Tone Drift.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Pull", gravity=1.0, stagger=0.60),
        m("Turn", morph=0.50),
        m("Heat", drive=0.60, outputDb=-0.24),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.30, subWarmth=1.0, subCutoff=0.60, outputDb=-0.12),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "18 Mobius Neuro Interlude.json": [
        m("Open", filterHz=0.55, outputDb=-0.10),
        m("Pull", gravity=1.0, stagger=0.60),
        m("Turn", morph=0.50),
        m("Snarl", drive=0.75, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Growl", subWarmth=1.0, subCutoff=0.50, drive=0.30, outputDb=-0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "19 Mobius Falling Choir.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Pull", gravity=1.0, stagger=0.60),
        m("Turn", morph=0.50),
        m("Heat", drive=0.90, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.50, subWarmth=0.95, outputDb=-0.06),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "20 Mobius Risset Stutter.json": [
        m("Open", filterHz=0.55, outputDb=-0.10),
        m("Pull", gravity=1.0, stagger=0.60),
        m("Turn", morph=0.50),
        m("Fold", drive=0.80, outputDb=-0.12),
        m("Smooth", rissetGate=-1.0, outputDb=-0.10),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Growl", subWarmth=1.0, subCutoff=0.50, drive=0.30, outputDb=-0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    # ---- Spiral: notches, ladders and dives ----
    "21 Sidewinder Neuro Notch 4Bar.json": [
        m("Carve", filterRes=-1.0, filterHz=(-0.60, EARLY), drive=0.40, outputDb=-0.08),
        m("Bell", bellCenter=(1.0, EARLY), bellWidth=-0.60),
        m("Snarl", drive=1.0, filterHz=0.30, outputDb=-0.14),
        m("Stutter", rissetGate=1.0),
        m("Swirl", mod1Speed=1.0, mod2Speed=1.0, detune=0.60),
        m("Chorus", detune=1.0, width=0.30),
        m("Thin", subAnchor=-0.90, subCutoff=0.60, outputDb=0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "22 Subterranean LP24 Dive 8Bar.json": [
        m("Open", filterHz=0.60, outputDb=-0.10),
        m("Lift", bellCenter=(1.0, EARLY), bellWidth=-0.60),
        m("Fold", drive=0.80, outputDb=-0.12),
        m("Stutter", rissetGate=(1.0, EARLY), subAnchor=-0.50),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Chorus", detune=1.0, width=0.30),
        m("Thin", subAnchor=-0.90, subCutoff=0.60, outputDb=0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    # ---- Copedent: wide cinematic scenes ----
    "23 Velvet Choir Space Bloom.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Scene", morph=0.60),
        m("Steel", stagger=0.64),
        m("Breath", drive=0.60, outputDb=-0.24),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.60, subWarmth=0.95, outputDb=-0.06),
        m("Dry", space=-1.0, width=-0.60, detune=-0.30),
    ],
    "24 Slide Steel Cinema Swell.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Scene", morph=0.60),
        m("Steel", stagger=0.80, gravity=0.50),
        m("Heat", drive=0.85, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.36, subWarmth=0.95, outputDb=-0.06),
        m("Dry", space=-1.0, width=-0.60, detune=-0.30),
    ],
    # ---- Spiral ----
    "25 Acid Notch Shepard 2Bar.json": [
        m("Talk", filterHz=0.60, filterRes=0.60, mod2Speed=0.50),
        m("Narrow", width=-1.0),
        m("Fold", drive=0.64, outputDb=-0.10),
        m("Stutter", rissetGate=1.0),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Chorus", detune=1.0, width=0.30),
        m("Growl", subWarmth=1.0, subCutoff=0.50, drive=0.30, outputDb=-0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    # ---- Mobius ----
    "26 Mobius Space Cathedral.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Pull", gravity=1.0, stagger=0.60),
        m("Turn", morph=0.50),
        m("Heat", drive=0.60, outputDb=-0.24),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.30, subWarmth=1.0, subCutoff=0.60, outputDb=-0.12),
        m("Dry", space=-1.0, width=-0.60, detune=-0.30),
    ],
    "27 Mobius Neuro Notch Bass.json": [
        m("Notch", filterHz=(-0.60, EARLY), filterRes=-1.0),
        m("Pull", gravity=1.0, stagger=0.60),
        m("Turn", morph=0.50),
        m("Snarl", drive=0.75, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Rush", mod1Speed=1.0, mod2Speed=1.0),
        m("Growl", subWarmth=1.0, subCutoff=0.50, drive=0.30, outputDb=-0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    # ---- Copedent ----
    "28 Live Capture Blank Slate.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Scene", morph=1.0),
        m("Bite", filterRes=0.80, outputDb=-0.06),
        m("Heat", drive=0.90, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.50, subWarmth=0.95, outputDb=-0.06),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    # ---- Pad worlds ----
    "29 Glass Bell Shepard Halo.json": [
        m("Mellow", filterHz=-0.70),
        m("Climb", bellCenter=1.0, bellWidth=-0.70),
        m("Glow", drive=0.90, outputDb=-0.10),
        m("Stutter", rissetGate=1.0),
        m("Narrow", width=-1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.56, subWarmth=0.95, outputDb=-0.08),
        m("Dry", space=-1.0, width=-0.60, detune=-0.30),
    ],
    "30 Super Organ Risset Cathedral.json": [
        m("Dark", filterHz=-0.80),
        m("Pull", gravity=1.0, stagger=0.60),
        m("Turn", morph=0.50),
        m("Drawbar", drive=0.90, outputDb=-0.10),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.44, subWarmth=0.95, outputDb=-0.06),
        m("Dry", space=-1.0, width=-0.60, detune=-0.30),
    ],
    "31 Abyssal Sub-Anchor Dive.json": [
        m("Notch", filterHz=(-0.60, EARLY), filterRes=-1.0),
        m("Lift", bellCenter=(1.0, EARLY), bellWidth=-0.60),
        m("Fold", drive=0.76, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Chorus", detune=1.0, width=0.30),
        m("Growl", subWarmth=1.0, subCutoff=0.50, drive=0.30, outputDb=-0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "32 Void Mobius Shimmer.json": [
        m("Bright", filterHz=0.55, outputDb=-0.10),
        m("Pull", gravity=1.0, stagger=0.60),
        m("Turn", morph=0.50),
        m("Heat", drive=0.60, outputDb=-0.24),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.30, subWarmth=1.0, subCutoff=0.60, outputDb=-0.12),
        m("Dry", space=-1.0, width=-0.60, detune=-0.30),
    ],
    "33 Helical Bode Spiral.json": [
        m("Shift", filterHz=(0.60, EARLY)),
        m("Bell", bellCenter=(1.0, EARLY), bellWidth=-0.60),
        m("Heat", drive=0.80, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Chorus", detune=1.0, width=0.30),
        m("Thin", subAnchor=(-0.90, EARLY), subCutoff=0.60, outputDb=0.10),
        m("Space", space=(1.0, EARLY), width=1.0, detune=0.40),
    ],
    "34 VariSlope Post-P1 Abyss.json": [
        m("Open", filterHz=0.55, outputDb=-0.10),
        m("Lift", bellCenter=(1.0, EARLY), bellWidth=-0.60),
        m("Fold", drive=0.70, outputDb=-0.12),
        m("Stutter", rissetGate=(1.0, EARLY), subAnchor=-0.50),
        m("Rush", mod1Speed=0.50, mod2Speed=0.50),
        m("Chorus", detune=1.0, width=0.30),
        m("Growl", subWarmth=1.0, subCutoff=0.50, drive=0.30, outputDb=-0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "35 Stagger 5 Rectifier Mobius.json": [
        m("Open", filterHz=0.55, outputDb=-0.10),
        m("Pull", gravity=1.0, stagger=0.60),
        m("Turn", morph=0.50),
        m("Rush", mod2Speed=1.0),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Growl", subWarmth=1.0, subCutoff=0.50, drive=0.30, outputDb=-0.10),
        m("Space", space=1.0, width=0.60, detune=0.20),
    ],
    "36 Digital Wrap Copedent Slide.json": [
        m("Open", filterHz=0.55, outputDb=-0.10),
        m("Scene", morph=0.60),
        m("Steel", stagger=0.90),
        m("Wrap", drive=0.80, outputDb=-0.12),
        m("Stutter", rissetGate=1.0),
        m("Chorus", detune=1.0, width=0.30),
        m("Weight", subAnchor=0.32, subWarmth=0.95, outputDb=-0.06),
        m("Space", space=1.0, width=0.60, detune=0.20),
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
