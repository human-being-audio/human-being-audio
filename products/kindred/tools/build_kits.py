#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Writes Kindred's factory kits: recipes, each a set of settings with no sounds of its own.

Every kit starts from presets/00-init.json, which holds every parameter at its default (the plug-in's test holds it to
the table), and sets what makes it that kit: its pads' engines, regions and envelopes, its Motion lanes and their
routes, its pattern (a groove of kd/patterns.h, read from there), and each pad's family. Every pad is a recipe's:
it names no sound and is filled from the player's open map when the kit loads, the same draw for the same map.
The macros are tools/assign_macros.py's, which this runs for each kit.

Usage:
  python3 products/kindred/tools/build_kits.py           # writes presets/ and presets/programs.txt
  python3 products/kindred/tools/build_kits.py --check   # fails where a kit is not as written here
"""

from __future__ import annotations

import argparse
import copy
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assign_macros

ROOT = Path(__file__).resolve().parent.parent
PRESETS = ROOT / "presets"
INIT = "00-init"
FLEX = ("Other drum", "Other drum", "Other drum")

KITS: list[dict] = [
    {
        "stem": "01-dusty-bap",
        "name": "Dusty Bap",
        "category": "Drums",
        "groove": "Boom bap",
        "flex": ("Synth keys", "Other drum", "Other pitched"),
        "params": {
            "speed": 0.97,
            "pad1Decay": 250.0,
            "pad2Decay": 180.0,
            "pad4Decay": 60.0,
            "pad4Sustain": 0.0,
            "pad4Choke": "1",
            "pad4Pan": -0.15,
            "pad5Decay": 300.0,
            "pad5Sustain": 0.0,
            "pad5Choke": "1",
            "pad5Pan": 0.15,
            "pad7Bus": "Air",
            "pad8Bus": "Air",
        },
    },
    {
        "stem": "02-garage-shuffle",
        "name": "Garage Shuffle",
        "category": "Drums",
        "groove": "Two-step",
        "flex": ("Synth bass", "Synth keys", "Other drum"),
        "params": {
            "pad2Tune": 1.0,
            "pad3Tune": 2.0,
            "pad4Decay": 50.0,
            "pad4Sustain": 0.0,
            "pad4Choke": "1",
            "pad5Decay": 250.0,
            "pad5Sustain": 0.0,
            "pad5Choke": "1",
            "pad6Tune": -2.0,
            "pad7Mode": "Gate",
            "pad7Decay": 400.0,
            "pad7Sustain": 0.7,
            "pad8Decay": 200.0,
            "pad8Sustain": 0.0,
            "pad8Bus": "Air",
        },
    },
    {
        "stem": "03-trap-room",
        "name": "Trap Room",
        "category": "Drums",
        "groove": "Trap hats",
        "flex": ("Synth bass", "Other drum", "Synth lead"),
        "params": {
            "pad1Tune": -3.0,
            "pad1Decay": 1500.0,
            "pad1Sustain": 0.6,
            "pad1Release": 400.0,
            "pad4Decay": 40.0,
            "pad4Sustain": 0.0,
            "pad4Choke": "1",
            "pad5Choke": "1",
            "pad9Bus": "Air",
        },
    },
    {
        "stem": "04-electro-gate",
        "name": "Electro Gate",
        "category": "Drums",
        "groove": "Electro",
        "flex": ("Synth bass", "Synth lead", "Other drum"),
        "params": {
            "pad1Tune": -2.0,
            "pad3Decay": 220.0,
            "pad3Sustain": 0.0,
            "pad4Decay": 30.0,
            "pad4Sustain": 0.0,
            "pad4Choke": "1",
            "pad5Choke": "1",
            "pad6Decay": 300.0,
            "pad6Sustain": 0.0,
            "pad7Mode": "Gate",
            "pad7Sustain": 0.8,
            "pad8Mode": "Gate",
            "pad8Sustain": 0.8,
        },
    },
    {
        "stem": "05-tape-stop",
        "name": "Tape Stop",
        "category": "Motion",
        "groove": "Half-time",
        "flex": ("Synth keys", "Synth pad", "Other drum"),
        # Two lanes held at zero depth, which macros open: a slow wow on the tape's speed, and a brake each bar.
        "params": {
            "mod1Shape": "Sine",
            "mod1Rate": "1/2",
            "mod1Depth": 0.0,
            "mod2On": True,
            "mod2Shape": "Ramp Down",
            "mod2Rate": "1 bar",
            "mod2Depth": 0.0,
            "pad4Choke": "1",
            "pad5Choke": "1",
        },
        "routes": [("Mod 1", "speed", 0.08), ("Mod 2", "speed", -0.5)],
    },
    {
        "stem": "06-loop-scrub",
        "name": "Loop Scrub",
        "category": "Motion",
        "groove": "Sparse",
        "flex": ("Synth pad", "Synth keys", "Other pitched"),
        # The Flex pads loop a window of their sound slower than it was played, and a lane scrubs where it reads.
        "params": {
            "pad7Mode": "Loop",
            "pad7Engine": "Granular",
            "pad7Speed": 0.5,
            "pad7Loop": 0.25,
            "pad7End": 0.75,
            "pad7Release": 600.0,
            "pad7Bus": "Air",
            "pad8Mode": "Loop",
            "pad8Engine": "Granular",
            "pad8Speed": 0.25,
            "pad8Loop": 0.2,
            "pad8End": 0.8,
            "pad8Release": 600.0,
            "pad8Bus": "Air",
            "mod1Shape": "Triangle",
            "mod1Rate": "4 bars",
            "mod2On": True,
            "mod2Shape": "Sine",
            "mod2Rate": "2 bars",
            "mod2Depth": 0.0,
        },
        "routes": [("Mod 1", "pad7Start", 0.25), ("Mod 1", "pad8Start", 0.25), ("Mod 2", "pad7Loop", 0.15)],
    },
    {
        "stem": "07-chopped-break",
        "name": "Chopped Break",
        "category": "Motion",
        "groove": "Breakbeat",
        "flex": ("Other drum", "Other drum", "Synth keys"),
        # Stepped lanes, at zero depth until a macro opens them, move where each snare and kick hit starts.
        "params": {
            "mod1Shape": "Steps",
            "mod1Rate": "1 bar",
            "mod1Depth": 0.0,
            "mod2On": True,
            "mod2Shape": "Steps",
            "mod2Rate": "2 bars",
            "mod2Depth": 0.0,
            "pad4Choke": "1",
            "pad5Choke": "1",
        },
        "routes": [("Mod 1", "pad2Start", 0.2), ("Mod 2", "pad1Tune", 0.04), ("Mod 2", "pad7Start", 0.3)],
    },
    {
        "stem": "08-grain-cloud",
        "name": "Grain Cloud",
        "category": "Textures",
        "groove": "Sparse",
        "flex": ("Synth pad", "Piano", "Harp"),
        # Grains spliced as they fall (Smooth 0), not lined up, so the overlapping streams and taps blur into a cloud.
        "params": {
            **{
                f"pad{pad}{field}": value
                for pad in (7, 8, 9)
                for field, value in (
                    ("Mode", "Loop"),
                    ("Engine", "Granular"),
                    ("Speed", 0.5),
                    ("Size", 120.0),
                    ("Density", 6.0),
                    ("Jitter", 0.35),
                    ("Spread", 0.8),
                    ("Smooth", 0.0),
                    ("Taps", "4"),
                    ("Spacing", 0.3),
                    ("Taper", "Swell"),
                    ("Attack", 80.0),
                    ("Release", 1200.0),
                    ("Bus", "Air"),
                )
            },
            "mod1Shape": "Drift",
            "mod1Rate": "4 bars",
            "mod1Depth": 0.0,
        },
        "routes": [("Mod 1", "pad7Start", 0.2), ("Mod 1", "pad8Start", 0.2)],
    },
    {
        "stem": "09-spectral-metal",
        "name": "Spectral Metal",
        "category": "Textures",
        "groove": "Electro",
        "flex": ("Other pitched", "Other drum", "Other drum"),
        # Comb at full depth rings each clap and hat at the played pitch, and Sift drops what lies more than about
        # 45 dB under each frame's loudest, leaving the teeth.
        "params": {
            **{
                f"pad{pad}{field}": value
                for pad in (3, 4, 5, 7)
                for field, value in (
                    ("Engine", "Spectral"),
                    ("Comb", 0.55),
                    ("Sift", 0.45),
                    ("Blur", 0.2),
                    ("Low", 200.0),
                    ("High", 12000.0),
                )
            },
            "pad4Choke": "1",
            "pad5Choke": "1",
        },
    },
    {
        "stem": "10-frozen-air",
        "name": "Frozen Air",
        "category": "Textures",
        "groove": "Half-time",
        "flex": ("Synth pad", "Recorder", "Harp"),
        "params": {
            **{
                f"pad{pad}{field}": value
                for pad in (7, 8)
                for field, value in (
                    ("Mode", "Loop"),
                    ("Engine", "Spectral"),
                    ("Speed", 0.1),
                    ("Blur", 0.85),
                    ("Fill", 0.3),
                    ("Attack", 200.0),
                    ("Release", 1500.0),
                    ("Bus", "Air"),
                )
            },
            "pad9Engine": "Spectral",
            "pad9Blur": 0.5,
            "pad9Bus": "Air",
            "mod1Shape": "Drift",
            "mod1Rate": "8 bars",
            "mod1Depth": 0.0,
        },
        "routes": [("Mod 1", "pad7Start", 0.3), ("Mod 1", "pad8Formant", 0.1)],
    },
    {
        "stem": "11-additive-bells",
        "name": "Additive Bells",
        "category": "Tuned",
        "groove": "Sparse",
        "flex": ("Other pitched", "Synth keys", "Harp"),
        "params": {
            **{
                f"pad{pad}{field}": value
                for pad in (7, 8, 9)
                for field, value in (
                    ("Engine", "Additive"),
                    ("Partials", 32.0),
                    ("Inharmonic", 0.25),
                    ("Wobble", 0.3),
                    ("Noise", 0.3),
                    ("Decay", 1200.0),
                    ("Sustain", 0.0),
                    ("Release", 800.0),
                    ("Bus", "Air"),
                )
            },
            "pad8Tune": 7.0,
            "pad9Tune": 12.0,
        },
    },
    {
        "stem": "12-partial-bass",
        "name": "Partial Bass",
        "category": "Tuned",
        "groove": "Two-step",
        "flex": ("Synth bass", "Electric bass", "Synth lead"),
        "params": {
            **{
                f"pad{pad}{field}": value
                for pad in (7, 8, 9)
                for field, value in (
                    ("Engine", "Additive"),
                    ("Partials", 16.0),
                    ("OddEven", -0.4),
                    ("Wobble", 0.2),
                    ("Noise", 0.2),
                )
            },
            "pad7Mode": "Gate",
            "pad7Sustain": 0.8,
            "pad8Mode": "Gate",
            "pad8Sustain": 0.8,
            "pad8Tune": -12.0,
            "pad4Choke": "1",
            "pad5Choke": "1",
        },
    },
    {
        "stem": "13-formant-toms",
        "name": "Formant Toms",
        "category": "Tuned",
        "groove": "Boom bap",
        "flex": ("Other drum", "Other drum", "Other pitched"),
        # Formant against Tune keeps each higher tom's body where the drum has it while its pitch rises.
        "params": {
            "pad6Engine": "Additive",
            "pad6Partials": 24.0,
            "pad6Decay": 500.0,
            "pad6Sustain": 0.0,
            "pad7Engine": "Additive",
            "pad7Partials": 24.0,
            "pad7Tune": 5.0,
            "pad7Formant": -5.0,
            "pad7Decay": 500.0,
            "pad7Sustain": 0.0,
            "pad8Engine": "Spectral",
            "pad8Tune": 10.0,
            "pad8Formant": -10.0,
            "pad8Decay": 400.0,
            "pad8Sustain": 0.0,
            "pad4Choke": "1",
            "pad5Choke": "1",
        },
    },
    {
        "stem": "14-glass-current",
        "name": "Glass Current",
        "category": "Textures",
        "groove": "Sparse",
        "flex": ("Synth pad", "Piano", "Harp"),
        "live_flex": True,
        # Three sustained colours over a sparse pulse. Leave room on either side of the grain head to scrub.
        "params": {
            "pad7Engine": "Granular",
            "pad7Mode": "Loop",
            "pad7Start": 0.32,
            "pad7Loop": 0.16,
            "pad7End": 0.88,
            "pad7Speed": 0.12,
            "pad7Size": 92.0,
            "pad7Density": 3.5,
            "pad7Spread": 0.32,
            "pad7Jitter": 0.18,
            "pad7Smooth": 0.3,
            "pad7Attack": 48.0,
            "pad7Release": 880.0,
            "pad7Level": -3.0,
            "pad8Engine": "Spectral",
            "pad8Mode": "Loop",
            "pad8Speed": 0.19,
            "pad8Blur": 0.16,
            "pad8Sift": 0.13,
            "pad8Attack": 18.0,
            "pad8Release": 680.0,
            "pad8Level": -3.0,
            "pad8Pan": -0.24,
            "pad8Bus": "Air",
            "pad9Engine": "Additive",
            "pad9Mode": "Loop",
            "pad9Speed": 0.22,
            "pad9Partials": 46.0,
            "pad9Noise": 0.26,
            "pad9Attack": 6.0,
            "pad9Release": 940.0,
            "pad9Pan": 0.24,
            "pad9Level": -3.0,
            "pad9Bus": "Air",
            "mod1Shape": "Sine",
            "mod1Rate": "4 bars",
            "mod1Depth": 0.0,
        },
        "routes": [("Mod 1", "pad7Start", 0.16), ("Mod 1", "pad9OddEven", -0.32)],
    },
    {
        "stem": "15-pressure-breaks",
        "name": "Pressure Breaks",
        "category": "Motion",
        "groove": "Breakbeat",
        "flex": ("Synth bass", "Other drum", "Synth keys"),
        "live_flex": True,
        # Keep the sub on tape, stretch a throw across the snare and bend the keys without changing their pace.
        "params": {
            "tempo": 172.0,
            "swing": 0.04,
            "pad4Choke": "1",
            "pad5Choke": "1",
            "pad4Pan": -0.14,
            "pad5Pan": 0.2,
            "pad6Engine": "Additive",
            "pad6Partials": 24.0,
            "pad6Mode": "Gate",
            "pad6Release": 180.0,
            "pad7Mode": "Loop",
            "pad7Loop": 0.22,
            "pad7End": 0.78,
            "pad7Fade": 9.0,
            "pad7Release": 170.0,
            "pad7Level": -3.0,
            "pad8Mode": "Loop",
            "pad8Engine": "Granular",
            "pad8Start": 0.21,
            "pad8Loop": 0.12,
            "pad8End": 0.74,
            "pad8Speed": 0.55,
            "pad8Size": 42.0,
            "pad8Density": 3.0,
            "pad8Jitter": 0.08,
            "pad8Smooth": 0.19,
            "pad8Release": 240.0,
            "pad8Level": -4.0,
            "pad8Bus": "Air",
            "pad9Mode": "Loop",
            "pad9Engine": "Spectral",
            "pad9Speed": 0.36,
            "pad9Release": 420.0,
            "pad9Level": -3.0,
            "pad9Bus": "Air",
            "mod1Shape": "Triangle",
            "mod1Rate": "1 bar",
            "mod1Depth": 0.0,
        },
        "routes": [("Mod 1", "pad8Start", 0.17), ("Mod 1", "pad9Formant", -0.11)],
    },
]


def grooves() -> dict[str, dict]:
    """kd::kGrooves, read from kd/patterns.h: each groove's two variations as velocities, its tempo, swing and
    chain."""
    text = (ROOT / "core/include/kd/patterns.h").read_text(encoding="utf-8")
    body = text[text.index("kGrooves{{") :]
    tokens = re.findall(r'"([^"]*)"|(-?\d*\.?\d+)f?', body[: body.index("}};")])
    values: list[str | float] = [s if s else float(n) for s, n in tokens]
    out: dict[str, dict] = {}
    per = 1 + 9 + 9 + 3
    for at in range(0, len(values), per):
        name = str(values[at])
        rows = [str(row) for row in values[at + 1 : at + 19]]
        tempo, swing, chain = (float(v) for v in values[at + 19 : at + per])
        steps = [[0 if c == "." else 1 + 14 * int(c) for c in row] for row in rows]
        out[name] = {"a": steps[:9], "b": steps[9:], "tempo": tempo, "swing": swing, "chain": int(chain)}
    return out


def kit(base: dict, design: dict, grooves: dict[str, dict]) -> dict:
    preset = copy.deepcopy(base)
    preset["name"] = design["name"]
    preset["category"] = design["category"]
    params = preset["params"]
    groove = copy.deepcopy(grooves[design["groove"]])
    params["tempo"] = groove["tempo"]
    params["swing"] = groove["swing"]
    for key, value in design["params"].items():
        if key not in params:
            raise KeyError(f"{design['stem']}: no parameter {key}")
        params[key] = value
    preset["modMatrix"] = [
        {"source": source, "dest": dest, "amount": amount} for source, dest, amount in design.get("routes", [])
    ]
    for i, pad in enumerate(preset["pads"]):
        label = pad["label"] if i < 6 else design["flex"][i - 6]
        preset["pads"][i] = {"label": label, "fill": True}
    preset["chain"] = ["A", "B", "AB", "AAAB"][groove["chain"]]
    preset["patterns"] = {"A": groove["a"], "B": groove["b"]}
    if design.get("live_flex"):
        for steps in preset["patterns"].values():
            for row in steps[6:]:
                row[:] = [0] * len(row)
    return assign_macros.design(design["stem"], preset)


def written(preset: dict) -> str:
    return json.dumps(preset, indent=4, ensure_ascii=False) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="fail where a kit is not as written here")
    check = parser.parse_args().check
    base = json.loads((PRESETS / f"{INIT}.json").read_text(encoding="utf-8"))
    if any(not pad.get("fill") for pad in base["pads"]):
        print(f"{INIT}.json: every pad of a factory kit is filled from the player's map", file=sys.stderr)
        return 1
    table = grooves()
    files = {f"{INIT}.json": (PRESETS / f"{INIT}.json").read_text(encoding="utf-8")}
    for design in KITS:
        files[f"{design['stem']}.json"] = written(kit(base, design, table))
    files["programs.txt"] = "".join(f"{name}\n" for name in files if name.endswith(".json"))
    stale = [
        name
        for name, text in files.items()
        if not (PRESETS / name).is_file() or (PRESETS / name).read_text(encoding="utf-8") != text
    ]
    extra = sorted(p.name for p in PRESETS.glob("*.json") if p.name not in files)
    if check:
        problems = [f"{name}: not as tools/build_kits.py writes it (run it)" for name in stale]
        problems += [f"{name}: no kit in tools/build_kits.py" for name in extra]
        print("\n".join(problems) or f"{len(files) - 1} kits as written", file=sys.stderr if problems else sys.stdout)
        return 1 if problems else 0
    for name in stale:
        (PRESETS / name).write_text(files[name], encoding="utf-8")
    print(f"{len(files) - 1} kits, {len(stale)} written")
    return 0


if __name__ == "__main__":
    sys.exit(main())
