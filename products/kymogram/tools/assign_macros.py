#!/usr/bin/env python3
"""Kymogram's factory presets' eight macros: the table below is what each preset's macro bar does.

--check     fail unless every preset carries the table's macros, and none whose every route reaches the end of
            its range before 98% of the travel
--rewrite   write the table's macros into the presets
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import goes_flat, line_routes, main, names_of, num, own_routes, parse, rest, set_macros

ROOT = Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
PARAMS_H = ROOT / "core" / "include" / "vn" / "params.h"
SLOTS = 32  # vn/params.h: kModSlotCount
FREE = 4

# What a route reads the macro through: [x, y, tension, segment] points, x the macro's travel, y what it sends.
RESPONSES = {
    # Most of the move over the first half.
    "early": [[0, 0, 0, "smooth"], [0.45, 0.64, 0, "smooth"], [1, 1, 0, "line"]],
    # Most of the move over the second half.
    "late": [[0, 0, 0, "smooth"], [0.55, 0.32, 0, "smooth"], [1, 1, 0, "line"]],
}

TABLE = {
    "00-init": [
        "Window: loopLength -0.5, outputGain -0.1",
        "Tone: zFreq -0.45",
        "Crunch: bits -0.5, dacClock -0.6",
        "Bite: preamp 0.6, zDrive 0.4, outputGain -0.08",
        "Scan: start 0.22, outputGain 0.15",
        "Decay: ampSustain -0.85, ampDecay -0.5",
        "Width: chorusMix 0.6, spread 0.5",
        "Space: roomMix 0.45, delayMix 0.25, outputGain -0.06",
    ],
    # Bass
    "01-midnight-reese": [
        "Tone: zFreq 0.35, outputGain -0.06",
        "Window: loopLength -0.45",
        "Grit: preamp 0.6, zDrive 0.5, outputGain -0.08",
        "Wobble: mod2Depth 1.0",
        "Scan: start 0.4",
        "Weight: subLevel 0.6, outputGain -0.1",
        "Snap: zEnvAmt 0.6, zFreq -0.2",
        "Width: chorusMix 0.6, spread 0.5",
    ],
    "02-dark-writhe": [
        "Tone: zFreq 0.35, outputGain -0.05",
        "Writhe: mod1Speed 0.8, chorusDepth 0.4",
        "Grit: zDrive 0.7, outputGain -0.08",
        "Fold: preamp 0.7, outputGain -0.06",
        "Punch: zEnvAmt 0.5, fltDecay -0.3",
        "Wobble: mod2Depth 1.0",
        "Weight: subLevel 0.6, outputGain -0.12",
        "Width: chorusMix 0.6, spread 0.5",
    ],
    "03-steel-snarl": [
        "Snarl: zMorph 0.5",
        "Tone: zFreq 0.35, outputGain -0.06",
        "Scan: start -0.4",
        "Grind: zDrive 0.6, outputGain -0.06",
        "Rate: mod5Speed 0.8",
        "Wobble: mod2Depth 1.0",
        "Weight: subLevel 0.45, outputGain -0.22",
        "Width: chorusMix 0.6, spread 0.6",
    ],
    "04-halftime-vowel": [
        "Vowel: zMorph 0.5",
        "Tone: zFreq 0.35, outputGain -0.06",
        "Scan: start 0.6",
        "Wobble: mod2Depth 1.0",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.08",
        "Snap: zEnvAmt 0.6, zFreq -0.2",
        "Weight: subLevel 0.5, outputGain -0.14",
        "Width: chorusMix 0.6, spread 0.5",
    ],
    "05-sub-pressure": [
        "Fold: start 0.5",
        "Tone: zFreq 0.5, zDrive 0.4, outputGain -0.08",
        "Drive: preamp 0.6, outputGain -0.06",
        "Weight: subLevel 0.5, outputGain -0.16",
        "Grit: zDrive 0.7, outputGain -0.06",
        "Wobble: mod2Depth 1.0",
        "Pluck: ampSustain -0.7, ampDecay -0.5",
        "Width: chorusMix 0.5, spread 0.5",
    ],
    "06-notch-squelch": [
        "Squelch: zEnvAmt 0.5",
        "Notch: zFreq -0.2, outputGain -0.16",
        "Scan: start 0.5",
        "Snap: fltDecay -0.6",
        "Grit: zDrive 0.6, preamp 0.4, outputGain -0.08",
        "Wobble: mod2Depth 1.0",
        "Weight: subLevel 0.6, outputGain -0.12",
        "Echo: delayMix 0.4, delayFeedback 0.3, outputGain -0.05",
    ],
    "07-speaker-bounce": [
        "Scoop: zMorph 0.6",
        "Tone: zFreq 0.35, outputGain -0.05",
        "Drawbar: start 0.5",
        "Decay: ampDecay 0.6",
        "Drive: preamp 0.6, zDrive 0.4, outputGain -0.08",
        "Wobble: mod2Depth 1.0",
        "Weight: subLevel 0.45, outputGain -0.18",
        "Width: chorusMix 0.6, spread 0.5",
    ],
    "08-rave-swoop": [
        "Tone: zFreq 0.35, outputGain -0.06",
        "Window: loopLength -0.5",
        "Swoop: start 0.4",
        "Drive: preamp 0.6, zDrive 0.4, outputGain -0.08",
        "Clock: dacClock -0.4",
        "Wobble: mod2Depth 1.0",
        "Weight: subLevel 0.6, outputGain -0.08",
        "Width: chorusMix 0.6, spread 0.5",
    ],
    # Breaks: each key plays its own slice of the loop.
    "09-jungle-rinse": [
        "Mellow: zFreq -0.45",
        "Pitch: tune 0.25",
        "Chop: loopLength -0.35",
        "Drive: preamp 0.6, outputGain -0.06",
        "Crush: bits -0.5, dacClock -0.6",
        "Width: chorusMix 0.5, spread 0.6",
        "Shift: start 0.45",
        "Space: roomMix 0.4, delayMix 0.3, outputGain -0.06",
    ],
    "10-twelve-bit-rollers": [
        "Mellow: zFreq -0.45",
        "Pitch: tune -0.25",
        "Chop: loopLength -0.35",
        "Drive: preamp 0.55, outputGain -0.06",
        "Crush: bits -0.32, dacClock -0.6",
        "Width: chorusMix 0.5, spread 0.6, outputGain -0.1",
        "Shift: start 0.45",
        "Dub: delayMix 0.4, delayFeedback 0.3, outputGain -0.05",
    ],
    "11-juke-stutter": [
        "Stutter: loopLength -0.35",
        "Pitch: tune 0.25",
        "Mellow: zFreq -0.45",
        "Drive: preamp 0.6, outputGain -0.06",
        "Crush: bits -0.32, dacClock -0.5",
        "Width: chorusMix 0.5, spread 0.6",
        "Shift: start 0.45",
        "Echo: delayMix 0.4, delayFeedback 0.35, outputGain -0.05",
    ],
    "12-halftime-dust": [
        "Tone: zFreq 0.3",
        "Pitch: tune -0.2",
        "Chop: loopLength -0.35",
        "Drive: preamp 0.6",
        "Crush: bits -0.22, dacClock -0.35",
        "Tempo: timeSpeed 0.5 early",
        "Width: chorusMix 0.5, spread 0.6",
        "Space: roomMix 0.45, outputGain -0.05",
    ],
    "13-dub-break": [
        "Mellow: zFreq -0.45",
        "Pitch: tune -0.2",
        "Chop: loopLength -0.35",
        "Drive: preamp 0.6",
        "Crush: bits -0.4, dacClock -0.6",
        "Tail: delayFeedback 0.45, delayMix 0.35",
        "Shift: start 0.45",
        "Room: roomMix 0.45, roomSize 0.3, outputGain -0.05",
    ],
    "14-foundry-loop": [
        "Tone: zFreq 0.3",
        "Morph: zMorph 0.45",
        "Pitch: tune 0.25",
        "Chop: loopLength -0.35",
        "Drive: preamp 0.5",
        "Crush: bits -0.45, dacClock -0.3",
        "Shift: start 0.45",
        "Space: roomMix 0.4, delayMix 0.25",
    ],
    "15-rust-machine": [
        "Tone: zFreq 0.3",
        "Crush: bits -0.11, dacClock -0.28",
        "Pitch: tune -0.25",
        "Chop: loopLength -0.35",
        "Drive: preamp 0.5",
        "Grind: zDrive 0.7",
        "Shift: start 0.45",
        "Space: roomMix 0.4, delayMix 0.25",
    ],
    "16-reverse-roller": [
        "Mellow: zFreq -0.4",
        "Pitch: tune -0.25",
        "Chop: loopLength -0.35",
        "Drive: preamp 0.6",
        "Crush: bits -0.5, dacClock -0.6",
        "Width: chorusMix 0.5, spread 0.6",
        "Shift: start 0.45",
        "Dub: delayMix 0.4, delayFeedback 0.3",
    ],
    # Keys & Stabs
    "17-sunrise-organ": [
        "Mellow: zFreq -0.45",
        "Rotary: chorusMix 0.6, chorusDepth 0.4",
        "Drive: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Crush: bits -0.4, dacClock -0.6",
        "Chop: loopLength -0.4 early",
        "Sustain: ampSustain 0.5",
        "Echo: delayMix 0.4, delayFeedback 0.3, outputGain -0.04",
        "Room: roomMix 0.45, roomSize 0.3, outputGain -0.05",
    ],
    "18-warehouse-stab": [
        "Tone: zFreq 0.3, outputGain -0.05",
        "Snap: zEnvAmt 0.6, zFreq -0.25",
        "Drive: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Crush: bits -0.32, dacClock -0.55",
        "Gate: ampDecay -0.4, ampSustain -0.8",
        "Width: chorusMix 0.6, spread 0.5",
        "Room: roomMix 0.45, roomSize 0.3, outputGain -0.05",
        "Echo: delayMix 0.4, delayFeedback 0.3, outputGain -0.05",
    ],
    "19-basement-dub": [
        "Tone: zFreq 0.35, outputGain -0.06",
        "Wobble: chorusMix 0.5, chorusDepth 0.4, chorusRate 0.5",
        "Drive: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Crush: bits -0.5, dacClock -0.6",
        "Pluck: ampSustain -0.3, ampDecay -0.5",
        "Chop: loopLength -0.75 early",
        "Dry: delayMix -0.4, roomMix -0.25",
        "Room: roomMix 0.5, roomSize 0.3, outputGain -0.05",
    ],
    "20-glass-tines": [
        "Mellow: zFreq -0.4",
        "Scan: start 0.5",
        "Bark: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Crush: bits -0.5, dacClock -0.6",
        "Damp: ampDecay -0.5, ampSustain -0.25",
        "Width: chorusMix 0.5, spread 0.5",
        "Echo: delayMix 0.4, delayFeedback 0.3, outputGain -0.04",
        "Room: roomMix 0.45, roomSize 0.3, outputGain -0.05",
    ],
    "21-club-organ": [
        "Mellow: zFreq -0.45",
        "Drawbar: start -0.4",
        "Perc: ampDecay -0.5, ampSustain -0.5",
        "Rotary: chorusMix 0.6, chorusDepth 0.4",
        "Drive: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Crush: bits -0.5, dacClock -0.6",
        "Echo: delayMix 0.4, delayFeedback 0.3",
        "Space: roomMix 0.45, outputGain -0.04",
    ],
    "22-whirl-stab": [
        "Mellow: zFreq -0.45",
        "Swoop: start 0.4",
        "Drive: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Crush: bits -0.32, dacClock -0.6",
        "Chop: loopLength -0.4 early",
        "Decay: ampDecay 0.6",
        "Width: chorusMix 0.6, spread 0.5",
        "Space: roomMix 0.45, delayMix 0.25, outputGain -0.05",
    ],
    "23-vinyl-stab": [
        "Mellow: zFreq -0.45",
        "Age: dacClock -0.4, bits -0.3",
        "Drive: preamp 0.6, outputGain -0.06",
        "Chop: loopLength -0.5 early",
        "Decay: ampDecay 0.5, outputGain -0.06",
        "Pitch: tune -0.2",
        "Width: chorusMix 0.6, spread 0.5",
        "Space: roomMix 0.45, delayMix 0.25",
    ],
    "24-velvet-brass": [
        "Tone: zFreq 0.35, outputGain -0.06",
        "Blare: zEnvAmt 0.5",
        "Scan: start 0.4",
        "Swell: ampAttack 0.6, fltAttack 0.6",
        "Drive: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Crush: bits -0.4, dacClock -0.35",
        "Width: chorusMix 0.5, spread 0.5",
        "Space: roomMix 0.45, delayMix 0.2",
    ],
    # Pads: Start scans the table's frames.
    "25-vowel-drift": [
        "Vowel: start 0.5",
        "Tone: zFreq 0.3, outputGain -0.05",
        "Drift: mod1Speed 0.8",
        "Crush: bits -0.5, dacClock -0.6",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Swell: ampAttack 0.5",
        "Width: chorusMix 0.6, spread 0.4",
        "Shimmer: roomMix 0.35, roomShimmer 0.25, outputGain -0.06",
    ],
    "26-crystal-field": [
        "Mellow: zFreq -0.45",
        "Scan: start 0.45",
        "Drift: mod1Speed 0.8",
        "Crush: bits -0.5, dacClock -0.6",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Swell: ampAttack 0.5",
        "Width: chorusMix 0.6, spread 0.4",
        "Space: roomMix 0.5, outputGain -0.05",
    ],
    "27-bowed-haze": [
        "Tone: zFreq 0.35, outputGain -0.05",
        "Drift: mod1Speed 0.8, mod1Depth 0.5",
        "Crush: bits -0.32, dacClock -0.5",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Swell: ampAttack 0.5",
        "Vibrato: mod2Depth 1.0",
        "Width: chorusMix 0.6, spread 0.4",
        "Space: roomMix 0.5, roomShimmer 0.25, outputGain -0.05",
    ],
    "28-velvet-strings": [
        "Mellow: zFreq -0.45",
        "Scan: start 0.5",
        "Chorus: chorusDepth 0.4, chorusRate 0.6",
        "Crush: bits -0.5, dacClock -0.6",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Swell: ampAttack 0.5",
        "Vibrato: mod2Depth 1.0",
        "Space: roomMix 0.5, outputGain -0.05",
    ],
    "29-metal-bloom": [
        "Phase: zMorph 0.7",
        "Scan: start -0.3, outputGain -0.12",
        "Sweep: mod1Speed 0.8",
        "Crush: bits -0.5, dacClock -0.6",
        "Grit: preamp 0.8 early, zDrive 0.6 early, outputGain -0.06",
        "Swell: ampAttack 0.5",
        "Width: chorusMix 0.6, spread 0.4",
        "Shimmer: roomMix 0.35, roomShimmer 0.25, outputGain -0.06",
    ],
    "30-hollow-mist": [
        "Tube: zMorph 0.7",
        "Scan: start -0.45",
        "Drift: mod1Speed 0.8",
        "Clean: bits 0.35, dacClock 0.4",
        "Tone: zFreq 0.2",
        "Swell: ampAttack 0.5",
        "Width: chorusMix 0.6, spread 0.4",
        "Space: roomMix 0.45, roomShimmer 0.25",
    ],
    "31-glass-horizon": [
        "Tone: zFreq 0.35, outputGain -0.05",
        "Scan: start 0.55",
        "Drift: mod1Speed 0.8",
        "Crush: bits -0.5, dacClock -0.6",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Swell: ampAttack 0.5",
        "Width: chorusMix 0.6, spread 0.4",
        "Space: roomMix 0.45, roomSize 0.2, outputGain -0.06",
    ],
    "32-ember-dusk": [
        "Tone: zFreq 0.35, outputGain -0.1",
        "Vibrato: mod2Depth 1.0",
        "Drift: mod1Speed 0.8",
        "Clean: dacClock 0.5, bits 0.3",
        "Drive: preamp 0.6, zDrive 0.4",
        "Swell: ampAttack 0.5",
        "Width: chorusMix 0.6, spread 0.4",
        "Space: roomMix 0.5, roomShimmer 0.25",
    ],
    # Leads: Window sets how much of the source repeats at the note's pitch, Scan where it sits.
    "33-siren-vowel": [
        "Vowel: start 0.4",
        "Window: loopLength -0.15",
        "Tone: zFreq 0.2",
        "Wobble: mod1Speed 0.8",
        "Vibrato: mod2Depth 1.0",
        "Crush: bits -0.4, dacClock -0.35",
        "Drive: preamp 0.6, zDrive 0.4",
        "Echo: delayMix 0.4, delayFeedback 0.3",
    ],
    "34-buzz-window": [
        "Window: loopLength -0.15",
        "Scan: start 0.4, outputGain -0.1",
        "Tone: zFreq 0.2",
        "Grit: preamp 0.6, zDrive 0.4",
        "Glide: glideMs 0.6",
        "Crush: bits -0.5, dacClock -0.6",
        "Vibrato: mod2Depth 1.0",
        "Width: chorusMix 0.6, spread 0.5",
    ],
    "35-organ-cycle": [
        "Window: loopLength 0.15",
        "Drawbar: start 0.4",
        "Mellow: zFreq -0.45",
        "Drive: preamp 0.8 early, zDrive 0.6 early, outputGain -0.06",
        "Glide: glideMs 0.6",
        "Vibrato: mod2Depth 1.0",
        "Rotary: chorusMix 0.6, chorusDepth 0.4, outputGain -0.08",
        "Space: roomMix 0.45, delayMix 0.25",
    ],
    "36-acid-cycle": [
        "Squelch: zEnvAmt 0.5",
        "Notch: zMorph 0.5",
        "Window: loopLength -0.15",
        "Scan: start 0.4",
        "Glide: glideMs 0.6",
        "Grit: preamp 0.6, zDrive 0.4",
        "Crush: bits -0.5, dacClock -0.6",
        "Echo: delayMix 0.4, delayFeedback 0.3",
    ],
    "37-steel-scream": [
        "Tone: zFreq 0.2 early",
        "Window: loopLength -0.15",
        "Scan: start 0.4",
        "Rate: mod5Speed 0.8",
        "Grind: zDrive 0.6, preamp 0.4",
        "Vibrato: mod2Depth 1.0",
        "Clock: dacClock -0.45",
        "Space: roomMix 0.4, delayMix 0.3",
    ],
    "38-bell-cycle": [
        "Window: loopLength 0.2",
        "Strike: start 0.4",
        "Tone: zFreq -0.35",
        "Drift: mod1Speed 0.8",
        "Vibrato: mod2Depth 1.0",
        "Crush: bits -0.4, dacClock -0.35",
        "Drive: preamp 0.6, zDrive 0.4",
        "Echo: delayMix 0.4, delayFeedback 0.3",
    ],
    "39-choir-ghost": [
        "Window: loopLength -0.15",
        "Scan: start -0.3, outputGain 0.1",
        "Mellow: zFreq -0.25",
        "Glide: glideMs 0.6",
        "Vibrato: mod2Depth 1.0",
        "Clock: dacClock -0.45",
        "Ghost: chorusDepth 0.5, drift 0.5",
        "Space: roomMix 0.5, roomShimmer 0.3",
    ],
    "40-pixel-reed": [
        "Window: loopLength 0.15",
        "Scan: start 0.4",
        "Mellow: zFreq -0.35",
        "Vibrato: mod2Depth 1.0",
        "Clean: bits 0.4, dacClock 0.4",
        "Drive: preamp 0.6, zDrive 0.4",
        "Width: chorusMix 0.6, spread 0.5",
        "Space: roomMix 0.45, delayMix 0.25, outputGain -0.08",
    ],
    # Plucks & Hits
    "41-frost-bells": [
        "Mellow: zFreq -0.4",
        "Strike: start 0.3",
        "Crush: bits -0.5, dacClock -0.6 early",
        "Width: chorusMix 0.5, spread 0.5",
        "Drive: preamp 0.6, zDrive 0.4",
        "Damp: ampSustain -0.8, ampDecay -0.4",
        "Shimmer: roomShimmer 0.2, roomMix 0.25",
        "Echo: delayMix 0.4, delayFeedback 0.3",
    ],
    "42-anvil-hit": [
        "Tone: zFreq 0.3",
        "Morph: zMorph -0.45",
        "Strike: start 0.3",
        "Crush: bits -0.2, dacClock -0.45",
        "Width: chorusMix 0.5, spread 0.5",
        "Drive: preamp 0.5, zDrive 0.5",
        "Damp: ampSustain -0.8, ampDecay -0.4",
        "Space: roomMix 0.45, delayMix 0.25",
    ],
    "43-garage-chop": [
        "Vowel: zMorph 0.6",
        "Tone: zFreq 0.2",
        "Pitch: tune 0.25",
        "Scan: start 0.4",
        "Crush: bits -0.5 early, dacClock -0.6 early",
        "Drive: preamp 0.6, zDrive 0.4",
        "Decay: ampDecay 0.6",
        "Echo: delayMix 0.4, delayFeedback 0.3",
    ],
    "44-glass-pluck": [
        "Tone: zFreq 0.35",
        "Snap: zEnvAmt 0.5",
        "Scan: start 0.4",
        "Crush: bits -0.5, dacClock -0.6",
        "Width: chorusMix 0.5, spread 0.5",
        "Drive: preamp 0.6, zDrive 0.4",
        "Decay: ampDecay 0.6",
        "Echo: delayMix 0.4, delayFeedback 0.3",
    ],
    "45-notch-pluck": [
        "Notch: zFreq -0.35, zMorph 0.4, outputGain -0.1",
        "Width: chorusMix 0.5, spread 0.5",
        "Scan: start -0.4",
        "Crush: bits -0.5, dacClock -0.6",
        "Drive: preamp 0.6, zDrive 0.4",
        "Decay: ampDecay 0.5, outputGain -0.1",
        "Echo: delayMix 0.4, delayFeedback 0.3",
        "Room: roomMix 0.45, roomSize 0.3",
    ],
    "46-wood-mallet": [
        "Tube: zMorph 0.7",
        "Tone: zFreq 0.25",
        "Scan: start -0.45",
        "Crush: bits -0.5, dacClock -0.6",
        "Width: chorusMix 0.5, spread 0.5",
        "Drive: preamp 0.6",
        "Decay: ampDecay 0.6",
        "Space: roomMix 0.45, delayMix 0.25",
    ],
    "47-crystal-ping": [
        "Morph: zMorph 0.5",
        "Mellow: zFreq -0.35",
        "Scan: start 0.45",
        "Crush: bits -0.5, dacClock -0.6",
        "Width: chorusMix 0.5, spread 0.5",
        "Decay: ampDecay 0.6",
        "Echo: delayMix 0.4, delayFeedback 0.3",
        "Shimmer: roomMix 0.35, roomShimmer 0.35",
    ],
    "48-rubber-pluck": [
        "Tone: zFreq 0.35",
        "Snap: zEnvAmt 0.5",
        "Fold: start 0.4",
        "Width: chorusMix 0.5, spread 0.5",
        "Crush: bits -0.5, dacClock -0.6",
        "Weight: subLevel 0.6",
        "Decay: ampDecay 0.6",
        "Echo: delayMix 0.4, delayFeedback 0.3",
    ],
    # Textures
    "49-frozen-choir": [
        "Scan: start 0.4",
        "Mellow: zFreq -0.35",
        "Drift: mod1Speed 0.8",
        "Crush: bits -0.5, dacClock -0.6",
        "Swell: ampAttack 0.5",
        "Wobble: drift 0.6",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Space: roomSize 0.15, roomMix 0.4, outputGain -0.05",
    ],
    "50-ice-cathedral": [
        "Window: loopLength -0.35, outputGain -0.08",
        "Scan: start 0.4",
        "Mellow: zFreq -0.35",
        "Crush: bits -0.5, dacClock -0.6",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Wobble: drift 0.6",
        "Scatter: startRnd 0.5",
        "Focus: roomMix -0.35, delayMix -0.15",
    ],
    "51-broken-radio": [
        "Vowel: zMorph 0.7",
        "Signal: dacClock 0.5, bits 0.3",
        "Window: loopLength -0.3",
        "Static: startRnd 0.6",
        "Mellow: zFreq -0.35",
        "Pitch: tune -0.25",
        "Drive: preamp 0.6, zDrive 0.4",
        "Space: roomMix 0.45, delayMix 0.3",
    ],
    "52-dust-grains": [
        "Grain: loopLength 0.3",
        "Scatter: startRnd 0.5",
        "Scan: start 0.4",
        "Mellow: zFreq -0.35",
        "Crush: bits -0.5, dacClock -0.6",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Drift: mod1Speed 0.8",
        "Space: roomMix 0.5, roomShimmer 0.3",
    ],
    "53-rust-rain": [
        "Pitch: tune -0.25",
        "Mellow: zFreq -0.35",
        "Grain: loopLength -0.3",
        "Scan: start 0.4",
        "Crush: bits -0.4, dacClock -0.35",
        "Drive: preamp 0.6, zDrive 0.4",
        "Width: chorusMix 0.5, spread 0.4",
        "Space: roomMix 0.5, roomShimmer 0.3",
    ],
    "54-stepped-prism": [
        "Steps: mod4Speed 0.5",
        "Scan: start 0.4",
        "Mellow: zFreq -0.35",
        "Crush: bits -0.5, dacClock -0.6",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Width: chorusMix 0.5, spread 0.4",
        "Echo: delayMix 0.4, delayFeedback 0.3",
        "Shimmer: roomShimmer 0.35, roomMix 0.3",
    ],
    "55-reverse-ghost": [
        "Window: loopLength -0.35",
        "Scan: start 0.4",
        "Mellow: zFreq -0.35",
        "Crush: bits -0.5, dacClock -0.6",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Swell: ampAttack 0.5",
        "Pitch: tune -0.25",
        "Focus: roomMix -0.3, delayMix -0.3",
    ],
    "56-abyss-drone": [
        "Tone: zFreq 0.35, outputGain -0.06",
        "Pitch: tune -0.25",
        "Drift: mod1Speed 0.8",
        "Crush: bits -0.5, dacClock -0.6",
        "Grit: preamp 0.6, zDrive 0.4, outputGain -0.06",
        "Weight: subLevel 0.45, outputGain -0.16",
        "Width: chorusMix 0.5, spread 0.3",
        "Space: roomMix 0.45, roomSize 0.2, outputGain -0.06",
    ],
    "58-halftime-roller": [
        "Double: timeSpeed 1.0",
        "Gate: timeSmooth -0.75",
        "Mellow: zFreq -0.4",
        "Pitch: tune -0.25",
        "Crush: bits -0.4, dacClock -0.5",
        "Drive: preamp 0.5",
        "Echo: delayMix 0.35, delayFeedback 0.3",
        "Space: roomMix 0.4, outputGain -0.05",
    ],
    "59-machine-stretch": [
        "Double: timeSpeed 1.0",
        "Grain: timeGrain 0.6",
        "Smooth: timeSmooth 0.8",
        "Mellow: zFreq -0.4",
        "Crush: bits -0.4, dacClock -0.5",
        "Drive: preamp 0.5",
        "Echo: delayMix 0.35, delayFeedback 0.3",
        "Space: roomMix 0.4, outputGain -0.05",
    ],
    "57-glacier-stretch": [
        "Flow: timeSpeed 0.4",
        "Grain: timeGrain -0.6",
        "Rough: timeSmooth -0.7",
        "Scan: start 0.2",
        "Mellow: zFreq -0.35",
        "Crush: bits -0.5, dacClock -0.6",
        "Width: chorusMix 0.5, spread 0.3",
        "Attack: ampAttack -0.7",
    ],
    # Granular
    "60-glass-spindles": [
        "Threads: engineSpacing 0.81",
        "Flecks: engineSize -0.9, engineSmooth -0.51",
        "Flood: engineDensity 0.49",
        "Rush: timeSpeed 0.73, outputGain -0.63 early",
        "Hush: zFreq -0.42",
        "Pluck: ampAttack -0.94, ampSustain -0.55",
        "Halo: roomMix 0.43, roomShimmer 0.49",
        "Wings: engineSpread 0.51, chorusMix 0.46",
    ],
    "61-roller-bearings": [
        "Flam: engineSpacing 0.41",
        "Roll: engineSize -0.8, engineTaper -0.57",
        "Rattle: engineJitter 0.52",
        "Rush: timeSpeed 0.83",
        "Impact: preamp 0.57, zDrive 0.37",
        "Dust: bits -0.27, dacClock -0.57",
        "Split: engineSpread 0.68",
        "Triplets: delayMix 0.39, delayFeedback 0.32",
    ],
    "62-cable-bass": [
        "Fray: engineSize -0.91, engineSmooth -0.66",
        "Growl: zMorph 0.56",
        "Stride: engineSpacing 0.65",
        "Quiver: mod1Speed 0.85",
        "Weight: subLevel 0.37, outputGain -0.3",
        "Bite: preamp 0.56, zDrive 0.38",
        "Surge: timeSpeed 0.9",
        "Stereo: engineSpread 0.65, chorusMix 0.25",
    ],
    "63-choir-cutups": [
        "Syllable: start 0.37, engineSize -0.55",
        "Chatter: mod1Speed 0.88",
        "Sputter: engineSize -0.91, engineSmooth -0.56",
        "Mouth: zMorph 0.54, zFreq -0.18",
        "Choir: engineTaps 0.46, engineSpacing 0.44",
        "Grain: engineDensity -0.12, engineJitter 0.56",
        "Crunch: bits -0.47, dacClock -0.57",
        "Throw: delayMix 0.47, delayFeedback 0.35",
    ],
    "64-shuffle-chord": [
        "Swing: engineSpacing 0.59, delayMix 0.28",
        "Latch: timeSpeed -0.73, ampSustain 0.47, outputGain -0.13",
        "Chop: loopLength -0.69",
        "Smear: engineSize 0.79, engineTaper 0.33, engineDensity 0.41",
        "Mellow: zFreq -0.28, zEnvAmt -0.19",
        "Fuzz: preamp 0.59, zDrive 0.54",
        "Vinyl: bits -0.51, dacClock -0.56",
        "Dub: delayMix 0.43, delayFeedback 0.32, roomMix 0.2",
    ],
    "65-snow-chimes": [
        "Shards: engineSize -0.87, engineTaper -0.72",
        "Tumble: engineJitter 0.47, engineDensity 0.34",
        "Rewind: timeSpeed 0.93",
        "Glass: start -0.17, outputGain -0.11",
        "Ring: ampDecay 0.62, ampRelease 0.59, outputGain -0.09",
        "Frost: bits -0.48, dacClock -0.48",
        "Echo: delayMix 0.42, delayFeedback 0.31",
        "Shimmer: roomMix 0.48, roomShimmer 0.51",
    ],
    "66-ratchet-press": [
        "Ratchet: engineSpacing 0.51",
        "Skitter: engineJitter 0.58",
        "Mesh: engineSize 0.97, engineDensity 0.36",
        "Punch: zMorph 0.41, zFreq -0.21, outputGain -0.17 early",
        "Spring: tune 0.34",
        "Dirt: bits -0.24, dacClock -0.56",
        "Scatter: engineSpread 0.71",
        "Repeats: delayMix 0.44, delayFeedback 0.27",
    ],
    "67-velour-swell": [
        "Flakes: engineSize -0.95",
        "Ribbon: engineTaps 0.45, engineSpacing 0.62",
        "Surge: engineDensity 0.55, engineJitter 0.46",
        "Flutter: timeSpeed 0.97",
        "Grain: engineSmooth -0.48, bits -0.48, dacClock -0.47",
        "Strike: ampAttack -0.89, ampRelease -0.54",
        "Swirl: chorusMix 0.61, chorusDepth 0.5",
        "Sky: roomMix 0.43, roomShimmer 0.6",
    ],
    # Additive
    "68-copper-keys": [
        "Stretch: engineInharmonic 0.068",
        "Brass: engineFormant 0.16",
        "Reed: engineOddEven -0.47, enginePartials -0.46",
        "Hammer: ampDecay -0.57, ampSustain -0.22, engineNoise 0.41",
        "Chime: engineShift 0.017",
        "Bark: preamp 0.61, zDrive 0.34",
        "Felt: zFreq -0.33, fltDecay -0.44",
        "Hall: roomMix 0.45, delayMix 0.19",
    ],
    "69-hollow-reese": [
        "Snarl: engineInharmonic 0.092",
        "Round: enginePartials -0.95, zFreq -0.15",
        "Breath: engineNoise 0.58",
        "Formant: engineFormant 0.23, outputGain -0.06",
        "Skew: engineShift 0.009",
        "Throb: mod1Speed 0.94, zMorph 0.23",
        "Drive: preamp 0.53, zDrive 0.46",
        "Width: chorusMix 0.55, chorusDepth 0.51",
    ],
    "70-porcelain-rain": [
        "Stretch: engineInharmonic -0.082",
        "Chalk: engineNoise 0.53, outputGain -0.07",
        "Tines: engineShift 0.048",
        "Thin: enginePartials -0.88, engineOddEven 0.47",
        "Velvet: zFreq -0.39",
        "Ring: ampDecay 0.64, ampRelease 0.72, outputGain -0.29",
        "Cascade: delayMix 0.4, delayFeedback 0.31",
        "Dome: roomMix 0.48, roomShimmer 0.44",
    ],
    "71-reed-solo": [
        "Throat: engineFormant 0.24, outputGain 0.28 early",
        "Breath: engineNoise 0.61, outputGain -0.09",
        "Growl: engineInharmonic 0.041, outputGain 0.1",
        "Twist: engineShift 0.024",
        "Vibrato: mod2Depth 0.97",
        "Hollow: zMorph 0.56, zFreq -0.19",
        "Push: preamp 0.62, zDrive 0.49",
        "Answer: delayMix 0.43, delayFeedback 0.29",
    ],
    "72-undertow-strings": [
        "Bowing: engineFormant 0.2, outputGain 0.34",
        "Wince: engineInharmonic -0.041",
        "Hollow: engineOddEven -0.56, enginePartials -0.79",
        "Rosin: preamp 0.64, zDrive 0.39",
        "Drift: engineShift -0.008",
        "Swell: ampAttack 0.72, ampRelease 0.39",
        "Dusk: zFreq -0.33",
        "Gallery: roomMix 0.49, roomShimmer 0.43",
    ],
    "73-split-drawbars": [
        "Registers: engineOddEven -0.72, enginePartials 0.69",
        "Detune: engineInharmonic 0.046",
        "Thin: engineFormant 0.18, outputGain -0.23 early",
        "Wind: engineNoise 0.54, outputGain -0.1",
        "Rotary: chorusMix 0.57, chorusRate 0.83",
        "Perc: ampDecay -0.57, ampSustain -0.51",
        "Overload: preamp 0.58, zDrive 0.38",
        "Bounce: delayMix 0.42, delayFeedback 0.26",
    ],
    "74-tin-parade": [
        "Clang: engineShift 0.082",
        "Rust: engineNoise 0.68",
        "Rattle: engineInharmonic -0.28",
        "Muffle: engineFormant -0.23, zFreq -0.16",
        "Jog: timeSpeed 0.88",
        "Clock: dacClock -0.61, bits -0.46",
        "Scramble: start 0.38",
        "Yard: roomMix 0.48, roomSize 0.35, outputGain -0.1",
    ],
    "75-bronze-marimba": [
        "Metal: engineInharmonic 0.26",
        "Wood: enginePartials -0.85, engineFormant -0.18",
        "Stick: engineNoise 0.52",
        "Bent: engineShift 0.065",
        "Snap: zFreq 0.29, fltDecay 0.59",
        "Decay: ampDecay 0.74, ampRelease 0.52, outputGain -0.06",
        "Double: delayMix 0.41, delayFeedback 0.24",
        "Room: roomMix 0.48, roomSize 0.32",
    ],
    # Spectral
    "76-blue-hour": [
        "Isolate: engineSift 0.85 early, engineComb 0.31",
        "Vowels: engineFormant 0.22",
        "Plume: engineFill 0.71",
        "Hang: engineBlur 0.51, ampRelease 0.58, outputGain -0.08",
        "Veil: engineHigh -0.97",
        "Rise: ampAttack 0.91",
        "Chorus: chorusMix 0.54, chorusDepth 0.5",
        "Stars: roomMix 0.41, roomShimmer 0.59",
    ],
    "77-chrome-break": [
        "Teeth: engineComb 0.44, engineSift 0.32, outputGain 0.2",
        "Spray: engineFill 0.75",
        "Smear: engineBlur 0.64",
        "Tin: engineFormant 0.16",
        "Drop: tune -0.3",
        "Stretch: timeSpeed -0.49",
        "Pixel: dacClock -0.56, bits -0.32",
        "Skips: delayMix 0.43, delayFeedback 0.28",
    ],
    "78-underground-wire": [
        "Tunnel: engineHigh -0.84, engineFormant -0.12",
        "Reed: engineComb 0.37",
        "Wash: engineFill 0.68, engineBlur 0.45",
        "Chug: loopLength -0.62, timeSpeed 0.49",
        "Notch: zMorph 0.59, zFreq -0.18",
        "Bark: zDrive 0.56, preamp 0.46",
        "Floor: subLevel 0.36, outputGain -0.17",
        "Flutter: chorusMix 0.5, chorusDepth 0.43",
    ],
    "79-whistle-stop": [
        "Whistle: engineSift 0.38",
        "Shape: engineFormant 0.19",
        "Steam: engineFill 0.64",
        "Rail: engineComb 0.46",
        "Sigh: engineBlur 0.57, ampRelease 0.56",
        "Trill: mod2Depth 0.97",
        "Breath: timeSpeed 0.65",
        "Echo: delayMix 0.44, delayFeedback 0.31",
    ],
    "80-chapel-organ": [
        "Stops: engineFormant 0.21, engineComb -0.54, outputGain -0.12",
        "Mist: engineFill 0.7",
        "Flute: engineSift 0.76 early, engineHigh -0.72",
        "Vault: engineBlur 0.48, ampRelease 0.52",
        "Shade: engineHigh -0.93",
        "Spin: chorusMix 0.47, chorusRate 0.95",
        "Bite: preamp 0.61, zDrive 0.46",
        "Choir: roomShimmer 0.69, roomMix 0.43",
    ],
    "81-pinprick": [
        "Needle: engineSift 0.51 early, engineLow 0.87",
        "Alloy: engineComb 0.64",
        "Dust: engineFill 0.64",
        "Bell: engineFormant 0.21",
        "Felt: engineHigh -0.74",
        "Tail: engineBlur 0.61, ampDecay 0.68, ampRelease 0.56, outputGain -0.12",
        "Triplet: delayMix 0.45, delayFeedback 0.34",
        "Cloud: roomMix 0.44, roomShimmer 0.55",
    ],
    "82-ghost-platform": [
        "Dissolve: engineBlur 0.42, engineFill 0.46, outputGain -0.16",
        "Tuned: engineComb 0.63",
        "Isolate: engineSift 0.56",
        "Under: engineFormant -0.17, outputGain 0.16",
        "Reel: timeSpeed 0.88",
        "Sparks: engineHigh -0.91",
        "Crush: dacClock -0.51, bits -0.47",
        "Tunnel: delayMix 0.43, delayFeedback 0.35",
    ],
    "83-sunken-ninth": [
        "Surface: engineFormant 0.33, outputGain -0.09",
        "Sink: engineHigh -0.94",
        "Vapour: engineFill -0.55",
        "Peaks: engineSift 0.71 early, engineComb 0.48",
        "Harp: engineComb 0.76",
        "Tide: timeSpeed 0.36",
        "Pulse: ampAttack -0.92, ampRelease -0.83",
        "Horizon: roomMix 0.5, roomShimmer 0.66",
    ],
}


def sample_destinations() -> tuple[dict, dict]:
    """Read the shared rows as params.h's sampleSpec does, including the indices behind Taps and Taper."""
    text = (ROOT.parents[1] / "modules/core/include/hba/core/sample_engine_params.h").read_text(encoding="utf-8")

    def labels(name: str) -> list[str]:
        body = text.split(name + "{", 1)[1].split("};", 1)[0]
        return [m[1] for m in re.finditer(r'"([^"]+)"', body)]

    suffixes = labels("kSampleKeySuffixes")
    ranges = re.findall(r"\{([^{}]*\.engines\s*=[^{}]*)\}", text)
    if not ranges or len(ranges) != len(suffixes):
        sys.exit("assign_macros.py: expected one sample range per key in sample_engine_params.h")
    limit = text.split("int kPartialLimit = ", 1)[1].split(";", 1)[0]
    out, choices = {}, {}
    for suffix, row in zip(suffixes, ranges):
        key = "engine" + suffix
        fields = dict(re.findall(r"\.(\w+)\s*=\s*([^,\s]+)", row))
        lo = num(fields.get("min", "0"))
        hi = num(fields.get("max", "1").replace("static_cast<float>(kPartialLimit)", limit))
        default = num(fields.get("def", "0"))
        log = num(fields.get("skew", "1")) == 0
        out[key] = (lo, hi, default, "octaves" if log else "linear", 2.0 if log else hi - lo)
        if "choices" in fields:
            choices[key] = labels(fields["choices"])
    return out, choices


