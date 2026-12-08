#!/usr/bin/env python3
"""Canonical macro & route author for Recoil's 36 factory presets.

Reads each preset's resting parameter state, preserves non-macro expressive routes
(Mod 1..4, Env, Fusion, Key, Bend, Wheel, Slide, Pressure), and writes 8 bespoke, distinct,
single-word capitalised macros (<= 9 chars), leaving >= 4 free matrix slots out of 32.

Usage:
  python3 products/recoil/tools/assign_macros.py --rewrite
  python3 products/recoil/tools/assign_macros.py --check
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
    cat = preset.get("category", "General")
    shape = str(p.get("shape", "Accel"))
    cutoff = float(p.get("filterCutoff", 3200.0))
    res = float(p.get("filterRes", 0.22))
    ffusion = float(p.get("filterFusion", 0.45))
    curve = float(p.get("curve", 0.25))
    apex = float(p.get("apex", 0.70))
    note = float(p.get("targetNote", 41.0))
    fusion = float(p.get("fusionDrive", 0.62))
    sub = float(p.get("subLevel", 0.58))
    gpitch = float(p.get("grainPitch", 0.0))
    gwidth = float(p.get("grainWidth", 1.85))
    sat = float(p.get("satDrive", 0.35))
    disp = float(p.get("character", 0.22))
    width = float(p.get("stereoWidth", 1.15))
    space = float(p.get("spaceMix", 0.16))
    decay = float(p.get("spaceDecay", 480.0))
    fmodel = str(p.get("filterModel", "Ladder 12"))
    dynamics = float(p.get("dynamics", 0.0))
    chord = str(p.get("chordMode", "Mono"))

    used: set[str] = set()
    names: list[str] = []
    routes: list[dict] = []

    # Macro 1: Primary filter / tone sweep (check effective fused cutoff so sweep never saturates the 20 kHz ceiling!)
    eff_fused_cut = cutoff * (2.0 ** (ffusion * 4.0))
    if fmodel in ("HP 12", "HP 24"):
        names.append(pick("Rise" if cat in ("Club", "Wave") else "Thin", used, ["Sweep", "Lift"]))
        routes += [
            route("Macro 1", "filterCutoff", 0.56),
            route("Macro 1", "filterRes", 0.34 if res < 0.50 else -0.28),
            route("Macro 1", "filterFusion", 0.42 if ffusion < 0.35 else -0.45),
        ]
    elif fmodel in ("Comb+", "Comb-"):
        names.append(pick("Tune" if cat in ("DnB", "IDM") else "Comb", used, ["Ring", "Sweep"]))
        routes += [
            route("Macro 1", "filterCutoff", -0.52 if cutoff >= 550.0 else 0.52),
            route("Macro 1", "filterRes", 0.42 if res < 0.55 else -0.35),
            route("Macro 1", "filterFusion", 0.48 if ffusion < 0.35 else -0.48),
        ]
    elif cutoff >= 1700.0 or eff_fused_cut >= 3200.0:
        names.append(pick("Shade" if cat in ("Wave", "Hip-Hop") else "Darken", used, ["Mellow", "Veil"]))
        routes += [
            route("Macro 1", "filterCutoff", -0.58),
            route("Macro 1", "filterRes", 0.34 if res < 0.50 else -0.28),
            route("Macro 1", "filterFusion", -0.52 if ffusion > 0.05 else 0.45),
        ]
    else:
        names.append(pick("Bloom" if cat in ("Wave",) else "Sweep", used, ["Open", "Bright"]))
        routes += [
            route("Macro 1", "filterCutoff", 0.56),
            route("Macro 1", "filterRes", 0.30 if res < 0.50 else -0.28),
            route("Macro 1", "filterFusion", 0.38 if ffusion < 0.35 else -0.42),
        ]

    # Macro 2: Ballistic curve / apex geometry (in Rebound, apex and curve act in opposite signs so align them!)
    if shape == "Rebound":
        if curve >= 0.25:
            names.append(pick("Scatter" if cat in ("IDM", "DnB") else "Snap", used, ["Whip", "Release"]))
            routes += [route("Macro 2", "curve", -1.00), route("Macro 2", "apex", 0.35 if apex < 0.72 else -0.55)]
        elif apex >= 0.58:
            names.append(pick("Sustain" if cat in ("DnB", "Wave") else "Hold", used, ["Stretch", "Glide"]))
            routes += [route("Macro 2", "apex", -0.60), route("Macro 2", "curve", 0.75)]
        else:
            names.append(pick("Scatter" if cat in ("IDM", "DnB") else "Snap", used, ["Whip", "Drop"]))
            routes += [route("Macro 2", "apex", 0.55), route("Macro 2", "curve", -0.88)]
    elif curve >= 0.35:
        names.append(pick("Early" if cat in ("IDM", "DnB") else "Relax", used, ["Flatten", "Ease"]))
        routes += [route("Macro 2", "curve", -0.95), route("Macro 2", "apex", -0.45)]
    else:
        names.append(pick("Whip" if cat in ("DnB", "Phonk") else "Bend", used, ["Snap", "Gravity"]))
        routes += [route("Macro 2", "curve", 0.90), route("Macro 2", "apex", 0.40 if apex < 0.72 else -0.44)]

    # Macro 3: Target fusion pitch transposition (transposes MIDI & Auto Bar pitch cleanly)
    if note >= 52.0:
        names.append(pick("Drop", used, ["Dive", "Deep"]))
        routes += [
            route("Macro 3", "targetNote", -0.37 if chord != "Mono" else -0.52),
            route("Macro 3", "filterCutoff", -0.22),
            route("Macro 3", "outputGain", -0.05),
        ]
    else:
        names.append(pick("Climb" if cat in ("Club", "Wave") else "Pitch", used, ["Lift", "Rise"]))
        routes += [route("Macro 3", "targetNote", 0.52), route("Macro 3", "filterCutoff", 0.20)]

    # Macro 4: Grain formant pitch & PSOLA window morph
    if gpitch >= 2.5:
        names.append(pick("Body", used, ["Throat", "Ground"]))
        routes += [
            route("Macro 4", "grainPitch", -0.88),
            route("Macro 4", "grainWidth", -0.42 if gwidth > 1.55 else 0.50),
            route("Macro 4", "filterCutoff", -0.28 if cutoff >= 2000.0 else 0.28),
            route("Macro 4", "captureStart", 0.35),
        ]
    else:
        names.append(pick("Formant" if cat in ("DnB", "IDM") else "Grain", used, ["Shift", "Crack"]))
        routes += [
            route("Macro 4", "grainPitch", 0.85),
            route("Macro 4", "pitchTrack", 0.55),
            route("Macro 4", "outputGain", -0.08),
        ]

    # Macro 5: Fusion carrier & ADAA2 harmonic drive intensity
    if sat >= 0.46 and fusion >= 0.68:
        names.append(pick("Pure", used, ["Clean", "Tame"]))
        routes += [
            route("Macro 5", "satDrive", -0.90),
            route("Macro 5", "fusionDrive", -0.78),
            route("Macro 5", "filterCutoff", -0.34),
        ]
    else:
        names.append(pick("Snarl" if cat in ("DnB", "Phonk") else "Drive", used, ["Growl", "Grit"]))
        routes += [
            route("Macro 5", "satDrive", 0.92),
            route("Macro 5", "fusionDrive", 0.62 if fusion < 0.72 else -0.60),
            route("Macro 5", "filterCutoff", -0.32 if cutoff >= 2600.0 else 0.34),
            route("Macro 5", "outputGain", -0.05),
        ]

    # Macro 6: Mono sub anchor & weight
    if sub >= 0.64:
        names.append(pick("Tight", used, ["Trim", "High"]))
        if sub >= 0.72:
            routes += [
                route("Macro 6", "subLevel", -0.68),
                route("Macro 6", "subSplitHz", 0.50),
                route("Macro 6", "filterCutoff", 0.24 if cutoff < 2800.0 else -0.24),
                route("Macro 6", "outputGain", -0.09),
            ]
        else:
            routes += [
                route("Macro 6", "subLevel", -0.92),
                route("Macro 6", "subSplitHz", 0.68),
                route("Macro 6", "filterCutoff", 0.32 if cutoff < 2800.0 else -0.30),
            ]
    else:
        names.append(pick("Weight" if cat in ("DnB", "Hip-Hop", "Phonk") else "Sub", used, ["Anchor", "Low"]))
        routes += [
            route("Macro 6", "subLevel", 0.90),
            route("Macro 6", "subSplitHz", -0.50),
            route("Macro 6", "filterCutoff", -0.24),
            route("Macro 6", "outputGain", -0.13),
        ]

    # Macro 7: Resonance / Dispersion / Character sculpture
    if fmodel in ("Comb+", "Comb-", "Vowel", "Morph", "Stagger 5"):
        names.append(pick("Morph", used, ["Color", "Vowel"]))
        routes += [
            route("Macro 7", "filterShape", 0.90 if float(p.get("filterShape", 0.0)) < 0.5 else -0.90),
            route("Macro 7", "filterCutoff", 0.42 if cutoff < 1400.0 else -0.42),
            route("Macro 7", "character", 0.70),
        ]
    elif disp >= 0.50:
        names.append(pick("Focus", used, ["Dry", "Crisp"]))
        routes += [
            route("Macro 7", "character", -0.88),
            route("Macro 7", "filterFusion", -0.75 if ffusion > 0.0 else 0.75),
            route("Macro 7", "filterCutoff", -0.34 if cutoff >= 2000.0 else 0.36),
        ]
    elif dynamics <= -0.20:
        names.append(pick("Laser" if cat in ("DnB", "IDM") else "Disperse", used, ["Edge", "Sizzle"]))
        routes += [
            route("Macro 7", "character", 1.00),
            route("Macro 7", "filterCutoff", -0.22 if cutoff >= 1200.0 else 0.28),
            route("Macro 7", "filterRes", 0.42 if res < 0.45 else -0.36),
            route("Macro 7", "stereoWidth", 0.55 if width < 1.50 else -0.50),
        ]
    else:
        names.append(pick("Laser" if cat in ("DnB", "IDM") else "Disperse", used, ["Edge", "Sizzle"]))
        routes += [
            route("Macro 7", "character", 0.90),
            route("Macro 7", "filterFusion", 0.72 if ffusion < 0.30 else -0.78),
            route("Macro 7", "filterRes", 0.46 if res < 0.45 else -0.38),
            route("Macro 7", "grainWidth", -0.50 if gwidth > 1.50 else 0.55),
        ]

    # Macro 8: Stereo grain scatter & Hadamard diffusion space (exact remaining travel so both halves speak!)
    if space >= 0.40:
        names.append(pick("Close", used, ["Dry", "Tight"]))
        routes += [
            route("Macro 8", "spaceMix", -round(min(space * 1.05, 0.95), 3)),
            route("Macro 8", "spaceDecay", -0.70),
            route("Macro 8", "stereoWidth", -0.60),
        ]
    else:
        names.append(pick("Space" if cat in ("Wave", "IDM") else "Wash", used, ["Bloom", "Tail"]))
        routes += [
            route("Macro 8", "spaceMix", round(min((1.0 - space) * 1.05, 0.94), 3)),
            route("Macro 8", "spaceDecay", 0.78 if decay < 1400.0 else -0.45),
            route("Macro 8", "spaceDamp", 0.48),
            route("Macro 8", "stereoWidth", 0.60 if width < 1.45 else -0.55),
        ]

    return names, routes


def apply_to_preset(preset: dict) -> dict:
    out = json.loads(json.dumps(preset))
    # Guarantee macros rest at 0.0
    for i in range(1, 9):
        out["params"][f"macro{i}"] = 0.0

    # Preserve non-macro routes
    kept = [r for r in out.get("modMatrix", []) if r.get("source") not in MACRO_SOURCES]
    names, macro_routes = build_macros(out)
    # Trim macro routes only if total would leave fewer than MIN_FREE_SLOTS free
    max_total = MAX_SLOTS - MIN_FREE_SLOTS
    combined = kept + macro_routes
    if len(combined) > max_total:
        combined = combined[:max_total]

    out["macroNames"] = names
    out["modMatrix"] = combined
    return out


def format_preset(preset: dict) -> str:
    return json.dumps(preset, indent=4, ensure_ascii=False) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser()
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument("--rewrite", action="store_true")
    mode.add_argument("--check", action="store_true")
    args = ap.parse_args()

    files = sorted(PRESETS_DIR.glob("*.json"))
    if not files:
        print("assign_macros.py: no preset JSON files found", file=sys.stderr)
        return 1

    mismatches: list[str] = []
    for path in files:
        raw = path.read_text(encoding="utf-8")
        data = json.loads(raw)
        updated = apply_to_preset(data)
        expected = format_preset(updated)
        if args.rewrite:
            if raw != expected:
                path.write_text(expected, encoding="utf-8")
        else:
            if data.get("macroNames") != updated.get("macroNames") or data.get("modMatrix") != updated.get("modMatrix"):
                mismatches.append(path.name)

    if args.check and mismatches:
        print("Macro table mismatch in:", ", ".join(mismatches), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
