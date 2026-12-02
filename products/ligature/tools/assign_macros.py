#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""The eight macros of every factory song, written for that song.

Ligature's macros move how the song's notes are played, live and per note: each part's velocity, length and
octave, the strum and the swing, and the two Motion modulators (core/include/lg/perform.h). TABLE below holds
them, keyed by preset file name: one line per macro, "Name: destination amount, destination amount", where a
destination is a parameter key from core/src/param_table.h and each amount is the route's depth at full travel
(-1..+1; how far that moves the destination is the parameter's reach: 1.0 of velocity or length per full route,
2 octaves, 150 ms of strum, 0.25 of swing). An amount may be followed by a response from RESPONSES, the shape
the route reads the macro through: "third" steps the whole move in past 30% of the travel and "top" past 60%.
An octave plays whole, so an octave move is a step: a macro that lifts one part an octave at a third of its
travel and another at 60%, or pairs one step with a move that grows all the way (a chord fading back as the
bass drops), is heard across its whole travel.

A macro can also open a Motion modulator. MOTION sets one up for a song (its shape, length, clock and feel,
with its depth at 0, so it moves nothing) with its own routes, and the macro routes to that modulator's depth:
turning the macro up fades the movement in. This is how a macro pulses, swells or builds (a Ramp up on the
Retrig clock climbs across each pass of a section or bridge, as Phrase does) and how it loosens a part (Drift
at a sixteenth draws a new level for every note, as Random does). Phrase, Bridge and Random themselves are
never routed by a factory song: they move with every macro at 0, and a factory song plays as written at rest.

A loose convention so a player finds their way around any song fast:

  1         the song's main move (Lift, Bloom, Glow...: a part up an octave on the top half, the chords opening)
  2..7      what suits that song: staccato or legato per part, strum, bounce, drop, a pulse, swell or build,
            a looser hand, one part stepping forward while another steps back
  8         the feel: swing, shuffle (swing with a little strum) or lazy, or a looser hand where the song has
            too few sixteenths for swing to move

Every macro rests at zero and every route only adds to what the song already plays, so each song plays
exactly as written until a macro is turned up. The macros' routes take at most 13 of the matrix's 16 slots,
so the player always has three free. Each macro was measured across its travel with the hba-preset-macros
skill's audit (rendered at 0, half and full by lg-render <wav> <song> --bars 16 --launch 4:1: section A, its
bridge into B, then B), through both built-in sounds, Keys and Studio: it audibly changes what plays all the
way up without pushing the level more than about 3 dB past the song's own.

Neon Pivot uses no Motion modulator: the engine tests build on its Play, Motion routes included.

Usage: tools/assign_macros.py [--check | --rewrite]   (from products/ligature)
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
MACROS = 8
NAME = re.compile(r"[A-Z][a-z]{0,8}$")  # one word, title case, at most nine letters

PARTS = ("chords", "bass", "melody", "arp")
DESTS = (
    [f"{p}{f}" for f in ("Velocity", "Length", "Octave") for p in PARTS]
    + ["strum", "swing"]
    + [f"motion{m}{f}" for m in (1, 2) for f in ("Speed", "Phase", "Swing", "Depth")]
)

# What a route reads its macro through: [x, y, tension, segment] points, x the macro's travel, y what it
# sends. Each sends 0 at rest.
RESPONSES = {
    "third": [[0, 0, 0, "hold"], [0.3, 1, 0, "hold"]],  # nothing, then all of it past 30% of the travel
    "top": [[0, 0, 0, "hold"], [0.6, 1, 0, "hold"]],  # nothing, then all of it past 60% of the travel
}

# The Motion modulators' settings, as the song's "play" object names them (core/include/lg/params.h).
SHAPES = ("Sine", "Triangle", "Ramp up", "Ramp down", "Square", "Steps", "Custom", "Drift", "ADSR")
LENGTHS = ("32 bars", "16 bars", "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32")
MODES = ("Sync", "Retrig")
FEELS = ("Straight", "Dotted", "Triplet")

