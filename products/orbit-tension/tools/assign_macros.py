#!/usr/bin/env python3
"""Write Orbit Tension's performance macros and check the factory bank.

The original programs derive their macros from the active nodes. The performance
banks have individual gestures, with the lead move shaped by a response curve.

Usage:
  python3 products/orbit-tension/tools/assign_macros.py --rewrite
  python3 products/orbit-tension/tools/assign_macros.py --check
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import Route, macro, main, move_routes, own_routes, pick, set_macros
from macros_lib import rounded_route as route

PRESETS = Path(__file__).resolve().parent.parent / "presets"
SLOTS = 32
FREE = 4
NODE_KEYS = ("A", "B", "C", "D")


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


def build_macros(preset: dict, non_macro_count: int) -> tuple[list[str], list[Route]]:
    p = preset["params"]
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

    nodes = [node_info(p, k) for k in NODE_KEYS]
    active = [n for n in nodes if n["level"] > 0.05]
    if not active:
        active = [nodes[0]]
    hero1 = active[0]
    hero2 = active[1] if len(active) > 1 else nodes[1]
    hero2_is_live = len(active) > 1

    budget = (SLOTS - FREE) - non_macro_count
    used: set[str] = set()
    names: list[str] = []
    routes: list[Route] = []

    def add_group(group: list[Route]) -> None:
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
            route(
                "Macro 3",
                f"node{k1}Feedback",
                away_from_zero(hero1["fb"], 0.52) if abs(hero1["fb"]) < 0.50 else toward_zero(hero1["fb"], 0.76),
            ),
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


def response(midpoint: float) -> list[list[object]]:
    return [[0.0, 0.0, 0.0, "smooth"], [0.5, midpoint, 0.0, "smooth"], [1.0, 1.0, 0.0, "smooth"]]


QUICK = response(0.45)
SLOW = response(0.39)
PERFORMANCE = {
    "36-kingston-relay": (
        macro("Throw", mix=(0.36, QUICK), nodeAFeedback=0.14, duck=-0.16),
        macro("Horn", nodeCRate=0.51, nodeCDepth=0.33, mix=0.3),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38, outputGain=-0.02),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=0.81),
        macro("Bend", morph=0.72, envToMorph=-0.26, drive=0.31),
        macro("Spiral", fbSpiral=-0.46, morph=0.72, width=0.44),
        macro("Duck", duck=0.82, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.51, width=-0.72),
    ),
    "37-tape-eats-the-beat": (
        macro("Chew", nodeADepth=(0.33, QUICK), nodeASpread=0.63, swirl=0.55, mix=0.3),
        macro("Splice", nodeBSpread=-0.55, morph=0.45, mix=0.3),
        macro("Shade", filterCutoff=-0.92, tilt=-0.8, width=-0.88),
        macro("Pulse", mod2Speed=0.82, swirl=0.63, mix=0.34),
        macro("Forward", nodeBFeedback=0.74, nodeBSpread=-0.57, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.56, width=-0.91),
        macro("Punch", duck=1.0, envSens=0.54),
        macro("Front", mix=-0.48, width=-0.72),
    ),
    "38-sirens-at-soundcheck": (
        macro("Siren", nodeARate=(0.35, QUICK), nodeADepth=0.16, mod1Speed=0.39, mix=0.39),
        macro("Spring", nodeBLevel=0.52, nodeBFeedback=-0.18, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.75),
        macro("Reverse", nodeCFeedback=-0.74, nodeCSpread=0.63, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.63, width=-0.91),
        macro("Punch", duck=0.94, envSens=0.54),
        macro("Front", mix=-0.54, width=-0.72),
    ),
    "39-skank-tank": (
        macro("Clank", nodeARate=(0.62, QUICK), nodeASpread=0.51, mix=0.3),
        macro("Splash", nodeCLevel=0.65, nodeCFeedback=0.76, mix=0.39),
        macro("Thin", filterCutoff=0.81, tilt=0.58, filterRes=0.23),
        macro("Pulse", mod2Speed=0.82, swirl=0.73, mix=0.34),
        macro("Reverse", nodeBFeedback=-0.74, nodeBSpread=0.81, mix=0.22),
        macro("Feedback", fbSpiral=0.34, fbBtoA=-0.24, mix=0.28),
        macro("Duck", duck=0.96, envSens=0.63, mix=0.24),
        macro("Front", mix=-0.43, width=-0.72),
    ),
    "40-the-b-side": (
        macro("Rewind", nodeAFeedback=(0.78, QUICK), nodeASpread=0.53, mix=0.3),
        macro("Melt", nodeCRate=0.49, nodeDLevel=0.48, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=0.75),
        macro("Bend", morph=0.65, envToMorph=-0.26, drive=0.31),
        macro("Fold", fbSpiral=-0.42, morph=0.65, width=-0.91),
        macro("Punch", duck=0.74, envSens=0.54, width=-0.64),
        macro("Wide", mix=0.34, width=0.62),
    ),
    "41-dotted-smoke": (
        macro("Answer", nodeBLevel=(0.32, QUICK), nodeALevel=-0.61, nodeBFeedback=0.23, mix=0.39),
        macro("Haze", nodeDLevel=0.56, nodeCLevel=0.55, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=0.83),
        macro("Reverse", nodeAFeedback=-0.74, nodeASpread=0.89, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.75, width=-0.91),
        macro("Punch", duck=0.78, envSens=0.54),
        macro("Front", mix=-0.52, width=-0.72),
    ),
    "42-deep-end-valve": (
        macro("Bark", nodeARate=(0.47, QUICK), nodeADepth=0.49),
        macro("Flood", nodeBDepth=0.38, tilt=0.83, width=-0.72),
        macro("Glow", filterCutoff=-0.67, tilt=0.91, width=-0.88),
        macro("Ripple", mod2Speed=0.82, width=-0.68, swirl=0.75, nodeADepth=0.53),
        macro("Bend", morph=0.73, envToMorph=-0.26, drive=0.31),
        macro("Fuzz", drive=0.64, tilt=0.84, width=-0.87),
        macro("Duck", duck=0.87, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.46, width=-0.72),
    ),
    "43-last-train-return": (
        macro("Depart", nodeBLevel=(0.62, QUICK), nodeBRate=0.56, mix=0.3),
        macro("Platform", nodeCFeedback=0.58, nodeDLevel=0.51, mix=0.3),
        macro("Colour", filterCutoff=-0.67, tilt=0.91, width=-0.88),
        macro("Pulse", mod2Speed=0.82, swirl=0.68, mix=0.34),
        macro("Reverse", nodeAFeedback=-0.74, nodeASpread=-0.77, mix=0.22),
        macro("Feedback", fbSpiral=-0.34, fbBtoA=0.24, mix=0.28),
        macro("Duck", duck=0.65, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.56, width=-0.72),
    ),
    "44-snare-guillotine": (
        macro("Gate", nodeARate=(0.53, QUICK), nodeADepth=0.46, mix=0.32),
        macro("Shell", nodeBLevel=0.61, nodeBRate=-0.54, mix=0.3),
        macro("Thin", filterCutoff=0.81, tilt=0.58, filterRes=0.23),
        macro("Pulse", mod2Speed=0.82, swirl=0.72, mix=0.34),
        macro("Suction", nodeAFeedback=0.96, nodeADepth=0.73, mix=0.36),
        macro("Burn", drive=0.74, tilt=0.78, mix=0.39),
        macro("Duck", duck=1.0, envSens=0.63, mix=0.24),
        macro("Space", width=0.77, mix=0.56),
    ),
    "45-stairwell-stomp": (
        macro("Floors", nodeARate=(0.49, QUICK), nodeADepth=0.38, mix=0.3),
        macro("Stairs", nodeCSpread=0.69, nodeCFeedback=-0.52, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.92, tilt=-0.8, width=-0.88),
        macro("Pulse", mod2Speed=0.82, swirl=0.76, mix=0.34),
        macro("Suction", nodeAFeedback=0.87, nodeADepth=-0.52, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.66, width=-0.91),
        macro("Punch", duck=0.88, envSens=0.54),
        macro("Front", mix=-0.49, width=-0.72),
    ),
    "46-tin-roof-shuffle": (
        macro("Rain", nodeALevel=(-0.51, QUICK), nodeCLevel=0.28, nodeCSpread=0.53, mix=0.39),
        macro("Rust", nodeARate=-0.63, nodeAFeedback=0.65),
        macro("Thin", filterCutoff=0.81, tilt=0.58),
        macro("Pulse", mod2Speed=0.82, swirl=0.57, mix=0.34),
        macro("Knock", nodeARate=-0.69, nodeASpread=-0.76, width=-0.86, tilt=-0.5),
        macro("Burn", drive=0.86, tilt=0.78, mix=0.39),
        macro("Duck", duck=0.95, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.46, width=-0.72),
    ),
    "47-backwards-bleachers": (
        macro("Inhale", nodeAFeedback=(-0.89, QUICK), morph=-0.54),
        macro("Seats", nodeCFeedback=0.75, nodeCSpread=-0.59, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.57),
        macro("Slam", nodeAFeedback=-0.94, nodeADepth=-0.57, width=-0.86, tilt=-0.5),
        macro("Fold", fbSpiral=-0.42, morph=-0.58, width=-0.91),
        macro("Punch", duck=0.8, envSens=0.54, width=-0.64),
        macro("Front", mix=-0.55, width=-0.72),
    ),
    "48-porcelain-kick": (
        macro("Crack", nodeARate=(0.67, QUICK), nodeADepth=0.44, mix=0.3),
        macro("Tiles", nodeBRate=0.55, nodeBSpread=-0.68, mix=0.3),
        macro("Colour", filterCutoff=-0.71, tilt=0.8, mix=0.26),
        macro("Pulse", mod2Speed=0.82, swirl=0.69, mix=0.34),
        macro("Suction", nodeBFeedback=0.82, nodeBDepth=0.63, mix=0.36),
        macro("Feedback", fbSpiral=-0.34, fbBtoA=0.24, mix=0.28),
        macro("Pump", duck=0.94, envSens=0.79, mix=0.39),
        macro("Space", mix=0.59, width=1),
    ),
    "49-break-pressure": (
        macro("Rush", nodeARate=(0.36, QUICK), nodeADepth=-0.64, swirl=0.44, mix=0.39),
        macro("Chop", nodeCFeedback=-0.64, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Pulse", mod2Speed=0.82, swirl=-0.51, mix=0.34),
        macro("Reverse", nodeCFeedback=-0.74, nodeCSpread=0.54, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.54, width=-0.91),
        macro("Punch", duck=0.85, envSens=0.54, width=-0.64),
        macro("Front", mix=-0.47, width=-0.72),
    ),
    "50-palm-springs": (
        macro("Clap", nodeCSpread=(0.77, QUICK), nodeCFeedback=-0.26, mix=0.33),
        macro("Rubber", nodeADepth=0.81, nodeARate=0.64, mix=0.39, tilt=0.57),
        macro("Thin", filterCutoff=0.81, tilt=0.58),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=0.77),
        macro("Suction", nodeCFeedback=0.69, nodeCDepth=0.64, mix=0.36),
        macro("Fold", fbSpiral=-0.42, morph=0.75, width=-0.91),
        macro("Punch", duck=0.92, envSens=0.54, width=-0.64),
        macro("Front", mix=-0.38, width=-0.72),
    ),
    "51-loading-bay": (
        macro("Door", nodeCFeedback=(0.74, QUICK), morph=0.43, width=-0.87),
        macro("Rattle", nodeALevel=0.36, nodeASpread=0.79, mix=0.3),
        macro("Shade", filterCutoff=-0.89, tilt=-0.64, mix=0.26),
        macro("Pulse", swirl=0.73, mix=0.34, mod1Speed=0.82),
        macro("Knock", nodeBRate=0.61, nodeBSpread=-0.53, nodeBLevel=0.61),
        macro("Fold", fbSpiral=-0.42, morph=0.5, width=-0.91),
        macro("Pump", duck=0.88, envSens=0.79, mix=0.39),
        macro("Front", mix=-0.5, width=-0.72),
    ),
    "52-rottweiler": (
        macro("Snarl", nodeARate=(0.43, QUICK), nodeASpread=0.58),
        macro("Jaw", nodeBRate=-0.42, nodeBDepth=0.45),
        macro("Glow", filterCutoff=-0.67, tilt=0.91, width=-0.88),
        macro("Ripple", mod2Speed=0.82, width=-0.68, swirl=0.57, nodeADepth=-0.81),
        macro("Bend", morph=0.65, envToMorph=-0.26, drive=0.31),
        macro("Regen", fbBtoA=0.34, fbSpiral=0.28, tilt=-0.73),
        macro("Duck", duck=0.97, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.54, width=-0.72),
    ),
    "53-rubber-parliament": (
        macro("Quack", filterCutoff=(0.55, QUICK), filterRes=0.44, mix=0.3),
        macro("Stretch", nodeCRate=0.62, nodeCSpread=-0.56, mix=0.39),
        macro("Glow", tilt=0.86, drive=0.45, mix=0.23),
        macro("Pulse", swirl=0.63, mix=0.34, mod1Speed=0.82),
        macro("Knock", nodeARate=0.63, nodeASpread=0.52, mix=0.22),
        macro("Crush", drive=0.82, tilt=0.53, mix=0.26),
        macro("Duck", duck=1.0, envSens=0.63, mix=0.24),
        macro("Space", mix=0.43, width=0.83),
    ),
    "54-fuse-box": (
        macro("Short", nodeARate=(-0.39, QUICK), nodeADepth=0.34),
        macro("Circuit", nodeBFeedback=0.63, nodeBRate=0.51, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.92, tilt=-0.8, width=-0.88),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.58),
        macro("Reverse", nodeCFeedback=-0.74, nodeCSpread=0.81, width=-0.86, tilt=-0.5),
        macro("Spiral", fbSpiral=-0.46, morph=0.69),
        macro("Breathe", envToMorph=0.48, envSens=0.81, tilt=-0.74),
        macro("Front", mix=-0.52, width=-0.72),
    ),
    "55-trench-mouth": (
        macro("Sink", nodeALevel=(0.31, QUICK), nodeAFeedback=-0.23, mix=0.37),
        macro("Throat", nodeBRate=0.56, morph=0.38),
        macro("Glow", filterCutoff=-0.67, tilt=0.91, width=-0.88),
        macro("Ripple", width=-0.68, swirl=0.8, nodeADepth=-0.92),
        macro("Knock", nodeBRate=0.71, nodeBSpread=0.53, width=-0.86, tilt=-0.5),
        macro("Fold", fbSpiral=-0.42, morph=0.53, width=-0.91),
        macro("Breathe", envToMorph=0.48, envSens=0.81, tilt=-0.74),
        macro("Front", mix=-0.49, width=-0.72),
    ),
    "56-comb-the-jungle": (
        macro("Wire", filterCutoff=(0.68, QUICK), filterRes=0.31, mix=0.3),
        macro("Uncoil", morph=-0.73, nodeAFeedback=-0.58, mix=0.3),
        macro("Smoke", filterCutoff=-0.92, tilt=-0.8, width=-0.88),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=0.8),
        macro("Reverse", nodeAFeedback=-0.74, nodeASpread=0.75, mix=0.36),
        macro("Spiral", fbSpiral=0.46, morph=-0.71, width=0.44),
        macro("Punch", duck=1.0, envSens=0.54, width=-0.64),
        macro("Space", width=0.81, mix=0.52),
    ),
    "57-sandpaper-sub": (
        macro("Grain", nodeARate=(0.39, QUICK), nodeALevel=0.21),
        macro("Flange", nodeCSpread=0.76, nodeCRate=0.61, tilt=0.83, width=-0.72),
        macro("Glow", filterCutoff=-0.67, tilt=0.91, width=-0.88),
        macro("Ripple", width=-0.68, swirl=0.63, nodeADepth=-0.66),
        macro("Bend", morph=0.71, envToMorph=-0.26, drive=0.31),
        macro("Spiral", fbSpiral=-0.46, morph=0.71, width=0.44),
        macro("Duck", duck=1.0, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.43, width=-0.72),
    ),
    "58-piston-choir": (
        macro("Pistons", nodeCRate=(0.42, QUICK), nodeCDepth=-0.53),
        macro("Choir", nodeBRate=0.17, nodeBLevel=0.35, nodeDLevel=0.53, mix=0.3),
        macro("Smoke", filterCutoff=-0.92, tilt=-0.8, width=-0.88),
        macro("Pulse", mod2Speed=0.82, swirl=0.56, mix=0.34),
        macro("Bend", morph=0.61, envToMorph=-0.26, drive=0.31),
        macro("Spiral", fbSpiral=0.46, morph=0.61, width=0.44),
        macro("Duck", duck=1.0, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.48, width=-0.72),
    ),
    "59-magnetar": (
        macro("Gravity", morph=(-0.59, QUICK), nodeAFeedback=0.57),
        macro("Plasma", nodeBRate=0.52, nodeBLevel=0.33, outputGain=-0.13),
        macro("Glow", filterCutoff=-0.67, tilt=0.91, width=-0.88),
        macro("Ripple", mod2Speed=0.82, width=-0.68, swirl=0.63, nodeADepth=0.71),
        macro("Bend", morph=-0.63, envToMorph=0.26, drive=0.31),
        macro("Spiral", fbSpiral=-0.46, morph=-0.63, width=0.44),
        macro("Duck", duck=0.91, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.46, width=-0.72),
    ),
    "60-two-takes-apart": (
        macro("Double", nodeARate=(0.19, SLOW), nodeADepth=0.34, mix=0.38),
        macro("Stack", nodeCLevel=0.58, nodeCDepth=0.54, mix=0.39, tilt=0.57),
        macro("Thin", filterCutoff=0.81, tilt=0.58),
        macro("Chase", mod1Speed=0.82, nodeCLevel=0.54, mix=0.26),
        macro("Detune", nodeASpread=0.68, nodeARate=0.22, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.75, width=-0.91),
        macro("Breathe", envToMorph=0.48, envSens=0.81, tilt=-0.74),
        macro("Front", mix=-0.34, width=-0.72),
    ),
    "61-telephone-confession": (
        macro("Dial", filterCutoff=(-0.61, SLOW), nodeARate=-0.44),
        macro("Line", nodeBLevel=0.51, nodeBFeedback=0.33, mix=0.27),
        macro("Glow", tilt=0.74, filterCutoff=0.39, drive=0.25),
        macro("Chase", mod2Speed=0.82, nodeBLevel=0.5, mix=0.26),
        macro("Knock", nodeARate=-0.53, nodeASpread=0.68, nodeALevel=0.35, mix=0.27),
        macro("Feedback", fbSpiral=0.34, fbBtoA=0.24, mix=0.28),
        macro("Duck", duck=0.97, envSens=0.63, mix=0.24),
        macro("Wide", mix=0.25, width=1.0),
    ),
    "62-choir-in-the-lift": (
        macro("Angels", nodeALevel=(0.37, SLOW), nodeBLevel=-0.42, mix=0.31),
        macro("Choir", nodeDLevel=0.48, nodeCDepth=0.53, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.92),
        macro("Wobble", nodeCRate=0.75, nodeCDepth=0.53, nodeCSpread=-0.63, mix=0.36),
        macro("Fold", fbSpiral=-0.42, morph=0.68, width=-0.91),
        macro("Punch", duck=0.73, envSens=0.54),
        macro("Front", mix=-0.41, width=-0.72),
    ),
    "63-velvet-rope": (
        macro("Silk", nodeADepth=(0.59, SLOW), nodeASpread=-0.57, mix=0.39),
        macro("Hall", nodeBLevel=0.34, nodeBDepth=0.53, nodeBRate=0.49, mix=0.39),
        macro("Shade", filterCutoff=-0.89, tilt=-0.64, mix=0.26),
        macro("Chase", nodeBLevel=-0.59, mix=0.26),
        macro("Wobble", nodeARate=0.77, nodeADepth=0.57, mix=0.3),
        macro("Burn", drive=0.83, tilt=0.78, mix=0.39),
        macro("Duck", duck=0.85, envSens=0.63, mix=0.24),
        macro("Space", mix=0.63, width=0.76),
    ),
    "64-whispers-in-reverse": (
        macro("Ghost", nodeAFeedback=(0.74, SLOW), nodeASpread=-0.66, mix=0.39, tilt=-0.59),
        macro("Breath", nodeCFeedback=-0.84, duck=-0.39, width=0.77, tilt=0.64),
        macro("Thin", filterCutoff=0.81, tilt=0.58),
        macro("Pulse", mod2Speed=0.82, swirl=0.63, mix=0.34),
        macro("Slam", nodeCFeedback=-0.92, nodeCDepth=-0.56, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.53, width=-0.91),
        macro("Punch", duck=0.54, envSens=0.54),
        macro("Front", mix=-0.51, width=-0.72),
    ),
    "65-answering-machine": (
        macro("Message", nodeALevel=(0.34, SLOW), nodeAFeedback=0.28, mix=0.29),
        macro("Static", nodeCRate=-0.58, nodeCDepth=0.46, mix=0.3),
        macro("Glow", tilt=0.74, filterCutoff=0.39, drive=0.25),
        macro("Chase", mod2Speed=0.82, nodeBLevel=-0.52, mix=0.26),
        macro("Knock", nodeCRate=-0.61, nodeCSpread=-0.5, mix=0.22),
        macro("Feedback", fbSpiral=-0.34, fbBtoA=0.24, mix=0.28),
        macro("Pump", duck=0.88, envSens=0.79, mix=0.33),
        macro("Wide", mix=0.31, width=1.0),
    ),
    "66-the-third-man": (
        macro("Shadow", nodeADepth=(0.99, SLOW), mix=0.36),
        macro("Stalk", nodeCLevel=0.59, nodeCDepth=0.64, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Pulse", mod2Speed=0.82, swirl=0.7, mix=0.34),
        macro("Octaves", nodeASpread=-0.76, nodeADepth=0.92, width=-0.86, tilt=-0.5),
        macro("Fold", fbSpiral=-0.42, morph=0.66, width=-0.91),
        macro("Pump", duck=0.77, envSens=0.79, mix=0.39),
        macro("Front", mix=-0.37, width=-0.72),
    ),
    "67-air-mail": (
        macro("Throw", nodeBFeedback=(0.18, SLOW), duck=-0.28, mix=0.4),
        macro("Feather", nodeCLevel=0.61, nodeCDepth=0.46, mix=0.39, tilt=0.57),
        macro("Thin", filterCutoff=0.81, tilt=0.8, mix=0.26),
        macro("Chase", nodeBLevel=-0.68, mix=0.26),
        macro("Detune", nodeASpread=0.63, nodeARate=0.25, mix=0.22),
        macro("Feedback", fbSpiral=0.34, fbBtoA=0.24, mix=0.28),
        macro("Duck", duck=0.68, envSens=0.63, mix=0.24),
        macro("Space", width=0.48, mix=0.44),
    ),
    "68-suitcase-tremolo": (
        macro("Chop", mod1Speed=(0.76, SLOW), nodeALevel=0.35, width=-0.87, tilt=-0.57),
        macro("Sway", nodeBLevel=0.58, nodeBDepth=0.73),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=0.71),
        macro("Wobble", nodeBRate=0.75, nodeBDepth=0.75, nodeBSpread=-0.52, nodeBLevel=0.58),
        macro("Fold", fbSpiral=-0.42, morph=0.75, width=-0.91),
        macro("Punch", duck=1.0, envSens=0.54, width=-0.64),
        macro("Space", width=0.92, mix=0.5),
    ),
    "69-jet-fuel": (
        macro("Burn", nodeARate=(0.39, SLOW), nodeASpread=0.76, width=-0.87, tilt=-0.57),
        macro("Notch", nodeCFeedback=0.74, nodeCRate=-0.39, mix=0.3),
        macro("Thin", filterCutoff=0.81, tilt=0.58),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.85),
        macro("Sweep", nodeCRate=0.53, nodeCFeedback=0.72, mix=0.22),
        macro("Spiral", fbSpiral=0.46, morph=0.48, width=0.44),
        macro("Duck", duck=1.0, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.49, width=-0.72),
    ),
    "70-cathedral-rotor": (
        macro("Fast", nodeARate=(0.73, SLOW), swirl=0.64, width=-0.87, tilt=-0.57),
        macro("Nave", nodeBLevel=0.51, nodeBRate=0.32),
        macro("Shade", filterCutoff=-0.92, tilt=-0.8, width=-0.88),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=0.66),
        macro("Leap", nodeAFeedback=-0.63, nodeARate=0.75, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.59, width=-0.91),
        macro("Punch", duck=0.92, envSens=0.54, width=-0.64),
        macro("Front", mix=-0.45, width=-0.72),
    ),
    "71-four-corners": (
        macro("Jump", nodeARate=(0.54, SLOW), nodeDLevel=-0.51),
        macro("Circle", nodeAFeedback=0.67, nodeDLevel=0.39),
        macro("Smoke", filterCutoff=-0.92, tilt=-0.8, width=-0.88),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.48),
        macro("Wobble", nodeCRate=-0.48, nodeCDepth=-0.52, nodeCSpread=-0.65, width=-0.86, tilt=-0.5),
        macro("Spiral", fbSpiral=0.46, morph=0.56, width=0.44),
        macro("Duck", duck=1.0, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.55, width=-0.72),
    ),
    "72-string-machine": (
        macro("Ensemble", nodeARate=(0.58, SLOW), nodeADepth=0.51, mix=0.43),
        macro("Bow", nodeCSpread=-0.56, nodeCFeedback=0.52, mix=0.4),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=0.53),
        macro("Wobble", nodeCRate=0.66, nodeCDepth=-0.58, nodeCSpread=-0.61, mix=0.36),
        macro("Spiral", fbSpiral=-0.46, morph=0.81, width=-0.63),
        macro("Duck", duck=1.0, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.42, width=-0.72),
    ),
    "73-bare-knuckle-funk": (
        macro("Wah", filterCutoff=(-0.68, SLOW), filterRes=0.41),
        macro("Slap", nodeBLevel=0.56, nodeBRate=0.41),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38, filterRes=0.21),
        macro("Ripple", mod2Speed=0.82, width=-0.68, swirl=0.52, nodeADepth=-0.76),
        macro("Sweep", nodeARate=0.53, nodeAFeedback=0.63, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.6, width=-0.91),
        macro("Punch", duck=1.0, envSens=0.54, tilt=0.65, width=-0.64),
        macro("Front", mix=-0.49, width=-0.72),
    ),
    "74-ferris-wheel": (
        macro("Height", nodeARate=(0.61, SLOW), nodeADepth=0.43, mix=0.39, tilt=0.57),
        macro("Lights", nodeBLevel=0.62, nodeBFeedback=0.29, mix=0.3),
        macro("Colour", filterCutoff=-0.67, tilt=0.91, width=-0.88),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.52),
        macro("Leap", nodeAFeedback=-0.63, nodeARate=0.84, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.7, width=-0.91),
        macro("Punch", duck=0.92, envSens=0.54),
        macro("Front", mix=-0.49, width=-0.72),
    ),
    "75-molten-chrome": (
        macro("Liquid", nodeAFeedback=(-0.67, SLOW), nodeARate=0.61),
        macro("Mercury", nodeCFeedback=0.61, nodeCRate=-0.29, width=0.77, tilt=0.64),
        macro("Colour", filterCutoff=-0.71, tilt=0.58),
        macro("Ripple", mod2Speed=0.82, width=-0.68, swirl=0.71, nodeADepth=-0.75),
        macro("Bend", morph=-0.61, envToMorph=0.26, drive=0.31),
        macro("Fuzz", drive=0.82, tilt=0.84, width=-0.87),
        macro("Duck", duck=1.0, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.55, width=-0.72),
    ),
    "76-glass-elevator": (
        macro("Ascend", nodeAFeedback=(0.25, SLOW), duck=-0.14, width=-0.87, tilt=-0.57),
        macro("Fifth", nodeADepth=-0.97, nodeASpread=-0.62),
        macro("Thin", filterCutoff=0.81, tilt=0.58),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.92),
        macro("Slam", nodeCFeedback=-0.74, nodeCDepth=-0.72, width=-0.86, tilt=-0.5),
        macro("Fold", fbSpiral=-0.42, morph=0.76, width=-0.91),
        macro("Duck", duck=0.82, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.45, width=-0.72),
    ),
    "77-octave-undertow": (
        macro("Below", nodeAFeedback=(-0.31, SLOW), mix=0.4),
        macro("Pull", nodeBFeedback=-0.66, nodeBLevel=0.35, width=0.77, tilt=0.64),
        macro("Shade", filterCutoff=-0.92, tilt=-0.8, width=-0.88),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=0.92),
        macro("Octaves", nodeASpread=-0.54, nodeADepth=0.92, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.73, width=-0.91),
        macro("Breathe", envToMorph=0.48, envSens=0.81, tilt=-0.74),
        macro("Front", mix=-0.47, width=-0.72),
    ),
    "78-mirror-canon": (
        macro("Treble", nodeBLevel=(-0.72, SLOW), nodeAFeedback=0.24, width=-0.87, tilt=-0.57),
        macro("Bass", nodeALevel=-0.86, nodeBFeedback=-0.24, mix=0.3),
        macro("Colour", filterCutoff=-0.71, tilt=0.58),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.92),
        macro("Reverse", nodeCFeedback=-0.74, nodeCSpread=0.79, mix=0.36),
        macro("Spiral", fbSpiral=0.46, morph=0.65, width=0.44),
        macro("Duck", duck=0.92, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.54, width=-0.72),
    ),
    "79-cassette-twins": (
        macro("Wow", nodeBDepth=(0.56, SLOW), nodeBSpread=0.71, mix=0.39),
        macro("Flutter", nodeBRate=0.79, nodeARate=-0.18, width=0.77),
        macro("Glow", filterCutoff=-0.67, tilt=0.91, width=-0.88),
        macro("Pulse", mod2Speed=0.82, swirl=0.81, mix=0.34),
        macro("Detune", nodeASpread=0.69, nodeARate=0.13, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.71, width=-0.91),
        macro("Duck", duck=1.0, envSens=0.63, mix=0.24),
        macro("Front", mix=-0.42, width=-0.72),
    ),
    "80-crystal-rain": (
        macro("Drops", nodeASpread=(-0.69, SLOW), nodeAFeedback=0.64, mix=0.39, tilt=0.57),
        macro("Ice", nodeCFeedback=0.29, nodeDLevel=0.56, mix=0.39, tilt=0.57),
        macro("Thin", filterCutoff=0.81, tilt=0.58),
        macro("Pulse", mod2Speed=0.82, swirl=0.57, mix=0.34),
        macro("Octaves", nodeCSpread=-0.75, nodeCDepth=0.92, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.62, width=-0.91),
        macro("Punch", duck=0.94, envSens=0.54),
        macro("Front", mix=-0.49, width=-0.72),
    ),
    "81-brass-section": (
        macro("Players", nodeARate=(0.17, SLOW), nodeAFeedback=0.32, width=-0.87, tilt=-0.57),
        macro("Brass", nodeCDepth=0.43, nodeCRate=-0.51),
        macro("Colour", filterCutoff=-0.71, tilt=0.58),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.75),
        macro("Knock", nodeCRate=-0.57, nodeCSpread=-0.61, nodeCLevel=0.32),
        macro("Fold", fbSpiral=-0.42, morph=0.61, width=-0.91),
        macro("Punch", duck=1.0, envSens=0.54, tilt=0.65, width=-0.64),
        macro("Front", mix=-0.42, width=-0.72),
    ),
    "82-night-shift": (
        macro("Fall", nodeBLevel=(0.23, SLOW), nodeBFeedback=-0.28, mix=0.36),
        macro("Fade", nodeCLevel=0.57, nodeCFeedback=0.64, mix=0.3),
        macro("Shade", filterCutoff=-0.89, tilt=-0.64, mix=0.26),
        macro("Pulse", mod2Speed=0.82, swirl=0.69, mix=0.34),
        macro("Octaves", nodeBSpread=-0.49, nodeBDepth=-0.92, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.75, width=-0.91),
        macro("Punch", duck=1.0, envSens=0.54, width=-0.64),
        macro("Front", mix=-0.48, width=-0.72),
    ),
    "83-bright-side-of-zero": (
        macro("Split", nodeARate=(0.24, SLOW), nodeASpread=-0.59, width=-0.87, tilt=-0.57),
        macro("Sunrise", nodeCLevel=0.43, nodeALevel=-0.66),
        macro("Colour", filterCutoff=0.83, tilt=0.91, width=-0.88),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.68),
        macro("Octaves", nodeCSpread=0.51, nodeCDepth=0.92, nodeCLevel=0.43),
        macro("Fold", fbSpiral=-0.42, morph=0.58, width=-0.91),
        macro("Punch", duck=0.95, envSens=0.54, width=-0.64),
        macro("Front", mix=-0.48, width=-0.72),
    ),
    "84-gravity-well": (
        macro("Collapse", morph=(0.72, SLOW), nodeAFeedback=0.11, mix=0.26),
        macro("Tunnel", nodeBFeedback=0.66, nodeBRate=0.58, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=0.71),
        macro("Bend", morph=0.67, envToMorph=-0.26, drive=0.31),
        macro("Fold", fbSpiral=-0.42, morph=0.67, width=-0.91),
        macro("Punch", duck=0.95, envSens=0.54, width=-0.64),
        macro("Wide", mix=0.35, width=0.56),
    ),
    "85-wrong-way-exit": (
        macro("Brake", nodeARate=(-0.66, SLOW), swirl=-0.62),
        macro("Skid", nodeAFeedback=-0.62, nodeCFeedback=0.66, tilt=0.83, width=-0.72),
        macro("Thin", filterCutoff=0.81, tilt=0.58),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.81),
        macro("Leap", nodeAFeedback=-0.63, nodeARate=-0.65, width=-0.86, tilt=-0.5),
        macro("Spiral", fbSpiral=0.46, morph=0.52, width=-0.63),
        macro("Duck", duck=0.95, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.48, width=-0.72),
    ),
    "86-airlock": (
        macro("Vacuum", filterCutoff=(0.92, SLOW), mix=0.34),
        macro("Release", nodeAFeedback=-0.85, nodeBLevel=0.49, mix=0.35, tilt=0.57),
        macro("Thin", filterCutoff=0.81, tilt=0.58),
        macro("Chase", mod2Speed=0.82, nodeBLevel=0.48, mix=0.26),
        macro("Forward", nodeCFeedback=0.74, nodeCSpread=-0.59, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=-0.56, width=-0.91),
        macro("Punch", duck=0.66, envSens=0.54, tilt=0.65, width=-0.64),
        macro("Front", mix=-0.57, width=-0.72),
    ),
    "87-laser-staircase": (
        macro("Launch", nodeARate=(0.27, SLOW), filterCutoff=0.79, mix=0.39, tilt=0.57),
        macro("Steps", mod1Speed=0.81, nodeBRate=0.49, mix=0.39),
        macro("Colour", filterCutoff=0.83, tilt=0.91, width=-0.88),
        macro("Pulse", mod2Speed=0.82, swirl=0.52, mix=0.34),
        macro("Knock", nodeARate=-0.65, nodeASpread=-0.47, mix=0.22),
        macro("Spiral", fbSpiral=0.46, morph=-0.51, mix=0.3),
        macro("Punch", duck=0.96, envSens=0.54),
        macro("Front", mix=-0.42, width=-0.72),
    ),
    "88-underwater-cut": (
        macro("Surface", filterCutoff=(0.94, SLOW), mix=-0.42, outputGain=-0.15),
        macro("Dive", filterCutoff=-0.71, nodeBLevel=0.37),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.58),
        macro("Wobble", nodeARate=0.82, nodeADepth=-0.58, nodeASpread=-0.52, width=-0.86, tilt=-0.5),
        macro("Fold", fbSpiral=-0.42, morph=0.68, width=-0.91),
        macro("Punch", duck=1.0, envSens=0.54),
        macro("Front", mix=-0.67, width=-0.72, outputGain=-0.2),
    ),
    "89-shatterproof": (
        macro("Break", morph=(0.24, SLOW), nodeASpread=-0.87, width=-0.87, tilt=-0.57),
        macro("Shards", nodeCRate=-0.62, nodeCFeedback=0.64, mix=0.3),
        macro("Thin", filterCutoff=0.81, tilt=0.58),
        macro("Pulse", mod2Speed=0.82, swirl=-0.58, mix=0.34),
        macro("Bend", morph=-0.69, envToMorph=0.26, drive=0.31),
        macro("Feedback", fbSpiral=0.34, fbBtoA=0.24, mix=0.28),
        macro("Duck", duck=0.92, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.51, width=-0.72),
    ),
    "90-doppler-drop": (
        macro("Plunge", nodeBLevel=(0.33, SLOW), mix=0.34, nodeBFeedback=-0.22),
        macro("Speed", nodeARate=0.72, swirl=0.52, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.82, width=-0.68, nodeADepth=-0.72),
        macro("Slam", nodeCFeedback=-0.69, nodeCDepth=-0.61, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.61, width=-0.91),
        macro("Punch", duck=0.88, envSens=0.54, width=-0.64),
        macro("Front", mix=-0.56, width=-0.72),
    ),
    "91-one-bar-to-midnight": (
        macro("Rise", nodeARate=(0.64, SLOW), morph=0.62, width=-0.87, tilt=-0.57),
        macro("Swell", nodeCDepth=0.32, nodeALevel=-0.69, mix=0.31),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Pulse", mod2Speed=0.82, swirl=0.71, mix=0.34),
        macro("Sweep", nodeARate=0.81, nodeAFeedback=0.66, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.71, width=-0.91),
        macro("Duck", duck=0.92, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.48, width=-0.72),
    ),
    "92-library-of-dust": (
        macro("Dust", nodeASpread=(-0.39, SLOW), drive=0.63, tilt=-0.64),
        macro("Pages", nodeBSpread=-0.72, nodeBFeedback=-0.51, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.89, tilt=-0.64, mix=0.26),
        macro("Pulse", mod2Speed=0.95, swirl=0.85, mix=0.34),
        macro("Slam", nodeBFeedback=-0.54, nodeBDepth=-0.68, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.68, width=-0.91),
        macro("Punch", duck=0.86, envSens=0.54),
        macro("Front", mix=-0.46, width=-0.72),
    ),
    "93-ice-cave-radio": (
        macro("Signal", filterCutoff=(-0.75, SLOW), nodeCLevel=0.38),
        macro("Cave", nodeDLevel=0.21, nodeAFeedback=0.64, mix=0.31),
        macro("Colour", filterCutoff=-0.71, tilt=0.58, filterRes=0.23),
        macro("Pulse", mod2Speed=0.95, swirl=0.79, mix=0.33),
        macro("Slam", nodeDFeedback=-0.65, nodeDDepth=-0.75, mix=0.22),
        macro("Feedback", fbSpiral=0.34, fbBtoA=0.24, mix=0.28),
        macro("Duck", duck=0.89, envSens=0.63, mix=0.24),
        macro("Space", width=0.39, mix=0.33),
    ),
    "94-saturn-rings": (
        macro("Rings", nodeCFeedback=(-0.71, SLOW), nodeCSpread=-0.56, width=-0.87, tilt=-0.57),
        macro("Tilt", tilt=-0.81, nodeARate=0.43),
        macro("Colour", filterCutoff=-0.67, tilt=0.91, width=-0.88),
        macro("Ripple", mod2Speed=0.95, width=-0.68, nodeADepth=-0.72),
        macro("Slam", nodeDFeedback=-0.57, nodeDDepth=-0.66, mix=0.22),
        macro("Spiral", fbSpiral=-0.46, morph=0.56, width=-0.63),
        macro("Duck", duck=0.88, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.56, width=-0.72),
    ),
    "95-the-drowned-bell": (
        macro("Bell", nodeARate=(0.58, SLOW), nodeBLevel=-0.44, mix=0.3, tilt=0.57),
        macro("Depths", nodeCFeedback=-0.29, nodeDLevel=0.48, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.95, width=-0.68),
        macro("Suction", nodeBFeedback=0.55, nodeBDepth=-0.65, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.63, width=-0.91),
        macro("Punch", duck=0.83, envSens=0.54),
        macro("Front", mix=-0.54, width=-0.72, outputGain=-0.05),
    ),
    "96-glasshouse-at-dawn": (
        macro("Daybreak", nodeALevel=(0.41, SLOW), nodeAFeedback=0.31, mix=0.3, tilt=0.57),
        macro("Mist", nodeCFeedback=-0.62, nodeBLevel=0.38, width=0.77, tilt=0.64),
        macro("Thin", filterCutoff=0.81, tilt=0.58),
        macro("Ripple", mod2Speed=0.95, width=-0.68, nodeADepth=-0.92),
        macro("Slam", nodeCFeedback=-0.79, nodeCDepth=-0.75, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.52, width=-0.91),
        macro("Punch", duck=0.81, envSens=0.54),
        macro("Space", width=0.42, mix=0.42),
    ),
    "97-slow-breathing": (
        macro("Inhale", nodeAFeedback=(0.56, SLOW), nodeCLevel=-0.48, width=-0.87, tilt=-0.57),
        macro("Exhale", mod1Speed=-0.75, duck=0.58),
        macro("Shade", filterCutoff=-0.89, tilt=-0.38),
        macro("Ripple", mod2Speed=0.95, width=-0.68, nodeADepth=-0.72),
        macro("Wobble", nodeCRate=0.81, nodeCDepth=-0.6, nodeCSpread=-0.84, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.63, width=-0.91),
        macro("Duck", duck=0.84, envSens=0.84, width=-0.91),
        macro("Front", mix=-0.51, width=-0.72),
    ),
    "98-bronze-planet": (
        macro("Metal", morph=(0.14, SLOW), nodeAFeedback=-0.65, width=-0.87, tilt=-0.57),
        macro("Orbit", nodeBRate=0.46, nodeBLevel=0.48),
        macro("Glow", tilt=0.86, mix=0.23),
        macro("Ripple", mod2Speed=0.95, width=-0.68, swirl=0.7, nodeADepth=0.6),
        macro("Slam", nodeCFeedback=-0.55, nodeCDepth=-0.67, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=-0.78, width=-0.91),
        macro("Breathe", envToMorph=-0.48, envSens=0.81, tilt=-0.74),
        macro("Front", mix=-0.46, width=-0.72),
    ),
    "99-after-the-lights": (
        macro("Goodbye", nodeBLevel=(0.33, SLOW), mix=0.38, filterCutoff=-0.69),
        macro("Embers", nodeCFeedback=-0.26, nodeDLevel=0.56, tilt=0.83, width=-0.72),
        macro("Shade", filterCutoff=-0.92, tilt=-0.8, width=-0.88),
        macro("Ripple", mod2Speed=0.95, width=-0.68, nodeADepth=0.78),
        macro("Forward", nodeAFeedback=0.74, nodeASpread=-0.72, mix=0.22),
        macro("Fold", fbSpiral=-0.42, morph=0.7, width=-0.91),
        macro("Punch", duck=0.76, envSens=0.54),
        macro("Wide", mix=0.36, width=0.38),
    ),
}


def rewritten(stem: str, preset: dict) -> dict:
    kept = own_routes(preset)
    if stem in PERFORMANCE:
        gestures = PERFORMANCE[stem]
        return set_macros(preset, [name for name, _ in gestures], kept + move_routes(gestures))
    names, macro_routes = build_macros(preset, len(kept))
    return set_macros(preset, names, kept + macro_routes)


if __name__ == "__main__":
    sys.exit(main(PRESETS, rewritten, slots=SLOTS, free=FREE, default=None))
