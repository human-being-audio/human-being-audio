#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""The eight macros of every factory preset, written for that sound.

Like a Serum or Omnisphere factory bank, each preset's macros are designed for it rather than being
the same eight jobs everywhere. TABLE below holds them, keyed by preset file name: one line per macro,
"Name: Destination amount, Destination amount", where the destinations are the modulation matrix's
(the names in core/src/params.cpp) and each amount is the route's depth at full travel (-1..+1; how
far that moves the destination is modDestInfo's reach in core/include/vl/params.h). A macro may move
several destinations, and a negative amount moves one down.

A loose convention so a player finds their way around any preset fast:

  1         the main tone move (the filter, mostly; the vowel or comb on a preset built on one)
  2..7      what is most characterful about the preset: resonance or snarl, drive, movement, swarm
            detune, wavetable or formant morph, sub weight, envelope snap or swell, glide, sync, FM
  8         space: reverb, delay, chorus, phaser, width

Every macro rests at zero and every route only adds to what the preset already does, so each preset
sounds exactly as it was designed until a macro is turned up. The preset's own routes (velocity, mod
wheel, LFOs and the like) stay first in the matrix; the macros' routes follow, and the two together
take at most 13 of the matrix's 16 slots, so the player always has three free for carrying a source
onto a control, Alt-dragging a depth or adding a source. Each macro was measured across its travel (rendered at 0, half and full
with tools/vl-render): it audibly changes the sound all the way up, without silencing it or pushing
its level more than about 3 dB past the preset's own.

Usage: tools/assign_macros.py [--check | --rewrite]   (from products/valence)
  --check     the presets carry exactly the table's macros, eight named and routed, leaving 3 slots free
  --rewrite   write the table's macros into the presets
