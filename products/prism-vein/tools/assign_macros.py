#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Give every Prism Vein factory preset its own eight macros.

Each preset's macros are written for its sound and its engine. Macro 1 is its main tone move (Bright or Mellow on
the Lattice and Freeze, the Comb's Dark, Felt or Muffle, the Vocoder carrier's tilt, the Vowel on a talking
preset), Macro 8 its space (Space or Halo: width, a longer ring and spin; Focus or Mono where the preset is already
wide or is a bass). Between them the moves that are Prism Vein's own: the ring (Pluck, Tight, Mute, Ring, Tail,
Smear), the partials bent into metal (Stretch, Crack, Bend, Metal), struck harder (Hard), thinned (Hollow, Thin)
or filled (Full), the chord shifted through consonant intervals (Shift, Tune, Lift, Drop, Tritone: stepped
responses), the stereo field turning (Swirl, Orbit, Warble, Spin), the Comb's growl (Growl, Snarl, Buzz, Clang), the
formants (Vowel, Throat), the Vocoder's octave above and cross-synthesis (Shimmer, Cross), the shield letting the
hits through (Punch, Snap, Strike, Pick) or melting them into the chord (Melt), the colour thawed back toward what
plays (Thaw, Blend) or soaked further in (Soak), the sub crossover (Weight, Body, Sub), a Motion modulator a preset
keeps at depth 0 until its macro brings it in (Gate, Stutter, Warp, Wobble) or one it speeds up (Speed), and grit
named for its shaper (Fold, Tape, Clip, Crunch, Crush, Rectify).

Every macro rests at 0 so the preset sounds as designed until moved, leaves at least 4 of the 32 matrix slots free,
and stays within +3 dB of rest (outputDb trims a route that adds level; .claude/skills/hba-preset-macros).

Usage: tools/assign_macros.py [--check | --rewrite] [--presets DIR]   (from products/prism-vein)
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
# All the way by half travel, then held.
FIRST = [[0.0, 0.0, 0.0, "line"], [0.5, 1.0, 0.0, "line"], [1.0, 1.0, 0.0, "line"]]
# Shift (12 semitones a full route) in steps a chord stays in tune at: a minor third, a fourth, a fifth (the
# widest step, from 45% to 80%), an octave.
UP = [[0.0, 0.0, 0.0, "hold"], [0.15, 0.25, 0.0, "hold"], [0.3, 0.4167, 0.0, "hold"], [0.45, 0.5833, 0.0, "hold"],
      [0.8, 1.0, 0.0, "hold"]]
DOWN = [[x, -y, t, s] for x, y, t, s in UP]
# A tritone up from 40%, an octave from 80%.
TRITONE = [[0.0, 0.0, 0.0, "hold"], [0.4, 0.5, 0.0, "hold"], [0.8, 1.0, 0.0, "hold"]]

# The destinations a route may name (products/prism-vein/core/include/pv/params.h: every continuous parameter but
# the macros and the Vocoder's band count).
VALID_DESTS = {
    "color", "decay", "shift", "tilt", "damp", "partials", "stretch", "drive", "detune", "morph", "shimmer",
    "glideMs", "width", "spin", "spinRate", "vowel", "talk", "size", "shield", "shieldSens", "subLockHz",
    "subLevelDb", "tame", "tameFocusHz", "tameSelect", "grit", "airDb", "inputDb", "outputDb", "ceilingDb",
    "carrierTilt",
    *(f"mod{m}Speed" for m in range(1, 5)),
    *(f"mod{m}{f}" for m in range(1, 5) for f in ("Phase", "Depth", "Hz", "Sustain", "Swing")),
}


def m(name, **moves):
    return (name, moves)