# Preset file name -> its eight macros, "Name: destination amount [response], ...".
TABLE = {
    # Garage
    "01-neon-pivot": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Bounce: bassLength -0.65",
        "Spread: strum 1, arpOctave 0.5 top",
        "Sub: bassLength 1, bassOctave -0.5 top",
        "Focus: chordsVelocity -0.6",
        "Low: melodyOctave -0.5 third, melodyLength -0.7, chordsVelocity -0.4",
        "Hold: chordsLength 1",
        "Swing: swing 1",
    ],
    "02-velvet-rewind": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Bump: bassLength -0.65",
        "Stab: chordsLength -0.75",
        "Strum: strum 1",
        "Sub: bassLength 1, bassOctave -0.5 top",
        "Loose: motion1Depth 1",
        "Pump: motion2Depth 1",
        "Shuffle: swing 1, strum 0.5",
    ],
    # Pop
    "03-golden-lift": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Build: motion2Depth 1",
        "Sparkle: arpOctave 0.5 third, chordsLength -0.5",
        "Focus: chordsVelocity -0.6",
        "Loose: motion1Depth 1",
    ],
    "04-glass-parade": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Glide: bassLength 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Gate: motion1Depth 1",
        "Build: motion2Depth 1",
        "Lazy: swing 1, strum 1",
    ],
    "05-harbor-lights": [
        "Shine: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Focus: chordsVelocity -0.6",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Pulse: motion2Depth 1",
        "Loose: motion1Depth 1",
        "Shuffle: swing 1, strum 0.5",
    ],
    # House
    "06-sunday-hands": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Pump: motion1Depth 1",
        "Strum: strum 1",
        "Bloom: chordsLength 1",
        "Bounce: bassLength -0.65",
        "Glide: bassLength 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Shuffle: swing 1, strum 0.5",
    ],
    "07-mirrorball-circle": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Glide: bassLength 1",
        "Strum: strum 1",
        "Build: motion1Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Swing: swing 1",
    ],
    "08-basement-glow": [
        "Glow: chordsLength 1, strum 0.6",
        "Rise: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Bounce: bassLength -0.65",
        "Sub: bassLength 1, bassOctave -0.5 top",
        "Pulse: motion1Depth 1",
        "Skip: motion2Depth 1",
        "Focus: chordsVelocity -0.5",
        "Swing: swing 1",
    ],
    "09-indigo-hours": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Sub: bassLength 1, bassOctave -0.5 top",
        "Chop: motion2Depth 1",
        "Focus: chordsVelocity -0.6",
        "Sparkle: arpOctave 0.5 third, chordsLength -0.5",
        "Loose: motion1Depth 1",
    ],
    "10-copper-sunrise": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Bounce: bassLength -0.65",
        "Strum: strum 1",
        "Sub: bassLength 1, bassOctave -0.5 top",
        "Pulse: motion1Depth 1",
        "Build: motion2Depth 1",
        "Hold: chordsLength 1",
        "Shuffle: swing 1, strum 0.5",
    ],
    "11-red-earth-ritual": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Skip: motion2Depth 1",
        "Bounce: bassLength -0.65",
        "Glide: bassLength 1",
        "Strum: strum 1",
        "Build: motion1Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Swing: swing 1",
    ],
    # Trance, techno, drum and bass, drill
    "12-gated-horizon": [
        "Gate: motion1Depth 1",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Strum: strum 1",
        "Bounce: bassLength -0.65",
        "Glide: bassLength 1",
        "Build: motion2Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Shuffle: swing 1, strum 0.5",
    ],
    "13-pole-star": [
        "Gate: motion1Depth 1",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Focus: chordsVelocity -0.6",
        "Build: motion2Depth 1",
        "Drop: bassOctave -0.5 third, chordsVelocity -0.7",
        "Swing: swing 1",
    ],
    "14-dub-pressure": [
        "Rise: chordsOctave 0.5 third, arpOctave 0.5 top",
        "Throb: motion1Depth 1",
        "Bounce: bassLength -0.65",
        "Strum: strum 1",
        "Sub: bassLength 1, bassOctave -0.5 top",
        "Build: motion2Depth 1",
        "Hold: chordsLength 1",
        "Swing: swing 1",
    ],
    "15-obsidian-drop": [
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Roll: bassLength -0.65",
        "Stab: chordsLength -0.75",
        "Pulse: motion1Depth 1",
        "Build: motion2Depth 1",
        "Hold: chordsLength 1",
        "Shuffle: swing 1, strum 0.5",
    ],
    "16-quartz-roller": [
        "Rise: chordsOctave 0.5 third, arpOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Roll: bassLength -0.65",
        "Gallop: motion1Depth 1",
        "Drop: bassOctave -0.5 third, chordsVelocity -0.7",
        "Build: motion2Depth 1",
        "Spread: strum 1, arpOctave 0.5 top",
        "Swing: swing 1",
    ],
    "17-rain-on-glass": [
        "Rain: motion2Depth 1",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Roll: bassLength -0.65",
        "Sub: bassLength 1, bassOctave -0.5 top",
        "Haze: motion1Depth 1",
        "Focus: chordsVelocity -0.6",
        "Shuffle: swing 1, strum 0.5",
    ],
    "18-soft-focus": [
        "Bloom: motion2Depth 1",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Roll: bassLength -0.65",
        "Sub: bassLength 1, bassOctave -0.5 top",
        "Haze: motion1Depth 1",
        "Soft: chordsVelocity -0.6",
        "Shuffle: swing 1, strum 0.5",
    ],
    "19-concrete-minor": [
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Low: melodyOctave -0.5 third, chordsVelocity -0.6",
        "Bounce: bassLength -0.65",
        "Chop: motion1Depth 1",
        "Skip: motion2Depth 1",
        "Swing: swing 1",
    ],
    # Neo-soul, lo-fi, ambient
    "20-honey-turnaround": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Glide: bassLength 1",
        "Chop: motion2Depth 1",
        "Loose: motion1Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Lazy: swing 1, strum 1",
    ],
    "21-lavender-detour": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Bloom: motion2Depth 1",
        "Deep: bassOctave -0.5 third, chordsVelocity -0.6",
        "Focus: chordsVelocity -0.6",
        "Sparkle: arpOctave 0.5 third, chordsLength -0.5",
        "Haze: motion1Depth 1",
    ],
    "22-dusty-ninths": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Drop: bassLength -0.5, bassOctave -0.5 top",
        "Chop: motion2Depth 1",
        "Low: melodyOctave -0.5 third, chordsVelocity -0.6",
        "Focus: chordsVelocity -0.6",
        "Dust: motion1Depth 1",
    ],
    "23-tape-weather": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Glide: bassLength 1",
        "Chop: motion2Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Focus: chordsVelocity -0.6",
        "Tape: motion1Depth 1",
    ],
    "24-glacier-hymn": [
        "Shimmer: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Pluck: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Bloom: motion2Depth 1",
        "Deep: chordsVelocity -0.5, bassOctave -0.5 top",
        "Strum: strum 1",
        "Focus: melodyVelocity 0.5, chordsVelocity -0.4",
        "Drift: motion1Depth 1",
    ],
    # Essentials
    "25-essentials-classic-pop": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Build: motion2Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Strum: strum 1",
        "Sparkle: arpOctave 0.5 third, chordsLength -0.5",
        "Loose: motion1Depth 1",
    ],
    "26-essentials-modern-dark-pop": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Sub: bassLength 1, bassOctave -0.5 top",
        "Build: motion2Depth 1",
        "Focus: chordsVelocity -0.6",
        "Low: melodyOctave -0.5 third, chordsVelocity -0.6",
        "Loose: motion1Depth 1",
    ],
    "27-essentials-classic-house": [
        "Pump: motion1Depth 1",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bloom: chordsLength 1, strum 0.4",
        "Bounce: bassLength -0.65",
        "Glide: bassLength 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Swing: swing 0.86",
    ],
    "28-essentials-deep-house": [
        "Glow: chordsLength 1, strum 0.6",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Low: melodyOctave -0.5 third, chordsVelocity -0.6",
        "Pulse: motion1Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Swing: swing 0.78",
    ],
    "29-essentials-uk-garage": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Skip: motion1Depth 1",
        "Stab: chordsLength -0.75",
        "Bump: bassLength -0.65",
        "Sub: bassLength 1, bassOctave -0.5 top",
        "Strum: strum 1",
        "Pump: motion2Depth 1",
        "Swing: swing 0.66",
    ],
    "30-essentials-melodic-techno": [
        "Gate: motion1Depth 1",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Build: motion2Depth 1",
        "Hold: chordsLength 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Focus: chordsVelocity -0.6",
        "Lazy: swing 1, strum 1",
    ],
    "31-essentials-dark-trap": [
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Skip: motion2Depth 1",
        "Focus: chordsVelocity -0.6",
        "Hold: chordsLength 1",
        "Loose: motion1Depth 1",
    ],
    "32-essentials-boom-bap": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bump: bassLength -0.65",
        "Low: melodyOctave -0.5 third, chordsVelocity -0.6",
        "Chop: motion2Depth 1",
        "Loose: motion1Depth 1",
        "Strum: strum 1",
        "Swing: swing 0.62",
    ],
    "33-essentials-lofi-cozy": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Warm: chordsLength 1",
        "Chop: motion2Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Focus: chordsVelocity -0.6",
        "Haze: motion1Depth 1",
    ],
    "34-essentials-neo-soul": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bump: bassLength -0.65",
        "Low: melodyOctave -0.5 third, chordsVelocity -0.6",
        "Chop: motion2Depth 1",
        "Loose: motion1Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Swing: swing 0.7",
    ],
    "35-essentials-nu-disco": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Strum: strum 1",
        "Pump: motion1Depth 1",
        "Hold: chordsLength 1",
        "Bounce: bassLength -0.8",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Swing: swing 0.88",
    ],
    "36-essentials-amapiano": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Bounce: bassLength -0.65",
        "Stab: chordsLength -0.75",
        "Skip: motion2Depth 1",
        "Loose: motion1Depth 1",
        "Hold: chordsLength 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Swing: swing 0.8",
    ],
    "37-essentials-synthwave": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Gallop: motion2Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Strum: strum 1",
        "Sparkle: arpOctave 0.5 third, chordsLength -0.5",
        "Loose: motion1Depth 1",
    ],
    "38-essentials-liquid-dnb": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Roll: bassLength -0.65",
        "Chop: motion2Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Focus: chordsVelocity -0.6",
        "Sparkle: arpOctave 0.5 third, chordsLength -0.5",
        "Loose: motion1Depth 1",
    ],
    "39-essentials-indie-guitar": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Mute: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Build: motion2Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Low: melodyOctave -0.5 third, chordsVelocity -0.6",
        "Focus: chordsVelocity -0.6",
        "Loose: motion1Depth 1",
    ],
    "40-essentials-warm-ambient": [
        "Bloom: chordsLength 1",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Pluck: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Glide: bassLength 1",
        "Drift: motion1Depth 1",
        "Breathe: motion2Depth 1",
        "Swing: swing 1",
    ],
    # Long bridges
    "41-longbridge-pop-middle8": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Build: motion2Depth 1",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Low: melodyOctave -0.5 third, chordsVelocity -0.6",
        "Focus: chordsVelocity -0.6",
        "Loose: motion1Depth 1",
    ],
    "42-longbridge-club-16bar": [
        "Build: motion2Depth 1",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Pump: motion1Depth 1",
        "Stab: chordsLength -0.75",
        "Bloom: chordsLength 1, strum 0.4",
        "Focus: chordsVelocity -0.6",
        "Glide: bassLength 1",
        "Swing: swing 1",
    ],
    "43-longbridge-chromatic-soul": [
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Stab: chordsLength -0.75",
        "Walk: bassLength -0.65",
        "Chop: motion2Depth 1",
        "Low: melodyOctave -0.5 third, chordsVelocity -0.6",
        "Drop: chordsVelocity -0.5, bassOctave -0.5 top",
        "Strum: strum 1",
        "Loose: motion1Depth 1",
    ],
    "44-longbridge-cinematic-mod": [
        "Swell: motion1Depth 1",
        "Lift: melodyOctave 0.5 third, chordsOctave 0.5 top",
        "Bloom: chordsLength 1",
        "Pluck: chordsLength -0.75",
        "Bounce: bassLength -0.65",
        "Breathe: motion2Depth 1",
        "Deep: chordsVelocity -0.5, bassOctave -0.5 top",
        "Swing: swing 1",
    ],
}

