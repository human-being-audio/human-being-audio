#!/usr/bin/env python3
"""Canonical macro & route author for Bench's 36 factory presets.

Reads each preset's resting parameter state and loaded lane modules, preserves non-macro
expressive routes (Mod 1..6, Env A/B/C, Centroid, Flux, MIDI), and assigns 8 bespoke,
distinct, non-clamping, level-safe single-word macros (strictly <= 3 routes/macro so
total routes never exceed 28 out of 32 slots, leaving >= 4 free user slots).

Usage:
  python3 products/bench/tools/assign_macros.py --rewrite
  python3 products/bench/tools/assign_macros.py --check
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

EARLY_FILTER_MAP = [
    [0.0, 0.0, 0.0, "smooth"],
    [0.45, 0.68, 0.0, "smooth"],
    [1.0, 1.0, 0.0, "smooth"],
]

STEEP_EARLY_MAP = [
    [0.0, 0.0, 0.0, "smooth"],
    [0.40, 0.76, 0.0, "smooth"],
    [1.0, 1.0, 0.0, "smooth"],
]

LATE_DRIVE_MAP = [
    [0.0, 0.0, 0.0, "smooth"],
    [0.50, 0.34, 0.0, "smooth"],
    [1.0, 1.0, 0.0, "smooth"],
]


def route(src: str, dst: str, amt: float, map_curve: list | None = None) -> dict:
    d: dict = {"source": src, "dest": dst, "amount": round(float(amt), 3)}
    if map_curve is not None:
        d["map"] = map_curve
    return d


def non_clamping_dir(val: float, lo: float = 0.0, hi: float = 1.0, reach: float = 1.0, max_mag: float = 0.85) -> float:
    up = (hi - val) / reach
    dn = (val - lo) / reach
    if up >= dn:
        return min(max_mag, up)
    return -min(max_mag, dn)


def active_slot_macro(macro: str, preset: dict, lane_ch: str, fallback_name: str) -> tuple[str, list[dict]]:
    """Assign strictly <= 3 distinct, non-clamping, level-safe routes to a lane's active module."""
    split_mode = preset.get("splitMode", "STN")
    m1 = preset.get(f"lane{lane_ch}Mod1", "Bypass")
    m2 = preset.get(f"lane{lane_ch}Mod2", "Bypass")
    a1 = float(preset.get(f"lane{lane_ch}Amt1", 0.4))
    t1 = float(preset.get(f"lane{lane_ch}Tone1", 0.5))
    c1 = float(preset.get(f"lane{lane_ch}Char1", 0.4))
    a2 = float(preset.get(f"lane{lane_ch}Amt2", 0.3))
    t2 = float(preset.get(f"lane{lane_ch}Tone2", 0.5))
    c2 = float(preset.get(f"lane{lane_ch}Char2", 0.35))
    gain = float(preset.get(f"lane{lane_ch}Gain", 0.0))
    fb = float(preset.get("busFeedback", 0.0))

    label_map = {
        "LUT-ADAA": "Shape",
        "Loopback FM": "Index",
        "Schumann PLL": "Lock",
        "Rattle SAV": "Rattle",
        "Z-Plane": "Formant",
        "Post-P1": "Ladder",
        "Spice ADAA2": "Spice",
        "Trans Chirp": "Chirp",
        "Bode Shift": "Shift",
        "Rate+Follow": "Crush",
        "12-Pole Phaser": "Phase",
    }

    if m1 != "Bypass":
        name = label_map.get(m1, fallback_name)
        da = non_clamping_dir(a1, 0.0, 1.0, 1.0, 0.76)
        dt = non_clamping_dir(t1, 0.0, 1.0, 1.0, 0.64)
        dc = non_clamping_dir(c1, 0.0, 1.0, 1.0, 0.56)

        if m1 == "LUT-ADAA":
            cd = float(preset.get("curveDrive", 0.45))
            # Move laneAmt, curveDrive, and laneGain in the SAME direction; use LATE_DRIVE_MAP
            # when sweeping up on soft curves so both halves of knob travel deliver equal contrast.
            go_up = (a1 <= 0.48 and cd <= 0.56)
            d_amt = min(0.88, 1.0 - a1) if go_up else -min(0.85, a1)
            d_cd = min(0.88, 1.0 - cd) if go_up else -min(0.85, cd)
            drive_map = LATE_DRIVE_MAP if (go_up and split_mode != "Parallel") else None
            if lane_ch == "A":
                if split_mode == "STN" and preset.get("laneBMod1") in ("Rattle SAV", "Trans Chirp") and preset.get("laneCMod1") in ("Rattle SAV", "Post-P1"):
                    third = route(macro, "laneATone1", 0.48 if t1 <= 0.52 else -0.48)
                elif split_mode == "M/S + Sub":
                    dg = min(0.48, (12.0 - gain) / 12.0) if go_up else -min(0.48, (gain + 24.0) / 12.0)
                    third = route(macro, "laneAGain", dg)
                else:
                    dg = min(0.40, (12.0 - gain) / 12.0) if go_up else -min(0.44, (gain + 24.0) / 12.0)
                    third = route(macro, "laneAGain", dg)
                return name, [
                    route(macro, "laneAAmt1", d_amt, drive_map),
                    route(macro, "curveDrive", d_cd, drive_map),
                    third,
                ]
            return name, [
                route(macro, f"lane{lane_ch}Amt1", d_amt, drive_map),
                route(macro, "curveDrive", d_cd, drive_map),
                route(macro, f"lane{lane_ch}Tone1", 0.48 if t1 <= 0.52 else -0.48),
            ]

        if m1 == "Post-P1":
            if t1 >= 0.50:
                return name, [
                    route(macro, f"lane{lane_ch}Tone1", -min(0.74, t1), STEEP_EARLY_MAP),
                    route(macro, f"lane{lane_ch}Amt1", non_clamping_dir(a1, 0.0, 1.0, 1.0, 0.70)),
                    route(macro, f"lane{lane_ch}Char1", non_clamping_dir(c1, 0.0, 1.0, 1.0, 0.58)),
                ]
            return name, [
                route(macro, f"lane{lane_ch}Tone1", -0.46 if t1 >= 0.42 else 0.52),
                route(macro, f"lane{lane_ch}Amt1", non_clamping_dir(a1, 0.0, 1.0, 1.0, 0.70)),
                route(macro, f"lane{lane_ch}Char1", -0.52 if c1 >= 0.50 else 0.54),
            ]

        if m1 == "Spice ADAA2":
            return name, [
                route(macro, f"lane{lane_ch}Amt1", non_clamping_dir(a1, 0.0, 1.0, 1.0, 0.70)),
                route(macro, f"lane{lane_ch}Tone1", dt),
                route(macro, "outputGain", -0.18),
            ]

        if m1 == "Bode Shift":
            if lane_ch == "C" and split_mode == "3-Band" and a1 <= 0.36:
                return name, [
                    route(macro, "laneCAmt1", min(0.75, 1.0 - a1)),
                    route(macro, "laneCTone1", 0.42 if t1 <= 0.55 else -0.42),
                    route(macro, "laneCGain", 0.28),
                ]
            return name, [
                route(macro, f"lane{lane_ch}Amt1", non_clamping_dir(a1, 0.0, 1.0, 1.0, 0.62)),
                route(macro, f"lane{lane_ch}Tone1", non_clamping_dir(t1, 0.0, 1.0, 1.0, 0.46)),
                route(macro, "outputGain", -0.28 if fb > 0.12 else -0.24),
            ]

        if m1 == "Rattle SAV":
            return name, [
                route(macro, f"lane{lane_ch}Amt1", da),
                route(macro, f"lane{lane_ch}Tone1", dt),
                route(macro, "outputGain", -0.22),
            ]

        if m1 == "Loopback FM":
            return name, [
                route(macro, f"lane{lane_ch}Amt1", non_clamping_dir(a1, 0.0, 1.0, 1.0, 0.68)),
                route(macro, f"lane{lane_ch}Tone1", dt),
                route(macro, "outputGain", -0.26 if fb > 0.12 else -0.14),
            ]

        if m1 == "Z-Plane":
            if lane_ch == "A" and split_mode == "STN":
                # Drive morph + resonance + lane body presence so Z-Plane vowel peaks clearly sculpt STN sines.
                late = LATE_DRIVE_MAP if a1 < 0.35 else None
                return name, [
                    route(macro, "laneAAmt1", non_clamping_dir(a1, 0.0, 1.0, 1.0, 0.72)),
                    route(macro, "laneAChar1", min(0.55, 1.0 - c1), late),
                    route(macro, "laneAGain", (0.72 if a1 < 0.35 else 0.58) if gain <= 0.6 else -0.55, late),
                ]
            if lane_ch == "C":
                c_gain = (0.28 if split_mode == "M/S + Sub" else 0.16) if gain <= 0.6 else -0.20
                return name, [
                    route(macro, "laneCAmt1", non_clamping_dir(a1, 0.0, 1.0, 1.0, 0.78)),
                    route(macro, "laneCTone1", non_clamping_dir(t1, 0.0, 1.0, 1.0, 0.76)),
                    route(macro, "laneCGain", c_gain),
                ]
            return name, [
                route(macro, f"lane{lane_ch}Amt1", non_clamping_dir(a1, 0.0, 1.0, 1.0, 0.78)),
                route(macro, f"lane{lane_ch}Tone1", non_clamping_dir(t1, 0.0, 1.0, 1.0, 0.76)),
                route(macro, f"lane{lane_ch}Gain", 0.36 if gain <= 0.6 else -0.36),
            ]

        if m1 == "12-Pole Phaser":
            if lane_ch == "C" and split_mode in ("M/S + Sub", "Parallel"):
                return name, [
                    route(macro, "laneCAmt1", da),
                    route(macro, "laneCTone1", dt),
                    route(macro, "laneCGain", 0.30 if gain <= 1.0 else -0.32),
                ]
            return name, [
                route(macro, f"lane{lane_ch}Amt1", da),
                route(macro, f"lane{lane_ch}Tone1", dt),
                route(macro, f"lane{lane_ch}Char1", dc),
            ]

        if m1 == "Trans Chirp":
            if lane_ch in ("A", "C") and split_mode == "Parallel":
                return name, [
                    route(macro, f"lane{lane_ch}Amt1", da),
                    route(macro, f"lane{lane_ch}Char1", non_clamping_dir(c1, 0.0, 1.0, 1.0, 0.72)),
                    route(macro, f"lane{lane_ch}Gain", 0.34 if gain <= 1.2 else -0.36),
                ]
            if fb > 0.12:
                return name, [
                    route(macro, f"lane{lane_ch}Amt1", da),
                    route(macro, f"lane{lane_ch}Tone1", dt),
                    route(macro, "outputGain", -0.16),
                ]
            return name, [
                route(macro, f"lane{lane_ch}Amt1", da),
                route(macro, f"lane{lane_ch}Tone1", dt),
                route(macro, f"lane{lane_ch}Char1", dc),
            ]

        # Schumann PLL, Rate+Follow
        return name, [
            route(macro, f"lane{lane_ch}Amt1", da),
            route(macro, f"lane{lane_ch}Tone1", dt),
            route(macro, f"lane{lane_ch}Char1", dc),
        ]

    if m2 != "Bypass":
        name = label_map.get(m2, fallback_name)
        return name, [
            route(macro, f"lane{lane_ch}Amt2", non_clamping_dir(a2, 0.0, 1.0, 1.0, 0.72)),
            route(macro, f"lane{lane_ch}Tone2", non_clamping_dir(t2, 0.0, 1.0, 1.0, 0.58)),
            route(macro, f"lane{lane_ch}Char2", non_clamping_dir(c2, 0.0, 1.0, 1.0, 0.50)),
        ]

    return fallback_name, [
        route(macro, f"lane{lane_ch}Gain", 0.42 if gain <= 1.0 else -0.45),
        route(macro, f"lane{lane_ch}Width", non_clamping_dir(float(preset.get(f"lane{lane_ch}Width", 1.0)), 0.0, 2.0, 1.0, 0.75)),
    ]


