#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Canonical 8-macro assignment & audit for Tessera's 36 factory presets.

Usage:
  python3 tools/assign_macros.py --check     # verify all 36 presets match canonical macros & leave >= 8 free slots
  python3 tools/assign_macros.py --rewrite   # rewrite macroNames + macro routes into presets
"""
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
SLOTS = 32
FREE = 8
NAME_RE = re.compile(r"^[A-Z][a-zA-Z0-9]{0,8}$")

VALID_DESTS = {
    "cursorX", "cursorY", "radius", "orbitDepth", "orbitRate", "pitchLock",
    "grainSizeMs", "density", "smoothness", "grainPitch", "shimmer", "stereoSpread", "attackSnap",
    "jitter", "reverseProb",
    "filterCutoff", "filterRes", "filterShape", "filterEnvAmt", "warmth", "subLevel", "subSplitHz",
    "ampAttack", "ampRelease", "haloMix", "haloDecay", "haloDamp", "haloShimmer", "haloWidth",
    "outputGain", "motion",
    "mod1Depth", "mod2Depth", "mod3Depth", "mod4Depth",
}

# Every preset's 8 performance macros (each macro rests at 0 and moves 1-2 curated musical destinations).
TABLE = {
    "00-init": [
        "Horizon: cursorX 0.45",
        "Altitude: cursorY 0.45",
        "Bloom: radius 0.45, orbitDepth 0.38",
        "Grain: grainSizeMs 0.40, density 0.35",
        "Filter: filterCutoff 0.48",
        "Warmth: warmth 0.55",
        "Sub: subLevel 0.55",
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
        "Weight: subLevel 0.50",
        "Space: haloMix 0.52, haloDecay 0.40",
    ],
    "03-solstice-harp": [
        "Pluck: attackSnap 0.45, filterCutoff 0.45",
        "Terrain: cursorX 0.48, cursorY 0.35",
        "Bloom: radius 0.45, stereoSpread 0.40",
        "Sparkle: shimmer 0.52, haloShimmer 0.45",
        "Grain: grainSizeMs 0.42, density 0.38",
        "Warmth: warmth 0.48",
        "Tail: ampRelease 0.45",
        "Halo: haloMix 0.50, haloDecay 0.42",
    ],
    "04-frozen-cathedral": [
        "Crystal: cursorX 0.52",
        "Drift: orbitDepth 0.55, orbitRate 0.35",
        "Spread: stereoSpread 0.45, radius 0.42",
        "Filter: filterCutoff 0.52",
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
        "Pitch: pitchLock 0.50",
        "Shimmer: shimmer 0.55",
        "Warmth: warmth 0.48",
        "Mist: haloMix 0.50, haloDecay 0.48",
    ],
    "06-velvet-horizon": [
        "Horizon: cursorX 0.50, filterCutoff 0.45",
        "Texture: cursorY 0.48",
        "Orbit: orbitDepth 0.50, radius 0.35",
        "Drive: warmth 0.52, filterRes 0.25",
        "Motion: mod1Depth 0.55",
        "Size: grainSizeMs 0.45, smoothness 0.35",
        "Anchor: subLevel 0.52",
        "Halo: haloMix 0.52, haloWidth 0.38",
    ],
    "07-astral-koto": [
        "Bright: filterCutoff 0.52, cursorX 0.40",
        "Resonate: filterRes 0.45, filterShape 0.40",
        "Snap: attackSnap 0.45, cursorY 0.40",
        "Fifth: shimmer 0.55, haloShimmer 0.42",
        "Swarm: density 0.45, radius 0.40",
        "Warmth: warmth 0.48",
        "Release: ampRelease 0.45",
        "Space: haloMix 0.52, haloDecay 0.42",
    ],
    # DnB (6)
    "08-neuro-voronoi-reese": [
        "Morph: filterCutoff 0.52, cursorX 0.42",
        "Notch: filterRes 0.48, filterShape 0.50",
        "Grit: warmth 0.55",
        "Motion: orbitDepth 0.55, orbitRate 0.42",
        "Grain: grainSizeMs -0.35, density 0.40",
        "Wide: stereoSpread 0.55, radius 0.38",
        "Sub: subLevel 0.42",
        "Room: haloMix 0.42, haloDamp -0.35",
    ],
    "09-liquid-silk-pad": [
        "Tone: filterCutoff 0.52",
        "Vowel: cursorX 0.52, cursorY 0.40",
        "Orbit: orbitDepth 0.48, radius 0.38",
        "Shimmer: shimmer 0.48, haloShimmer 0.38",
        "Silk: smoothness 0.42, stereoSpread 0.38",
        "Warmth: warmth 0.45",
        "Sub: subLevel 0.48",
        "Halo: haloMix 0.50, haloDecay 0.42",
    ],
    "10-halftime-sub-monolith": [
        "Cutoff: filterCutoff 0.58",
        "Growl: warmth 0.55, filterRes 0.35",
        "Terrain: cursorX 0.50, cursorY 0.42",
        "Churn: orbitDepth 0.52, orbitRate 0.40",
        "Grain: grainSizeMs 0.40, density 0.40",
        "Split: subSplitHz 0.45",
        "Weight: subLevel 0.35",
        "Dark: haloMix 0.42, haloDecay 0.35",
    ],
    "11-jungle-glass-stabs": [
        "Bite: filterCutoff 0.55, filterEnvAmt 0.40",
        "Tine: cursorX 0.52, attackSnap 0.35",
        "Grit: warmth 0.55, filterRes 0.35",
        "Orbit: orbitDepth 0.50, radius 0.38",
        "Size: grainSizeMs 0.42, density 0.38",
        "Width: stereoSpread 0.48",
        "Sub: subLevel 0.50",
        "Dub: haloMix 0.50, haloDecay 0.45",
    ],
    "12-bristol-fog-bass": [
        "Vowel: filterCutoff 0.52, filterShape 0.52",
        "Res: filterRes 0.48",
        "Drive: warmth 0.55",
        "Slide: cursorX 0.52, cursorY 0.42",
        "Orbit: orbitDepth 0.50, orbitRate 0.38",
        "Wide: stereoSpread 0.48, radius 0.38",
        "Sub: subLevel 0.40",
        "Fog: haloMix 0.45, haloDecay 0.40",
    ],
    "13-fracture-roller": [
        "Wobble: mod1Depth 0.55, filterCutoff 0.35",
        "Snarl: filterRes 0.48, warmth 0.48",
        "Terrain: cursorX 0.52, cursorY 0.45",
        "Swarm: density 0.45, radius 0.42",
        "Snap: attackSnap 0.48, grainSizeMs -0.32",
        "Width: stereoSpread 0.52",
        "Sub: subLevel 0.42",
        "Space: haloMix 0.45, haloDecay 0.35",
    ],
    # IDM (6)
    "14-micro-crystal-loom": [
        "Micro: grainSizeMs 0.50, density 0.35",
        "Terrain: cursorX 0.52, cursorY 0.48",
        "Spiral: orbitDepth 0.52, radius 0.45",
        "Prism: shimmer 0.52, haloShimmer 0.45",
        "Filter: filterCutoff 0.52, filterRes 0.35",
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
        "Warmth: warmth 0.48",
        "Space: haloMix 0.50, haloDecay 0.45",
    ],
    "16-reverse-porcelain": [
        "Backwards: reverseProb -0.55, cursorX 0.42",
        "Cloud: radius 0.52, density 0.40",
        "Tone: filterCutoff 0.55",
        "Shimmer: shimmer 0.52, haloShimmer 0.42",
        "Size: grainSizeMs 0.48, smoothness 0.35",
        "Warmth: warmth 0.50",
        "Sub: subLevel 0.48",
        "Halo: haloMix 0.48, haloDecay 0.45",
    ],
    "17-extrema-polyrhythm": [
        "Steps: mod1Depth 0.55, mod2Depth 0.45",
        "Cutoff: filterCutoff 0.52, filterRes 0.38",
        "Terrain: cursorX 0.48, cursorY 0.48",
        "Snap: attackSnap 0.45, grainSizeMs 0.42",
        "Scatter: radius 0.48, jitter 0.42",
        "Shimmer: shimmer 0.50",
        "Sub: subLevel 0.48",
        "Halo: haloMix 0.48, haloDecay 0.42",
    ],
    "18-metallic-origami": [
        "Fold: filterCutoff 0.55, filterShape 0.45",
        "Metal: cursorX 0.52, cursorY 0.48",
        "Grain: grainSizeMs 0.48, density 0.42",
        "Orbit: orbitDepth 0.52, radius 0.45",
        "Drive: warmth 0.52",
        "Reverse: reverseProb 0.55",
        "Sub: subLevel 0.48",
        "Halo: haloMix 0.50, haloDecay 0.45",
    ],
    "19-rain-marimba": [
        "Mallet: attackSnap 0.45, filterCutoff 0.48",
        "Forest: cursorX 0.52, cursorY 0.48",
        "Rain: radius 0.50, density 0.42",
        "Sparkle: shimmer 0.52, haloShimmer 0.40",
        "Warmth: warmth 0.50",
        "Jitter: jitter 0.48, stereoSpread 0.42",
        "Sub: subLevel 0.48",
        "Air: haloMix 0.50, haloDecay 0.45",
    ],
    # Club (5)
    "20-ukg-velvet-chords": [
        "Filter: filterCutoff 0.55, filterEnvAmt 0.35",
        "Tine: cursorX 0.50, cursorY 0.40",
        "Warmth: warmth 0.52, filterRes 0.28",
        "Punch: attackSnap 0.45, ampRelease 0.40",
        "Orbit: orbitDepth 0.45, radius 0.38",
        "Width: stereoSpread 0.48",
        "Sub: subLevel 0.50",
        "Club: haloMix 0.48, haloDecay 0.38",
    ],
    "21-warehouse-sub-chord": [
        "Open: filterCutoff 0.58, filterEnvAmt 0.35",
        "Res: filterRes 0.48",
        "Grit: warmth 0.55",
        "Terrain: cursorX 0.50, cursorY 0.45",
        "Bloom: radius 0.48, orbitDepth 0.45",
        "Width: stereoSpread 0.52",
        "Sub: subLevel 0.45",
        "Hall: haloMix 0.48, haloDecay 0.45",
    ],
    "22-garage-tine-organ": [
        "Bright: filterCutoff 0.55",
        "Click: attackSnap 0.48, cursorX 0.45",
        "Drive: warmth 0.55, filterRes 0.30",
        "Glide: orbitDepth 0.45, radius 0.38",
        "Choir: shimmer 0.48",
        "Width: stereoSpread 0.48",
        "Sub: subLevel 0.50",
        "Room: haloMix 0.48, haloDecay 0.38",
    ],
    "23-melodic-techno-lead": [
        "Cutoff: filterCutoff 0.58",
        "Acid: filterRes 0.48, warmth 0.48",
        "Pulse: mod1Depth 0.52",
        "Bow: cursorX 0.52, cursorY 0.42",
        "Octave: shimmer 0.50",
        "Size: grainSizeMs 0.42, density 0.40",
        "Sub: subLevel 0.48",
        "Arena: haloMix 0.52, haloDecay 0.48",
    ],
    "24-deep-house-plume": [
        "Warmth: filterCutoff 0.55, warmth 0.35",
        "Choir: cursorX 0.52, cursorY 0.42",
        "Drift: orbitDepth 0.50, radius 0.40",
        "Silk: smoothness 0.42, grainSizeMs 0.40",
        "Shimmer: shimmer 0.48, haloShimmer 0.40",
        "Wide: stereoSpread 0.45, haloWidth 0.38",
        "Sub: subLevel 0.50",
        "Space: haloMix 0.50, haloDecay 0.45",
    ],
    # Hip-Hop (5)
    "25-dusty-felt-keys": [
        "Tone: filterCutoff 0.55",
        "Tape: warmth 0.52, jitter 0.38",
        "Felt: cursorX 0.52, cursorY 0.42",
        "Wow: orbitDepth 0.48, orbitRate 0.35",
        "Size: grainSizeMs 0.45, smoothness 0.35",
        "Release: ampRelease 0.45",
        "Sub: subLevel 0.48",
        "Room: haloMix 0.50, haloDamp -0.35",
    ],
    "26-neo-soul-tines": [
        "Bell: filterCutoff 0.52, cursorX 0.45",
        "Trem: mod1Depth 0.55",
        "Bark: warmth 0.55, attackSnap 0.35",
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
        "Warmth: warmth 0.52",
        "Reverse: reverseProb 0.52",
        "Weight: subLevel 0.50",
        "Dream: haloMix 0.48, haloDecay 0.48",
    ],
    "28-phonk-iron-bell": [
        "Ring: filterCutoff 0.55, filterRes 0.35",
        "Iron: cursorX 0.52, cursorY 0.48",
        "Grit: warmth 0.55",
        "Snap: attackSnap 0.48, ampRelease 0.42",
        "Octave: shimmer 0.52",
        "Width: stereoSpread 0.50",
        "Sub: subLevel 0.50",
        "Crypt: haloMix 0.50, haloDecay 0.45",
    ],
    "29-velvet-808-terrain": [
        "Growl: filterCutoff 0.58, warmth 0.45",
        "Body: cursorX 0.50, cursorY 0.42",
        "Punch: filterEnvAmt 0.50, attackSnap 0.40",
        "Orbit: orbitDepth 0.48, radius 0.40",
        "Res: filterRes 0.45",
        "Split: subSplitHz 0.45",
        "Sub: subLevel 0.32",
        "Dark: haloMix 0.42, haloDecay 0.35",
    ],
    # Wave (6)
    "30-neon-horizon-brass": [
        "Brass: filterCutoff 0.58, filterEnvAmt 0.38",
        "Detune: radius 0.48, stereoSpread 0.45",
        "Warmth: warmth 0.55, filterRes 0.32",
        "Terrain: cursorX 0.52, cursorY 0.42",
        "Swell: ampAttack 0.48, orbitDepth 0.42",
        "Shimmer: shimmer 0.48",
        "Sub: subLevel 0.48",
        "Vista: haloMix 0.52, haloDecay 0.48",
    ],
    "31-dreamwave-cloud": [
        "Glow: filterCutoff 0.55",
        "Shimmer: shimmer 0.50, haloShimmer 0.45",
        "Orbit: orbitDepth 0.52, radius 0.45",
        "Choir: cursorX 0.52, cursorY 0.45",
        "Reverse: reverseProb 0.50",
        "Warmth: warmth 0.48",
        "Sub: subLevel 0.48",
        "Sky: haloMix 0.48, haloDecay 0.48",
    ],
    "32-chrome-arpeggio": [
        "Spark: filterCutoff 0.55, attackSnap 0.40",
        "Res: filterRes 0.48, warmth 0.42",
        "Terrain: cursorX 0.52, cursorY 0.45",
        "Octave: shimmer 0.52, haloShimmer 0.42",
        "Grain: grainSizeMs 0.42, density 0.42",
        "Width: stereoSpread 0.50",
        "Sub: subLevel 0.48",
        "Neon: haloMix 0.52, haloDecay 0.45",
    ],
    "33-pastel-tape-bloom": [
        "Bloom: filterCutoff 0.55, ampAttack 0.40",
        "Tape: warmth 0.52, jitter 0.35",
        "Keys: cursorX 0.52, cursorY 0.45",
        "Drift: orbitDepth 0.50, radius 0.42",
        "Silk: smoothness 0.42, grainSizeMs 0.40",
        "Shimmer: shimmer 0.48",
        "Sub: subLevel 0.48",
        "Haze: haloMix 0.50, haloDecay 0.48",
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
        "Bright: filterCutoff 0.58",
        "Crystal: cursorX 0.52, cursorY 0.45",
        "Fifth: shimmer 0.52, haloShimmer 0.45",
        "Bite: warmth 0.52, filterRes 0.35",
        "Orbit: orbitDepth 0.50, orbitRate 0.40",
        "Density: density 0.45, stereoSpread 0.42",
        "Sub: subLevel 0.48",
        "Aurora: haloMix 0.52, haloDecay 0.48",
    ],
}


def parse_entry(line: str):
    name, rhs = line.split(":", 1)
    name = name.strip()
    assert NAME_RE.match(name), f"Invalid macro name: {name!r}"
    routes = []
    for part in rhs.split(","):
        toks = part.strip().split()
        assert len(toks) == 2, f"Bad macro target: {part!r}"
        dest, amt = toks[0], float(toks[1])
        assert dest in VALID_DESTS, f"Unknown dest {dest!r}"
        assert -1.0 <= amt <= 1.0 and abs(amt) >= 0.05, f"Out-of-range amount {amt}"
        routes.append((dest, amt))
    return name, routes


def check_or_rewrite(rewrite: bool) -> int:
    files = sorted(PRESETS.glob("*.json"))
    stems = {f.stem for f in files}
    missing = set(TABLE) - stems
    extra = stems - set(TABLE)
    errors = []
    if missing:
        errors.append(f"Missing preset files: {sorted(missing)}")
    if extra:
        errors.append(f"Presets missing from TABLE: {sorted(extra)}")

    for path in files:
        if path.stem not in TABLE:
            continue
        data = json.loads(path.read_text())
        entries = TABLE[path.stem]
        if len(entries) != 8:
            errors.append(f"{path.name}: expected 8 macros, got {len(entries)}")
            continue
        want_names = []
        want_routes = []
        for idx, line in enumerate(entries, start=1):
            name, targets = parse_entry(line)
            want_names.append(name)
            for dest, amt in targets:
                want_routes.append({"source": f"Macro {idx}", "dest": dest, "amount": round(amt, 4)})

        non_macro = [r for r in data.get("modMatrix", []) if not r.get("source", "").startswith("Macro ")]
        combined = non_macro + want_routes
        if len(combined) > SLOTS - FREE:
            errors.append(f"{path.name}: {len(combined)} routes exceeds {SLOTS - FREE} budget (leaves < {FREE} free)")

        if rewrite:
            data["macroNames"] = want_names
            data["modMatrix"] = combined
            path.write_text(json.dumps(data, indent=4) + "\n")
        else:
            if data.get("macroNames") != want_names:
                errors.append(f"{path.name}: macroNames mismatch")
            cur_macros = [r for r in data.get("modMatrix", []) if r.get("source", "").startswith("Macro ")]
            if cur_macros != want_routes:
                errors.append(f"{path.name}: macro routes mismatch")

    if errors:
        for e in errors:
            print("ERROR:", e, file=sys.stderr)
        return 1
    print(f"OK: {len(TABLE)}/{len(TABLE)} Tessera presets verified ({len(TABLE)*8} macros, >= {FREE} free slots each).")
    return 0


if __name__ == "__main__":
    mode = sys.argv[1] if len(sys.argv) > 1 else "--check"
    if mode not in ("--check", "--rewrite"):
        print("usage: assign_macros.py [--check | --rewrite]", file=sys.stderr)
        sys.exit(2)
    sys.exit(check_or_rewrite(mode == "--rewrite"))