# Preset file name -> {modulator: "Shape | Length | Mode [| Feel]: destination amount [response], ..."}. The
# modulator rests at depth 0; a macro in TABLE routes to its depth ("motion1Depth 1").
MOTION = {
    "02-velvet-rewind": {
        1: "Drift | 1/16 | Sync: chordsVelocity 1",
        2: "Square | 1/16 | Sync: chordsVelocity -0.6",
    },
    "03-golden-lift": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.8",
    },
    "04-glass-parade": {
        1: "Square | 1/16 | Sync: chordsLength -0.85",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.6",
    },
    "05-harbor-lights": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Square | 1/8 | Sync: chordsVelocity -0.5",
    },
    "06-sunday-hands": {
        1: "Square | 1/8 | Sync: chordsVelocity -0.5",
    },
    "07-mirrorball-circle": {
        1: "Ramp up | 4 bars | Retrig: chordsVelocity 0.5, bassVelocity 0.4",
    },
    "08-basement-glow": {
        1: "Square | 1/16 | Sync: chordsVelocity -0.6",
        2: "Square | 1/16 | Sync | Triplet: bassLength -0.8",
    },
    "09-indigo-hours": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Square | 1/8 | Sync | Dotted: chordsLength -0.85",
    },
    "10-copper-sunrise": {
        1: "Square | 1/16 | Sync: chordsVelocity -0.6",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 1",
    },
    "11-red-earth-ritual": {
        1: "Ramp up | 4 bars | Retrig: chordsVelocity 0.5, bassVelocity 0.4",
        2: "Square | 1/16 | Sync | Triplet: bassLength -0.8",
    },
    "12-gated-horizon": {
        1: "Square | 1/16 | Sync: chordsVelocity -0.6",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.8",
    },
    "13-pole-star": {
        1: "Square | 1/16 | Sync: chordsLength -0.85",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.5, bassVelocity 0.4",
    },
    "14-dub-pressure": {
        1: "Square | 1/16 | Sync: chordsVelocity -0.6",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.5, bassVelocity 0.4",
    },
    "15-obsidian-drop": {
        1: "Square | 1/16 | Sync: chordsVelocity -0.6",
        2: "Ramp up | 4 bars | Retrig: bassVelocity 0.8",
    },
    "16-quartz-roller": {
        1: "Square | 1/16 | Sync | Triplet: bassLength -0.8",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.8",
    },
    "17-rain-on-glass": {
        1: "Drift | 1/16 | Sync: chordsLength 0.8",
        2: "Square | 1/16 | Sync: chordsLength -0.85",
    },
    "18-soft-focus": {
        1: "Drift | 1/16 | Sync: chordsLength 0.8",
        2: "Ramp up | 4 bars | Retrig: chordsLength 0.8",
    },
    "19-concrete-minor": {
        1: "Square | 1/16 | Sync: chordsLength -0.85",
        2: "Square | 1/16 | Sync | Triplet: bassLength -0.8",
    },
    "20-honey-turnaround": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Square | 1/8 | Sync | Dotted: chordsLength -0.85",
    },
    "21-lavender-detour": {
        1: "Drift | 1/16 | Sync: chordsLength 0.8",
        2: "Ramp up | 4 bars | Retrig: chordsLength 0.8",
    },
    "22-dusty-ninths": {
        1: "Drift | 1/16 | Sync: chordsLength 0.8",
        2: "Square | 1/8 | Sync | Dotted: chordsLength -0.85",
    },
    "23-tape-weather": {
        1: "Drift | 1/16 | Sync: chordsLength 0.8",
        2: "Square | 1/8 | Sync | Dotted: chordsLength -0.85",
    },
    "24-glacier-hymn": {
        1: "Drift | 1/16 | Sync: chordsLength 0.8",
        2: "Ramp up | 4 bars | Retrig: chordsLength 0.8",
    },
    "25-essentials-classic-pop": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.6",
    },
    "26-essentials-modern-dark-pop": {
        1: "Drift | 1/16 | Sync: chordsVelocity 1",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.6",
    },
    "27-essentials-classic-house": {
        1: "Square | 1/8 | Sync: chordsVelocity -0.5",
    },
    "28-essentials-deep-house": {
        1: "Square | 1/16 | Sync: chordsVelocity -0.6",
    },
    "29-essentials-uk-garage": {
        1: "Square | 1/16 | Sync | Triplet: bassLength -0.8",
        2: "Square | 1/16 | Sync: chordsVelocity -0.6",
    },
    "30-essentials-melodic-techno": {
        1: "Square | 1/16 | Sync: chordsLength -0.85",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.6",
    },
    "31-essentials-dark-trap": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Square | 1/16 | Sync | Triplet: bassLength -0.8",
    },
    "32-essentials-boom-bap": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Square | 1/8 | Sync | Dotted: chordsLength -0.85",
    },
    "33-essentials-lofi-cozy": {
        1: "Drift | 1/16 | Sync: chordsLength 0.8",
        2: "Square | 1/8 | Sync | Dotted: chordsLength -0.85",
    },
    "34-essentials-neo-soul": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Square | 1/8 | Sync | Dotted: chordsLength -0.85",
    },
    "35-essentials-nu-disco": {
        1: "Square | 1/8 | Sync: chordsVelocity -0.5",
    },
    "36-essentials-amapiano": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Square | 1/8 | Sync | Dotted: chordsLength -0.85",
    },
    "37-essentials-synthwave": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Square | 1/16 | Sync | Triplet: bassLength -0.8",
    },
    "38-essentials-liquid-dnb": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Square | 1/16 | Sync: chordsLength -0.85",
    },
    "39-essentials-indie-guitar": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.6",
    },
    "40-essentials-warm-ambient": {
        1: "Drift | 1/16 | Sync: chordsLength 0.8",
        2: "Square | 2 bars | Sync: chordsVelocity 0.5",
    },
    "41-longbridge-pop-middle8": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.6",
    },
    "42-longbridge-club-16bar": {
        1: "Square | 1/8 | Sync: chordsVelocity -0.5",
        2: "Ramp up | 4 bars | Retrig: chordsVelocity 0.5, bassVelocity 0.4",
    },
    "43-longbridge-chromatic-soul": {
        1: "Drift | 1/16 | Sync: chordsVelocity 0.8",
        2: "Square | 1/8 | Sync | Dotted: chordsLength -0.85",
    },
    "44-longbridge-cinematic-mod": {
        1: "Ramp up | 4 bars | Retrig: chordsLength 0.8",
        2: "Square | 2 bars | Sync: chordsVelocity 0.5",
    },
}


