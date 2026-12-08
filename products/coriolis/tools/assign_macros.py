#!/usr/bin/env python3
"""Canonical macro & route author for Coriolis's 36 factory presets.

Reads each preset's resting parameter state, detects which nodes are active (so focused
1-to-3-node presets always modulate live voices instead of muted slots), preserves
non-macro expressive routes, and writes 8 bespoke, distinct, single-word capitalised
macros (<= 9 chars), leaving >= 4 free matrix slots of 32.

Usage:
  python3 products/coriolis/tools/assign_macros.py --rewrite
  python3 products/coriolis/tools/assign_macros.py --check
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
NODE_KEYS = ("A", "B", "C", "D")


def route(src: str, dst: str, amt: float, map_curve: list | None = None) -> dict:
    d: dict = {"source": src, "dest": dst, "amount": round(float(amt), 3)}
    if map_curve is not None:
        d["map"] = map_curve
    return d


def pick(name: str, used: set[str], alts: list[str]) -> str:
    for cand in [name, *alts]:
        if cand not in used and len(cand) <= 9:
            used.add(cand)
            return cand
    raise ValueError(f"exhausted unique names for {name}")


def away_from_zero(val: float, mag: float) -> float:
    return mag if val >= 0.0 else -mag


def toward_zero(val: float, cap: float = 0.95) -> float:
    if abs(val) < 0.05:
        return 0.0
    return -max(-cap, min(cap, val * 0.92))


def tilt_move(tilt: float, prefer_neg: bool = False, scale: float = 0.94) -> float:
    """Return an unclamped bipolar route amount on tilt [-12, +12] (modRange=12 dB)."""
    up = max(0.0, (12.0 - tilt) / 12.0)
    dn = max(0.0, (12.0 + tilt) / 12.0)
    if prefer_neg and dn >= 0.70:
        return -min(0.95, dn * scale)
    if not prefer_neg and up >= 0.70:
        return min(0.95, up * scale)
    return min(0.95, up * scale) if up >= dn else -min(0.95, dn * scale)


def width_move(width: float, prefer_wide: bool = False, scale: float = 0.94) -> float:
    """Return an unclamped route amount on width [0, 2] (modRange=1.0)."""
    up = max(0.0, 2.0 - width)
    dn = max(0.0, width)
    if prefer_wide and up >= 0.65:
        return min(0.95, up * scale)
    if not prefer_wide and dn >= 0.65:
        return -min(0.95, dn * scale)
    return min(0.95, up * scale) if up >= dn else -min(0.95, dn * scale)


ENGINE_MACRO_TAG = {
    "Phaser-DDL": ("Phase", ["Notch", "Sweep", "Liquid"]),
    "Doppler": ("Orbit", ["Spin", "Doppler", "Swing"]),
    "Van der Pol": ("Snarl", ["Growl", "Bite", "Excite"]),
    "Cavity": ("Cavity", ["Body", "Horn", "Box"]),
    "Octa-Chorus": ("Chorus", ["Ensemble", "Lush", "Shimmer"]),
    "Vortex": ("Vortex", ["Scatter", "Cycloid", "Swarm"]),
    "Micro-Pitch": ("Detune", ["Pitch", "Harmonic", "Shift"]),
    "Non-Lin Halo": ("Halo", ["Bloom", "Room", "Suction"]),
}


def node_info(p: dict, key: str) -> dict:
    return {
        "key": key,
        "engine": str(p.get(f"node{key}Engine", "Phaser-DDL")),
        "rate": float(p.get(f"node{key}Rate", 0.35)),
        "depth": float(p.get(f"node{key}Depth", 0.50)),
        "spread": float(p.get(f"node{key}Spread", 0.50)),
        "fb": float(p.get(f"node{key}Feedback", 0.0)),
        "level": float(p.get(f"node{key}Level", 0.0)),
    }


def build_macros(preset: dict, non_macro_count: int) -> tuple[list[str], list[dict]]:
    p = preset["params"]
    topo = str(p.get("topology", "Dual"))
    morph = float(p.get("morph", 0.25))
    swirl = float(p.get("swirl", 0.30))
    fb_b2a = float(p.get("fbBtoA", 0.0))
    fb_spiral = float(p.get("fbSpiral", 0.0))
    tilt = float(p.get("tilt", 0.0))
    cutoff = float(p.get("filterCutoff", 12000.0))
    flt_model = str(p.get("filterModel", "Thru"))
    width = float(p.get("width", 1.15))
    drive = float(p.get("drive", 0.0))
    duck = float(p.get("duck", 0.0))
    mix = float(p.get("mix", 0.50))
    sub_hz = float(p.get("subShieldHz", 110.0))

    nodes = [node_info(p, k) for k in NODE_KEYS]
    active = [n for n in nodes if n["level"] > 0.05]
    if not active:
        active = [nodes[0]]
    hero1 = active[0]
    hero2 = active[1] if len(active) > 1 else nodes[1]
    hero2_is_live = len(active) > 1
    space_node = next((n for n in reversed(active) if n["engine"] in ("Non-Lin Halo", "Vortex", "Micro-Pitch")), active[-1])

    budget = (MAX_SLOTS - MIN_FREE_SLOTS) - non_macro_count
    used: set[str] = set()
    names: list[str] = []
    routes: list[dict] = []

    def add_group(group: list[dict]) -> None:
        routes.extend(group)

    # Macro 1: Tone / Spectral Focus (loudness-compensated Tilt + Post Filter / Sub Shield)
    if flt_model not in ("Thru", "HP 12") and cutoff < 4000.0:
        names.append(pick("Bright", used, ["Air", "Open", "Sheen"]))
        g1 = [
            route("Macro 1", "tilt", 0.96),
            route("Macro 1", "filterCutoff", 0.88),
            route("Macro 1", "drive", 0.45 if drive < 0.35 else -min(0.85, drive * 0.90)),
        ]
    else:
        names.append(pick("Darken", used, ["Shade", "Warm", "Velvet"]))
        g1 = [route("Macro 1", "tilt", -0.96)]
        if flt_model not in ("Thru", "HP 12"):
            g1.append(route("Macro 1", "filterCutoff", -0.56))
        g1.append(route("Macro 1", "outputGain", -0.22))
    add_group(g1)

    # Macro 2: Structural Morph travel (coupled across Morph + active secondary node + width/tilt)
    k2 = hero2["key"]
    if morph > 0.50:
        names.append(pick("Focus", used, ["Tighten", "Anchor", "Fold"]))
        g2 = [
            route("Macro 2", "morph", -0.92),
            route("Macro 2", f"node{k2}Rate", -0.62 if hero2["rate"] > 0.45 else 0.62),
            route("Macro 2", "width", -0.88 if width > 0.95 else 0.90),
        ]
    else:
        names.append(pick("Morph", used, ["Shift", "Transform", "Warp"]))
        g2 = [
            route("Macro 2", "morph", 0.86),
            route("Macro 2", "width", -0.88 if width > 1.15 else 0.92),
            route("Macro 2", "tilt", 0.62 if tilt < 0.8 else -0.64),
        ]
    add_group(g2)

    # Macro 3: Primary active Hero 1 signature character (3 crisp routes)
    k1 = hero1["key"]
    e1 = hero1["engine"]
    tag_a, alts_a = ENGINE_MACRO_TAG.get(e1, ("Character", ["Color", "Resonate"]))
    names.append(pick(tag_a, used, alts_a))
    if e1 == "Micro-Pitch" and hero1["rate"] <= 0.35:
        # Keep micro-detune presets musically in-tune across Macro 3 travel!
        g3 = [
            route("Macro 3", f"node{k1}Depth", 0.78 if hero1["depth"] < 0.58 else -0.68),
            route("Macro 3", "width", -0.88 if width > 1.05 else 0.92),
            route("Macro 3", "tilt", 0.78 if tilt < 1.0 else -0.78),
        ]
    elif e1 == "Van der Pol":
        g3 = [
            route("Macro 3", f"node{k1}Rate", 0.72 if hero1["rate"] < 0.50 else -0.72),
            route("Macro 3", f"node{k1}Depth", 0.68 if hero1["depth"] < 0.58 else -0.68),
            route("Macro 3", "outputGain", -0.14),
        ]
    elif e1 in ("Cavity", "Non-Lin Halo", "Vortex", "Micro-Pitch"):
        g3 = [
            route("Macro 3", f"node{k1}Rate", 0.58 if hero1["rate"] < 0.50 else -0.58),
            route("Macro 3", f"node{k1}Feedback", away_from_zero(hero1["fb"], 0.52) if abs(hero1["fb"]) < 0.50 else toward_zero(hero1["fb"], 0.76)),
            route("Macro 3", "width", -0.88 if width > 1.05 else 0.92),
        ]
    else:
        g3 = [
            route("Macro 3", f"node{k1}Rate", 0.68 if hero1["rate"] < 0.50 else -0.68),
            route("Macro 3", "width", -0.88 if width > 1.05 else 0.92),
            route("Macro 3", "tilt", 0.78 if tilt < 1.2 else -0.78),
        ]
    add_group(g3)

    # Macro 4: Secondary active Hero 2 signature character (3-4 crisp routes, never starved!)
    has_lp = flt_model not in ("Thru", "HP 12")
    e2 = hero2["engine"]
    tag_b, alts_b = ENGINE_MACRO_TAG.get(e2, ("Motion", ["Contour", "Texture"]))
    names.append(pick(tag_b, used, alts_b))
    if hero2_is_live:
        if e2 == "Micro-Pitch" and hero2["rate"] <= 0.35:
            g4 = [
                route("Macro 4", f"node{k2}Level", -0.68 if hero2["level"] > 0.55 else 0.72),
                route("Macro 4", "mix", min(0.38, (1.0 - mix) * 0.85))
                if has_lp
                else route("Macro 4", "width", width_move(width, prefer_wide=False, scale=0.96)),
                route("Macro 4", "tilt", tilt_move(tilt, prefer_neg=(tilt > 0.4), scale=0.96)),
            ]
        else:
            g4 = [
                route("Macro 4", f"node{k2}Level", -0.66 if hero2["level"] > 0.68 else 0.72),
                route("Macro 4", "width", width_move(width, prefer_wide=False, scale=0.96)),
                route("Macro 4", "tilt", tilt_move(tilt, prefer_neg=(tilt > 0.4), scale=0.96)),
            ]
            if e1 == "Van der Pol" or (e2 in ("Non-Lin Halo", "Cavity") and mix > 0.52):
                g4.append(route("Macro 4", "outputGain", -0.26))
        if len(g4) < 4 and mix <= 0.52:
            g4.append(route("Macro 4", "mix", min(0.38, (1.0 - mix) * 0.72)))
    else:
        g4 = [
            route("Macro 4", f"node{k2}Level", 0.85),
            route("Macro 4", "width", width_move(width, prefer_wide=False, scale=0.96)),
            route("Macro 4", "tilt", tilt_move(tilt, prefer_neg=(tilt > 0.4), scale=0.96)),
        ]
    add_group(g4)

    # Macro 5: Swirl velocity & kinetic stereo shimmer (unclamped across both halves!)
    if swirl > 0.52:
        names.append(pick("Drift", used, ["Calm", "Float", "Slow"]))
        g5 = [
            route("Macro 5", "swirl", -min(0.90, swirl * 0.90)),
            route("Macro 5", "width", width_move(width, prefer_wide=False, scale=0.96)),
            route("Macro 5", "tilt", tilt_move(tilt, prefer_neg=True, scale=0.96)),
        ]
    else:
        names.append(pick("Swirl", used, ["Spin", "Flux", "Pulse"]))
        g5 = [
            route("Macro 5", "swirl", min(0.90, (1.0 - swirl) * 0.92)),
            route("Macro 5", "mix", min(0.42, (1.0 - mix) * 0.72))
            if mix < 0.50
            else route("Macro 5", "width", width_move(width, prefer_wide=False, scale=0.96)),
            route("Macro 5", "tilt", tilt_move(tilt, prefer_neg=False, scale=0.96)),
        ]
    add_group(g5)

    # Macro 6: Cross-Feedback Spiral / Tame (controlled musical feedback bloom!)
    if abs(fb_spiral) > 0.30 or abs(fb_b2a) > 0.35:
        names.append(pick("Tame", used, ["Damp", "Clean", "Clear"]))
        g6 = [
            route("Macro 6", "fbSpiral", toward_zero(fb_spiral, 0.88) if abs(fb_spiral) > 0.08 else -0.32),
            route("Macro 6", "width", width_move(width, prefer_wide=False, scale=0.95)),
            route("Macro 6", "tilt", tilt_move(tilt, prefer_neg=True, scale=0.95)),
        ]
        if abs(fb_b2a) > 0.08:
            g6.append(route("Macro 6", "fbBtoA", toward_zero(fb_b2a, 0.88)))
        g6 = [r for r in g6 if abs(r["amount"]) > 0.01]
    else:
        names.append(pick("Spiral", used, ["Couple", "Regen", "Surge"]))
        g6 = [
            route("Macro 6", "fbSpiral", away_from_zero(fb_spiral, 0.44)),
            route("Macro 6", "tilt", tilt_move(tilt, prefer_neg=False, scale=0.96)),
            route("Macro 6", "width", width_move(width, prefer_wide=False, scale=0.96)),
        ]
        if mix <= 0.56 and (e1 != "Cavity" or mix < 0.50):
            g6.append(route("Macro 6", "mix", min(0.36, (1.0 - mix) * 0.64)))
        elif mix > 0.50 or e1 == "Cavity":
            g6.append(route("Macro 6", "outputGain", -0.28))
    add_group(g6)

    # Macro 7: ESP Nonlinear Bus Drive & Follower Dynamics
    if drive >= 0.28 or duck > 0.45:
        names.append(pick("Duck", used, ["Pump", "Punch", "React"]))
        if duck > 0.45:
            g7 = [
                route("Macro 7", "duck", -min(0.86, duck * 0.90)),
                route("Macro 7", "mix", min(0.32, (1.0 - mix) * 0.55) if mix < 0.62 else -min(0.38, mix * 0.65)),
                route("Macro 7", "tilt", tilt_move(tilt, prefer_neg=True, scale=0.95)),
            ]
        else:
            g7 = [
                route("Macro 7", "duck", min(0.76, (1.0 - duck) * 0.80)),
                route("Macro 7", "tilt", tilt_move(tilt, prefer_neg=False, scale=0.96)),
                route("Macro 7", "mix", min(0.40, (1.0 - mix) * 0.90))
                if (has_lp and drive >= 0.42)
                else route("Macro 7", "width", width_move(width, prefer_wide=False, scale=0.96)),
            ]
    else:
        names.append(pick("Drive", used, ["Grit", "Heat", "Crush"]))
        g7 = [
            route("Macro 7", "drive", min(0.95, (1.0 - drive) * 0.95)),
            route("Macro 7", "tilt", tilt_move(tilt, prefer_neg=False, scale=0.96)),
            route("Macro 7", "width", width_move(width, prefer_wide=False, scale=0.96)),
        ]
        if mix < 0.58:
            g7.append(route("Macro 7", "mix", min(0.42, (1.0 - mix) * 0.72)))
        else:
            g7.append(route("Macro 7", "morph", min(0.55, (1.0 - morph) * 0.65) if morph < 0.45 else -0.45))
    add_group(g7)

    # Macro 8: Space & Wet/Dry Blend (loudness-balanced across active space layer)
    ks = space_node["key"]
    if mix >= 0.55:
        names.append(pick("Dry", used, ["Front", "Close", "Tight"]))
        g8 = [
            route("Macro 8", "mix", -min(0.85, mix * 0.88)),
            route("Macro 8", "width", width_move(width, prefer_wide=False, scale=0.94)),
        ]
        if mix >= 0.58:
            g8.append(route("Macro 8", "outputGain", -0.24))
    else:
        names.append(pick("Space", used, ["Wide", "Cloud", "Depth"]))
        g8 = [
            route("Macro 8", "mix", min(0.85, (1.0 - mix) * 0.88)),
            route("Macro 8", "width", width_move(width, prefer_wide=True, scale=0.94)),
        ]
    add_group(g8)

    while len(routes) > budget:
        trimmed = False
        for min_len in (3, 2):
            for src in ("Macro 2", "Macro 8", "Macro 3", "Macro 1", "Macro 4", "Macro 6", "Macro 7", "Macro 5"):
                idxs = [i for i, r in enumerate(routes) if r["source"] == src and r["dest"] != "outputGain"]
                if len(idxs) > min_len and len(routes) > budget:
                    routes.pop(idxs[-1])
                    trimmed = True
                    break
            if trimmed:
                break
        if not trimmed:
            routes.pop()

    return names, routes


def process_preset(path: Path, rewrite: bool) -> list[str]:
    errors: list[str] = []
    data = json.loads(path.read_text(encoding="utf-8"))
    existing_non_macro = [r for r in data.get("modMatrix", []) if r.get("source") not in MACRO_SOURCES]
    names, macro_routes = build_macros(data, len(existing_non_macro))
    combined = existing_non_macro + macro_routes

    if len(names) != 8:
        errors.append(f"{path.name}: expected 8 macro names, got {len(names)}")
    if len(set(names)) != 8:
        errors.append(f"{path.name}: duplicate macro names: {names}")
    for n in names:
        if len(n) > 9 or " " in n or not n[0].isupper():
            errors.append(f"{path.name}: invalid macro name {n!r}")
    if len(combined) > MAX_SLOTS - MIN_FREE_SLOTS:
        errors.append(f"{path.name}: uses {len(combined)} slots (max {MAX_SLOTS - MIN_FREE_SLOTS})")

    if rewrite:
        data["macroNames"] = names
        data["modMatrix"] = combined
        path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    else:
        if data.get("macroNames") != names or data.get("modMatrix") != combined:
            errors.append(f"{path.name}: macro names/routes out of date (run --rewrite)")
    return errors


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--rewrite", action="store_true")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    if not (args.rewrite or args.check):
        ap.error("pass --rewrite or --check")

    files = sorted(PRESETS_DIR.glob("*.json"))
    all_errors: list[str] = []
    for f in files:
        all_errors.extend(process_preset(f, rewrite=args.rewrite))

    if all_errors:
        for e in all_errors:
            print(f"ERROR: {e}", file=sys.stderr)
        return 1
    action = "Rewrote" if args.rewrite else "Checked"
    print(f"{action} {len(files)} presets cleanly.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