# Moves shared by many presets (a macro's own amounts are written where they differ).
SHIFT = m("Shift", shift=(1.0, UP))
TUNE = m("Tune", shift=(1.0, UP))
DROP = m("Drop", shift=(1.0, DOWN))
MELT = m("Melt", shield=-1.0)
PUNCH = m("Punch", shield=1.0, shieldSens=1.0, outputDb=-0.06)
SNAP = m("Snap", shield=1.0, shieldSens=1.0, outputDb=-0.06)
WEIGHT = m("Weight", subLockHz=(1.0, EARLY), outputDb=-0.05)
BODY = m("Body", subLockHz=(1.0, EARLY), outputDb=-0.05)
FOCUS = m("Focus", width=(-1.0, EARLY), spin=-1.0)
MONO = m("Mono", width=(-1.0, EARLY), spin=-1.0)
# Narrows a preset that is already wide and stills its beating: the detune closing over the whole travel.
STILL = m("Focus", width=(-1.0, EARLY), spin=-1.0, detune=-1.0)
# The Lattice: its partials' tilt and ring, bent, spun.
BRIGHT = m("Bright", tilt=1.0, damp=-0.4)
PLUCK = m("Pluck", decay=-1.0, damp=0.6)
RING = m("Ring", decay=1.0, damp=-1.0, color=0.2)
STRETCH = m("Stretch", stretch=1.0, detune=1.0)
SWIRL = m("Swirl", spin=1.0, spinRate=1.0, detune=1.0, width=0.5, glideMs=0.5)
GRIT = m("Grit", grit=(1.0, EARLY), tilt=0.3, outputDb=-0.08)
SPACE = m("Space", width=1.0, decay=1.0, spin=1.0, spinRate=1.0)
# The Comb: its loop's damping, ring and drive.
DARK = m("Dark", damp=1.0)
TIGHT = m("Tight", decay=-1.0, damp=0.6)
GROWL = m("Growl", drive=1.0, damp=-0.6, grit=0.4)
COMB_GRIT = m("Grit", grit=(1.0, EARLY), drive=0.4, outputDb=-0.08)
# The Vocoder: its carrier's tilt, its tail and the octave above.
CARRIER = m("Bright", carrierTilt=1.0)
TAIL = m("Tail", decay=1.0)
SHIMMER = m("Shimmer", shimmer=(1.0, EARLY), decay=0.4)
CROSS = m("Cross", morph=1.0, decay=-1.0)
VOC_GRIT = m("Grit", grit=(1.0, EARLY), carrierTilt=0.3, outputDb=-0.08)
VOC_SPACE = m("Space", width=1.0, decay=(1.0, EARLY), spin=1.0, spinRate=1.0)
# An eighth-note gate on the colour: Mod 3 (a square at depth 0 until this brings it in) takes Color away on every
# other eighth, through two routes (Color's reach is half its range). (Shimmer's octave all but vanishes on a saw, noise or sidechain carrier, which hold it already or
# have none; Talk reaches only half way from 0.)
VOC_GATE = m("Gate", mod3Depth=1.0)
# Freeze: the cloud's tilt and partials, and thawing it back toward what plays.
FREEZE_BRIGHT = m("Bright", tilt=1.0, damp=-0.5)
FREEZE_STRETCH = m("Stretch", stretch=1.0, tilt=0.6)
THAW = m("Thaw", color=-1.0)
FREEZE_FOCUS = m("Focus", width=-1.0, color=-0.3)