def evaluate(points, x):
    """A response's value at x, as hba::dsp::evaluateMap reads it (enough of it to check where it rests)."""
    if x <= points[0][0]:
        return points[0][1]
    if x >= points[-1][0]:
        return points[-1][1]
    for a, b in zip(points, points[1:]):
        if a[0] <= x < b[0]:
            if a[3] == "hold":
                return a[1]
            return a[1] + (b[1] - a[1]) * (x - a[0]) / (b[0] - a[0])
    return points[-1][1]


def parse_routes(text):
    """'dest amount [response], ...' -> [(dest, amount, response or None), ...]."""
    out = []
    for route in filter(None, (r.strip() for r in text.split(","))):
        words = route.split()
        response = words.pop() if len(words) == 3 else None
        dest, amount = words
        out.append((dest, float(amount), response))
    return out


def parse(line):
    """'Name: dest amount [response], ...' -> (name, routes)."""
    name, _, routes = line.partition(":")
    return name.strip(), parse_routes(routes)


def parse_motion(text):
    """'Shape | Length | Mode [| Feel]: routes' -> (settings, routes)."""
    head, _, routes = text.partition(":")
    fields = [f.strip() for f in head.split("|")]
    settings = {"shape": fields[0], "mode": fields[2], "length": fields[1],
                "feel": fields[3] if len(fields) > 3 else "Straight", "depth": 0.0}
    return settings, parse_routes(routes)


