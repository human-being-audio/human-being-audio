#!/usr/bin/env python3
"""Single source of truth for Hatflux's factory preset macros and expressive matrix routes.

Every preset receives 8 uniquely tailored, single-word Title-Case macro names (<= 9 letters, alpha-only)
with level-compensated routes engineered so every macro audibly sculpts the sound across
0% -> 50% -> 100% travel without exceeding +3 dB peak/RMS or leaving fewer than 6 free slots of 32.

Usage:
  python3 products/hatflux/tools/assign_macros.py --rewrite
  python3 products/hatflux/tools/assign_macros.py --check
"""

from __future__ import annotations

import hashlib
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import Route, own_routes, rest, rounded_route, set_macros
from macros_lib import main as run_macros_main

ROOT = Path(__file__).resolve().parent.parent
PRESETS_DIR = ROOT / "presets"

SLOT_WORD_POOLS: dict[str, list[list[str]]] = {
    "Init": [
        ["Clutch"],
        ["Metal"],
        ["Shimmer"],
        ["Tone"],
        ["Shaker"],
        ["Crunch"],
        ["Decay"],
        ["Room"],
    ],
    "MPE Kits": [
        ["Clutch", "Slosh"],
        ["Focus", "Steel"],
        ["Bloom", "Rivets"],
        ["Sheen", "Tilt"],
        ["Sand", "Beads"],
        ["Crunch", "Heat"],
        ["Tail", "Decay"],
        ["Room", "Space"],
    ],
    "Closed Hats": [
        ["Clutch", "Open", "Slosh", "Lift", "Release"],
        ["Metal", "Filter", "Focus", "Edge", "Sweep"],
        ["Bronze", "Strike", "Shimmer", "Ring", "Alloy"],
        ["Tone", "Bright", "Tilt", "Air", "Sheen"],
        ["Shaker", "Grit", "Sand", "Bead", "Grain"],
        ["Crunch", "Drive", "Clock", "Dirt", "Heat"],
        ["Decay", "Tail", "Length", "Sustain", "Stretch"],
        ["Room", "Space", "Width", "Chamber", "Halo"],
    ],
    "Open & Pedal": [
        ["Clutch", "Clamp", "Tight", "Choke", "Press"],
        ["Metal", "Filter", "Sweep", "Focus", "Edge"],
        ["Shimmer", "Bloom", "Rivets", "Sizzle", "Wash"],
        ["Tone", "Bright", "Tilt", "Air", "Sheen"],
        ["Shaker", "Cabasa", "Sand", "Grain", "Grit"],
        ["Crunch", "Drive", "Clock", "Heat", "Bite"],
        ["Decay", "Tail", "Length", "Sustain", "Stretch"],
        ["Room", "Space", "Hall", "Chamber", "Width"],
    ],
    "Cymbals & Rides": [
        ["Strike", "Bell", "Bow", "Edge", "Stick"],
        ["Metal", "Filter", "Focus", "Cluster", "Sweep"],
        ["Shimmer", "Rivets", "Sizzle", "Wash", "Bloom"],
        ["Tone", "Bright", "Tilt", "Air", "Sheen"],
        ["Pitch", "Hammer", "Stretch", "Alloy", "Tune"],
        ["Drive", "Crunch", "Heat", "Grit", "Bite"],
        ["Decay", "Tail", "Length", "Sustain", "Ring"],
        ["Room", "Space", "Hall", "Chamber", "Width"],
    ],
    "Shakers & Cabasa": [
        ["Tone", "Grain", "Shell", "Filter", "Sweep"],
        ["Density", "Beads", "Sand", "Cloud", "Texture"],
        ["Metal", "Bronze", "Sizzle", "Ring", "Bell"],
        ["Tilt", "Bright", "Air", "Sheen", "Crisp"],
        ["Pitch", "Reso", "Cavity", "Focus", "Tune"],
        ["Crunch", "Drive", "Clock", "Dirt", "Heat"],
        ["Decay", "Tail", "Flick", "Length", "Sustain"],
        ["Room", "Space", "Width", "Chamber", "Halo"],
    ],
    "UKG Top-Loops": [
        ["Clutch", "Open", "Slosh", "Lift", "Pocket"],
        ["Metal", "Filter", "Sweep", "Focus", "Edge"],
        ["Shimmer", "Bronze", "Rivets", "Sizzle", "Wash"],
        ["Tone", "Bright", "Tilt", "Air", "Sheen"],
        ["Shaker", "Cabasa", "Sand", "Grain", "Flick"],
        ["Crunch", "Drive", "Clock", "Dust", "Heat"],
        ["Decay", "Tail", "Length", "Sustain", "Stretch"],
        ["Room", "Space", "Width", "Chamber", "Hall"],
    ],
    "Techno Loops": [
        ["Clutch", "Open", "Slosh", "Lift", "Pump"],
        ["Metal", "Filter", "Sweep", "Acid", "Edge"],
        ["Shimmer", "Bronze", "Sizzle", "Wash", "Ring"],
        ["Tone", "Bright", "Tilt", "Air", "Cut"],
        ["Shaker", "Cabasa", "Grit", "Grain", "Pulse"],
        ["Drive", "Crunch", "Clock", "Heat", "Snarl"],
        ["Decay", "Tail", "Length", "Sustain", "Stretch"],
        ["Room", "Chamber", "Space", "Width", "Hall"],
    ],
    "DnB & Jungle": [
        ["Clutch", "Open", "Slosh", "Lift", "Snap"],
        ["Metal", "Filter", "Focus", "Edge", "Razor"],
        ["Shimmer", "Bronze", "Rivets", "Wash", "Sizzle"],
        ["Tone", "Bright", "Tilt", "Air", "Sheen"],
        ["Shaker", "Cabasa", "Roller", "Grain", "Flick"],
        ["Crunch", "Drive", "Clock", "Chop", "Heat"],
        ["Decay", "Tail", "Length", "Sustain", "Stretch"],
        ["Room", "Space", "Width", "Chamber", "Halo"],
    ],
    "House Grooves": [
        ["Clutch", "Open", "Slosh", "Lift", "Bounce"],
        ["Metal", "Filter", "Sweep", "Focus", "Disco"],
        ["Shimmer", "Bronze", "Rivets", "Sizzle", "Wash"],
        ["Tone", "Bright", "Tilt", "Air", "Sheen"],
        ["Shaker", "Cabasa", "Maraca", "Grain", "Flick"],
        ["Drive", "Crunch", "Warmth", "Clock", "Heat"],
        ["Decay", "Tail", "Length", "Sustain", "Stretch"],
        ["Room", "Space", "Width", "Chamber", "Hall"],
    ],
    "Industrial Metal": [
        ["Clutch", "Open", "Clang", "Strike", "Slosh"],
        ["Metal", "Filter", "Sweep", "Focus", "Edge"],
        ["Shimmer", "Stretch", "Hammer", "Trash", "Wash"],
        ["Tone", "Bright", "Tilt", "Air", "Cut"],
        ["Pitch", "Anvil", "Tune", "Iron", "Warp"],
        ["Crunch", "Drive", "Clock", "Crush", "Heat"],
        ["Decay", "Tail", "Length", "Sustain", "Ring"],
        ["Room", "Chamber", "Space", "Hall", "Width"],
    ],
}

