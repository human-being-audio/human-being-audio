#!/usr/bin/env python3
"""Canonical macro & route author for Aperture's 36 factory presets.

Reads each preset's resting parameter state, preserves non-macro expressive routes
(Mod 1..4, Env, Key, Bend, Wheel, Slide, Pressure), and writes 8 bespoke, distinct,
single-word capitalised macros (<= 9 chars), leaving >= 4 free matrix slots out of 32.

Usage:
  python3 products/aperture/tools/assign_macros.py --rewrite
  python3 products/aperture/tools/assign_macros.py --check
"""
from __future__ import annotations

import argparse
import json
import math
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
        if cand not in used and len(cand) <= 9:
            used.add(cand)
            return cand
    raise ValueError(f"exhausted unique names for {name}")


def build_macros(preset: dict) -> tuple[list[str], list[dict]]:
    p = preset["params"]
    shape = float(p.get("shape", 0.0))
    dvn_len = float(p.get("dvnLength", 480.0))
    darkness = float(p.get("darkness", 0.35))
    balance = float(p.get("balance", 0.0))
    size = float(p.get("size", 1.0))
    decay = float(p.get("decay", 2400.0))
    diffusion = float(p.get("diffusion", 0.78))
    shimmer = float(p.get("shimmer", 0.0))
    drive = float(p.get("drive", 0.12))
    low_cut = float(p.get("lowCut", 120.0))
    high_cut = float(p.get("highCut", 9500.0))
    tilt = float(p.get("tilt", 0.0))
    width = float(p.get("width", 1.0))
    shield = float(p.get("shield", 0.25))
    duck = float(p.get("duck", 0.0))
    mix = float(p.get("mix", 0.38))
    dvn_sync = bool(p.get("dvnSync", False))
    pd_sync = bool(p.get("preDelaySync", False))
    decay_tilt = float(p.get("decayTilt", 0.0))

    used: set[str] = set()
    names: list[str] = []
    routes: list[dict] = []

    # Macro 1: Primary tone / brightness move (brighten dark chambers, mellow bright ones)
    if high_cut < 6500.0 or tilt < -1.0:
        names.append(pick("Bright", used, ["Air", "Sheen", "Open"]))
        routes.append(route("Macro 1", "highCut", 0.88))
        routes.append(route("Macro 1", "tilt", 0.72))
        if decay_tilt < 0.45:
            routes.append(route("Macro 1", "decayTilt", 0.45))
        if darkness > 0.15:
            routes.append(route("Macro 1", "darkness", -min(0.80, darkness * 0.9)))
    else:
        names.append(pick("Darken", used, ["Shade", "Mellow", "Velvet"]))
        routes.append(route("Macro 1", "highCut", -0.92))
        routes.append(route("Macro 1", "tilt", -0.95 if mix < 0.35 else -0.78))
        if decay_tilt > -0.45:
            routes.append(route("Macro 1", "decayTilt", -0.45))
        if darkness < 0.85:
            routes.append(route("Macro 1", "darkness", min(0.88, 1.0 - darkness + 0.15)))
        if shield > 0.55:
            routes.append(route("Macro 1", "shield", -0.42))

    # Macro 2: Non-exponential DVN Contour (Suction swell <-> Tight snap)
    if shape > 0.35:
        names.append(pick("Tighten", used, ["Snap", "Clamp", "Dry"]))
        routes.append(route("Macro 2", "shape", -0.85))
        if not dvn_sync:
            routes.append(route("Macro 2", "dvnLength", -0.52))
        else:
            routes.append(route("Macro 2", "darkness", -0.55 if darkness > 0.45 else 0.55))
        if balance > 0.25:
            routes.append(route("Macro 2", "balance", -0.75))
    else:
        names.append(pick("Suction", used, ["Inhale", "Swell", "Pull"]))
        routes.append(route("Macro 2", "shape", 0.95))
        if balance > 0.05:
            routes.append(route("Macro 2", "balance", -0.90))
        if not dvn_sync and dvn_len < 620.0:
            routes.append(route("Macro 2", "dvnLength", 0.65))
        elif float(p.get("dvnDensity", 0.65)) < 0.45:
            routes.append(route("Macro 2", "dvnDensity", 0.65))

    # Macro 3: Virtual Chamber Size & Doppler wall motion (scales both FDN walls and DVN window)
    if size > 1.65:
        names.append(pick("Shrink", used, ["Close", "Crush", "Tight"]))
        routes.append(route("Macro 3", "size", -0.82))
        if not dvn_sync:
            routes.append(route("Macro 3", "dvnLength", -0.55))
        if not pd_sync:
            routes.append(route("Macro 3", "preDelay", -0.45 if p.get("preDelay", 14.0) > 20.0 else 0.55))
        else:
            routes.append(route("Macro 3", "modDepth", -0.55 if p.get("modDepth", 0.3) > 0.4 else 0.60))
    else:
        names.append(pick("Chamber", used, ["Vault", "Expand", "Walls"]))
        routes.append(route("Macro 3", "size", 0.85))
        if not dvn_sync:
            routes.append(route("Macro 3", "dvnLength", 0.55))
        if not pd_sync:
            routes.append(route("Macro 3", "preDelay", 0.55))
        else:
            routes.append(route("Macro 3", "modDepth", 0.60 if p.get("modDepth", 0.3) < 0.5 else -0.50))

    # Macro 4: DAFx-26 Nonlinear Shimmer harmonic cloud
    if shimmer > 0.48:
        names.append(pick("Pure", used, ["Calm", "Clear", "Steady"]))
        routes.append(route("Macro 4", "shimmer", -min(0.95, shimmer)))
        routes.append(route("Macro 4", "highCut", -0.55 if high_cut > 4500.0 else 0.50))
        routes.append(route("Macro 4", "tilt", -0.35 if tilt >= -2.0 else 0.35))
    else:
        names.append(pick("Shimmer", used, ["Halo", "Angel", "Prism"]))
        routes.append(route("Macro 4", "shimmer", min(0.95, 1.0 - shimmer * 0.25)))
        routes.append(route("Macro 4", "tilt", 0.72 if tilt < 3.0 else -0.52))
        if balance < 0.05:
            routes.append(route("Macro 4", "balance", min(0.80, 0.55 - balance * 0.5)))
        elif high_cut < 14000.0:
            routes.append(route("Macro 4", "highCut", 0.62))
            if decay_tilt < 0.6:
                routes.append(route("Macro 4", "decayTilt", 0.45))
        elif decay < 2500.0:
            routes.append(route("Macro 4", "decay", 0.45))
        else:
            routes.append(route("Macro 4", "modDepth", 0.65 if p.get("modDepth", 0.3) < 0.5 else -0.55))

    # Macro 5: Decay RT60 Tail length
    if decay > 6500.0:
        names.append(pick("Shorten", used, ["Trim", "Curtail", "Brief"]))
        routes.append(route("Macro 5", "decay", -0.75))
        if not dvn_sync:
            routes.append(route("Macro 5", "dvnLength", -0.48))
        else:
            routes.append(route("Macro 5", "decayTilt", -0.50 if decay_tilt > 0.0 else 0.50))
    else:
        names.append(pick("Tail", used, ["Decay", "Bloom", "Hold"]))
        routes.append(route("Macro 5", "decay", 0.85))
        if not dvn_sync:
            routes.append(route("Macro 5", "dvnLength", 0.25 if dvn_len > 850.0 else 0.52))
        if balance < -0.35:
            routes.append(route("Macro 5", "balance", 0.58))

    # Macro 6: Nonlinear Loop Drive / Scattering Character
    if drive > 0.52:
        names.append(pick("Diffuse", used, ["Scatter", "Wash", "Cloud"]))
        routes.append(route("Macro 6", "diffusion", -0.82 if diffusion > 0.55 else 0.82))
        routes.append(route("Macro 6", "modDepth", 0.78))
        routes.append(route("Macro 6", "darkness", -0.55 if darkness > 0.5 else 0.60))
    else:
        names.append(pick("Drive", used, ["Grit", "Glow", "Warmth"]))
        routes.append(route("Macro 6", "drive", 0.95))
        routes.append(route("Macro 6", "tilt", -0.45 if tilt >= -1.0 else 0.45))
        routes.append(route("Macro 6", "lowCut", 0.48 if low_cut < 220.0 else -0.42))
        routes.append(route("Macro 6", "outputGain", -0.07))

    # Macro 7: Pocket / Ducking & Low-end Carve (never jumps transient peaks)
    if duck > 0.45:
        names.append(pick("Punch", used, ["Snap", "Crack", "Shield"]))
        routes.append(route("Macro 7", "duck", -0.75))
        routes.append(route("Macro 7", "lowCut", 0.60 if low_cut < 220.0 else -0.55))
        if not pd_sync:
            routes.append(route("Macro 7", "preDelay", 0.50 if p.get("preDelay", 14.0) < 40.0 else -0.45))
    else:
        names.append(pick("Duck", used, ["Pocket", "Pump", "Carve"]))
        routes.append(route("Macro 7", "duck", 0.95))
        routes.append(route("Macro 7", "envSens", 0.62))
        routes.append(route("Macro 7", "lowCut", 0.58 if low_cut < 260.0 else -0.52))

    # Macro 8: Space / Mix & Stereo Width
    if mix > 0.68:
        names.append(pick("Width", used, ["Focus", "Narrow", "Mono"]))
        routes.append(route("Macro 8", "width", -0.78 if width > 0.9 else 0.78))
        routes.append(route("Macro 8", "mix", -0.42))
    else:
        names.append(pick("Space", used, ["Depth", "Wet", "Wash"]))
        mix_throw = min(0.36 if shield > 0.30 else 0.42, 0.80 - mix)
        routes.append(route("Macro 8", "mix", mix_throw))
        routes.append(route("Macro 8", "width", 0.52 if width < 1.3 else -0.42))
        if shield > 0.30:
            routes.append(route("Macro 8", "shield", -min(0.45, shield * 0.65)))

    return names, routes


def apply_to_preset(data: dict) -> dict:
    out = json.loads(json.dumps(data))
    params = out["params"]
    for i in range(1, 9):
        params[f"macro{i}"] = 0
    existing = out.get("modMatrix", [])
    kept = [r for r in existing if r.get("source") not in MACRO_SOURCES]
    names, macro_routes = build_macros(out)
    # Enforce slot budget (>= MIN_FREE_SLOTS free out of MAX_SLOTS)
    budget = MAX_SLOTS - MIN_FREE_SLOTS
    if len(kept) + len(macro_routes) > budget:
        macro_routes = macro_routes[: max(0, budget - len(kept))]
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
            path.write_text(json.dumps(after, indent=2) + "\n", encoding="utf-8")
        else:
            if before.get("macroNames") != after.get("macroNames") or before.get("modMatrix") != after.get("modMatrix"):
                print(f"{path.name}: macros/routes differ from assign_macros.py", file=sys.stderr)
                mismatches += 1

    if args.check and mismatches:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