"""

import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
SLOTS = 16  # the matrix
FREE = 3  # slots every factory preset leaves for the player
NAME = re.compile(r"[A-Z][a-z]{0,8}$")  # one word, title case, at most nine letters

# Preset file name -> its eight macros, "Name: Destination amount, ...".
TABLE = {
    # Reese
    "01-asym-reese-monolith": [
        "Tone: Cutoff 1 0.59",
        "Snarl: Res 1 0.55",
        "Grit: Drive 0.5, FM Amt 0.2",
        "Wobble: LFO1 Depth 0.6",
        "Detune: Detune 0.5, Osc2 Fine -0.4",
        "Weight: Sub 0.45, Level -0.03",
        "Bite: Env Amt 0.59",
        "Space: Delay 0.5, Reverb 0.6, Reverb Size 0.33",
    ],
    "02-liquid-silk-roller": [
        "Tone: Cutoff 1 0.59",
        "Hollow: Shape/PW 0.6",
        "Warmth: Drive 0.5, Res 1 0.2",
        "Roll: LFO1 Depth 0.6",
        "Detune: Detune 0.5, Density 0.3",
        "Weight: Sub 0.45, Level -0.03",
        "Morph: WT Morph 0.78",
        "Space: Delay 0.5, Reverb 0.6, Chorus 0.3",
    ],
    "03-bristol-chest-reese": [
        "Tone: Cutoff 1 0.59",
        "Snarl: Res 1 0.5",
        "Grit: Drive 0.37, FM Amt 0.3",
        "Motion: LFO1 Depth 0.65",
        "Detune: Detune 0.5, Spread 0.4",
        "Weight: Sub 0.45, Level -0.03",
        "Bite: Env Amt 0.59",
        "Space: Delay 0.55, Reverb 0.6, Phaser Mix 0.45",
    ],
    "04-dual-notch-phased-reese": [
        "Tone: Cutoff 1 0.45",
        "Snarl: Res 1 0.5",
        "Grit: Drive 0.5, FM Amt 0.2",
        "Phase: Phaser Mix 0.72, Phaser Hz 0.52",
        "Detune: Detune 0.55, Osc2 Fine 0.5",
        "Weight: Sub 0.45, Level -0.03",
        "Motion: LFO1 Depth 0.65",
        "Space: Delay 0.5, Reverb 0.6",
    ],
    "05-split-stereo-wall": [
        "Tone: Cutoff 1 0.52",
        "Snarl: Res 1 0.45, Res 2 0.4",
        "Grit: Drive 0.45, FM Amt 0.25",
        "Split: Filt Bal 0.6",
        "Detune: Detune 0.72",
        "Weight: Sub 0.45, Level -0.03",
        "Bite: Env Amt 0.59",
        "Space: Delay 0.6, Reverb 0.7, Chorus 0.45",
    ],
    "06-halftime-sub-drone": [
        "Tone: Cutoff 1 0.45",
        "Growl: Res 1 0.5",
        "Grit: Drive 0.5, FM Amt 0.3",
        "Drift: LFO1 Depth 0.65",
        "Swarm: Detune 0.5, WT Morph 0.5",
        "Weight: Sub 0.29, Cutoff 2 -0.4",
        "Bloom: Env Amt 0.65",
        "Space: Delay 0.5, Reverb 0.6, Reverb Size 0.29",
    ],
    "07-detune-swarm-monster": [
        "Tone: Cutoff 1 0.45",
        "Snarl: Res 1 0.4",
        "Grit: Drive 0.5",
        "Churn: LFO1 Depth 0.5, LFO1 Rate 0.45",
        "Swarm: Detune 0.45, Osc2 Fine 0.5",
        "Weight: Sub 0.45, Level -0.03",
        "Bite: Env Amt 0.59",
        "Space: Delay 0.6, Reverb 0.6, Chorus 0.3",
    ],
    "08-hollow-pulse-reese": [
        "Tone: Cutoff 1 0.4",
        "Snarl: Res 1 0.45",
        "Tube: Drive 0.45, FM Amt 0.25",
        "Pulse: LFO1 Depth 0.5, LFO1 Rate 0.4",
        "Morph: WT Morph 0.6",
        "Weight: Sub 0.45, Level -0.03",
        "Hollow: Shape/PW 0.5",
        "Space: Delay 0.45, Phaser Mix 0.4, Reverb 0.5",
    ],
    "09-jungle-96-darkside": [
        "Tone: Cutoff 1 0.45",
        "Snarl: Res 1 0.45",
        "Grit: Drive 0.5, Level -0.04",
        "Motion: LFO1 Depth 0.5, LFO1 Rate 0.4",
        "Detune: Osc2 Fine 0.6",
        "Weight: Sub 0.45, Level -0.03",
        "Nasal: Filt Bal 0.6",
        "Space: Phaser Mix 0.4, Delay 0.4, Reverb 0.5",
    ],
    "10-velvet-wobble-reese": [
        "Tone: Cutoff 1 0.45",
        "Snarl: Res 1 0.5",
        "Grit: Drive 0.5, FM Amt 0.2",
        "Wobble: LFO1 Depth 0.42",
        "Detune: Detune 0.5, Osc2 Fine 0.4",
        "Weight: Sub 0.45, Level -0.03",
        "Morph: WT Morph -0.65",
        "Space: Delay 0.5, Reverb 0.6, Chorus 0.35",
    ],
    "57-hyperpulse-reese-wall": [
        "Tone: Cutoff 1 0.4",
        "Snarl: Res 1 0.45",
        "Tube: Drive 0.5, FM Amt 0.2",
        "Pulse: LFO1 Depth 0.5",
        "Swarm: Detune 0.5, WT Morph 0.4",
        "Weight: Sub 0.45, Level -0.03",
        "Bite: Env Amt 0.59",
        "Space: Delay 0.5, Reverb 0.5, Chorus 0.3",
    ],
    "64-custom-wobble-reese": [
        "Tone: Cutoff 1 0.4",
        "Snarl: Res 1 0.45",
        "Grit: Drive 0.5, FM Amt 0.25",
        "Wobble: LFO1 Depth 0.38",
        "Phase: WT Morph -0.5",
        "Weight: Sub 0.45, Level -0.03",
        "Bite: Env Amt 0.45, Filt Dec -0.3",
        "Space: Delay 0.5, Reverb 0.5, Chorus 0.3",
    ],
    "67-chili-stomp-reese": [
        "Tone: Cutoff 1 0.5",
        "Snarl: Res 1 0.35",
        "Metal: FM Amt 0.4",
        "Motion: LFO1 Rate 0.4",
        "Detune: Detune 0.65",
        "Weight: Sub 0.45",
        "Stomp: Env Amt 0.5, Filt Dec -0.4",
        "Space: Delay 0.45, Reverb 0.5, Phaser Mix 0.3",
    ],
    "71-uni-4x-lfo-swarm": [
        "Tone: Cutoff 1 0.7, Filt Bal 0.35",
        "Snarl: Res 1 0.45",
        "Bite: FM Amt 0.4",
        "Swirl: LFO2 Depth 0.55",
        "Morph: WT Morph 0.5",
        "Weight: Sub 0.33",
        "Choir: Shape/PW 0.5",
        "Space: Delay 0.98, Reverb 0.91",
    ],
    # Neuro
    "11-audio-rate-fm-snarl": [
        "Tone: Cutoff 1 0.5",
        "Snarl: Res 1 0.45",
        "Metal: FM Amt 0.6",
        "Rip: LFO2 Depth 0.32, LFO1 Depth 0.45",
        "Morph: WT Morph 0.6",
        "Weight: Sub 0.45, Level -0.03",
        "Grit: Drive 0.35, Ring Mod 0.4",
        "Space: Delay 0.45, Phaser Mix 0.35, Reverb 0.5",
    ],
    "12-formant-talker-neuro": [
        "Vowel: Cutoff 1 0.59",
        "Talk: Shape/PW 0.5",
        "Snarl: Res 2 0.5, Drive 0.45",
        "Motion: LFO2 Depth 0.5",
        "Morph: WT Morph 0.6",
        "Weight: Sub 0.45, Level -0.03",
        "Snap: Env Amt 0.45, Filt Dec -0.3",
        "Space: Delay 0.5, Reverb 0.6, Chorus 0.3",
    ],
    "13-vowel-crawler": [
        "Vowel: Cutoff 1 0.7, Filt Bal -0.3",
        "Talk: Shape/PW 0.5",
        "Grit: FM Amt 0.4",
        "Crawl: LFO2 Depth 0.5, LFO1 Depth 0.5",
        "Morph: WT Morph 0.55",
        "Weight: Sub 0.45, Level -0.03",
        "Tear: Hard Sync 0.45",
        "Space: Delay 0.5, Phaser Mix 0.4, Reverb 0.6",
    ],
    "14-phase-fm-ripper": [
        "Tone: Cutoff 1 0.45",
        "Snarl: Res 1 0.45",
        "Rip: FM Amt 0.55, Noise 0.3",
        "Bark: LFO2 Depth 0.45",
        "Morph: WT Morph 0.55",
        "Weight: Sub 0.45, Level -0.03",
        "Snap: Env Amt 0.36, Filt Dec -0.4",
        "Space: Delay 0.4, Chorus 0.3, Reverb 0.5",
    ],
    "15-synced-hyper-tear": [
        "Tone: Cutoff 1 0.5, Cutoff 2 0.3",
        "Snarl: Res 1 0.5",
        "Grit: Drive 0.4, FM Amt 0.25",
        "Tear: Hard Sync 0.72",
        "Wobble: LFO1 Depth 0.5",
        "Weight: Sub 0.45, Level -0.03",
        "Bite: Env Amt 0.42, Filt Dec -0.4",
        "Space: Delay 0.59, Reverb 0.65",
    ],
    "16-comb-neuro-metallic": [
        "Tone: Cutoff 2 0.5",
        "Comb: Cutoff 1 0.52",
        "Grit: Drive 0.5, FM Amt 0.25",
        "Motion: LFO2 Depth 0.65",
        "Morph: WT Morph -0.6",
        "Weight: Sub 0.45, Level -0.03",
        "Snarl: Res 2 0.5, Env Amt 0.2",
        "Space: Delay 0.5, Reverb 0.6, Chorus 0.3",
    ],
    "17-sine-fold-cyber-bass": [
        "Tone: Cutoff 1 0.4",
        "Snarl: Res 1 0.45",
        "Fold: Drive 0.45",
        "Pump: LFO1 Depth 0.5",
        "Morph: WT Morph 0.6",
        "Weight: Sub 0.37",
        "Bite: Env Amt 0.45, Filt Dec -0.3",
        "Space: Delay 0.45, Phaser Mix 0.35, Reverb 0.5",
    ],
    "18-digital-wrap-grinder": [
        "Tone: Cutoff 1 0.5",
        "Snarl: Res 1 0.5",
        "Wrap: Drive 0.5",
        "Grind: LFO1 Depth 0.5, LFO2 Depth 0.4",
        "Morph: WT Morph -0.6",
        "Weight: Sub 0.45, Level -0.03",
        "Ring: Ring Mod 0.55, Noise 0.2",
        "Space: Delay 0.5, Chorus 0.3, Reverb 0.5",
    ],
    "19-techstep-fog-crawler": [
        "Tone: Cutoff 1 0.7, Cutoff 2 0.5",
        "Swirl: Phaser Mix 0.5, Phaser Rate 0.4",
        "Grit: FM Amt 0.4",
        "Crawl: LFO2 Depth 0.5, LFO1 Depth 0.5",
        "Morph: WT Morph 0.6",
        "Weight: Sub 0.37, Level -0.03",
        "Split: Filt Bal -0.6",
        "Space: Delay 0.65, Reverb 0.78",
    ],
    "20-pitch-drop-neuro-stab": [
        "Tone: Cutoff 1 0.45",
        "Snarl: Res 1 0.4",
        "Grit: Drive 0.37, FM Amt 0.3",
        "Drop: LFO2 Depth 0.5",
        "Detune: Detune 0.5, Osc2 Fine 0.4",
        "Weight: Sub 0.45, Level -0.03",
        "Decay: Filt Dec 0.45",
        "Space: Delay 0.45, Reverb 0.6, Reverb Size 0.32",
    ],
    "55-tzfm-neuro-scalpel": [
        "Tone: Cutoff 2 0.45",
        "Snarl: Res 2 0.45",
        "Wrap: Drive 0.5",
        "Motion: LFO1 Depth 0.5, LFO2 Depth 0.4",
        "Index: Shape/PW 0.5",
        "Weight: Sub 0.4, Level -0.03",
        "Bite: Env Amt 0.45, Filt Dec -0.3",
        "Space: Delay 0.5, Reverb 0.5, Reverb Size 0.35",
    ],
    "56-grain-complex-beast": [
        "Tone: Cutoff 1 0.4",
        "Snarl: Res 1 0.45",
        "Grit: Drive 0.5, FM Amt 0.25",
        "Motion: LFO1 Depth 0.5",
        "Grain: Shape/PW 0.5, Detune 0.4",
        "Weight: Sub 0.4, Level -0.04",
        "Bite: Env Amt 0.65",
        "Space: Delay 0.5, Reverb 0.5, Reverb Size 0.35",
    ],
    "58-stagger5-liquid-talker": [
        "Tone: Cutoff 1 0.4, Cutoff 2 0.3",
        "Talk: Shape/PW -0.5",
        "Grit: FM Amt 0.4",
        "Motion: LFO1 Depth 0.45, LFO2 Depth 0.45",
        "Morph: WT Morph 0.6",
        "Weight: Sub 0.35, Level -0.03",
        "Bite: Env Amt 0.65",
        "Space: Delay 0.5, Reverb 0.5, Reverb Size 0.35",
    ],
    "59-modulo-wrap-tearout": [
        "Tone: Cutoff 1 0.65",
        "Snarl: Res 1 0.45",
        "Wrap: Drive 0.45",
        "Tear: LFO1 Depth 0.54, LFO2 Depth 0.58, Res 1 0.2",
        "Nasal: Filt Bal 0.6",
        "Weight: Sub 0.37, Level -0.03",
        "Metal: FM Amt 0.7, Hard Sync 0.3",
        "Space: Delay 0.91, Reverb 0.91",
    ],
    "63-laser-comb-psy-neuro": [
        "Tone: Cutoff 2 0.5",
        "Comb: Cutoff 1 0.55, Res 1 0.15",
        "Wrap: Drive 0.45",
        "Motion: LFO1 Depth -0.4, LFO2 Depth 0.4",
        "Grain: Shape/PW -1",
        "Weight: Sub 0.35, Level -0.04",
        "Bite: Env Amt 0.65",
        "Space: Delay 0.7, Reverb 0.7, Reverb Size 0.44",
    ],
    "65-bode-alien-neuro": [
        "Tone: Cutoff 2 0.4",
        "Shift: Cutoff 1 0.4",
        "Snarl: Res 2 0.3",
        "Motion: LFO1 Depth 0.45",
        "Morph: WT Morph 0.5",
        "Weight: Sub 0.45",
        "Bite: Env Amt 0.5",
        "Space: Delay 0.65, Reverb 0.65",
    ],
    "66-key-track-riddim-crush": [
        "Tone: Cutoff 2 0.59",
        "Snarl: Res 2 0.45",
        "Crush: Drive 0.45",
        "Motion: LFO1 Depth 0.45",
        "Morph: WT Morph 0.5",
        "Weight: Sub 0.37, Level -0.03",
        "Bite: Env Amt 0.45",
        "Space: Delay 0.59, Reverb 0.52",
    ],
    "69-rectifier-octave-tear": [
        "Tone: Cutoff 2 0.52",
        "Snarl: Res 2 0.13, Level -0.08",
        "Tear: FM Amt 0.5",
        "Motion: LFO1 Depth 0.5",
        "Morph: WT Morph 0.5",
        "Weight: Sub 0.37, Level -0.03",
        "Bite: Env Amt 0.65",
        "Space: Delay 0.59, Reverb 0.52",
    ],
    # Acid
    "21-acid-ladder-squelch": [
        "Cutoff: Cutoff 1 0.4",
        "Squelch: Res 1 0.22, Filt Dec -0.3",
        "Grit: Drive 0.5",
        "Decay: Filt Dec 0.5",
        "Wobble: LFO1 Depth 0.5, LFO1 Rate 0.3",
        "Weight: Sub 0.5, Level -0.05",
        "Slide: Glide 0.7",
        "Echo: Delay 0.5, Reverb 0.4",
    ],
    "22-rubber-self-osc-acid": [
        "Cutoff: Cutoff 1 0.35",
        "Rubber: Key Track 0.5",
        "Grit: Drive 0.5",
        "Wobble: LFO1 Depth 0.5",
        "Decay: Filt Dec 0.45",
        "Weight: Sub 0.4, Level -0.04",
        "Slide: Glide 0.85",
        "Echo: Delay 0.45, Delay Time 0.3, Reverb 0.4",
    ],
    "23-soft-asym-303-overdrive": [
        "Cutoff: Cutoff 1 0.4",
        "Squelch: Res 1 0.3, Filt Dec -0.25",
        "Drive: Drive 0.29, FM Amt 0.3",
        "Wobble: LFO1 Depth 0.5",
        "Decay: Filt Dec 0.45",
        "Weight: Sub 0.4, Level -0.04",
        "Slide: Glide 1.0",
        "Echo: Delay 0.45, Reverb 0.45",
    ],
    "24-dual-notch-psy-acid": [
        "Cutoff: Cutoff 1 0.4",
        "Squelch: Res 1 0.3, Filt Dec -0.2",
        "Grit: Drive 0.45, FM Amt 0.2",
        "Wobble: LFO1 Depth 0.5",
        "Morph: WT Morph -0.5",
        "Weight: Sub 0.4, Level -0.04",
        "Decay: Filt Dec 0.45",
        "Echo: Delay 0.45, Delay Time 0.3, Reverb 0.4",
    ],
    "25-hollow-square-acid": [
        "Cutoff: Cutoff 1 0.3",
        "Squelch: Res 1 0.22, Level -0.08",
        "Grit: Drive 0.45",
        "Wobble: LFO1 Depth 0.4",
        "Hollow: Shape/PW 0.5, WT Morph 0.4",
        "Weight: Sub 0.5",
        "Decay: Filt Dec 0.35",
        "Echo: Delay 0.45, Reverb 0.4",
    ],
    "26-techno-rumble-acid": [
        "Cutoff: Cutoff 1 0.4",
        "Squelch: Res 1 0.52",
        "Grit: Drive 0.35, FM Amt 0.3",
        "Rumble: LFO2 Depth 0.5, LFO1 Depth 0.4",
        "Decay: Filt Dec 0.45",
        "Weight: Sub 0.45, Level -0.03",
        "Tear: Hard Sync 0.45",
        "Space: Reverb 0.5, Delay 0.45, Reverb Size 0.3",
    ],
    "27-acid-vocal-growl": [
        "Cutoff: Cutoff 1 0.4",
        "Squelch: Res 1 0.3, Filt Dec -0.2",
        "Grit: Drive 0.4, FM Amt 0.3",
        "Vowel: Cutoff 2 0.4",
        "Talk: Shape/PW 0.5, WT Morph 0.4",
        "Weight: Sub 0.35, Level -0.04",
        "Decay: Filt Dec 0.45",
        "Echo: Delay 0.45, Reverb 0.45",
    ],
    "68-curry-screamer-acid": [
        "Cutoff: Cutoff 1 0.35",
        "Squelch: Res 1 0.25, Env Amt 0.26",
        "Heat: Noise 0.39",
        "Wobble: LFO1 Depth 0.45",
        "Decay: Filt Dec 0.4",
        "Weight: Sub 0.45, Level -0.03",
        "Slide: Glide 1.0",
        "Echo: Delay 0.59",
    ],
    # Sub & 808
    "28-clean-parabolic-808": [
        "Tone: WT Morph 0.45, Cutoff 1 0.3",
        "Boom: Amp Rel 0.5, Amp Dec 0.3",
        "Drive: Drive 0.5",
        "Glide: Glide 0.5",
        "Growl: FM Amt 0.6, Ring Mod 0.45",
        "Dirt: Noise 0.7",
        "Wobble: LFO1 Depth 0.5, LFO1 Rate 0.3",
        "Space: Reverb 0.3, Chorus 0.3",
    ],
    "29-tube-warm-club-sub": [
        "Tone: Cutoff 1 0.45, Cutoff 2 0.3",
        "Tube: Drive 0.5",
        "Growl: WT Morph 0.5",
        "Wobble: LFO1 Depth 0.5",
        "Pluck: Env Amt 0.76, Filt Dec -0.9, Amp Sus -0.35",
        "Glide: Glide 0.9",
        "Tail: Amp Rel 0.5",
        "Space: Reverb 0.35, Chorus 0.35, Delay 0.25",
    ],
    "30-punch-sub-bass": [
        "Tone: Cutoff 1 0.4",
        "Snarl: Res 1 0.45",
        "Grit: Drive 0.5, FM Amt 0.3",
        "Wobble: LFO1 Depth 0.5",
        "Punch: Env Amt 0.34, Filt Dec -0.8",
        "Weight: Sub 0.32, Cutoff 2 -0.3",
        "Dirt: Noise 0.35",
        "Space: Reverb 0.35, Delay 0.3, Chorus 0.3",
    ],
    "31-trap-glide-808": [
        "Tone: Cutoff 1 0.45",
        "Boom: Amp Rel 0.5, Amp Dec 0.25",
        "Drive: Drive 0.45",
        "Glide: Glide 1.0",
        "Growl: WT Morph 0.5",
        "Dirt: Noise 0.35",
        "Punch: Env Amt 0.6, Filt Dec -0.4",
        "Space: Reverb 0.35, Delay 0.3, Chorus 0.3",
    ],
    "32-sine-fold-sub-weight": [
        "Tone: Cutoff 1 0.45",
        "Fold: Drive 0.4",
        "Growl: WT Morph 0.4",
        "Bite: FM Amt 0.3",
        "Wobble: LFO1 Depth 0.5, LFO1 Rate 0.4",
        "Glide: Glide 0.5",
        "Tail: Amp Rel 0.5",
        "Space: Reverb 0.35, Delay 0.3, Chorus 0.3",
    ],
    "33-deep-dub-pressure": [
        "Tone: Cutoff 1 0.45, Cutoff 2 0.3",
        "Drive: Drive 0.5",
        "Snarl: Res 2 0.5, Res 1 0.3",
        "Wobble: LFO1 Depth 0.5",
        "Dub: Delay 0.65",
        "Glide: Glide 0.7",
        "Pluck: Env Amt 0.7, Filt Dec -0.4",
        "Space: Reverb 0.5, Reverb Size 0.32, Chorus 0.3",
    ],
    "34-speaker-safe-octave-sub": [
        "Tone: Cutoff 1 0.45",
        "Drive: Drive 0.5",
        "Snarl: Res 1 0.5, Res 2 0.4",
        "Wobble: LFO1 Depth 0.5",
        "Pluck: Env Amt 0.65, Filt Dec -0.4",
        "Dirt: Noise 0.35",
        "Tail: Amp Rel 0.5",
        "Space: Reverb 0.3, Chorus 0.3, Delay 0.25",
    ],
    "60-disperser-808-cannon": [
        "Tone: Cutoff 1 0.7, WT Morph 0.3",
        "Boom: Amp Rel 0.5, Amp Dec 0.25",
        "Drive: Drive 0.5",
        "Glide: Glide 0.9",
        "Wobble: LFO1 Depth 0.5",
        "Dirt: Noise 0.7",
        "Snarl: Res 1 0.5",
        "Space: Reverb 0.3, Chorus 0.3, Delay 0.25",
    ],
    # UK & Electro
    "35-uk-garage-donk": [
        "Tone: Cutoff 1 0.45",
        "Donk: LFO2 Depth 0.4, FM Amt 0.4",
        "Grit: Drive 0.45",
        "Wobble: LFO1 Depth 0.5",
        "Morph: WT Morph 0.55",
        "Weight: Sub 0.45, Level -0.03",
        "Decay: Amp Dec 0.2, Filt Dec 0.3",
        "Space: Delay 0.4, Reverb 0.4",
    ],
    "36-organ-house-bass": [
        "Tone: Cutoff 1 0.45",
        "Drawbar: WT Morph -0.5, Shape/PW 0.4",
        "Grit: Drive 0.5",
        "Wobble: LFO1 Depth 0.5",
        "Snarl: Res 1 0.5",
        "Weight: Sub 0.45, Level -0.03",
        "Decay: Amp Dec 0.25, Filt Dec 0.3",
        "Space: Delay 0.4, Reverb 0.4, Chorus 0.3",
    ],
    "37-wobble-dubstep-lfo": [
        "Tone: Cutoff 1 0.45",
        "Vowel: Cutoff 2 0.45",
        "Growl: FM Amt 0.4, Drive 0.34, Res 1 0.2",
        "Wobble: LFO1 Depth 0.32, LFO2 Depth 0.4",
        "Morph: WT Morph -0.5",
        "Weight: Sub 0.37, Level -0.03",
        "Bite: Env Amt 0.65",
        "Space: Delay 0.59, Reverb 0.52",
    ],
    "38-electro-sync-zap": [
        "Tone: Cutoff 1 0.45",
        "Snarl: Res 1 0.45",
        "Grit: Drive 0.45, FM Amt 0.2",
        "Zap: Hard Sync 0.5, LFO2 Depth 0.3",
        "Wobble: LFO1 Depth 0.5",
        "Weight: Sub 0.45, Level -0.03",
        "Decay: Filt Dec 0.52",
        "Space: Delay 0.45, Reverb 0.4, Chorus 0.25",
    ],
    "39-bass-house-slap": [
        "Tone: Cutoff 1 0.45",
        "Snarl: Res 1 0.5",
        "Grit: Drive 0.4, FM Amt 0.3",
        "Morph: WT Morph 0.5",
        "Pulse: Shape/PW 0.5",
        "Weight: Sub 0.4, Level -0.02",
        "Decay: Filt Dec 0.4, Amp Dec 0.15",
        "Space: Delay 0.4, Reverb 0.4, Chorus 0.25",
    ],
    "40-digital-wrap-electro": [
        "Tone: Cutoff 1 0.45, Cutoff 2 0.3",
        "Snarl: Res 1 0.59",
        "Wrap: Drive 0.5",
        "Ring: Ring Mod 0.5, Noise 0.2",
        "Morph: WT Morph -0.55",
        "Weight: Sub 0.45, Level -0.03",
        "Bite: Env Amt 0.45, Filt Dec -0.3",
        "Space: Delay 0.59, Reverb 0.52",
    ],
    "41-bit-crushed-grime": [
        "Tone: Cutoff 1 0.45",
        "Snarl: Res 1 0.4",
        "Crush: Drive 0.5",
        "Tear: Hard Sync 0.5",
        "Pulse: Shape/PW -0.5",
        "Weight: Sub 0.45, Level -0.03",
        "Wobble: LFO1 Depth 0.5",
        "Space: Delay 0.45, Reverb 0.4, Chorus 0.25",
    ],
    "42-mid-bass-pluck-drive": [
        "Tone: Cutoff 1 0.4",
        "Snarl: Res 1 0.5",
        "Drive: Drive 0.5, FM Amt 0.2",
        "Wobble: LFO1 Depth 0.5",
        "Swarm: Density 0.5, Detune 0.4",
        "Weight: Sub 0.4, Level -0.03",
        "Decay: Filt Dec 0.52",
        "Space: Delay 0.45, Reverb 0.4, Chorus 0.3",
    ],
    "61-riddim-metallic-comb": [
        "Tone: Cutoff 2 0.45",
        "Comb: Cutoff 1 0.4, Res 1 0.15",
        "Snarl: Res 2 0.45",
        "Wobble: LFO1 Depth 0.45",
        "Morph: WT Morph 0.5, LFO2 Depth 0.4",
        "Weight: Sub 0.45, Level -0.03",
        "Metal: FM Amt 0.4",
        "Space: Delay 0.4, Chorus 0.3, Reverb 0.4",
    ],
    "62-dirty-organ-donk-bass": [
        "Tone: Cutoff 1 0.45",
        "Donk: LFO2 Depth 0.5, FM Amt 0.4",
        "Dirt: Drive 0.5",
        "Wobble: LFO1 Depth 0.5",
        "Organ: Shape/PW 0.5, WT Morph 0.4",
        "Weight: Sub 0.45, Level -0.03",
        "Decay: Amp Dec 0.2, Filt Dec 0.3",
        "Space: Delay 0.52, Reverb 0.52",
    ],
    "70-bounce-uk-roller": [
        "Tone: Cutoff 1 0.59",
        "Snarl: Res 1 0.4",
        "Bounce: Drive 0.45",
        "Roll: LFO1 Depth 0.5, LFO2 Depth 0.4",
        "Swarm: Density 0.52",
        "Weight: Sub 0.35, Cutoff 2 -0.3",
        "Pulse: Shape/PW -0.5",
        "Space: Delay 0.65, Reverb 0.65",
    ],
    # Leads
    "43-hypersaw-cathedral": [
        "Tone: Cutoff 1 0.4, Res 1 0.3, Env Amt 0.3",
        "Swarm: Detune 0.5",
        "Grit: Drive 0.5, FM Amt 0.25",
        "Motion: LFO1 Depth 0.6",
        "Tear: Hard Sync 0.5",
        "Glide: Glide 0.5",
        "Release: Amp Rel 0.4",
        "Space: Delay 0.45, Reverb 0.5, Reverb Size 0.28",
    ],
    "44-sync-viper-lead": [
        "Tone: Cutoff 1 0.5, Cutoff 2 0.3",
        "Sync: Hard Sync 0.4",
        "Bite: FM Amt 0.3",
        "Vibrato: LFO1 Depth 0.4",
        "Snarl: Res 1 0.45",
        "Glide: Glide 0.5",
        "Grit: Drive 0.55, Level 0.04",
        "Space: Delay 0.4, Reverb 0.5, Chorus 0.3",
    ],
    "45-split-horizon-lead": [
        "Tone: Cutoff 2 0.45",
        "Split: Filt Bal 0.5",
        "Metal: FM Amt 0.6, WT Morph -0.5",
        "Motion: LFO1 Depth 0.5, LFO1 Rate 0.4",
        "Swarm: Detune 0.5, Density 0.4",
        "Glide: Glide 0.5",
        "Release: Amp Rel 0.4",
        "Space: Delay 0.4, Delay Time 0.3, Reverb 0.5",
    ],
    # Pads
    "46-velvet-analog-pad": [
        "Tone: Cutoff 1 0.45",
        "Resonance: Res 1 0.45",
        "Warmth: Drive 0.5",
        "Detune: Detune 0.5",
        "Swell: Amp Atk 0.5, Filt Atk 0.5",
        "Bloom: Env Amt 0.5",
        "Phase: Phaser Mix 0.45, Phaser Rate 0.4",
        "Space: Delay 0.7, Reverb 0.6, Reverb Size 0.22",
    ],
    "47-formant-choir-drift": [
        "Vowel: Cutoff 1 0.6, Cutoff 2 0.4",
        "Formant: Shape/PW 0.5",
        "Morph: WT Morph 0.5",
        "Drift: LFO1 Depth 0.45, LFO1 Rate 0.4",
        "Blend: Osc Mix 0.5",
        "Swell: Amp Atk 0.5, Filt Atk 0.5",
        "Release: Amp Rel 0.5",
        "Space: Delay 0.65, Reverb 0.65, Reverb Size 0.18",
    ],
    "48-phaser-silk-strings": [
        "Tone: Cutoff 1 0.5, Res 1 0.25",
        "Phase: Phaser Mix 0.4, Phaser Rate 0.4",
        "Warmth: Drive 0.6",
        "Ensemble: Detune 0.65",
        "Hollow: Shape/PW 0.5",
        "Bloom: Env Amt 0.45",
        "Thin: Cutoff 2 0.5",
        "Space: Delay 0.75, Reverb 0.75, Reverb Size 0.29, Delay Time 0.4",
    ],
    "72-tape-doppler-dub-pad": [
        "Mellow: Cutoff 1 -0.6",
        "Doppler: Cutoff 2 0.4",
        "Bite: FM Amt 0.3",
        "Wow: LFO1 Depth 0.64, LFO2 Depth 0.4",
        "Grain: Shape/PW 0.65",
        "Swell: Filt Atk 0.6",
        "Tail: Amp Rel 0.4",
        "Space: Reverb 0.8, Phaser Mix 0.6",
    ],
    # Plucks
    "49-glass-bell-wavetable": [
        "Shine: Env Amt 0.4, Cutoff 1 0.4",
        "Glass: WT Morph -0.5",
        "Metal: FM Amt 0.4",
        "Shimmer: LFO1 Depth 0.5",
        "Decay: Amp Dec 0.15, Amp Rel 0.3",
        "Glide: Glide 0.5",
        "Thin: Cutoff 2 0.4",
        "Space: Delay 0.4, Reverb 0.5, Reverb Size 0.26",
    ],
    "50-trance-pluck-arp": [
        "Tone: Cutoff 1 0.45",
        "Snarl: Res 1 0.3",
        "Grit: Drive 0.5",
        "Swarm: Detune 0.5",
        "Decay: Amp Dec 0.15, Filt Dec 0.3",
        "Glide: Glide 0.25",
        "Echo: Delay Time -0.4, Delay 0.3",
        "Space: Reverb 0.5, Reverb Size 0.34, Chorus 0.3",
    ],
    "51-comb-resin-pluck": [
        "Comb: Cutoff 1 0.3, Level -0.06",
        "Morph: WT Morph 0.4",
        "Metal: FM Amt 0.25",
        "Motion: LFO1 Depth 0.4",
        "Decay: Amp Dec 0.15, Amp Rel 0.3",
        "Glide: Glide 0.3",
        "Pluck: Env Amt 0.35, Level -0.04",
        "Space: Delay 0.45, Reverb 0.5, Reverb Size 0.29",
    ],
    # Keys
    "52-wavepwm-brass-poly": [
        "Tone: Cutoff 1 0.6",
        "Pulse: Shape/PW 0.5",
        "Grit: Drive 0.5",
        "Motion: LFO1 Depth 0.5, LFO1 Rate 0.4",
        "Morph: WT Morph -0.5",
        "Bite: FM Amt 0.3",
        "Release: Amp Rel 0.5",
        "Space: Delay 0.45, Reverb 0.5, Chorus 0.3",
    ],
    "53-sine-fold-keys": [
        "Mellow: Cutoff 1 -0.55",
        "Fold: Drive 0.4",
        "Morph: WT Morph -0.5",
        "Motion: LFO1 Depth 0.5",
        "Bell: Osc Mix 0.5",
        "Decay: Amp Sus -0.35",
        "Glide: Glide 0.5",
        "Space: Delay 0.45, Reverb 0.5, Chorus 0.3",
    ],
    "54-lofi-bit-organ": [
        "Tone: Cutoff 1 0.6",
        "Crush: Drive 0.5",
        "Drawbar: WT Morph -0.5",
        "Rotary: Phaser Mix 0.45, Phaser Rate 0.4, Chorus 0.3",
        "Resonance: Res 1 0.45",
        "Click: Env Amt 0.5",
        "Wow: LFO1 Depth 0.5",
        "Space: Delay 0.45, Reverb 0.5, Reverb Size 0.29",
    ],
}


def destinations():
    """The matrix's destination names, as the engine reads them."""
    source = (ROOT / "core" / "src" / "params.cpp").read_text()
    block = re.search(r"kModDestNames\{(.*?)\};", source, re.S)
    return set(re.findall(r'"([^"]+)"', block.group(1)))


