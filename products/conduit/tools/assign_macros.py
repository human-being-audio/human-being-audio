#!/usr/bin/env python3
"""Canonical macro & route author for Conduit's 36 factory presets.

Reads each preset's resting parameter state, preserves non-macro expressive routes
(Mod 1..6, Key Env, Collision, Phase Err, Centroid, Flux, MIDI), and assigns 8 bespoke,
distinct, non-clamping, level-safe single-word macros (strictly <= 3 routes/macro so
total routes never exceed 28 out of 32 slots, leaving >= 4 free user slots).

Usage:
  python3 products/conduit/tools/assign_macros.py --rewrite
  python3 products/conduit/tools/assign_macros.py --check
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import WORD, main, own_routes, pick, rounded_route as route, set_macros  # noqa: E402  # standalone CLI bootstrap

PRESETS = Path(__file__).resolve().parent.parent / "presets"
SLOTS = 32
FREE = 4

EARLY_FILTER_MAP = [
    [0.0, 0.0, 0.0, "smooth"],
    [0.45, 0.68, 0.0, "smooth"],
    [1.0, 1.0, 0.0, "smooth"],
]

LATE_DRIVE_MAP = [
    [0.0, 0.0, 0.0, "smooth"],
    [0.50, 0.36, 0.0, "smooth"],
    [1.0, 1.0, 0.0, "smooth"],
]


def build_macros(preset: dict) -> tuple[list[str], list[dict]]:
    force = float(preset.get("force", -0.45))
    parting = float(preset.get("parting", 0.55))
    part_w = float(preset.get("partWidth", 1.25))
    part_mode = preset.get("partMode", "Center Out")
    sens = float(preset.get("sensitivity", 0.0))
    sub_lock = float(preset.get("subLock", 0.65))
    sub_duck = float(preset.get("subDuck", 0.20))
    sub_gain = float(preset.get("subGain", 0.0))
    focus_lo = float(preset.get("focusLowHz", 110.0))
    focus_hi = float(preset.get("focusHighHz", 14000.0))
    trans_punch = float(preset.get("transPunch", 0.0))
    body_glue = float(preset.get("bodyGlue", 0.15))
    drive = float(preset.get("drive", 0.15))
    width = float(preset.get("width", 1.0))
    tilt = float(preset.get("toneTilt", 0.0))
    fmode = preset.get("filterMode", "Lowpass")
    fhz = float(preset.get("filterHz", 18000.0))
    fres = float(preset.get("filterRes", 0.08))
    sine_g = float(preset.get("sineGain", 0.0))
    noise_g = float(preset.get("noiseGain", 0.0))

    used: set[str] = set()
    names: list[str] = []
    routes: list[dict] = []

    # Macro 1: Acoustic Force Polarity (Repel <-> Sympathetic Magnet, unmistakable & level-balanced)
    if force < 0.0:
        if tilt > 1.0:
            r1 = [
                route("Macro 1", "force", min(1.0, (1.0 - force) * 0.92)),
                route("Macro 1", "toneTilt", -0.78),
                route("Macro 1", "outputGain", -0.32),
            ]
        else:
            r1 = [
                route("Macro 1", "force", min(1.0, (1.0 - force) * 0.92)),
                route("Macro 1", "magnetHarm", min(0.88, 1.0 - float(preset.get("magnetHarm", 0.35)))),
                route("Macro 1", "toneTilt", 0.56),
            ]
        names.append(pick("Magnet", used, ["Force", "Attract", "Pull"]))
    else:
        r1 = [
            route("Macro 1", "force", -min(1.0, (force + 1.0) * 0.92)),
            route("Macro 1", "toneTilt", -0.64 if tilt >= 0.0 else 0.62),
            route("Macro 1", "outputGain", -0.26 if tilt >= 0.0 else 0.08),
        ]
        names.append(pick("Repel", used, ["Carve", "Force", "Pocket"]))
    routes.extend(r1)

    # Macro 2: Stereo-Azimuth Spectral Parting sweep (works across Center Out, Key Pan, Mid Only, Side Only)
    if parting >= 0.62:
        r2 = [
            route("Macro 2", "parting", -min(0.92, parting)),
            route("Macro 2", "width", -min(0.78, width) if width >= 0.85 else min(0.78, 2.0 - width)),
            route("Macro 2", "partWidth", -min(0.82, part_w)),
        ]
        names.append(pick("Focus", used, ["Center", "Tight", "Narrow"]))
    else:
        w_dir = min(0.82, 2.0 - width) if width < 1.15 else -min(0.75, width)
        r2 = [
            route("Macro 2", "parting", min(0.92, 1.0 - parting)),
            route("Macro 2", "partWidth", min(0.75, 2.0 - part_w)),
            route("Macro 2", "width", w_dir if part_mode in ("Mid Only", "Side Only") else min(0.55, 2.0 - width)),
        ]
        names.append(pick("Parting", used, ["Halo", "Wings", "Spread"]))
    routes.extend(r2)

    # Macro 3: Sub Phase & Low-End Management (Sub Lock + Sub Duck + Sub Gain)
    if sub_lock >= 0.60:
        r3 = [
            route("Macro 3", "subDuck", min(0.78, 1.0 - sub_duck) if sub_duck < 0.45 else -min(0.70, sub_duck)),
            route("Macro 3", "subGain", -0.45 if sub_gain >= -0.5 else 0.45),
            route("Macro 3", "subPhaseDeg", 0.55),
        ]
        names.append(pick("SubCarve", used, ["SubDuck", "LowEnd", "Phase"]))
    else:
        r3 = [
            route("Macro 3", "subLock", min(0.90, 1.0 - sub_lock)),
            route("Macro 3", "subDuck", min(0.75, 1.0 - sub_duck) if sub_duck < 0.5 else -min(0.65, sub_duck)),
            route("Macro 3", "subGain", -0.35),
        ]
        names.append(pick("SubLock", used, ["Phase", "SubWeld", "Anchor"]))
    routes.extend(r3)

    # Macro 4: Spectral Focus Band & Key/Body Tilt Sculpt (bass-safe RMS trim when tilting warm)
    r4 = [
        route("Macro 4", "focusLowHz", 0.68 if focus_lo < 400.0 else -0.68),
        route("Macro 4", "toneTilt", -0.70 if tilt >= 0.0 else 0.70),
        route("Macro 4", "outputGain", -0.30 if tilt >= 0.0 else 0.08),
    ]
    names.append(pick("Band", used, ["Focus", "Tilt", "Window"]))
    routes.extend(r4)

    # Macro 5: STN Structural Balance (Tonal Sines vs Airy Noise / Transient Contrast, level-safe)
    if sine_g >= 0.0:
        r5 = [
            route("Macro 5", "sineGain", -0.98),
            route("Macro 5", "noiseGain", min(0.72, (12.0 - noise_g) / 12.0)),
            route("Macro 5", "outputGain", -0.18),
        ]
        names.append(pick("Contour", used, ["STN", "Texture", "Sculpt"]))
    else:
        r5 = [
            route("Macro 5", "sineGain", 0.78),
            route("Macro 5", "noiseGain", -0.62),
            route("Macro 5", "transGain", -0.45),
        ]
        names.append(pick("Body", used, ["Sines", "Core", "Weight"]))
    routes.extend(r5)

    # Macro 6: Transient Punch & ADAA2 Saturation Drive (strictly RMS-compensated!)
    if drive >= 0.28:
        r6 = [
            route("Macro 6", "drive", -min(0.88, drive)),
            route("Macro 6", "transPunch", -0.72 if trans_punch > -0.1 else 0.68),
            route("Macro 6", "toneTilt", 0.44 if tilt <= 0.0 else -0.40),
        ]
        names.append(pick("Clean", used, ["Smooth", "Silk", "Tame"]))
    else:
        r6 = [
            route("Macro 6", "drive", min(0.74, 1.0 - drive), LATE_DRIVE_MAP),
            route("Macro 6", "transPunch", 0.52 if trans_punch <= 0.2 else -0.52),
            route("Macro 6", "outputGain", -0.42),
        ]
        names.append(pick("Punch", used, ["Drive", "Grit", "Glue"]))
    routes.extend(r6)

    # Macro 7: Master Post-Filter sweep with Early-Entry MapCurve
    if fmode == "Highpass":
        r7 = [
            route("Macro 7", "filterHz", 0.80 if fhz < 800.0 else -0.75),
            route("Macro 7", "filterRes", 0.38 if fres < 0.35 else -0.30),
        ]
        names.append(pick("Highpass", used, ["Filter", "Cut", "Sweep"]))
    elif fhz >= 9000.0:
        r7 = [
            route("Macro 7", "filterHz", -0.88, EARLY_FILTER_MAP),
            route("Macro 7", "filterRes", 0.36 if fres < 0.30 else 0.20),
            route("Macro 7", "toneTilt", -0.26),
        ]
        names.append(pick("Filter", used, ["Cutoff", "Dark", "Tone"]))
    else:
        amt = -0.78 if fhz >= 1400.0 else 0.78
        r7 = [
            route("Macro 7", "filterHz", amt, EARLY_FILTER_MAP if amt < 0.0 else None),
            route("Macro 7", "filterRes", 0.34 if fres < 0.32 else -0.26),
        ]
        names.append(pick("Filter", used, ["Cutoff", "Open", "Tone"]))
    routes.extend(r7)

    # Macro 8: Tone Tilt & Stereo Spatial Dimension (Tilt + Width + Parting Floor)
    if tilt >= 1.0:
        r8 = [
            route("Macro 8", "toneTilt", -0.66),
            route("Macro 8", "width", -0.58 if width > 0.8 else 0.58),
            route("Macro 8", "noiseGain", -0.40),
        ]
        names.append(pick("Warm", used, ["Dark", "Weight", "Shade"]))
    else:
        r8 = [
            route("Macro 8", "toneTilt", 0.64),
            route("Macro 8", "width", min(0.70, 2.0 - width) if width < 1.25 else -0.62),
            route("Macro 8", "noiseGain", 0.42),
        ]
        names.append(pick("Air", used, ["Space", "Bright", "Sheen"]))
    routes.extend(r8)

    return names, routes


def rewritten(_, preset: dict) -> dict:
    names, macro_routes = build_macros(preset)
    return set_macros(preset, names, macro_routes + own_routes(preset))


if __name__ == "__main__":
    sys.exit(main(PRESETS, rewritten, slots=SLOTS, free=FREE, name=WORD, ascii=True, default=None))
