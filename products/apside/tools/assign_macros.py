#!/usr/bin/env python3
"""Single source of truth for Apside's factory preset macros and expressive matrix routes.

Each preset gets eight bespoke single-word macro names (<= 9 letters) with level-compensated
routes engineered so every macro moves the sound clearly across 0% -> 50% -> 100% travel without
exceeding +3 dB peak/RMS or leaving fewer than 4 free matrix slots out of 48.

Usage:
  python3 products/apside/tools/assign_macros.py --rewrite
  python3 products/apside/tools/assign_macros.py --check
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import Route, main, own_routes, rest, set_macros

PRESETS = Path(__file__).resolve().parent.parent / "presets"

PRESET_NAMES: dict[str, str] = {
    "Init": "Pinch Fracture Torus Press Curve Recoil Tone Space",
    "Periapsis Reese": "Snarl Halve Drift Press Curve Chatter Open Width",
    "Fracture Sub 808": "Bloom Split Drift Press Curve Rattle Punch Space",
    "Acid Orbit": "Squelch Growl Orbit Press Slope Bite Snap Dub",
    "Snare Wire Grind": "Teeth Split Warp Press Curve Wire Tone Spread",
    "Plasma Sync Rip": "Razor Split Curl Press Angle Chatter Sculpt Width",
    "Sub Turbine Roller": "Grind Suboctave Drift Press Slope Rattle Open Wide",
    "Siren Jawari": "Vowel Split Shimmer Press Arc Ring Tone Space",
    "Copper Brass Lip": "Flare Split Drift Press Curve Buzz Swell Hall",
    "Hollow Reed Solo": "Bore Split Breathe Press Slope Knock Tone Room",
    "Plasma Laser": "Beam Split Orbit Press Edge Ping Bright Echo",
    "Acid Siren Glide": "Throat Growl Drift Press Curve Chatter Glide Dub",
    "Tanpura Wire": "Sitar Split Drift Press Arch Shimmer Decay Echo",
    "Metallic Catch Harp": "Pluck Split Shimmer Press Curve Bell Tail Space",
    "Reed Kalimba": "Wood Split Flutter Press Slope Knock Decay Room",
    "Glass Torus Shimmer": "Crystal Split Drift Press Arch Halo Swell Cloud",
    "Siren Choir Drift": "Choir Split Orbit Press Curve Bloom Rise Vault",
    "Orbital Brass Swell": "Horns Split Shimmer Press Slope Ring Rise Hall",
    "Deep Apside Drone": "Abyss Split Drift Press Curve Rumble Open Space",
    "Velvet Reed Keys": "Bell Split Warmth Press Curve Knock Release Room",
    "Glass Tine Clav": "Tine Split Bark Press Slope Snap Decay Echo",
    "Brass Chord Stab": "Punch Split Shimmer Press Curve Wire Decay Dub",
    "Fracture Dub Chord": "Dark Split Drift Press Curve Chatter Tail Dub",
    "Torus Chatter Cloud": "Swarm Split Orbit Press Curve Rattle Filter Cloud",
    "Jawari Bridge FX": "Pinch Split Drift Press Curve Chatter Tone Space",
}


def build_macro_routes(preset: dict) -> tuple[list[str], list[Route]]:
    name = str(preset.get("name", "Init"))
    cat = str(preset.get("category", "Init"))
    params = preset.get("params", {})

    names = PRESET_NAMES.get(name, PRESET_NAMES["Init"]).split()

    pinch = float(params.get("pinch", 0.34))
    bif = float(params.get("bifurcate", 0.18))
    torus = float(params.get("torus", 0.12))
    press = float(params.get("jawariPress", 0.32))
    curve = float(params.get("jawariCurve", 0.42))
    recoil = float(params.get("jawariRecoil", 0.30))
    jhz = float(params.get("jawariHz", 680.0))
    jmix = float(params.get("jawariMix", 1.0))
    tone_cut = float(params.get("toneCutoff", 8200.0))
    tone_model = str(params.get("toneModel", "LP 24"))
    chorus_mix = float(params.get("chorusMix", 0.16))
    echo_mix = float(params.get("echoMix", 0.18))
    amp_dec = float(params.get("ampDecay", 640.0))
    amp_rel = float(params.get("ampRelease", 380.0))
    amp_atk = float(params.get("ampAttack", 6.0))
    voice_mode = str(params.get("voiceMode", "Poly"))

    routes: list[Route] = []

    def add(m: int, dest: str, amt: float) -> None:
        a = max(-1.0, min(1.0, round(amt, 3)))
        if abs(a) >= 0.005:
            routes.append({"source": f"Macro {m}", "dest": dest, "amount": a})

    # Macro 1: Primary 4D Limit-Cycle Pinch / Formant Constriction
    if pinch > 0.60:
        add(1, "pinch", -0.68)
        add(1, "toneCutoff", -0.46 if tone_cut > 2200.0 else 0.44)
        add(1, "outputGain", -0.06 if tone_cut > 2200.0 else -0.14)
    else:
        add(1, "pinch", min(0.72, max(0.40, (0.96 - pinch) / 0.90)))
        if tone_model != "Bypass":
            add(1, "toneCutoff", 0.34 if tone_cut < 4500.0 else -0.34)
        add(1, "outputGain", -0.14 if tone_cut < 4500.0 else -0.08)

    # Macro 2: Real Z2 Mathieu Period-Doubling Bifurcate Sub-Harmonic Fracture
    if bif > 0.54:
        add(2, "bifurcate", -min(0.78, bif / 0.90))
        add(2, "pinch", 0.30 if pinch < 0.60 else -0.30)
        add(2, "outputGain", -0.14)
    else:
        add(2, "bifurcate", min(0.78, max(0.44, (0.96 - bif) / 0.90)))
        add(2, "outputGain", -0.15)

    # Macro 3: 2-Torus Quasiperiodic Drift & Unison Detune Motion
    if torus > 0.54:
        add(3, "torus", -min(0.76, torus / 0.90))
        add(3, "unisonDetune", 0.44)
        add(3, "outputGain", -0.14)
    else:
        add(3, "torus", min(0.78, max(0.46, (0.96 - torus) / 0.90)))
        add(3, "unisonDetune", 0.34)
        add(3, "outputGain", -0.14)

    # Macro 4: Neural Jawari Curved-Bridge Contact Pressure (always presses deeper into the bridge)
    add(4, "jawariPress", min(0.82, max(0.36, (1.0 - press) / 0.90)))
    add(4, "jawariDrive", min(0.76, max(0.36, (1.0 - float(params.get("jawariDrive", 0.35))) / 0.85)))
    if press >= 0.48:
        add(4, "jawariSpan", 0.54 if float(params.get("jawariSpan", 0.46)) < 0.55 else -0.52)
        if recoil <= 0.70:
            add(4, "jawariHz", -0.44 if jhz >= 600.0 else 0.44)
        else:
            add(4, "jawariRecoil", -0.48)
            add(4, "jawariHz", 0.36)
        add(4, "jawariTilt", 0.48 if float(params.get("jawariTilt", 0.20)) < 0.35 else -0.48)
    if jmix < 0.6:
        add(4, "jawariMix", 0.52)
    add(4, "outputGain", -0.34 if recoil > 0.70 else (-0.24 if press >= 0.48 else -0.18))

    # Macro 5: Jawari Curved Slope & Compliance Contour (keep contact active so curve sweeps across both halves)
    if curve > 0.58:
        add(5, "jawariCurve", -min(0.78, curve / 0.90))
        add(5, "jawariYield", 0.56 if float(params.get("jawariYield", 0.32)) < 0.55 else -0.56)
        add(5, "jawariSpan", -0.52)
        if recoil <= 0.70:
            add(5, "jawariHz", -0.44 if jhz >= 600.0 else 0.44)
        else:
            add(5, "jawariRecoil", -0.44)
        add(5, "jawariTilt", 0.48 if float(params.get("jawariTilt", 0.20)) < 0.30 else -0.54)
        add(5, "outputGain", -0.36 if recoil > 0.70 else -0.24)
    else:
        add(5, "jawariCurve", min(0.78, max(0.48, (0.96 - curve) / 0.90)))
        add(5, "jawariYield", -0.54 if float(params.get("jawariYield", 0.32)) > 0.45 else 0.58)
        add(5, "jawariSpan", 0.48)
        if press < 0.52:
            add(5, "jawariPress", min(0.42, (0.90 - press) / 0.90))
        add(5, "jawariTilt", 0.48 if float(params.get("jawariTilt", 0.20)) < 0.30 else -0.54)
        add(5, "outputGain", -0.18)

    # Macro 6: 3-Mode Bouncing Bridge Recoil Q & Resonance Pitch
    if recoil > 0.58:
        add(6, "jawariRecoil", -min(0.78, recoil / 0.90))
    else:
        add(6, "jawariRecoil", min(0.78, max(0.46, (0.96 - recoil) / 0.90)))
    # Sweep bridge recoil frequency into the active voice harmonics (down when high, up when low).
    add(6, "jawariHz", -0.62 if jhz >= 520.0 else 0.62)
    if press < 0.50:
        add(6, "jawariPress", min(0.40, (0.88 - press) / 0.90))
    else:
        add(6, "jawariYield", -0.48 if float(params.get("jawariYield", 0.32)) > 0.35 else 0.54)
    add(6, "jawariTilt", 0.44 if float(params.get("jawariTilt", 0.20)) < 0.25 else -0.48)
    add(6, "outputGain", -0.20)

    # Macro 7: Category-Tailored Tone / Envelope / Glide Gesture
    if cat == "Plucks":
        add(7, "ampDecay", 0.60 if amp_dec < 900.0 else -0.50)
        add(7, "brgDecay", 0.62 if float(params.get("brgDecay", 480.0)) < 900.0 else -0.50)
        add(7, "ampSustain", 0.34)
        add(7, "outputGain", -0.10)
    elif cat == "Pads" and amp_atk >= 180.0:
        add(7, "ampAttack", -0.56)
        add(7, "toneCutoff", 0.38 if tone_cut < 4500.0 else -0.46)
        add(7, "outputGain", -0.14)
    elif cat == "Leads" and voice_mode != "Poly":
        add(7, "glideMs", 0.65)
        add(7, "toneCutoff", -0.48 if tone_cut > 3000.0 else 0.42)
        add(7, "outputGain", -0.10 if tone_cut > 3000.0 else -0.18)
    elif cat == "Bass" and tone_cut < 1200.0:
        add(7, "toneCutoff", 0.62)
        add(7, "toneRes", 0.36)
        add(7, "pinch", 0.36)
        add(7, "outputGain", -0.18)
    elif tone_model in ("BP 12", "HP 12"):
        add(7, "toneCutoff", -0.42 if tone_cut > 1200.0 else 0.46)
        add(7, "toneRes", 0.32)
        add(7, "outputGain", -0.04)
    elif tone_model == "Bypass" or tone_cut >= 3400.0:
        add(7, "toneCutoff", -0.68)
        add(7, "toneRes", 0.36)
        add(7, "outputGain", -0.16)
    else:
        add(7, "toneCutoff", 0.46)
        add(7, "toneRes", 0.28)
        if amp_rel < 600.0 and cat in ("Keys", "Chords"):
            add(7, "ampRelease", 0.46)
        add(7, "outputGain", -0.22)

    # Macro 8: Stereo Space (Three-Phase Ensemble + Hadamard Crystal Echo + Bridge Tilt)
    if echo_mix >= 0.30 and chorus_mix >= 0.30:
        # Already lush/wet pads & textures: push even deeper or dry out cleanly in unison.
        if echo_mix >= 0.38:
            add(8, "echoMix", -min(0.65, echo_mix / 0.90))
            add(8, "chorusMix", -min(0.62, chorus_mix / 0.90))
            add(8, "echoFeedback", -0.45)
            add(8, "jawariTilt", -0.52)
            add(8, "outputGain", -0.06)
        else:
            add(8, "echoMix", min(0.62, (0.94 - echo_mix) / 0.90))
            add(8, "chorusMix", min(0.58, (0.92 - chorus_mix) / 0.90))
            add(8, "echoFeedback", 0.44)
            add(8, "echoDiffusion", 0.36)
            add(8, "jawariTilt", 0.48)
            add(8, "outputGain", -0.10)
    elif cat == "Bass":
        add(8, "chorusMix", 0.66)
        add(8, "jawariTilt", 0.56)
        add(8, "echoMix", 0.34)
        add(8, "outputGain", -0.10)
    else:
        add(8, "echoMix", 0.64 if echo_mix < 0.34 else -min(0.56, echo_mix / 0.90))
        add(8, "chorusMix", 0.58 if echo_mix < 0.34 else -min(0.50, chorus_mix / 0.90))
        add(8, "echoFeedback", 0.34 if echo_mix < 0.34 else -0.36)
        add(8, "jawariTilt", 0.36 if echo_mix < 0.34 else -0.40)
        add(8, "outputGain", -0.10)

    return names, routes + own_routes(preset)


def rewritten(_, preset: dict) -> dict:
    names, matrix = build_macro_routes(preset)
    rest(preset["params"])
    return set_macros(preset, names, matrix)


if __name__ == "__main__":
    sys.exit(main(PRESETS, rewritten, slots=48, free=4, ascii=True, exact=True, default=None))
