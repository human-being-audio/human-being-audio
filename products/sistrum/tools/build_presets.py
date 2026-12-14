#!/usr/bin/env python3
"""Generate Sistrum's 100 commercial factory presets (00-init.json .. 99-*.json) and presets/programs.txt.

Covers all 10 studio categories:
  Init (1), Closed Hats (12), Open & Pedal (11), Cymbals & Rides (12), Shakers & Cabasa (12),
  UKG Top-Loops (11), Techno Loops (11), DnB & Jungle (10), House Grooves (10), Industrial Metal (10).

Zero third-party trademarks. Every preset is tailored across all 4 engines (6-Osc Metallic Matrix,
24-Mode Bronze Plate & Foot-Clutch, PhISEM Granular Shaker, Stick/Air/Console Drive/12-Bit Crunch/Room),
4 Motion curve lanes, and bespoke 4-lane polymetric grooves.

Usage:
  python3 products/sistrum/tools/build_presets.py
"""
from __future__ import annotations

import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PRESETS_DIR = ROOT / "presets"

DEFAULTS: dict[str, object] = {
    "macro1": 0.0, "macro2": 0.0, "macro3": 0.0, "macro4": 0.0,
    "macro5": 0.0, "macro6": 0.0, "macro7": 0.0, "macro8": 0.0,
    "metalBank": "Analog-6", "metalLogic": "XOR-6",
    "metalFreq": 360.0, "metalSpread": 0.50, "metalDetune": 0.16,
    "metalBpFreq": 7200.0, "metalBpQ": 1.60, "metalLevel": 0.72,
    "plateAlloy": "B20 Bronze", "platePitch": 420.0, "plateStrike": 0.58,
    "plateStretch": 0.32, "plateShimmer": 0.45, "plateRivets": 0.0,
    "plateDecay": 620.0, "clutchOpen": 0.18, "plateLevel": 0.62,
    "shakerModel": "Egg Shaker", "shakerDensity": 0.55, "shakerTone": 5200.0,
    "shakerRes": 0.40, "shakerFlick": 0.42, "shakerDecay": 140.0, "shakerLevel": 0.0,
    "stickType": "Wood Tip", "stickLevel": 0.52, "stickHardness": 0.62,
    "airLevel": 0.34, "airColor": 0.55,
    "hpCutoff": 460.0, "hpRes": 0.15, "toneTilt": 0.0,
    "closedDecay": 72.0, "openDecay": 540.0, "attackMs": 0.4,
    "chokeMs": 14.0, "velToOpen": 0.40, "velToBright": 0.55,
    "grooveMode": "Off", "grooveRate": "1/16", "grooveSwing": 0.28, "grooveHuman": 0.18,
    "grooveHatLen": 16.0, "grooveShkLen": 16.0, "grooveCymLen": 16.0, "grooveMetLen": 16.0,
    "grooveChoke": True,
    "drive": 0.08, "crunch": 0.0, "transPunch": 0.12,
    "roomMix": 0.14, "roomSize": 0.42, "stereoWidth": 0.50,
    "pitchTune": 0.0, "motion": 1.0, "outputGain": 0.0,
    "midiMap": "GM Kit", "bendRange": "±2 st", "panSpread": 0.45,
    "limit": True, "ceiling": -0.5,
    "mod1Speed": 1.0, "mod2Speed": 1.0, "mod3Speed": 1.0, "mod4Speed": 1.0,
}

for _m in range(1, 5):
    DEFAULTS.update({
        f"mod{_m}On": False, f"mod{_m}Rate": "1 bar", f"mod{_m}Phase": 0.0,
        f"mod{_m}Depth": 0.5, f"mod{_m}Shape": "Sine", f"mod{_m}Follow": "Own",
        f"mod{_m}Ratio": "×1", f"mod{_m}Mode": "Sync", f"mod{_m}Hz": 0.5,
        f"mod{_m}Sustain": 1.0, f"mod{_m}Loop": False, f"mod{_m}Feel": "Straight",
        f"mod{_m}Swing": 0.5,
    })


def step(on: bool = False, v: int = 100, o: int = 15, t: int = 0, r: int = 1, p: int = 100) -> dict:
    d: dict[str, object] = {"on": bool(on)}
    if on or v != 100:
        d["v"] = max(1, min(127, int(v)))
    if o != 15:
        d["o"] = max(0, min(100, int(o)))
    if t != 0:
        d["t"] = max(-35, min(35, int(t)))
    if r > 1:
        d["r"] = max(1, min(4, int(r)))
    if p < 100:
        d["p"] = max(0, min(100, int(p)))
    return d


def empty_groove() -> dict[str, list[dict]]:
    return {k: [step(False) for _ in range(32)] for k in ("hat", "shk", "cym", "met")}


