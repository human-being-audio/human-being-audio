#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The eight macros of every Livecut Redux factory preset, written for that preset.

TABLE holds them, keyed by preset file name: one line per macro, "Name: destination amount [response], ...",
where a destination is a parameter key from core/include/lc/params.h (every continuous parameter the table does
not keep out of reach) and each amount is the route's depth at full travel (-1..+1). How far that moves the
destination is its reach (params.h `modReach`; half the range where none is given, two octaves on a logarithmic
parameter): 0.5 of a chance or a mix, 2 repeats, 3.5 bars of phrase, 25 ms of Fade, 12.5% of Swing, 1200 cents of
pitch, 3 octaves of cutoff, 15 dB of drive. Two routes to one destination add. An amount may be followed by a
response from RESPONSES, the shape the route reads the macro through.

A loose convention so a player finds their way around any preset fast:

  1      the main cut move: how hard it chops (stutter and repeats, rolls, bounce, fills, loop depth)
  2..7   what suits that preset: its effects (drive, filter, shift, comb, crusher, resonator), the gate, swing,
         reverse, gain spread, pitch spread, the procedure's own settings
  8      width (the cuts' pan spread) where the procedure pans its cuts, else Dry (the break blended back in);
         Room (the break's own tail brought up) on Loop Fold

The Perform presets (the old pad's programs) keep their pad's two axes on macros 1 and 2 where the axis is a
continuous parameter, from where the preset sits: Rate and Pitch (Glitch), Bright and Squeeze (Suction's Band and
Squeeze), Open and Ring (Filter's Cutoff and Ring), Push and Short (Rush's Push, and its Roll shortened: at three
beats of four it has one step left up and two down). Cut's Density, Tape's Length and Loops' Loop were the grid,
the stop length and the loop length, choices no route reaches, so those presets give macro 1 another move and keep
the other axis on 2 (Edit, Stops, Unfold: Loops already folds to its deepest). Bounce Climb sits where more bounce
changes nothing it plays, so its macro 1 takes the Bounce axis the other way (Steady); its Ratchet is the pad's Y
with every phrase a bar long, so each bar ends on a ratchet (the pad's ratchet and climb alone barely move it).

Every macro rests at 0 and the presets play exactly as they did until one is turned up. Loops, Rush and Tape cut
no per-cut gain, pan, pitch or gate, and the three presets built on them had every effect off, so SWITCHES turns
on two effects in each at a mix of 0, a bypass the engine skips (the render nulls exactly, sample for sample), for
their macros to open: drive and frequency shift on Tape Stop (saturation and wow) and Rush Drop (grit, and a shift
that climbs across each roll), frequency shift and the transient shaper's sustain on Loop Fold (shift and room).
The macros take at most 13 of the matrix's 16 slots, so the player always has three free. Each was measured across
its travel with the hba-preset-macros skill's audit (lc-render: 8 bars of the amen break at 172 BPM through the
plug-in): it audibly changes what plays all the way up without moving the level more than 3 dB past the preset's.

Usage: tools/assign_macros.py [--check | --rewrite] [--presets DIR]   (from products/livecut-redux)
  --check     every preset carries the table's macros: eight named and routed, at rest, leaving 3 slots free
  --rewrite   write the table's macros (and SWITCHES) into the presets
"""

import argparse
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
PARAMS_H = ROOT / "core" / "include" / "lc" / "params.h"
SLOTS = 16  # the matrix (lc/modulation.h: kModSlotCount)
FREE = 3  # slots every factory preset leaves for the player (kFreeSlotsInFactoryPresets)
MACROS = 8
NAME = re.compile(r"[A-Z][a-z]{0,8}$")  # one word, title case, at most nine letters

# What a route reads the macro through: [x, y, tension, segment] points, x the macro's travel, y what it sends.
RESPONSES = {
    # Most of the move over the first half.
    "early": [[0, 0, 0, "smooth"], [0.45, 0.64, 0, "smooth"], [1, 1, 0, "line"]],
    # Most of the move over the second half.
    "late": [[0, 0, 0, "smooth"], [0.55, 0.32, 0, "smooth"], [1, 1, 0, "line"]],
    # Sub Anchor is off below 40 Hz: a route on this reaches 40 Hz at once and 100 Hz at the top.
    "anchor": [[0, 0, 0, "line"], [0.05, 0.4, 0, "line"], [1, 1, 0, "line"]],
}

# Effects turned on for a preset's macros, at a mix of 0 (the engine skips an effect at mix 0, so the preset nulls
# exactly at rest); their other settings are what the macros open them onto.
SWITCHES = {
    "pad-tape-stop": {"driveOn": True, "driveMode": "Drive", "driveDb": 6.0, "driveMix": 0.0,
                      "shiftOn": True, "shiftMode": "Shift", "shiftHz": 2.0, "shiftMix": 0.0},
    "pad-rush-drop": {"driveOn": True, "driveMode": "Digital Wrap", "driveDb": 12.0, "driveMix": 0.0,
                      "shiftOn": True, "shiftMode": "Shift", "shiftHz": 0.0, "shiftRepeat": 600.0, "shiftMix": 0.0},
    "pad-loop-fold": {"shiftOn": True, "shiftMode": "Shift", "shiftHz": 120.0, "shiftMix": 0.0,
                      "transientOn": True, "transientSustain": 12.0, "transientTime": 120.0, "transientMix": 0.0},
}

WIDTH = "Width: panMin -1, panMax 1"
DRY = "Dry: mix -1"
CHOKE = "Choke: gate -1"
SWING = "Swing: swing 1"

# Preset file name -> its eight macros, "Name: destination amount [response], ...".
TABLE = {
    # ---- Glitch ----
    "glitch-damped-comb-dub": [
        "Chop: repeatsMax 1, repeatsMin 0.5",
        "Tune: delayMax -1",
        "Damp: combFeedback -1",
        CHOKE,
        "Stutter: phraseMax -1, stutterArea 0.5",
        SWING,
        "Dub: delayMin 1, delayMax 1",
        DRY,
    ],
    "glitch-grain-cloud": [
        "Scatter: grainSpread 1",
        "Fizz: grainSize -1, grainDensity 1",
        "Pitch: pitchMax 1",
        CHOKE,
        "Shimmer: grainPitch 1",
        "Blur: grainSize 1",
        SWING,
        "Width: panMin -1, panMax 1, grainPan 0.8",
    ],
    "glitch-rectifier-bode-shift": [
        "Bounce: bounce 1",
        "Shift: shiftHz 1",
        "Grit: driveDb 1",
        CHOKE,
        "Halftime: halftime 0.6 early",
        "Climb: shiftRepeat 1, shiftEnv 0.5",
        SWING,
        DRY,
    ],
    "glitch-ring-shift-metal": [
        "Drill: warpSlices -1",
        "Shift: shiftHz 1",
        "Dive: shiftEnv -1",
        "Soft: fade 1",
        "Warp: warpEven -1",
        "Climb: shiftRepeat 1",
        SWING,
        WIDTH,
    ],
    "glitch-vinyl-brake": [
        CHOKE,
        "Drag: tapeStart -1",
        "Ease: tapeEnd 1",
        "Reverse: reverse 1",
        "Ghost: ampMax -1",
        "Anchor: subAnchor 1 anchor",
        DRY,
        WIDTH,
    ],
    "glitch-warpcut-drill": [
        "Drill: warpEven 1, warpSlices -0.3",
        "Slices: warpSlices 1",
        "Soft: fade 1",
        "Warp: warpEven -1",
        "Rush: warpAccel -1",
        SWING,
        "Dive: pitchMin -1, pitchMax -0.5",
        DRY,
    ],
    # ---- Jungle ----
    "jungle-amen-chopper": [
        "Chop: stutterArea 1, repeatsMax 1 late",
        "Repeat: repeatsMin 1",
        CHOKE,
        SWING,
        "Ghost: ampMax -1, accent 1",
        "Reverse: reverse 1",
        "Plain: repeatsMax -1, stutter -0.5",
        DRY,
    ],
    "jungle-asym-tube-roller": [
        "Chop: repeatsMin 1, phraseMax -0.5",
        "Heat: driveDb 1",
        "Tight: transientSustain -1",
        CHOKE,
        "Snap: transientAttack 1, transientTime -1",
        SWING,
        "Ghost: ampMin -1, accent 1",
        DRY,
    ],
    "jungle-ghost-roll-16s": [
        "Roll: phraseMax -1",
        "Repeat: repeatsMin 1",
        CHOKE,
        SWING,
        "Ghost: ampMin -1, accent 1",
        "Plain: repeatsMax -1",
        "Reverse: reverse 1",
        DRY,
    ],
    "jungle-squarepusher-fill": [
        "Fills: phraseMax -1",
        "Busy: activity 0.44",
        CHOKE,
        SWING,
        "Pitch: pitchMin -1, pitchMax 1",
        "Soft: fade 1",
        "Ghost: ampMin -1, accent 1",
        "Width: panMin -0.65, panMax 0.65",
    ],
    "jungle-steppers-tight": [
        "Bounce: bounce 1",
        "Steady: bounce -1",
        "Halftime: halftime 1",
        CHOKE,
        SWING,
        "Ratchet: phraseMin -1, phraseMax -1, ratchet 0.7",
        "Soft: fade 1",
        DRY,
    ],
    "jungle-sub-safe-break": [
        "Bounce: bounce 1",
        "Steady: bounce -1",
        "Ratchet: phraseMax -1",
        CHOKE,
        SWING,
        "Halftime: halftime 0.5",
        "Ghost: ampMin -1, accent 1",
        DRY,
    ],
    "jungle-syncopated-reverse": [
        "Chop: repeatsMin 1, repeatsMax 0.5",
        "Stutter: phraseMax -1, stutterArea 0.5",
        CHOKE,
        SWING,
        "Soft: fade 1, gate -0.2",
        "Ghost: ampMin -1, accent 1",
        "Long: phraseMin 1, phraseMax 1",
        DRY,
    ],
    # ---- Neuro ----
    "neuro-crunch": [
        "Bounce: bounce 1",
        "Crunch: driveDb 1",
        "Nasal: filterMix 1",
        CHOKE,
        "Halftime: halftime 1",
        "Dark: filterCutoff -1",
        "Ratchet: phraseMax -1, ratchet 0.5",
        DRY,
    ],
    "neuro-digital-wrap-shred": [
        "Shred: activity 0.5, phraseMax -1",
        "Wrap: driveDb 1",
        "Tight: transientSustain -1",
        CHOKE,
        "Clean: driveChance -1",
        "Ghost: ampMax -1",
        SWING,
        WIDTH,
    ],
    "neuro-folded-amen": [
        "Fills: phraseMax -1, activity 0.4",
        "Fold: driveDb 1",
        "Tight: transientSustain -1",
        CHOKE,
        "Clean: driveChance -1",
        SWING,
        "Ghost: ampMax -1",
        WIDTH,
    ],
    "neuro-resonant-sweep": [
        "Chop: repeatsMax 1, stutterArea 0.5",
        "Open: filterCutoff 1",
        "Sweep: filterRepeat 1",
        CHOKE,
        SWING,
        "Stutter: phraseMax -1",
        "Dark: filterCutoff -1",
        DRY,
    ],
    "neuro-soft-bounce-rail": [
        "Bounce: bounce 1",
        "Drive: driveDb 1",
        "Tight: transientSustain -1",
        CHOKE,
        "Halftime: halftime 1",
        "Dark: filterCutoff -1",
        "Ghost: ampMin -1",
        DRY,
    ],
    "neuro-sub-locked-filth": [
        "Drill: warpSlices -1",
        "Crush: bitsMax -1, bitsMin -0.3",
        "Thin: filterCutoff 1",
        "Warp: warpEven -1",
        "Soft: fade 1",
        "Alias: rateMax -1, rateMin -1",
        SWING,
        WIDTH,
    ],
    "neuro-transient-snap": [
        "Fills: phraseMax -1",
        "Drive: driveDb 1",
        "Tight: transientSustain -0.67",
        CHOKE,
        "Pitch: pitchMax 1",
        "Reverse: reverse 1",
        SWING,
        WIDTH,
    ],
    # ---- Perform (the pad's programs) ----
    "pad-bounce-climb": [
        "Steady: bounce -1",
        "Ratchet: phraseMax -1, ratchet 0.56, climb 0.5 late",
        CHOKE,
        "Reverse: reverse 1",
        SWING,
        "Long: phraseMin 1, phraseMax 1",
        "Soft: fade 1 late",
        WIDTH,
    ],
    "pad-cut-breaks": [
        "Chop: repeatsMin 1",
        "Edit: stutter 0.714, stutterArea 0.504, repeatsMax 0.5",
        CHOKE,
        SWING,
        "Soft: fade 1",
        "Reverse: reverse 1 late",
        "Ghost: ampMax -1",
        DRY,
    ],
    "pad-filter-sing": [
        "Open: filterCutoff 0.91, filterQ -0.2",
        "Ring: filterQ 0.6, tailLevel 0.52, tailDecay 0.5",
        CHOKE,
        "Repeat: repeatsMax 1",
        "Dark: filterCutoff -1",
        SWING,
        "Ghost: ampMin -1",
        DRY,
    ],
    "pad-glitch-stutter": [
        "Rate: activity 0.39 early, bitsMin -0.5 early, bitsMax -0.5 early",
        "Pitch: pitchMax 0.68",
        "Choke: fillGate -1",
        "Dive: pitchMin -1",
        SWING,
        "Long: phraseMin 1, phraseMax 1",
        DRY,
        WIDTH,
    ],
    "pad-loop-fold": [
        "Shift: shiftMix 1",
        "Unfold: loopDepth -1 early",
        "Metal: shiftMix 1, shiftHz 1",
        "Phaser: shiftMix 1, shiftHz -0.22",
        "Climb: shiftMix 1, shiftRepeat 1",
        "Loose: subAnchor -1",
        DRY,
        "Room: transientMix 1",
    ],
    "pad-rush-drop": [
        "Push: rollCurve 0.44, rollPitch 1",
        "Short: rollBeats -1",
        "Drag: rollCurve -1, rollPitch -1",
        "Grit: driveMix 1",
        "Laser: shiftMix 1",
        SWING,
        "Crunch: driveMix 1, driveDb 1",
        DRY,
    ],
    "pad-suction-pump": [
        "Bright: filterCutoff 0.83",
        "Squeeze: squeeze 0.64, filterQ 0.25",
        CHOKE,
        "Repeat: repeatsMin 1",
        "Breathe: impactDecay 1 early",
        SWING,
        "Stutter: stutter 1",
        DRY,
    ],
    "pad-tape-stop": [
        "Sparse: tapeDensity -1",
        "Stops: tapeDensity 1",
        "Saturate: driveMix 1",
        "Wow: shiftMix 1, output 0.2",
        "Flutter: shiftMix 1, shiftHz 0.02",
        "Grind: driveMix 1, driveDb 1, output -0.3",
        "Anchor: subAnchor 1 anchor",
        DRY,
    ],
    # ---- Resonance ----
    "resonance-chordal": [
        "Bounce: bounce 1",
        "Chord: resonatorMix 1",
        "Halftime: halftime 1",
        CHOKE,
        "Ratchet: phraseMax -1",
        "Clear: resonatorMix -1",
        "Ghost: ampMax -1, accent 1",
        DRY,
    ],
    "resonance-dub-comb-ring": [
        "Chop: repeatsMax 1",
        "Ring: resonatorMix 1",
        "Tune: delayMax -1",
        "Choke: gate -1 early",
        "Damp: combFeedback -1",
        "Soft: fade 1 late",
        SWING,
        DRY,
    ],
    "resonance-phrygian-bell": [
        "Drill: warpSlices -1",
        "Bell: resonatorMix 1",
        "Dark: filterCutoff -1",
        "Soft: fade 1",
        "Warp: warpEven -1",
        SWING,
        "Reverse: reverse 1 early",
        WIDTH,
    ],
    "resonance-spectral-smear": [
        "Chop: repeatsMax 1, repeatsMin 0.5",
        "Ring: resonatorMix 1",
        "Smear: smear 1, spectralMix 0.5",
        CHOKE,
        "Clear: spectralMix -1",
        SWING,
        "Ghost: ampMin -1, accent 1",
        DRY,
    ],
}


def destinations():
    """Every key a route may name: the continuous parameters of params.h's table that are not kept out of reach."""
    text = re.sub(r"//[^\n]*", "", PARAMS_H.read_text())
    table = text[text.index("makeParamTable()"):]
    keys = []
    for m in re.finditer(r'detail::(?:amount|ranged|whole|modSpeed)\(\s*P::\w+,\s*"(\w+)"', table):
        if "unrouted(" not in table[max(0, m.start() - 20):m.start()]:
            keys.append(m.group(1))
    define = text[text.index("#define LC_MOD_SPECS"):]
    define = define[:define.index("namespace detail")]
    fields = re.findall(r'detail::(?:amount|ranged)\(ParamId::mod##N##\w+,\s*"mod" #N "(\w+)"', define)
    keys += [f"mod{n}{field}" for n in (1, 2) for field in fields]
    return set(keys)


def evaluate(points, x):
    """A response's value at x (hba::dsp::evaluateMap, enough of it to check where it rests)."""
    if x <= points[0][0]:
        return points[0][1]
    if x >= points[-1][0]:
        return points[-1][1]
    for a, b in zip(points, points[1:]):
        if a[0] <= x < b[0]:
            return a[1] if a[3] == "hold" else a[1] + (b[1] - a[1]) * (x - a[0]) / (b[0] - a[0])
    return points[-1][1]


def parse(line):
    """'Name: dest amount [response], ...' -> (name, [(dest, amount, response or None), ...])."""
    name, _, text = line.partition(":")
    routes = []
    for route in filter(None, (r.strip() for r in text.split(","))):
        words = route.split()
        response = words.pop() if len(words) == 3 else None
        dest, amount = words
        routes.append((dest, float(amount), response))
    return name.strip(), routes


def macro_routes(lines):
    out = []
    for k, (_, routes) in enumerate(map(parse, lines), 1):
        for dest, amount, response in routes:
            entry = {"source": f"Macro {k}", "dest": dest, "amount": amount}
            if response:
                entry["map"] = RESPONSES[response]
            out.append(entry)
    return out


def own_routes(preset):
    """Routes the preset carries for itself (none of the factory presets has any yet): kept, ahead of the macros'."""
    return [r for r in preset.get("modMatrix", []) if not r.get("source", "").startswith("Macro ")]


def build(stem, preset):
    out = json.loads(json.dumps(preset))
    out["params"].update(SWITCHES.get(stem, {}))
    for k in range(1, MACROS + 1):
        out["params"][f"macro{k}"] = 0.0
    out["macroNames"] = [parse(line)[0] for line in TABLE[stem]]
    out["modMatrix"] = own_routes(preset) + macro_routes(TABLE[stem])
    return out


def problems(stem, preset, dests):
    lines = TABLE[stem]
    if len(lines) != MACROS:
        return [f"{len(lines)} macros, not {MACROS}"]
    out = []
    for k, (name, routes) in enumerate(map(parse, lines), 1):
        if not NAME.match(name):
            out.append(f"macro {k} name {name!r} is not one title-case word of at most nine letters")
        if not routes:
            out.append(f"macro {k} ({name}) moves nothing")
        for dest, amount, response in routes:
            if dest not in dests:
                out.append(f"macro {k} ({name}): no destination {dest!r} in {PARAMS_H.name}")
            if not 0.0 < abs(amount) <= 1.0:
                out.append(f"macro {k} ({name}): amount {amount} for {dest} is outside -1..1 or zero")
            if response and response not in RESPONSES:
                out.append(f"macro {k} ({name}): no response {response!r}")
            elif response and evaluate(RESPONSES[response], 0.0) != 0:
                out.append(f"macro {k} ({name}): response {response!r} sends something at rest")
    params = preset.get("params", {})
    for k in range(1, MACROS + 1):
        if float(params.get(f"macro{k}", 0.0)) != 0.0:
            out.append(f"macro {k} does not rest at 0")
    for key, value in SWITCHES.get(stem, {}).items():
        if params.get(key) != value:
            out.append(f"{key} is not {value!r}, the setting its macros open")
    matrix = preset.get("modMatrix", [])
    if len(matrix) > SLOTS - FREE:
        out.append(f"{len(matrix)} routes: leaves fewer than {FREE} of the matrix's {SLOTS} slots free")
    if preset.get("macroNames") != [parse(line)[0] for line in lines] or matrix != build(stem, preset)["modMatrix"]:
        out.append("macros differ from the table (run tools/assign_macros.py --rewrite)")
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--rewrite", action="store_true")
    ap.add_argument("--presets", type=pathlib.Path, default=PRESETS)
    args = ap.parse_args()
    paths = {p.stem: p for p in sorted(args.presets.glob("*.json"))}
    errors = [f"{stem}: no preset file" for stem in TABLE if stem not in paths]
    errors += [f"{stem}: not in the table" for stem in paths if stem not in TABLE]
    errors += [f"{stem}: switches for a preset not in the table" for stem in SWITCHES if stem not in TABLE]
    dests = destinations()
    for stem, path in paths.items():
        if stem not in TABLE:
            continue
        preset = json.loads(path.read_text(encoding="utf-8"))
        if args.rewrite:
            preset = build(stem, preset)
            path.write_text(json.dumps(preset, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")
        errors += [f"{stem}: {p}" for p in problems(stem, preset, dests)]
    if errors:
        raise SystemExit("\n".join(errors))
    done = "rewritten" if args.rewrite else "checked"
    print(f"{len(paths)} presets {done}: eight macros each, as the table has them")


if __name__ == "__main__":
    sys.exit(main())