def ensure_unique(name: str, used: set[str], alts: list[str]) -> str:
    if name not in used:
        used.add(name)
        return name
    for alt in alts:
        if alt not in used:
            used.add(alt)
            return alt
    idx = 2
    while f"{name}{idx}" in used:
        idx += 1
    out = f"{name}{idx}"
    used.add(out)
    return out


def build_macros(preset: dict) -> tuple[list[str], list[dict]]:
    split_mode = preset.get("splitMode", "STN")
    fb = float(preset.get("busFeedback", 0.0))
    hot_mod_count = sum(
        1
        for l in ("A", "B", "C")
        for s in (1, 2)
        if preset.get(f"lane{l}Mod{s}") in ("Spice ADAA2", "Post-P1")
    )
    used: set[str] = set()
    names: list[str] = []
    routes: list[dict] = []

    # Macro 1..3: Lanes A, B, C (strictly <= 3 routes each -> <= 9 routes)
    n1, r1 = active_slot_macro("Macro 1", preset, "A", "Body")
    names.append(ensure_unique(n1, used, ["Drive", "Body", "Sines", "Core"]))
    routes.extend(r1)

    n2, r2 = active_slot_macro("Macro 2", preset, "B", "Punch")
    names.append(ensure_unique(n2, used, ["Punch", "Attack", "Snap", "Mid"]))
    routes.extend(r2)

    n3, r3 = active_slot_macro("Macro 3", preset, "C", "Air")
    names.append(ensure_unique(n3, used, ["Air", "Edge", "Noise", "Shimmer"]))
    routes.extend(r3)

    # Macro 4: Global Morph X + primary Slot-2 sweep + level guard (3 routes -> <= 12)
    px = float(preset.get("perfX", 0.0))
    r4 = [route("Macro 4", "perfX", 0.76 if px <= 0.1 else -0.76)]
    added_slot2 = False
    for lch in ("A", "B", "C"):
        if preset.get(f"lane{lch}Mod2", "Bypass") != "Bypass":
            r4.append(route("Macro 4", f"lane{lch}Amt2", non_clamping_dir(float(preset.get(f"lane{lch}Amt2", 0.3)), 0.0, 1.0, 1.0, 0.54)))
            added_slot2 = True
            break
    if not added_slot2:
        r4.append(route("Macro 4", "toneTilt", 0.38 if float(preset.get("toneTilt", 0.0)) <= 0.5 else -0.40))
    r4.append(route("Macro 4", "outputGain", -0.24 if (fb > 0.12 or preset.get("laneBMod2") == "Spice ADAA2") else -0.14))
    names.append(ensure_unique("Morph", used, ["Sweep", "Glide", "Focus", "Axis"]))
    routes.extend(r4)

    # Macro 5: Structural Split / Crossover or Lane Balance (3 routes -> <= 15)
    if split_mode == "3-Band":
        lo = float(preset.get("splitLowHz", 180.0))
        r5 = [
            route("Macro 5", "splitLowHz", 0.62 if lo < 240.0 else -0.58),
            route("Macro 5", "laneAGain", -0.34),
            route("Macro 5", "laneBGain", 0.42 if float(preset.get("laneBGain", 0.0)) <= 0.5 else -0.40),
        ]
        names.append(ensure_unique("Split", used, ["Bands", "Cross", "Contour"]))
    elif split_mode == "M/S + Sub":
        lo = float(preset.get("splitLowHz", 150.0))
        r5 = [
            route("Macro 5", "splitLowHz", 0.65 if lo < 220.0 else -0.55),
            route("Macro 5", "laneCGain", 0.40 if float(preset.get("laneCGain", 0.0)) <= 0.8 else -0.42),
            route("Macro 5", "laneBGain", -0.22),
        ]
        names.append(ensure_unique("Side", used, ["Split", "Stereo", "Pivot"]))
    elif split_mode == "Parallel":
        r5 = [
            route("Macro 5", "laneAGain", -0.68),
            route("Macro 5", "laneBGain", 0.34),
            route("Macro 5", "laneCGain", 0.46 if fb <= 0.12 else -0.24),
        ]
        names.append(ensure_unique("Balance", used, ["Split", "Focus", "Carve"]))
    else:
        r5 = [
            route("Macro 5", "laneAGain", -0.42),
            route("Macro 5", "laneBGain", 0.28),
            route("Macro 5", "laneCGain", 0.32 if fb <= 0.12 else -0.22),
        ]
        names.append(ensure_unique("Balance", used, ["Split", "Focus", "Carve"]))
    routes.extend(r5)

    # Macro 6: Stereo Width + Tone Tilt spatial sculpt (3 routes -> <= 18)
    w = float(preset.get("width", 1.0))
    tilt = float(preset.get("toneTilt", 0.0))
    if w >= 1.25:
        r6 = [
            route("Macro 6", "width", -min(0.85, w)),
            route("Macro 6", "laneCWidth", -min(0.75, float(preset.get("laneCWidth", 1.2)))),
            route("Macro 6", "toneTilt", -0.48 if tilt >= 0.0 else 0.50),
        ]
        names.append(ensure_unique("Narrow", used, ["Mono", "Tight", "Center"]))
    else:
        r6 = [
            route("Macro 6", "width", min(0.72, 2.0 - w)),
            route("Macro 6", "laneCWidth", min(0.68, 2.0 - float(preset.get("laneCWidth", 1.1)))),
            route("Macro 6", "toneTilt", 0.48 if tilt <= 0.5 else -0.50),
        ]
        names.append(ensure_unique("Space", used, ["Width", "Spread", "Bloom"]))
    routes.extend(r6)

    # Macro 7: Master Post-Filter sweep with Early-Entry MapCurve (3 routes -> <= 21)
    fmode = preset.get("filterMode", "Lowpass")
    fhz = float(preset.get("filterHz", 16000.0))
    fres = float(preset.get("filterRes", 0.10))
    if fmode == "Highpass":
        r7 = [
            route("Macro 7", "filterHz", 0.85 if fhz < 800.0 else -0.78),
            route("Macro 7", "filterRes", 0.42 if fres < 0.35 else -0.32),
        ]
        names.append(ensure_unique("Highpass", used, ["Filter", "Cut", "Sweep"]))
    elif fmode in ("Bandpass", "Notch"):
        r7 = [
            route("Macro 7", "filterHz", -0.78 if fhz > 1400.0 else 0.78),
            route("Macro 7", "filterRes", 0.38 if fres < 0.38 else -0.32),
        ]
        names.append(ensure_unique("Filter", used, ["Notch", "Band", "Cutoff"]))
    elif fhz >= 9000.0:
        r7 = [
            route("Macro 7", "filterHz", -0.96, EARLY_FILTER_MAP),
            route("Macro 7", "filterRes", 0.42 if fres < 0.30 else 0.24),
            route("Macro 7", "toneTilt", -0.28),
        ]
        names.append(ensure_unique("Filter", used, ["Cutoff", "Dark", "Tone"]))
    else:
        amt = -0.82 if fhz >= 1200.0 else 0.80
        r7 = [
            route("Macro 7", "filterHz", amt, EARLY_FILTER_MAP if amt < 0.0 else None),
            route("Macro 7", "filterRes", 0.38 if fres < 0.32 else -0.28),
        ]
        names.append(ensure_unique("Filter", used, ["Cutoff", "Open", "Tone"]))
    routes.extend(r7)

    # Macro 8: Cross-Lane Bus Feedback + Performance Morph Y (3 routes -> <= 24!)
    py = float(preset.get("perfY", 0.0))
    if fb >= 0.35:
        r8 = [
            route("Macro 8", "busFeedback", -min(0.85, fb / 0.75)),
            route("Macro 8", "perfY", -0.72 if py >= -0.1 else 0.72),
            route("Macro 8", "mix", -0.45),
        ]
        names.append(ensure_unique("Tame", used, ["Calm", "Dry", "Clean"]))
    else:
        chaos_fb = 0.44 if hot_mod_count >= 2 else min(0.78, (0.75 - fb) / 0.75)
        chaos_py = 0.56 if hot_mod_count >= 2 else 0.74
        chaos_trim = -0.56 if hot_mod_count >= 2 else (-0.32 if hot_mod_count == 1 else -0.18)
        r8 = [
            route("Macro 8", "busFeedback", chaos_fb),
            route("Macro 8", "perfY", chaos_py if py <= 0.1 else -chaos_py),
            route("Macro 8", "outputGain", chaos_trim),
        ]
        names.append(ensure_unique("Chaos", used, ["Feedback", "Overdrive", "Surge"]))
    routes.extend(r8)

    return names, routes


