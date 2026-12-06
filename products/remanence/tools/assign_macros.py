#!/usr/bin/env python3
"""Canonical macro & route author for Remanence's 36 factory presets.

Reads each preset's resting parameter state, preserves non-macro expressive routes
(Mod 1..4, Env, Key, Bend, Wheel, Slide, Pressure), and writes 8 bespoke, distinct,
single-word capitalised macros (<= 9 chars), leaving >= 4 free matrix slots out of 32.

Usage:
  python3 products/remanence/tools/assign_macros.py --rewrite
  python3 products/remanence/tools/assign_macros.py --check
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


def route(src: str, dst: str, amt: float) -> dict:
    return {"source": src, "dest": dst, "amount": round(float(amt), 3)}


def pick(name: str, used: set[str], alts: list[str]) -> str:
    for cand in [name, *alts]:
        if cand not in used and len(cand) <= 9:
            used.add(cand)
            return cand
    raise ValueError(f"exhausted unique names for {name}")


def build_macros(preset: dict) -> tuple[list[str], list[dict]]:
    p = preset["params"]
    drive = float(p.get("drive", 0.38))
    bias = float(p.get("bias", 0.0))
    head_bump = float(p.get("headBump", 0.32))
    gap_loss = float(p.get("gapLoss", 0.24))
    wow = float(p.get("wow", 0.18))
    feedback = float(p.get("feedback", 0.48))
    dub_cut = float(p.get("dubCutoff", 4200.0))
    tilt = float(p.get("tilt", 0.0))
    width = float(p.get("width", 1.15))
    wear = float(p.get("wear", 0.15))
    duck = float(p.get("duck", 0.20))
    shield = float(p.get("shield", 0.25))
    mix = float(p.get("mix", 0.36))
    tape_bus = bool(p.get("tapeInDry", False))
    dry_bus = tape_bus and mix < 0.15

    used: set[str] = set()
    names: list[str] = []
    routes: list[dict] = []

    if dry_bus:
        # Tape Bus presets: every macro sculpts the dry WDF tape path or introduces a distinct echo throw.
        if drive >= 0.65:
            names.append(pick("Clean", used, ["Ease", "Polish"]))
            routes += [route("Macro 1", "drive", -0.82), route("Macro 1", "tilt", 0.55), route("Macro 1", "bias", -0.40)]
        else:
            names.append(pick("Oxide", used, ["Flux", "Drive"]))
            routes += [route("Macro 1", "drive", 0.85), route("Macro 1", "tilt", -0.55), route("Macro 1", "bias", 0.45)]

        names.append(pick("Throw", used, ["Dub", "Send"]))
        routes += [route("Macro 2", "mix", 0.42), route("Macro 2", "feedback", 0.45), route("Macro 2", "dubCutoff", -0.35)]

        if head_bump >= 0.52:
            names.append(pick("Tight", used, ["Trim", "Focus"]))
            routes += [route("Macro 3", "headBump", -0.78), route("Macro 3", "tilt", 0.68)]
        else:
            names.append(pick("Bump", used, ["Weight", "Body"]))
            routes += [route("Macro 3", "headBump", 0.88), route("Macro 3", "tilt", -0.68), route("Macro 3", "outputGain", -0.14)]

        if gap_loss >= 0.45:
            names.append(pick("Air", used, ["Open", "Crisp"]))
            routes += [route("Macro 4", "gapLoss", -0.48), route("Macro 4", "tilt", 0.48), route("Macro 4", "outputGain", -0.18)]
        else:
            names.append(pick("Warmth", used, ["Shade", "Soft"]))
            routes += [route("Macro 4", "gapLoss", 0.82), route("Macro 4", "tilt", -0.72), route("Macro 4", "outputGain", -0.12)]

        if wear >= 0.40:
            names.append(pick("Fresh", used, ["Mint", "New"]))
            routes += [route("Macro 5", "wear", -0.68), route("Macro 5", "gapLoss", -0.42), route("Macro 5", "tilt", 0.42), route("Macro 5", "outputGain", -0.18)]
        else:
            names.append(pick("Wear", used, ["Age", "Dust"]))
            routes += [route("Macro 5", "wear", 0.85), route("Macro 5", "gapLoss", 0.78), route("Macro 5", "tilt", -0.65), route("Macro 5", "outputGain", -0.12)]

        if tilt <= -1.0:
            names.append(pick("Bright", used, ["Sheen", "Lift"]))
            routes += [route("Macro 6", "tilt", 0.72), route("Macro 6", "headBump", -0.45), route("Macro 6", "outputGain", -0.10)]
        else:
            names.append(pick("Darken", used, ["Tilt", "Dusk"]))
            routes += [route("Macro 6", "tilt", -0.85), route("Macro 6", "gapLoss", 0.55), route("Macro 6", "outputGain", -0.14)]

        names.append(pick("Slap", used, ["Room", "Double"]))
        routes += [route("Macro 7", "mix", 0.34), route("Macro 7", "wow", 0.55), route("Macro 7", "width", 0.45)]

        names.append(pick("Cloud", used, ["Space", "Echo"]))
        routes += [route("Macro 8", "mix", 0.52), route("Macro 8", "crossFeed", 0.55), route("Macro 8", "width", 0.55)]
        return names, routes

    # Echo / Dub / Multi-Tap / Lo-Fi / Experimental presets
    # M1: Oxide Drive + Bias + Tilt (gain-compensated so peak stays steady)
    if drive >= 0.65:
        names.append(pick("Clean", used, ["Ease", "Polish"]))
        routes += [
            route("Macro 1", "drive", -0.72),
            route("Macro 1", "tilt", 0.58),
            route("Macro 1", "outputGain", -0.06),
        ]
    else:
        names.append(pick("Oxide", used, ["Flux", "Drive"]))
        routes += [
            route("Macro 1", "drive", 0.72),
            route("Macro 1", "tilt", -0.92),
            route("Macro 1", "outputGain", -0.24 if mix >= 0.85 else -0.05),
        ]

    # M2: Dub Regeneration / Feedback + Multi-Head swell
    if feedback >= 0.72:
        names.append(pick("Tame", used, ["Tight", "Dry"]))
        routes += [
            route("Macro 2", "feedback", -0.65),
            route("Macro 2", "mix", -0.36),
            route("Macro 2", "dubHpf", 0.58),
        ]
    elif mix >= 0.85:
        names.append(pick("Dub", used, ["Regen", "Swell"]))
        routes += [
            route("Macro 2", "feedback", 0.30),
            route("Macro 2", "dubCutoff", -0.65),
            route("Macro 2", "head2Level", 0.65),
        ]
    else:
        names.append(pick("Dub", used, ["Regen", "Swell"]))
        fb_amt = min(0.42, max(0.30, 0.88 - feedback))
        routes += [
            route("Macro 2", "feedback", fb_amt),
            route("Macro 2", "mix", 0.42),
            route("Macro 2", "dubCutoff", -0.52),
        ]

    # M3: Dub Filter + Tilt + Gap Loss (gain-compensated on Open to prevent peak jump)
    if dub_cut < 2400.0:
        names.append(pick("Open", used, ["Bright", "Air"]))
        routes += [
            route("Macro 3", "dubCutoff", 0.32),
            route("Macro 3", "tilt", 0.35),
            route("Macro 3", "outputGain", -0.26),
        ]
    elif feedback >= 0.88:
        names.append(pick("Darken", used, ["Filter", "Shade"]))
        routes += [
            route("Macro 3", "dubCutoff", -0.72),
            route("Macro 3", "tilt", -0.72),
            route("Macro 3", "outputGain", -0.10),
        ]
    else:
        names.append(pick("Darken", used, ["Filter", "Shade"]))
        routes += [
            route("Macro 3", "dubCutoff", -0.90),
            route("Macro 3", "tilt", -0.95),
            route("Macro 3", "outputGain", -0.18 if mix >= 0.85 else (-0.12 if tape_bus else -0.04)),
        ]

    # M4: Capstan Drift (Wow + Flutter + warm tone shift)
    if wow >= 0.50:
        names.append(pick("Steady", used, ["Lock", "True"]))
        routes += [
            route("Macro 4", "wow", -0.92),
            route("Macro 4", "flutter", -0.88),
            route("Macro 4", "tilt", 0.82),
        ]
    else:
        names.append(pick("Drift", used, ["Warble", "Tape"]))
        routes += [
            route("Macro 4", "wow", 0.96),
            route("Macro 4", "tilt", -0.85),
            route("Macro 4", "outputGain", -0.28 if mix >= 0.85 else -0.15),
        ]

    # M5: Oxide Wear + Gap Loss + Tone darkening
    if wear >= 0.45:
        names.append(pick("Fresh", used, ["Mint", "Crisp"]))
        routes += [
            route("Macro 5", "wear", -0.65),
            route("Macro 5", "tilt", 0.48),
            route("Macro 5", "outputGain", -0.16),
        ]
    elif mix >= 0.85:
        names.append(pick("Wear", used, ["Age", "Dust"]))
        routes += [
            route("Macro 5", "wear", 0.95),
            route("Macro 5", "tilt", -0.85),
            route("Macro 5", "outputGain", -0.26),
        ]
    elif tape_bus:
        names.append(pick("Wear", used, ["Age", "Dust"]))
        routes += [
            route("Macro 5", "wear", 0.92),
            route("Macro 5", "tilt", -0.82),
            route("Macro 5", "outputGain", -0.14),
        ]
    else:
        names.append(pick("Wear", used, ["Age", "Dust"]))
        gap_room = max(0.32, round(1.0 - gap_loss, 2))
        routes += [
            route("Macro 5", "wear", 0.95),
            route("Macro 5", "gapLoss", gap_room),
            route("Macro 5", "tilt", -0.88),
        ]

    # M6: Head Bump + Tilt + Sub Anchor
    if head_bump >= 0.60:
        names.append(pick("Tilt", used, ["Crisp", "Lift"]))
        routes += [
            route("Macro 6", "headBump", -0.68),
            route("Macro 6", "tilt", 0.65),
            route("Macro 6", "dubHpf", 0.52),
        ]
    else:
        names.append(pick("Bump", used, ["Warmth", "Body"]))
        routes += [
            route("Macro 6", "headBump", 0.76),
            route("Macro 6", "tilt", -0.58),
            route("Macro 6", "outputGain", -0.28 if mix >= 0.85 else -0.20),
        ]

    # M7: Groove Duck + Transient Shield
    if duck >= 0.50:
        names.append(pick("Shield", used, ["Punch", "Focus"]))
        routes += [
            route("Macro 7", "duck", -0.58),
            route("Macro 7", "shield", 0.65 if shield < 0.55 else -0.55),
            route("Macro 7", "dubHpf", 0.45),
        ]
    else:
        names.append(pick("Duck", used, ["Pocket", "Groove"]))
        routes += [
            route("Macro 7", "duck", 0.52 if mix >= 0.85 else 0.88),
            route("Macro 7", "envSens", 0.35 if mix >= 0.85 else 0.58),
            route("Macro 7", "shield", 0.55 if shield < 0.55 else -0.45),
        ]

    # M8: Echo Mix + Stereo Width (on 100%-wet Send preset, narrow stereo + filter without killing level)
    if mix >= 0.72:
        names.append(pick("Stage", used, ["Focus", "Tight"]))
        routes += [
            route("Macro 8", "width", -0.75 if width > 1.0 else 0.75),
            route("Macro 8", "dubHpf", 0.55),
            route("Macro 8", "tilt", 0.45),
        ]
    else:
        names.append(pick("Echo", used, ["Space", "Wet"]))
        routes += [
            route("Macro 8", "mix", 0.42),
            route("Macro 8", "width", 0.62 if width < 1.35 else -0.62),
            route("Macro 8", "outputGain", -0.10),
        ]

    return names, routes


def process_preset(path: Path, rewrite: bool) -> bool:
    data = json.loads(path.read_text(encoding="utf-8"))
    existing = data.get("modMatrix", [])
    kept = [r for r in existing if r.get("source") not in MACRO_SOURCES]
    names, macro_routes = build_macros(data)
    budget = MAX_SLOTS - MIN_FREE_SLOTS - len(kept)
    combined = kept + macro_routes[: max(0, budget)]

    changed = data.get("macroNames") != names or data.get("modMatrix") != combined
    if rewrite and changed:
        data["macroNames"] = names
        data["modMatrix"] = combined
        path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    return not changed


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--rewrite", action="store_true")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()

    files = sorted(PRESETS_DIR.glob("*.json"))
    if not files:
        print("No presets found", file=sys.stderr)
        return 1
    bad = 0
    for f in files:
        ok = process_preset(f, rewrite=args.rewrite)
        if not ok and args.check:
            print(f"OUT OF SYNC: {f.name}")
            bad += 1
    if args.check and bad:
        return 1
    print(f"{'Rewrote' if args.rewrite else 'Checked'} {len(files)} presets.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