# Preset file -> its eight macros, each (name, {dest: amount | (amount, map)}).
MACROS = {
    "01-iridescent-nines.json": [BRIGHT, PLUCK, STRETCH, SHIFT, SWIRL, MELT, GRIT, SPACE],
    "02-cathedral-bells.json": [
        m("Bright", tilt=1.0, damp=-0.4, partials=0.5),
        m("Mute", decay=-1.0, damp=1.0),
        m("Stretch", stretch=1.0),
        SHIFT,
        m("Hollow", partials=(-1.0, EARLY)),
        m("Warble", spin=1.0, spinRate=1.0, detune=1.0, width=0.5, stretch=0.3),
        MELT,
        FOCUS,
    ],
    "03-gamelan-steel.json": [
        m("Bright", tilt=0.8),
        m("Mute", decay=-1.0, damp=1.0),
        STRETCH,
        SHIFT,
        SWIRL,
        m("Strike", shield=1.0, shieldSens=1.0, outputDb=-0.06),
        m("Fold", grit=(1.0, EARLY), tilt=0.3, outputDb=-0.08),
        SPACE,
    ],
    "04-lydian-glass.json": [
        m("Mellow", tilt=-1.0, damp=0.4),
        PLUCK,
        m("Stretch", stretch=1.0, damp=-1.0),
        DROP,
        SWIRL,
        MELT,
        m("Crunch", grit=(1.0, EARLY), tilt=0.3, outputDb=-0.08),
        m("Halo", width=0.5, decay=1.0, spin=1.0, spinRate=1.0),
    ],
    "05-carousel.json": [
        BRIGHT,
        m("Orbit", spinRate=1.0, spin=1.0, detune=1.0),
        PLUCK,
        STRETCH,
        SHIFT,
        MELT,
        GRIT,
        m("Focus", width=(-1.0, FIRST), spin=-1.0),
    ],
    "06-garage-halo.json": [
        BRIGHT,
        m("Vowel", vowel=-1.0, talk=0.6, size=-0.4),
        PLUCK,
        m("Throat", size=-1.0, talk=0.6),
        SHIFT,
        MELT,
        m("Tape", grit=(1.0, EARLY), tilt=0.3, outputDb=-0.08),
        m("Space", width=1.0, decay=1.0, spin=1.0, spinRate=1.0, detune=0.5),
    ],
    "07-silk-strings.json": [
        m("Felt", damp=1.0),
        m("Pluck", decay=-1.0, damp=0.6),
        m("Buzz", drive=1.0, damp=-0.6, grit=0.4),
        SHIFT,
        m("Pick", shield=1.0, shieldSens=1.0, outputDb=-0.06),
        COMB_GRIT,
        BODY,
        FOCUS,
    ],
    "08-break-chords.json": [BRIGHT, PUNCH, RING, STRETCH, TUNE, BODY, GRIT, SPACE],
    "09-metal-toms.json": [
        m("Muffle", damp=1.0),
        SNAP,
        TIGHT,
        m("Clang", drive=1.0, damp=-0.6, grit=0.4),
        TUNE,
        m("Clip", grit=(1.0, EARLY), drive=0.4, outputDb=-0.08),
        BODY,
        MONO,
    ],
    "10-gated-bell-kit.json": [
        m("Bright", tilt=1.0, damp=-1.0, partials=0.5),
        PUNCH,
        RING,
        m("Stretch", stretch=1.0),
        SHIFT,
        m("Gate", mod3Depth=1.0),
        GRIT,
        SPACE,
    ],
    "11-tuned-hiss.json": [
        m("Air", carrierTilt=1.0),
        SNAP,
        TAIL,
        VOC_GATE,
        TUNE,
        BODY,
        VOC_GRIT,
        VOC_SPACE,
    ],
    "12-talking-reese.json": [
        m("Vowel", vowel=1.0),
        GROWL,
        m("Throat", size=-1.0, talk=0.6),
        SHIFT,
        DARK,
        m("Crunch", grit=(1.0, EARLY), drive=0.4, outputDb=-0.08),
        WEIGHT,
        FOCUS,
    ],
    "13-growl-pit.json": [
        DARK,
        m("Snarl", drive=1.0, damp=-0.6, grit=0.4),
        m("Warp", mod2Depth=1.0),
        SHIFT,
        PUNCH,
        m("Fold", grit=(1.0, EARLY), drive=0.4, outputDb=-0.08),
        WEIGHT,
        FOCUS,
    ],
    "14-tritone-razor.json": [
        DARK,
        m("Snarl", drive=1.0, damp=-0.6, grit=0.4),
        TIGHT,
        m("Tritone", shift=(1.0, TRITONE)),
        PUNCH,
        m("Rectify", grit=(1.0, EARLY), drive=0.4, outputDb=-0.08),
        m("Sub", subLockHz=(1.0, EARLY), outputDb=-0.05),
        MONO,
    ],
    "15-sub-safe-fifths.json": [BRIGHT, PLUCK, STRETCH, SHIFT, WEIGHT, SWIRL, GRIT, FOCUS],
    "16-octave-down-doom.json": [
        DARK,
        GROWL,
        m("Wobble", mod2Depth=1.0),
        DROP,
        PUNCH,
        m("Tape", grit=(1.0, EARLY), drive=0.4, outputDb=-0.08),
        WEIGHT,
        FOCUS,
    ],
    "17-yoi-wobble.json": [
        m("Vowel", vowel=1.0, talk=0.6),
        m("Throat", size=-1.0, talk=0.6, outputDb=-0.05),
        STRETCH,
        SHIFT,
        PLUCK,
        SWIRL,
        GRIT,
        SPACE,
    ],
    "18-saw-choir.json": [
        m("Bright", carrierTilt=0.8, outputDb=-0.05),
        TAIL,
        m("Shimmer", shimmer=(1.0, EARLY), decay=0.6, carrierTilt=0.4, outputDb=-0.04),
        VOC_GATE,
        SHIFT,
        PUNCH,
        VOC_GRIT,
        VOC_SPACE,
    ],
    "19-robot-pulse.json": [
        CARRIER,
        m("Smear", decay=1.0),
        m("Shimmer", shimmer=(1.0, EARLY), decay=0.6, carrierTilt=0.3),
        SHIFT,
        SWIRL,
        PUNCH,
        m("Crush", grit=(1.0, EARLY), carrierTilt=0.3, outputDb=-0.08),
        MONO,
    ],
    "20-whisper-chords.json": [
        m("Air", carrierTilt=1.0),
        TAIL,
        VOC_GATE,
        SHIFT,
        WEIGHT,
        PUNCH,
        VOC_GRIT,
        VOC_SPACE,
    ],
    "21-sidechain-voice.json": [CARRIER, TAIL, VOC_GATE, m("Blend", color=-1.0), PUNCH, VOC_GRIT, WEIGHT, VOC_SPACE],
    "22-cross-synth-reese.json": [
        CARRIER,
        TAIL,
        m("Shimmer", shimmer=(1.0, EARLY), decay=0.6, carrierTilt=0.3),
        PUNCH,
        SHIFT,
        SWIRL,
        m("Fold", grit=(1.0, EARLY), carrierTilt=0.3, outputDb=-0.08),
        FOCUS,
    ],
    "23-endless-cloud.json": [FREEZE_BRIGHT, FREEZE_STRETCH, SHIFT, THAW, MELT, WEIGHT, GRIT, FREEZE_FOCUS],
    "24-phrygian-ice.json": [
        m("Dark", tilt=-1.0, damp=0.5),
        m("Crack", stretch=1.0, tilt=0.6),
        SHIFT,
        THAW,
        MELT,
        WEIGHT,
        m("Tape", grit=(1.0, EARLY), tilt=0.3, outputDb=-0.08),
        FREEZE_FOCUS,
    ],
    "25-glass-halo.json": [
        m("Mellow", tilt=-1.0, damp=0.5),
        m("Thin", partials=(-1.0, EARLY), tilt=0.3),
        FREEZE_STRETCH,
        DROP,
        THAW,
        MELT,
        WEIGHT,
        FREEZE_FOCUS,
    ],
    "26-breathing-cloud.json": [
        FREEZE_BRIGHT,
        FREEZE_STRETCH,
        SHIFT,
        THAW,
        m("Stutter", mod3Depth=1.0),
        WEIGHT,
        GRIT,
        m("Focus", width=-1.0, spin=-1.0, color=-0.3),
    ],
    "27-init.json": [
        BRIGHT,
        m("Ring", decay=1.0, damp=-1.0, color=0.3),
        m("Stretch", stretch=1.0, detune=1.0, color=0.3),
        m("Growl", drive=1.0, grit=(1.0, EARLY), tilt=0.3, outputDb=-0.08),
        PUNCH,
        m("Spin", spin=1.0, spinRate=1.0, detune=1.0, color=0.3),
        SHIFT,
        m("Width", width=1.0, spin=1.0, decay=1.0, color=0.3),
    ],
    "28-chord-glue.json": [
        m("Color", color=1.0),
        m("Bright", tilt=1.0, damp=-0.4, color=0.3),
        m("Pluck", decay=-1.0, damp=0.6, color=0.5),
        m("Stretch", stretch=1.0, detune=1.0, color=0.5),
        SHIFT,
        m("Swirl", spin=1.0, spinRate=1.0, detune=1.0, width=0.5, color=0.5),
        GRIT,
        FOCUS,
    ],
    "29-hollow-quartal.json": [BRIGHT, PLUCK, m("Ring", decay=1.0, damp=-1.0, color=0.1), STRETCH, SHIFT, SWIRL, MELT,
                               SPACE],
    "30-whole-tone-dream.json": [
        m("Mellow", tilt=-1.0, damp=0.4),
        PLUCK,
        STRETCH,
        DROP,
        m("Orbit", spinRate=1.0, spin=0.4, detune=1.0),
        MELT,
        m("Crunch", grit=(1.0, EARLY), tilt=0.3, outputDb=-0.08),
        STILL,
    ],
    "31-low-strings.json": [
        m("Bright", damp=-1.0),
        TIGHT,
        m("Buzz", drive=1.0, damp=-0.4, grit=0.3),
        SHIFT,
        m("Swirl", spin=1.0, spinRate=1.0, detune=1.0, outputDb=-0.06),
        m("Ring", decay=1.0, damp=-0.3),
        BODY,
        STILL,
    ],
    "32-vowel-strings.json": [
        m("Vowel", vowel=-1.0),
        m("Throat", size=-1.0, talk=0.3),
        m("Bright", damp=-0.3, airDb=0.6),
        PLUCK,
        m("Buzz", drive=1.0, damp=-0.4, grit=0.3),
        SHIFT,
        MELT,
        STILL,
    ],
    "33-neuro-bells.json": [
        BRIGHT,
        m("Mute", decay=-1.0, damp=1.0, outputDb=-0.06),
        m("Crack", stretch=1.0, detune=1.0),
        m("Tritone", shift=(1.0, TRITONE)),
        PUNCH,
        m("Rectify", grit=(1.0, EARLY), tilt=0.3, outputDb=-0.08),
        WEIGHT,
        MONO,
    ],
    "34-root-ring.json": [
        m("Bright", tilt=0.8, damp=-0.5, outputDb=-0.1),
        PLUCK,
        STRETCH,
        TUNE,
        m("Ring", decay=1.0, damp=-1.0, color=0.2),
        m("Tape", grit=(1.0, EARLY), tilt=0.3, outputDb=-0.15),
        WEIGHT,
        MONO,
    ],
    "35-liquid-reese.json": [
        DARK,
        GROWL,
        TIGHT,
        SHIFT,
        m("Ring", decay=1.0, damp=-0.4),
        PUNCH,
        WEIGHT,
        STILL,
    ],
    "36-marimba-break.json": [
        m("Hard", tilt=1.0, damp=-0.5, partials=0.3),
        m("Strike", shield=1.0, shieldSens=1.0, outputDb=-0.06),
        RING,
        m("Metal", stretch=1.0),
        TUNE,
        m("Orbit", spinRate=1.0, spin=1.0, detune=1.0),
        m("Clip", grit=(1.0, EARLY), tilt=0.3, outputDb=-0.08),
        SPACE,
    ],
    "37-sus-stabs.json": [
        m("Mellow", tilt=-1.0, damp=0.4),
        m("Ring", decay=1.0, damp=-1.0, color=0.1),
        PUNCH,
        STRETCH,
        DROP,
        SWIRL,
        m("Clip", grit=(1.0, EARLY), tilt=0.3, outputDb=-0.08),
        SPACE,
    ],
    "38-tuned-hats.json": [
        DARK,
        m("Ring", decay=1.0, damp=-0.5),
        m("Clang", drive=1.0, damp=-0.6, grit=0.4),
        TUNE,
        m("Swirl", spin=1.0, spinRate=1.0, detune=1.0),
        m("Soak", color=1.0),
        DROP,
        m("Focus", width=(-1.0, EARLY), spin=-1.0, detune=-1.0, color=-0.2),
    ],
    "39-plucked-breaks.json": [
        m("Felt", damp=1.0),
        m("Ring", decay=1.0, damp=-0.5),
        m("Buzz", drive=1.0, damp=-0.6, grit=0.4),
        TUNE,
        m("Pick", shield=1.0, shieldSens=1.0, outputDb=-0.06),
        SWIRL,
        m("Crunch", grit=(1.0, EARLY), drive=0.4, outputDb=-0.08),
        SPACE,
    ],
    "40-comb-sweep.json": [
        DARK,
        m("Speed", mod1Speed=1.0),
        m("Ring", decay=1.0, damp=-0.6),
        m("Growl", drive=1.0, damp=-0.4, grit=0.3),
        TUNE,
        SNAP,
        m("Fold", grit=(1.0, EARLY), drive=0.4, outputDb=-0.08),
        SPACE,
    ],
    "41-chord-drums.json": [
        CARRIER,
        TAIL,
        SHIMMER,
        VOC_GATE,
        TUNE,
        PUNCH,
        m("Crush", grit=(1.0, EARLY), carrierTilt=0.3, outputDb=-0.08),
        VOC_SPACE,
    ],
    "42-glass-choir.json": [
        CARRIER,
        TAIL,
        m("Shimmer", shimmer=(1.0, EARLY), decay=0.4),
        SWIRL,
        DROP,
        CROSS,
        VOC_GRIT,
        FOCUS,
    ],
    "43-eight-bands.json": [
        m("Dark", carrierTilt=-1.0),
        TAIL,
        VOC_GATE,
        SHIFT,
        CROSS,
        SHIMMER,
        m("Tape", grit=(1.0, EARLY), carrierTilt=0.3, outputDb=-0.08),
        VOC_SPACE,
    ],
    "44-reese-choir.json": [
        CARRIER,
        m("Throat", size=-1.0, talk=0.3),
        m("Shimmer", shimmer=(1.0, EARLY), decay=0.4),
        TAIL,
        CROSS,
        DROP,
        VOC_GRIT,
        FOCUS,
    ],
    "45-break-bed.json": [
        FREEZE_BRIGHT,
        FREEZE_STRETCH,
        SHIFT,
        m("Soak", color=1.0),
        MELT,
        WEIGHT,
        GRIT,
        m("Focus", width=(-1.0, EARLY), spin=-1.0, detune=-1.0, color=-0.3),
    ],
    "46-low-drone.json": [
        FREEZE_BRIGHT,
        m("Full", partials=(1.0, EARLY), tilt=0.3),
        FREEZE_STRETCH,
        m("Lift", shift=(1.0, UP)),
        THAW,
        m("Tape", grit=(1.0, EARLY), tilt=0.3, outputDb=-0.2),
        WEIGHT,
        m("Space", width=1.0, spin=1.0, spinRate=1.0, detune=1.0),
    ],
    "47-choir-cloud.json": [
        m("Vowel", vowel=-1.0),
        m("Throat", size=-1.0, talk=0.3),
        FREEZE_BRIGHT,
        FREEZE_STRETCH,
        SHIFT,
        THAW,
        WEIGHT,
        FREEZE_FOCUS,
    ],
    "48-crystal-stabs.json": [
        m("Mellow", tilt=-1.0, damp=0.5),
        THAW,
        FREEZE_STRETCH,
        DROP,
        PUNCH,
        GRIT,
        WEIGHT,
        FREEZE_FOCUS,
    ],
    "49-cluster-fog.json": [
        FREEZE_BRIGHT,
        m("Thin", partials=(-1.0, EARLY), tilt=0.3),
        m("Bend", stretch=1.0, tilt=0.6),
        DROP,
        THAW,
        MELT,
        WEIGHT,
        FREEZE_FOCUS,
    ],
    "50-light-ring.json": [
        m("Color", color=1.0),
        m("Bright", tilt=1.0, damp=-0.4, color=0.3),
        m("Ring", decay=1.0, damp=-0.6, color=0.3),
        m("Stretch", stretch=1.0, detune=1.0, color=0.5),
        SHIFT,
        m("Swirl", spin=1.0, spinRate=1.0, detune=1.0, width=0.5, color=0.5),
        m("Melt", shield=-1.0, color=0.3),
        m("Space", width=1.0, spin=1.0, decay=1.0, color=0.3),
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
    folder = PRESETS
    if "--presets" in sys.argv:
        folder = pathlib.Path(sys.argv[sys.argv.index("--presets") + 1])
    files = sorted(folder.glob("*.json"))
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