def process_preset(path: Path) -> dict:
    preset = json.loads(path.read_text(encoding="utf-8"))
    existing = preset.get("modMatrix", [])
    non_macro = [r for r in existing if r.get("source") not in MACRO_SOURCES]
    names, macro_routes = build_macros(preset)

    max_total = MAX_SLOTS - MIN_FREE_SLOTS
    combined = macro_routes + non_macro
    if len(combined) > max_total:
        raise RuntimeError(f"{path.name}: {len(combined)} routes exceeds {max_total} cap!")

    preset["macroNames"] = names
    preset["modMatrix"] = combined
    return preset


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--rewrite", action="store_true")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()

    files = sorted(PRESETS_DIR.glob("*.json"))
    if not files:
        print("No presets found", file=sys.stderr)
        return 1

    dirty = 0
    for path in files:
        updated = process_preset(path)
        rendered = json.dumps(updated, indent=2) + "\n"
        current = path.read_text(encoding="utf-8")
        if args.rewrite:
            path.write_text(rendered, encoding="utf-8")
        elif args.check:
            if json.loads(current) != updated:
                print(f"OUT OF SYNC: {path.name}")
                dirty += 1

    if args.check:
        if dirty:
            print(f"{dirty} preset(s) out of sync with assign_macros.py", file=sys.stderr)
            return 1
        print(f"OK: {len(files)} presets match assign_macros.py")
    else:
        print(f"Rewrote macros for {len(files)} presets")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