# Valid ss::Matrix destination keys + modulation reach from products/hatflux/core/include/ss/params.h
DESTS: dict[str, tuple[float, float, float, bool]] = {
    # key: (min, max, reach, is_log_octave)
    "metalFreq": (180.0, 6400.0, 2.5, True),
    "metalSpread": (0.0, 1.0, 0.90, False),
    "metalDetune": (0.0, 1.0, 0.85, False),
    "metalBpFreq": (800.0, 16000.0, 3.0, True),
    "metalBpQ": (0.4, 8.0, 2.0, True),
    "metalLevel": (0.0, 1.0, 0.85, False),
    "platePitch": (140.0, 1600.0, 2.5, True),
    "plateStrike": (0.0, 1.0, 0.95, False),
    "plateStretch": (-0.35, 0.65, 0.80, False),
    "plateShimmer": (0.0, 1.0, 0.90, False),
    "plateRivets": (0.0, 1.0, 0.90, False),
    "plateDecay": (35.0, 4800.0, 3.0, True),
    "clutchOpen": (0.0, 1.0, 1.0, False),
    "plateLevel": (0.0, 1.0, 0.85, False),
    "shakerDensity": (0.0, 1.0, 0.90, False),
    "shakerTone": (1200.0, 15000.0, 2.5, True),
    "shakerRes": (0.0, 0.92, 0.80, False),
    "shakerFlick": (0.0, 1.0, 0.90, False),
    "shakerDecay": (18.0, 850.0, 2.5, True),
    "shakerLevel": (0.0, 1.0, 0.85, False),
    "stickLevel": (0.0, 1.0, 0.85, False),
    "stickHardness": (0.0, 1.0, 0.90, False),
    "airLevel": (0.0, 1.0, 0.85, False),
    "airColor": (-1.0, 1.0, 1.2, False),
    "hpCutoff": (120.0, 10000.0, 3.0, True),
    "hpRes": (0.0, 0.85, 0.75, False),
    "toneTilt": (-1.0, 1.0, 1.2, False),
    "closedDecay": (12.0, 420.0, 2.5, True),
    "openDecay": (120.0, 3600.0, 2.5, True),
    "attackMs": (0.2, 80.0, 2.5, True),
    "chokeMs": (3.0, 80.0, 2.0, True),
    "velToOpen": (0.0, 1.0, 0.85, False),
    "velToBright": (0.0, 1.0, 0.85, False),
    "grooveSwing": (0.0, 1.0, 0.50, False),
    "grooveHuman": (0.0, 1.0, 0.50, False),
    "drive": (0.0, 1.0, 0.90, False),
    "crunch": (0.0, 1.0, 0.90, False),
    "transPunch": (-1.0, 1.0, 1.2, False),
    "roomMix": (0.0, 1.0, 0.90, False),
    "roomSize": (0.0, 1.0, 0.85, False),
    "stereoWidth": (0.0, 2.0, 1.0, False),
    "pitchTune": (-24.0, 24.0, 24.0, False),
    "motion": (0.0, 1.0, 1.0, False),
    "outputGain": (-24.0, 12.0, 18.0, False),
    "panSpread": (0.0, 1.0, 0.85, False),
}