def parse(line):
    """'Name: Dest amount, Dest amount' -> (name, [(dest, amount), ...])."""
    name, _, routes = line.partition(":")
    out = []
    for route in routes.split(","):
        dest, _, amount = route.strip().rpartition(" ")
        out.append((dest, float(amount)))
    return name.strip(), out


def build(preset, lines):
    """The preset with the table's macros: its own routes first, then the macros' routes.

    A route may carry a response map ("map", optional: the factory presets have none). The table does not
    say what a map is, so one drawn on a macro's route is kept as it is, like the preset's own routes."""
    macros = [parse(line) for line in lines]
    own = [e for e in preset.get("modMatrix", []) if not e.get("source", "Off").startswith("Macro")]
    own = [e for e in own if e.get("source", "Off") != "Off" and abs(e.get("amount", 0)) > 1e-4]
    drawn = {(e.get("source"), e.get("dest")): e["map"] for e in preset.get("modMatrix", []) if "map" in e}

    def route(source, dest, amount):
        entry = {"source": source, "dest": dest, "amount": amount}
        if (source, dest) in drawn:
            entry["map"] = drawn[(source, dest)]
        return entry

    out = dict(preset)
    out["macroNames"] = [name for name, _ in macros]
    out["modMatrix"] = own + [
        route(f"Macro {k}", dest, amount)
        for k, (_, routes) in enumerate(macros, 1)
        for dest, amount in routes
    ]
    return out