def build_groove(hat_pat="", shk_pat="", cym_pat="", met_pat="",
                 hat_v=(114, 72, 96), shk_v=(92, 64), cym_v=(104, 76), met_v=(96, 68),
                 pocket_ms: int = 0) -> dict[str, list[dict]]:
    """Parse expressive ASCII percussion patterns into 32-step 4-lane grooves:
       '.' = rest, 'x' = normal hit, 'X' = accent, 'g' = ghost, 'o' = half-open, 'O' = wide open,
       '2'/'3'/'4' = ratchet 2x/3x/4x, '?' = 68% probability ghost!
    """
    g = empty_groove()

    def fill(lane: str, pat: str, v_hi: int, v_lo: int, v_mid: int) -> None:
        if not pat:
            return
        clean = "".join(c for c in pat if not c.isspace())
        if not clean:
            return
        for i in range(32):
            ch = clean[i % len(clean)]
            t = pocket_ms if (i % 2 == 1) else 0
            if ch == ".":
                continue
            if ch == "X":
                g[lane][i] = step(True, v_hi, 16, t)
            elif ch == "x":
                g[lane][i] = step(True, v_mid, 14, t)
            elif ch == "g":
                g[lane][i] = step(True, v_lo, 10, t + 4)
            elif ch == "o":
                g[lane][i] = step(True, v_mid + 6, 52, t)
            elif ch == "O":
                g[lane][i] = step(True, v_hi, 84, t)
            elif ch == "2":
                g[lane][i] = step(True, v_mid, 18, t, r=2)
            elif ch == "3":
                g[lane][i] = step(True, v_mid - 4, 20, t, r=3)
            elif ch == "4":
                g[lane][i] = step(True, v_lo + 8, 16, t, r=4)
            elif ch == "?":
                g[lane][i] = step(True, v_lo + 10, 22, t + 3, p=68)

    fill("hat", hat_pat, hat_v[0], hat_v[1], hat_v[2])
    fill("shk", shk_pat, shk_v[0], shk_v[1], (shk_v[0] + shk_v[1]) // 2)
    fill("cym", cym_pat, cym_v[0], cym_v[1], (cym_v[0] + cym_v[1]) // 2)
    fill("met", met_pat, met_v[0], met_v[1], (met_v[0] + met_v[1]) // 2)
    return g


# Bespoke signature club groove blueprints
GROOVE_UKG_2STEP = build_groove(
    hat_pat="X.gO .xX. g.xO .x2.",
    shk_pat=".x.g .x.x .g.x .x.g",
    cym_pat=".... .... .... ..g.",
    met_pat=".... ..g. .... .g..",
    pocket_ms=8,
)
GROOVE_UKG_SKIP = build_groove(
    hat_pat="X.gx O.xg X.g2 O.g.",
    shk_pat="x.gx .xgx x.gx .xg.",
    cym_pat=".... ...g .... ....",
    met_pat="..g. .... ..x. ...g",
    pocket_ms=11,
)
GROOVE_UKG_DUST = build_groove(
    hat_pat="X..g .xO. g.x. .x?.",
    shk_pat="x.g. x.gx .g.x g.x.",
    cym_pat=".... .... ..o. ....",
    met_pat=".... .g.. .... ...g",
    pocket_ms=14,
)
GROOVE_TECHNO_DRIVE = build_groove(
    hat_pat="x.Ox x.Ox x.Ox x.O2",
    shk_pat="gxgx gxgx gxgx gxgx",
    cym_pat="X... .... X... ....",
    met_pat="..x. ...g ..x. .g..",
    pocket_ms=0,
)
GROOVE_TECHNO_POLY = build_groove(
    hat_pat="X.gx O.gx X.gO .x2g",
    shk_pat="x.g. x.x. g.x",
    cym_pat="..X. .... ..x. ...g",
    met_pat="x..g ..x",
    pocket_ms=2,
)
GROOVE_TECHNO_RUMBLE = build_groove(
    hat_pat="..O. ..O. ..O. ..O2",
    shk_pat="xggx xggx xggx xggx",
    cym_pat="x.x. x.x. x.x. x.x.",
    met_pat=".g.. ...x .g.. ..x.",
    pocket_ms=0,
)
GROOVE_DNB_LIQUID = build_groove(
    hat_pat="XgxO xgxg Xgxo xgx2",
    shk_pat="x.gx x.gx x.gx x.gx",
    cym_pat="x..x ..x. x..x ..o.",
    met_pat=".... ..g. .... ..x.",
    pocket_ms=4,
)
GROOVE_DNB_NEURO = build_groove(
    hat_pat="X.xO .gxX .x2O .gxg",
    shk_pat="xggx .xgg xggx .xgx",
    cym_pat="X... ..g. .... ..x.",
    met_pat="..x. .g.. ...x ..g.",
    pocket_ms=0,
)
GROOVE_HOUSE_CLASSIC = build_groove(
    hat_pat="x.O. x.O. x.O. x.Og",
    shk_pat="gxXg gxXg gxXg gxXg",
    cym_pat=".... .... .... ...g",
    met_pat="...g .... ..g. ....",
    pocket_ms=6,
)
GROOVE_HOUSE_AFRO = build_groove(
    hat_pat="X.g. o.g. X.g. O.x.",
    shk_pat="x.gx .xgx x.gx",
    cym_pat="..x. .... ..x. ..g.",
    met_pat="x..x ..x. .x.. x..g",
    pocket_ms=9,
)
GROOVE_INDUSTRIAL = build_groove(
    hat_pat="X.2. O.gX .3O. x..2",
    shk_pat="g..x .g.x ..g. x.g.",
    cym_pat="X... ..O. .... .X..",
    met_pat="x..X .x.g x.2. ..X.",
    pocket_ms=0,
)


def slugify(name: str) -> str:
    out = []
    for ch in name.lower():
        if ch.isalnum():
            out.append(ch)
        elif out and out[-1] != "-":
            out.append("-")
    return "".join(out).strip("-")


def make_preset(index: int, name: str, category: str, overrides: dict[str, object],
                groove: dict[str, list[dict]] | None = None,
                own_routes: list[dict] | None = None) -> tuple[str, dict]:
    params = dict(DEFAULTS)
    params.update(overrides)
    doc: dict[str, object] = {
        "schemaVersion": 1,
        "product": "sistrum",
        "name": name,
        "category": category,
        "params": params,
        "macroNames": ["Clutch", "Shimmer", "Metal", "Crunch", "Shaker", "Punch", "Room", "Swing"],
        "modMatrix": list(own_routes or []),
        "groove": groove if groove is not None else GROOVE_UKG_2STEP,
    }
    filename = f"{index:02d}-{slugify(name)}.json"
    return filename, doc


def build_all() -> list[tuple[str, dict]]:
    specs: list[tuple[str, str, dict[str, object], dict | None, list[dict] | None]] = [
        # ---- 00: INIT (1) ----
        ("Init", "Init", {}, GROOVE_UKG_2STEP, []),

        # ---- 01..12: CLOSED HATS (12) ----
        ("Classic Analog-6 Hat", "Closed Hats", {
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalFreq": 340.0, "metalSpread": 0.48,
            "metalBpFreq": 8600.0, "metalBpQ": 1.9, "metalLevel": 0.88,
            "plateLevel": 0.24, "plateAlloy": "B20 Bronze", "clutchOpen": 0.08,
            "stickType": "Wood Tip", "stickLevel": 0.46, "airLevel": 0.30, "airColor": 0.62,
            "hpCutoff": 620.0, "closedDecay": 56.0, "openDecay": 420.0, "drive": 0.12, "roomMix": 0.08,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Tight Club Ticker", "Closed Hats", {
            "metalBank": "Tight-6", "metalLogic": "XOR-6", "metalFreq": 410.0, "metalSpread": 0.42,
            "metalBpFreq": 9800.0, "metalBpQ": 2.2, "metalLevel": 0.84,
            "plateLevel": 0.34, "plateAlloy": "Titanium", "clutchOpen": 0.06,
            "stickType": "Nylon Tip", "stickLevel": 0.64, "stickHardness": 0.82, "airLevel": 0.36,
            "hpCutoff": 840.0, "closedDecay": 38.0, "openDecay": 340.0, "transPunch": 0.35, "drive": 0.10, "roomMix": 0.06,
        }, GROOVE_TECHNO_DRIVE, []),
        ("Dry Studio B20", "Closed Hats", {
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.32, "metalBpFreq": 7400.0,
            "plateAlloy": "B20 Bronze", "platePitch": 460.0, "plateStrike": 0.44, "plateShimmer": 0.36,
            "plateDecay": 380.0, "clutchOpen": 0.12, "plateLevel": 0.86,
            "stickType": "Wood Tip", "stickLevel": 0.68, "stickHardness": 0.58, "airLevel": 0.24,
            "hpCutoff": 380.0, "closedDecay": 68.0, "openDecay": 480.0, "drive": 0.04, "roomMix": 0.18, "roomSize": 0.32,
        }, GROOVE_UKG_2STEP, []),
        ("Nylon Tip Precision", "Closed Hats", {
            "metalBank": "Tight-6", "metalLogic": "Ring Pairs", "metalFreq": 480.0, "metalBpFreq": 10600.0, "metalBpQ": 2.4,
            "metalLevel": 0.66, "plateAlloy": "B8 Sheet", "platePitch": 540.0, "plateStrike": 0.34, "plateLevel": 0.64,
            "clutchOpen": 0.09, "stickType": "Nylon Tip", "stickLevel": 0.82, "stickHardness": 0.90,
            "airLevel": 0.38, "airColor": 0.78, "hpCutoff": 720.0, "closedDecay": 44.0, "transPunch": 0.42, "roomMix": 0.10,
        }, GROOVE_DNB_LIQUID, []),
        ("Dusty 12-Bit Garage", "Closed Hats", {
            "metalBank": "CR-Metal", "metalLogic": "CMOS-Mux", "metalFreq": 320.0, "metalBpFreq": 6400.0, "metalBpQ": 1.8,
            "metalLevel": 0.78, "plateAlloy": "B20 Bronze", "platePitch": 380.0, "plateLevel": 0.54, "clutchOpen": 0.15,
            "stickType": "Wood Tip", "stickLevel": 0.52, "airLevel": 0.32, "airColor": 0.42,
            "hpCutoff": 520.0, "toneTilt": -1.5, "closedDecay": 64.0, "drive": 0.38, "crunch": 0.58, "roomMix": 0.14,
        }, GROOVE_UKG_DUST, []),
        ("Minimal Micro Click", "Closed Hats", {
            "metalBank": "Steel Grid", "metalLogic": "XOR-6", "metalFreq": 620.0, "metalSpread": 0.35,
            "metalBpFreq": 11800.0, "metalBpQ": 3.4, "metalLevel": 0.80,
            "plateAlloy": "Titanium", "platePitch": 720.0, "plateStrike": 0.25, "plateLevel": 0.44, "clutchOpen": 0.04,
            "stickType": "Rod Click", "stickLevel": 0.76, "stickHardness": 0.88, "airLevel": 0.22,
            "hpCutoff": 1400.0, "closedDecay": 26.0, "openDecay": 210.0, "transPunch": 0.48, "drive": 0.20, "roomMix": 0.05,
        }, GROOVE_TECHNO_POLY, []),
        ("Brushed Vinyl Velvet", "Closed Hats", {
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.36, "metalBpFreq": 5800.0,
            "plateAlloy": "B20 Bronze", "platePitch": 360.0, "plateStrike": 0.68, "plateShimmer": 0.48, "plateLevel": 0.78,
            "clutchOpen": 0.18, "stickType": "Brush Wire", "stickLevel": 0.72, "stickHardness": 0.34,
            "airLevel": 0.50, "airColor": 0.36, "hpCutoff": 340.0, "toneTilt": -2.2, "attackMs": 3.2,
            "closedDecay": 92.0, "drive": 0.12, "crunch": 0.14, "roomMix": 0.22, "roomSize": 0.44,
        }, GROOVE_UKG_DUST, []),
        ("Acid Bandpass Needle", "Closed Hats", {
            "metalBank": "Tight-6", "metalLogic": "Cross-FM", "metalFreq": 390.0, "metalSpread": 0.64,
            "metalBpFreq": 5400.0, "metalBpQ": 4.6, "metalLevel": 0.86,
            "plateAlloy": "B8 Sheet", "plateLevel": 0.32, "clutchOpen": 0.10,
            "stickType": "Nylon Tip", "stickLevel": 0.56, "airLevel": 0.24, "hpCutoff": 680.0, "hpRes": 0.42,
            "closedDecay": 52.0, "drive": 0.44, "roomMix": 0.10,
            "mod1On": True, "mod1Rate": "2 bars", "mod1Depth": 0.65, "mod1Shape": "Triangle",
        }, GROOVE_TECHNO_DRIVE, [{"source": "Mod 1", "dest": "metalBpFreq", "amount": 0.32}]),
        ("Electro CMOS Crisp", "Closed Hats", {
            "metalBank": "CR-Metal", "metalLogic": "CMOS-Mux", "metalFreq": 440.0, "metalSpread": 0.56,
            "metalBpFreq": 9200.0, "metalBpQ": 2.4, "metalLevel": 0.90,
            "plateAlloy": "Titanium", "plateLevel": 0.30, "clutchOpen": 0.08,
            "stickType": "Rim Clack", "stickLevel": 0.52, "stickHardness": 0.76, "airLevel": 0.38, "airColor": 0.72,
            "hpCutoff": 960.0, "closedDecay": 48.0, "drive": 0.34, "crunch": 0.26, "roomMix": 0.06,
        }, GROOVE_TECHNO_DRIVE, []),
        ("Dark Hammered Pocket", "Closed Hats", {
            "metalBank": "Analog-6", "metalLogic": "XOR-6", "metalFreq": 280.0, "metalBpFreq": 5600.0, "metalBpQ": 1.5,
            "metalLevel": 0.58, "plateAlloy": "Trash Plate", "platePitch": 310.0, "plateStrike": 0.62,
            "plateStretch": 0.52, "plateLevel": 0.76, "clutchOpen": 0.14,
            "stickType": "Wood Tip", "stickLevel": 0.58, "stickHardness": 0.44, "airLevel": 0.26, "airColor": 0.34,
            "hpCutoff": 320.0, "toneTilt": -2.0, "closedDecay": 74.0, "drive": 0.12, "roomMix": 0.16,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Rubber Clutch Dead Hat", "Closed Hats", {
            "metalBank": "Tight-6", "metalLogic": "Sum", "metalFreq": 350.0, "metalBpFreq": 6800.0, "metalBpQ": 1.6,
            "metalLevel": 0.64, "plateAlloy": "B20 Bronze", "platePitch": 400.0, "plateStrike": 0.48, "plateLevel": 0.66,
            "clutchOpen": 0.02, "stickType": "Wood Tip", "stickLevel": 0.74, "stickHardness": 0.54,
            "airLevel": 0.18, "hpCutoff": 420.0, "closedDecay": 32.0, "chokeMs": 6.0, "transPunch": 0.50,
            "drive": 0.10, "roomMix": 0.05,
        }, GROOVE_UKG_2STEP, []),
        ("Silver Shimmer Closed", "Closed Hats", {
            "metalBank": "Bell-6", "metalLogic": "Ring Pairs", "metalFreq": 520.0, "metalBpFreq": 11200.0, "metalBpQ": 1.8,
            "metalLevel": 0.72, "plateAlloy": "B8 Sheet", "platePitch": 580.0, "plateStrike": 0.54,
            "plateShimmer": 0.62, "plateLevel": 0.64, "clutchOpen": 0.16,
            "stickType": "Nylon Tip", "stickLevel": 0.54, "airLevel": 0.46, "airColor": 0.84,
            "hpCutoff": 780.0, "toneTilt": 2.4, "closedDecay": 62.0, "drive": 0.18, "roomMix": 0.16,
        }, GROOVE_HOUSE_CLASSIC, []),

        # ---- 13..23: OPEN & PEDAL (11) ----
        ("Classic Club Open Hat", "Open & Pedal", {
            "metalBank": "Analog-6", "metalLogic": "XOR-6", "metalFreq": 360.0, "metalBpFreq": 8800.0, "metalBpQ": 1.7,
            "metalLevel": 0.86, "plateAlloy": "B20 Bronze", "platePitch": 430.0, "plateStrike": 0.74,
            "plateShimmer": 0.58, "plateDecay": 840.0, "clutchOpen": 0.76, "plateLevel": 0.62,
            "stickType": "Wood Tip", "stickLevel": 0.50, "airLevel": 0.44, "airColor": 0.68,
            "hpCutoff": 560.0, "closedDecay": 68.0, "openDecay": 640.0, "chokeMs": 12.0, "drive": 0.12, "roomMix": 0.18,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Half-Open Bronze Slosh", "Open & Pedal", {
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.48, "metalBpFreq": 7200.0,
            "plateAlloy": "B20 Bronze", "platePitch": 395.0, "plateStrike": 0.78, "plateShimmer": 0.70,
            "plateRivets": 0.24, "plateDecay": 920.0, "clutchOpen": 0.44, "plateLevel": 0.86,
            "stickType": "Wood Tip", "stickLevel": 0.62, "airLevel": 0.40, "airColor": 0.54,
            "hpCutoff": 380.0, "closedDecay": 95.0, "openDecay": 560.0, "chokeMs": 16.0, "drive": 0.08, "roomMix": 0.24,
        }, GROOVE_UKG_2STEP, []),
        ("Snappy Pedal Chick", "Open & Pedal", {
            "metalBank": "Tight-6", "metalLogic": "XOR-6", "metalFreq": 430.0, "metalBpFreq": 7800.0, "metalBpQ": 2.4,
            "metalLevel": 0.74, "plateAlloy": "B20 Bronze", "platePitch": 490.0, "plateStrike": 0.82,
            "plateShimmer": 0.42, "clutchOpen": 0.26, "plateLevel": 0.78,
            "stickType": "Rim Clack", "stickLevel": 0.72, "stickHardness": 0.74, "airLevel": 0.34,
            "hpCutoff": 640.0, "hpRes": 0.28, "attackMs": 0.2, "closedDecay": 48.0, "openDecay": 260.0,
            "chokeMs": 7.0, "transPunch": 0.44, "drive": 0.10, "roomMix": 0.14,
        }, GROOVE_UKG_SKIP, []),
        ("Warehouse Off-Beat Hiss", "Open & Pedal", {
            "metalBank": "CR-Metal", "metalLogic": "CMOS-Mux", "metalFreq": 380.0, "metalBpFreq": 8200.0, "metalBpQ": 2.1,
            "metalLevel": 0.90, "plateAlloy": "B8 Sheet", "platePitch": 460.0, "plateStrike": 0.80,
            "plateShimmer": 0.64, "plateDecay": 960.0, "clutchOpen": 0.82, "plateLevel": 0.58,
            "stickType": "Nylon Tip", "stickLevel": 0.48, "airLevel": 0.48, "airColor": 0.72,
            "hpCutoff": 680.0, "openDecay": 780.0, "chokeMs": 10.0, "drive": 0.46, "crunch": 0.22,
            "roomMix": 0.28, "roomSize": 0.62, "stereoWidth": 0.68,
        }, GROOVE_TECHNO_RUMBLE, []),
        ("Dub Cavern Open Hat", "Open & Pedal", {
            "metalBank": "Analog-6", "metalLogic": "Ring Pairs", "metalFreq": 310.0, "metalBpFreq": 6400.0, "metalBpQ": 2.2,
            "metalLevel": 0.72, "plateAlloy": "B20 Bronze", "platePitch": 360.0, "plateStrike": 0.72,
            "plateShimmer": 0.66, "plateRivets": 0.32, "plateDecay": 1350.0, "clutchOpen": 0.74, "plateLevel": 0.74,
            "stickType": "Brush Wire", "stickLevel": 0.42, "airLevel": 0.42, "airColor": 0.46,
            "hpCutoff": 420.0, "toneTilt": -1.2, "openDecay": 980.0, "drive": 0.12,
            "roomMix": 0.48, "roomSize": 0.82, "stereoWidth": 0.78,
        }, GROOVE_TECHNO_RUMBLE, []),
        ("12-Bit Rave Open Sizzle", "Open & Pedal", {
            "metalBank": "CR-Metal", "metalLogic": "XOR-6", "metalFreq": 410.0, "metalBpFreq": 9100.0, "metalBpQ": 1.8,
            "metalLevel": 0.88, "plateAlloy": "B8 Sheet", "platePitch": 500.0, "plateStrike": 0.84,
            "plateShimmer": 0.56, "plateDecay": 760.0, "clutchOpen": 0.80, "plateLevel": 0.56,
            "stickType": "Nylon Tip", "stickLevel": 0.54, "airLevel": 0.46, "airColor": 0.64,
            "hpCutoff": 600.0, "openDecay": 620.0, "drive": 0.44, "crunch": 0.68, "roomMix": 0.16,
        }, GROOVE_DNB_NEURO, []),
        ("Trash Plate Loose Clutch", "Open & Pedal", {
            "metalBank": "Steel Grid", "metalLogic": "Cross-FM", "metalFreq": 300.0, "metalBpFreq": 6200.0, "metalBpQ": 1.9,
            "metalLevel": 0.66, "plateAlloy": "Trash Plate", "platePitch": 320.0, "plateStrike": 0.86,
            "plateStretch": 0.68, "plateShimmer": 0.74, "plateRivets": 0.42, "plateDecay": 1050.0,
            "clutchOpen": 0.52, "plateLevel": 0.84, "stickType": "Rim Clack", "stickLevel": 0.56,
            "airLevel": 0.38, "airColor": 0.40, "hpCutoff": 360.0, "openDecay": 740.0, "drive": 0.42, "roomMix": 0.22,
        }, GROOVE_INDUSTRIAL, []),
        ("Wide Stereo Silver Wash", "Open & Pedal", {
            "metalBank": "Bell-6", "metalLogic": "Ring Pairs", "metalFreq": 460.0, "metalBpFreq": 10200.0, "metalBpQ": 1.5,
            "metalLevel": 0.68, "plateAlloy": "Titanium", "platePitch": 520.0, "plateStrike": 0.76,
            "plateShimmer": 0.78, "plateDecay": 1150.0, "clutchOpen": 0.84, "plateLevel": 0.78,
            "stickType": "Nylon Tip", "stickLevel": 0.48, "airLevel": 0.52, "airColor": 0.82,
            "hpCutoff": 580.0, "toneTilt": 2.0, "openDecay": 880.0, "stereoWidth": 0.90, "panSpread": 0.82,
            "roomMix": 0.28, "roomSize": 0.58,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Cross-FM Neon Sizzle", "Open & Pedal", {
            "metalBank": "Tight-6", "metalLogic": "Cross-FM", "metalFreq": 440.0, "metalSpread": 0.72,
            "metalDetune": 0.42, "metalBpFreq": 8600.0, "metalBpQ": 2.6, "metalLevel": 0.92,
            "plateAlloy": "Titanium", "platePitch": 560.0, "plateShimmer": 0.62, "clutchOpen": 0.70, "plateLevel": 0.46,
            "stickType": "Rod Click", "stickLevel": 0.54, "airLevel": 0.36, "hpCutoff": 740.0, "openDecay": 600.0,
            "drive": 0.36, "roomMix": 0.18,
            "mod1On": True, "mod1Rate": "1 bar", "mod1Depth": 0.55, "mod1Shape": "Sine",
        }, GROOVE_TECHNO_DRIVE, [{"source": "Mod 1", "dest": "metalSpread", "amount": 0.28}]),
        ("Choke Snap Swing Hat", "Open & Pedal", {
            "metalBank": "Analog-6", "metalLogic": "XOR-6", "metalFreq": 350.0, "metalBpFreq": 7800.0, "metalBpQ": 1.8,
            "metalLevel": 0.76, "plateAlloy": "B20 Bronze", "platePitch": 440.0, "plateStrike": 0.66,
            "plateShimmer": 0.56, "plateDecay": 720.0, "clutchOpen": 0.48, "plateLevel": 0.74,
            "stickType": "Wood Tip", "stickLevel": 0.62, "airLevel": 0.38, "hpCutoff": 480.0,
            "closedDecay": 54.0, "openDecay": 520.0, "chokeMs": 8.0, "velToOpen": 0.72, "drive": 0.10, "roomMix": 0.16,
        }, GROOVE_UKG_2STEP, []),
        ("Sizzle Rivet Open Pair", "Open & Pedal", {
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.42, "metalBpFreq": 7600.0,
            "plateAlloy": "B20 Bronze", "platePitch": 410.0, "plateStrike": 0.70, "plateShimmer": 0.68,
            "plateRivets": 0.82, "plateDecay": 1240.0, "clutchOpen": 0.78, "plateLevel": 0.88,
            "stickType": "Wood Tip", "stickLevel": 0.56, "airLevel": 0.34, "hpCutoff": 360.0,
            "openDecay": 940.0, "drive": 0.04, "roomMix": 0.24, "roomSize": 0.52,
        }, GROOVE_HOUSE_AFRO, []),

        # ---- 24..35: CYMBALS & RIDES (12) ----
        ("Hammered B20 Sizzle Ride", "Cymbals & Rides", {
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.14, "metalBpFreq": 6800.0,
            "plateAlloy": "B20 Bronze", "platePitch": 380.0, "plateStrike": 0.44, "plateStretch": 0.34,
            "plateShimmer": 0.64, "plateRivets": 0.64, "plateDecay": 2200.0, "clutchOpen": 0.92, "plateLevel": 0.95,
            "stickType": "Wood Tip", "stickLevel": 0.72, "stickHardness": 0.62, "airLevel": 0.10,
            "hpCutoff": 240.0, "openDecay": 1850.0, "drive": 0.04, "roomMix": 0.28, "roomSize": 0.58, "stereoWidth": 0.72,
        }, GROOVE_DNB_LIQUID, []),
        ("Bright B8 Studio Crash", "Cymbals & Rides", {
            "metalBank": "Tight-6", "metalLogic": "XOR-6", "metalLevel": 0.18, "metalBpFreq": 8600.0,
            "plateAlloy": "B8 Sheet", "platePitch": 430.0, "plateStrike": 0.90, "plateStretch": 0.38,
            "plateShimmer": 0.84, "plateRivets": 0.0, "plateDecay": 2700.0, "clutchOpen": 1.0, "plateLevel": 0.96,
            "stickType": "Wood Tip", "stickLevel": 0.58, "stickHardness": 0.76, "airLevel": 0.14, "airColor": 0.72,
            "hpCutoff": 260.0, "toneTilt": 0.8, "openDecay": 2300.0, "drive": 0.06, "roomMix": 0.32, "roomSize": 0.66,
        }, GROOVE_TECHNO_DRIVE, []),
        ("Dark China Trash Smash", "Cymbals & Rides", {
            "metalBank": "Steel Grid", "metalLogic": "Cross-FM", "metalFreq": 280.0, "metalBpFreq": 5400.0, "metalBpQ": 1.6,
            "metalLevel": 0.32, "plateAlloy": "Trash Plate", "platePitch": 300.0, "plateStrike": 0.94,
            "plateStretch": 0.56, "plateShimmer": 0.86, "plateRivets": 0.22, "plateDecay": 1750.0,
            "clutchOpen": 0.96, "plateLevel": 0.95, "stickType": "Rim Clack", "stickLevel": 0.66,
            "airLevel": 0.14, "airColor": 0.38, "hpCutoff": 220.0, "toneTilt": -1.0, "openDecay": 1500.0,
            "drive": 0.24, "roomMix": 0.28, "roomSize": 0.58,
        }, GROOVE_INDUSTRIAL, []),
        ("Titanium Dry Ping Ride", "Cymbals & Rides", {
            "metalBank": "Bell-6", "metalLogic": "Sum", "metalLevel": 0.14, "metalBpFreq": 9400.0,
            "plateAlloy": "Titanium", "platePitch": 470.0, "plateStrike": 0.30, "plateStretch": 0.22,
            "plateShimmer": 0.38, "plateDecay": 1450.0, "clutchOpen": 0.88, "plateLevel": 0.94,
            "stickType": "Nylon Tip", "stickLevel": 0.76, "stickHardness": 0.84, "airLevel": 0.08,
            "hpCutoff": 300.0, "openDecay": 1200.0, "transPunch": 0.28, "drive": 0.04, "roomMix": 0.20, "roomSize": 0.42,
        }, GROOVE_TECHNO_DRIVE, []),
        ("Bronze Bell Dome Cut", "Cymbals & Rides", {
            "metalBank": "Bell-6", "metalLogic": "Ring Pairs", "metalFreq": 560.0, "metalBpFreq": 6200.0, "metalBpQ": 2.4,
            "metalLevel": 0.22, "plateAlloy": "Bell Dome", "platePitch": 580.0, "plateStrike": 0.08,
            "plateStretch": 0.18, "plateShimmer": 0.42, "plateDecay": 1850.0, "clutchOpen": 0.95, "plateLevel": 0.96,
            "stickType": "Nylon Tip", "stickLevel": 0.78, "stickHardness": 0.88, "airLevel": 0.06,
            "hpCutoff": 360.0, "openDecay": 1550.0, "transPunch": 0.32, "drive": 0.06, "roomMix": 0.24, "roomSize": 0.52,
        }, GROOVE_DNB_LIQUID, []),
        ("Orchestral Brushed Swell", "Cymbals & Rides", {
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.10, "metalBpFreq": 6600.0,
            "plateAlloy": "B20 Bronze", "platePitch": 360.0, "plateStrike": 0.84, "plateStretch": 0.38,
            "plateShimmer": 0.88, "plateRivets": 0.20, "plateDecay": 3200.0, "clutchOpen": 1.0, "plateLevel": 0.95,
            "stickType": "Brush Wire", "stickLevel": 0.46, "stickHardness": 0.30, "airLevel": 0.14, "airColor": 0.50,
            "hpCutoff": 200.0, "attackMs": 28.0, "openDecay": 2800.0, "drive": 0.02,
            "roomMix": 0.44, "roomSize": 0.84, "stereoWidth": 0.86,
        }, GROOVE_HOUSE_AFRO, []),
        ("Berlin Warehouse Ride", "Cymbals & Rides", {
            "metalBank": "CR-Metal", "metalLogic": "CMOS-Mux", "metalFreq": 410.0, "metalBpFreq": 8400.0, "metalBpQ": 1.9,
            "metalLevel": 0.42, "plateAlloy": "B8 Sheet", "platePitch": 460.0, "plateStrike": 0.54,
            "plateShimmer": 0.72, "plateDecay": 1650.0, "clutchOpen": 0.90, "plateLevel": 0.88,
            "stickType": "Nylon Tip", "stickLevel": 0.66, "airLevel": 0.16, "airColor": 0.68,
            "hpCutoff": 400.0, "openDecay": 1350.0, "drive": 0.26, "crunch": 0.14,
            "roomMix": 0.34, "roomSize": 0.70, "stereoWidth": 0.74,
        }, GROOVE_TECHNO_RUMBLE, []),
        ("Sampled 12-Bit Jungle Ride", "Cymbals & Rides", {
            "metalBank": "CR-Metal", "metalLogic": "XOR-6", "metalFreq": 390.0, "metalBpFreq": 7600.0, "metalBpQ": 1.7,
            "metalLevel": 0.34, "plateAlloy": "B20 Bronze", "platePitch": 420.0, "plateStrike": 0.44,
            "plateShimmer": 0.62, "plateRivets": 0.18, "plateDecay": 1500.0, "clutchOpen": 0.88, "plateLevel": 0.90,
            "stickType": "Wood Tip", "stickLevel": 0.68, "airLevel": 0.12, "hpCutoff": 360.0,
            "openDecay": 1250.0, "drive": 0.24, "crunch": 0.52, "roomMix": 0.22, "roomSize": 0.50,
        }, GROOVE_DNB_LIQUID, []),
        ("Fast Splash Accent", "Cymbals & Rides", {
            "metalBank": "Tight-6", "metalLogic": "XOR-6", "metalFreq": 520.0, "metalBpFreq": 9800.0, "metalBpQ": 1.6,
            "metalLevel": 0.22, "plateAlloy": "B8 Sheet", "platePitch": 590.0, "plateStrike": 0.84,
            "plateShimmer": 0.74, "plateDecay": 660.0, "clutchOpen": 0.96, "plateLevel": 0.94,
            "stickType": "Nylon Tip", "stickLevel": 0.64, "airLevel": 0.14, "airColor": 0.74,
            "hpCutoff": 460.0, "toneTilt": 1.2, "openDecay": 560.0, "transPunch": 0.28, "drive": 0.06, "roomMix": 0.22,
        }, GROOVE_UKG_SKIP, []),
        ("Cavernous Post-Rock Wash", "Cymbals & Rides", {
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.14, "metalBpFreq": 6400.0,
            "plateAlloy": "B20 Bronze", "platePitch": 345.0, "plateStrike": 0.92, "plateStretch": 0.42,
            "plateShimmer": 0.94, "plateRivets": 0.34, "plateDecay": 3600.0, "clutchOpen": 1.0, "plateLevel": 0.96,
            "stickType": "Wood Tip", "stickLevel": 0.50, "airLevel": 0.14, "airColor": 0.56,
            "hpCutoff": 200.0, "attackMs": 8.0, "openDecay": 3100.0, "drive": 0.06,
            "roomMix": 0.54, "roomSize": 0.90, "stereoWidth": 0.90,
        }, GROOVE_TECHNO_RUMBLE, []),
        ("Dark Jazz Flat Ride", "Cymbals & Rides", {
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.10,
            "plateAlloy": "B20 Bronze", "platePitch": 365.0, "plateStrike": 0.50, "plateStretch": 0.26,
            "plateShimmer": 0.46, "plateRivets": 0.16, "plateDecay": 1750.0, "clutchOpen": 0.90, "plateLevel": 0.95,
            "stickType": "Wood Tip", "stickLevel": 0.72, "stickHardness": 0.50, "airLevel": 0.08, "airColor": 0.42,
            "hpCutoff": 250.0, "toneTilt": -0.8, "openDecay": 1450.0, "drive": 0.02, "roomMix": 0.24, "roomSize": 0.48,
        }, GROOVE_HOUSE_AFRO, []),
        ("Icy Stacked Trash Hat", "Cymbals & Rides", {
            "metalBank": "Steel Grid", "metalLogic": "Ring Pairs", "metalFreq": 490.0, "metalBpFreq": 9200.0, "metalBpQ": 2.1,
            "metalLevel": 0.56, "plateAlloy": "Trash Plate", "platePitch": 450.0, "plateStrike": 0.76,
            "plateStretch": 0.62, "plateShimmer": 0.66, "plateDecay": 480.0, "clutchOpen": 0.36, "plateLevel": 0.88,
            "stickType": "Rim Clack", "stickLevel": 0.70, "airLevel": 0.16, "hpCutoff": 480.0,
            "closedDecay": 92.0, "openDecay": 360.0, "transPunch": 0.38, "drive": 0.22, "roomMix": 0.14,
        }, GROOVE_DNB_NEURO, []),

        # ---- 36..47: SHAKERS & CABASA (12) ----
        ("Studio Egg Shaker", "Shakers & Cabasa", {
            "metalLevel": 0.08, "plateLevel": 0.10, "stickLevel": 0.16, "airLevel": 0.18,
            "shakerModel": "Egg Shaker", "shakerDensity": 0.66, "shakerTone": 5800.0,
            "shakerRes": 0.36, "shakerFlick": 0.64, "shakerDecay": 135.0, "shakerLevel": 0.96,
            "hpCutoff": 740.0, "closedDecay": 140.0, "openDecay": 260.0, "drive": 0.16, "roomMix": 0.16, "stereoWidth": 0.62,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Disco Steel Cabasa", "Shakers & Cabasa", {
            "metalLevel": 0.16, "plateLevel": 0.12, "stickLevel": 0.20, "airLevel": 0.24,
            "shakerModel": "Cabasa", "shakerDensity": 0.82, "shakerTone": 6800.0,
            "shakerRes": 0.48, "shakerFlick": 0.56, "shakerDecay": 125.0, "shakerLevel": 0.96,
            "hpCutoff": 860.0, "toneTilt": 1.8, "closedDecay": 130.0, "openDecay": 240.0, "drive": 0.22, "roomMix": 0.18,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Brass Jingle Tambourine", "Shakers & Cabasa", {
            "metalLevel": 0.18, "plateAlloy": "B8 Sheet", "platePitch": 720.0, "plateLevel": 0.26,
            "stickType": "Wood Tip", "stickLevel": 0.24, "airLevel": 0.22,
            "shakerModel": "Tambourine", "shakerDensity": 0.58, "shakerTone": 6200.0,
            "shakerRes": 0.72, "shakerFlick": 0.52, "shakerDecay": 210.0, "shakerLevel": 0.96,
            "hpCutoff": 620.0, "toneTilt": 1.4, "closedDecay": 180.0, "openDecay": 420.0,
            "drive": 0.20, "roomMix": 0.24, "roomSize": 0.48, "stereoWidth": 0.70,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Hollow Gourd Maraca", "Shakers & Cabasa", {
            "metalLevel": 0.04, "plateLevel": 0.08, "stickLevel": 0.14, "airLevel": 0.14,
            "shakerModel": "Maraca", "shakerDensity": 0.54, "shakerTone": 4200.0,
            "shakerRes": 0.44, "shakerFlick": 0.72, "shakerDecay": 160.0, "shakerLevel": 0.98,
            "hpCutoff": 480.0, "toneTilt": -1.2, "closedDecay": 150.0, "openDecay": 290.0, "drive": 0.18, "roomMix": 0.20,
        }, GROOVE_HOUSE_AFRO, []),
        ("Hypnotic Bamboo Rainstick", "Shakers & Cabasa", {
            "metalLevel": 0.06, "plateLevel": 0.16, "plateShimmer": 0.52, "stickLevel": 0.10, "airLevel": 0.26,
            "shakerModel": "Rainstick", "shakerDensity": 0.48, "shakerTone": 3800.0,
            "shakerRes": 0.52, "shakerFlick": 0.78, "shakerDecay": 360.0, "shakerLevel": 0.96,
            "hpCutoff": 360.0, "attackMs": 8.0, "closedDecay": 280.0, "openDecay": 680.0,
            "drive": 0.14, "roomMix": 0.36, "roomSize": 0.72, "stereoWidth": 0.84,
        }, GROOVE_UKG_DUST, []),
        ("Crystal Glass Grit", "Shakers & Cabasa", {
            "metalBank": "Bell-6", "metalLogic": "Ring Pairs", "metalLevel": 0.22, "metalBpFreq": 9600.0,
            "plateAlloy": "Titanium", "plateLevel": 0.22, "stickType": "Rod Click", "stickLevel": 0.26,
            "shakerModel": "Glass Grit", "shakerDensity": 0.62, "shakerTone": 7800.0,
            "shakerRes": 0.78, "shakerFlick": 0.46, "shakerDecay": 150.0, "shakerLevel": 0.96,
            "hpCutoff": 980.0, "toneTilt": 2.4, "closedDecay": 140.0, "openDecay": 320.0,
            "drive": 0.18, "roomMix": 0.28, "roomSize": 0.58, "stereoWidth": 0.82,
        }, GROOVE_TECHNO_POLY, []),
        ("Vinyl Boom-Bap Shaker", "Shakers & Cabasa", {
            "metalLevel": 0.12, "plateLevel": 0.12, "stickLevel": 0.18, "airLevel": 0.20, "airColor": 0.36,
            "shakerModel": "Egg Shaker", "shakerDensity": 0.60, "shakerTone": 4600.0,
            "shakerRes": 0.42, "shakerFlick": 0.68, "shakerDecay": 145.0, "shakerLevel": 0.96,
            "hpCutoff": 560.0, "toneTilt": -1.8, "drive": 0.42, "crunch": 0.58, "roomMix": 0.16,
        }, GROOVE_UKG_DUST, []),
        ("Microhouse Stereo Sand", "Shakers & Cabasa", {
            "metalLevel": 0.10, "plateLevel": 0.10, "stickLevel": 0.14, "airLevel": 0.22,
            "shakerModel": "Cabasa", "shakerDensity": 0.74, "shakerTone": 7400.0,
            "shakerRes": 0.34, "shakerFlick": 0.32, "shakerDecay": 84.0, "shakerLevel": 0.96,
            "hpCutoff": 1150.0, "closedDecay": 88.0, "openDecay": 180.0, "stereoWidth": 0.92, "panSpread": 0.88,
            "drive": 0.20, "roomMix": 0.12,
        }, GROOVE_TECHNO_POLY, []),
        ("Dub Chord Tambourine", "Shakers & Cabasa", {
            "metalLevel": 0.16, "plateAlloy": "B20 Bronze", "plateLevel": 0.28, "plateRivets": 0.36,
            "shakerModel": "Tambourine", "shakerDensity": 0.52, "shakerTone": 5400.0,
            "shakerRes": 0.80, "shakerFlick": 0.62, "shakerDecay": 260.0, "shakerLevel": 0.94,
            "hpCutoff": 540.0, "openDecay": 520.0, "drive": 0.32, "roomMix": 0.46, "roomSize": 0.82, "stereoWidth": 0.82,
        }, GROOVE_HOUSE_AFRO, []),
        ("Tight Latin Wrist Pair", "Shakers & Cabasa", {
            "metalLevel": 0.06, "plateLevel": 0.08, "stickLevel": 0.18, "airLevel": 0.16,
            "shakerModel": "Maraca", "shakerDensity": 0.72, "shakerTone": 5600.0,
            "shakerRes": 0.46, "shakerFlick": 0.88, "shakerDecay": 120.0, "shakerLevel": 0.98,
            "hpCutoff": 680.0, "closedDecay": 110.0, "openDecay": 220.0, "transPunch": 0.26, "drive": 0.22, "roomMix": 0.16,
        }, GROOVE_HOUSE_AFRO, []),
        ("Silk Brush Cabasa", "Shakers & Cabasa", {
            "metalLevel": 0.08, "plateLevel": 0.16, "stickType": "Brush Wire", "stickLevel": 0.36,
            "airLevel": 0.34, "airColor": 0.56,
            "shakerModel": "Cabasa", "shakerDensity": 0.90, "shakerTone": 6400.0,
            "shakerRes": 0.32, "shakerFlick": 0.48, "shakerDecay": 175.0, "shakerLevel": 0.94,
            "hpCutoff": 640.0, "attackMs": 5.0, "drive": 0.16, "roomMix": 0.22, "stereoWidth": 0.74,
        }, GROOVE_DNB_LIQUID, []),
        ("Crushed Industrial Grit", "Shakers & Cabasa", {
            "metalBank": "Steel Grid", "metalLogic": "CMOS-Mux", "metalLevel": 0.34, "metalBpFreq": 6800.0,
            "plateAlloy": "Trash Plate", "plateLevel": 0.24, "stickLevel": 0.30,
            "shakerModel": "Glass Grit", "shakerDensity": 0.78, "shakerTone": 5200.0,
            "shakerRes": 0.82, "shakerFlick": 0.40, "shakerDecay": 140.0, "shakerLevel": 0.92,
            "hpCutoff": 520.0, "hpRes": 0.38, "drive": 0.58, "crunch": 0.62, "roomMix": 0.20,
        }, GROOVE_INDUSTRIAL, []),

        # ---- 48..58: UKG TOP-LOOPS (11) ----
        ("London 2-Step Skip", "UKG Top-Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.58, "grooveHuman": 0.24,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.52, "metalBpFreq": 8600.0,
            "plateAlloy": "B20 Bronze", "platePitch": 430.0, "plateShimmer": 0.54, "plateLevel": 0.78, "clutchOpen": 0.20,
            "shakerModel": "Egg Shaker", "shakerLevel": 0.72, "shakerFlick": 0.42, "shakerTone": 5800.0, "shakerDecay": 96.0,
            "stickLevel": 0.56, "airLevel": 0.30, "hpCutoff": 520.0, "closedDecay": 56.0, "openDecay": 420.0,
            "chokeMs": 10.0, "drive": 0.08, "roomMix": 0.18, "panSpread": 0.62,
        }, GROOVE_UKG_2STEP, []),
        ("South London Dust Loop", "UKG Top-Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.64, "grooveHuman": 0.34,
            "metalBank": "CR-Metal", "metalLogic": "Sum", "metalLevel": 0.44, "metalBpFreq": 6800.0,
            "plateAlloy": "B20 Bronze", "platePitch": 390.0, "plateRivets": 0.28, "plateLevel": 0.76, "clutchOpen": 0.24,
            "shakerModel": "Rainstick", "shakerLevel": 0.64, "shakerDensity": 0.62, "shakerTone": 4800.0,
            "shakerFlick": 0.36, "shakerDecay": 92.0,
            "stickType": "Brush Wire", "stickLevel": 0.48, "airLevel": 0.34, "airColor": 0.42,
            "hpCutoff": 460.0, "toneTilt": -0.8, "closedDecay": 68.0, "openDecay": 520.0,
            "drive": 0.12, "crunch": 0.10, "roomMix": 0.26, "roomSize": 0.54,
        }, GROOVE_UKG_DUST, []),
        ("Speed Garage Crisp Top", "UKG Top-Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.52, "grooveHuman": 0.18,
            "metalBank": "Tight-6", "metalLogic": "Sum", "metalLevel": 0.66, "metalBpFreq": 9400.0, "metalBpQ": 1.8,
            "plateAlloy": "B8 Sheet", "platePitch": 500.0, "plateLevel": 0.72, "clutchOpen": 0.18,
            "shakerModel": "Cabasa", "shakerLevel": 0.72, "shakerDensity": 0.76, "shakerTone": 6800.0,
            "shakerFlick": 0.28, "shakerDecay": 86.0,
            "stickType": "Nylon Tip", "stickLevel": 0.64, "airLevel": 0.34, "hpCutoff": 640.0,
            "closedDecay": 48.0, "openDecay": 460.0, "chokeMs": 9.0, "transPunch": 0.28, "drive": 0.10, "roomMix": 0.15,
        }, GROOVE_UKG_SKIP, []),
        ("Bronze Shimmer Skipper", "UKG Top-Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.56, "grooveHuman": 0.22,
            "grooveShkLen": 12.0, "grooveMetLen": 14.0,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.24, "metalBpFreq": 8400.0,
            "plateAlloy": "B20 Bronze", "platePitch": 440.0, "plateShimmer": 0.70, "plateRivets": 0.32, "plateLevel": 0.88,
            "shakerModel": "Tambourine", "shakerLevel": 0.68, "shakerRes": 0.54, "shakerFlick": 0.36, "shakerDecay": 112.0,
            "stickType": "Wood Tip", "stickLevel": 0.60, "airLevel": 0.30, "hpCutoff": 460.0,
            "closedDecay": 62.0, "openDecay": 560.0, "drive": 0.04, "roomMix": 0.24, "stereoWidth": 0.72,
        }, GROOVE_UKG_SKIP, []),
        ("Ghost Ratchet Pocket", "UKG Top-Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.62, "grooveHuman": 0.28,
            "grooveHatLen": 16.0, "grooveShkLen": 11.0,
            "metalBank": "Tight-6", "metalLogic": "XOR-6", "metalLevel": 0.60, "metalBpFreq": 8800.0,
            "plateAlloy": "Titanium", "platePitch": 540.0, "plateLevel": 0.70,
            "shakerModel": "Egg Shaker", "shakerLevel": 0.74, "shakerFlick": 0.48, "shakerDecay": 88.0,
            "stickType": "Rod Click", "stickLevel": 0.60, "airLevel": 0.28, "hpCutoff": 600.0,
            "closedDecay": 42.0, "openDecay": 380.0, "chokeMs": 8.0, "drive": 0.08, "roomMix": 0.16,
        }, GROOVE_UKG_2STEP, []),
        ("Pirate Radio 12-Bit Top", "UKG Top-Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.54, "grooveHuman": 0.26,
            "metalBank": "CR-Metal", "metalLogic": "CMOS-Mux", "metalLevel": 0.70, "metalBpFreq": 7600.0,
            "plateAlloy": "B8 Sheet", "plateLevel": 0.64, "shakerModel": "Cabasa", "shakerLevel": 0.66,
            "shakerFlick": 0.28, "shakerDecay": 94.0,
            "stickType": "Wood Tip", "stickLevel": 0.56, "airLevel": 0.32, "hpCutoff": 560.0,
            "closedDecay": 52.0, "openDecay": 440.0, "drive": 0.18, "crunch": 0.28, "roomMix": 0.16,
        }, GROOVE_UKG_SKIP, []),
        ("Midnight Dubstep Top", "UKG Top-Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.44, "grooveHuman": 0.22,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.36, "metalBpFreq": 6400.0,
            "plateAlloy": "Trash Plate", "platePitch": 360.0, "plateShimmer": 0.62, "plateLevel": 0.84,
            "shakerModel": "Maraca", "shakerLevel": 0.70, "shakerTone": 4600.0, "shakerFlick": 0.44, "shakerDecay": 118.0,
            "stickType": "Wood Tip", "stickLevel": 0.56, "airLevel": 0.32, "airColor": 0.44,
            "hpCutoff": 420.0, "toneTilt": -0.8, "closedDecay": 74.0, "openDecay": 720.0,
            "drive": 0.12, "roomMix": 0.34, "roomSize": 0.72, "stereoWidth": 0.74,
        }, GROOVE_UKG_DUST, []),
        ("Swung Cabasa & Rim", "UKG Top-Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.60, "grooveHuman": 0.20,
            "metalBank": "Bell-6", "metalLogic": "Sum", "metalLevel": 0.32, "metalBpFreq": 7800.0,
            "plateAlloy": "B20 Bronze", "plateLevel": 0.68,
            "shakerModel": "Cabasa", "shakerLevel": 0.84, "shakerDensity": 0.78, "shakerFlick": 0.42, "shakerDecay": 94.0,
            "stickType": "Rim Clack", "stickLevel": 0.70, "airLevel": 0.26, "hpCutoff": 540.0,
            "closedDecay": 50.0, "openDecay": 400.0, "drive": 0.06, "roomMix": 0.18,
        }, GROOVE_UKG_2STEP, []),
        ("Broken Beat Poly Top", "UKG Top-Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.56, "grooveHuman": 0.30,
            "grooveHatLen": 16.0, "grooveShkLen": 13.0, "grooveCymLen": 12.0, "grooveMetLen": 9.0,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.36, "metalBpFreq": 8000.0,
            "plateAlloy": "B20 Bronze", "plateLevel": 0.82, "plateRivets": 0.28,
            "shakerModel": "Maraca", "shakerLevel": 0.78, "shakerFlick": 0.48, "shakerDecay": 108.0,
            "stickType": "Wood Tip", "stickLevel": 0.60, "airLevel": 0.28, "hpCutoff": 460.0,
            "closedDecay": 58.0, "openDecay": 480.0, "drive": 0.06, "roomMix": 0.22, "panSpread": 0.76,
        }, GROOVE_UKG_SKIP, []),
        ("Velvet Shuffle Loop", "UKG Top-Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.66, "grooveHuman": 0.26,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.22, "metalBpFreq": 7000.0,
            "plateAlloy": "B20 Bronze", "platePitch": 410.0, "plateShimmer": 0.54, "plateLevel": 0.86,
            "shakerModel": "Egg Shaker", "shakerLevel": 0.82, "shakerTone": 5200.0, "shakerFlick": 0.46, "shakerDecay": 106.0,
            "stickType": "Brush Wire", "stickLevel": 0.54, "airLevel": 0.32, "airColor": 0.48,
            "hpCutoff": 420.0, "toneTilt": -0.5, "closedDecay": 66.0, "openDecay": 460.0,
            "drive": 0.04, "roomMix": 0.24,
        }, GROOVE_UKG_DUST, []),
        ("Latch UKG Workshop", "UKG Top-Loops", {
            "grooveMode": "Latch", "grooveRate": "1/16", "grooveSwing": 0.58, "grooveHuman": 0.22,
            "metalBank": "Tight-6", "metalLogic": "Sum", "metalLevel": 0.58, "metalBpFreq": 8600.0,
            "plateAlloy": "B20 Bronze", "plateLevel": 0.74,
            "shakerModel": "Egg Shaker", "shakerLevel": 0.74, "shakerFlick": 0.40, "shakerDecay": 92.0,
            "stickType": "Wood Tip", "stickLevel": 0.58, "airLevel": 0.30, "hpCutoff": 520.0,
            "closedDecay": 52.0, "openDecay": 420.0, "drive": 0.08, "roomMix": 0.18,
        }, GROOVE_UKG_2STEP, []),

        # ---- 59..69: TECHNO LOOPS (11) ----
        ("Berlin 16th Roller", "Techno Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.08, "grooveHuman": 0.10,
            "metalBank": "Tight-6", "metalLogic": "Sum", "metalLevel": 0.74, "metalBpFreq": 8800.0, "metalBpQ": 1.9,
            "plateAlloy": "B8 Sheet", "platePitch": 480.0, "plateLevel": 0.68,
            "shakerModel": "Cabasa", "shakerLevel": 0.68, "shakerDensity": 0.80, "shakerFlick": 0.16, "shakerDecay": 82.0,
            "stickType": "Nylon Tip", "stickLevel": 0.62, "airLevel": 0.34, "hpCutoff": 640.0,
            "closedDecay": 44.0, "openDecay": 520.0, "chokeMs": 9.0, "drive": 0.16, "roomMix": 0.22, "roomSize": 0.58,
        }, GROOVE_TECHNO_DRIVE, []),
        ("Polymetric 16x11x7 Hypno", "Techno Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.06, "grooveHuman": 0.12,
            "grooveHatLen": 16.0, "grooveShkLen": 11.0, "grooveCymLen": 13.0, "grooveMetLen": 7.0,
            "metalBank": "Steel Grid", "metalLogic": "Ring Pairs", "metalLevel": 0.60, "metalBpFreq": 7600.0, "metalBpQ": 2.4,
            "plateAlloy": "Titanium", "platePitch": 560.0, "plateLevel": 0.74,
            "shakerModel": "Glass Grit", "shakerLevel": 0.70, "shakerRes": 0.56, "shakerFlick": 0.22, "shakerDecay": 84.0,
            "stickType": "Rod Click", "stickLevel": 0.64, "airLevel": 0.28, "hpCutoff": 700.0,
            "closedDecay": 38.0, "openDecay": 420.0, "drive": 0.12, "roomMix": 0.24, "panSpread": 0.78,
        }, GROOVE_TECHNO_POLY, []),
        ("Warehouse Off-Beat Pump", "Techno Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.10, "grooveHuman": 0.08,
            "metalBank": "CR-Metal", "metalLogic": "XOR-6", "metalLevel": 0.78, "metalBpFreq": 8200.0, "metalBpQ": 1.8,
            "plateAlloy": "B8 Sheet", "platePitch": 450.0, "plateShimmer": 0.70, "plateLevel": 0.72,
            "shakerModel": "Cabasa", "shakerLevel": 0.66, "shakerTone": 6400.0, "shakerFlick": 0.18, "shakerDecay": 86.0,
            "stickType": "Nylon Tip", "stickLevel": 0.54, "airLevel": 0.38, "hpCutoff": 560.0,
            "closedDecay": 54.0, "openDecay": 680.0, "drive": 0.20, "crunch": 0.0, "roomMix": 0.30, "roomSize": 0.68,
        }, GROOVE_TECHNO_RUMBLE, []),
        ("Acid Swept Metal Top", "Techno Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.12, "grooveHuman": 0.14,
            "metalBank": "Tight-6", "metalLogic": "Cross-FM", "metalLevel": 0.80, "metalBpFreq": 6400.0, "metalBpQ": 3.4,
            "plateAlloy": "Titanium", "plateLevel": 0.54,
            "shakerModel": "Cabasa", "shakerLevel": 0.62, "shakerFlick": 0.16, "shakerDecay": 82.0,
            "stickType": "Nylon Tip", "stickLevel": 0.54,
            "airLevel": 0.28, "hpCutoff": 660.0, "hpRes": 0.34, "closedDecay": 46.0, "openDecay": 480.0,
            "drive": 0.20, "roomMix": 0.20,
            "mod1On": True, "mod1Rate": "4 bars", "mod1Depth": 0.72, "mod1Shape": "Sine",
        }, GROOVE_TECHNO_DRIVE, [{"source": "Mod 1", "dest": "metalBpFreq", "amount": 0.42}]),
        ("Raw CMOS Warehouse", "Techno Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.04, "grooveHuman": 0.10,
            "metalBank": "CR-Metal", "metalLogic": "CMOS-Mux", "metalFreq": 340.0, "metalBpFreq": 7600.0,
            "metalLevel": 0.84, "plateAlloy": "Trash Plate", "platePitch": 360.0, "plateLevel": 0.60,
            "shakerModel": "Cabasa", "shakerLevel": 0.60, "shakerFlick": 0.16, "shakerDecay": 84.0,
            "stickType": "Rim Clack", "stickLevel": 0.62,
            "airLevel": 0.34, "hpCutoff": 560.0, "closedDecay": 48.0, "openDecay": 560.0,
            "drive": 0.24, "crunch": 0.14, "roomMix": 0.26, "roomSize": 0.64,
        }, GROOVE_TECHNO_DRIVE, []),
        ("Dub Techno Steam Train", "Techno Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.16, "grooveHuman": 0.18,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.34, "metalBpFreq": 6600.0,
            "plateAlloy": "B20 Bronze", "platePitch": 395.0, "plateShimmer": 0.66, "plateRivets": 0.30, "plateLevel": 0.84,
            "shakerModel": "Egg Shaker", "shakerLevel": 0.74, "shakerTone": 5000.0, "shakerFlick": 0.30, "shakerDecay": 108.0,
            "stickType": "Brush Wire", "stickLevel": 0.44, "airLevel": 0.38, "airColor": 0.48,
            "hpCutoff": 420.0, "toneTilt": -0.6, "closedDecay": 64.0, "openDecay": 780.0,
            "drive": 0.08, "roomMix": 0.42, "roomSize": 0.80, "stereoWidth": 0.80,
        }, GROOVE_TECHNO_RUMBLE, []),
        ("Minimal Click Polyrhythm", "Techno Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.14, "grooveHuman": 0.12,
            "grooveHatLen": 16.0, "grooveShkLen": 15.0, "grooveCymLen": 12.0, "grooveMetLen": 10.0,
            "metalBank": "Steel Grid", "metalLogic": "Sum", "metalFreq": 580.0, "metalBpFreq": 10600.0, "metalBpQ": 2.4,
            "metalLevel": 0.56, "plateAlloy": "Titanium", "platePitch": 680.0, "plateLevel": 0.66,
            "shakerModel": "Glass Grit", "shakerLevel": 0.68, "shakerFlick": 0.18, "shakerDecay": 72.0,
            "stickType": "Rod Click", "stickLevel": 0.72, "airLevel": 0.20, "hpCutoff": 1020.0,
            "closedDecay": 28.0, "openDecay": 240.0, "transPunch": 0.38, "drive": 0.06, "roomMix": 0.15,
        }, GROOVE_TECHNO_POLY, []),
        ("Peak-Time Ride Drive", "Techno Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.06, "grooveHuman": 0.08,
            "metalBank": "Tight-6", "metalLogic": "Sum", "metalLevel": 0.42, "metalBpFreq": 9000.0,
            "plateAlloy": "B8 Sheet", "platePitch": 510.0, "plateStrike": 0.46, "plateShimmer": 0.72, "plateLevel": 0.90,
            "shakerModel": "Cabasa", "shakerLevel": 0.62, "shakerFlick": 0.16, "shakerDecay": 84.0,
            "stickType": "Nylon Tip", "stickLevel": 0.70,
            "airLevel": 0.36, "hpCutoff": 460.0, "closedDecay": 50.0, "openDecay": 840.0,
            "drive": 0.14, "roomMix": 0.28, "roomSize": 0.62,
        }, GROOVE_TECHNO_RUMBLE, []),
        ("Detroit Electro Machine", "Techno Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.04, "grooveHuman": 0.06,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalFreq": 380.0, "metalBpFreq": 9200.0, "metalBpQ": 1.9,
            "metalLevel": 0.84, "plateAlloy": "Titanium", "plateLevel": 0.44,
            "shakerModel": "Cabasa", "shakerLevel": 0.58, "shakerFlick": 0.16, "shakerDecay": 80.0,
            "stickType": "Rim Clack", "stickLevel": 0.54,
            "airLevel": 0.32, "hpCutoff": 780.0, "closedDecay": 42.0, "openDecay": 460.0,
            "drive": 0.14, "crunch": 0.06, "roomMix": 0.14,
        }, GROOVE_TECHNO_DRIVE, []),
        ("Hypnotic 9-Step Ride", "Techno Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.08, "grooveHuman": 0.14,
            "grooveHatLen": 16.0, "grooveShkLen": 16.0, "grooveCymLen": 9.0, "grooveMetLen": 12.0,
            "metalBank": "Bell-6", "metalLogic": "Sum", "metalLevel": 0.28, "metalBpFreq": 7800.0,
            "plateAlloy": "B20 Bronze", "platePitch": 460.0, "plateShimmer": 0.68, "plateLevel": 0.88,
            "shakerModel": "Egg Shaker", "shakerLevel": 0.68, "shakerFlick": 0.26, "shakerDecay": 96.0,
            "stickType": "Wood Tip", "stickLevel": 0.62,
            "airLevel": 0.30, "hpCutoff": 440.0, "closedDecay": 52.0, "openDecay": 680.0,
            "drive": 0.08, "roomMix": 0.28, "roomSize": 0.62, "panSpread": 0.72,
        }, GROOVE_TECHNO_POLY, []),
        ("Hardgroove Percussion Top", "Techno Loops", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.34, "grooveHuman": 0.16,
            "metalBank": "CR-Metal", "metalLogic": "XOR-6", "metalLevel": 0.64, "metalBpFreq": 8200.0,
            "plateAlloy": "B8 Sheet", "plateLevel": 0.70,
            "shakerModel": "Tambourine", "shakerLevel": 0.78, "shakerRes": 0.54, "shakerFlick": 0.24, "shakerDecay": 115.0,
            "stickType": "Rim Clack", "stickLevel": 0.64, "airLevel": 0.28, "hpCutoff": 580.0,
            "closedDecay": 48.0, "openDecay": 440.0, "transPunch": 0.34, "drive": 0.18, "roomMix": 0.18,
        }, GROOVE_TECHNO_DRIVE, []),

        # ---- 70..79: DNB & JUNGLE (10) ----
        ("Liquid 174 Shaker Roller", "DnB & Jungle", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.16, "grooveHuman": 0.18,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.28, "metalBpFreq": 8600.0,
            "plateAlloy": "B20 Bronze", "platePitch": 470.0, "plateShimmer": 0.58, "plateRivets": 0.26, "plateLevel": 0.84,
            "shakerModel": "Egg Shaker", "shakerLevel": 0.86, "shakerDensity": 0.78, "shakerFlick": 0.52, "shakerDecay": 95.0,
            "stickType": "Wood Tip", "stickLevel": 0.60, "airLevel": 0.28, "hpCutoff": 520.0,
            "closedDecay": 42.0, "openDecay": 420.0, "drive": 0.04, "roomMix": 0.20, "stereoWidth": 0.72,
        }, GROOVE_DNB_LIQUID, []),
        ("Neurofunk Titanium Scalpel", "DnB & Jungle", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.04, "grooveHuman": 0.06,
            "metalBank": "Tight-6", "metalLogic": "XOR-6", "metalFreq": 490.0, "metalBpFreq": 10600.0, "metalBpQ": 2.2,
            "metalLevel": 0.74, "plateAlloy": "Titanium", "platePitch": 620.0, "plateStrike": 0.38, "plateLevel": 0.74,
            "shakerModel": "Cabasa", "shakerLevel": 0.64, "shakerTone": 7600.0, "shakerDecay": 76.0,
            "stickType": "Nylon Tip", "stickLevel": 0.72, "stickHardness": 0.88, "airLevel": 0.36, "airColor": 0.78,
            "hpCutoff": 860.0, "toneTilt": 1.4, "closedDecay": 32.0, "openDecay": 340.0,
            "chokeMs": 6.0, "transPunch": 0.42, "drive": 0.18, "roomMix": 0.12,
        }, GROOVE_DNB_NEURO, []),
        ("12-Bit Chopped Jungle Top", "DnB & Jungle", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.20, "grooveHuman": 0.24,
            "metalBank": "CR-Metal", "metalLogic": "CMOS-Mux", "metalLevel": 0.62, "metalBpFreq": 7800.0,
            "plateAlloy": "B20 Bronze", "platePitch": 440.0, "plateShimmer": 0.62, "plateLevel": 0.80,
            "shakerModel": "Tambourine", "shakerLevel": 0.74, "shakerRes": 0.54, "shakerDecay": 96.0,
            "stickType": "Wood Tip", "stickLevel": 0.64, "airLevel": 0.32, "hpCutoff": 500.0,
            "closedDecay": 48.0, "openDecay": 480.0, "drive": 0.20, "crunch": 0.30, "roomMix": 0.20,
        }, GROOVE_DNB_LIQUID, []),
        ("Halftime Trash Skitter", "DnB & Jungle", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.28, "grooveHuman": 0.26,
            "grooveHatLen": 16.0, "grooveShkLen": 12.0, "grooveMetLen": 10.0,
            "metalBank": "Steel Grid", "metalLogic": "Cross-FM", "metalLevel": 0.60, "metalBpFreq": 6600.0,
            "plateAlloy": "Trash Plate", "platePitch": 350.0, "plateStretch": 0.60, "plateLevel": 0.84,
            "shakerModel": "Glass Grit", "shakerLevel": 0.68, "shakerTone": 5400.0,
            "stickType": "Rim Clack", "stickLevel": 0.62, "airLevel": 0.30, "airColor": 0.42,
            "hpCutoff": 420.0, "closedDecay": 56.0, "openDecay": 520.0, "drive": 0.24, "crunch": 0.24, "roomMix": 0.24,
        }, GROOVE_DNB_NEURO, []),
        ("Drumfunk Ride Poly-Web", "DnB & Jungle", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.18, "grooveHuman": 0.28,
            "grooveHatLen": 16.0, "grooveShkLen": 14.0, "grooveCymLen": 11.0,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.20, "metalBpFreq": 7400.0,
            "plateAlloy": "B20 Bronze", "platePitch": 430.0, "plateStrike": 0.36, "plateShimmer": 0.66,
            "plateRivets": 0.44, "plateLevel": 0.92, "shakerModel": "Egg Shaker", "shakerLevel": 0.66,
            "stickType": "Wood Tip", "stickLevel": 0.72, "airLevel": 0.24, "hpCutoff": 360.0,
            "closedDecay": 50.0, "openDecay": 680.0, "drive": 0.04, "roomMix": 0.26, "roomSize": 0.56,
        }, GROOVE_DNB_LIQUID, []),
        ("Techstep Razor Chain", "DnB & Jungle", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.06, "grooveHuman": 0.10,
            "metalBank": "Tight-6", "metalLogic": "CMOS-Mux", "metalFreq": 440.0, "metalBpFreq": 9200.0, "metalBpQ": 2.4,
            "metalLevel": 0.74, "plateAlloy": "B8 Sheet", "platePitch": 520.0, "plateLevel": 0.68,
            "shakerModel": "Cabasa", "shakerLevel": 0.66, "stickType": "Nylon Tip", "stickLevel": 0.68,
            "airLevel": 0.34, "hpCutoff": 700.0, "closedDecay": 36.0, "openDecay": 380.0,
            "drive": 0.28, "crunch": 0.26, "roomMix": 0.14,
        }, GROOVE_DNB_NEURO, []),
        ("Jump-Up Crisp Top-End", "DnB & Jungle", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.12, "grooveHuman": 0.12,
            "metalBank": "Tight-6", "metalLogic": "Sum", "metalLevel": 0.70, "metalBpFreq": 9600.0,
            "plateAlloy": "B8 Sheet", "plateLevel": 0.72, "shakerModel": "Tambourine", "shakerLevel": 0.74,
            "shakerDecay": 100.0, "stickType": "Nylon Tip", "stickLevel": 0.70, "airLevel": 0.34, "airColor": 0.74,
            "hpCutoff": 720.0, "toneTilt": 1.2, "closedDecay": 40.0, "openDecay": 360.0, "transPunch": 0.34, "drive": 0.14,
        }, GROOVE_DNB_NEURO, []),
        ("Atmospheric Break Shimmer", "DnB & Jungle", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.14, "grooveHuman": 0.22,
            "metalBank": "Bell-6", "metalLogic": "Sum", "metalLevel": 0.22, "metalBpFreq": 8800.0,
            "plateAlloy": "B20 Bronze", "platePitch": 460.0, "plateShimmer": 0.80, "plateRivets": 0.36, "plateLevel": 0.88,
            "shakerModel": "Rainstick", "shakerLevel": 0.70, "shakerDecay": 180.0,
            "stickType": "Brush Wire", "stickLevel": 0.44, "airLevel": 0.38, "airColor": 0.64,
            "hpCutoff": 440.0, "closedDecay": 56.0, "openDecay": 760.0, "drive": 0.04,
            "roomMix": 0.38, "roomSize": 0.74, "stereoWidth": 0.84,
        }, GROOVE_DNB_LIQUID, []),
        ("Jungle Break Ride Spark", "DnB & Jungle", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.18, "grooveHuman": 0.20,
            "metalBank": "CR-Metal", "metalLogic": "Sum", "metalLevel": 0.46, "metalBpFreq": 7800.0,
            "plateAlloy": "B20 Bronze", "platePitch": 450.0, "plateStrike": 0.52, "plateShimmer": 0.66, "plateLevel": 0.88,
            "shakerModel": "Cabasa", "shakerLevel": 0.62, "shakerDecay": 92.0, "stickType": "Wood Tip", "stickLevel": 0.70,
            "airLevel": 0.30, "hpCutoff": 460.0, "closedDecay": 46.0, "openDecay": 540.0,
            "drive": 0.18, "crunch": 0.18, "roomMix": 0.22,
        }, GROOVE_DNB_LIQUID, []),
        ("Rolling Ghost Stepper", "DnB & Jungle", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.22, "grooveHuman": 0.18,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.54, "metalBpFreq": 8600.0,
            "plateAlloy": "Titanium", "plateLevel": 0.72, "shakerModel": "Egg Shaker", "shakerLevel": 0.78,
            "shakerDensity": 0.80, "shakerDecay": 88.0, "stickType": "Nylon Tip", "stickLevel": 0.62,
            "airLevel": 0.28, "hpCutoff": 580.0, "closedDecay": 38.0, "openDecay": 360.0, "drive": 0.08, "roomMix": 0.16,
        }, GROOVE_DNB_NEURO, []),

        # ---- 80..89: HOUSE GROOVES (10) ----
        ("Chicago Off-Beat Classic", "House Grooves", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.38, "grooveHuman": 0.16,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.78, "metalBpFreq": 8600.0,
            "plateAlloy": "B20 Bronze", "platePitch": 430.0, "plateLevel": 0.56,
            "shakerModel": "Egg Shaker", "shakerLevel": 0.72, "shakerFlick": 0.56,
            "stickType": "Wood Tip", "stickLevel": 0.52, "airLevel": 0.32, "hpCutoff": 540.0,
            "closedDecay": 54.0, "openDecay": 560.0, "chokeMs": 12.0, "drive": 0.10, "roomMix": 0.18,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("French Touch Disco Top", "House Grooves", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.42, "grooveHuman": 0.14,
            "metalBank": "Tight-6", "metalLogic": "Sum", "metalLevel": 0.48, "metalBpFreq": 9400.0,
            "plateAlloy": "B8 Sheet", "platePitch": 500.0, "plateLevel": 0.74,
            "shakerModel": "Tambourine", "shakerLevel": 0.84, "shakerRes": 0.58, "shakerFlick": 0.54,
            "stickType": "Nylon Tip", "stickLevel": 0.58, "airLevel": 0.36, "airColor": 0.74,
            "hpCutoff": 620.0, "toneTilt": 1.2, "closedDecay": 48.0, "openDecay": 500.0, "drive": 0.10, "roomMix": 0.20,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Balearic Organic Ride", "House Grooves", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.36, "grooveHuman": 0.24,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.16, "metalBpFreq": 7200.0,
            "plateAlloy": "B20 Bronze", "platePitch": 410.0, "plateShimmer": 0.62, "plateRivets": 0.36, "plateLevel": 0.92,
            "shakerModel": "Maraca", "shakerLevel": 0.82, "shakerFlick": 0.72,
            "stickType": "Wood Tip", "stickLevel": 0.62, "airLevel": 0.24, "hpCutoff": 360.0,
            "closedDecay": 64.0, "openDecay": 640.0, "drive": 0.02, "roomMix": 0.26, "roomSize": 0.56, "stereoWidth": 0.76,
        }, GROOVE_HOUSE_AFRO, []),
        ("Deep Console Warm Top", "House Grooves", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.46, "grooveHuman": 0.22,
            "metalBank": "CR-Metal", "metalLogic": "Sum", "metalLevel": 0.46, "metalBpFreq": 6600.0,
            "plateAlloy": "B20 Bronze", "platePitch": 390.0, "plateLevel": 0.78,
            "shakerModel": "Egg Shaker", "shakerLevel": 0.76, "shakerTone": 4800.0, "shakerFlick": 0.62,
            "stickType": "Brush Wire", "stickLevel": 0.46, "airLevel": 0.30, "airColor": 0.44,
            "hpCutoff": 420.0, "toneTilt": -0.8, "closedDecay": 66.0, "openDecay": 520.0,
            "drive": 0.16, "crunch": 0.08, "roomMix": 0.22,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Tech-House Punch Ticker", "House Grooves", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.32, "grooveHuman": 0.12,
            "metalBank": "Tight-6", "metalLogic": "Sum", "metalLevel": 0.68, "metalBpFreq": 9200.0, "metalBpQ": 2.0,
            "plateAlloy": "Titanium", "platePitch": 540.0, "plateLevel": 0.66,
            "shakerModel": "Cabasa", "shakerLevel": 0.78, "shakerDensity": 0.78, "shakerDecay": 92.0,
            "stickType": "Rod Click", "stickLevel": 0.70, "airLevel": 0.30, "hpCutoff": 700.0,
            "closedDecay": 40.0, "openDecay": 420.0, "chokeMs": 8.0, "transPunch": 0.36, "drive": 0.12, "roomMix": 0.14,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Afro-House Poly Maracas", "House Grooves", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.44, "grooveHuman": 0.26,
            "grooveHatLen": 16.0, "grooveShkLen": 12.0, "grooveCymLen": 16.0, "grooveMetLen": 12.0,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.20, "metalBpFreq": 7200.0,
            "plateAlloy": "B20 Bronze", "platePitch": 410.0, "plateLevel": 0.78,
            "shakerModel": "Maraca", "shakerLevel": 0.92, "shakerDensity": 0.72, "shakerFlick": 0.84, "shakerDecay": 135.0,
            "stickType": "Wood Tip", "stickLevel": 0.58, "airLevel": 0.24, "hpCutoff": 420.0,
            "closedDecay": 62.0, "openDecay": 540.0, "drive": 0.02, "roomMix": 0.24, "panSpread": 0.78,
        }, GROOVE_HOUSE_AFRO, []),
        ("Jackin' 12-Bit House", "House Grooves", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.48, "grooveHuman": 0.18,
            "metalBank": "CR-Metal", "metalLogic": "CMOS-Mux", "metalLevel": 0.70, "metalBpFreq": 8200.0,
            "plateAlloy": "B8 Sheet", "plateLevel": 0.64, "shakerModel": "Cabasa", "shakerLevel": 0.72,
            "shakerDecay": 94.0, "stickType": "Rim Clack", "stickLevel": 0.60, "airLevel": 0.32, "hpCutoff": 560.0,
            "closedDecay": 48.0, "openDecay": 480.0, "drive": 0.20, "crunch": 0.26, "roomMix": 0.16,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Minimal Deep Micro-Top", "House Grooves", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.40, "grooveHuman": 0.20,
            "grooveHatLen": 16.0, "grooveShkLen": 14.0, "grooveMetLen": 10.0,
            "metalBank": "Steel Grid", "metalLogic": "Sum", "metalLevel": 0.48, "metalBpFreq": 9400.0, "metalBpQ": 2.1,
            "plateAlloy": "Titanium", "platePitch": 580.0, "plateLevel": 0.68,
            "shakerModel": "Egg Shaker", "shakerLevel": 0.74, "shakerDecay": 92.0,
            "stickType": "Rod Click", "stickLevel": 0.64, "airLevel": 0.24, "hpCutoff": 760.0,
            "closedDecay": 36.0, "openDecay": 320.0, "drive": 0.04, "roomMix": 0.18, "stereoWidth": 0.76,
        }, GROOVE_HOUSE_AFRO, []),
        ("Lo-Fi Dusty Tambourine", "House Grooves", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.50, "grooveHuman": 0.28,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.36, "metalBpFreq": 6600.0,
            "plateAlloy": "B20 Bronze", "platePitch": 400.0, "plateRivets": 0.30, "plateLevel": 0.74,
            "shakerModel": "Tambourine", "shakerLevel": 0.84, "shakerTone": 5400.0, "shakerRes": 0.54, "shakerDecay": 112.0,
            "stickType": "Brush Wire", "stickLevel": 0.48, "airLevel": 0.30, "airColor": 0.42,
            "hpCutoff": 440.0, "toneTilt": -0.6, "drive": 0.16, "crunch": 0.16, "roomMix": 0.24, "outputGain": 2.5,
        }, GROOVE_HOUSE_CLASSIC, []),
        ("Sunset Cabasa Latch", "House Grooves", {
            "grooveMode": "Latch", "grooveRate": "1/16", "grooveSwing": 0.42, "grooveHuman": 0.20,
            "metalBank": "Analog-6", "metalLogic": "Sum", "metalLevel": 0.40, "metalBpFreq": 8200.0,
            "plateAlloy": "B20 Bronze", "plateLevel": 0.76, "shakerModel": "Cabasa", "shakerLevel": 0.82,
            "shakerFlick": 0.58, "stickType": "Wood Tip", "stickLevel": 0.56, "airLevel": 0.28,
            "hpCutoff": 500.0, "closedDecay": 52.0, "openDecay": 480.0, "drive": 0.06, "roomMix": 0.22,
        }, GROOVE_HOUSE_CLASSIC, []),

        # ---- 90..99: INDUSTRIAL METAL (10) ----
        ("Steel Grid Cross-FM Anvil", "Industrial Metal", {
            "metalBank": "Steel Grid", "metalLogic": "Cross-FM", "metalFreq": 290.0, "metalSpread": 0.78,
            "metalDetune": 0.46, "metalBpFreq": 4800.0, "metalBpQ": 3.4, "metalLevel": 0.94,
            "plateAlloy": "Trash Plate", "platePitch": 310.0, "plateStretch": 0.82, "plateShimmer": 0.76,
            "plateLevel": 0.78, "clutchOpen": 0.56, "stickType": "Rim Clack", "stickLevel": 0.82,
            "airLevel": 0.34, "hpCutoff": 320.0, "hpRes": 0.40, "openDecay": 780.0,
            "drive": 0.68, "crunch": 0.34, "roomMix": 0.32, "roomSize": 0.70,
        }, GROOVE_INDUSTRIAL, []),
        ("Crushed 12-Bit Scrapyard", "Industrial Metal", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.08, "grooveHuman": 0.16,
            "metalBank": "CR-Metal", "metalLogic": "CMOS-Mux", "metalFreq": 320.0, "metalBpFreq": 6200.0, "metalBpQ": 2.6,
            "metalLevel": 0.92, "plateAlloy": "Trash Plate", "platePitch": 340.0, "plateStretch": 0.74, "plateLevel": 0.76,
            "shakerModel": "Glass Grit", "shakerLevel": 0.68, "shakerRes": 0.82,
            "stickType": "Rim Clack", "stickLevel": 0.76, "airLevel": 0.36, "hpCutoff": 420.0,
            "closedDecay": 56.0, "openDecay": 580.0, "drive": 0.64, "crunch": 0.78, "roomMix": 0.28, "roomSize": 0.64,
        }, GROOVE_INDUSTRIAL, []),
        ("XOR-6 Alien Radio Perc", "Industrial Metal", {
            "metalBank": "Bell-6", "metalLogic": "XOR-6", "metalFreq": 520.0, "metalSpread": 0.88,
            "metalDetune": 0.62, "metalBpFreq": 5800.0, "metalBpQ": 5.2, "metalLevel": 0.96,
            "plateAlloy": "Bell Dome", "platePitch": 590.0, "plateStrike": 0.14, "plateStretch": 0.66, "plateLevel": 0.68,
            "clutchOpen": 0.44, "stickType": "Rod Click", "stickLevel": 0.72, "airLevel": 0.22,
            "hpCutoff": 480.0, "hpRes": 0.46, "drive": 0.54, "roomMix": 0.26,
            "mod1On": True, "mod1Rate": "1/2", "mod1Depth": 0.76, "mod1Shape": "Steps",
        }, GROOVE_INDUSTRIAL, [{"source": "Mod 1", "dest": "metalBpFreq", "amount": 0.46}]),
        ("Tuned Chromatic Bell Kit", "Industrial Metal", {
            "midiMap": "Chromatic",
            "metalBank": "Bell-6", "metalLogic": "Ring Pairs", "metalFreq": 440.0, "metalSpread": 0.44,
            "metalBpFreq": 6400.0, "metalBpQ": 2.4, "metalLevel": 0.72,
            "plateAlloy": "Bell Dome", "platePitch": 520.0, "plateStrike": 0.12, "plateStretch": 0.24,
            "plateShimmer": 0.48, "plateDecay": 1450.0, "clutchOpen": 0.82, "plateLevel": 0.92,
            "stickType": "Nylon Tip", "stickLevel": 0.74, "airLevel": 0.20, "hpCutoff": 260.0,
            "openDecay": 1250.0, "drive": 0.26, "roomMix": 0.34, "roomSize": 0.68,
        }, GROOVE_TECHNO_POLY, []),
        ("Warehouse Hydraulic Clank", "Industrial Metal", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.04, "grooveHuman": 0.10,
            "grooveHatLen": 16.0, "grooveShkLen": 12.0, "grooveCymLen": 10.0, "grooveMetLen": 7.0,
            "metalBank": "Steel Grid", "metalLogic": "CMOS-Mux", "metalFreq": 260.0, "metalBpFreq": 4400.0, "metalBpQ": 2.8,
            "metalLevel": 0.92, "plateAlloy": "Trash Plate", "platePitch": 280.0, "plateStretch": 0.88, "plateLevel": 0.84,
            "shakerModel": "Cabasa", "shakerLevel": 0.56, "stickType": "Rim Clack", "stickLevel": 0.84,
            "airLevel": 0.36, "hpCutoff": 280.0, "closedDecay": 52.0, "openDecay": 620.0,
            "drive": 0.72, "crunch": 0.40, "roomMix": 0.34, "roomSize": 0.74,
        }, GROOVE_INDUSTRIAL, []),
        ("IDM Glass Fracture Loop", "Industrial Metal", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.22, "grooveHuman": 0.28,
            "grooveHatLen": 13.0, "grooveShkLen": 11.0, "grooveCymLen": 9.0, "grooveMetLen": 7.0,
            "metalBank": "Bell-6", "metalLogic": "Cross-FM", "metalFreq": 640.0, "metalBpFreq": 8800.0, "metalBpQ": 3.8,
            "metalLevel": 0.78, "plateAlloy": "Titanium", "platePitch": 760.0, "plateStrike": 0.22, "plateLevel": 0.72,
            "shakerModel": "Glass Grit", "shakerLevel": 0.86, "shakerTone": 8400.0, "shakerRes": 0.86,
            "stickType": "Rod Click", "stickLevel": 0.74, "airLevel": 0.26, "hpCutoff": 740.0,
            "closedDecay": 42.0, "openDecay": 420.0, "drive": 0.34, "roomMix": 0.30, "stereoWidth": 0.88, "panSpread": 0.88,
        }, GROOVE_INDUSTRIAL, []),
        ("Warped Pitch-Mod Gong", "Industrial Metal", {
            "metalBank": "Steel Grid", "metalLogic": "Ring Pairs", "metalFreq": 240.0, "metalBpFreq": 3800.0, "metalBpQ": 2.4,
            "metalLevel": 0.66, "plateAlloy": "Trash Plate", "platePitch": 240.0, "plateStrike": 0.78,
            "plateStretch": 0.72, "plateShimmer": 0.90, "plateRivets": 0.56, "plateDecay": 2900.0,
            "clutchOpen": 0.96, "plateLevel": 0.94, "stickType": "Wood Tip", "stickLevel": 0.64,
            "airLevel": 0.38, "hpCutoff": 180.0, "openDecay": 2600.0, "drive": 0.46,
            "roomMix": 0.46, "roomSize": 0.86,
            "mod1On": True, "mod1Rate": "2 bars", "mod1Depth": 0.65, "mod1Shape": "Drift",
        }, GROOVE_INDUSTRIAL, [{"source": "Mod 1", "dest": "platePitch", "amount": 0.24}]),
        ("Ring-Mod Cyber Hat", "Industrial Metal", {
            "metalBank": "Tight-6", "metalLogic": "Ring Pairs", "metalFreq": 460.0, "metalSpread": 0.82,
            "metalBpFreq": 9200.0, "metalBpQ": 3.2, "metalLevel": 0.94,
            "plateAlloy": "Titanium", "platePitch": 640.0, "plateShimmer": 0.68, "clutchOpen": 0.38, "plateLevel": 0.60,
            "stickType": "Nylon Tip", "stickLevel": 0.70, "airLevel": 0.36, "hpCutoff": 760.0,
            "closedDecay": 46.0, "openDecay": 460.0, "drive": 0.48, "crunch": 0.30, "roomMix": 0.20,
        }, GROOVE_DNB_NEURO, []),
        ("Bit-Crushed Chain Rivet", "Industrial Metal", {
            "metalBank": "CR-Metal", "metalLogic": "XOR-6", "metalFreq": 340.0, "metalBpFreq": 7000.0, "metalBpQ": 2.0,
            "metalLevel": 0.76, "plateAlloy": "B20 Bronze", "platePitch": 360.0, "plateStrike": 0.80,
            "plateShimmer": 0.74, "plateRivets": 0.92, "plateDecay": 1650.0, "clutchOpen": 0.78, "plateLevel": 0.88,
            "stickType": "Rim Clack", "stickLevel": 0.68, "airLevel": 0.38, "hpCutoff": 380.0,
            "openDecay": 1350.0, "drive": 0.54, "crunch": 0.72, "roomMix": 0.28, "roomSize": 0.64,
        }, GROOVE_INDUSTRIAL, []),
        ("Molten Bronze Finale", "Industrial Metal", {
            "grooveMode": "Top-Loop", "grooveRate": "1/16", "grooveSwing": 0.36, "grooveHuman": 0.20,
            "grooveHatLen": 16.0, "grooveShkLen": 12.0, "grooveCymLen": 16.0, "grooveMetLen": 11.0,
            "metalBank": "Steel Grid", "metalLogic": "Cross-FM", "metalFreq": 360.0, "metalBpFreq": 8200.0, "metalBpQ": 2.2,
            "metalLevel": 0.82, "plateAlloy": "B20 Bronze", "platePitch": 420.0, "plateShimmer": 0.82,
            "plateRivets": 0.48, "plateLevel": 0.86, "shakerModel": "Cabasa", "shakerLevel": 0.72,
            "stickType": "Nylon Tip", "stickLevel": 0.72, "airLevel": 0.42, "hpCutoff": 420.0,
            "closedDecay": 50.0, "openDecay": 640.0, "drive": 0.48, "crunch": 0.24,
            "roomMix": 0.30, "roomSize": 0.68, "stereoWidth": 0.84, "panSpread": 0.78,
        }, GROOVE_INDUSTRIAL, []),
    ]

    assert len(specs) == 100, f"Expected 100 presets, got {len(specs)}"
    return [make_preset(i, name, cat, ov, grv, rts) for i, (name, cat, ov, grv, rts) in enumerate(specs)]


def main() -> None:
    PRESETS_DIR.mkdir(parents=True, exist_ok=True)
    for old in PRESETS_DIR.glob("*.json"):
        old.unlink()
    presets = build_all()
    program_lines: list[str] = []
    for fname, doc in presets:
        (PRESETS_DIR / fname).write_text(json.dumps(doc, indent=4) + "\n", encoding="utf-8")
        program_lines.append(fname)
    (PRESETS_DIR / "programs.txt").write_text("\n".join(program_lines) + "\n", encoding="utf-8")
    print(f"Wrote {len(presets)} presets and programs.txt to {PRESETS_DIR}")


if __name__ == "__main__":
    main()