SAMPLE_ROWS, SAMPLE_CHOICES = sample_destinations()


def lane_destinations(text: str, value) -> dict:
    """The Motion lanes' continuous rows: ranges from hba/core/lane_params.h, scales and reaches from params.h's
    laneSpec, and each lane's defaults from its detail::lane(...) call over the shared LaneDefaults."""
    out = {}
    for m in re.finditer(r"detail::lane\(\s*(\d+),\s*\{([^}]*)\}\s*\)", text):
        given = {}
        for field in filter(str.strip, m.group(2).split(",")):
            name, val = (part.strip() for part in field.split("="))
            given[name.lstrip(".")] = value(val)
        swing = (value("kLaneSwingMin"), value("kLaneSwingMax"))
        rows = {  # (min, max, default, scale, reach)
            "Phase": (0.0, 360.0, given.get("phase", 0.0), "wrap", 180.0),
            "Depth": (0.0, 1.0, given.get("depth", 1.0), "linear", 1.0),
            "Hz": (value("kLaneMinHz"), value("kLaneMaxHz"), given.get("hz", value("kLaneDefaultHz")), "octaves", 2.0),
            "Sustain": (0.0, 1.0, given.get("sustain", 1.0), "linear", 0.5),
            "Swing": (*swing, given.get("swing", swing[0]), "linear", swing[1] - swing[0]),
        }
        out.update({f"mod{int(m.group(1)) + 1}{field}": row for field, row in rows.items()})
    lanes_match = re.search(r"inline constexpr int kModCount = (\d+);", text)
    if lanes_match is None:
        sys.exit("assign_macros.py: kModCount not found in params.h")
    lanes = int(lanes_match.group(1))
    if len(out) != 5 * lanes:
        sys.exit(
            f"assign_macros.py: read {len(out) // 5} of params.h's {lanes} Motion lanes; "
            "write each as detail::lane(N, {...}) or teach lane_destinations its new form"
        )
    return out


