#!/usr/bin/env python3
"""Canonical macro & route author for Crestline's factory presets.

Reads each preset's resting parameter state, preserves non-macro expressive routes
(Mod 1..4, Env, Key, Bend, Wheel, Slide, Pressure), and writes 8 bespoke, distinct,
single-word capitalised macros (<= 9 letters), loudness-compensated and leaving
>= 4 free matrix slots out of 32.

Usage:
  python3 products/crestline/tools/assign_macros.py --rewrite
  python3 products/crestline/tools/assign_macros.py --check
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

PRESETS_DIR = Path(__file__).resolve().parent.parent / "presets"
MACRO_SOURCES = {f"Macro {i}" for i in range(1, 9)}
MAX_SLOTS = 32
MIN_FREE_SLOTS = 4


def route(src: str, dst: str, amt: float, map_curve: list | None = None) -> dict:
    d: dict = {"source": src, "dest": dst, "amount": round(float(amt), 3)}
    if map_curve is not None:
        d["map"] = map_curve
    return d


def pick(name: str, used: set[str], alts: list[str]) -> str:
    for cand in [name, *alts]:
        if cand not in used and len(cand) <= 9 and cand.isalpha() and cand[0].isupper():
            used.add(cand)
            return cand
    raise ValueError(f"exhausted unique names for {name}")


def build_macros(preset: dict, budget: int) -> tuple[list[str], list[dict]]:
    p = preset["params"]
    dispersion = float(p.get("dispersion", 0.0))
    chirp_focus = float(p.get("chirpFocus", 650.0))
    ott_depth = float(p.get("ottDepth", 0.0))
    ott_tilt = float(p.get("ottTilt", 0.0))
    low_xover = float(p.get("lowXover", 160.0))
    low_gain = float(p.get("lowGain", 0.0))
    mid_gain = float(p.get("midGain", 0.0))
    high_gain = float(p.get("highGain", 0.0))
    clip_drive = float(p.get("clipDrive", 0.0))
    clip_knee = float(p.get("clipKnee", 0.35))
    clip_tilt = float(p.get("clipPostTilt", 0.0))
    clip_on = int(p.get("clipOn", 1))
    mix = float(p.get("mix", 1.0))

    used: set[str] = set()
    names: list[str] = []
    primaries: list[list[dict]] = []
    secondaries: list[list[dict]] = []

    # Macro 1: Spectral Tilt (Bright <-> Warmth), strictly loudness-compensated against low-end RMS lift
    if ott_tilt < 0.0 or clip_tilt < 0.0:
        names.append(pick("Bright", used, ["Sheen", "Clarity", "Open"]))
        primaries.append([
            route("Macro 1", "ottTilt", 0.88),
            route("Macro 1", "highGain", 0.44),
            route("Macro 1", "lowGain", -0.34),
        ])
        secondaries.append([route("Macro 1", "clipPostTilt", 0.68)] if clip_on else [])
    else:
        names.append(pick("Warmth", used, ["Darken", "Velvet", "Mellow"]))
        primaries.append([
            route("Macro 1", "ottTilt", -0.78),
            route("Macro 1", "highGain", -0.52),
            route("Macro 1", "outputGain", -0.45),
        ])
        secondaries.append([route("Macro 1", "clipPostTilt", -0.62)] if clip_on else [])

    # Macro 2: 3-Band OTT Density (Squeeze <-> Breathe)
    if ott_depth > 0.55:
        names.append(pick("Breathe", used, ["Relax", "Open", "Unclamp"]))
        primaries.append([
            route("Macro 2", "ottDepth", -0.85),
            route("Macro 2", "midGain", -0.38 if mid_gain >= 0.0 else 0.38),
            route("Macro 2", "outputGain", -0.36),
        ])
        secondaries.append([route("Macro 2", "ottAttack", 0.55)])
    else:
        names.append(pick("Squeeze", used, ["Density", "Glue", "Clamp"]))
        depth_throw = round(min(0.85, max(0.42, 1.0 - ott_depth)), 3)
        primaries.append([
            route("Macro 2", "ottDepth", depth_throw),
            route("Macro 2", "midDownThresh", -0.40),
            route("Macro 2", "highDownThresh", -0.34),
        ])
        secondaries.append([route("Macro 2", "lowDownThresh", -0.24)])

    # Macro 3: 24-Band Bark Clip Saturation (Drive <-> Clean)
    if clip_drive > 6.5 and clip_on:
        names.append(pick("Clean", used, ["Ease", "Polish", "Calm"]))
        primaries.append([
            route("Macro 3", "clipDrive", -0.78),
            route("Macro 3", "clipPostTilt", -0.68 if clip_tilt >= 0.0 else 0.68),
            route("Macro 3", "highGain", -0.32 if high_gain >= 0.0 else 0.32),
        ])
        secondaries.append([route("Macro 3", "clipKnee", 0.55)])
    else:
        names.append(pick("Drive", used, ["Grit", "Bite", "Push"]))
        primaries.append([
            route("Macro 3", "clipDrive", 0.82),
            route("Macro 3", "clipPostTilt", 0.70 if clip_tilt <= 0.0 else -0.70),
            route("Macro 3", "outputGain", -0.38),
        ])
        secondaries.append([route("Macro 3", "clipKnee", -0.45 if clip_knee > 0.45 else 0.45)])

    # Macro 4: Low-End / Sub Weight (Sub <-> Tighten)
    if low_gain > 2.0:
        names.append(pick("Tighten", used, ["Trim", "Firm", "Lean"]))
        primaries.append([
            route("Macro 4", "lowGain", -0.68),
            route("Macro 4", "lowXover", 0.55),
            route("Macro 4", "midGain", 0.25),
        ])
        secondaries.append([route("Macro 4", "lowDownThresh", -0.40)])
    else:
        names.append(pick("Sub", used, ["Weight", "Punch", "Body"]))
        primaries.append([
            route("Macro 4", "lowGain", 0.48),
            route("Macro 4", "highGain", -0.42),
            route("Macro 4", "outputGain", -0.44),
        ])
        secondaries.append([route("Macro 4", "lowXover", -0.45 if low_xover > 150.0 else 0.48)])

    # Macro 5: Midrange Contour (Scoop <-> Focus)
    if mid_gain >= -0.5:
        names.append(pick("Scoop", used, ["Contour", "Hollow", "Smile"]))
        primaries.append([
            route("Macro 5", "midGain", -0.68),
            route("Macro 5", "highGain", 0.30),
            route("Macro 5", "outputGain", -0.14),
        ])
        secondaries.append([route("Macro 5", "highXover", 0.42)])
    else:
        names.append(pick("Focus", used, ["Forward", "Mid", "Presence"]))
        primaries.append([
            route("Macro 5", "midGain", 0.68),
            route("Macro 5", "highGain", -0.34),
            route("Macro 5", "outputGain", -0.18),
        ])
        secondaries.append([route("Macro 5", "lowXover", 0.42)])

    # Macro 6: Dispersive Chirp & Transient Conditioning (Disperse <-> Snap)
    if dispersion > 0.60:
        names.append(pick("Snap", used, ["Direct", "Transient", "Crisp"]))
        primaries.append([
            route("Macro 6", "dispersion", -0.88),
            route("Macro 6", "lowGain", -0.42),
            route("Macro 6", "highGain", 0.36),
        ])
        secondaries.append([route("Macro 6", "subAnchor", 0.58)])
    else:
        names.append(pick("Disperse", used, ["Chirp", "Phase", "Smear"]))
        primaries.append([
            route("Macro 6", "dispersion", 0.92),
            route("Macro 6", "chirpFocus", -0.55 if chirp_focus > 500.0 else 0.55),
            route("Macro 6", "midGain", 0.54 if mid_gain < 0.0 else -0.54),
        ])
        secondaries.append([route("Macro 6", "lowGain", -0.22 if mid_gain < 0.0 else 0.14)])

    # Macro 7: High-Band Air & Presence (Air <-> Tame)
    if high_gain > 2.0:
        names.append(pick("Tame", used, ["Smooth", "Silk", "Calm"]))
        primaries.append([
            route("Macro 7", "highGain", -0.68),
            route("Macro 7", "highXover", -0.48),
            route("Macro 7", "ottTilt", -0.42),
        ])
        secondaries.append([route("Macro 7", "limRelease", 0.48)])
    else:
        names.append(pick("Air", used, ["Sparkle", "Top", "Edge"]))
        primaries.append([
            route("Macro 7", "highGain", 0.68),
            route("Macro 7", "highXover", -0.52),
            route("Macro 7", "outputGain", -0.18),
        ])
        secondaries.append([route("Macro 7", "ottTilt", 0.45)])

    # Macro 8: Parallel Blend / Final Wall (Parallel <-> Smash)
    if mix > 0.72:
        names.append(pick("Parallel", used, ["Blend", "Dry", "Ease"]))
        if ott_depth < 0.15 and clip_drive < 1.0:
            primaries.append([
                route("Macro 8", "mix", -0.20),
                route("Macro 8", "clipDrive", 0.72),
                route("Macro 8", "lowGain", -0.55),
            ])
            secondaries.append([route("Macro 8", "outputGain", -0.28)])
        else:
            primaries.append([
                route("Macro 8", "mix", -0.55),
                route("Macro 8", "ottTilt", 0.74 if ott_tilt <= 0.0 else -0.74),
                route("Macro 8", "lowGain", -0.44 if ott_tilt <= 0.0 else 0.20),
            ])
            secondaries.append([route("Macro 8", "outputGain", -0.16 if ott_tilt > 0.0 else -0.04)])
    else:
        names.append(pick("Smash", used, ["Full", "Wall", "Max"]))
        primaries.append([
            route("Macro 8", "mix", min(0.62, max(0.35, 1.0 - mix))),
            route("Macro 8", "clipDrive", 0.52),
            route("Macro 8", "outputGain", -0.44),
        ])
        secondaries.append([route("Macro 8", "ceiling", -0.35)])

    routes: list[dict] = []
    for grp in primaries:
        routes.extend(grp)
    for grp in secondaries:
        for r in grp:
            if len(routes) < budget:
                routes.append(r)
    return names, routes[:budget]


def apply_to_preset(data: dict) -> dict:
    out = json.loads(json.dumps(data))
    params = out["params"]
    for i in range(1, 9):
        params[f"macro{i}"] = 0
    existing = out.get("modMatrix", [])
    kept = [r for r in existing if r.get("source") not in MACRO_SOURCES]
    budget = max(0, MAX_SLOTS - MIN_FREE_SLOTS - len(kept))
    names, macro_routes = build_macros(out, budget)
    out["macroNames"] = names
    out["modMatrix"] = kept + macro_routes
    return out


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--rewrite", action="store_true")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    if not args.rewrite and not args.check:
        args.check = True

    files = sorted(PRESETS_DIR.glob("*.json"))
    if not files:
        print("no presets found", file=sys.stderr)
        return 1

    mismatches = 0
    for path in files:
        before = json.loads(path.read_text(encoding="utf-8"))
        after = apply_to_preset(before)
        if args.rewrite:
            path.write_text(json.dumps(after, indent=4) + "\n", encoding="utf-8")
        else:
            if before.get("macroNames") != after.get("macroNames") or before.get("modMatrix") != after.get("modMatrix"):
                print(f"{path.name}: macros/routes differ from assign_macros.py", file=sys.stderr)
                mismatches += 1

    if args.check and mismatches:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