def entry(source, dest, amount, response):
    out = {"source": source, "dest": dest, "amount": amount}
    if response:
        out["map"] = RESPONSES[response]
    return out


def build(preset, lines, motions=None):
    """The preset with these macros: each macro's routes in turn, a modulator's own routes after the macro that
    opens it, the modulators set up at depth 0 in "play", the macros' names, and every macro at 0."""
    motions = motions or {}
    macros = [parse(line) for line in lines]
    parsed = {m: parse_motion(text) for m, text in motions.items()}
    matrix, placed = [], set()
    for k, (_, routes) in enumerate(macros, 1):
        for dest, amount, response in routes:
            matrix.append(entry(f"Macro {k}", dest, amount, response))
        for dest, _, _ in routes:
            m = int(dest[6]) if dest.startswith("motion") and dest.endswith("Depth") else 0
            if m in parsed and m not in placed:
                placed.add(m)
                matrix += [entry(f"Motion {m}", d, a, r) for d, a, r in parsed[m][1]]
    for m in sorted(set(parsed) - placed):  # a modulator no macro opens: the check reports it
        matrix += [entry(f"Motion {m}", d, a, r) for d, a, r in parsed[m][1]]

    out = {k: v for k, v in preset.items() if not re.fullmatch(r"macro[1-8]", k)}
    play = dict(out.get("play", {}))
    play.pop("motion", None)
    if parsed:
        play["motion"] = [parsed[m][0] if m in parsed else {} for m in (1, 2)]
    if play:
        out["play"] = play
    else:
        out.pop("play", None)
    out["modMatrix"] = matrix
    out["macroNames"] = [name for name, _ in macros]
    return out


