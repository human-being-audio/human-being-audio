#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Give every factory preset its own eight macros, as MACROS below designs them.

Tract Form v3 supports 48 modulation matrix slots, per-route response curves ("map")
and Via scaling ("via"). Each preset keeps at least 4 slots free for the player.

Usage: tools/assign_macros.py [--check | --rewrite]   (from products/tract-form)
  (none)     give presets that have no macros theirs
  --rewrite  rewrite every preset's macros from MACROS (its own routes are kept)
  --check    fail unless every preset has its eight named, routed macros as MACROS has them
"""

import json
import pathlib
import sys

PRESETS = pathlib.Path(__file__).resolve().parent.parent / "presets"
SLOTS = 48
NAME_LENGTH = 9

# Preset file -> its eight macros, each (name, [route_spec, ...]).
# route_spec is (dest, amount) or (dest, amount, map_curve) or (dest, amount, map_curve, via).
MACROS = {
    'acid-snap.json': [
        ('Bite', [('cutoff', 0.8), ('air', 0.54, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Squelch', [('filterRes', 0.68), ('filterDrive', 0.62), ('drive', 0.56), ('cutoff', 0.28), ('growlLevel', -0.46)]),
        ('Snap', [('cutoff', -0.38), ('fEnvDecay', -0.75), ('ampDecay', -0.65), ('punchAmt', 0.65)]),
        ('Vowel', [('tract', 0.9), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Decay', [('ampDecay', 0.72), ('fEnvDecay', 0.65), ('ampSustain', 0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.74), ('sideGain', 0.44)]),
    ],
    'analog-glide-roller.json': [
        ('Open', [('cutoff', 0.74), ('filter2Cutoff', 0.55), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Heat', [('drive', 0.58, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('filterDrive', 0.52), ('warp', 0.58), ('growlLevel', -0.36)]),
        ('Snap', [('fEnvDecay', -0.65), ('fEnvCutoff', 0.58), ('ampDecay', -0.45)]),
        ('Sway', [('glide', 0.65), ('beat', 0.85), ('mod1Depth', 0.88), ('morphY', 0.48)]),
        ('Sub', [('subLevel', 0.85), ('subWarmth', 0.78), ('cutoff', -0.25), ('weight', 0.55)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'ballast.json': [
        ('Warmth', [('subWarmth', 0.8), ('subSplit', 0.5, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Body', [('growlLevel', 0.88), ('cutoff', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.14)]),
        ('Drive', [('drive', 0.64, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.78), ('subLevel', -0.12)]),
        ('Punch', [('punchAmt', 0.65), ('punchMs', 0.45), ('growlLevel', 0.55)]),
        ('Glide', [('glide', 0.72), ('growlLevel', 0.65), ('beat', 0.68), ('subLevel', -0.1)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('growlLevel', 0.75), ('subLevel', -0.12)]),
        ('Floor', [('subLevel', 0.38), ('subWarmth', 0.62), ('cutoff', -0.3)]),
        ('Halo', [('chorus', 0.8), ('width', 0.68), ('growlLevel', 0.76), ('air', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.12)]),
    ],
    'braided-cable.json': [
        ('Open', [('cutoff', 0.76), ('filter2Cutoff', 0.72), ('air', 0.78, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.42)]),
        ('Notch', [('filter2Cutoff', -0.9), ('filter2Res', 0.8), ('filterMix', 0.85), ('sculptDepth', -0.82), ('sculpt', -0.65)]),
        ('Drive', [('drive', 0.66), ('filterDrive', 0.54), ('warp', 0.68), ('asym', 0.48), ('growlLevel', -0.44)]),
        ('Braid', [('mod3Depth', 0.85), ('mod2Depth', 0.8), ('beat', 0.72)]),
        ('Cavity', [('tract', 0.86), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Sub', [('subLevel', 0.72), ('subWarmth', 0.78), ('growlLevel', -0.2), ('weight', 0.52)]),
        ('Space', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.46)]),
    ],
    'bristol-chest-reese.json': [
        ('Open', [('cutoff', 0.78), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.35)]),
        ('Chest', [('tract', 0.8), ('tractShift', -0.6), ('morphX', 0.7)]),
        ('Warmth', [('drive', 0.56, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('filterDrive', 0.5), ('warp', 0.58), ('growlLevel', -0.36)]),
        ('Churn', [('beat', 0.8), ('reeseCross', 0.55), ('mod1Depth', 0.8)]),
        ('Pluck', [('cutoff', -0.36), ('fEnvDecay', -0.72), ('fEnvCutoff', 0.72), ('fEnvSustain', -0.58), ('ampDecay', -0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'cellar-draft.json': [
        ('Open', [('cutoff', 0.75), ('air', 0.6, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Draft', [('unvoiced', 0.68), ('filter2Cutoff', 0.65), ('filterMix', 0.54)]),
        ('Cavity', [('tract', 0.85), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Churn', [('beat', 0.78), ('aShape', 0.65), ('mod6Depth', 0.75)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.68), ('sideGain', 0.46)]),
    ],
    'chrome-rasp.json': [
        ('Open', [('cutoff', 0.78), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Saturate', [('drive', 0.72), ('asym', 0.64), ('filterDrive', 0.58), ('warp', 0.62), ('growlLevel', -0.52)]),
        ('Knock', [('cutoff', -0.36), ('punchAmt', 0.72), ('fEnvCutoff', 0.72), ('fEnvDecay', -0.7), ('ampDecay', -0.48)]),
        ('Vocal', [('tract', 0.9), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Triplet', [('mod4Depth', 0.85), ('beat', 0.72), ('morphY', 0.34)]),
        ('Sub', [('subLevel', 0.82), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.48), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.74), ('sideGain', 0.44)]),
    ],
    'clockwork.json': [
        ('Open', [('cutoff', 0.75), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Step', [('mod1Depth', 0.9), ('mod2Depth', 0.85), ('cutoff', -0.32), ('filterRes', 0.52)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Pulse', [('aShape', 0.65), ('beat', 0.72)]),
        ('Sub', [('subLevel', 0.82), ('subWarmth', 0.78), ('cutoff', -0.25), ('weight', 0.55)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'coil-spit.json': [
        ('Open', [('cutoff', 0.78), ('filter2Cutoff', 0.72), ('aShape', 0.68), ('air', 0.72, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.42)]),
        ('Hollow', [('filterMix', 0.62), ('filter2Res', 0.52), ('filter2Cutoff', -0.58)]),
        ('Cavity', [('tract', 0.85), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Triplet', [('mod1Depth', 0.85), ('beat', 0.72), ('morphY', 0.34)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.5)]),
        ('Width', [('width', 0.7), ('sideGain', 0.44)]),
    ],
    'comb-chisel.json': [
        ('Edge', [('cutoff', 0.78), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Comb', [('filterMix', 0.62), ('filter2Cutoff', 0.68), ('filter2Res', 0.48)]),
        ('Cavity', [('tract', 0.86), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Warmth', [('drive', 0.62), ('filterDrive', 0.5), ('warp', 0.64), ('asym', 0.46), ('growlLevel', -0.54)]),
        ('Decay', [('ampDecay', 0.72), ('fEnvDecay', 0.66), ('ampSustain', 0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'coupled-reese.json': [
        ('Tone', [('cutoff', 0.55), ('air', 0.55)]),
        ('Vocal', [('tract', 0.85), ('morphX', 0.65), ('tractQ', 0.45)]),
        ('Pluck', [('fEnvDecay', -0.6), ('fEnvCutoff', 0.55), ('ampDecay', -0.45)]),
        ('Warmth', [('drive', 0.54), ('warp', 0.65), ('asym', 0.45), ('filterDrive', 0.42), ('growlLevel', -0.45)]),
        ('Sub', [('subLevel', 0.85), ('subWarmth', 0.8), ('weight', 0.55), ('cutoff', -0.22)]),
        ('Motion', [('mod1Depth', 0.85), ('beat', 0.72), ('morphY', 0.32)]),
        ('Space', [('chorus', 0.8)]),
        ('Width', [('width', 0.65)]),
    ],
    'dark-techstep-roller.json': [
        ('Open', [('cutoff', 0.74), ('air', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Notch', [('filter2Cutoff', -0.84), ('filter2Res', 0.7), ('filterMix', 0.78), ('cutoff', -0.34)]),
        ('Drive', [('drive', 0.64), ('filterDrive', 0.54), ('warp', 0.64), ('growlLevel', -0.5)]),
        ('Throat', [('tract', 0.86), ('morphX', 0.86), ('tractShift', -0.58), ('tractQ', 0.56)]),
        ('Phaser', [('sculpt', 0.85), ('sculptRes', 0.58), ('sculptDepth', -0.28), ('air', 0.45)]),
        ('Roll', [('beat', 0.78), ('mod1Depth', 0.8), ('morphY', 0.34)]),
        ('Sub', [('subLevel', 0.82), ('subWarmth', 0.75), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Width', [('width', 0.72), ('chorus', 0.65), ('sideGain', 0.42)]),
    ],
    'digital-wrap-cyber-vowel.json': [
        ('Glass', [('cutoff', 0.72), ('morphY', 0.56), ('air', 0.75, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vowel', [('morphX', -0.92), ('tractShift', -0.88), ('tractQ', 0.78), ('cutoff', -0.28)]),
        ('Disperse', [('sculpt', -0.8), ('sculptDepth', 0.9), ('sculptRes', 0.72), ('cutoff', 0.42)]),
        ('Size', [('tractShift', -0.85), ('bShape', 0.72), ('aShape', 0.58)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Space', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.52), ('chorusRate', 0.5)]),
        ('Width', [('width', 0.7), ('sideGain', 0.46)]),
    ],
    'donk-punch.json': [
        ('Donk', [('cutoff', 0.78), ('coupling', 0.56), ('air', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Punch', [('cutoff', -0.36), ('punchAmt', 0.72), ('fEnvCutoff', 0.72), ('fEnvDecay', -0.68), ('ampDecay', -0.55)]),
        ('Warmth', [('drive', 0.62), ('filterDrive', 0.5), ('warp', 0.64), ('asym', 0.46), ('growlLevel', -0.54)]),
        ('Vocal', [('tract', 0.95), ('morphX', 0.92), ('tractShift', -0.84), ('cutoff', 0.58), ('aShape', 0.56)]),
        ('Decay', [('ampDecay', 0.72), ('fEnvDecay', 0.66), ('ampSustain', 0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.74), ('sideGain', 0.44)]),
    ],
    'estuary.json': [
        ('Bloom', [('cutoff', 0.74), ('air', 0.62, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Choir', [('tract', 0.78), ('morphX', 0.74), ('tractQ', 0.5)]),
        ('Tide', [('mod1Depth', 0.85), ('mod2Depth', 0.78), ('beat', 0.7)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Phase', [('filter2Cutoff', 0.68), ('filterMix', 0.56), ('filter2Res', 0.5)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Space', [('chorus', 0.92), ('width', 0.48), ('sideGain', 0.54), ('chorusRate', 0.5)]),
        ('Width', [('width', 0.68), ('sideGain', 0.48)]),
    ],
    'floor-weight.json': [
        ('Warmth', [('subWarmth', 0.8), ('subSplit', 0.5, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Body', [('growlLevel', 0.88), ('cutoff', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.14)]),
        ('Drive', [('drive', 0.64, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.78), ('subLevel', -0.12)]),
        ('Punch', [('punchAmt', 0.68), ('filterDrive', 0.55), ('growlLevel', 0.62), ('subLevel', -0.1)]),
        ('Churn', [('beat', 0.78), ('reeseCross', 0.55), ('growlLevel', 0.68), ('subLevel', -0.12)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('growlLevel', 0.75), ('subLevel', -0.12)]),
        ('Floor', [('subLevel', 0.38), ('subWarmth', 0.62), ('cutoff', -0.3)]),
        ('Halo', [('chorus', 0.8), ('width', 0.68), ('growlLevel', 0.76), ('air', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.12)]),
    ],
    'free-choir-reese.json': [
        ('Choir', [('morphY', 0.62), ('cutoff', 0.7), ('air', 0.62, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vowel', [('morphX', 0.9), ('tractShift', 0.7), ('tractQ', 0.62), ('morphY', 0.4)]),
        ('Formant', [('tractShift', 0.68), ('tract', 0.55)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Swell', [('mod1Depth', 0.82), ('beat', 0.72), ('unvoiced', 0.55)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.68), ('sideGain', 0.46)]),
    ],
    'gear-train.json': [
        ('Open', [('cutoff', 0.78), ('aShape', 0.68), ('bShape', 0.58), ('air', 0.7, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.45)]),
        ('Triplet', [('mod3Depth', 0.92), ('mod4Depth', 0.88), ('cutoff', -0.32), ('beat', 0.72)]),
        ('Cavity', [('tract', 0.85), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Band', [('filter2Cutoff', 0.65), ('filterMix', 0.58), ('filter2Res', 0.48)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.25), ('weight', 0.55)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.7), ('sideGain', 0.44)]),
    ],
    'gossip-box.json': [
        ('Open', [('cutoff', 0.78), ('bShape', 0.68), ('morphY', 0.62), ('air', 0.7, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.4)]),
        ('Vowel', [('morphX', -0.92), ('tractShift', -0.9), ('tractQ', 0.76), ('cutoff', -0.3)]),
        ('Sway', [('glide', 0.68), ('mod1Depth', 0.9), ('beat', 0.82), ('morphY', 0.46)]),
        ('Size', [('tractShift', -0.68), ('unvoiced', 0.58)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'grinder.json': [
        ('Open', [('cutoff', 0.8), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.4)]),
        ('Drive', [('drive', 0.64), ('filterDrive', 0.54), ('warp', 0.66), ('asym', 0.46), ('growlLevel', -0.54)]),
        ('Reese', [('beat', 0.8), ('reeseCross', 0.55)]),
        ('Throat', [('tract', 0.9), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Pluck', [('cutoff', -0.36), ('fEnvDecay', -0.72), ('fEnvCutoff', 0.72), ('fEnvSustain', -0.58), ('ampDecay', -0.52)]),
        ('Sub', [('subLevel', 0.8), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'hollow-ladder.json': [
        ('Open', [('cutoff', 0.74), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Hollow', [('sculptDepth', -0.82), ('sculpt', 0.68), ('filter2Cutoff', -0.58)]),
        ('Ladder', [('filterRes', 0.72), ('filterDrive', 0.62), ('drive', 0.62), ('warp', 0.62), ('growlLevel', -0.52)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Churn', [('beat', 0.78), ('mod1Depth', 0.8), ('aShape', 0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'iron-clip.json': [
        ('Open', [('cutoff', 0.74), ('filter2Cutoff', 0.6), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Tape', [('drive', 0.68), ('asym', 0.64), ('warp', 0.68), ('filterDrive', 0.52), ('growlLevel', -0.48)]),
        ('Throat', [('tract', 0.8), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Churn', [('beat', 0.8), ('reeseCross', 0.52), ('mod1Depth', 0.8)]),
        ('Pluck', [('cutoff', -0.36), ('fEnvDecay', -0.72), ('fEnvCutoff', 0.72), ('fEnvSustain', -0.58), ('ampDecay', -0.52)]),
        ('Sub', [('subLevel', 0.72), ('subWarmth', 0.78), ('growlLevel', -0.22), ('weight', 0.52)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.72), ('sideGain', 0.46)]),
    ],
    'liquid-phaser-roller.json': [
        ('Bright', [('cutoff', 0.72), ('air', 0.62, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Phaser', [('sculpt', 0.85), ('sculptRes', 0.6), ('sculptDepth', -0.26), ('air', 0.42)]),
        ('Vowel', [('tract', 0.78), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Warmth', [('drive', 0.6), ('filterDrive', 0.46), ('warp', 0.64), ('midGain', -0.4), ('sideGain', -0.32)]),
        ('Swirl', [('mod1Depth', 0.8), ('beat', 0.72), ('filter2Cutoff', 0.58)]),
        ('Sub', [('subLevel', 0.85), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Space', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.52), ('chorusRate', 0.5)]),
        ('Width', [('width', 0.7), ('sideGain', 0.46)]),
    ],
    'liquid-velvet-roller.json': [
        ('Velvet', [('cutoff', 0.72), ('filter2Cutoff', 0.55), ('air', 0.6, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Warmth', [('drive', 0.62), ('filterDrive', 0.48), ('warp', 0.64), ('midGain', -0.38), ('sideGain', -0.3)]),
        ('Pluck', [('cutoff', -0.36), ('fEnvDecay', -0.72), ('fEnvCutoff', 0.72), ('fEnvSustain', -0.58), ('ampDecay', -0.52)]),
        ('Roll', [('beat', 0.75), ('mod1Depth', 0.8), ('morphY', 0.35)]),
        ('Sub', [('subLevel', 0.85), ('subWarmth', 0.8), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Space', [('chorus', 0.82), ('chorusRate', 0.35)]),
        ('Width', [('width', 0.72), ('sideGain', 0.42)]),
    ],
    'long-slide.json': [
        ('Warmth', [('subWarmth', 0.8), ('subSplit', 0.5, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Body', [('growlLevel', 0.88), ('cutoff', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.14)]),
        ('Drive', [('drive', 0.64, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.78), ('subLevel', -0.12)]),
        ('Slide', [('glide', 0.72), ('growlLevel', 0.66), ('cutoff', 0.42), ('subLevel', -0.1)]),
        ('Cavity', [('tract', 0.78), ('morphX', 0.72), ('growlLevel', 0.68), ('subLevel', -0.1)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('growlLevel', 0.75), ('subLevel', -0.12)]),
        ('Floor', [('subLevel', 0.38), ('subWarmth', 0.62), ('cutoff', -0.3)]),
        ('Halo', [('chorus', 0.8), ('width', 0.68), ('growlLevel', 0.76), ('air', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.12)]),
    ],
    'low-drift.json': [
        ('Warmth', [('subWarmth', 0.8), ('subSplit', 0.5, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Body', [('growlLevel', 0.88), ('cutoff', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.14)]),
        ('Drive', [('drive', 0.64, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.78), ('subLevel', -0.12)]),
        ('Drift', [('mod6Depth', 0.85), ('beat', 0.72), ('growlLevel', 0.68), ('subLevel', -0.1)]),
        ('Breath', [('tract', 0.78), ('morphY', 0.6), ('growlLevel', 0.68), ('subLevel', -0.1)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('growlLevel', 0.75), ('subLevel', -0.12)]),
        ('Floor', [('subLevel', 0.38), ('subWarmth', 0.62), ('cutoff', -0.3)]),
        ('Halo', [('chorus', 0.8), ('width', 0.68), ('growlLevel', 0.76), ('air', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.12)]),
    ],
    'metal-comb-neuro.json': [
        ('Open', [('cutoff', 0.76), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Comb', [('filterMix', 0.6), ('filter2Cutoff', 0.68), ('filter2Res', 0.48)]),
        ('Cavity', [('tract', 0.86), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Warmth', [('drive', 0.6), ('filterDrive', 0.46), ('warp', 0.64), ('midGain', -0.36), ('sideGain', -0.28)]),
        ('Pluck', [('cutoff', -0.36), ('fEnvDecay', -0.72), ('fEnvCutoff', 0.72), ('fEnvSustain', -0.58), ('ampDecay', -0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Space', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.52), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'midnight-drift-roller.json': [
        ('Open', [('cutoff', 0.75), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.35)]),
        ('Cavity', [('tract', 0.82), ('morphX', 0.78), ('tractQ', 0.52)]),
        ('Saturate', [('drive', 0.58, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('warp', 0.65), ('filterDrive', 0.45), ('growlLevel', -0.38)]),
        ('Peak', [('filter2Cutoff', 0.68), ('filter2Res', 0.52), ('filterMix', 0.55)]),
        ('Drift', [('beat', 0.78), ('mod1Depth', 0.85), ('morphY', 0.34)]),
        ('Sub', [('subLevel', 0.82), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.7), ('sideGain', 0.45)]),
    ],
    'molten-cog.json': [
        ('Organ', [('cutoff', 0.76), ('oscBalance', 0.56), ('air', 0.5, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Knock', [('cutoff', -0.52), ('fEnvDecay', -0.78), ('fEnvCutoff', 0.78), ('ampDecay', -0.68), ('ampSustain', -0.58)]),
        ('Chime', [('coupling', 0.68, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('bShape', 0.55)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Vocal', [('tract', 0.95), ('morphX', 0.92), ('tractShift', -0.84), ('cutoff', 0.58), ('bShape', 0.64)]),
        ('Sub', [('subLevel', 0.82), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.48), ('chorusRate', 0.52)]),
        ('Width', [('width', 0.74), ('sideGain', 0.44)]),
    ],
    'mutter.json': [
        ('Open', [('cutoff', 0.74), ('morphY', 0.56), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Cavity', [('morphX', 0.9), ('tractShift', 0.72), ('tractQ', 0.64), ('morphY', 0.42)]),
        ('Triplet', [('mod2Depth', 0.85), ('beat', 0.72), ('tractShift', -0.45)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Pluck', [('cutoff', -0.36), ('fEnvDecay', -0.72), ('fEnvCutoff', 0.72), ('fEnvSustain', -0.58), ('ampDecay', -0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'neuro-whip.json': [
        ('Whip', [('cutoff', 0.8), ('filter2Cutoff', 0.72), ('air', 0.74, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.4)]),
        ('Notch', [('filter2Cutoff', -0.84), ('filter2Res', 0.68), ('filterMix', 0.78), ('cutoff', -0.32)]),
        ('Vocal', [('tract', 0.84), ('morphX', 0.86), ('tractShift', -0.62), ('tractQ', 0.54), ('growlLevel', -0.26)]),
        ('Drive', [('drive', 0.64), ('filterDrive', 0.5), ('warp', 0.66), ('midGain', -0.48), ('sideGain', -0.4)]),
        ('Decay', [('ampDecay', 0.72), ('fEnvDecay', 0.66), ('ampSustain', 0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'phase-comb-reese.json': [
        ('Open', [('cutoff', 0.72), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Comb', [('filterMix', 0.88), ('filter2Cutoff', -0.84), ('filter2Res', 0.72), ('cutoff', 0.36)]),
        ('Phaser', [('sculptDepth', -0.8), ('sculpt', 0.68), ('sculptRes', 0.5)]),
        ('Drive', [('drive', 0.66), ('filterDrive', 0.54), ('warp', 0.68), ('asym', 0.48), ('growlLevel', -0.44)]),
        ('Cavity', [('tract', 0.92), ('morphX', -0.9), ('tractShift', -0.84), ('tractQ', 0.74)]),
        ('Sub', [('subLevel', 0.72), ('subWarmth', 0.78), ('growlLevel', -0.22), ('weight', 0.52)]),
        ('Space', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.46)]),
    ],
    'post-p1-acid-tract.json': [
        ('Cutoff', [('cutoff', 0.82), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Acid', [('filterRes', 0.66), ('filterDrive', 0.64), ('drive', 0.58), ('cutoff', 0.3), ('growlLevel', -0.46)]),
        ('Sweep', [('cutoff', 0.52), ('fEnvCutoff', 0.72), ('fEnvDecay', 0.68), ('filterRes', 0.35)]),
        ('Snap', [('cutoff', -0.38), ('fEnvDecay', -0.75), ('ampDecay', -0.65), ('punchAmt', 0.62)]),
        ('Vocal', [('tract', 0.84), ('morphX', 0.72), ('tractQ', 0.54)]),
        ('Square', [('oscBalance', 0.72), ('bShape', 0.45)]),
        ('Sub', [('subLevel', 0.85), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.22)]),
        ('Space', [('chorus', 0.82), ('width', 0.72)]),
    ],
    'ratchet-loop.json': [
        ('Open', [('cutoff', 0.74), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Groove', [('mod1Depth', 0.92), ('mod2Depth', 0.88), ('cutoff', -0.34), ('filterRes', 0.5)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Carve', [('sculptDepth', -0.88), ('sculpt', -0.78), ('sculptRes', 0.64), ('cutoff', -0.25)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.25), ('weight', 0.55)]),
        ('Space', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'rectifier-octave-growl.json': [
        ('Rumble', [('cutoff', 0.8), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.4)]),
        ('Comb', [('filterMix', 0.6), ('filter2Cutoff', 0.65), ('filter2Res', 0.45)]),
        ('Drive', [('drive', 0.66), ('filterDrive', 0.54), ('warp', 0.68), ('asym', 0.48), ('growlLevel', -0.5)]),
        ('Cavity', [('tract', 0.86), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Snap', [('fEnvDecay', -0.65), ('fEnvCutoff', 0.6), ('ampDecay', -0.45)]),
        ('Sub', [('subLevel', 0.82), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'reese-stab.json': [
        ('Stab', [('cutoff', 0.78), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Warmth', [('drive', 0.58), ('filterDrive', 0.46), ('warp', 0.62), ('midGain', -0.52), ('sideGain', -0.44)]),
        ('Detune', [('beat', 0.8), ('aShape', 0.6)]),
        ('Vocal', [('tract', 0.82), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Decay', [('ampDecay', 0.72), ('fEnvDecay', 0.66), ('ampSustain', 0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.7), ('sideGain', 0.46)]),
    ],
    'resonant-pd-reese.json': [
        ('Open', [('cutoff', 0.74), ('filter2Cutoff', 0.55), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Reso', [('filterRes', 0.54), ('filterDrive', 0.48), ('aShape', 0.52)]),
        ('Coupling', [('coupling', 0.65, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('aShape', 0.45)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Warmth', [('drive', 0.68), ('warp', 0.7), ('filterDrive', 0.5), ('midGain', -0.32), ('sideGain', -0.24)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'retrig-phaser.json': [
        ('Open', [('cutoff', 0.72), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Phaser', [('sculpt', 0.85), ('sculptRes', 0.6), ('sculptDepth', -0.26), ('air', 0.42)]),
        ('Sweep', [('mod1Depth', 0.85), ('mod2Depth', 0.78), ('beat', 0.65)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Warmth', [('drive', 0.62), ('filterDrive', 0.48), ('warp', 0.64), ('midGain', -0.54), ('sideGain', -0.46)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.25), ('weight', 0.55)]),
        ('Space', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.52), ('chorusRate', 0.5)]),
        ('Width', [('width', 0.7), ('sideGain', 0.44)]),
    ],
    'rivet-gun.json': [
        ('Cutoff', [('cutoff', 0.8), ('air', 0.5, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Punch', [('cutoff', -0.36), ('punchAmt', 0.72), ('fEnvCutoff', 0.7), ('fEnvDecay', -0.7), ('ampDecay', -0.56)]),
        ('Drive', [('drive', 0.62), ('filterDrive', 0.48), ('warp', 0.64), ('midGain', -0.44), ('sideGain', -0.36)]),
        ('Decay', [('ampDecay', 0.68), ('fEnvDecay', 0.62), ('ampSustain', 0.35)]),
        ('Vocal', [('tract', 0.9), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.48), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.78), ('beat', 0.68), ('sideGain', 0.42)]),
    ],
    'scrapyard-jaw.json': [
        ('Neon', [('cutoff', 0.78), ('filter2Cutoff', 0.55), ('air', 0.62, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Octave', [('oscBalance', 0.65), ('bShape', 0.5), ('beat', 0.55)]),
        ('Pluck', [('fEnvDecay', -0.68), ('fEnvCutoff', 0.55), ('ampDecay', -0.48)]),
        ('Warmth', [('drive', 0.84), ('warp', 0.86), ('filterDrive', 0.7), ('cutoff', 0.32), ('midGain', -0.36)]),
        ('Vocal', [('tract', 0.82), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.5)]),
        ('Width', [('width', 0.7), ('sideGain', 0.46)]),
    ],
    'seven-saw-wall.json': [
        ('Wall', [('cutoff', 0.76), ('air', 0.62, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Detune', [('beat', 0.8), ('spread', 0.65), ('aShape', 0.52), ('midGain', -0.18)]),
        ('Warmth', [('drive', 0.62), ('filterDrive', 0.48), ('warp', 0.64), ('midGain', -0.4), ('sideGain', -0.32)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Pluck', [('cutoff', -0.36), ('fEnvDecay', -0.72), ('fEnvCutoff', 0.72), ('fEnvSustain', -0.58), ('ampDecay', -0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.5), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.68), ('sideGain', 0.46)]),
    ],
    'shear-pin.json': [
        ('Warm', [('cutoff', 0.8), ('aShape', 0.74), ('bShape', 0.62), ('air', 0.68, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.45)]),
        ('Drive', [('drive', 0.58, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('filterDrive', 0.5), ('warp', 0.6), ('growlLevel', -0.36)]),
        ('Pluck', [('cutoff', -0.54), ('fEnvDecay', -0.78), ('fEnvCutoff', 0.8), ('ampDecay', -0.68), ('ampSustain', -0.56)]),
        ('Vocal', [('tract', 0.9), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Glide', [('glide', 0.75), ('mod1Depth', 0.82), ('beat', 0.68)]),
        ('Sub', [('subLevel', 0.82), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.48), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.78), ('sideGain', 0.44)]),
    ],
    'soft-bounce-neuro-reese.json': [
        ('Open', [('cutoff', 0.74), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Bounce', [('drive', 0.66), ('warp', 0.68), ('filterDrive', 0.52), ('growlLevel', -0.44)]),
        ('Notch', [('filter2Cutoff', -0.85), ('filter2Res', 0.7), ('filterMix', 0.78), ('cutoff', -0.32)]),
        ('Cavity', [('tract', 0.86), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Motion', [('mod1Depth', 0.85), ('beat', 0.76)]),
        ('Sub', [('subLevel', 0.72), ('subWarmth', 0.78), ('growlLevel', -0.22), ('weight', 0.52)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.46)]),
    ],
    'speaker-ready-reese.json': [
        ('Open', [('cutoff', 0.74), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Warmth', [('drive', 0.58, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('filterDrive', 0.48), ('warp', 0.58), ('growlLevel', -0.32)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('tractQ', 0.48)]),
        ('Churn', [('beat', 0.8), ('mod1Depth', 0.8), ('reeseCross', 0.5)]),
        ('Pluck', [('cutoff', -0.38), ('fEnvDecay', -0.72), ('fEnvCutoff', 0.72), ('fEnvSustain', -0.58)]),
        ('Sub', [('subLevel', 0.72), ('subWarmth', 0.78), ('growlLevel', -0.22), ('weight', 0.52)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.72), ('sideGain', 0.46)]),
    ],
    'speaking-pipe.json': [
        ('Mellow', [('cutoff', -0.68), ('morphY', -0.58), ('weight', 0.65)]),
        ('Pipe', [('tractShift', 0.72), ('tractQ', 0.54)]),
        ('Vowel', [('morphX', 0.85), ('fEnvTract', 0.52)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Breath', [('unvoiced', 0.68), ('mod1Depth', 0.8), ('beat', 0.62)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'squelch-ladder.json': [
        ('Cutoff', [('cutoff', 0.8), ('air', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Reso', [('filterRes', 0.66), ('filterDrive', 0.5), ('cutoff', -0.18), ('growlLevel', -0.36)]),
        ('Pluck', [('cutoff', -0.38), ('fEnvDecay', -0.74), ('fEnvCutoff', 0.72), ('fEnvSustain', -0.58), ('ampDecay', -0.55)]),
        ('Warmth', [('drive', 0.64), ('warp', 0.68), ('filterDrive', 0.48), ('midGain', -0.46), ('sideGain', -0.36)]),
        ('Vocal', [('tract', 0.85), ('morphX', 0.7), ('tractQ', 0.52)]),
        ('Sub', [('subLevel', 0.85), ('subWarmth', 0.8), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.48), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.78), ('beat', 0.62), ('sideGain', 0.42)]),
    ],
    'stair-climb.json': [
        ('Bloom', [('cutoff', 0.7, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('morphY', 0.65), ('air', 0.92, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('aShape', 0.6, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Fifth', [('oscBalance', 0.62), ('bShape', 0.52), ('beat', 0.55)]),
        ('Vowel', [('morphX', 0.9), ('tractShift', 0.7), ('tractQ', 0.62), ('morphY', 0.4)]),
        ('Swell', [('mod1Depth', 0.9), ('beat', 0.78), ('morphY', 0.58), ('cutoff', 0.42)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Space', [('chorus', 0.92), ('width', 0.48), ('sideGain', 0.54), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.68), ('sideGain', 0.46)]),
    ],
    'static-maw.json': [
        ('Bloom', [('cutoff', 0.76), ('air', 0.62, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Chorus', [('chorus', 0.78), ('chorusRate', 0.55), ('width', 0.45)]),
        ('Vocal', [('tract', 0.88), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Pluck', [('fEnvAttack', -0.65), ('fEnvDecay', -0.65), ('fEnvCutoff', 0.56)]),
        ('Hyper', [('aShape', 0.72), ('beat', 0.74)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Width', [('width', 0.68), ('sideGain', 0.48)]),
    ],
    'sub-808-hammer.json': [
        ('Hammer', [('cutoff', 0.8), ('aShape', 0.78), ('bShape', 0.68), ('drive', 0.45), ('growlLevel', -0.22)]),
        ('Drive', [('drive', 0.66), ('asym', 0.58), ('filterDrive', 0.54), ('warp', 0.62), ('growlLevel', -0.5)]),
        ('Punch', [('punchAmt', 0.85), ('punchMs', 0.68), ('fEnvCutoff', 0.8), ('cutoff', -0.5), ('ampDecay', -0.5)]),
        ('Decay', [('ampDecay', 0.72), ('ampSustain', 0.58)]),
        ('Vocal', [('tract', 0.95), ('morphX', 0.92), ('tractShift', 0.82), ('cutoff', 0.58), ('aShape', 0.65)]),
        ('Sub', [('subLevel', 0.76), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.22)]),
        ('Chorus', [('chorus', 0.84), ('width', 0.72)]),
        ('Glide', [('glide', 0.78), ('beat', 0.68), ('width', 0.55)]),
    ],
    'throat-formant-post.json': [
        ('Open', [('cutoff', 0.72), ('morphY', 0.56), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vowel', [('morphX', 0.9), ('tractShift', 0.7), ('tractQ', 0.62), ('morphY', 0.4)]),
        ('Throat', [('tractShift', -0.9), ('tractQ', 0.72), ('cutoff', -0.28)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Breath', [('unvoiced', 0.68), ('mod1Depth', 0.78), ('beat', 0.62)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'throat-wobble.json': [
        ('Open', [('cutoff', 0.72), ('morphY', 0.56), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vowel', [('morphX', 0.9), ('tractShift', 0.7), ('tractQ', 0.62), ('morphY', 0.4)]),
        ('Tide', [('mod1Depth', 0.85), ('mod2Depth', 0.78), ('beat', 0.68)]),
        ('Size', [('tractShift', -0.68), ('tract', 0.5)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Space', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.52), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.7), ('sideGain', 0.46)]),
    ],
    'twin-filament.json': [
        ('Glow', [('cutoff', 0.78), ('aShape', 0.72), ('bShape', 0.62), ('air', 0.74, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.45)]),
        ('Filament', [('coupling', 0.66, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('aShape', 0.56)]),
        ('Vocal', [('tract', 0.88), ('morphX', 0.88), ('tractShift', -0.65), ('tractQ', 0.62)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Drift', [('beat', 0.78), ('mod1Depth', 0.82)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Space', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.52), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.7), ('sideGain', 0.46)]),
    ],
    'two-saw-roller.json': [
        ('Cutoff', [('cutoff', 0.76), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Bite', [('filterRes', 0.55), ('filterDrive', 0.56), ('drive', 0.52, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', -0.34)]),
        ('Pluck', [('fEnvDecay', -0.65), ('fEnvCutoff', 0.62), ('ampDecay', -0.45)]),
        ('Vocal', [('tract', 0.85), ('morphX', 0.72), ('tractQ', 0.52)]),
        ('Detune', [('beat', 0.82), ('reeseCross', 0.55)]),
        ('Sub', [('subLevel', 0.85), ('subWarmth', 0.78), ('cutoff', -0.25), ('weight', 0.55)]),
        ('Chorus', [('chorus', 0.82), ('chorusRate', 0.35)]),
        ('Width', [('width', 0.74), ('sideGain', 0.44)]),
    ],
    'vowel-pump.json': [
        ('Reed', [('cutoff', 0.72), ('morphY', 0.56), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vowel', [('morphX', 0.9), ('tractShift', 0.7), ('filter2Cutoff', 0.65), ('tractQ', 0.6)]),
        ('Breath', [('unvoiced', 0.72), ('filterMix', 0.52)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Size', [('tractShift', -0.68), ('fEnvTract', 0.5)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'vowel-slap.json': [
        ('Slap', [('cutoff', 0.8), ('morphY', 0.68), ('bShape', 0.62), ('air', 0.74, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vowel', [('morphX', 0.9), ('tractShift', 0.72), ('tractQ', 0.64), ('morphY', 0.45)]),
        ('Throat', [('tractShift', -0.78), ('fEnvTract', 0.56), ('tractQ', 0.48)]),
        ('Warmth', [('drive', 0.58), ('filterDrive', 0.48), ('warp', 0.6), ('asym', 0.42), ('growlLevel', -0.6)]),
        ('Decay', [('ampDecay', 0.72), ('fEnvDecay', 0.66), ('ampSustain', 0.52)]),
        ('Sub', [('subLevel', 0.9), ('subWarmth', 0.85), ('weight', 0.68), ('cutoff', -0.34)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.44), ('sideGain', 0.46), ('chorusRate', 0.48)]),
        ('Width', [('width', 0.72), ('sideGain', 0.44)]),
    ],
    'warm-analog-sub.json': [
        ('Warmth', [('subWarmth', 0.8), ('subSplit', 0.5, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Body', [('growlLevel', 0.88), ('cutoff', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.14)]),
        ('Drive', [('drive', 0.64, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.78), ('subLevel', -0.12)]),
        ('Tape', [('asym', 0.65), ('filterDrive', 0.56), ('growlLevel', 0.65), ('subLevel', -0.1)]),
        ('Snap', [('fEnvCutoff', 0.62), ('fEnvDecay', -0.58), ('growlLevel', 0.68), ('subLevel', -0.1)]),
        ('Vocal', [('tract', 0.8), ('morphX', 0.72), ('growlLevel', 0.75), ('subLevel', -0.12)]),
        ('Floor', [('subLevel', 0.38), ('subWarmth', 0.62), ('cutoff', -0.3)]),
        ('Halo', [('chorus', 0.8), ('width', 0.68), ('growlLevel', 0.76), ('air', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.12)]),
    ],
    'west-coast-reese.json': [
        ('Cutoff', [('cutoff', 0.8), ('air', 0.5, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Rubber', [('filterRes', 0.68), ('cutoff', 0.34), ('fEnvCutoff', 0.66), ('fEnvDecay', -0.55), ('growlLevel', -0.34)]),
        ('Pulse', [('aShape', 0.75), ('oscBalance', -0.35)]),
        ('Warmth', [('drive', 0.86), ('warp', 0.88), ('filterDrive', 0.74), ('cutoff', 0.34), ('midGain', -0.38)]),
        ('Vocal', [('tract', 0.85), ('morphX', 0.72), ('tractQ', 0.5)]),
        ('Sub', [('subLevel', 0.82), ('subWarmth', 0.78), ('weight', 0.55), ('cutoff', -0.24)]),
        ('Chorus', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.48), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.78), ('beat', 0.68), ('sideGain', 0.42)]),
    ],
    'yawn-gate.json': [
        ('Bloom', [('cutoff', 0.72, [[0.0, 0.0, 0.5, 'line'], [1.0, 1.0, 0.0, 'line']]), ('morphY', 0.68), ('air', 0.92, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('bShape', 0.64, [[0.0, 0.0, 0.0, 'line'], [0.4, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vowel', [('morphX', 0.85), ('tractQ', 0.55)]),
        ('Cavern', [('tractShift', 0.72), ('tract', 0.55)]),
        ('Swell', [('fEnvAttack', 0.68), ('morphY', 0.65), ('cutoff', 0.45), ('beat', 0.76)]),
        ('Warmth', [('drive', 0.64), ('filterDrive', 0.52), ('warp', 0.66), ('asym', 0.48), ('growlLevel', -0.52)]),
        ('Sub', [('subLevel', 0.84), ('subWarmth', 0.78), ('cutoff', -0.26), ('weight', 0.55)]),
        ('Space', [('chorus', 0.92), ('width', 0.46), ('sideGain', 0.52), ('chorusRate', 0.46)]),
        ('Width', [('width', 0.7), ('sideGain', 0.46)]),
    ],
}

DRIFT = {}

def own_routes(preset):
    """The preset's own routes: not the macros', nor those of a silent Modulator 6 (the Drift macro's)."""
    return [
        e for e in preset["modMatrix"]
        if not e["source"].startswith("Macro ") and not (e["source"] == "Mod 6" and preset["mod6Depth"] == 0)
    ]


def _make_route(source, entry, drawn, drawn_via):
    dest = entry[0]
    amount = entry[1]
    mcurve = entry[2] if len(entry) > 2 else None
    via = entry[3] if len(entry) > 3 else None
    r = {"source": source, "dest": dest, "amount": amount}
    if mcurve is not None:
        r["map"] = mcurve
    elif (source, dest) in drawn:
        r["map"] = drawn[(source, dest)]
    if via is not None:
        r["via"] = via
    elif (source, dest) in drawn_via:
        r["via"] = drawn_via[(source, dest)]
    return r


def macro_routes(name, preset=None):
    """The routes the design adds to a preset: its Modulator 6 drift, then each macro's."""
    drawn = {(e["source"], e["dest"]): e["map"] for e in (preset or {}).get("modMatrix", []) if "map" in e}
    drawn_via = {(e["source"], e["dest"]): e["via"] for e in (preset or {}).get("modMatrix", []) if "via" in e}
    routes = [_make_route("Mod 6", (dest, amount), drawn, drawn_via) for dest, amount in DRIFT.get(name, [])]
    for k, (_, entries) in enumerate(MACROS[name], start=1):
        routes += [_make_route(f"Macro {k}", entry, drawn, drawn_via) for entry in entries]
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
