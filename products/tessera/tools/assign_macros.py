#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Canonical 8-macro assignment & audit for Tessera's 36 factory presets.

Usage:
  python3 tools/assign_macros.py --check     # verify all 36 presets match canonical macros & leave >= 8 free slots
  python3 tools/assign_macros.py --rewrite   # rewrite macroNames + macro routes into presets
"""

import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import WORD, line_routes, main, names_of, own_routes, parse, set_macros  # noqa: E402  # standalone CLI bootstrap

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
SLOTS = 32
FREE = 8

VALID_DESTS = {
    "cursorX",
    "cursorY",
    "radius",
    "orbitDepth",
    "orbitRate",
    "pitchLock",
    "grainSizeMs",
    "density",
    "smoothness",
    "grainPitch",
    "shimmer",
    "stereoSpread",
    "attackSnap",
    "jitter",
    "reverseProb",
    "filterCutoff",
    "filterRes",
    "filterShape",
    "filterEnvAmt",
    "warmth",
    "subLevel",
    "subSplitHz",
    "ampAttack",
    "ampRelease",
    "haloMix",
    "haloDecay",
    "haloDamp",
    "haloShimmer",
    "haloWidth",
    "outputGain",
    "motion",
    "mod1Depth",
    "mod2Depth",
    "mod3Depth",
    "mod4Depth",
}

# On bright notes the cutoff starts above most of the spectrum. Reach it before halfway.
RESPONSES = {
    "quick": [[0.0, 0.0, 0.0, "line"], [0.5, 0.75, 0.0, "line"], [1.0, 1.0, 0.0, "line"]],
}

# All macros rest at zero. Output trims balance added drive, sub or resonance.
TABLE = {
    "00-init": [
        "Horizon: cursorX 0.45",
        "Altitude: cursorY 0.45",
        "Bloom: radius 0.45, orbitDepth 0.38",
        "Grain: grainSizeMs 0.40, density 0.35",
        "Filter: filterCutoff -0.62",
        "Warmth: warmth 0.48, outputGain -0.13",
        "Sub: subLevel 0.42, outputGain -0.10",
        "Halo: haloMix 0.55, haloShimmer 0.38",
    ],
    # Cinema (7)
    "01-glacial-choir": [
        "Formant: cursorX 0.50",
        "Air: cursorY 0.45, filterCutoff 0.32",
        "Orbit: orbitDepth 0.50, radius 0.35",
        "Shimmer: shimmer 0.55, haloShimmer 0.40",
        "Cloud: density 0.45, stereoSpread 0.35",
        "Silk: smoothness 0.40, grainSizeMs 0.35",
        "Anchor: subLevel 0.45, warmth 0.30",
        "Cathedral: haloMix 0.45, haloDecay 0.45",
    ],
    "02-bowed-obsidian": [
        "Bow: cursorX 0.48, warmth 0.30",
        "Glass: cursorY 0.52",
        "Tone: filterCutoff 0.55, filterRes 0.25",
        "Swell: ampAttack 0.45, orbitDepth 0.40",
        "Density: density 0.45, radius 0.35",
        "Shimmer: shimmer 0.45",
        "Weight: subLevel 0.42, outputGain -0.10",
        "Space: haloMix 0.52, haloDecay 0.40",
    ],
    "03-solstice-harp": [
        "Pluck: attackSnap 0.21, grainSizeMs -0.36",
        "Terrain: cursorX 0.48, cursorY 0.35",
        "Bloom: radius 0.45, stereoSpread 0.40",
        "Sparkle: shimmer 0.52, haloShimmer 0.45",
        "Grain: grainSizeMs 0.42, density 0.38",
        "Warmth: warmth 0.45, outputGain -0.11",
        "Tail: ampRelease 0.90, haloDecay 0.48",
        "Halo: haloMix 0.43, haloDecay 0.36",
    ],
    "04-frozen-cathedral": [
        "Crystal: cursorX 0.52",
        "Drift: orbitDepth 0.55, orbitRate 0.35",
        "Spread: stereoSpread 0.45, radius 0.42",
        "Filter: filterCutoff -0.60",
        "Shimmer: shimmer 0.50, haloShimmer 0.45",
        "Reverse: reverseProb 0.55",
        "Sub: subLevel 0.48",
        "Vault: haloMix 0.45, haloDecay 0.50",
    ],
    "05-rain-on-glass": [
        "Texture: cursorX 0.50, cursorY 0.45",
        "Scatter: radius 0.55, jitter 0.40",
        "Reverse: reverseProb 0.55",
        "Filter: filterCutoff 0.55, filterRes 0.30",
        "Pitch: pitchLock -0.64",
        "Shimmer: shimmer 0.75, haloShimmer 0.54",
        "Warmth: warmth 0.48, outputGain -0.07",
        "Mist: haloMix 0.50, haloDecay 0.48",
    ],
    "06-velvet-horizon": [
        "Horizon: cursorX 0.50, filterCutoff 0.45",
        "Texture: cursorY 0.48",
        "Orbit: orbitDepth 0.50, radius 0.35",
        "Drive: warmth 0.52, filterRes 0.25, outputGain -0.12",
        "Motion: mod1Depth 0.55, filterCutoff -0.45",
        "Size: grainSizeMs 0.45, smoothness 0.35",
        "Anchor: subLevel 0.52",
        "Halo: haloMix 0.52, haloWidth 0.38",
    ],
    "07-astral-koto": [
        "Bright: filterCutoff 0.52, cursorX 0.32, outputGain -0.12",
        "Resonate: filterRes 0.42, filterCutoff -0.20, outputGain -0.14",
        "Snap: attackSnap 0.45, cursorY 0.40",
        "Fifth: shimmer 0.55, haloShimmer 0.42",
        "Swarm: density 0.45, radius 0.40",
        "Warmth: warmth 0.48, outputGain -0.14",
        "Release: ampRelease 0.92, haloDecay 0.52",
        "Space: haloMix 0.52, haloDecay 0.42",
    ],
    # DnB (6)
    "08-neuro-voronoi-reese": [
        "Morph: filterCutoff 0.52, cursorX 0.42",
        "Notch: filterRes 0.50, filterShape 0.50, filterCutoff -0.37",
        "Grit: warmth 0.55",
        "Motion: orbitDepth 0.55, orbitRate 0.42",
        "Grain: grainSizeMs -0.35, density 0.40",
        "Wide: stereoSpread 0.55, radius 0.38",
        "Sub: subLevel 0.39, outputGain -0.08",
        "Room: haloMix 0.63, haloDamp -0.40",
    ],
    "09-liquid-silk-pad": [
        "Tone: filterCutoff -0.58",
        "Vowel: cursorX 0.52, cursorY 0.40",
        "Orbit: orbitDepth 0.48, radius 0.38, outputGain -0.16",
        "Shimmer: shimmer 0.48, haloShimmer 0.38",
        "Silk: smoothness 0.42, stereoSpread 0.38",
        "Warmth: warmth 0.45, outputGain -0.10",
        "Sub: subLevel 0.48",
        "Halo: haloMix 0.50, haloDecay 0.42",
    ],
    "10-halftime-sub-monolith": [
        "Cutoff: filterCutoff 0.58",
        "Growl: warmth 0.55, filterRes 0.35",
        "Terrain: cursorX 0.50, cursorY 0.42",
        "Churn: orbitDepth 0.52, orbitRate 0.40",
        "Grain: grainSizeMs 0.40, density 0.40",
        "Split: subSplitHz 0.78, subLevel -0.40",
        "Weight: subLevel 0.35",
        "Dark: haloMix 0.64, haloDecay 0.40, haloDamp -0.44",
    ],
    "11-jungle-glass-stabs": [
        "Shade: filterCutoff -0.87 quick, filterEnvAmt -0.35",
        "Tine: cursorX 0.52, attackSnap 0.35",
        "Grit: warmth 0.49, filterRes 0.35, outputGain -0.16",
        "Orbit: orbitDepth 0.50, radius 0.38",
        "Size: grainSizeMs 0.42, density 0.38",
        "Width: stereoSpread 0.48",
        "Sub: subLevel 0.44, outputGain -0.06",
        "Dub: haloMix 0.50, haloDecay 0.45",
    ],
    "12-bristol-fog-bass": [
        "Vowel: filterCutoff 0.52, filterShape 0.52",
        "Res: filterRes 0.48",
        "Drive: warmth 0.55",
        "Slide: cursorX 0.52, cursorY 0.42",
        "Orbit: orbitDepth 0.50, orbitRate 0.38",
        "Wide: stereoSpread 0.48, radius 0.38",
        "Sub: subLevel 0.39, outputGain -0.07",
        "Fog: haloMix 0.64, haloDecay 0.50",
    ],
    "13-fracture-roller": [
        "Wobble: mod1Depth 0.55, filterCutoff 0.35",
        "Snarl: filterRes 0.48, warmth 0.48, outputGain -0.14",
        "Terrain: cursorX 0.52, cursorY 0.45",
        "Swarm: density 0.45, radius 0.42",
        "Snap: attackSnap 0.48, grainSizeMs -0.32",
        "Width: stereoSpread 0.50, haloWidth 0.34",
        "Sub: subLevel 0.40, outputGain -0.10",
        "Space: haloMix 0.62, haloDecay 0.38",
    ],
    # IDM (6)
    "14-micro-crystal-loom": [
        "Micro: grainSizeMs 0.50, density 0.35",
        "Terrain: cursorX 0.52, cursorY 0.48",
        "Spiral: orbitDepth 0.52, radius 0.45",
        "Prism: shimmer 0.52, haloShimmer 0.45",
        "Filter: filterCutoff -0.72 quick",
        "Reverse: reverseProb 0.55",
        "Jitter: jitter 0.50",
        "Halo: haloMix 0.48, haloDecay 0.45",
    ],
    "15-pendulum-droplets": [
        "Swing: orbitDepth 0.52, radius 0.45",
        "Wood: cursorX 0.52, cursorY 0.48",
        "Comb: filterCutoff 0.50, filterRes 0.45",
        "Snap: attackSnap 0.45, jitter 0.40",
        "Pitch: pitchLock -0.45",
        "Shimmer: shimmer 0.52",
        "Warmth: warmth 0.44, outputGain -0.13",
        "Space: haloMix 0.50, haloDecay 0.45",
    ],
    "16-reverse-porcelain": [
        "Backwards: reverseProb -0.55, cursorX 0.42",
        "Cloud: radius 0.52, density 0.40",
        "Tone: filterCutoff -0.66",
        "Shimmer: shimmer 0.52, haloShimmer 0.42",
        "Size: grainSizeMs 0.48, smoothness 0.35",
        "Warmth: warmth 0.49, outputGain -0.12",
        "Sub: subLevel 0.48",
        "Halo: haloMix 0.48, haloDecay 0.45",
    ],
    "17-extrema-polyrhythm": [
        "Steps: mod1Depth 0.55, mod2Depth 0.45",
        "Cutoff: filterCutoff -0.62, filterRes 0.38",
        "Terrain: cursorX 0.48, cursorY 0.48",
        "Snap: attackSnap 0.45, grainSizeMs 0.42",
        "Scatter: radius 0.48, jitter 0.42",
        "Shimmer: shimmer 0.50",
        "Sub: subLevel 0.36, outputGain -0.11",
        "Halo: haloMix 0.48, haloDecay 0.42",
    ],
    "18-metallic-origami": [
        "Fold: filterCutoff -0.15, filterShape 0.16",
        "Metal: cursorX 0.52, cursorY 0.48",
        "Grain: grainSizeMs 0.48, density 0.42",
        "Orbit: orbitDepth 0.52, radius 0.45",
        "Drive: warmth 0.48, outputGain -0.16",
        "Reverse: reverseProb 0.55",
        "Sub: subLevel 0.48",
        "Halo: haloMix 0.50, haloDecay 0.45",
    ],
    "19-rain-marimba": [
        "Mallet: attackSnap 0.12, filterCutoff -0.84 quick, filterEnvAmt 0.12",
        "Forest: cursorX 0.52, cursorY 0.48",
        "Rain: radius 0.50, density 0.42",
        "Sparkle: shimmer 0.52, haloShimmer 0.40",
        "Warmth: warmth 0.48, outputGain -0.14",
        "Jitter: jitter 0.48, stereoSpread 0.42",
        "Sub: subLevel 0.48",
        "Air: haloMix 0.50, haloDecay 0.45",
    ],
    # Club (5)
    "20-ukg-velvet-chords": [
        "Filter: filterCutoff -0.80 quick, filterEnvAmt -0.35",
        "Tine: cursorX 0.50, cursorY 0.40",
        "Warmth: warmth 0.49, filterRes 0.28, outputGain -0.16",
        "Punch: attackSnap 0.45, ampRelease 0.40",
        "Orbit: orbitDepth 0.45, radius 0.38",
        "Width: stereoSpread 0.48",
        "Sub: subLevel 0.50",
        "Club: haloMix 0.48, haloDecay 0.38",
    ],
    "21-warehouse-sub-chord": [
        "Open: filterCutoff 0.58, filterEnvAmt 0.35",
        "Res: filterRes 0.48",
        "Grit: warmth 0.46, outputGain -0.14",
        "Terrain: cursorX 0.50, cursorY 0.45",
        "Bloom: radius 0.48, orbitDepth 0.45",
        "Width: stereoSpread 0.52",
        "Sub: subLevel 0.42, outputGain -0.10",
        "Hall: haloMix 0.48, haloDecay 0.45",
    ],
    "22-garage-tine-organ": [
        "Mellow: filterCutoff -0.89 quick, filterEnvAmt -0.24",
        "Click: grainSizeMs -0.32, cursorX 0.30",
        "Drive: warmth 0.49, filterRes 0.30, outputGain -0.16",
        "Glide: cursorY -0.48, radius 0.46",
        "Choir: shimmer 0.48",
        "Width: stereoSpread 0.48",
        "Sub: subLevel 0.40, outputGain -0.10",
        "Room: haloMix 0.48, haloDecay 0.38",
    ],
    "23-melodic-techno-lead": [
        "Cutoff: filterCutoff -0.57",
        "Acid: filterRes 0.48, warmth 0.48, outputGain -0.17",
        "Pulse: mod1Depth 0.52, filterCutoff -0.32, filterRes 0.20",
        "Bow: cursorX 0.42, cursorY 0.35, outputGain -0.13",
        "Octave: shimmer 0.50",
        "Size: grainSizeMs 0.42, density 0.40",
        "Sub: subLevel 0.37, outputGain -0.16",
        "Arena: haloMix 0.52, haloDecay 0.48",
    ],
    "24-deep-house-plume": [
        "Warmth: filterCutoff 0.55, warmth 0.35",
        "Choir: cursorX 0.52, cursorY 0.42",
        "Drift: orbitDepth 0.50, radius 0.40",
        "Silk: smoothness 0.42, grainSizeMs 0.40",
        "Shimmer: shimmer 0.48, haloShimmer 0.40",
        "Wide: stereoSpread 0.43, haloWidth 0.30, outputGain -0.12",
        "Sub: subLevel 0.43, outputGain -0.12",
        "Space: haloMix 0.50, haloDecay 0.45",
    ],
    # Hip-Hop (5)
    "25-dusty-felt-keys": [
        "Tone: filterCutoff -0.53",
        "Tape: warmth 0.49, jitter 0.38, outputGain -0.14",
        "Felt: cursorX 0.52, cursorY 0.42",
        "Wow: orbitDepth 0.48, outputGain -0.14",
        "Size: grainSizeMs 0.45, smoothness 0.35",
        "Release: ampRelease 0.45",
        "Sub: subLevel 0.42, outputGain -0.12",
        "Room: haloMix 0.50, haloDamp -0.35",
    ],
    "26-neo-soul-tines": [
        "Bell: filterCutoff 0.52, cursorX 0.45",
        "Trem: mod1Depth 0.55, filterCutoff -0.83 quick",
        "Bark: warmth 0.48, attackSnap 0.35, outputGain -0.15",
        "Terrain: cursorY 0.50, radius 0.40",
        "Shimmer: shimmer 0.48",
        "Width: stereoSpread 0.48",
        "Sub: subLevel 0.48",
        "Silk: haloMix 0.50, haloDecay 0.42",
    ],
    "27-midnight-cloud-pad": [
        "Veil: filterCutoff 0.55",
        "Cloud: radius 0.50, density 0.42",
        "Drift: orbitDepth 0.52, cursorX 0.42",
        "SubOct: shimmer 0.50",
        "Warmth: warmth 0.48, outputGain -0.13",
        "Reverse: reverseProb 0.52",
        "Weight: subLevel 0.50",
        "Dream: haloMix 0.48, haloDecay 0.48",
    ],
    "28-phonk-iron-bell": [
        "Ring: filterCutoff -0.54, filterRes 0.35",
        "Iron: cursorX -0.52, cursorY 0.40",
        "Grit: warmth 0.22, filterRes 0.40",
        "Snap: attackSnap 0.15, grainSizeMs -0.36",
        "Octave: shimmer 0.52",
        "Width: stereoSpread 0.50",
        "Sub: subLevel 0.50",
        "Crypt: haloMix 0.50, haloDecay 0.45",
    ],
    "29-velvet-808-terrain": [
        "Growl: filterCutoff 0.58, warmth 0.45",
        "Body: cursorX 0.50, cursorY 0.42",
        "Punch: filterEnvAmt 0.30, filterCutoff 0.14",
        "Orbit: orbitDepth 0.48, radius 0.40",
        "Res: filterRes 0.45",
        "Split: subSplitHz 0.80, filterCutoff -0.35",
        "Sub: subLevel -0.52",
        "Dark: haloMix 0.42, haloDecay 0.35",
    ],
    # Wave (6)
    "30-neon-horizon-brass": [
        "Brass: filterCutoff -0.43, filterEnvAmt 0.28",
        "Detune: radius 0.48, stereoSpread 0.45",
        "Warmth: warmth 0.55, filterRes 0.32",
        "Terrain: cursorX 0.50, cursorY 0.45, outputGain -0.12",
        "Swell: ampAttack 0.48, orbitDepth 0.42",
        "Shimmer: shimmer 0.48",
        "Sub: subLevel 0.39, outputGain -0.11",
        "Vista: haloMix 0.52, haloDecay 0.48",
    ],
    "31-dreamwave-cloud": [
        "Shade: filterCutoff -0.62",
        "Shimmer: shimmer 0.50, haloShimmer 0.45",
        "Orbit: orbitDepth 0.52, radius 0.45",
        "Choir: cursorX 0.52, cursorY 0.45",
        "Reverse: reverseProb 0.50",
        "Warmth: warmth 0.48, outputGain -0.10",
        "Sub: subLevel 0.48",
        "Sky: haloMix 0.48, haloDecay 0.48",
    ],
    "32-chrome-arpeggio": [
        "Spark: attackSnap 0.22, grainSizeMs -0.40",
        "Res: filterRes 0.48, warmth 0.42, outputGain -0.12",
        "Terrain: cursorX 0.52, cursorY 0.45",
        "Octave: shimmer 0.52, haloShimmer 0.42",
        "Grain: grainSizeMs 0.42, density 0.42",
        "Width: stereoSpread 0.50",
        "Sub: subLevel 0.48",
        "Neon: haloMix 0.52, haloDecay 0.45",
    ],
    "33-pastel-tape-bloom": [
        "Bloom: filterCutoff 0.55, ampAttack 0.40",
        "Tape: warmth 0.52, jitter 0.35, outputGain -0.13",
        "Keys: cursorX 0.52, cursorY 0.45",
        "Drift: orbitDepth 0.70, radius 0.24",
        "Silk: smoothness 0.42, grainSizeMs 0.40",
        "Shimmer: shimmer 0.48",
        "Sub: subLevel 0.48",
        "Haze: haloMix 0.45, haloDecay 0.44, outputGain -0.11",
    ],
    "34-starlight-strings": [
        "Air: filterCutoff 0.55, cursorX 0.45",
        "Bow: cursorY 0.50, warmth 0.40",
        "Choir: shimmer 0.52, haloShimmer 0.45",
        "Orbit: orbitDepth 0.50, radius 0.42",
        "Density: density 0.45, stereoSpread 0.42",
        "Swell: ampAttack 0.45",
        "Sub: subLevel 0.48",
        "Cosmos: haloMix 0.48, haloDecay 0.50",
    ],
    "35-aurora-glass-lead": [
        "Mellow: filterCutoff -0.70",
        "Crystal: cursorX 0.52, cursorY 0.45",
        "Fifth: shimmer 0.52, haloShimmer 0.45",
        "Bite: warmth 0.46, filterRes 0.35, outputGain -0.16",
        "Orbit: orbitDepth 0.50, outputGain -0.16",
        "Density: density 0.45, stereoSpread 0.42, outputGain -0.12",
        "Sub: subLevel 0.35, outputGain -0.16",
        "Aurora: haloMix 0.52, haloDecay 0.48",
    ],
}


def rewritten(stem, preset):
    return set_macros(preset, names_of(TABLE[stem]), own_routes(preset) + line_routes(TABLE[stem], RESPONSES))


def problems(stem, _):
    return [
        f"macro {k} ({name}): amount {amount} for {dest} is under 0.05"
        for k, (name, routes) in enumerate(map(parse, TABLE[stem]), 1)
        for dest, amount, _ in routes
        if abs(amount) < 0.05
    ]


if __name__ == "__main__":
    sys.exit(
        main(
            PRESETS,
            rewritten,
            slots=SLOTS,
            free=FREE,
            table=TABLE,
            problems=problems,
            name=WORD,
            dests=VALID_DESTS,
            ascii=True,
        )
    )
