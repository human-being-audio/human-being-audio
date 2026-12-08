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
        ('Bite', [('reach', 0.68, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Snarl', [('drive', 0.78, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filterDrive', 0.72, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('asym', 0.65), ('reeseCross', 0.58)]),
        ('Squelch', [('filterRes', 0.34), ('filter2Cutoff', -0.78), ('filter2Res', 0.55), ('reach', -0.45, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vowel', [('tract', 0.66), ('morph', 0.58)]),
        ('Snap', [('punchAmt', 0.75), ('punchMs', 0.62), ('ampDecay', -0.5), ('drive', 0.52), ('crossFm', 0.46, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Liquid', [('sculpt', 0.62), ('sculptDepth', 0.42), ('sculptRes', 0.32)]),
        ('Decay', [('ampDecay', 0.58), ('ampSustain', 0.42)]),
        ('Width', [('width', 0.5), ('sideGain', 0.52)]),
    ],
    'analog-glide-roller.json': [
        ('Edge', [('reach', 0.62, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('aShape', 0.38)]),
        ('Heat', [('drive', 0.78), ('filterDrive', 0.72), ('warp', 0.58), ('asym', 0.58), ('crossFm', 0.36, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Mouth', [('tract', 0.54), ('morph', 0.55), ('tractShift', -0.42)]),
        ('Wobble', [('mod1Depth', 0.34), ('mod2Depth', 0.42), ('beat', 0.65)]),
        ('Notch', [('filter2Cutoff', -0.82), ('filter2Res', 0.36), ('filterMix', 0.46), ('sculpt', -0.72), ('sculptDepth', -0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Phaser', [('sculpt', 0.6), ('sculptRes', 0.34), ('sculptDepth', -0.4)]),
        ('Body', [('subLevel', 0.38), ('subWarmth', 0.64), ('growlLevel', -0.1)]),
        ('Wide', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'ballast.json': [
        ('Warmth', [('subWarmth', 0.64), ('subSplit', 0.45, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Growl', [('growlLevel', 0.72), ('reach', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.14)]),
        ('Drive', [('drive', 0.74), ('growlLevel', 0.52), ('subLevel', -0.1)]),
        ('Throat', [('tract', 0.72), ('morph', 0.65), ('growlLevel', 0.52), ('subLevel', -0.1)]),
        ('Drift', [('mod6Depth', 1.0), ('growlLevel', 0.56), ('subLevel', -0.1)]),
        ('Bond', [('coupling', 0.64), ('reeseCross', 0.55), ('growlLevel', 0.54), ('subLevel', -0.1)]),
        ('Weight', [('subWarmth', 0.55), ('subLevel', 0.24), ('growlLevel', -0.22)]),
        ('Halo', [('width', 0.55), ('sideGain', 0.62), ('growlLevel', 0.58), ('air', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.12)]),
    ],
    'braided-cable.json': [
        ('Open', [('reach', 0.65, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.35)]),
        ('Braid', [('crossFm', 0.55, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('coupling', 0.42), ('fbAmount', 0.45)]),
        ('Drive', [('drive', 0.68), ('filterDrive', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Twist', [('mod3Depth', 0.35), ('mod2Depth', 0.45), ('beat', 0.58)]),
        ('Notch', [('filter2Cutoff', -0.85), ('filter2Res', 0.32), ('filterMix', -0.58), ('reach', -0.52)]),
        ('Disperse', [('sculpt', -0.8), ('sculptDepth', -1.0, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('sculptRes', 0.38), ('aPm', 0.48), ('bPm', -0.48)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.65), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.4), ('sideGain', 0.48), ('spread', 0.52)]),
    ],
    'bristol-chest-reese.json': [
        ('Open', [('reach', 0.68, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.35)]),
        ('Growl', [('drive', 0.78), ('filterDrive', 0.72), ('warp', 0.56), ('reeseCross', 0.56), ('crossFm', 0.34, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Notch', [('filter2Cutoff', -0.85), ('filter2Res', 0.38), ('filterMix', 0.52), ('sculpt', -0.75), ('sculptDepth', -0.55)]),
        ('Throat', [('tract', 0.58), ('morph', 0.55), ('tractShift', -0.3)]),
        ('Churn', [('beat', 0.62), ('mod1Depth', 0.35), ('mod2Depth', 0.42, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Air', [('air', 0.72), ('weight', -0.58), ('sculpt', -0.72), ('sculptDepth', 0.78)]),
        ('Chest', [('subLevel', 0.36), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.48), ('sideGain', 0.45), ('spread', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
    ],
    'cellar-draft.json': [
        ('Open', [('reach', 0.72, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('weight', -0.35)]),
        ('Draft', [('unvoiced', 0.52), ('tract', 0.48), ('morph', 0.55)]),
        ('Grit', [('drive', 0.8), ('filterDrive', 0.72), ('warp', 0.62), ('asym', 0.58), ('crossFm', 0.36, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Hollow', [('filter2Cutoff', -0.78), ('filter2Res', 0.52), ('filterMix', 0.6), ('sculpt', -0.68)]),
        ('Churn', [('beat', 0.72), ('mod2Depth', 0.42), ('mod3Depth', 0.45)]),
        ('Phaser', [('sculptDepth', -0.45), ('sculptRes', 0.42), ('sculpt', 0.48)]),
        ('Sub', [('subLevel', 0.36), ('subWarmth', 0.6), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.38), ('sideGain', 0.48), ('spread', 0.55)]),
    ],
    'chrome-rasp.json': [
        ('Shine', [('weight', -0.9), ('air', 0.56), ('aShape', 0.32)]),
        ('Fold', [('drive', 0.72, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.45, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Mouth', [('tract', 0.65), ('morph', -0.58), ('unvoiced', 0.38, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Chatter', [('mod2Depth', -0.48), ('mod3Depth', 0.52), ('mod4Depth', 0.48)]),
        ('Rasp', [('crossFm', 0.55, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('fbAmount', 0.48)]),
        ('Notch', [('sculpt', -0.82), ('sculptDepth', -0.32), ('sculptRes', 0.38), ('sculptSpread', -0.55), ('weight', 0.42, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Sub', [('subLevel', 0.42), ('subWarmth', 0.68), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.45), ('sideGain', 0.42)]),
    ],
    'clockwork.json': [
        ('Bite', [('reach', 0.62, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.5, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('bShape', 0.36)]),
        ('Fold', [('drive', 0.68), ('reeseCross', 0.46)]),
        ('Talk', [('tract', 0.56), ('morph', 0.58), ('tractShift', -0.45)]),
        ('Tick', [('mod1Depth', 0.34), ('mod3Depth', 0.36), ('beat', 0.62)]),
        ('Clang', [('crossFm', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('fbAmount', 0.48)]),
        ('Comb', [('filter2Cutoff', -0.82), ('filter2Res', 0.44), ('filterMix', -0.58), ('reach', -0.48)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.36), ('sideGain', 0.68), ('xover', -0.6), ('spread', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
    ],
    'coil-spit.json': [
        ('Spit', [('reach', 0.62, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Crossfm', [('crossFm', 0.42, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('coupling', 0.36), ('fbAmount', 0.48)]),
        ('Fold', [('drive', 0.68), ('filterDrive', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Laser', [('sculpt', 0.65), ('sculptDepth', 1.0, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('sculptRes', 0.25)]),
        ('Coil', [('mod1Depth', 0.35), ('mod2Depth', 0.45), ('beat', 0.68)]),
        ('Notch', [('filter2Cutoff', -0.85), ('filter2Res', 0.34), ('filterMix', 0.44), ('reach', -0.55), ('sculpt', -0.65)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.64), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.44), ('sideGain', 0.48)]),
    ],
    'comb-chisel.json': [
        ('Edge', [('reach', 0.65, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.46, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('coupling', 0.36)]),
        ('Crush', [('drive', 0.68), ('squash', 0.54, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Comb', [('filter2Cutoff', -0.82), ('filter2Res', 0.38), ('filterMix', -0.58), ('sculpt', -0.75), ('sculptRes', 0.36)]),
        ('Tangle', [('crossFm', 0.48, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('fbAmount', 0.48)]),
        ('Snap', [('punchAmt', 0.75), ('punchMs', 0.62), ('ampDecay', -0.48), ('reach', -0.55), ('drive', 0.5)]),
        ('Vowel', [('tract', 0.62), ('morph', -0.58)]),
        ('Decay', [('ampDecay', 0.6), ('ampSustain', 0.4)]),
        ('Width', [('sideGain', 0.5), ('width', 0.4)]),
    ],
    'coupled-reese.json': [
        ('Reach', [('reach', 0.45), ('air', 0.85), ('weight', -0.55), ('aShape', 0.55), ('bShape', 0.55)]),
        ('Growl', [('drive', 0.8)]),
        ('Talk', [('morph', -0.8), ('tractShift', 0.3333)]),
        ('Motion', [('mod1Depth', 0.5), ('mod2Depth', 0.5)]),
        ('Coupling', [('coupling', 0.6)]),
        ('Sculpt', [('sculpt', -0.82), ('sculptDepth', 0.9), ('sculptRes', 0.48), ('sculptSpread', -0.6), ('reach', -0.85)]),
        ('Sub', [('subLevel', 0.6), ('subWarmth', 0.8)]),
        ('Width', [('width', 0.36), ('sideGain', 0.62), ('xover', -0.55)]),
    ],
    'dark-techstep-roller.json': [
        ('Open', [('filter2Cutoff', 0.8, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('reach', 0.65), ('air', 0.72), ('weight', -0.45, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Snarl', [('drive', 0.68), ('filterDrive', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('crossFm', 0.42)]),
        ('Notch', [('reach', -0.65), ('filterRes', 0.36)]),
        ('Talk', [('tract', 0.58), ('morph', -0.6), ('tractShift', -0.35)]),
        ('Roll', [('beat', 0.65), ('mod1Depth', 0.32), ('mod2Depth', 0.45)]),
        ('Phaser', [('sculpt', -0.82), ('sculptRes', 0.38), ('sculptDepth', -0.48), ('sculptSpread', -0.55)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.64), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.45), ('sideGain', 0.46), ('spread', 0.55)]),
    ],
    'digital-wrap-cyber-vowel.json': [
        ('Cyber', [('reach', 0.58, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('bShape', 0.34)]),
        ('Wrap', [('drive', 0.68), ('crossFm', 0.48, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Blaster', [('morph', 0.6), ('tractShift', -0.48), ('tractQ', 0.34)]),
        ('Breath', [('unvoiced', 0.55), ('reeseCross', 0.42)]),
        ('Glitch', [('mod1Depth', 0.3), ('mod2Depth', 0.45), ('beat', 0.65)]),
        ('Notch', [('filter2Cutoff', -0.85), ('filter2Res', 0.38), ('reach', -0.68), ('sculpt', -0.75), ('sculptDepth', -0.55)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.64), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.4), ('sideGain', 0.48)]),
    ],
    'donk-punch.json': [
        ('Donk', [('crossFm', 0.38, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reach', 0.65, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Fold', [('drive', 0.82, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('warp', 0.68, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('asym', 0.65), ('filterDrive', 0.72), ('reeseCross', 0.55)]),
        ('Hollow', [('filter2Cutoff', -0.78), ('filter2Res', 0.48), ('filterMix', 0.54), ('reach', -0.55), ('sculpt', -0.68)]),
        ('Vowel', [('tract', 0.66), ('morph', 0.58), ('tractShift', -0.42)]),
        ('Punch', [('punchAmt', 0.72), ('punchMs', 0.6), ('ampDecay', -0.46), ('coupling', 0.22), ('reach', 0.58), ('drive', 0.5)]),
        ('Ring', [('fbAmount', 0.72), ('reeseCross', 0.55)]),
        ('Decay', [('ampDecay', 0.62), ('ampSustain', 0.44)]),
        ('Width', [('width', 0.54), ('sideGain', 0.55)]),
    ],
    'estuary.json': [
        ('Bloom', [('reach', 0.62, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('bShape', 0.45)]),
        ('Warmth', [('drive', 0.68), ('reeseCross', 0.45), ('filterDrive', 0.42)]),
        ('Choir', [('tract', 0.56), ('morph', 0.58), ('filterMix', 0.4)]),
        ('Tide', [('mod1Depth', 0.4), ('mod3Depth', 0.45), ('beat', 0.58)]),
        ('Shimmer', [('sculpt', -0.8), ('sculptRes', 0.46), ('unvoiced', 0.76), ('air', 0.48), ('tractShift', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Phase', [('aPm', 0.45), ('bPm', -0.45), ('coupling', 0.55)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Space', [('sideGain', 0.55), ('xover', -0.52), ('spread', 0.42)]),
    ],
    'floor-weight.json': [
        ('Glow', [('subWarmth', 0.46), ('reach', 0.58, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.42), ('subLevel', -0.1)]),
        ('Heat', [('drive', 0.64), ('warp', 0.46), ('growlLevel', 0.52), ('subLevel', -0.12)]),
        ('Punch', [('punchAmt', 0.75), ('punchMs', 0.6), ('filterDrive', 0.68), ('growlLevel', 0.52), ('subLevel', -0.1)]),
        ('Drift', [('mod6Depth', 1.0), ('growlLevel', 0.52), ('subLevel', -0.1)]),
        ('Growl', [('growlLevel', 0.66), ('reeseCross', 0.52), ('subLevel', -0.14)]),
        ('Mouth', [('tract', 0.72), ('morph', 0.6), ('growlLevel', 0.5), ('subLevel', -0.1)]),
        ('Floor', [('subLevel', 0.22), ('subWarmth', 0.42), ('growlLevel', -0.28)]),
        ('Air', [('width', 0.58), ('sideGain', 0.62), ('air', 0.64, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.56), ('subLevel', -0.12)]),
    ],
    'free-choir-reese.json': [
        ('Bright', [('reach', 0.58, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('bShape', 0.34)]),
        ('Heat', [('drive', 0.8), ('warp', 0.62), ('asym', 0.62), ('reeseCross', 0.56), ('crossFm', 0.38, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Choir', [('morph', 0.62), ('tractQ', 0.36), ('filterMix', 0.4)]),
        ('Breath', [('unvoiced', 0.55), ('tractShift', 0.42)]),
        ('Swell', [('mod1Depth', 0.32), ('beat', 0.65), ('mod2Depth', 0.38)]),
        ('Phaser', [('sculpt', -0.82), ('sculptRes', 0.44), ('sculptDepth', -1.0), ('sculptSpread', -0.52)]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('sideGain', 0.52), ('width', 0.3), ('spread', 0.42)]),
    ],
    'gear-train.json': [
        ('Bright', [('filter2Cutoff', 0.62, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Fold', [('drive', 0.68), ('filterDrive', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Squeal', [('tractShift', 0.48), ('tractQ', 0.36), ('unvoiced', 0.4, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Gears', [('mod1Depth', 0.34), ('mod3Depth', 0.34), ('mod4Depth', 0.45)]),
        ('Rasp', [('crossFm', 0.54, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('fbAmount', 0.48)]),
        ('Carve', [('sculpt', -0.82), ('sculptDepth', -0.52), ('sculptRes', 0.4), ('sculptSpread', -0.55), ('reach', -0.45)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'gossip-box.json': [
        ('Focus', [('tractQ', 0.34), ('reach', 0.58, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.5, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Fold', [('drive', 0.78), ('filterDrive', 0.72), ('warp', 0.58), ('asym', 0.6), ('crossFm', 0.38, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Chatter', [('morph', 0.58), ('tractShift', -0.45), ('unvoiced', 0.45, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Yap', [('mod1Depth', 0.28), ('mod2Depth', 0.42), ('beat', 0.65)]),
        ('Peak', [('filter2Cutoff', -0.62), ('filter2Res', 0.38)]),
        ('Cross', [('crossFm', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.48)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'grinder.json': [
        ('Teeth', [('reach', 0.82, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.74), ('aShape', 0.38), ('bShape', 0.42), ('weight', -0.4)]),
        ('Grind', [('drive', 0.76), ('filterDrive', 0.72), ('asym', 0.64), ('coupling', 0.52), ('fbAmount', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Ring', [('crossFm', -0.64), ('bRatio', 0.72, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('unvoiced', 0.48), ('coupling', 0.42)]),
        ('Jaw', [('tract', 0.52), ('morph', 0.6), ('tractShift', -0.35)]),
        ('Chew', [('mod1Depth', 0.32), ('beat', 0.68), ('mod3Depth', 0.45)]),
        ('Comb', [('filter2Cutoff', -0.82), ('filter2Res', 0.48), ('filterMix', 0.44), ('sculpt', -0.75), ('sculptDepth', -0.48)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.6), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'hollow-ladder.json': [
        ('Open', [('reach', 0.65, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Ladder', [('filterRes', 0.48, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('filterDrive', 0.55), ('drive', 0.38)]),
        ('Hollow', [('sculpt', -0.58), ('sculptDepth', -0.32), ('sculptRes', 0.36)]),
        ('Phase', [('filter2Cutoff', -0.85), ('filter2Res', 0.32), ('sculpt', -0.75), ('aPm', 0.52), ('bPm', -0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Pulse', [('bShape', 0.62), ('reeseCross', 0.45), ('fbAmount', 0.48)]),
        ('Churn', [('beat', 0.68), ('mod1Depth', 0.36), ('mod2Depth', 0.45)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'iron-clip.json': [
        ('Open', [('filter2Cutoff', 0.75), ('reach', 0.38, [[0.0, 0.0, 0.0, 'line'], [0.35, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.72, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Clip', [('drive', 0.65), ('filterDrive', 0.55, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.36)]),
        ('Band', [('reach', 0.65), ('filterRes', 0.45, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Throat', [('tract', 0.62), ('morph', 0.55), ('tractShift', -0.35)]),
        ('Churn', [('beat', 0.68), ('mod1Depth', 0.38), ('mod2Depth', 0.45)]),
        ('Carve', [('sculpt', -0.82), ('sculptDepth', -0.58), ('sculptRes', 0.45), ('sculptSpread', -0.52), ('reach', -0.45)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.6), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'liquid-phaser-roller.json': [
        ('Open', [('reach', 0.82, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.78), ('weight', -0.52), ('aShape', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Warmth', [('drive', 0.8), ('filterDrive', 0.74), ('warp', 0.64), ('asym', 0.58), ('reeseCross', 0.54, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Phaser', [('sculpt', 0.62), ('sculptRes', 0.3), ('filter2Cutoff', -0.55)]),
        ('Vowel', [('tract', 0.58), ('morph', 0.55), ('tractShift', -0.35)]),
        ('Flow', [('mod1Depth', 0.38), ('mod2Depth', 0.42), ('beat', 0.62)]),
        ('Bond', [('coupling', 0.58), ('reeseCross', 0.48)]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.64), ('growlLevel', -0.1)]),
        ('Width', [('sideGain', 0.52), ('width', 0.3), ('spread', 0.5)]),
    ],
    'liquid-velvet-roller.json': [
        ('Velvet', [('reach', 0.82, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.78), ('weight', -0.55), ('bShape', 0.45, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Heat', [('drive', 0.8), ('filterDrive', 0.74), ('warp', 0.64), ('asym', 0.58), ('crossFm', 0.36, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Glow', [('filter2Cutoff', 0.62), ('filter2Res', 0.42), ('tract', 0.45)]),
        ('Swirl', [('beat', 0.72), ('mod1Depth', 0.38), ('mod2Depth', 0.45)]),
        ('Bond', [('coupling', 0.52), ('reeseCross', 0.52)]),
        ('Gloss', [('sculptDepth', 0.55), ('sculpt', 0.52), ('sculptRes', 0.38)]),
        ('Sub', [('subLevel', 0.36), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Wide', [('sideGain', 0.52), ('width', 0.32), ('spread', 0.52)]),
    ],
    'long-slide.json': [
        ('Warmth', [('subWarmth', 0.54), ('reach', 0.56, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.4), ('subLevel', -0.1)]),
        ('Fuzz', [('asym', 0.65), ('drive', 0.62), ('growlLevel', 0.56), ('subLevel', -0.12)]),
        ('Rasp', [('fbAmount', 0.62), ('crossFm', 0.48, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.56), ('subLevel', -0.12)]),
        ('Drift', [('mod6Depth', 1.0), ('growlLevel', 0.58), ('subLevel', -0.12)]),
        ('Tangle', [('aPm', 0.52), ('bPm', -0.52), ('growlLevel', 0.54), ('subLevel', -0.1)]),
        ('Growl', [('growlLevel', 0.68), ('filterDrive', 0.52), ('subLevel', -0.14)]),
        ('Weight', [('subLevel', 0.24), ('subWarmth', 0.5), ('growlLevel', -0.26)]),
        ('Halo', [('width', 0.52), ('sideGain', 0.62), ('air', 0.62, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.56), ('subLevel', -0.12)]),
    ],
    'low-drift.json': [
        ('Glow', [('subWarmth', 0.56), ('reach', 0.58, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.4), ('subLevel', -0.1)]),
        ('Grit', [('drive', 0.68), ('warp', 0.48), ('growlLevel', 0.52), ('subLevel', -0.12)]),
        ('Mouth', [('tract', 0.7), ('morph', 0.58), ('growlLevel', 0.48), ('subLevel', -0.1)]),
        ('Drift', [('mod4Depth', 0.42), ('beat', 0.68), ('growlLevel', 0.46), ('subLevel', -0.1)]),
        ('Bond', [('coupling', 0.58), ('reeseCross', 0.55), ('growlLevel', 0.48), ('subLevel', -0.1)]),
        ('Growl', [('growlLevel', 0.62), ('filterDrive', 0.52), ('subLevel', -0.14)]),
        ('Weight', [('subLevel', 0.26), ('subWarmth', 0.52), ('growlLevel', -0.32)]),
        ('Halo', [('width', 0.44), ('sideGain', 0.62), ('air', 0.64, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.52), ('subLevel', -0.12)]),
    ],
    'metal-comb-neuro.json': [
        ('Chrome', [('reach', 0.55, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.45, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('aShape', 0.3)]),
        ('Comb', [('filter2Cutoff', -0.68), ('filter2Res', 0.32, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('sculpt', 0.55)]),
        ('Fold', [('drive', 0.68), ('warp', 0.36, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Blast', [('morph', 0.58), ('tractShift', 0.45), ('unvoiced', 0.38, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Clang', [('crossFm', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('fbAmount', 0.48)]),
        ('Split', [('filterMix', -0.58), ('mod1Depth', 0.34)]),
        ('Sub', [('subLevel', 0.42), ('subWarmth', 0.64), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.32), ('sideGain', 0.68), ('xover', -0.62), ('spread', 0.54, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
    ],
    'midnight-drift-roller.json': [
        ('Open', [('reach', 0.68, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Grit', [('drive', 0.68), ('crossFm', 0.45, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Stagger', [('filter2Cutoff', 0.65), ('filter2Res', 0.4), ('filterMix', 0.35)]),
        ('Breath', [('tract', 0.5), ('unvoiced', 0.45), ('morph', 0.52)]),
        ('Drift', [('mod1Depth', 0.36), ('mod2Depth', 0.4), ('beat', 0.5)]),
        ('Phaser', [('sculpt', 0.6), ('sculptRes', 0.4), ('sculptDepth', -0.4)]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('sideGain', 0.5), ('width', 0.3), ('spread', 0.52)]),
    ],
    'molten-cog.json': [
        ('Open', [('filter2Cutoff', 0.82, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('reach', 0.58), ('air', 0.74), ('weight', -0.42, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Molten', [('drive', 0.68), ('filterDrive', 0.55, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.38)]),
        ('Stagger', [('reach', 0.65), ('filterRes', 0.4, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Throat', [('tract', 0.52), ('morph', 0.58), ('tractShift', -0.35)]),
        ('Cog', [('mod1Depth', 0.34), ('mod2Depth', 0.42), ('beat', 0.68)]),
        ('Crossfm', [('crossFm', 0.58, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('aShape', 0.35)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.44), ('sideGain', 0.48)]),
    ],
    'mutter.json': [
        ('Open', [('reach', 0.65, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Grit', [('drive', 0.78), ('filterDrive', 0.72), ('warp', 0.6), ('asym', 0.62), ('crossFm', 0.42, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Mutter', [('morph', 0.58), ('tractShift', -0.45), ('tractQ', 0.36)]),
        ('Breath', [('unvoiced', 0.78), ('air', 0.62, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('tractShift', 0.58), ('reeseCross', 0.48)]),
        ('Triplet', [('mod2Depth', 0.32), ('mod1Depth', 0.38), ('beat', 0.65)]),
        ('Notch', [('filter2Cutoff', -0.85), ('filter2Res', 0.38), ('filterMix', 0.46), ('sculpt', -0.75), ('sculptDepth', -0.55)]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.44), ('sideGain', 0.48)]),
    ],
    'neuro-whip.json': [
        ('Whip', [('reach', 0.68, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('morph', 0.55)]),
        ('Drive', [('drive', 0.68), ('reeseCross', 0.42), ('filterDrive', 0.5, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Laser', [('sculpt', -0.8), ('sculptDepth', -1.0, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('sculptRes', 0.22), ('aPm', 0.5), ('bPm', -0.5), ('air', 0.45, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Notch', [('filter2Cutoff', -0.85), ('filter2Res', 0.32), ('filterMix', 0.44), ('reach', -0.52), ('sculpt', -0.65)]),
        ('Snap', [('punchAmt', 0.66), ('punchMs', 0.58), ('ampDecay', -0.5), ('unvoiced', 0.58), ('tractShift', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Cross', [('crossFm', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('beat', 0.65)]),
        ('Decay', [('ampDecay', 0.58), ('ampSustain', 0.45)]),
        ('Width', [('width', 0.32), ('sideGain', 0.68), ('xover', -0.62), ('spread', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
    ],
    'phase-comb-reese.json': [
        ('Edge', [('reach', 0.58, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('bShape', 0.38)]),
        ('Comb', [('filter2Cutoff', -0.85), ('filter2Res', 0.44), ('sculpt', -0.78), ('sculptRes', 0.38), ('sculptDepth', -1.0)]),
        ('Drive', [('drive', 0.68), ('filterDrive', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Metallic', [('crossFm', 0.55, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('fbAmount', 0.48)]),
        ('Sweep', [('mod1Depth', 0.35), ('mod2Depth', 0.48), ('beat', 0.62)]),
        ('Vowel', [('tract', 0.6), ('morph', 0.55), ('tractShift', 0.35)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.64), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'post-p1-acid-tract.json': [
        ('Acid', [('reach', 0.68, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filterRes', 0.28, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.5, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Squelch', [('drive', 0.76), ('filterDrive', 0.72), ('warp', 0.58), ('asym', 0.6), ('crossFm', 0.4, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Talk', [('tract', 0.45), ('morph', 0.58), ('tractShift', 0.4)]),
        ('Band', [('filter2Cutoff', -0.82), ('filter2Res', 0.5), ('filterMix', 0.48), ('reach', -0.5)]),
        ('Liquid', [('sculpt', 0.62), ('sculptDepth', 0.34), ('sculptRes', 0.3)]),
        ('Pulse', [('bShape', 0.62), ('reeseCross', 0.48)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.6), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.48), ('sideGain', 0.48)]),
    ],
    'ratchet-loop.json': [
        ('Open', [('reach', 0.62, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Drive', [('drive', 0.68), ('reeseCross', 0.42), ('filterDrive', 0.5, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Ratchet', [('mod1Depth', 0.28), ('mod2Depth', 0.42), ('beat', 0.65)]),
        ('Stagger', [('filter2Cutoff', -0.85), ('filter2Res', 0.4), ('filterMix', 0.46), ('reach', -0.52), ('sculpt', -0.62)]),
        ('Laser', [('sculpt', 0.62), ('sculptDepth', -0.95, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Talk', [('tract', 0.46), ('morph', 0.58), ('unvoiced', 0.42, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'rectifier-octave-growl.json': [
        ('Octave', [('reach', 0.8, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.72), ('aShape', 0.45), ('weight', -0.42, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Rectify', [('drive', 0.68), ('asym', 0.55, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.42)]),
        ('Peak', [('filter2Cutoff', 0.68), ('filter2Res', 0.36, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Boom', [('tract', 0.5), ('morph', 0.58), ('tractShift', -0.35)]),
        ('Motion', [('mod1Depth', 0.36), ('mod2Depth', 0.45), ('beat', 0.65)]),
        ('Sculpt', [('sculpt', -0.85), ('sculptDepth', -0.62), ('sculptRes', 0.44), ('reach', -0.72)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'reese-stab.json': [
        ('Stab', [('reach', 0.68, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filter2Cutoff', 0.55), ('air', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Drive', [('drive', 0.68), ('filterDrive', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.4)]),
        ('Hoover', [('beat', 0.68), ('spread', 0.44), ('punchAmt', 0.48, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vowel', [('tract', 0.64), ('morph', 0.56), ('tractShift', -0.35)]),
        ('Phaser', [('sculpt', 0.62), ('sculptRes', 0.38), ('sculptDepth', -0.42)]),
        ('Cross', [('crossFm', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('coupling', 0.46)]),
        ('Decay', [('ampDecay', 0.58), ('ampSustain', 0.46)]),
        ('Width', [('sideGain', 0.52), ('width', 0.3)]),
    ],
    'resonant-pd-reese.json': [
        ('Resonance', [('aShape', 0.42), ('bShape', 0.48), ('air', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Peak', [('reach', 0.65), ('filterRes', 0.42, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Fold', [('drive', 0.68), ('warp', 0.42, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Open', [('filter2Cutoff', 0.65, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filter2Res', 0.38)]),
        ('Motion', [('beat', 0.65), ('mod1Depth', 0.38), ('mod2Depth', 0.42)]),
        ('Vowel', [('tract', 0.58), ('morph', 0.52), ('tractShift', -0.35)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'retrig-phaser.json': [
        ('Open', [('reach', 0.6, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.54, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Drive', [('drive', 0.78), ('filterDrive', 0.72), ('warp', 0.6), ('reeseCross', 0.56), ('crossFm', 0.38, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Phaser', [('sculpt', 0.62), ('sculptRes', 0.24), ('sculptDepth', 0.95, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Allpass', [('filter2Cutoff', -0.85), ('filter2Res', 0.26), ('sculpt', -0.78), ('sculptDepth', 1.0), ('reach', -0.45)]),
        ('Retrig', [('mod1Depth', 0.28), ('mod2Depth', 0.42), ('beat', 0.65)]),
        ('Vowel', [('tract', 0.58), ('morph', 0.55)]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('sideGain', 0.5), ('width', 0.34)]),
    ],
    'rivet-gun.json': [
        ('Snap', [('filter2Cutoff', 0.82, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('reach', -0.55), ('air', 0.72), ('weight', -0.4)]),
        ('Rivet', [('drive', 0.76, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filterDrive', 0.72, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('asym', 0.64), ('crossFm', -0.52), ('reeseCross', 0.5)]),
        ('Punch', [('sculptDepth', 1.0, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('sculpt', 0.62)]),
        ('Gate', [('mod1Depth', 0.36), ('mod2Depth', 0.34), ('beat', 0.62)]),
        ('Clang', [('aShape', 0.58), ('bShape', 0.28), ('coupling', 0.36)]),
        ('Vowel', [('tract', 0.62), ('morph', 0.58)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.44), ('sideGain', 0.48)]),
    ],
    'scrapyard-jaw.json': [
        ('Jaw', [('morph', 0.56), ('reach', 0.58, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.46, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Scrap', [('drive', 0.68), ('crossFm', 0.48, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.38)]),
        ('Breath', [('unvoiced', 0.76), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('tractShift', 0.62), ('tractQ', 0.38)]),
        ('Notch', [('filter2Cutoff', -0.85), ('filter2Res', 0.32), ('filterMix', 0.42), ('reach', -0.54), ('sculpt', -0.65)]),
        ('Chew', [('mod1Depth', 0.3), ('mod2Depth', 0.42), ('beat', 0.65)]),
        ('Carve', [('sculpt', -0.82), ('sculptDepth', -0.48), ('sculptRes', 0.38), ('sculptSpread', -0.55), ('reach', -0.45)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'seven-saw-wall.json': [
        ('Wall', [('reach', 0.8, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.75), ('weight', -0.45), ('reeseCross', 0.55), ('aShape', 0.42)]),
        ('Drive', [('drive', 0.8), ('warp', 0.66), ('asym', 0.64), ('filterDrive', 0.72), ('crossFm', 0.4, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Shimmer', [('filter2Cutoff', -0.82), ('filter2Res', 0.52), ('filterMix', -0.55), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Split', [('filterMix', -0.58), ('sculpt', 0.52)]),
        ('Phase', [('sculptDepth', 0.42), ('sculptRes', 0.42), ('sculpt', -0.45)]),
        ('Swarm', [('beat', 0.68), ('spread', 0.42), ('mod1Depth', 0.42)]),
        ('Sub', [('subLevel', 0.42), ('subWarmth', 0.68), ('growlLevel', -0.1)]),
        ('Wide', [('sideGain', 0.55), ('width', 0.3), ('xover', -0.48)]),
    ],
    'shear-pin.json': [
        ('Shear', [('filter2Cutoff', 0.68), ('filterMix', -0.45), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Fold', [('drive', 0.68), ('crossFm', 0.48, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Open', [('reach', 0.58, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('bShape', 0.35)]),
        ('Disperse', [('sculpt', 0.62), ('sculptDepth', -0.95, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Spin', [('mod1Depth', 0.38), ('mod2Depth', 0.36), ('beat', 0.65)]),
        ('Vowel', [('tract', 0.62), ('morph', 0.58)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.34), ('sideGain', 0.68), ('xover', -0.6), ('spread', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
    ],
    'soft-bounce-neuro-reese.json': [
        ('Open', [('reach', 0.62, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Bounce', [('drive', 0.68), ('reeseCross', 0.42), ('filterDrive', 0.5, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Rubber', [('sculpt', 0.65), ('sculptRes', 0.3), ('sculptDepth', -0.85, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Talk', [('tract', 0.52), ('morph', 0.6), ('unvoiced', 0.32, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Notch', [('filter2Cutoff', -0.85), ('filter2Res', 0.34), ('filterMix', 0.44), ('reach', -0.55), ('sculpt', -0.62)]),
        ('Roll', [('beat', 0.68), ('mod1Depth', 0.34), ('mod2Depth', 0.42)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.64), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.4), ('sideGain', 0.48)]),
    ],
    'speaker-ready-reese.json': [
        ('Presence', [('reach', 0.55, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filter2Cutoff', 0.48), ('air', 0.56, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Saturate', [('drive', 0.78, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filterDrive', 0.74, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('warp', 0.6), ('crossFm', 0.44)]),
        ('Scoop', [('sculpt', -0.82), ('sculptDepth', -0.58), ('sculptRes', 0.46), ('sculptSpread', -0.52), ('reach', -0.45)]),
        ('Vowel', [('tract', 0.6), ('morph', 0.55), ('tractQ', 0.35)]),
        ('Roll', [('beat', 0.65), ('mod1Depth', 0.4), ('mod2Depth', 0.45)]),
        ('Tight', [('filter2Cutoff', -0.58), ('weight', 0.42)]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.64), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.4), ('sideGain', 0.48), ('spread', 0.55)]),
    ],
    'speaking-pipe.json': [
        ('Speak', [('morph', 0.62), ('reach', 0.55, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Throat', [('tractShift', -0.52), ('tractQ', 0.34), ('unvoiced', 0.42, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Growl', [('drive', 0.78), ('filterDrive', 0.72), ('warp', 0.6), ('reeseCross', 0.56), ('crossFm', 0.38, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Pipe', [('filter2Cutoff', -0.82), ('filter2Res', 0.5), ('filterMix', 0.54), ('sculpt', -0.72), ('sculptDepth', -0.55)]),
        ('Phrase', [('mod1Depth', 0.24), ('mod2Depth', 0.44), ('beat', 0.62)]),
        ('Formant', [('crossFm', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('aShape', 0.32)]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.3), ('sideGain', 0.68), ('xover', -0.62), ('spread', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
    ],
    'squelch-ladder.json': [
        ('Squelch', [('reach', 0.68, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filterRes', 0.24, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Drive', [('drive', 0.8), ('filterDrive', 0.74), ('warp', 0.62), ('asym', 0.62), ('reeseCross', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Laser', [('sculpt', 0.65), ('sculptDepth', -0.95, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filter2Cutoff', -0.55)]),
        ('Vowel', [('tract', 0.62), ('morph', 0.58), ('tractShift', -0.35)]),
        ('Pump', [('mod1Depth', 0.34), ('mod2Depth', 0.42), ('beat', 0.65)]),
        ('Cross', [('reeseCross', 0.52), ('crossFm', 0.45, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.44), ('sideGain', 0.48)]),
    ],
    'stair-climb.json': [
        ('Climb', [('reach', 0.65, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Drive', [('drive', 0.68), ('filterDrive', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Steps', [('mod1Depth', 0.32), ('mod2Depth', 0.4), ('beat', 0.62)]),
        ('Talk', [('tract', 0.4), ('morph', 0.58), ('unvoiced', 0.42, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Comb', [('filter2Cutoff', -0.85), ('filter2Res', 0.46), ('filterMix', 0.5), ('sculpt', -0.75), ('sculptDepth', -0.55)]),
        ('Cross', [('crossFm', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.46)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'static-maw.json': [
        ('Maw', [('morph', 0.56), ('reach', 0.58, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Breath', [('unvoiced', 0.58), ('tractQ', 0.36), ('tractShift', 0.35)]),
        ('Heat', [('drive', 0.78), ('filterDrive', 0.72), ('warp', 0.6), ('asym', 0.6), ('crossFm', 0.4, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Band', [('filter2Cutoff', -0.82), ('filter2Res', 0.44), ('filterMix', 0.48), ('reach', -0.52)]),
        ('Snarl', [('crossFm', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.44)]),
        ('Phaser', [('sculpt', -0.82), ('sculptRes', 0.4), ('sculptDepth', -0.54), ('sculptSpread', -0.55)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('sideGain', 0.48), ('width', 0.34)]),
    ],
    'sub-808-hammer.json': [
        ('Bite', [('reach', 0.85, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('growlLevel', 0.45), ('air', 0.76), ('weight', -0.52), ('subLevel', -0.1)]),
        ('Distort', [('drive', 0.76, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filterDrive', 0.74, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('asym', 0.64), ('subWarmth', 0.38), ('warp', 0.55)]),
        ('Hammer', [('punchAmt', 0.33), ('punchMs', 0.75), ('ampDecay', -0.52), ('filterDrive', 0.64), ('growlLevel', 0.3), ('subLevel', -0.08)]),
        ('Knock', [('filter2Cutoff', 0.58), ('filter2Res', 0.44)]),
        ('Throat', [('tract', 0.78), ('morph', 0.64), ('tractShift', -0.52), ('growlLevel', 0.32), ('subLevel', -0.1)]),
        ('Cross', [('reeseCross', 0.58), ('crossFm', 0.5, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Decay', [('ampDecay', 0.55), ('ampSustain', 0.45)]),
        ('Width', [('width', 0.56), ('sideGain', 0.62)]),
    ],
    'throat-formant-post.json': [
        ('Open', [('reach', 0.6, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.54, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Throat', [('morph', 0.58), ('tractShift', -0.5), ('tractQ', 0.34)]),
        ('Fold', [('drive', 0.68), ('reeseCross', 0.45, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Rubber', [('sculpt', 0.62), ('sculptDepth', -0.92, [[0.0, 0.0, 0.0, 'smooth'], [0.5, 0.5, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Peak', [('filter2Cutoff', -0.62), ('filter2Res', 0.38)]),
        ('Breath', [('unvoiced', 0.78), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('tractShift', 0.62), ('tractQ', 0.36)]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'throat-wobble.json': [
        ('Wobble', [('reach', 0.65, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filterRes', 0.36, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Boom', [('morph', 0.62), ('tractShift', -0.48), ('unvoiced', 0.42, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Growl', [('drive', 0.76), ('filterDrive', 0.72), ('warp', 0.58), ('reeseCross', 0.54), ('crossFm', 0.42, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Band', [('filter2Cutoff', -0.82), ('filter2Res', 0.48), ('filterMix', 0.44), ('reach', -0.52)]),
        ('Lfo', [('mod1Depth', 0.26), ('mod2Depth', 0.42), ('beat', 0.68)]),
        ('Sculpt', [('sculpt', -0.58), ('sculptDepth', -0.46)]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.6), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.44), ('sideGain', 0.48)]),
    ],
    'twin-filament.json': [
        ('Glow', [('reach', 0.8, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filter2Cutoff', 0.78), ('air', 0.72), ('weight', -0.44)]),
        ('Filament', [('crossFm', 0.55, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('aShape', 0.4), ('bShape', 0.42)]),
        ('Heat', [('drive', 0.8), ('warp', 0.62), ('asym', 0.62), ('reeseCross', 0.58), ('filterDrive', 0.66, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Drift', [('mod6Depth', 1.0), ('mod1Depth', 0.38)]),
        ('Split', [('filterMix', -0.62), ('filter2Cutoff', -0.78), ('filter2Res', 0.46), ('reach', -0.48)]),
        ('Phaser', [('sculpt', -0.85), ('sculptDepth', -1.0), ('filter2Cutoff', -0.72), ('reach', -0.55)]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.64), ('growlLevel', -0.1)]),
        ('Width', [('sideGain', 0.5), ('width', 0.34), ('spread', 0.52)]),
    ],
    'two-saw-roller.json': [
        ('Open', [('reach', 0.82, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filter2Cutoff', 0.78), ('air', 0.76), ('weight', -0.48)]),
        ('Drive', [('drive', 0.68), ('filterDrive', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.38)]),
        ('Squelch', [('filterRes', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('filter2Res', 0.42)]),
        ('Roll', [('beat', 0.68), ('mod1Depth', 0.38), ('mod2Depth', 0.45)]),
        ('Vowel', [('tract', 0.62), ('morph', 0.55)]),
        ('Carve', [('sculpt', -0.82), ('sculptDepth', -0.62), ('sculptRes', 0.48), ('sculptSpread', -0.55), ('reach', -0.45)]),
        ('Sub', [('subLevel', 0.38), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.45), ('sideGain', 0.48)]),
    ],
    'vowel-pump.json': [
        ('Pump', [('reach', 0.62, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.54, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Drive', [('drive', 0.78), ('filterDrive', 0.72), ('warp', 0.6), ('asym', 0.6), ('reeseCross', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Vowel', [('morph', 0.56), ('tractShift', -0.48), ('tractQ', 0.36)]),
        ('Notch', [('filter2Cutoff', -0.85), ('filter2Res', 0.36), ('filterMix', 0.48), ('sculpt', -0.75), ('sculptDepth', -0.55)]),
        ('Breath', [('unvoiced', 0.8), ('air', 0.58, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('tractShift', 0.6), ('reeseCross', 0.48)]),
        ('Cross', [('crossFm', 0.54, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('mod1Depth', 0.28)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'vowel-slap.json': [
        ('Slap', [('morph', 0.72), ('reach', 0.6, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Drive', [('drive', 0.8, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filterDrive', 0.74, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('warp', 0.66), ('reeseCross', 0.6), ('crossFm', 0.42)]),
        ('Breath', [('unvoiced', 0.58), ('tractShift', 0.46), ('tractQ', 0.34)]),
        ('Peak', [('filter2Cutoff', 0.65), ('filter2Res', 0.38)]),
        ('Snap', [('punchAmt', 0.74), ('punchMs', 0.62), ('ampDecay', -0.48), ('tractShift', 0.58), ('drive', 0.52)]),
        ('Cross', [('crossFm', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.48)]),
        ('Decay', [('ampDecay', 0.62), ('ampSustain', 0.42)]),
        ('Width', [('width', 0.44), ('sideGain', 0.48)]),
    ],
    'warm-analog-sub.json': [
        ('Ladder', [('reach', 0.68, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('filterDrive', 0.48), ('growlLevel', 0.42), ('subLevel', -0.1)]),
        ('Saturate', [('drive', 0.66), ('subWarmth', 0.42), ('growlLevel', 0.44), ('subLevel', -0.1)]),
        ('Mouth', [('tract', 0.72), ('morph', 0.6), ('growlLevel', 0.44), ('subLevel', -0.1)]),
        ('Pulse', [('bShape', 0.62), ('reeseCross', 0.55), ('growlLevel', 0.44), ('subLevel', -0.1)]),
        ('Resonance', [('filterRes', 0.55, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reach', 0.45), ('growlLevel', 0.44), ('subLevel', -0.1)]),
        ('Growl', [('growlLevel', 0.56), ('air', 0.55, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('subLevel', -0.12)]),
        ('Weight', [('subLevel', 0.26), ('subWarmth', 0.4), ('growlLevel', -0.36)]),
        ('Width', [('width', 0.56), ('sideGain', 0.62), ('growlLevel', 0.48), ('subLevel', -0.1)]),
    ],
    'west-coast-reese.json': [
        ('Bright', [('reach', 0.62, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.52, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('bShape', 0.34)]),
        ('Wavefold', [('drive', 0.52), ('asym', 0.55, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('reeseCross', 0.45)]),
        ('Complex', [('crossFm', 0.48, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']]), ('coupling', 0.36), ('fbAmount', 0.48)]),
        ('Stagger', [('filter2Cutoff', -0.85), ('filter2Res', 0.44), ('filterMix', 0.5), ('sculpt', -0.72), ('sculptDepth', -0.52)]),
        ('Vowel', [('tract', 0.58), ('morph', 0.55), ('tractShift', -0.35)]),
        ('Wobble', [('mod1Depth', 0.36), ('mod2Depth', 0.42), ('beat', 0.65)]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
    'yawn-gate.json': [
        ('Focus', [('tractQ', 0.36), ('reach', 0.58, [[0.0, 0.0, -0.45, 'line'], [0.62, 0.86, 0.0, 'smooth'], [1.0, 1.0, 0.0, 'line']]), ('air', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Fold', [('drive', 0.68), ('filterDrive', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Yawn', [('morph', 0.62), ('tractShift', -0.5), ('unvoiced', 0.48, [[0.0, 0.0, 0.0, 'line'], [0.42, 0.0, 0.35, 'smooth'], [1.0, 1.0, 0.0, 'line']])]),
        ('Gate', [('mod2Depth', 0.34), ('mod1Depth', 0.24), ('beat', 0.62)]),
        ('Comb', [('filter2Cutoff', -0.82), ('filter2Res', 0.5), ('filterMix', 0.48), ('sculpt', -0.75), ('sculptDepth', -0.65)]),
        ('Bond', [('coupling', 0.42), ('crossFm', 0.52, [[0.0, 0.0, 0.55, 'line'], [1.0, 1.0, 0.0, 'line']])]),
        ('Sub', [('subLevel', 0.4), ('subWarmth', 0.62), ('growlLevel', -0.1)]),
        ('Width', [('width', 0.42), ('sideGain', 0.48)]),
    ],
}
# Preset file -> what its silent Modulator 6 moves ((destination, amount), ...), faded in by its Drift macro.
DRIFT = {
    'ballast.json': [('reach', 0.55), ('coupling', 0.75)],
    'floor-weight.json': [('coupling', 0.75), ('reach', 0.55)],
    'long-slide.json': [('drive', 0.75), ('coupling', 0.85)],
    'twin-filament.json': [('beat', 0.85), ('filter2Cutoff', 0.55)],
}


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