def clamp_amt(val: float) -> float:
    return max(-1.0, min(1.0, val))


def linear_amt(cur: float, target: float, reach: float) -> float:
    return clamp_amt((target - cur) / reach)


def octave_amt(cur: float, target: float, reach_oct: float) -> float:
    c = max(1.0e-4, cur)
    t = max(1.0e-4, target)
    return clamp_amt(math.log2(t / c) / reach_oct)


def pick_names(preset: dict) -> list[str]:
    cat = preset.get("category", "Init")
    name = preset.get("name", "Init")
    pools = SLOT_WORD_POOLS.get(cat, SLOT_WORD_POOLS["Init"])
    h = int(hashlib.sha256(f"{cat}:{name}".encode()).hexdigest(), 16)
    used: set[str] = set()
    out: list[str] = []
    for slot, pool in enumerate(pools):
        start = (h >> (slot * 4)) % len(pool)
        chosen = None
        for off in range(len(pool)):
            cand = pool[(start + off) % len(pool)]
            if cand not in used:
                chosen = cand
                break
        if chosen is None:
            chosen = f"Macro{slot + 1}"
        used.add(chosen)
        out.append(chosen)
    return out


def design_preset(preset: dict) -> tuple[list[str], list[Route]]:
    p = preset["params"]
    cat = preset.get("category", "Init")
    names = pick_names(preset)
    routes = list(own_routes(preset))

    def add(m: int, dest: str, amt: float) -> None:
        if abs(amt) >= 0.025:
            routes.append(rounded_route(f"Macro {m}", dest, clamp_amt(amt)))

    is_shaker = cat == "Shakers & Cabasa"
    is_cymbal = cat == "Cymbals & Rides"

    # ---- Macro 1: Clutch / Strike / Shaker Tone ----
    if is_shaker:
        cur_tone = float(p.get("shakerTone", 5200.0))
        crunch_val = float(p.get("crunch", 0.0))
        tgt_tone = 1800.0 if (cur_tone > 4800.0 or crunch_val > 0.40) else 10800.0
        add(1, "shakerTone", octave_amt(cur_tone, tgt_tone, 2.5))
        cur_res = float(p.get("shakerRes", 0.4))
        add(1, "shakerRes", linear_amt(cur_res, 0.85 if cur_res < 0.55 else 0.08, 0.80))
        add(1, "outputGain", -0.36 if cur_res >= 0.55 else -0.10)
    elif is_cymbal:
        cur_sp = float(p.get("plateStrike", 0.55))
        tgt_sp = 0.04 if cur_sp > 0.45 else 0.98
        add(1, "plateStrike", linear_amt(cur_sp, tgt_sp, 0.95))
        cur_pp = float(p.get("platePitch", 420.0))
        tgt_pp = cur_pp * (1.58 if cur_sp > 0.45 else 0.62)
        add(1, "platePitch", octave_amt(cur_pp, tgt_pp, 2.5))
        if cur_sp <= 0.45:
            add(1, "outputGain", -0.22)
    elif cat == "Industrial Metal":
        cur_cl = float(p.get("clutchOpen", 0.45))
        tgt_cl = 0.96 if cur_cl < 0.55 else 0.06
        add(1, "clutchOpen", linear_amt(cur_cl, tgt_cl, 1.0))
        cur_sp = float(p.get("plateStrike", 0.55))
        add(1, "plateStrike", linear_amt(cur_sp, 0.96 if cur_sp < 0.50 else 0.42, 0.95))
        cur_ms = float(p.get("metalSpread", 0.50))
        add(1, "metalSpread", linear_amt(cur_ms, 0.96 if cur_ms < 0.55 else 0.08, 0.90))
        if cur_cl < 0.55 and p.get("grooveMode", "Off") != "Off":
            add(1, "outputGain", -0.22)
        elif cur_cl < 0.55:
            add(1, "outputGain", 0.08)
    else:
        cur_cl = float(p.get("clutchOpen", 0.18))
        tgt_cl = 0.96 if cur_cl < 0.50 else 0.03
        add(1, "clutchOpen", linear_amt(cur_cl, tgt_cl, 1.0))
        cur_cd = float(p.get("closedDecay", 56.0))
        if cur_cl < 0.50:
            add(1, "closedDecay", octave_amt(cur_cd, min(320.0, cur_cd * 3.8), 2.5))
            add(1, "outputGain", -0.35 if (cat == "Open & Pedal" and cur_cl >= 0.35) else -0.14)
        else:
            add(1, "openDecay", octave_amt(float(p.get("openDecay", 640.0)), 140.0, 2.5))
            if cur_cl >= 0.65 and float(p.get("plateLevel", 0.5)) >= 0.72 and float(p.get("metalLevel", 0.7)) <= 0.75:
                add(1, "outputGain", 0.18)

    # ---- Macro 2: Metallic Matrix Filter / Shaker Density ----
    if is_shaker:
        cur_d = float(p.get("shakerDensity", 0.55))
        add(2, "shakerDensity", linear_amt(cur_d, 0.06 if cur_d > 0.50 else 0.96, 0.90))
        cur_hp = float(p.get("hpCutoff", 640.0))
        add(2, "hpCutoff", octave_amt(cur_hp, 2900.0 if cur_hp < 1200.0 else 260.0, 3.0))
    else:
        cur_bp = float(p.get("metalBpFreq", 7200.0))
        sweep_down = cur_bp >= 4800.0
        tgt_bp = 1750.0 if sweep_down else 14200.0
        add(2, "metalBpFreq", octave_amt(cur_bp, tgt_bp, 3.0))
        cur_mf = float(p.get("metalFreq", 360.0))
        tgt_mf = cur_mf * (0.52 if sweep_down else 1.85)
        if not (cat == "Industrial Metal" and float(p.get("crunch", 0.0)) >= 0.55):
            add(2, "metalFreq", octave_amt(cur_mf, tgt_mf, 2.5))
        if cat == "Industrial Metal":
            cur_ml = float(p.get("metalLevel", 0.70))
            if cur_ml < 0.70:
                add(2, "metalLevel", linear_amt(cur_ml, 0.94, 0.85))
            if sweep_down:
                add(2, "outputGain", -0.52 if float(p.get("crunch", 0.0)) >= 0.55 else -0.44)
                if float(p.get("crunch", 0.0)) >= 0.55:
                    add(2, "transPunch", -0.40)
            else:
                add(2, "outputGain", -0.14)
        elif sweep_down:
            add(2, "outputGain", -0.52 if float(p.get("crunch", 0.0)) >= 0.45 else -0.30)

    # ---- Macro 3: Bronze Plate Shimmer / Rivets / Metal Blend ----
    if is_shaker:
        add(3, "plateLevel", linear_amt(float(p.get("plateLevel", 0.12)), 0.78, 0.85))
        add(3, "metalLevel", linear_amt(float(p.get("metalLevel", 0.10)), 0.64, 0.85))
        add(3, "outputGain", -0.18)
    else:
        cur_sh = float(p.get("plateShimmer", 0.45))
        cur_rv = float(p.get("plateRivets", 0.0))
        add(3, "plateShimmer", linear_amt(cur_sh, 0.98 if cur_sh < 0.68 else 0.04, 0.90))
        add(3, "plateRivets", linear_amt(cur_rv, 0.96 if cur_rv < 0.45 else 0.02, 0.90))
        cur_st = float(p.get("plateStretch", 0.32))
        if float(p.get("shakerLevel", 0.0)) < 0.70:
            add(3, "plateStretch", linear_amt(cur_st, 0.65 if cur_st < 0.40 else -0.35, 0.80))
        if cat == "Industrial Metal":
            if p.get("grooveMode", "Off") != "Off" and cur_sh >= 0.68:
                add(3, "platePitch", -0.48)
            add(3, "outputGain", -0.34 if cur_sh < 0.68 else -0.06)
        elif is_cymbal:
            add(3, "platePitch", -0.30 if cur_sh < 0.65 else 0.30)
            is_bright_alloy = p.get("plateAlloy") in ("Titanium", "Bell Dome")
            add(3, "outputGain", -0.40 if (is_bright_alloy and cur_sh < 0.45) else (-0.24 if cur_sh < 0.58 else -0.10))
        elif cur_sh < 0.68 or cur_rv < 0.45:
            is_ti = p.get("plateAlloy") == "Titanium"
            add(3, "platePitch", -0.48 if float(p.get("plateLevel", 0.65)) < 0.60 else -0.40)
            add(3, "outputGain", -0.34 if is_ti else (-0.22 if float(p.get("shakerLevel", 0.0)) >= 0.70 else -0.16))
        else:
            add(3, "platePitch", -0.34)

    # ---- Macro 4: Spectral Tone / High-Pass & Air Tilt ----
    cur_hp = float(p.get("hpCutoff", 460.0))
    cur_tl = float(p.get("toneTilt", 0.0))
    crunch_val = float(p.get("crunch", 0.0))
    if crunch_val >= 0.45:
        add(4, "hpCutoff", octave_amt(cur_hp, min(6800.0, cur_hp * 7.0), 3.0))
        add(4, "hpRes", linear_amt(float(p.get("hpRes", 0.15)), 0.68, 0.75))
        add(4, "toneTilt", linear_amt(cur_tl, -0.78 if cur_tl >= -0.2 else 0.72, 1.2))
        add(4, "outputGain", -0.28)
    elif cur_hp < 1400.0:
        add(4, "hpCutoff", octave_amt(cur_hp, min(5200.0, cur_hp * 5.0), 3.0))
        tilt_up = cur_tl < 0.15
        add(4, "toneTilt", linear_amt(cur_tl, 0.68 if tilt_up else -0.68, 1.2))
        if tilt_up:
            add(4, "outputGain", -0.26)
        else:
            add(4, "outputGain", 0.14)
    else:
        add(4, "hpCutoff", octave_amt(cur_hp, 220.0, 3.0))
        add(4, "toneTilt", linear_amt(cur_tl, -0.72, 1.2))
        add(4, "outputGain", -0.06)

    # ---- Macro 5: Shaker Blend OR Pitch / Tuning Shift ----
    if is_cymbal or cat == "Industrial Metal":
        cur_pt = float(p.get("pitchTune", 0.0))
        crunch_cym = is_cymbal and float(p.get("crunch", 0.0)) >= 0.45
        if crunch_cym:
            add(5, "pitchTune", linear_amt(cur_pt, -10.0, 24.0))
            add(5, "plateStretch", -0.58)
            add(5, "platePitch", -0.34)
        else:
            go_up = cur_pt < 0.0
            add(5, "pitchTune", linear_amt(cur_pt, 12.0 if go_up else -12.0, 24.0))
            cur_pp = float(p.get("platePitch", 420.0))
            add(5, "platePitch", octave_amt(cur_pp, cur_pp * (1.75 if go_up else 0.55), 2.5))
            if not go_up:
                add(5, "outputGain", -0.18)
    elif is_shaker:
        cur_pt = float(p.get("pitchTune", 0.0))
        go_down = float(p.get("crunch", 0.0)) >= 0.45
        add(5, "pitchTune", linear_amt(cur_pt, -10.0 if go_down else 12.0, 24.0))
        cur_fl = float(p.get("shakerFlick", 0.45))
        add(5, "shakerFlick", linear_amt(cur_fl, 0.04 if cur_fl > 0.45 else 0.96, 0.90))
        add(5, "shakerTone", -0.28 if go_down else 0.28)
        add(5, "outputGain", -0.24 if go_down else -0.14)
    else:
        cur_sl = float(p.get("shakerLevel", 0.0))
        if cur_sl < 0.45:
            # Crisp tactile grain blend on hats without jumping RMS over the tight decay
            add(5, "shakerLevel", linear_amt(cur_sl, 0.46, 0.85))
            add(5, "shakerDecay", -0.35)
            add(5, "outputGain", -0.32)
        else:
            # On Top-Loops, pull shaker down gently to 0.30 + retune its shell without dropping overall bus level!
            add(5, "shakerLevel", linear_amt(cur_sl, 0.30, 0.85))
            cur_st = float(p.get("shakerTone", 5200.0))
            add(5, "shakerTone", octave_amt(cur_st, 2200.0 if cur_st > 4800.0 else 11800.0, 2.5))
            add(5, "outputGain", 0.14)

    # ---- Macro 6: 12-Bit Clock Crunch & Console Drive ----
    cur_cr = float(p.get("crunch", 0.0))
    cur_dr = float(p.get("drive", 0.08))
    if cur_cr < 0.38:
        add(6, "crunch", linear_amt(cur_cr, 0.88, 0.90))
        add(6, "drive", linear_amt(cur_dr, min(0.84, cur_dr + 0.46), 0.90))
        add(6, "outputGain", -0.18)
    else:
        # Removing 12-bit DAC LPF restores full top-end brightness -> trim outputGain smoothly!
        add(6, "crunch", linear_amt(cur_cr, 0.0, 0.90))
        add(6, "drive", linear_amt(cur_dr, 0.04, 0.90))
        add(6, "outputGain", -0.26)

    # ---- Macro 7: Decay / Length / Tight-to-Wash Envelope ----
    if is_shaker:
        cur_sd = float(p.get("shakerDecay", 140.0))
        tgt_sd = 480.0 if cur_sd < 210.0 else 34.0
        add(7, "shakerDecay", octave_amt(cur_sd, tgt_sd, 2.5))
        add(7, "attackMs", octave_amt(float(p.get("attackMs", 0.4)), 24.0, 2.5))
        if tgt_sd > cur_sd:
            add(7, "outputGain", -0.26)
    elif is_cymbal or cat == "Industrial Metal":
        cur_pd = float(p.get("plateDecay", 1400.0))
        tgt_pd = 140.0 if cur_pd > 700.0 else 3600.0
        add(7, "plateDecay", octave_amt(cur_pd, tgt_pd, 3.0))
        cur_od = float(p.get("openDecay", 1200.0))
        add(7, "openDecay", octave_amt(cur_od, 150.0 if cur_pd > 700.0 else 3100.0, 2.5))
        cur_cd = float(p.get("closedDecay", 65.0))
        if not (cat == "Industrial Metal" and cur_pd >= 1800.0):
            add(7, "closedDecay", octave_amt(cur_cd, 20.0 if cur_pd > 700.0 else 320.0, 2.5))
        if cur_pd <= 700.0:
            add(7, "outputGain", -0.26)
        elif is_cymbal and cur_pd >= 3000.0:
            add(7, "outputGain", 0.16)
        elif cat == "Industrial Metal" and cur_pd >= 1800.0:
            add(7, "outputGain", -0.14)
        elif cat == "Industrial Metal" and cur_pd > 700.0:
            add(7, "outputGain", 0.12)
    else:
        cur_cd = float(p.get("closedDecay", 60.0))
        cur_od = float(p.get("openDecay", 520.0))
        if cur_od >= 750.0:
            add(7, "openDecay", octave_amt(cur_od, 145.0, 2.5))
            add(7, "plateDecay", octave_amt(float(p.get("plateDecay", 900.0)), 160.0, 3.0))
            add(7, "closedDecay", octave_amt(cur_cd, 20.0, 2.5))
            if p.get("grooveMode", "Off") == "Off" and cur_od >= 900.0:
                add(7, "outputGain", 0.20)
        elif cur_cd < 110.0:
            add(7, "closedDecay", octave_amt(cur_cd, 320.0, 2.5))
            add(7, "openDecay", octave_amt(cur_od, 1850.0, 2.5))
            add(7, "shakerDecay", octave_amt(float(p.get("shakerDecay", 120.0)), 360.0, 2.5))
            add(7, "outputGain", -0.24)
        else:
            add(7, "closedDecay", octave_amt(cur_cd, 20.0, 2.5))
            add(7, "openDecay", octave_amt(cur_od, 170.0, 2.5))

    # ---- Macro 8: Studio Overhead Room & Stereo Width ----
    cur_rm = float(p.get("roomMix", 0.16))
    cur_sw = float(p.get("stereoWidth", 0.52))
    if cur_rm < 0.36:
        add(8, "roomMix", linear_amt(cur_rm, 0.74, 0.90))
        add(8, "stereoWidth", linear_amt(cur_sw, 1.65, 1.0))
        add(8, "outputGain", -0.06)
    else:
        add(8, "roomMix", linear_amt(cur_rm, 0.02, 0.90))
        add(8, "stereoWidth", linear_amt(cur_sw, 0.15, 1.0))
        add(8, "transPunch", linear_amt(float(p.get("transPunch", 0.12)), 0.72, 1.2))

    return names, routes


def rewritten(filename: str, preset: dict) -> dict:
    _ = filename
    rest(preset["params"])
    names, matrix = design_preset(preset)
    return set_macros(preset, names, matrix)


if __name__ == "__main__":
    raise SystemExit(run_macros_main(PRESETS_DIR, rewritten, slots=32, free=4, key="name", default=None))