def problems(path, lines, dests):
    preset = json.loads(path.read_text())
    if len(lines) != 8:
        return [f"{len(lines)} macros, not 8"]
    out = []
    for k, (name, routes) in enumerate(map(parse, lines), 1):
        if not NAME.match(name):
            out.append(f"macro {k} name {name!r} is not one title-case word of at most nine letters")
        if not routes:
            out.append(f"macro {k} ({name}) moves nothing")
        for dest, amount in routes:
            if dest not in dests:
                out.append(f"macro {k} ({name}): no destination {dest!r}")
            if not 1e-4 < abs(amount) <= 1.0:
                out.append(f"macro {k} ({name}): amount {amount} for {dest}")
    built = build(preset, lines)
    if len(built["modMatrix"]) > SLOTS - FREE:
        out.append(f"{len(built['modMatrix'])} routes: leaves fewer than {FREE} of the matrix's {SLOTS} slots free")
    if built != preset:
        out.append("macros differ from the table (run --rewrite)")
    return out


def main():
    rewrite = "--rewrite" in sys.argv
    paths = {p.stem: p for p in sorted(PRESETS.glob("*.json"))}
    errors = [f"{stem}: no preset file" for stem in TABLE if stem not in paths]
    errors += [f"{stem}: not in the table" for stem in paths if stem not in TABLE]
    dests = destinations()
    for stem, path in paths.items():
        if stem not in TABLE:
            continue
        if rewrite:
            built = build(json.loads(path.read_text()), TABLE[stem])
            path.write_text(json.dumps(built, indent=4) + "\n")  # the layout clang-format gives JSON
        errors += [f"{stem}: {p}" for p in problems(path, TABLE[stem], dests)]
    if errors:
        raise SystemExit("\n".join(errors))
    print(f"{len(paths)} presets {'rewritten' if rewrite else 'checked'}: eight macros each, as the table has them")


if __name__ == "__main__":
    main()
