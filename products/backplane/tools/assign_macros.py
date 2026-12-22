#!/usr/bin/env python3
"""Write and verify Backplane's eight performance macros per preset.

The original bank derives its moves from the modules. The additional racks have
individual scores, with the fourth control introducing a second Motion lane.

Usage:
  python3 products/backplane/tools/assign_macros.py --rewrite
  python3 products/backplane/tools/assign_macros.py --check
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import Route, macro, main, move_routes, non_clamping_dir, own_routes, pick, set_macros
from macros_lib import rounded_route as route

PRESETS = Path(__file__).resolve().parent.parent / "presets"
SLOTS = 32
FREE = 4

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


def active_slot_macro(macro: str, preset: dict, lane_ch: str, fallback_name: str) -> tuple[str, list[Route]]:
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
        "Pedal Drive": "Pedal",
        "Trans Chirp": "Chirp",
        "Bode Shift": "Shift",
        "Key Crush": "Crush",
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
            go_up = a1 <= 0.48 and cd <= 0.56
            d_amt = min(0.88, 1.0 - a1) if go_up else -min(0.85, a1)
            d_cd = min(0.88, 1.0 - cd) if go_up else -min(0.85, cd)
            drive_map = LATE_DRIVE_MAP if (go_up and split_mode != "Parallel") else None
            if lane_ch == "A":
                if (
                    split_mode == "STN"
                    and preset.get("laneBMod1") in ("Rattle SAV", "Trans Chirp")
                    and preset.get("laneCMod1") in ("Rattle SAV", "Post-P1")
                ):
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

        if m1 == "Pedal Drive":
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

        # Schumann PLL, Key Crush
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
        route(
            macro,
            f"lane{lane_ch}Width",
            non_clamping_dir(float(preset.get(f"lane{lane_ch}Width", 1.0)), 0.0, 2.0, 1.0, 0.75),
        ),
    ]


def build_macros(preset: dict) -> tuple[list[str], list[Route]]:
    split_mode = preset.get("splitMode", "STN")
    fb = float(preset.get("busFeedback", 0.0))
    hot_mod_count = sum(
        1 for lane in ("A", "B", "C") for s in (1, 2) if preset.get(f"lane{lane}Mod{s}") in ("Pedal Drive", "Post-P1")
    )
    used: set[str] = set()
    names: list[str] = []
    routes: list[Route] = []

    # Macro 1..3: Lanes A, B, C
    n1, r1 = active_slot_macro("Macro 1", preset, "A", "Body")
    names.append(pick(n1, used, ["Drive", "Body", "Sines", "Core"]))
    routes.extend(r1)

    n2, r2 = active_slot_macro("Macro 2", preset, "B", "Punch")
    names.append(pick(n2, used, ["Punch", "Attack", "Snap", "Mid"]))
    routes.extend(r2)

    n3, r3 = active_slot_macro("Macro 3", preset, "C", "Air")
    names.append(pick(n3, used, ["Air", "Edge", "Noise", "Shimmer"]))
    routes.extend(r3)

    # Macro 4: Global Morph X + primary Slot-2 sweep + level guard
    px = float(preset.get("perfX", 0.0))
    r4 = [route("Macro 4", "perfX", 0.76 if px <= 0.1 else -0.76)]
    added_slot2 = False
    for lch in ("A", "B", "C"):
        if preset.get(f"lane{lch}Mod2", "Bypass") != "Bypass":
            r4.append(
                route(
                    "Macro 4",
                    f"lane{lch}Amt2",
                    non_clamping_dir(float(preset.get(f"lane{lch}Amt2", 0.3)), 0.0, 1.0, 1.0, 0.54),
                )
            )
            added_slot2 = True
            break
    if not added_slot2:
        r4.append(route("Macro 4", "toneTilt", 0.38 if float(preset.get("toneTilt", 0.0)) <= 0.5 else -0.40))
    r4.append(
        route("Macro 4", "outputGain", -0.24 if (fb > 0.12 or preset.get("laneBMod2") == "Pedal Drive") else -0.14)
    )
    names.append(pick("Morph", used, ["Sweep", "Glide", "Focus", "Axis"]))
    routes.extend(r4)

    # Macro 5: Structural Split / Crossover or Lane Balance
    if split_mode == "3-Band":
        lo = float(preset.get("splitLowHz", 180.0))
        r5 = [
            route("Macro 5", "splitLowHz", 0.62 if lo < 240.0 else -0.58),
            route("Macro 5", "laneAGain", -0.34),
            route("Macro 5", "laneBGain", 0.42 if float(preset.get("laneBGain", 0.0)) <= 0.5 else -0.40),
        ]
        names.append(pick("Split", used, ["Bands", "Cross", "Contour"]))
    elif split_mode == "M/S + Sub":
        lo = float(preset.get("splitLowHz", 150.0))
        r5 = [
            route("Macro 5", "splitLowHz", 0.65 if lo < 220.0 else -0.55),
            route("Macro 5", "laneCGain", 0.40 if float(preset.get("laneCGain", 0.0)) <= 0.8 else -0.42),
            route("Macro 5", "laneBGain", -0.22),
        ]
        names.append(pick("Side", used, ["Split", "Stereo", "Pivot"]))
    elif split_mode == "Parallel":
        r5 = [
            route("Macro 5", "laneAGain", -0.68),
            route("Macro 5", "laneBGain", 0.34),
            route("Macro 5", "laneCGain", 0.46 if fb <= 0.12 else -0.24),
        ]
        names.append(pick("Balance", used, ["Split", "Focus", "Carve"]))
    else:
        r5 = [
            route("Macro 5", "laneAGain", -0.42),
            route("Macro 5", "laneBGain", 0.28),
            route("Macro 5", "laneCGain", 0.32 if fb <= 0.12 else -0.22),
        ]
        names.append(pick("Balance", used, ["Split", "Focus", "Carve"]))
    routes.extend(r5)

    # Macro 6: Stereo Width + Tone Tilt spatial sculpt
    w = float(preset.get("width", 1.0))
    tilt = float(preset.get("toneTilt", 0.0))
    if w >= 1.25:
        r6 = [
            route("Macro 6", "width", -min(0.85, w)),
            route("Macro 6", "laneCWidth", -min(0.75, float(preset.get("laneCWidth", 1.2)))),
            route("Macro 6", "toneTilt", -0.48 if tilt >= 0.0 else 0.50),
        ]
        names.append(pick("Narrow", used, ["Mono", "Tight", "Center"]))
    else:
        r6 = [
            route("Macro 6", "width", min(0.72, 2.0 - w)),
            route("Macro 6", "laneCWidth", min(0.68, 2.0 - float(preset.get("laneCWidth", 1.1)))),
            route("Macro 6", "toneTilt", 0.48 if tilt <= 0.5 else -0.50),
        ]
        names.append(pick("Space", used, ["Width", "Spread", "Bloom"]))
    routes.extend(r6)

    # Macro 7: Master Post-Filter sweep with Early-Entry MapCurve
    fmode = preset.get("filterMode", "Lowpass")
    fhz = float(preset.get("filterHz", 16000.0))
    fres = float(preset.get("filterRes", 0.10))
    if fmode == "Highpass":
        r7 = [
            route("Macro 7", "filterHz", 0.85 if fhz < 800.0 else -0.78),
            route("Macro 7", "filterRes", 0.42 if fres < 0.35 else -0.32),
        ]
        names.append(pick("Highpass", used, ["Filter", "Cut", "Sweep"]))
    elif fmode in ("Bandpass", "Notch"):
        r7 = [
            route("Macro 7", "filterHz", -0.78 if fhz > 1400.0 else 0.78),
            route("Macro 7", "filterRes", 0.38 if fres < 0.38 else -0.32),
        ]
        names.append(pick("Filter", used, ["Notch", "Band", "Cutoff"]))
    elif fhz >= 9000.0:
        r7 = [
            route("Macro 7", "filterHz", -0.96, EARLY_FILTER_MAP),
            route("Macro 7", "filterRes", 0.42 if fres < 0.30 else 0.24),
            route("Macro 7", "toneTilt", -0.28),
        ]
        names.append(pick("Filter", used, ["Cutoff", "Dark", "Tone"]))
    else:
        amt = -0.82 if fhz >= 1200.0 else 0.80
        r7 = [
            route("Macro 7", "filterHz", amt, EARLY_FILTER_MAP if amt < 0.0 else None),
            route("Macro 7", "filterRes", 0.38 if fres < 0.32 else -0.28),
        ]
        names.append(pick("Filter", used, ["Cutoff", "Open", "Tone"]))
    routes.extend(r7)

    # Macro 8: Cross-Lane Bus Feedback + Performance Morph Y
    py = float(preset.get("perfY", 0.0))
    if fb >= 0.35:
        r8 = [
            route("Macro 8", "busFeedback", -min(0.85, fb / 0.75)),
            route("Macro 8", "perfY", -0.72 if py >= -0.1 else 0.72),
            route("Macro 8", "mix", -0.45),
        ]
        names.append(pick("Tame", used, ["Calm", "Dry", "Clean"]))
    else:
        chaos_fb = 0.44 if hot_mod_count >= 2 else min(0.78, (0.75 - fb) / 0.75)
        chaos_py = 0.56 if hot_mod_count >= 2 else 0.74
        chaos_trim = -0.56 if hot_mod_count >= 2 else (-0.32 if hot_mod_count == 1 else -0.18)
        r8 = [
            route("Macro 8", "busFeedback", chaos_fb),
            route("Macro 8", "perfY", chaos_py if py <= 0.1 else -chaos_py),
            route("Macro 8", "outputGain", chaos_trim),
        ]
        names.append(pick("Chaos", used, ["Feedback", "Overdrive", "Surge"]))
    routes.extend(r8)

    return names, routes


SWEEP = [[0.0, 0.0, 0.0, "smooth"], [0.5, 0.51, 0.0, "smooth"], [1.0, 1.0, 0.0, "smooth"]]

PERFORMANCE = {
    "p037-pirate-radio": (
        macro("Dial", laneAAmt1=(-0.66, LATE_DRIVE_MAP), laneATone1=-0.56, laneAChar1=0.76),
        macro("Crush", laneBAmt1=0.46, laneBTone1=-0.56, laneBChar1=0.46),
        macro("Shift", laneCAmt1=0.66, laneCTone1=0.46, perfX=0.71),
        macro("Wobble", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Drive", laneAAmt2=0.56, laneATone2=0.76, outputGain=(-0.2, SWEEP)),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p038-cathedral-of-tin": (
        macro("Belfry", laneAAmt1=(-0.56, EARLY_FILTER_MAP), laneATone1=-0.66, perfY=0.43),
        macro("Punch", laneBAmt1=0.46, laneBTone1=-0.76, perfX=-0.73),
        macro("Shift", laneCAmt1=0.56, laneCTone1=0.46),
        macro("Sway", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Phase", laneAAmt2=0.66, laneATone2=-0.56, perfX=-0.73),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Shade", filterHz=(-0.43, SWEEP), toneTilt=-0.57, width=-0.46),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p039-underpass-choir": (
        macro("Mouth", laneBAmt1=(-0.56, LATE_DRIVE_MAP), laneBTone1=-0.66, perfX=-0.73),
        macro("Throat", laneBAmt2=0.66, laneBTone2=0.46, laneBChar2=-0.66),
        macro("Phase", laneCAmt1=-0.56, laneCTone1=-0.56, perfX=-0.73),
        macro("Chant", mod2Depth=(0.96, SWEEP), mod2Speed=0.5, perfX=0.34),
        macro("Shift", laneCAmt2=0.56, laneCTone2=0.76),
        macro("Bend", perfX=-0.92, perfY=0.89),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=-0.28),
        macro("Send", busFeedback=0.61, mix=0.08, width=0.76),
    ),
    "p040-velvet-guillotine": (
        macro("Sever", laneBAmt1=(-0.56, EARLY_FILTER_MAP), laneBTone1=-0.66, outputGain=(-0.47, EARLY_FILTER_MAP)),
        macro("Drive", laneBAmt2=0.46, laneBTone2=0.66, outputGain=(-0.29, SWEEP)),
        macro("Crush", laneCAmt1=-0.56, laneCTone1=0.46, perfY=-0.88),
        macro("Chop", mod2Depth=(0.96, SWEEP), perfY=-0.93),
        macro("Punch", laneCAmt2=-0.66, laneCTone2=-0.76, outputGain=(-0.21, EARLY_FILTER_MAP)),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p041-glass-elevator": (
        macro("Lift", laneAAmt1=(0.46, LATE_DRIVE_MAP), laneATone1=0.46, perfY=0.43),
        macro("Rattle", laneBAmt1=-0.66, perfX=-0.73, outputGain=(-0.1, SWEEP)),
        macro("Index", laneCAmt1=0.66, laneCTone1=0.56),
        macro("Flutter", mod2Depth=(0.96, SWEEP), mod2Speed=-0.32, perfX=0.34),
        macro("Phase", laneAAmt2=0.46, laneATone2=0.76, laneAChar2=0.56),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Thin", filterHz=(0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=0.24),
        macro("Spill", busFeedback=0.61, perfX=-0.87),
    ),
    "p042-concrete-lion": (
        macro("Roar", laneBAmt1=(0.56, EARLY_FILTER_MAP), laneBTone1=0.46, perfY=0.43),
        macro("Vowel", laneBAmt2=-0.56, laneBTone2=0.56, perfX=0.71),
        macro("Drive", laneCAmt1=0.56, laneCChar1=-0.76, laneCTone1=-0.56),
        macro("Prowl", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Phase", laneCAmt2=-0.66, laneCTone2=0.76, laneCChar2=-0.56),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Bleed", busFeedback=0.61, mix=0.11, width=0.76),
    ),
    "p043-dead-air-hotline": (
        macro("Wire", laneAAmt1=(-0.56, LATE_DRIVE_MAP), laneATone1=-0.66, perfX=-0.73),
        macro("Punch", laneBAmt1=-0.56, laneBTone1=-0.66, perfX=-0.73),
        macro("Shift", laneCAmt1=-0.56, laneCTone1=0.76, perfX=0.71),
        macro("Stutter", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Crush", laneAAmt2=0.46, laneATone2=0.66, laneAChar2=0.66),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Radio", filterHz=(-0.81, EARLY_FILTER_MAP), outputGain=(-0.18, EARLY_FILTER_MAP)),
        macro("Wash", busFeedback=0.36, perfX=0.64, width=0.76),
    ),
    "p044-last-train-to-saturn": (
        macro("Launch", laneBAmt1=(0.46, EARLY_FILTER_MAP), laneBTone1=-0.56, outputGain=(-0.06, SWEEP)),
        macro("Index", laneBAmt2=0.76, laneBTone2=0.66, outputGain=(-0.09, SWEEP)),
        macro("Rattle", laneCAmt1=-0.66, laneCTone1=0.66),
        macro("Orbit", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Phase", laneCAmt2=-0.56, laneCTone2=-0.56, perfX=-0.73),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Hollow", filterHz=(0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=0.24),
        macro("Wash", busFeedback=0.36, perfX=0.64, width=0.76),
    ),
    "p045-ghost-note-union": (
        macro("Ghost", laneAAmt1=(-0.76, LATE_DRIVE_MAP), laneATone1=-0.66, laneAChar1=0.56),
        macro("Rattle", laneBAmt1=0.46, laneBTone1=0.56, perfX=0.71),
        macro("Phase", laneCAmt1=0.66, laneCTone1=-0.56, perfX=-0.73),
        macro("Skip", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Crush", laneCAmt2=-0.56, laneCTone2=-0.56, laneCChar2=-0.56),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Spill", busFeedback=0.61, mix=0.13, width=0.76),
    ),
    "p046-spring-heel-jack": (
        macro("Spring", laneAAmt1=(-0.76, EARLY_FILTER_MAP), laneATone1=0.46, perfY=0.43),
        macro("Drive", laneBAmt1=0.56, laneBTone1=0.76, outputGain=(-0.35, SWEEP)),
        macro("Shift", laneCAmt1=0.46, laneCTone1=0.46, perfX=0.71),
        macro("Bounce", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Punch", laneAAmt2=0.56, laneATone2=-0.56, perfX=-0.73),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p047-block-party-intercom": (
        macro("Shout", laneAAmt1=(-0.56, LATE_DRIVE_MAP), laneATone1=-0.56, laneAChar1=0.46),
        macro("Throat", laneBAmt1=0.46, laneBTone1=0.66, perfX=0.71),
        macro("Vowel", laneCAmt1=0.46, laneCTone1=0.56, perfX=0.71),
        macro("Cutup", mod2Depth=(0.96, SWEEP), perfX=0.82),
        macro("Punch", laneAAmt2=-0.56, laneATone2=0.56, perfX=0.71),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Thin", filterHz=(0.81, EARLY_FILTER_MAP), filterRes=0.31),
        macro("Wash", busFeedback=0.36, perfX=0.64, width=0.76),
    ),
    "p048-jungle-telegraph": (
        macro("Splice", laneAAmt1=(-0.76, EARLY_FILTER_MAP), laneATone1=0.66, laneAChar1=-0.76),
        macro("Index", laneBAmt1=0.56, laneBTone1=0.46),
        macro("Rattle", laneCAmt1=-0.66, laneCTone1=0.76, perfX=0.71),
        macro("Relay", mod2Depth=(0.96, SWEEP), outputGain=(-0.19, SWEEP)),
        macro("Crush", laneAAmt2=0.46, laneATone2=0.66, outputGain=(-0.06, EARLY_FILTER_MAP)),
        macro("Wrench", perfX=0.86, perfY=0.89, outputGain=(-0.15, SWEEP)),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28, outputGain=(-0.05, SWEEP)),
        macro("Return", busFeedback=0.61, mix=0.15, width=0.76),
    ),
    "p049-basement-stairwell": (
        macro("Stairs", laneAAmt1=(-0.56, LATE_DRIVE_MAP), laneATone1=-0.76, outputGain=(-0.2, SWEEP)),
        macro("Punch", laneBAmt1=-0.66, laneBTone1=-0.66, laneBChar1=-0.56),
        macro("Throat", laneCAmt1=0.56, laneCTone1=0.76, perfX=0.71),
        macro("Stomp", mod2Depth=(0.96, SWEEP), perfX=0.82),
        macro("Phase", laneAAmt2=-0.66, laneATone2=0.46, perfX=0.71),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p050-dust-on-the-rim": (
        macro("Dust", laneAAmt1=(0.66, EARLY_FILTER_MAP), laneAChar1=-0.56, outputGain=(-0.39, SWEEP)),
        macro("Crush", laneBAmt1=-0.56, laneBTone1=-0.66, perfX=-0.73),
        macro("Phase", laneCAmt1=0.56, laneCTone1=0.76, perfX=0.71),
        macro("Shuffle", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Punch", laneAAmt2=0.46, laneATone2=0.46, laneAChar2=0.46),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p051-drums-through-glass": (
        macro("Shatter", laneBAmt1=(-0.66, LATE_DRIVE_MAP), laneBTone1=0.66, laneBChar1=0.56),
        macro("Phase", laneAAmt1=0.46, laneATone1=0.46, perfX=0.71),
        macro("Rattle", laneCAmt1=-0.76, laneCTone1=0.46, outputGain=(-0.29, SWEEP)),
        macro("Rinse", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Index", laneBAmt2=0.66, laneBTone2=0.56, outputGain=(-0.52, SWEEP)),
        macro("Bend", perfX=-0.92, perfY=0.89, outputGain=(-0.1, SWEEP)),
        macro("Thin", filterHz=(0.81, EARLY_FILTER_MAP), toneTilt=0.24),
        macro("Send", busFeedback=0.61, mix=0.06, width=0.76),
    ),
    "p052-copper-snare-club": (
        macro("Shell", laneBAmt1=(0.46, EARLY_FILTER_MAP), laneBTone1=0.46, perfY=0.43),
        macro("Carve", laneAAmt1=0.66, curveDrive=0.67, laneAChar1=0.76),
        macro("Shift", laneCAmt1=0.56, laneCTone1=-0.56),
        macro("Snap", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Punch", laneBAmt2=-0.76, laneBTone2=-0.66, perfX=-0.73),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Shade", filterHz=(-0.43, SWEEP), width=-0.46, outputGain=(-0.05, SWEEP)),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p053-back-alley-gallop": (
        macro("Hooves", laneBAmt1=(0.56, LATE_DRIVE_MAP), laneBTone1=-0.56, outputGain=(-0.39, EARLY_FILTER_MAP)),
        macro("Punch", laneAAmt1=-0.66, laneATone1=0.76, outputGain=(-0.2, SWEEP)),
        macro("Shift", laneCAmt1=0.56, laneCTone1=-0.66, perfX=-0.73),
        macro("Canter", mod2Depth=(0.96, SWEEP), outputGain=(-0.1, SWEEP)),
        macro("Phase", laneBAmt2=0.56, laneBTone2=-0.56, laneBChar2=-0.66),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Hollow", filterHz=(0.81, EARLY_FILTER_MAP), toneTilt=0.24),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p054-palm-muted-break": (
        macro("Palm", laneBAmt1=(0.46, EARLY_FILTER_MAP), perfX=-0.87),
        macro("Punch", laneBAmt2=0.46, laneBTone2=-0.56, laneBChar2=0.86),
        macro("Crush", laneCAmt1=0.46, perfX=0.71, outputGain=(-0.05, EARLY_FILTER_MAP)),
        macro("Skank", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Phase", laneCAmt2=0.46, perfX=0.71, outputGain=(-0.05, EARLY_FILTER_MAP)),
        macro("Warp", perfX=0.73, perfY=0.89, outputGain=(-0.14, EARLY_FILTER_MAP)),
        macro("Shade", filterHz=(-0.43, SWEEP), toneTilt=-0.57, width=-0.46),
        macro("Bleed", busFeedback=0.61, mix=0.14, width=0.76),
    ),
    "p055-rimshot-ricochet": (
        macro("Ricochet", laneAAmt1=(0.46, LATE_DRIVE_MAP), width=-0.83, perfY=0.84),
        macro("Punch", laneBAmt1=-0.76, laneBTone1=-0.66, outputGain=(-0.22, EARLY_FILTER_MAP)),
        macro("Index", laneCAmt1=0.66, laneCTone1=-0.56, outputGain=(-0.2, EARLY_FILTER_MAP)),
        macro("Chase", mod2Depth=(0.96, SWEEP), perfY=-0.93),
        macro("Drive", laneAAmt2=0.56, width=-0.83, outputGain=(-0.13, SWEEP)),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Thin", filterHz=(0.48, SWEEP), filterRes=0.31, toneTilt=-0.34),
        macro("Send", busFeedback=0.61, perfY=-0.93),
    ),
    "p056-after-hours-press": (
        macro("Stamp", laneAAmt1=(0.56, EARLY_FILTER_MAP), laneAChar1=0.56, outputGain=(-0.39, EARLY_FILTER_MAP)),
        macro("Phase", laneBAmt1=0.46, perfX=-0.73, outputGain=(-0.05, SWEEP)),
        macro("Punch", laneCAmt1=-0.56, perfX=0.71, outputGain=(-0.14, SWEEP)),
        macro("Breathe", mod2Depth=(0.96, SWEEP), perfY=-0.93),
        macro("Carve", laneAAmt2=0.46, laneAChar2=0.76, outputGain=(-0.09, SWEEP)),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p057-tunnel-borer": (
        macro("Bore", laneBAmt1=(-0.56, LATE_DRIVE_MAP), laneBChar1=0.46, laneBTone1=0.56),
        macro("Vowel", laneBAmt2=-0.66, laneBTone2=0.56, laneBChar2=-0.66),
        macro("Index", laneCAmt1=0.56, laneCTone1=0.56),
        macro("Drill", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Phase", laneCAmt2=0.46, laneCTone2=0.56, perfX=0.71),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=-0.28),
        macro("Spill", busFeedback=0.61, mix=0.06, width=0.76),
    ),
    "p058-subway-sermon": (
        macro("Preach", laneBAmt1=(-0.56, EARLY_FILTER_MAP), laneBTone1=-0.76, laneBChar1=0.46),
        macro("Drive", laneBAmt2=0.46, perfY=-0.88, outputGain=(-0.04, SWEEP)),
        macro("Shift", laneCAmt1=-0.56, laneCTone1=0.56),
        macro("Answer", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Throat", laneCAmt2=-0.56, laneCTone2=-0.66, laneCChar2=0.46),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p059-rubber-cable": (
        macro("Stretch", laneBAmt1=(0.46, LATE_DRIVE_MAP), laneBTone1=0.66, perfY=0.43),
        macro("Throat", laneBAmt2=0.56, laneBTone2=-0.66, perfX=-0.73),
        macro("Phase", laneCAmt1=-0.66, laneCTone1=-0.56, perfX=-0.73),
        macro("Pluck", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Drive", laneCAmt2=0.46, laneCChar2=0.46, outputGain=(-0.2, EARLY_FILTER_MAP)),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p060-chrome-mantis": (
        macro("Claws", laneBAmt1=(0.46, EARLY_FILTER_MAP), laneBTone1=0.56, perfY=0.43),
        macro("Vowel", laneBAmt2=0.46, laneBTone2=-0.76, perfX=-0.73),
        macro("Crush", laneCAmt1=0.56, laneCTone1=0.56, laneCChar1=0.46),
        macro("Skitter", mod2Depth=(0.96, SWEEP), outputGain=(-0.06, EARLY_FILTER_MAP)),
        macro("Phase", laneCAmt2=-0.56, laneCTone2=0.56, perfX=0.71),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Return", busFeedback=0.61, width=0.76, outputGain=(-0.05, SWEEP)),
    ),
    "p061-speaker-funeral": (
        macro("Coffin", laneBAmt1=(-0.66, LATE_DRIVE_MAP), laneBTone1=0.46, perfX=0.71),
        macro("Phase", laneBAmt2=-0.56, laneBTone2=0.66, perfX=0.71),
        macro("Rattle", laneCAmt1=0.66, laneCTone1=0.56),
        macro("Crawl", mod2Depth=(0.96, SWEEP), mod2Speed=-0.32, perfX=0.34),
        macro("Index", laneCAmt2=0.56, laneCTone2=0.66),
        macro("Twist", perfX=-0.81, perfY=0.89, outputGain=(-0.1, EARLY_FILTER_MAP)),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28, outputGain=(-0.05, SWEEP)),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p062-two-lane-growl": (
        macro("Snarl", laneBAmt1=(-0.66, EARLY_FILTER_MAP), laneBTone1=0.46, perfX=0.71),
        macro("Index", laneBAmt2=0.56, laneBTone2=0.76),
        macro("Throat", laneCAmt1=0.56, laneCTone1=-0.66, perfX=-0.73),
        macro("Lunge", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Shift", laneCAmt2=0.46, laneCTone2=0.66, perfX=0.71),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p063-brake-fluid": (
        macro("Brake", laneBAmt1=(0.46, LATE_DRIVE_MAP), laneBTone1=0.56, laneBChar1=0.46),
        macro("Drive", laneBAmt2=-0.56, laneBChar2=0.56, laneBTone2=0.56),
        macro("Vowel", laneCAmt1=-0.56, laneCTone1=0.46, perfX=0.71),
        macro("Slide", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Rattle", laneCAmt2=0.46, laneCTone2=0.56, perfX=0.71),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Send", busFeedback=0.61, mix=0.13, width=0.76),
    ),
    "p064-arc-welder": (
        macro("Sparks", laneBAmt1=(-0.56, EARLY_FILTER_MAP), curveDrive=0.67, laneBChar1=0.66),
        macro("Throat", laneBAmt2=-0.66, laneBTone2=0.46, laneBChar2=0.56),
        macro("Index", laneCAmt1=0.66, laneCTone1=0.66),
        macro("Arc", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Crush", laneCAmt2=-0.56, laneCTone2=0.56, laneCChar2=-0.66),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Hollow", filterHz=(-0.48, SWEEP), filterRes=0.31, toneTilt=-0.34),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p065-mouth-of-the-quarry": (
        macro("Jaw", laneBAmt1=(-0.66, LATE_DRIVE_MAP), laneBTone1=0.46, perfX=0.71),
        macro("Carve", laneAAmt1=0.66, curveDrive=0.54, laneAChar1=0.66),
        macro("Throat", laneCAmt1=-0.56, laneCTone1=-0.56, perfX=-0.73),
        macro("Chew", mod2Depth=(0.96, SWEEP), perfX=0.82),
        macro("Rattle", laneBAmt2=0.66, laneBTone2=0.56),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p066-fence-voltage": (
        macro("Fence", laneBAmt1=(-0.56, EARLY_FILTER_MAP), perfX=-0.73, outputGain=(-0.05, SWEEP)),
        macro("Vowel", laneBAmt2=0.46, laneBTone2=-0.76, perfX=-0.73),
        macro("Shift", laneCAmt1=0.56, perfX=0.71, outputGain=(-0.15, EARLY_FILTER_MAP)),
        macro("Pulse", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Drive", laneCAmt2=0.46, laneCChar2=0.46, outputGain=(-0.41, SWEEP)),
        macro("Warp", perfX=0.73, perfY=0.89, outputGain=(-0.42, SWEEP)),
        macro("Hollow", filterHz=(0.81, EARLY_FILTER_MAP), toneTilt=0.24),
        macro("Return", busFeedback=0.37, mix=-0.7, width=-0.64),
    ),
    "p067-knuckle-sandwich": (
        macro("Fist", laneBAmt1=(-0.66, LATE_DRIVE_MAP), laneBTone1=0.66, perfX=0.71),
        macro("Drive", laneAAmt1=0.66, laneAChar1=0.76, mix=-0.75),
        macro("Punch", laneCAmt1=-0.66, laneCTone1=-0.56, perfX=-0.73),
        macro("Snap", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Carve", laneBAmt2=0.46, curveDrive=-0.59, perfX=0.71),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p068-reese-in-the-rain": (
        macro("Storm", laneBAmt1=(-0.66, EARLY_FILTER_MAP), laneBTone1=0.46, perfX=0.71),
        macro("Vowel", laneBAmt2=0.56, laneBTone2=-0.76, perfX=-0.73),
        macro("Shift", laneCAmt1=0.56, laneCTone1=0.66, perfX=0.71),
        macro("Surge", mod2Depth=(0.96, SWEEP), mod2Speed=-0.32, perfX=-0.38),
        macro("Rattle", laneCAmt2=0.56, laneCTone2=-0.56),
        macro("Wrench", perfX=0.86, perfY=0.89),
        macro("Hollow", filterHz=(0.79, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=0.24),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p069-paper-halo": (
        macro("Halo", laneAAmt1=(0.56, LATE_DRIVE_MAP), laneATone1=-0.56, perfX=-0.73),
        macro("Punch", laneBAmt1=-0.56, laneBTone1=0.46, perfX=0.71),
        macro("Shift", laneCAmt1=0.66, laneCTone1=0.56),
        macro("Drift", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Phase", laneAAmt2=-0.56, laneATone2=0.46, perfX=0.71),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Thin", filterHz=(0.48, SWEEP), filterRes=0.31, toneTilt=-0.34),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p070-telephone-confessional": (
        macro("Speak", laneAAmt1=(0.46, EARLY_FILTER_MAP), laneATone1=0.56, outputGain=(-0.31, EARLY_FILTER_MAP)),
        macro("Crush", laneBAmt1=0.46, laneBTone1=-0.56, perfX=-0.73),
        macro("Rattle", laneCAmt1=-0.56, laneCTone1=0.56, outputGain=(-0.34, SWEEP)),
        macro("Chatter", mod2Depth=(0.96, SWEEP), perfY=-0.93),
        macro("Drive", laneAAmt2=0.56, laneAChar2=-0.56, outputGain=(-0.31, EARLY_FILTER_MAP)),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Radio", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28, outputGain=(-0.06, EARLY_FILTER_MAP)),
        macro("Bleed", busFeedback=0.61, perfX=-0.87),
    ),
    "p071-silk-teeth": (
        macro("Teeth", laneAAmt1=(0.56, LATE_DRIVE_MAP), perfX=-0.87),
        macro("Punch", laneBAmt1=0.56, laneBTone1=-0.66, outputGain=(-0.04, SWEEP)),
        macro("Crush", laneCAmt1=0.46, laneCTone1=0.56, laneCChar1=-0.76),
        macro("Hush", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Vowel", laneAAmt2=-0.66, laneATone2=-0.56, perfX=-0.73),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28, outputGain=(-0.22, SWEEP)),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p072-tin-foil-whisper": (
        macro("Foil", laneAAmt1=(0.46, EARLY_FILTER_MAP), laneATone1=0.66, perfY=0.43),
        macro("Rattle", laneBAmt1=0.66, laneBTone1=0.76, perfX=0.71),
        macro("Vowel", laneCAmt1=-0.56, laneCTone1=-0.56, perfX=-0.73),
        macro("Shiver", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Throat", laneAAmt2=0.46, laneATone2=0.66, perfX=0.71),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Return", busFeedback=0.61, mix=0.21, outputGain=(-0.2, SWEEP)),
    ),
    "p073-choir-behind-the-wall": (
        macro("Wall", laneAAmt1=(-0.56, LATE_DRIVE_MAP), laneATone1=-0.56, perfX=-0.73),
        macro("Drive", laneBAmt1=0.76, mix=-0.76, outputGain=(-0.38, SWEEP)),
        macro("Rattle", laneCAmt1=-0.66, perfX=-0.73, outputGain=(-0.32, SWEEP)),
        macro("Heave", mod2Depth=(0.96, SWEEP), perfX=0.82),
        macro("Throat", laneAAmt2=-0.56, laneATone2=-0.76, laneAChar2=0.56),
        macro("Twist", perfX=-0.81, perfY=-0.93, outputGain=(-0.05, SWEEP)),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), filterRes=0.31, outputGain=(-0.25, SWEEP)),
        macro("Spill", busFeedback=0.61, perfX=-0.87),
    ),
    "p074-formant-thief": (
        macro("Steal", laneAAmt1=(-0.66, EARLY_FILTER_MAP), laneATone1=0.56, perfX=0.71),
        macro("Punch", laneBAmt1=-0.56, laneBTone1=0.66, laneBChar1=-0.56),
        macro("Shift", laneCAmt1=0.46, laneCTone1=0.56, perfX=0.71),
        macro("Reply", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Index", laneAAmt2=0.66, laneATone2=0.46),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Hollow", filterHz=(0.81, EARLY_FILTER_MAP), toneTilt=0.24, outputGain=(-0.09, EARLY_FILTER_MAP)),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p075-dry-ice-breath": (
        macro("Frost", laneAAmt1=(0.56, LATE_DRIVE_MAP), laneATone1=0.66, laneAChar1=0.56),
        macro("Throat", laneBAmt1=0.56, laneBTone1=-0.56, perfX=-0.73),
        macro("Shift", laneCAmt1=0.46, laneCTone1=-0.66),
        macro("Mist", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Phase", laneAAmt2=0.46, laneATone2=0.66, laneAChar2=0.66),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Thin", filterHz=(0.81, EARLY_FILTER_MAP), mix=-0.74, outputGain=(-0.2, SWEEP)),
        macro("Send", busFeedback=0.61, mix=0.12, outputGain=(-0.23, SWEEP)),
    ),
    "p076-vowels-in-morse": (
        macro("Vowel", laneAAmt1=(-0.56, EARLY_FILTER_MAP), laneATone1=-0.56, perfX=-0.73),
        macro("Punch", laneBAmt1=-0.66, laneBTone1=-0.66, perfX=-0.73),
        macro("Drive", laneCAmt1=0.66, laneCChar1=0.56, outputGain=(-0.59, EARLY_FILTER_MAP)),
        macro("Code", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Talk", laneAAmt2=0.46, laneATone2=0.46, perfX=0.71),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Shade", toneTilt=-0.68, width=-0.85),
        macro("Wash", busFeedback=0.36, perfX=0.64, width=0.76),
    ),
    "p077-lost-carrier": (
        macro("Search", laneAAmt1=(0.56, LATE_DRIVE_MAP), laneATone1=-0.66, perfY=0.43),
        macro("Index", laneBAmt1=0.66, laneBTone1=0.46),
        macro("Shift", laneCAmt1=0.46, laneCTone1=0.56),
        macro("Panic", mod2Depth=(0.96, SWEEP), mod2Speed=-0.32, perfX=0.34),
        macro("Throat", laneAAmt2=0.56, laneATone2=-0.66, perfX=-0.73),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Hollow", filterHz=(0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=0.24),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p078-shortwave-oracle": (
        macro("Oracle", laneAAmt1=(0.46, EARLY_FILTER_MAP), laneATone1=0.66, perfY=0.43),
        macro("Punch", laneBAmt1=0.46, laneBTone1=-0.56, perfX=-0.73),
        macro("Crush", laneCAmt1=0.46, laneCTone1=0.56, perfX=0.71),
        macro("Tune", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Vowel", laneAAmt2=-0.56, laneATone2=-0.76, perfX=-0.73),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Radio", filterHz=(-0.81, EARLY_FILTER_MAP), filterRes=0.31),
        macro("Swirl", busFeedback=0.32, perfX=-0.66, width=0.67),
    ),
    "p079-bassline-event-horizon": (
        macro("Collapse", laneBAmt1=(0.46, LATE_DRIVE_MAP), laneBTone1=-0.66, perfY=0.43),
        macro("Lock", laneBAmt2=0.56, laneBTone2=0.66),
        macro("Phase", laneCAmt1=0.46, laneCTone1=0.66, perfX=0.71),
        macro("Tug", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Shift", laneCAmt2=-0.56, laneCTone2=-0.56, perfX=-0.73),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p080-clockwork-locust": (
        macro("Swarm", laneBAmt1=(-0.56, EARLY_FILTER_MAP), laneBTone1=0.46, perfY=0.43),
        macro("Index", laneBAmt2=0.66, laneBTone2=0.66, outputGain=(-0.08, EARLY_FILTER_MAP)),
        macro("Crush", laneCAmt1=-0.56, perfX=0.71, outputGain=(-0.16, SWEEP)),
        macro("Twitch", mod2Depth=(0.96, SWEEP), perfX=-0.38, outputGain=(-0.28, SWEEP)),
        macro("Rattle", laneCAmt2=-0.66, perfX=0.71, outputGain=(-0.17, SWEEP)),
        macro("Wrench", perfX=0.86, perfY=0.89, outputGain=(-0.38, SWEEP)),
        macro("Hollow", filterHz=(-0.48, SWEEP), toneTilt=-0.34),
        macro("Return", busFeedback=0.61, perfX=-0.87),
    ),
    "p081-magnetar-choir": (
        macro("Pull", laneAAmt1=(0.56, LATE_DRIVE_MAP), laneATone1=0.76, perfY=0.43),
        macro("Lock", laneBAmt1=0.46, laneBTone1=-0.66),
        macro("Shift", laneCAmt1=0.46, laneCTone1=0.46),
        macro("Flare", mod2Depth=(0.96, SWEEP), mod2Speed=0.5, perfX=0.34),
        macro("Phase", laneAAmt2=-0.66, laneATone2=-0.66, perfX=-0.73),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Thin", filterHz=(0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=0.24),
        macro("Spill", busFeedback=0.61, mix=0.31, outputGain=(-0.08, SWEEP)),
    ),
    "p082-bells-under-pressure": (
        macro("Bell", laneAAmt1=(0.66, EARLY_FILTER_MAP), laneATone1=-0.56, perfY=0.43),
        macro("Lock", laneBAmt1=0.46, laneBTone1=0.56, outputGain=(-0.07, EARLY_FILTER_MAP)),
        macro("Shift", laneCAmt1=0.56, laneCTone1=0.46),
        macro("Peal", mod2Depth=(0.96, SWEEP), mod2Speed=-0.32, perfX=-0.38),
        macro("Rattle", laneAAmt2=-0.56, laneATone2=0.56),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p083-ring-road-siren": (
        macro("Siren", laneBAmt1=(0.46, LATE_DRIVE_MAP), laneBTone1=-0.56, perfY=0.43),
        macro("Lock", laneBAmt2=0.46, laneBTone2=0.66, outputGain=(-0.12, EARLY_FILTER_MAP)),
        macro("Vowel", laneCAmt1=-0.56, laneCTone1=-0.56, perfX=-0.73),
        macro("Swerve", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Index", laneCAmt2=0.46, laneCTone2=0.66, perfX=0.71),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p084-broken-satellite": (
        macro("Dish", laneBAmt1=(-0.56, EARLY_FILTER_MAP), laneBTone1=-0.56, laneBChar1=0.56),
        macro("Lock", laneBAmt2=-0.56, laneBTone2=-0.56),
        macro("Index", laneCAmt1=0.46, laneCTone1=0.46, perfX=0.71),
        macro("Chop", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Shift", laneCAmt2=-0.56, laneCTone2=-0.76, perfX=-0.73),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Thin", filterHz=(0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=0.24),
        macro("Return", busFeedback=0.61, mix=0.28, outputGain=(-0.11, EARLY_FILTER_MAP)),
    ),
    "p085-velour-razor": (
        macro("Razor", laneAAmt1=(-0.56, LATE_DRIVE_MAP), curveDrive=0.54, perfX=0.71),
        macro("Drive", laneBAmt1=0.46, laneBTone1=0.56, outputGain=(-0.19, EARLY_FILTER_MAP)),
        macro("Phase", laneCAmt1=0.46, perfX=-0.73, outputGain=(-0.08, EARLY_FILTER_MAP)),
        macro("Strut", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Punch", laneAAmt2=-0.56, laneATone2=0.46, laneAChar2=0.46),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p086-photocopier-jam": (
        macro("Jam", laneBAmt1=(0.46, EARLY_FILTER_MAP), curveDrive=-0.52, laneBChar1=-0.66),
        macro("Crush", laneBAmt2=-0.56, laneBTone2=-0.56, laneBChar2=0.56),
        macro("Punch", laneCAmt1=-0.66, laneCTone1=0.46, perfX=0.71),
        macro("Repeat", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Shift", laneCAmt2=0.46, laneCTone2=0.56, perfX=0.71),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Recede", mix=-0.46, busFeedback=0.44, perfX=0.57),
    ),
    "p087-neon-origami": (
        macro("Crease", laneAAmt1=(-0.66, LATE_DRIVE_MAP), curveDrive=-0.59, laneAChar1=-0.76),
        macro("Shift", laneBAmt1=0.56, laneBTone1=0.56, perfX=0.71),
        macro("Rattle", laneCAmt1=0.56, laneCTone1=-0.56),
        macro("Unfold", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Phase", laneAAmt2=0.46, laneATone2=-0.56, laneAChar2=-0.66),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Thin", filterHz=(0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=0.24),
        macro("Clean", busFeedback=0.37, mix=-0.65, width=-0.64),
    ),
    "p088-diode-disco": (
        macro("Diode", laneBAmt1=(-0.56, EARLY_FILTER_MAP), curveDrive=0.67, perfX=0.71),
        macro("Throat", laneBAmt2=0.46, laneBTone2=-0.66, laneBChar2=0.56),
        macro("Drive", laneCAmt1=0.46, laneCChar1=-0.56, laneCTone1=0.66),
        macro("Swing", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Phase", laneCAmt2=-0.56, laneCTone2=0.46, perfX=0.71),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p089-split-lip": (
        macro("Lip", laneAAmt1=(0.56, LATE_DRIVE_MAP), curveDrive=0.54, laneAChar1=0.76),
        macro("Punch", laneBAmt1=0.46, laneBTone1=0.66, perfX=0.71),
        macro("Crush", laneCAmt1=0.56, laneCTone1=0.56, laneCChar1=-0.56),
        macro("Quiver", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Vowel", laneAAmt2=-0.56, laneATone2=0.56, perfX=0.71),
        macro("Focus", splitFocus=-0.65, perfX=0.66, perfY=-0.72),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=-0.28),
        macro("Spill", busFeedback=0.61, perfX=-0.87),
    ),
    "p090-cinder-block": (
        macro("Cinder", laneBAmt1=(-0.66, EARLY_FILTER_MAP), laneBChar1=-0.56, laneBTone1=-0.56),
        macro("Rattle", laneBAmt2=0.66, laneBTone2=0.56, perfY=-0.88),
        macro("Punch", laneCAmt1=-0.76, laneCTone1=-0.56, perfX=-0.73),
        macro("Hammer", mod2Depth=(0.96, SWEEP), outputGain=(-0.26, SWEEP)),
        macro("Crush", laneCAmt2=0.46, laneCTone2=0.66, perfX=0.71),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Bleed", busFeedback=0.61, width=0.76, outputGain=(-0.11, SWEEP)),
    ),
    "p091-barbed-wire-harp": (
        macro("Barbs", laneAAmt1=(-0.56, LATE_DRIVE_MAP), perfX=0.81, busFeedback=0.28),
        macro("Index", laneBAmt1=0.76, laneBTone1=0.56, perfX=0.71),
        macro("Vowel", laneCAmt1=-0.66, perfX=0.81, busFeedback=0.28),
        macro("Trill", mod2Depth=(0.96, SWEEP), perfX=0.82),
        macro("Rattle", laneAAmt2=-0.66, laneATone2=0.56, perfX=0.71),
        macro("Bend", perfX=-0.92, perfY=0.89),
        macro("Radio", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28, outputGain=(-0.14, EARLY_FILTER_MAP)),
        macro("Return", busFeedback=0.28, perfX=0.76),
    ),
    "p092-blacklight-print": (
        macro("Ink", laneBAmt1=(0.46, EARLY_FILTER_MAP), laneBChar1=-0.56, laneBTone1=0.76),
        macro("Carve", laneBAmt2=0.46, curveDrive=0.67, laneBChar2=0.56),
        macro("Crush", laneCAmt1=-0.56, laneCTone1=0.46, perfX=0.71),
        macro("Flicker", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Vowel", laneCAmt2=-0.66, laneCTone2=0.56, perfX=0.71),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p093-vinyl-floodlight": (
        macro("Vinyl", laneBAmt1=(0.66, LATE_DRIVE_MAP), laneBChar1=0.56, mix=-0.53),
        macro("Carve", laneAAmt1=0.76, curveDrive=0.54, laneAChar1=0.76),
        macro("Phase", laneCAmt1=0.56, laneCTone1=0.66, perfX=0.71),
        macro("Pump", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Punch", laneBAmt2=-0.56, laneBTone2=0.66, laneBChar2=0.66),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Clean", busFeedback=0.37, mix=-0.55, width=-0.64),
    ),
    "p094-the-low-end-treaty": (
        macro("Anchor", laneBAmt1=(0.56, EARLY_FILTER_MAP), curveDrive=-0.52, laneBChar1=-0.56),
        macro("Vowel", laneBAmt2=0.56, laneBTone2=-0.56, perfX=-0.73),
        macro("Phase", laneCAmt1=0.46, laneCTone1=-0.66, laneCChar1=0.56),
        macro("Tide", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Drive", laneCAmt2=0.66, laneCChar2=-0.56, laneCTone2=0.66),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
    "p095-shutter-room": (
        macro("Shutter", laneAAmt1=(-0.56, LATE_DRIVE_MAP), laneATone1=0.56, laneAChar1=-0.66),
        macro("Shift", laneBAmt1=0.56, laneBTone1=0.66, outputGain=(-0.21, SWEEP)),
        macro("Drive", laneCAmt1=0.56, laneCChar1=0.66, outputGain=(-0.79, EARLY_FILTER_MAP)),
        macro("Gate", mod2Depth=(0.96, SWEEP), outputGain=(-0.35, EARLY_FILTER_MAP)),
        macro("Phase", laneAAmt2=0.56, perfX=-0.73, outputGain=(-0.1, EARLY_FILTER_MAP)),
        macro("Cross", laneAGain=-0.85, laneBGain=0.27, perfY=-0.86),
        macro("Thin", filterHz=(0.81, EARLY_FILTER_MAP), toneTilt=0.24),
        macro("Send", busFeedback=0.61, perfX=-0.87, outputGain=(-0.14, EARLY_FILTER_MAP)),
    ),
    "p096-cassette-horizon": (
        macro("Sag", laneBAmt1=(-0.56, EARLY_FILTER_MAP), laneBTone1=0.46, laneBChar1=-0.66),
        macro("Drive", laneBAmt2=0.66, laneBTone2=0.66, outputGain=(-0.19, EARLY_FILTER_MAP)),
        macro("Crush", laneCAmt1=0.46, laneCTone1=0.46, perfX=0.71),
        macro("Flutter", mod2Depth=(0.96, SWEEP), outputGain=(-0.05, SWEEP)),
        macro("Vowel", laneCAmt2=0.46, laneCTone2=0.66, perfX=0.71),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Shade", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Return", busFeedback=0.61, width=0.76, outputGain=(-0.27, SWEEP)),
    ),
    "p097-brighton-pier": (
        macro("Pier", laneBAmt1=(-0.66, LATE_DRIVE_MAP), laneBTone1=-0.66, laneBChar1=0.76),
        macro("Throat", laneAAmt1=0.56, laneATone1=0.46, perfX=0.71),
        macro("Shift", laneCAmt1=0.66, laneCTone1=0.66),
        macro("Sway", mod2Depth=(0.96, SWEEP), perfX=0.82),
        macro("Drive", laneBAmt2=0.66, laneBTone2=0.66, outputGain=(-0.05, SWEEP)),
        macro("Twist", perfX=-0.81, perfY=0.89),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), filterRes=0.31, toneTilt=-0.28),
        macro("Wash", busFeedback=0.36, perfX=0.64, width=0.76),
    ),
    "p098-small-hours-lift": (
        macro("Dawn", laneBAmt1=(0.46, EARLY_FILTER_MAP), laneBTone1=0.46, laneBChar1=-0.66),
        macro("Phase", laneBAmt2=0.46, laneBTone2=-0.56, laneBChar2=-0.76),
        macro("Rattle", laneCAmt1=-0.56, laneCTone1=-0.66, outputGain=(-0.06, SWEEP)),
        macro("Bloom", mod2Depth=(0.96, SWEEP), outputGain=(-0.07, SWEEP)),
        macro("Carve", laneCAmt2=0.66, curveDrive=-0.52, perfX=0.71),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Thin", filterHz=(0.81, EARLY_FILTER_MAP), toneTilt=0.24),
        macro("Recede", mix=-0.46, busFeedback=0.44, perfX=0.57),
    ),
    "p099-slow-glass-ceiling": (
        macro("Glass", laneBAmt1=(0.56, LATE_DRIVE_MAP), laneBTone1=0.66, laneBChar1=-0.56),
        macro("Shift", laneBAmt2=0.46, laneBTone2=0.66),
        macro("Rattle", laneCAmt1=0.46, laneCTone1=0.46, perfX=0.71),
        macro("Rise", mod2Depth=(0.96, SWEEP), perfX=0.34),
        macro("Phase", laneCAmt2=-0.66, laneCTone2=-0.66, perfX=-0.73),
        macro("Edges", splitLowHz=0.85, perfX=-0.75, laneCWidth=-0.82),
        macro("Shade", filterHz=(-0.43, SWEEP), toneTilt=-0.57, width=-0.46),
        macro("Send", busFeedback=0.61, mix=0.19, outputGain=(-0.28, SWEEP)),
    ),
    "p100-exit-through-the-sub": (
        macro("Exit", laneBAmt1=(-0.56, EARLY_FILTER_MAP), laneBTone1=0.46, perfX=0.71),
        macro("Throat", laneBAmt2=0.56, laneBTone2=0.66, perfX=0.71),
        macro("Shift", laneCAmt1=0.46, laneCTone1=0.56, perfX=0.71),
        macro("Ebb", mod2Depth=(0.96, SWEEP), perfX=-0.38),
        macro("Phase", laneCAmt2=-0.56, laneCTone2=-0.56, perfX=-0.73),
        macro("Divide", splitHighHz=-0.63, splitLowHz=0.69, perfX=0.55),
        macro("Hollow", filterHz=(-0.81, EARLY_FILTER_MAP), toneTilt=-0.28),
        macro("Dissolve", mix=-0.61, width=-0.79, perfY=-0.58),
    ),
}


def rewritten(stem: str, preset: dict) -> dict:
    if stem in PERFORMANCE:
        moves = PERFORMANCE[stem]
        return set_macros(preset, [name for name, _ in moves], own_routes(preset) + move_routes(moves))
    names, macro_routes = build_macros(preset)
    return set_macros(preset, names, macro_routes + own_routes(preset))


if __name__ == "__main__":
    sys.exit(main(PRESETS, rewritten, slots=SLOTS, free=FREE, ascii=True, default=None))