def destinations() -> dict:
    """Every parameter a route can move, from params.h's table: (min, max, default, scale, reach)."""
    text = PARAMS_H.read_text(encoding="utf-8")
    lanes = (ROOT.parents[1] / "modules" / "dsp" / "include" / "hba" / "dsp" / "lane_math.h").read_text(
        encoding="utf-8"
    )
    constants = dict(re.findall(r"inline constexpr float (k\w+) = ([-\d.]+)f;", text + lanes))

    def value(arg: str) -> float:
        return num(constants.get(arg.removeprefix("hba::dsp::"), arg))

    out = {}
    for m in re.finditer(r'detail::(pct|bip|rng|speed)\(ParamId::\w+, "(\w+)"', text):
        depth, end = 0, m.end()
        while depth >= 0:
            depth += {"(": 1, ")": -1}.get(text[end], 0)
            end += 1
        args = [a.strip() for a in text[text.index("(", m.start()) + 1 : end - 1].split(",")]
        kind, key = m.groups()
        if kind == "speed":  # rng(.., 0.25f, 4.0f, 1.0f, Unit::ratio, 0.0f, .., 2.0f, ..)
            out[key] = (0.25, 4.0, 1.0, "octaves", 2.0)
        elif kind in ("pct", "bip"):  # (id, key, name, def, section[, mutate[, reach]])
            lo = -1.0 if kind == "bip" else 0.0
            reach = value(args[6]) if len(args) > 6 else 0.0
            out[key] = (lo, 1.0, value(args[3]), "linear", reach or (1.0 - lo) / 2)
        elif not (len(args) > 12 and args[12].endswith("none")):
            # (id, key, name, min, max, def, unit, skew, section[, mutate[, reach[, automatable[, scale]]]])
            lo, hi, skew = value(args[3]), value(args[4]), value(args[7])
            scale = "octaves" if skew == 0.0 else "wrap" if args[6] == "Unit::degrees" else "linear"
            reach = value(args[10]) if len(args) > 10 else 0.0
            out[key] = (lo, hi, value(args[5]), scale, reach or (2.0 if scale == "octaves" else (hi - lo) / 2))
    out.update(lane_destinations(text, value))
    out.update(SAMPLE_ROWS)
    return out


def rewritten(stem: str, preset: dict) -> dict:
    rest(preset["params"])
    return set_macros(preset, names_of(TABLE[stem]), own_routes(preset) + line_routes(TABLE[stem], RESPONSES))


def problems(stem: str, preset: dict) -> list[str]:
    out = []
    values = dict(preset["params"])
    for key, labels in SAMPLE_CHOICES.items():
        if isinstance(values.get(key), str):
            values[key] = labels.index(values[key])
    dests = destinations()
    for k, (name, routes) in enumerate(map(parse, TABLE[stem]), 1):
        flat = goes_flat(routes, values, dests, RESPONSES)
        if flat is not None:
            out.append(
                f"macro {k} ({name}): every route reaches the end of its range by {flat:.0%} of the travel, "
                "so the rest does nothing"
            )
    return out


if __name__ == "__main__":
    sys.exit(
        main(
            PRESETS, rewritten, slots=SLOTS, free=FREE, table=TABLE, problems=problems, dests=destinations(), exact=True
        )
    )