def problems(path, lines, motions):
    preset = json.loads(path.read_text())
    if len(lines) != MACROS:
        return [f"{len(lines)} macros, not {MACROS}"]
    out = []
    opened = set()
    routes_of = [(f"macro {k} ({name})", routes, 0.0) for k, (name, routes) in enumerate(map(parse, lines), 1)]
    for m, text in (motions or {}).items():
        settings, routes = parse_motion(text)
        routes_of.append((f"Motion {m}", routes, 0.5))
        for key, choices in (("shape", SHAPES), ("length", LENGTHS), ("mode", MODES), ("feel", FEELS)):
            if settings[key] not in choices:
                out.append(f"Motion {m}: no {key} {settings[key]!r}")
    for k, (name, _) in enumerate(map(parse, lines), 1):
        if not NAME.match(name):
            out.append(f"macro {k} name {name!r} is not one title-case word of at most nine letters")
    for label, routes, rest in routes_of:
        if not routes:
            out.append(f"{label} moves nothing")
        for dest, amount, response in routes:
            if dest not in DESTS:
                out.append(f"{label}: no destination {dest!r}")
            if not 1e-4 < abs(amount) <= 1.0:
                out.append(f"{label}: amount {amount} for {dest}")
            if response and response not in RESPONSES:
                out.append(f"{label}: no response {response!r}")
            elif response and evaluate(RESPONSES[response], rest) != 0:
                out.append(f"{label}: response {response!r} sends something at rest")
            if label.startswith("macro") and dest.startswith("motion") and dest.endswith("Depth"):
                opened.add(int(dest[6]))
    for m in motions or {}:
        if m not in opened:
            out.append(f"Motion {m} is set up but no macro opens its depth")
    built = build(preset, lines, motions)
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
    errors += [f"{stem}: Motion for a preset not in the table" for stem in MOTION if stem not in TABLE]
    params = (ROOT / "core" / "src" / "param_table.h").read_text()
    errors += [f"destination {d!r} is not in core/src/param_table.h" for d in DESTS if f'"{d}"' not in params]
    for stem, path in paths.items():
        if stem not in TABLE:
            continue
        if rewrite:
            built = build(json.loads(path.read_text()), TABLE[stem], MOTION.get(stem))
            path.write_text(json.dumps(built, indent=4) + "\n")  # the layout clang-format gives JSON
        errors += [f"{stem}: {p}" for p in problems(path, TABLE[stem], MOTION.get(stem))]
    if errors:
        raise SystemExit("\n".join(errors))
    print(f"{len(paths)} presets {'rewritten' if rewrite else 'checked'}: eight macros each, as the table has them")


if __name__ == "__main__":
    main()
