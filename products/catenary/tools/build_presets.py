#!/usr/bin/env python3
"""Generate Catenary's 74 curated factory presets and programs.txt, then apply assign_macros.py.

Every preset showcases Catenary's physical-modeling, VPM, and formant-exciter architecture:
tri-layer Exciter A + VPM Exciter B + Clean Sub Anchor, 6 phase-compensated Dispersive Waveguide models,
8 16-mode 2D Modal Body materials (Series/Parallel/Coupled/Split), 3-band Formant Skirt Cavity,
8 nonlinear sculpt filters, 1-gesture Morph, 4-lane Free EG Gesture Looper, and Glide Diffusion Chamber.
"""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PRESETS_DIR = ROOT / "presets"

BASE = {
    "macro1": 0.0, "macro2": 0.0, "macro3": 0.0, "macro4": 0.0,
    "macro5": 0.0, "macro6": 0.0, "macro7": 0.0, "macro8": 0.0,
    "excModel": "Mallet",
    "excForce": 0.72,
    "excPos": 0.28,
    "excHardness": 0.58,
    "excNoiseAmt": 0.24,
    "excNoiseFreq": 3200.0,
    "excNoiseSkirt": 0.45,
    "excLevel": 0.85,
    "vpmMode": "VPM Fold",
    "vpmRatio": 12.0,
    "vpmIndex": 0.30,
    "vpmFeedback": 0.16,
    "vpmShape": 0.22,
    "vpmToRes": 0.65,
    "vpmDirect": 0.22,
    "subLevel": 0.0,
    "wgModel": "Pluck String",
    "wgDecay": 2400.0,
    "wgDamp": 0.34,
    "wgDispersion": 0.22,
    "wgNonlin": 0.24,
    "wgCoupling": 0.0,
    "wgLevel": 0.82,
    "resRouting": "Series",
    "bodyMaterial": "Glass Plate",
    "bodyMorph": 0.25,
    "bodyInharm": 0.0,
    "bodyDecay": 1600.0,
    "bodyTilt": 0.10,
    "bodyTune": 0.0,
    "bodyLevel": 0.58,
    "morph": 0.0,
    "formantMix": 0.28,
    "formantVowel": 0.35,
    "formantShift": 0.0,
    "formantSkirt": 0.48,
    "filtModel": "Warm LP 24",
    "filtCutoff": 8500.0,
    "filtRes": 0.20,
    "filtDrive": 0.16,
    "ampAttack": 3.0,
    "ampDecay": 850.0,
    "ampSustain": 0.78,
    "ampRelease": 420.0,
    "modEnvAttack": 6.0,
    "modEnvDecay": 460.0,
    "modEnvSustain": 0.20,
    "filtEnvAmt": 0.18,
    "roomMix": 0.20,
    "tankMix": 0.18,
    "tankSize": 0.52,
    "tankDecay": 0.54,
    "tankGlide": 0.0,
    "stereoWidth": 1.15,
    "motion": 1.0,
    "outputGain": 0.0,
    "voiceMode": "Poly",
    "glideMode": "Legato",
    "glideMs": 14.0,
    "bendRange": "\u00b12 st",
    "octave": 0.0,
    "unisonVoices": "1",
    "unisonDetune": 0.18,
    "excBurstMs": 14.0,
    "excNoiseKeyTrk": 0.55,
    "vpmRatioLock": True,
    "vpmFine": 0.0,
    "subOctave": "-1 Oct",
    "subWarmth": 0.20,
    "filtKeyTrack": 0.50,
    "modEnvRelease": 360.0,
    "velToExc": 0.70,
    "velToAmp": 0.60,
    "tankDamp": 0.38,
    "tankSpin": 0.32,
    "morphDepth": 0.65,
    "freeEgMode": "Off",
    "freeEgLength": "2 Bars",
    "freeEgRate": 1.0,
    "limit": True,
    "ceiling": -0.5,
    "mod1Speed": 1.0, "mod2Speed": 1.0, "mod3Speed": 1.0, "mod4Speed": 1.0,
    "mod1On": True, "mod1Rate": "1 bar", "mod1Phase": 0.0, "mod1Depth": 1.0, "mod1Shape": "Sine",
    "mod1Follow": "Own", "mod1Ratio": "\u00d71", "mod1Mode": "Sync", "mod1Hz": 1.2, "mod1Sustain": 0.5,
    "mod1Loop": False, "mod1Feel": "Straight", "mod1Swing": 0.5,
    "mod2On": False, "mod2Rate": "2 bars", "mod2Phase": 0.0, "mod2Depth": 1.0, "mod2Shape": "Triangle",
    "mod2Follow": "Own", "mod2Ratio": "\u00d71", "mod2Mode": "Sync", "mod2Hz": 0.6, "mod2Sustain": 0.5,
    "mod2Loop": False, "mod2Feel": "Straight", "mod2Swing": 0.5,
    "mod3On": False, "mod3Rate": "1/2", "mod3Phase": 0.0, "mod3Depth": 1.0, "mod3Shape": "Drift",
    "mod3Follow": "Own", "mod3Ratio": "\u00d71", "mod3Mode": "Free", "mod3Hz": 0.4, "mod3Sustain": 0.5,
    "mod3Loop": False, "mod3Feel": "Straight", "mod3Swing": 0.5,
    "mod4On": False, "mod4Rate": "1/4", "mod4Phase": 0.0, "mod4Depth": 1.0, "mod4Shape": "Steps",
    "mod4Follow": "Own", "mod4Ratio": "\u00d71", "mod4Mode": "Sync", "mod4Hz": 2.0, "mod4Sustain": 0.5,
    "mod4Loop": False, "mod4Feel": "Straight", "mod4Swing": 0.5,
}

DEFAULT_CURVES = {
    "lane1Curve": [[0.0, 1.0, 0.0, "smooth"], [0.5, -1.0, 0.0, "smooth"]],
    "lane2Curve": [[0.0, 1.0, 0.0, "smooth"], [0.5, -1.0, 0.0, "smooth"]],
    "lane3Curve": [[0.0, 1.0, 0.0, "smooth"], [0.5, -1.0, 0.0, "smooth"]],
    "lane4Curve": [[0.0, 1.0, 0.0, "smooth"], [0.5, -1.0, 0.0, "smooth"]],
}

DEFAULT_FREE = {
    "free1": [[0.0, -0.45, 0.0, "smooth"], [0.42, 0.65, 0.0, "smooth"], [0.82, -0.25, 0.0, "smooth"]],
    "free2": [[0.0, 0.85, -0.3, "smooth"], [0.28, -0.2, 0.2, "smooth"], [0.72, 0.35, 0.0, "smooth"]],
    "free3": [[0.0, -0.6, 0.0, "smooth"], [0.55, 0.8, 0.0, "smooth"], [0.9, 0.15, 0.0, "smooth"]],
    "free4": [[0.0, -0.5, 0.0, "smooth"], [0.3, 0.5, 0.0, "smooth"], [0.65, -0.35, 0.0, "smooth"], [0.92, 0.4, 0.0, "smooth"]],
}

RHYTHMIC_FREE = {
    "free1": [[0.0, -0.8, 0.0, "line"], [0.25, 0.75, 0.0, "hold"], [0.5, -0.4, 0.0, "smooth"], [0.75, 0.9, 0.0, "line"]],
    "free2": [[0.0, 0.9, 0.0, "smooth"], [0.18, -0.5, 0.0, "line"], [0.5, 0.65, 0.0, "smooth"], [0.8, -0.3, 0.0, "line"]],
    "free3": [[0.0, -0.7, 0.0, "smooth"], [0.38, 0.85, 0.0, "smooth"], [0.7, -0.2, 0.0, "smooth"], [0.92, 0.55, 0.0, "smooth"]],
    "free4": [[0.0, 0.6, 0.0, "hold"], [0.33, -0.7, 0.0, "smooth"], [0.66, 0.8, 0.0, "hold"], [0.9, -0.3, 0.0, "line"]],
}

SWELL_FREE = {
    "free1": [[0.0, -0.65, 0.0, "smooth"], [0.52, 0.78, 0.0, "smooth"], [0.95, -0.4, 0.0, "smooth"]],
    "free2": [[0.0, -0.4, 0.0, "smooth"], [0.45, 0.85, 0.0, "smooth"], [0.88, 0.1, 0.0, "smooth"]],
    "free3": [[0.0, -0.85, 0.0, "smooth"], [0.6, 0.9, 0.0, "smooth"], [0.96, -0.2, 0.0, "smooth"]],
    "free4": [[0.0, -0.5, 0.0, "smooth"], [0.35, 0.6, 0.0, "smooth"], [0.75, -0.45, 0.0, "smooth"]],
}


def pluck_seq(steps: list[float], tension: float = -0.62, floor: float = -0.95) -> list[list]:
    """Build a <=64-point periodic rhythmic pluck envelope from step accents (0.0=rest, 0.2..1.0=hit)."""
    n = len(steps)
    pts: list[list] = []
    in_rest = False
    for i, acc in enumerate(steps):
        x0 = round(i / n, 5)
        if acc <= 0.0:
            if not in_rest or i == 0:
                pts.append([x0, round(floor, 3), 0.0, "hold"])
                in_rest = True
        else:
            peak = round(max(-1.0, min(1.0, floor + (1.0 - floor) * acc)), 3)
            x1 = round(min(0.999, (i + 0.86) / n), 5)
            pts.append([x0, peak, round(tension, 3), "line"])
            if x1 > x0 + 1e-4:
                pts.append([x1, round(floor, 3), 0.0, "hold"])
            in_rest = True
    if not pts:
        return [[0.0, floor, 0.0, "hold"]]
    return pts[:64]


def pitch_seq(semitones: list[float], max_semi: float = 12.0) -> list[list]:
    """Build an exact quantized hold-step melodic sequence (y = st / max_semi)."""
    n = len(semitones)
    pts: list[list] = []
    for i, st in enumerate(semitones):
        x = round(i / n, 5)
        y = round(max(-1.0, min(1.0, st / max_semi)), 4)
        pts.append([x, y, 0.0, "hold"])
    return pts[:64]


def smooth_arc(vals: list[float], seg: str = "smooth") -> list[list]:
    """Build a multi-bar evolving timbre/vowel/morph/dub-throw curve."""
    n = len(vals)
    return [[round(i / n, 5), round(max(-1.0, min(1.0, v)), 4), 0.0, seg] for i, v in enumerate(vals)][:64]


def make_curves(l1=None, l2=None, l3=None, l4=None) -> dict:
    return {
        "lane1Curve": l1 if l1 is not None else DEFAULT_CURVES["lane1Curve"],
        "lane2Curve": l2 if l2 is not None else DEFAULT_CURVES["lane2Curve"],
        "lane3Curve": l3 if l3 is not None else DEFAULT_CURVES["lane3Curve"],
        "lane4Curve": l4 if l4 is not None else DEFAULT_CURVES["lane4Curve"],
    }


def make_free(f1=None, f2=None, f3=None, f4=None) -> dict:
    return {
        "free1": f1 if f1 is not None else DEFAULT_FREE["free1"],
        "free2": f2 if f2 is not None else DEFAULT_FREE["free2"],
        "free3": f3 if f3 is not None else DEFAULT_FREE["free3"],
        "free4": f4 if f4 is not None else DEFAULT_FREE["free4"],
    }


def r(src: str, dst: str, amt: float, via: str | None = None) -> dict:
    item = {"source": src, "dest": dst, "amount": round(amt, 4)}
    if via:
        item["via"] = via
    return item


def p(filename: str, name: str, category: str, overrides: dict, extra_routes: list[dict] | None = None,
      free_curves: dict | None = None, curves: dict | None = None) -> dict:
    params = dict(BASE)
    params.update(overrides)
    return {
        "filename": filename,
        "schemaVersion": 1,
        "product": "catenary",
        "name": name,
        "category": category,
        "params": params,
        "extra_routes": extra_routes or [],
        "curves": curves or DEFAULT_CURVES,
        "freeCurves": free_curves or DEFAULT_FREE,
    }


PRESETS = [
    # ---- 00: Init ----
    p("00-init.json", "Init", "Init", {}, [
        r("Velocity", "excHardness", 0.28),
        r("Wheel", "morph", 0.65),
        r("Pressure", "formantVowel", 0.35),
        r("Mod 1", "excPos", 0.14, via="Wheel"),
    ]),

    # ---- 01..10: Hypnotic & Minimal Techno ----
    p("01-berlin-pipe-stab.json", "Berlin Pipe Stab", "Techno", {
        "excModel": "Mallet", "excForce": 0.82, "excPos": 0.22, "excHardness": 0.64, "excNoiseAmt": 0.30,
        "excNoiseFreq": 2400.0, "excNoiseSkirt": 0.62, "vpmMode": "VPM Fold", "vpmRatio": 7.0, "vpmIndex": 0.38,
        "vpmShape": 0.30, "vpmToRes": 0.72, "vpmDirect": 0.16, "wgModel": "Open Bore", "wgDecay": 780.0,
        "wgDamp": 0.44, "wgDispersion": 0.28, "wgNonlin": 0.34, "resRouting": "Series",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.32, "bodyDecay": 480.0, "bodyLevel": 0.66,
        "formantMix": 0.42, "formantVowel": 0.46, "formantSkirt": 0.58, "filtModel": "Warm LP 24",
        "filtCutoff": 2400.0, "filtRes": 0.36, "filtDrive": 0.28, "filtEnvAmt": 0.44,
        "ampAttack": 1.5, "ampDecay": 340.0, "ampSustain": 0.12, "ampRelease": 260.0,
        "modEnvDecay": 220.0, "modEnvSustain": 0.0, "roomMix": 0.28, "tankMix": 0.34, "tankSize": 0.64,
        "tankDecay": 0.68, "tankDamp": 0.46, "stereoWidth": 1.32, "mod1Rate": "1/2",
    }, [
        r("Velocity", "filtCutoff", 0.36),
        r("Velocity", "excHardness", 0.34),
        r("Mod 1", "formantVowel", 0.32),
        r("Wheel", "morph", 0.78),
        r("Mod 1", "excPos", 0.24, via="Velocity"),
    ]),

    p("02-rubber-tube-hook.json", "Rubber Tube Hook", "Techno", {
        "excModel": "Click", "excForce": 0.86, "excPos": 0.34, "excHardness": 0.52, "excNoiseAmt": 0.18,
        "excBurstMs": 8.0, "vpmMode": "Feedback Osc", "vpmRatio": 0.0, "vpmIndex": 0.34, "vpmFeedback": 0.28,
        "vpmToRes": 0.58, "vpmDirect": 0.20, "subLevel": 0.24, "wgModel": "Open Bore", "wgDecay": 520.0,
        "wgDamp": 0.52, "wgDispersion": 0.18, "wgNonlin": 0.38, "resRouting": "Coupled", "wgCoupling": 0.42,
        "bodyMaterial": "Stretched Latex", "bodyMorph": 0.22, "bodyInharm": 0.18, "bodyDecay": 420.0, "bodyLevel": 0.74,
        "formantMix": 0.34, "formantVowel": 0.55, "formantSkirt": 0.52, "filtModel": "Warm LP 24",
        "filtCutoff": 1850.0, "filtRes": 0.42, "filtDrive": 0.24, "filtEnvAmt": 0.52,
        "ampAttack": 1.0, "ampDecay": 280.0, "ampSustain": 0.16, "ampRelease": 180.0, "modEnvDecay": 180.0,
        "roomMix": 0.22, "tankMix": 0.16, "tankDecay": 0.48, "freeEgMode": "Loop", "freeEgLength": "1 Bar",
    }, [
        r("Free 1", "excPos", 0.38),
        r("Free 2", "filtCutoff", 0.26),
        r("Velocity", "bodyInharm", 0.22),
        r("Wheel", "wgCoupling", 0.55),
        r("Mod Env", "formantShift", 0.28, via="Velocity"),
    ], RHYTHMIC_FREE),

    p("03-chrome-modular-pluck.json", "Chrome Modular Pluck", "Techno", {
        "excModel": "Pick", "excForce": 0.80, "excPos": 0.16, "excHardness": 0.82, "excNoiseAmt": 0.22,
        "excNoiseFreq": 6200.0, "excNoiseSkirt": 0.74, "vpmMode": "VPM Fold", "vpmRatio": 19.0, "vpmIndex": 0.52,
        "vpmShape": 0.58, "vpmToRes": 0.74, "vpmDirect": 0.24, "wgModel": "Metal Tube", "wgDecay": 920.0,
        "wgDamp": 0.26, "wgDispersion": 0.48, "wgNonlin": 0.36, "resRouting": "Split",
        "bodyMaterial": "Steel Sheet", "bodyMorph": 0.18, "bodyInharm": 0.24, "bodyDecay": 640.0, "bodyTilt": 0.28,
        "bodyLevel": 0.68, "formantMix": 0.36, "formantVowel": 0.82, "formantSkirt": 0.64,
        "filtModel": "Clean LP 24", "filtCutoff": 4200.0, "filtRes": 0.30, "filtDrive": 0.22, "filtEnvAmt": 0.48,
        "ampAttack": 0.8, "ampDecay": 360.0, "ampSustain": 0.08, "ampRelease": 280.0, "modEnvDecay": 190.0,
        "roomMix": 0.26, "tankMix": 0.24, "tankSize": 0.44, "tankDecay": 0.56, "stereoWidth": 1.38,
        "mod1Rate": "1/4", "mod1Feel": "Dotted", "mod1Shape": "Steps",
    }, [
        r("Mod 1", "vpmIndex", 0.30),
        r("Velocity", "excPos", -0.25),
        r("Key", "wgDamp", -0.22),
        r("Mod 1", "formantShift", 0.22, via="Wheel"),
        r("Pressure", "wgDispersion", 0.45),
    ]),

    p("04-acid-lip-sequence.json", "Acid Lip Sequence", "Techno", {
        "excModel": "Breath", "excForce": 0.84, "excPos": 0.24, "excHardness": 0.70, "excNoiseAmt": 0.16,
        "vpmMode": "Feedback Osc", "vpmRatio": 12.0, "vpmIndex": 0.44, "vpmFeedback": 0.42, "vpmShape": 0.46,
        "vpmToRes": 0.76, "vpmDirect": 0.32, "subLevel": 0.36, "wgModel": "Brass Lip", "wgDecay": 950.0,
        "wgDamp": 0.38, "wgDispersion": 0.26, "wgNonlin": 0.58, "resRouting": "Parallel",
        "bodyMaterial": "Stretched Latex", "bodyMorph": 0.40, "bodyDecay": 380.0, "bodyLevel": 0.42,
        "formantMix": 0.24, "formantVowel": 0.22, "formantSkirt": 0.62, "filtModel": "Scream LP 18",
        "filtCutoff": 720.0, "filtRes": 0.62, "filtDrive": 0.44, "filtEnvAmt": 0.66, "filtKeyTrack": 0.62,
        "ampAttack": 1.5, "ampDecay": 360.0, "ampSustain": 0.35, "ampRelease": 160.0, "modEnvDecay": 210.0,
        "voiceMode": "Legato", "glideMs": 32.0, "roomMix": 0.14, "tankMix": 0.12, "tankDecay": 0.42,
        "outputGain": -1.5,
    }, [
        r("Velocity", "filtCutoff", 0.42),
        r("Mod Env", "wgNonlin", 0.34, via="Velocity"),
        r("Wheel", "filtRes", 0.32),
        r("Mod 1", "filtCutoff", 0.24, via="Wheel"),
        r("Pressure", "vpmFeedback", 0.45),
    ]),

    p("05-warehouse-dub-cavity.json", "Warehouse Dub Cavity", "Techno", {
        "excModel": "Mallet", "excForce": 0.76, "excPos": 0.36, "excHardness": 0.48, "excNoiseAmt": 0.34,
        "excNoiseFreq": 1800.0, "excNoiseSkirt": 0.54, "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.28,
        "vpmToRes": 0.62, "vpmDirect": 0.24, "wgModel": "Pluck String", "wgDecay": 1400.0, "wgDamp": 0.48,
        "wgDispersion": 0.24, "wgNonlin": 0.32, "wgCoupling": 0.54, "resRouting": "Coupled",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.42, "bodyDecay": 1100.0, "bodyLevel": 0.72,
        "formantMix": 0.48, "formantVowel": 0.64, "formantShift": -4.0, "formantSkirt": 0.56,
        "filtModel": "Warm LP 24", "filtCutoff": 1450.0, "filtRes": 0.34, "filtDrive": 0.26, "filtEnvAmt": 0.42,
        "ampAttack": 2.5, "ampDecay": 480.0, "ampSustain": 0.22, "ampRelease": 540.0,
        "roomMix": 0.34, "tankMix": 0.48, "tankSize": 0.76, "tankDecay": 0.76, "tankGlide": 7.0,
        "tankDamp": 0.52, "stereoWidth": 1.48, "mod1Rate": "2 bars", "mod2On": True, "mod2Rate": "1/2",
    }, [
        r("Mod 1", "formantVowel", 0.38),
        r("Mod 2", "filtCutoff", 0.26, via="Wheel"),
        r("Velocity", "excForce", 0.30),
        r("Pressure", "tankMix", 0.32),
        r("Slide", "formantShift", 0.35),
    ]),

    p("06-polyrhythm-free-eg.json", "Polyrhythm Free EG", "Techno", {
        "excModel": "Click", "excForce": 0.84, "excPos": 0.30, "excHardness": 0.74, "excNoiseAmt": 0.26,
        "excNoiseFreq": 4600.0, "vpmMode": "Ring Sync", "vpmRatio": 14.0, "vpmIndex": 0.42, "vpmShape": 0.38,
        "vpmToRes": 0.68, "vpmDirect": 0.22, "wgModel": "Metal Tube", "wgDecay": 1350.0, "wgDamp": 0.32,
        "wgDispersion": 0.38, "wgNonlin": 0.30, "resRouting": "Coupled", "wgCoupling": -0.45,
        "bodyMaterial": "Chladni Plate", "bodyMorph": 0.34, "bodyInharm": 0.14, "bodyDecay": 950.0, "bodyLevel": 0.70,
        "formantMix": 0.42, "formantVowel": 0.48, "formantSkirt": 0.64, "filtModel": "Morph 12",
        "filtCutoff": 3200.0, "filtRes": 0.34, "filtDrive": 0.24, "filtEnvAmt": 0.36,
        "ampAttack": 1.5, "ampDecay": 620.0, "ampSustain": 0.52, "ampRelease": 340.0,
        "roomMix": 0.24, "tankMix": 0.26, "tankSize": 0.58, "tankDecay": 0.60, "stereoWidth": 1.42,
        "freeEgMode": "Ping-Pong", "freeEgLength": "3/2 Bar", "freeEgRate": 1.0,
    }, [
        r("Free 1", "excPos", 0.48),
        r("Free 2", "vpmIndex", 0.42),
        r("Free 3", "morph", 0.56),
        r("Free 4", "formantVowel", 0.45),
        r("Velocity", "filtCutoff", 0.34),
    ], RHYTHMIC_FREE),

    p("07-hollow-sub-knock.json", "Hollow Sub Knock", "Techno", {
        "excModel": "Mallet", "excForce": 0.88, "excPos": 0.44, "excHardness": 0.42, "excNoiseAmt": 0.14,
        "excBurstMs": 10.0, "vpmMode": "VPM Fold", "vpmRatio": 0.0, "vpmIndex": 0.22, "vpmToRes": 0.48,
        "vpmDirect": 0.12, "subLevel": 0.54, "subWarmth": 0.32, "wgModel": "Open Bore", "wgDecay": 480.0,
        "wgDamp": 0.56, "wgDispersion": 0.12, "wgNonlin": 0.28, "resRouting": "Parallel",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.16, "bodyDecay": 340.0, "bodyTilt": -0.25, "bodyLevel": 0.68,
        "formantMix": 0.30, "formantVowel": 0.94, "formantShift": -6.0, "formantSkirt": 0.44,
        "filtModel": "Warm LP 24", "filtCutoff": 1150.0, "filtRes": 0.28, "filtDrive": 0.26, "filtEnvAmt": 0.46,
        "ampAttack": 1.0, "ampDecay": 320.0, "ampSustain": 0.14, "ampRelease": 180.0, "modEnvDecay": 160.0,
        "voiceMode": "Mono", "roomMix": 0.18, "tankMix": 0.10, "tankDecay": 0.40, "outputGain": -1.0,
    }, [
        r("Velocity", "filtCutoff", 0.40),
        r("Velocity", "excHardness", 0.36),
        r("Mod Env", "excPos", -0.24),
        r("Wheel", "wgNonlin", 0.48),
    ]),

    p("08-steel-tension-arp.json", "Steel Tension Arp", "Techno", {
        "excModel": "Pick", "excForce": 0.78, "excPos": 0.14, "excHardness": 0.78, "excNoiseAmt": 0.20,
        "vpmMode": "Cross Phase", "vpmRatio": 19.0, "vpmIndex": 0.36, "vpmShape": 0.40, "vpmToRes": 0.68,
        "vpmDirect": 0.20, "wgModel": "Pluck String", "wgDecay": 1100.0, "wgDamp": 0.24, "wgDispersion": 0.62,
        "wgNonlin": 0.34, "resRouting": "Series", "bodyMaterial": "Steel Sheet", "bodyMorph": 0.26,
        "bodyInharm": 0.16, "bodyDecay": 720.0, "bodyLevel": 0.56, "formantMix": 0.26, "formantVowel": 0.78,
        "formantSkirt": 0.52, "filtModel": "Clean LP 24", "filtCutoff": 4800.0, "filtRes": 0.28,
        "filtDrive": 0.20, "filtEnvAmt": 0.42, "ampAttack": 0.8, "ampDecay": 380.0, "ampSustain": 0.18,
        "ampRelease": 260.0, "roomMix": 0.24, "tankMix": 0.22, "tankSize": 0.48, "tankDecay": 0.54,
        "stereoWidth": 1.35, "unisonVoices": "2", "unisonDetune": 0.16,
    }, [
        r("Velocity", "wgDispersion", 0.28),
        r("Key", "filtCutoff", 0.24),
        r("Mod 1", "excPos", 0.26),
        r("Wheel", "morph", 0.72),
    ]),

    p("09-concrete-chord-pulse.json", "Concrete Chord Pulse", "Techno", {
        "excModel": "Scrape", "excForce": 0.74, "excPos": 0.38, "excHardness": 0.60, "excNoiseAmt": 0.46,
        "excNoiseFreq": 2800.0, "excNoiseSkirt": 0.66, "vpmMode": "VPM Fold", "vpmRatio": 7.0, "vpmIndex": 0.34,
        "vpmToRes": 0.60, "vpmDirect": 0.18, "wgModel": "Metal Tube", "wgDecay": 1600.0, "wgDamp": 0.46,
        "wgDispersion": 0.34, "wgNonlin": 0.40, "resRouting": "Coupled", "wgCoupling": 0.48,
        "bodyMaterial": "Chladni Plate", "bodyMorph": 0.48, "bodyDecay": 1150.0, "bodyLevel": 0.74,
        "formantMix": 0.44, "formantVowel": 0.52, "formantSkirt": 0.62, "filtModel": "BP 24",
        "filtCutoff": 680.0, "filtRes": 0.30, "filtDrive": 0.32, "filtEnvAmt": 0.28,
        "ampAttack": 4.0, "ampDecay": 560.0, "ampSustain": 0.32, "ampRelease": 480.0,
        "roomMix": 0.34, "tankMix": 0.42, "tankSize": 0.72, "tankDecay": 0.72, "tankGlide": -5.0,
        "stereoWidth": 1.44, "mod1Rate": "1/2", "mod1Shape": "Ramp Down",
    }, [
        r("Mod 1", "filtCutoff", 0.36),
        r("Mod 1", "formantVowel", 0.30, via="Wheel"),
        r("Velocity", "excNoiseAmt", 0.32),
        r("Pressure", "wgCoupling", 0.46),
    ]),

    p("10-phase-reed-acid.json", "Phase Reed Acid", "Techno", {
        "excModel": "Breath", "excForce": 0.80, "excPos": 0.26, "excHardness": 0.68, "excNoiseAmt": 0.22,
        "vpmMode": "Ring Sync", "vpmRatio": 12.0, "vpmIndex": 0.48, "vpmFeedback": 0.32, "vpmShape": 0.48,
        "vpmToRes": 0.72, "vpmDirect": 0.34, "subLevel": 0.30, "wgModel": "Single Reed", "wgDecay": 1050.0,
        "wgDamp": 0.36, "wgDispersion": 0.22, "wgNonlin": 0.56, "resRouting": "Series",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.30, "bodyDecay": 460.0, "bodyLevel": 0.48,
        "formantMix": 0.36, "formantVowel": 0.28, "formantSkirt": 0.66, "filtModel": "Scream LP 18",
        "filtCutoff": 1100.0, "filtRes": 0.56, "filtDrive": 0.38, "filtEnvAmt": 0.58,
        "ampAttack": 2.0, "ampDecay": 390.0, "ampSustain": 0.42, "ampRelease": 190.0,
        "voiceMode": "Legato", "glideMs": 26.0, "roomMix": 0.16, "tankMix": 0.16, "tankDecay": 0.46,
        "outputGain": -1.5,
    }, [
        r("Velocity", "filtCutoff", 0.38),
        r("Mod Env", "vpmIndex", 0.34),
        r("Wheel", "formantVowel", 0.54),
        r("Mod 1", "wgNonlin", 0.28, via="Wheel"),
    ]),

    # ---- 11..20: Neuro, DnB & Halftime Bass ----
    p("11-sub-catenary-reese.json", "Sub Catenary Reese", "Bass", {
        "excModel": "Bow", "excForce": 0.82, "excPos": 0.26, "excHardness": 0.64, "excNoiseAmt": 0.18,
        "vpmMode": "VPM Fold", "vpmRatio": 0.0, "vpmIndex": 0.46, "vpmFeedback": 0.38, "vpmShape": 0.48,
        "vpmToRes": 0.78, "vpmDirect": 0.48, "subLevel": 0.62, "subOctave": "-1 Oct", "subWarmth": 0.28,
        "wgModel": "Bowed String", "wgDecay": 3200.0, "wgDamp": 0.32, "wgDispersion": 0.36, "wgNonlin": 0.58,
        "wgCoupling": 0.44, "resRouting": "Coupled", "bodyMaterial": "Steel Sheet", "bodyMorph": 0.28,
        "bodyInharm": -0.18, "bodyDecay": 900.0, "bodyLevel": 0.54, "formantMix": 0.42, "formantVowel": 0.42,
        "formantShift": -4.0, "formantSkirt": 0.58, "filtModel": "Warm LP 24", "filtCutoff": 1480.0,
        "filtRes": 0.38, "filtDrive": 0.48, "filtEnvAmt": 0.36, "ampAttack": 6.0, "ampDecay": 950.0,
        "ampSustain": 0.88, "ampRelease": 260.0, "voiceMode": "Legato", "glideMs": 42.0,
        "unisonVoices": "5", "unisonDetune": 0.36, "roomMix": 0.12, "tankMix": 0.08, "stereoWidth": 1.38,
        "mod1Rate": "2 bars", "mod2On": True, "mod2Rate": "1/2", "outputGain": -2.0,
    }, [
        r("Mod 1", "formantVowel", 0.42),
        r("Mod 2", "filtCutoff", 0.26, via="Wheel"),
        r("Velocity", "wgNonlin", 0.30),
        r("Pressure", "morph", 0.65),
        r("Slide", "vpmShape", 0.42),
    ]),

    p("12-bow-snarl-growl.json", "Bow Snarl Growl", "Bass", {
        "excModel": "Bow", "excForce": 0.90, "excPos": 0.18, "excHardness": 0.76, "excNoiseAmt": 0.28,
        "excNoiseFreq": 2600.0, "excNoiseSkirt": 0.72, "vpmMode": "Feedback Osc", "vpmRatio": 7.0,
        "vpmIndex": 0.56, "vpmFeedback": 0.48, "vpmShape": 0.52, "vpmToRes": 0.78, "vpmDirect": 0.42,
        "subLevel": 0.56, "subWarmth": 0.34, "wgModel": "Bowed String", "wgDecay": 2600.0, "wgDamp": 0.28,
        "wgDispersion": 0.32, "wgNonlin": 0.74, "resRouting": "Series", "bodyMaterial": "Stretched Latex",
        "bodyMorph": 0.38, "bodyDecay": 700.0, "bodyLevel": 0.52, "formantMix": 0.64, "formantVowel": 0.18,
        "formantShift": -2.0, "formantSkirt": 0.74, "filtModel": "Scream LP 18", "filtCutoff": 1800.0,
        "filtRes": 0.44, "filtDrive": 0.54, "filtEnvAmt": 0.46, "ampAttack": 8.0, "ampDecay": 820.0,
        "ampSustain": 0.84, "ampRelease": 220.0, "voiceMode": "Legato", "glideMs": 36.0,
        "unisonVoices": "3", "unisonDetune": 0.28, "roomMix": 0.12, "tankMix": 0.06, "mod1Rate": "1 bar",
        "outputGain": -2.5,
    }, [
        r("Mod 1", "formantVowel", 0.48),
        r("Mod Env", "formantShift", 0.36),
        r("Velocity", "excForce", 0.26),
        r("Wheel", "vpmIndex", 0.46),
        r("Pressure", "filtCutoff", 0.38),
    ]),

    p("13-talking-formant-bass.json", "Talking Formant Bass", "Bass", {
        "excModel": "Breath", "excForce": 0.84, "excPos": 0.30, "excHardness": 0.66, "excNoiseAmt": 0.26,
        "vpmMode": "VPM Fold", "vpmRatio": 0.0, "vpmIndex": 0.52, "vpmFeedback": 0.34, "vpmShape": 0.54,
        "vpmToRes": 0.74, "vpmDirect": 0.46, "subLevel": 0.58, "wgModel": "Brass Lip", "wgDecay": 2200.0,
        "wgDamp": 0.30, "wgDispersion": 0.24, "wgNonlin": 0.62, "resRouting": "Parallel",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.26, "bodyDecay": 650.0, "bodyLevel": 0.48,
        "formantMix": 0.82, "formantVowel": 0.12, "formantShift": -3.0, "formantSkirt": 0.82,
        "filtModel": "Warm LP 24", "filtCutoff": 3400.0, "filtRes": 0.32, "filtDrive": 0.42, "filtEnvAmt": 0.30,
        "ampAttack": 4.0, "ampDecay": 750.0, "ampSustain": 0.85, "ampRelease": 220.0, "voiceMode": "Mono",
        "glideMs": 28.0, "unisonVoices": "3", "unisonDetune": 0.24, "roomMix": 0.10, "tankMix": 0.08,
        "mod1Rate": "1/2", "mod1Shape": "Ramp Up", "freeEgMode": "Loop", "freeEgLength": "2 Bars",
        "outputGain": -2.0,
    }, [
        r("Mod 1", "formantVowel", 0.58),
        r("Free 4", "formantShift", 0.42),
        r("Velocity", "vpmShape", 0.34),
        r("Wheel", "morph", 0.74),
        r("Mod Env", "formantSkirt", 0.26, via="Velocity"),
    ], RHYTHMIC_FREE),

    p("14-dispersed-comb-reese.json", "Dispersed Comb Reese", "Bass", {
        "excModel": "Pick", "excForce": 0.82, "excPos": 0.15, "excHardness": 0.78, "excNoiseAmt": 0.20,
        "vpmMode": "Feedback Osc", "vpmRatio": 12.0, "vpmIndex": 0.48, "vpmFeedback": 0.54, "vpmShape": 0.44,
        "vpmToRes": 0.76, "vpmDirect": 0.44, "subLevel": 0.60, "wgModel": "Metal Tube", "wgDecay": 2800.0,
        "wgDamp": 0.26, "wgDispersion": 0.68, "wgNonlin": 0.54, "resRouting": "Coupled", "wgCoupling": -0.52,
        "bodyMaterial": "Steel Sheet", "bodyMorph": 0.44, "bodyInharm": 0.28, "bodyDecay": 840.0, "bodyLevel": 0.58,
        "formantMix": 0.36, "formantVowel": 0.84, "formantSkirt": 0.62, "filtModel": "Notch",
        "filtCutoff": 920.0, "filtRes": 0.58, "filtDrive": 0.48, "filtEnvAmt": 0.44,
        "ampAttack": 4.0, "ampDecay": 900.0, "ampSustain": 0.86, "ampRelease": 260.0, "voiceMode": "Legato",
        "glideMs": 38.0, "unisonVoices": "3", "unisonDetune": 0.34, "roomMix": 0.14, "tankMix": 0.10,
        "stereoWidth": 1.40, "mod1Rate": "2 bars", "outputGain": -2.5,
    }, [
        r("Mod 1", "filtCutoff", 0.56),
        r("Mod 1", "wgDispersion", 0.28),
        r("Wheel", "wgCoupling", 0.55),
        r("Pressure", "vpmFeedback", 0.42),
    ]),

    p("15-halftime-latex-weight.json", "Halftime Latex Weight", "Bass", {
        "excModel": "Click", "excForce": 0.90, "excPos": 0.42, "excHardness": 0.54, "excNoiseAmt": 0.16,
        "excBurstMs": 12.0, "vpmMode": "VPM Fold", "vpmRatio": 0.0, "vpmIndex": 0.36, "vpmShape": 0.38,
        "vpmToRes": 0.64, "vpmDirect": 0.26, "subLevel": 0.68, "subWarmth": 0.38, "wgModel": "Open Bore",
        "wgDecay": 1200.0, "wgDamp": 0.46, "wgDispersion": 0.20, "wgNonlin": 0.46, "resRouting": "Coupled",
        "wgCoupling": 0.38, "bodyMaterial": "Stretched Latex", "bodyMorph": 0.24, "bodyInharm": -0.22,
        "bodyDecay": 560.0, "bodyLevel": 0.66, "formantMix": 0.28, "formantVowel": 0.68, "formantShift": -6.0,
        "formantSkirt": 0.48, "filtModel": "Warm LP 24", "filtCutoff": 1180.0, "filtRes": 0.34,
        "filtDrive": 0.42, "filtEnvAmt": 0.50, "ampAttack": 1.5, "ampDecay": 520.0, "ampSustain": 0.54,
        "ampRelease": 240.0, "voiceMode": "Mono", "glideMs": 48.0, "roomMix": 0.14, "tankMix": 0.06,
        "outputGain": -2.0,
    }, [
        r("Velocity", "filtCutoff", 0.38),
        r("Mod Env", "bodyInharm", 0.34),
        r("Wheel", "morph", 0.68),
        r("Pressure", "filtDrive", 0.42),
    ]),

    p("16-neuro-wire-stinger.json", "Neuro Wire Stinger", "Bass", {
        "excModel": "Pick", "excForce": 0.88, "excPos": 0.12, "excHardness": 0.88, "excNoiseAmt": 0.26,
        "excNoiseFreq": 5200.0, "vpmMode": "Ring Sync", "vpmRatio": 19.0, "vpmIndex": 0.58, "vpmShape": 0.52,
        "vpmToRes": 0.78, "vpmDirect": 0.36, "subLevel": 0.48, "wgModel": "Metal Tube", "wgDecay": 1400.0,
        "wgDamp": 0.22, "wgDispersion": 0.56, "wgNonlin": 0.62, "resRouting": "Coupled", "wgCoupling": 0.64,
        "bodyMaterial": "Glass Plate", "bodyMorph": 0.38, "bodyInharm": 0.32, "bodyDecay": 720.0, "bodyLevel": 0.64,
        "formantMix": 0.48, "formantVowel": 0.84, "formantSkirt": 0.70, "filtModel": "Scream LP 18",
        "filtCutoff": 2600.0, "filtRes": 0.48, "filtDrive": 0.46, "filtEnvAmt": 0.52,
        "ampAttack": 1.0, "ampDecay": 480.0, "ampSustain": 0.36, "ampRelease": 220.0, "voiceMode": "Mono",
        "glideMs": 22.0, "roomMix": 0.18, "tankMix": 0.14, "tankDecay": 0.48, "outputGain": -2.0,
    }, [
        r("Velocity", "vpmIndex", 0.36),
        r("Mod Env", "formantVowel", -0.44),
        r("Wheel", "wgDispersion", 0.44),
        r("Mod 1", "filtCutoff", 0.28, via="Wheel"),
    ]),

    p("17-reed-foghorn-sub.json", "Reed Foghorn Sub", "Bass", {
        "excModel": "Breath", "excForce": 0.88, "excPos": 0.24, "excHardness": 0.68, "excNoiseAmt": 0.24,
        "vpmMode": "Feedback Osc", "vpmRatio": 12.0, "vpmIndex": 0.52, "vpmFeedback": 0.58, "vpmShape": 0.60,
        "vpmToRes": 0.80, "vpmDirect": 0.44, "subLevel": 0.64, "subOctave": "-1 Oct", "subWarmth": 0.44,
        "wgModel": "Single Reed", "wgDecay": 3600.0, "wgDamp": 0.34, "wgDispersion": 0.26, "wgNonlin": 0.72,
        "resRouting": "Series", "bodyMaterial": "Steel Sheet", "bodyMorph": 0.52, "bodyDecay": 1100.0, "bodyLevel": 0.58,
        "formantMix": 0.52, "formantVowel": 0.58, "formantShift": -8.0, "formantSkirt": 0.64,
        "filtModel": "Warm LP 24", "filtCutoff": 1650.0, "filtRes": 0.40, "filtDrive": 0.58, "filtEnvAmt": 0.34,
        "ampAttack": 18.0, "ampDecay": 1200.0, "ampSustain": 0.92, "ampRelease": 380.0, "voiceMode": "Legato",
        "glideMs": 68.0, "unisonVoices": "3", "unisonDetune": 0.30, "roomMix": 0.16, "tankMix": 0.18,
        "tankSize": 0.78, "tankDecay": 0.62, "tankGlide": -12.0, "outputGain": -2.5,
    }, [
        r("Mod Env", "vpmFeedback", 0.34),
        r("Wheel", "formantShift", 0.48),
        r("Pressure", "wgNonlin", 0.38),
        r("Mod 1", "filtCutoff", 0.26),
    ]),

    p("18-chrome-neuro-roller.json", "Chrome Neuro Roller", "Bass", {
        "excModel": "Bow", "excForce": 0.84, "excPos": 0.22, "excHardness": 0.72, "excNoiseAmt": 0.20,
        "vpmMode": "Cross Phase", "vpmRatio": 7.0, "vpmIndex": 0.50, "vpmShape": 0.48, "vpmToRes": 0.76,
        "vpmDirect": 0.42, "subLevel": 0.54, "wgModel": "Bowed String", "wgDecay": 1900.0, "wgDamp": 0.28,
        "wgDispersion": 0.42, "wgNonlin": 0.56, "resRouting": "Parallel", "bodyMaterial": "Steel Sheet",
        "bodyMorph": 0.34, "bodyDecay": 680.0, "bodyLevel": 0.60, "formantMix": 0.44, "formantVowel": 0.76,
        "formantSkirt": 0.66, "filtModel": "Morph 12", "filtCutoff": 1550.0, "filtRes": 0.46,
        "filtDrive": 0.26, "filtEnvAmt": 0.42, "ampAttack": 3.0, "ampDecay": 620.0, "ampSustain": 0.78,
        "ampRelease": 200.0, "voiceMode": "Legato", "glideMs": 28.0, "unisonVoices": "3", "unisonDetune": 0.26,
        "roomMix": 0.12, "tankMix": 0.08, "mod1Rate": "1/2", "mod1Shape": "Triangle", "outputGain": -2.0,
    }, [
        r("Mod 1", "filtDrive", 0.42),
        r("Mod 1", "formantVowel", -0.36),
        r("Velocity", "filtCutoff", 0.34),
        r("Wheel", "morph", 0.76),
    ]),

    p("19-hollow-bridge-sub.json", "Hollow Bridge Sub", "Bass", {
        "excModel": "Mallet", "excForce": 0.82, "excPos": 0.48, "excHardness": 0.36, "excNoiseAmt": 0.12,
        "vpmMode": "VPM Fold", "vpmRatio": 0.0, "vpmIndex": 0.18, "vpmToRes": 0.42, "vpmDirect": 0.14,
        "subLevel": 0.72, "subOctave": "-1 Oct", "subWarmth": 0.24, "wgModel": "Pluck String", "wgDecay": 1300.0,
        "wgDamp": 0.58, "wgDispersion": 0.10, "wgNonlin": 0.22, "resRouting": "Parallel",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.14, "bodyDecay": 620.0, "bodyTilt": -0.35, "bodyLevel": 0.58,
        "formantMix": 0.22, "formantVowel": 0.66, "formantShift": -8.0, "formantSkirt": 0.40,
        "filtModel": "Warm LP 24", "filtCutoff": 840.0, "filtRes": 0.24, "filtDrive": 0.28, "filtEnvAmt": 0.44,
        "ampAttack": 2.0, "ampDecay": 680.0, "ampSustain": 0.62, "ampRelease": 240.0, "voiceMode": "Mono",
        "glideMs": 36.0, "roomMix": 0.10, "tankMix": 0.06, "outputGain": -1.5,
    }, [
        r("Velocity", "filtCutoff", 0.44),
        r("Velocity", "excHardness", 0.34),
        r("Wheel", "subWarmth", 0.62),
        r("Pressure", "wgNonlin", 0.48),
    ]),

    p("20-grit-throat-morph.json", "Grit Throat Morph", "Bass", {
        "excModel": "Scrape", "excForce": 0.86, "excPos": 0.24, "excHardness": 0.74, "excNoiseAmt": 0.34,
        "excNoiseFreq": 2200.0, "excNoiseSkirt": 0.74, "vpmMode": "Feedback Osc", "vpmRatio": 12.0,
        "vpmIndex": 0.50, "vpmFeedback": 0.44, "vpmShape": 0.56, "vpmToRes": 0.76, "vpmDirect": 0.38,
        "subLevel": 0.56, "wgModel": "Bowed String", "wgDecay": 2400.0, "wgDamp": 0.30, "wgDispersion": 0.34,
        "wgNonlin": 0.66, "resRouting": "Coupled", "wgCoupling": 0.46, "bodyMaterial": "Chladni Plate",
        "bodyMorph": 0.30, "bodyDecay": 760.0, "bodyLevel": 0.56, "formantMix": 0.72, "formantVowel": 0.62,
        "formantShift": -5.0, "formantSkirt": 0.78, "filtModel": "Scream LP 18", "filtCutoff": 2100.0,
        "filtRes": 0.42, "filtDrive": 0.50, "filtEnvAmt": 0.38, "ampAttack": 6.0, "ampDecay": 840.0,
        "ampSustain": 0.84, "ampRelease": 240.0, "voiceMode": "Legato", "glideMs": 32.0,
        "freeEgMode": "Loop", "freeEgLength": "2 Bars", "roomMix": 0.12, "tankMix": 0.08, "outputGain": -2.0,
    }, [
        r("Free 3", "morph", 0.52),
        r("Free 4", "formantVowel", 0.50),
        r("Velocity", "filtCutoff", 0.32),
        r("Wheel", "formantShift", 0.44),
    ], RHYTHMIC_FREE),

    # ---- 21..30: UKG, 2-Step & Modern Dance Keys/Plucks ----
    p("21-quartz-marimba-keys.json", "Quartz Marimba Keys", "Keys", {
        "excModel": "Mallet", "excForce": 0.78, "excPos": 0.34, "excHardness": 0.62, "excNoiseAmt": 0.16,
        "excBurstMs": 12.0, "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.24, "vpmShape": 0.16,
        "vpmToRes": 0.58, "vpmDirect": 0.18, "wgModel": "Pluck String", "wgDecay": 1400.0, "wgDamp": 0.38,
        "wgDispersion": 0.18, "wgNonlin": 0.14, "resRouting": "Parallel", "bodyMaterial": "Marimba Bar",
        "bodyMorph": 0.38, "bodyInharm": 0.06, "bodyDecay": 1200.0, "bodyTilt": 0.18, "bodyLevel": 0.82,
        "formantMix": 0.22, "formantVowel": 0.20, "formantSkirt": 0.40, "filtModel": "Clean LP 24",
        "filtCutoff": 7600.0, "filtRes": 0.16, "filtDrive": 0.12, "filtEnvAmt": 0.26,
        "ampAttack": 1.2, "ampDecay": 640.0, "ampSustain": 0.18, "ampRelease": 420.0,
        "roomMix": 0.26, "tankMix": 0.22, "tankSize": 0.50, "tankDecay": 0.54, "stereoWidth": 1.30,
    }, [
        r("Velocity", "excHardness", 0.38),
        r("Velocity", "bodyTilt", 0.28),
        r("Key", "wgDamp", -0.22),
        r("Wheel", "morph", 0.64),
        r("Pressure", "tankMix", 0.30),
    ]),

    p("22-electric-tine-wire.json", "Electric Tine Wire", "Keys", {
        "excModel": "Mallet", "excForce": 0.74, "excPos": 0.24, "excHardness": 0.66, "excNoiseAmt": 0.14,
        "vpmMode": "Cross Phase", "vpmRatio": 19.0, "vpmIndex": 0.32, "vpmShape": 0.22, "vpmToRes": 0.68,
        "vpmDirect": 0.28, "wgModel": "Pluck String", "wgDecay": 2800.0, "wgDamp": 0.34, "wgDispersion": 0.30,
        "wgNonlin": 0.22, "resRouting": "Coupled", "wgCoupling": 0.32, "bodyMaterial": "Glass Plate",
        "bodyMorph": 0.20, "bodyDecay": 1850.0, "bodyTilt": 0.14, "bodyLevel": 0.68, "formantMix": 0.24,
        "formantVowel": 0.28, "formantSkirt": 0.42, "filtModel": "Warm LP 24", "filtCutoff": 5600.0,
        "filtRes": 0.18, "filtDrive": 0.20, "filtEnvAmt": 0.32, "ampAttack": 1.5, "ampDecay": 1150.0,
        "ampSustain": 0.42, "ampRelease": 540.0, "roomMix": 0.24, "tankMix": 0.24, "tankSize": 0.56,
        "tankDecay": 0.58, "stereoWidth": 1.28, "mod1Rate": "1/2",
    }, [
        r("Velocity", "vpmIndex", 0.38),
        r("Velocity", "filtCutoff", 0.32),
        r("Mod 1", "excPos", 0.16, via="Wheel"),
        r("Pressure", "wgDispersion", 0.34),
    ]),

    p("23-latex-house-stab.json", "Latex House Stab", "Keys", {
        "excModel": "Click", "excForce": 0.84, "excPos": 0.32, "excHardness": 0.60, "excNoiseAmt": 0.20,
        "excBurstMs": 9.0, "vpmMode": "VPM Fold", "vpmRatio": 7.0, "vpmIndex": 0.34, "vpmShape": 0.32,
        "vpmToRes": 0.66, "vpmDirect": 0.24, "wgModel": "Open Bore", "wgDecay": 820.0, "wgDamp": 0.42,
        "wgDispersion": 0.20, "wgNonlin": 0.32, "resRouting": "Parallel", "bodyMaterial": "Stretched Latex",
        "bodyMorph": 0.28, "bodyInharm": 0.12, "bodyDecay": 520.0, "bodyLevel": 0.72, "formantMix": 0.36,
        "formantVowel": 0.40, "formantSkirt": 0.54, "filtModel": "Warm LP 24", "filtCutoff": 2600.0,
        "filtRes": 0.34, "filtDrive": 0.26, "filtEnvAmt": 0.52, "ampAttack": 1.0, "ampDecay": 360.0,
        "ampSustain": 0.16, "ampRelease": 240.0, "modEnvDecay": 210.0, "roomMix": 0.26, "tankMix": 0.22,
        "tankSize": 0.52, "tankDecay": 0.54, "stereoWidth": 1.32,
    }, [
        r("Velocity", "filtCutoff", 0.40),
        r("Velocity", "excForce", 0.28),
        r("Wheel", "morph", 0.72),
        r("Mod 1", "formantVowel", 0.26, via="Wheel"),
    ]),

    p("24-glass-bell-keys.json", "Glass Bell Keys", "Keys", {
        "excModel": "Mallet", "excForce": 0.72, "excPos": 0.20, "excHardness": 0.72, "excNoiseAmt": 0.18,
        "vpmMode": "Cross Phase", "vpmRatio": 24.0, "vpmIndex": 0.36, "vpmShape": 0.26, "vpmToRes": 0.64,
        "vpmDirect": 0.22, "wgModel": "Pluck String", "wgDecay": 2600.0, "wgDamp": 0.24, "wgDispersion": 0.38,
        "wgNonlin": 0.16, "resRouting": "Split", "bodyMaterial": "Bowed Bell", "bodyMorph": 0.22,
        "bodyInharm": 0.08, "bodyDecay": 2400.0, "bodyTilt": 0.24, "bodyLevel": 0.76, "formantMix": 0.26,
        "formantVowel": 0.24, "formantSkirt": 0.46, "filtModel": "Clean LP 24", "filtCutoff": 9800.0,
        "filtRes": 0.18, "filtDrive": 0.12, "ampAttack": 1.5, "ampDecay": 1400.0, "ampSustain": 0.36,
        "ampRelease": 780.0, "roomMix": 0.28, "tankMix": 0.32, "tankSize": 0.64, "tankDecay": 0.64,
        "tankGlide": 12.0, "stereoWidth": 1.42,
    }, [
        r("Velocity", "excHardness", 0.36),
        r("Velocity", "vpmIndex", 0.30),
        r("Key", "bodyTilt", 0.24),
        r("Wheel", "tankGlide", 0.45),
    ]),

    p("25-garage-organ-bore.json", "Garage Organ Bore", "Keys", {
        "excModel": "Breath", "excForce": 0.78, "excPos": 0.38, "excHardness": 0.56, "excNoiseAmt": 0.22,
        "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.36, "vpmFeedback": 0.20, "vpmShape": 0.28,
        "vpmToRes": 0.70, "vpmDirect": 0.36, "subLevel": 0.26, "wgModel": "Open Bore", "wgDecay": 1600.0,
        "wgDamp": 0.36, "wgDispersion": 0.14, "wgNonlin": 0.30, "resRouting": "Parallel",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.28, "bodyDecay": 780.0, "bodyLevel": 0.54,
        "formantMix": 0.34, "formantVowel": 0.52, "formantSkirt": 0.48, "filtModel": "Warm LP 24",
        "filtCutoff": 3200.0, "filtRes": 0.28, "filtDrive": 0.24, "filtEnvAmt": 0.38,
        "ampAttack": 1.5, "ampDecay": 420.0, "ampSustain": 0.58, "ampRelease": 220.0,
        "roomMix": 0.24, "tankMix": 0.16, "tankSize": 0.46, "tankDecay": 0.48, "stereoWidth": 1.24,
    }, [
        r("Velocity", "filtCutoff", 0.34),
        r("Mod Env", "vpmIndex", 0.28),
        r("Wheel", "morph", 0.66),
        r("Pressure", "wgNonlin", 0.38),
    ]),

    p("26-velvet-kalimba-pluck.json", "Velvet Kalimba Pluck", "Keys", {
        "excModel": "Pick", "excForce": 0.76, "excPos": 0.42, "excHardness": 0.54, "excNoiseAmt": 0.18,
        "excBurstMs": 10.0, "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.20, "vpmToRes": 0.54,
        "vpmDirect": 0.14, "wgModel": "Pluck String", "wgDecay": 1350.0, "wgDamp": 0.44, "wgDispersion": 0.22,
        "wgNonlin": 0.16, "resRouting": "Split", "bodyMaterial": "Marimba Bar", "bodyMorph": 0.62,
        "bodyDecay": 1150.0, "bodyTilt": -0.06, "bodyLevel": 0.84, "formantMix": 0.28, "formantVowel": 0.62,
        "formantSkirt": 0.42, "filtModel": "Warm LP 24", "filtCutoff": 6200.0, "filtRes": 0.18,
        "filtDrive": 0.16, "filtEnvAmt": 0.24, "ampAttack": 1.0, "ampDecay": 560.0, "ampSustain": 0.12,
        "ampRelease": 380.0, "roomMix": 0.30, "tankMix": 0.22, "tankSize": 0.54, "tankDecay": 0.56,
        "stereoWidth": 1.34,
    }, [
        r("Velocity", "excHardness", 0.40),
        r("Velocity", "excPos", -0.22),
        r("Key", "bodyTilt", 0.26),
        r("Wheel", "bodyMorph", 0.52),
    ]),

    p("27-liquid-steel-chords.json", "Liquid Steel Chords", "Keys", {
        "excModel": "Pick", "excForce": 0.74, "excPos": 0.24, "excHardness": 0.68, "excNoiseAmt": 0.20,
        "vpmMode": "Cross Phase", "vpmRatio": 19.0, "vpmIndex": 0.34, "vpmShape": 0.30, "vpmToRes": 0.62,
        "vpmDirect": 0.22, "wgModel": "Pluck String", "wgDecay": 2400.0, "wgDamp": 0.30, "wgDispersion": 0.36,
        "wgNonlin": 0.22, "resRouting": "Coupled", "wgCoupling": 0.36, "bodyMaterial": "Steel Sheet",
        "bodyMorph": 0.28, "bodyDecay": 1750.0, "bodyTilt": 0.20, "bodyLevel": 0.66, "formantMix": 0.32,
        "formantVowel": 0.30, "formantSkirt": 0.50, "filtModel": "Clean LP 24", "filtCutoff": 6800.0,
        "filtRes": 0.22, "filtDrive": 0.16, "filtEnvAmt": 0.28, "ampAttack": 2.0, "ampDecay": 980.0,
        "ampSustain": 0.46, "ampRelease": 640.0, "unisonVoices": "2", "unisonDetune": 0.18,
        "roomMix": 0.26, "tankMix": 0.36, "tankSize": 0.66, "tankDecay": 0.68, "tankGlide": 12.0,
        "stereoWidth": 1.44,
    }, [
        r("Velocity", "filtCutoff", 0.30),
        r("Mod 1", "formantVowel", 0.26),
        r("Wheel", "morph", 0.68),
        r("Pressure", "tankMix", 0.34),
    ]),

    p("28-koto-dispersion-harp.json", "Koto Dispersion Harp", "Keys", {
        "excModel": "Pick", "excForce": 0.82, "excPos": 0.14, "excHardness": 0.80, "excNoiseAmt": 0.24,
        "excNoiseFreq": 4800.0, "excNoiseSkirt": 0.64, "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.26,
        "vpmToRes": 0.58, "vpmDirect": 0.14, "wgModel": "Pluck String", "wgDecay": 2200.0, "wgDamp": 0.28,
        "wgDispersion": 0.58, "wgNonlin": 0.28, "resRouting": "Series", "bodyMaterial": "Quartz Rod",
        "bodyMorph": 0.24, "bodyInharm": 0.12, "bodyDecay": 1400.0, "bodyLevel": 0.62, "formantMix": 0.24,
        "formantVowel": 0.18, "formantSkirt": 0.48, "filtModel": "Clean LP 24", "filtCutoff": 9200.0,
        "filtRes": 0.18, "filtDrive": 0.14, "filtEnvAmt": 0.26, "ampAttack": 0.8, "ampDecay": 920.0,
        "ampSustain": 0.14, "ampRelease": 520.0, "roomMix": 0.30, "tankMix": 0.26, "tankSize": 0.58,
        "tankDecay": 0.58, "stereoWidth": 1.36,
    }, [
        r("Velocity", "wgDispersion", 0.32),
        r("Velocity", "excPos", -0.26),
        r("Key", "wgDamp", -0.24),
        r("Slide", "wgNonlin", 0.42),
    ]),

    p("29-glossy-vpm-clav.json", "Glossy VPM Clav", "Keys", {
        "excModel": "Click", "excForce": 0.86, "excPos": 0.12, "excHardness": 0.84, "excNoiseAmt": 0.18,
        "excBurstMs": 7.0, "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.46, "vpmFeedback": 0.28,
        "vpmShape": 0.46, "vpmToRes": 0.74, "vpmDirect": 0.32, "wgModel": "Pluck String", "wgDecay": 680.0,
        "wgDamp": 0.32, "wgDispersion": 0.34, "wgNonlin": 0.36, "resRouting": "Parallel",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.22, "bodyDecay": 420.0, "bodyLevel": 0.56,
        "formantMix": 0.32, "formantVowel": 0.26, "formantSkirt": 0.56, "filtModel": "Warm LP 24",
        "filtCutoff": 4200.0, "filtRes": 0.32, "filtDrive": 0.28, "filtEnvAmt": 0.46,
        "ampAttack": 0.6, "ampDecay": 340.0, "ampSustain": 0.12, "ampRelease": 180.0, "modEnvDecay": 160.0,
        "roomMix": 0.22, "tankMix": 0.12, "tankDecay": 0.42,
    }, [
        r("Velocity", "vpmIndex", 0.40),
        r("Velocity", "filtCutoff", 0.38),
        r("Wheel", "formantVowel", 0.52),
        r("Mod Env", "vpmShape", 0.30),
    ]),

    p("30-rose-crystal-ep.json", "Rose Crystal EP", "Keys", {
        "excModel": "Mallet", "excForce": 0.76, "excPos": 0.28, "excHardness": 0.62, "excNoiseAmt": 0.20,
        "excNoiseFreq": 4200.0, "excNoiseSkirt": 0.56, "vpmMode": "Cross Phase", "vpmRatio": 12.0, "vpmIndex": 0.30,
        "vpmFeedback": 0.18, "vpmShape": 0.26, "vpmToRes": 0.66, "vpmDirect": 0.26, "wgModel": "Pluck String",
        "wgDecay": 3200.0, "wgDamp": 0.28, "wgDispersion": 0.28, "wgNonlin": 0.20, "wgCoupling": 0.40,
        "resRouting": "Coupled", "bodyMaterial": "Glass Plate", "bodyMorph": 0.30, "bodyInharm": 0.04,
        "bodyDecay": 2200.0, "bodyTilt": 0.18, "bodyLevel": 0.72, "formantMix": 0.32, "formantVowel": 0.30,
        "formantSkirt": 0.50, "filtModel": "Warm LP 24", "filtCutoff": 7400.0, "filtRes": 0.22,
        "filtDrive": 0.18, "filtEnvAmt": 0.26, "ampAttack": 1.8, "ampDecay": 1450.0, "ampSustain": 0.52,
        "ampRelease": 680.0, "unisonVoices": "2", "unisonDetune": 0.14, "roomMix": 0.26, "tankMix": 0.30,
        "tankSize": 0.62, "tankDecay": 0.64, "tankGlide": 12.0, "stereoWidth": 1.38, "mod1Rate": "2 bars",
    }, [
        r("Velocity", "excHardness", 0.34),
        r("Velocity", "filtCutoff", 0.28),
        r("Mod 1", "formantVowel", 0.22),
        r("Wheel", "morph", 0.72),
        r("Pressure", "wgCoupling", 0.42),
    ]),

    # ---- 31..40: IDM, Experimental & Deconstructed Club Percussion ----
    p("31-stretched-latex-snap.json", "Stretched Latex Snap", "Percussion", {
        "excModel": "Click", "excForce": 0.92, "excPos": 0.36, "excHardness": 0.76, "excNoiseAmt": 0.24,
        "excBurstMs": 6.0, "vpmMode": "VPM Fold", "vpmRatio": 14.0, "vpmIndex": 0.52, "vpmShape": 0.64,
        "vpmToRes": 0.74, "vpmDirect": 0.26, "wgModel": "Open Bore", "wgDecay": 340.0, "wgDamp": 0.36,
        "wgDispersion": 0.42, "wgNonlin": 0.48, "resRouting": "Coupled", "wgCoupling": 0.56,
        "bodyMaterial": "Stretched Latex", "bodyMorph": 0.22, "bodyInharm": 0.44, "bodyDecay": 380.0,
        "bodyTilt": 0.28, "bodyLevel": 0.86, "formantMix": 0.46, "formantVowel": 0.38, "formantSkirt": 0.68,
        "filtModel": "Scream LP 18", "filtCutoff": 4200.0, "filtRes": 0.44, "filtDrive": 0.34, "filtEnvAmt": 0.56,
        "ampAttack": 0.6, "ampDecay": 260.0, "ampSustain": 0.04, "ampRelease": 180.0, "modEnvDecay": 140.0,
        "roomMix": 0.24, "tankMix": 0.18, "tankSize": 0.38, "tankDecay": 0.48, "stereoWidth": 1.38,
    }, [
        r("Mod Env", "bodyInharm", 0.48),
        r("Velocity", "excForce", 0.30),
        r("Velocity", "vpmShape", 0.36),
        r("Wheel", "morph", 0.80),
        r("Voice Rnd", "formantShift", 0.26),
    ]),

    p("32-chrome-shatter-hit.json", "Chrome Shatter Hit", "Percussion", {
        "excModel": "Click", "excForce": 0.94, "excPos": 0.14, "excHardness": 0.90, "excNoiseAmt": 0.42,
        "excNoiseFreq": 7400.0, "excNoiseSkirt": 0.78, "excBurstMs": 8.0, "vpmMode": "Ring Sync",
        "vpmRatio": 21.0, "vpmIndex": 0.62, "vpmShape": 0.58, "vpmToRes": 0.78, "vpmDirect": 0.22,
        "wgModel": "Metal Tube", "wgDecay": 780.0, "wgDamp": 0.18, "wgDispersion": 0.72, "wgNonlin": 0.54,
        "wgCoupling": 0.68, "resRouting": "Coupled", "bodyMaterial": "Steel Sheet", "bodyMorph": 0.34,
        "bodyInharm": 0.52, "bodyDecay": 840.0, "bodyTilt": 0.42, "bodyLevel": 0.84, "formantMix": 0.48,
        "formantVowel": 0.86, "formantSkirt": 0.72, "filtModel": "Clean LP 24", "filtCutoff": 11500.0,
        "filtRes": 0.34, "filtDrive": 0.30, "ampAttack": 0.5, "ampDecay": 520.0, "ampSustain": 0.04,
        "ampRelease": 320.0, "roomMix": 0.28, "tankMix": 0.26, "tankSize": 0.46, "tankDecay": 0.58,
        "stereoWidth": 1.48, "outputGain": -1.5,
    }, [
        r("Velocity", "wgDispersion", 0.34),
        r("Velocity", "excNoiseAmt", 0.32),
        r("Mod Env", "bodyMorph", 0.44),
        r("Voice Rnd", "excPos", 0.28),
        r("Wheel", "wgCoupling", 0.52),
    ]),

    p("33-bowed-glass-fracture.json", "Bowed Glass Fracture", "Percussion", {
        "excModel": "Scrape", "excForce": 0.80, "excPos": 0.18, "excHardness": 0.82, "excNoiseAmt": 0.52,
        "excNoiseFreq": 6400.0, "excNoiseSkirt": 0.82, "vpmMode": "Cross Phase", "vpmRatio": 19.0,
        "vpmIndex": 0.42, "vpmShape": 0.36, "vpmToRes": 0.68, "vpmDirect": 0.16, "wgModel": "Bowed String",
        "wgDecay": 1800.0, "wgDamp": 0.20, "wgDispersion": 0.56, "wgNonlin": 0.38, "wgCoupling": 0.52,
        "resRouting": "Coupled", "bodyMaterial": "Glass Plate", "bodyMorph": 0.46, "bodyInharm": 0.34,
        "bodyDecay": 1650.0, "bodyTilt": 0.38, "bodyLevel": 0.84, "formantMix": 0.42, "formantVowel": 0.80,
        "formantSkirt": 0.70, "filtModel": "HP 24", "filtCutoff": 320.0, "filtRes": 0.26, "filtDrive": 0.20,
        "ampAttack": 3.0, "ampDecay": 780.0, "ampSustain": 0.24, "ampRelease": 560.0, "roomMix": 0.32,
        "tankMix": 0.38, "tankSize": 0.66, "tankDecay": 0.70, "tankGlide": 12.0, "stereoWidth": 1.52,
    }, [
        r("Velocity", "excNoiseFreq", 0.32),
        r("Mod 1", "bodyMorph", 0.40),
        r("Pressure", "excForce", 0.36),
        r("Slide", "formantShift", 0.42),
    ]),

    p("34-alien-chladni-perc.json", "Alien Chladni Perc", "Percussion", {
        "excModel": "Click", "excForce": 0.90, "excPos": 0.26, "excHardness": 0.78, "excNoiseAmt": 0.30,
        "excBurstMs": 10.0, "vpmMode": "Ring Sync", "vpmRatio": 17.0, "vpmIndex": 0.54, "vpmShape": 0.48,
        "vpmToRes": 0.76, "vpmDirect": 0.34, "wgModel": "Metal Tube", "wgDecay": 780.0, "wgDamp": 0.26,
        "wgDispersion": 0.54, "wgNonlin": 0.44, "resRouting": "Coupled", "wgCoupling": -0.58,
        "bodyMaterial": "Chladni Plate", "bodyMorph": 0.36, "bodyInharm": 0.38, "bodyDecay": 840.0,
        "bodyLevel": 0.88, "formantMix": 0.54, "formantVowel": 0.48, "formantSkirt": 0.70,
        "filtModel": "Morph 12", "filtCutoff": 2200.0, "filtRes": 0.36, "filtDrive": 0.16, "filtEnvAmt": 0.38,
        "ampAttack": 0.6, "ampDecay": 420.0, "ampSustain": 0.12, "ampRelease": 260.0, "roomMix": 0.26,
        "tankMix": 0.24, "tankSize": 0.44, "tankDecay": 0.56, "freeEgMode": "Loop", "freeEgLength": "1 Bar",
        "stereoWidth": 1.44,
    }, [
        r("Free 1", "excPos", 0.46),
        r("Free 2", "bodyInharm", 0.42),
        r("Free 4", "formantVowel", 0.52),
        r("Velocity", "filtCutoff", 0.28),
    ], RHYTHMIC_FREE),

    p("35-liquid-mercury-drop.json", "Liquid Mercury Drop", "Percussion", {
        "excModel": "Mallet", "excForce": 0.88, "excPos": 0.38, "excHardness": 0.64, "excNoiseAmt": 0.18,
        "excBurstMs": 16.0, "vpmMode": "Cross Phase", "vpmRatio": 12.0, "vpmIndex": 0.42, "vpmShape": 0.34,
        "vpmToRes": 0.72, "vpmDirect": 0.32, "wgModel": "Open Bore", "wgDecay": 820.0, "wgDamp": 0.30,
        "wgDispersion": 0.46, "wgNonlin": 0.34, "resRouting": "Series", "bodyMaterial": "Quartz Rod",
        "bodyMorph": 0.30, "bodyInharm": 0.48, "bodyDecay": 920.0, "bodyTilt": 0.22, "bodyLevel": 0.88,
        "formantMix": 0.60, "formantVowel": 0.22, "formantShift": 4.0, "formantSkirt": 0.70,
        "filtModel": "BP 24", "filtCutoff": 980.0, "filtRes": 0.22, "filtDrive": 0.22, "filtEnvAmt": 0.22,
        "ampAttack": 1.0, "ampDecay": 460.0, "ampSustain": 0.10, "ampRelease": 320.0, "modEnvDecay": 240.0,
        "roomMix": 0.28, "tankMix": 0.32, "tankSize": 0.56, "tankDecay": 0.62, "tankGlide": 5.0,
        "stereoWidth": 1.42,
    }, [
        r("Mod Env", "formantShift", 0.48),
        r("Mod Env", "bodyInharm", -0.44),
        r("Velocity", "filtCutoff", 0.14),
        r("Voice Rnd", "formantVowel", 0.28),
    ]),

    p("36-coupled-plate-clang.json", "Coupled Plate Clang", "Percussion", {
        "excModel": "Click", "excForce": 0.90, "excPos": 0.18, "excHardness": 0.86, "excNoiseAmt": 0.34,
        "vpmMode": "Feedback Osc", "vpmRatio": 16.0, "vpmIndex": 0.56, "vpmFeedback": 0.42, "vpmShape": 0.52,
        "vpmToRes": 0.78, "vpmDirect": 0.24, "wgModel": "Metal Tube", "wgDecay": 1150.0, "wgDamp": 0.24,
        "wgDispersion": 0.64, "wgNonlin": 0.58, "wgCoupling": 0.82, "resRouting": "Coupled",
        "bodyMaterial": "Steel Sheet", "bodyMorph": 0.46, "bodyInharm": 0.36, "bodyDecay": 1050.0,
        "bodyTilt": 0.30, "bodyLevel": 0.86, "formantMix": 0.40, "formantVowel": 0.84, "formantSkirt": 0.64,
        "filtModel": "Warm LP 24", "filtCutoff": 7800.0, "filtRes": 0.32, "filtDrive": 0.34, "filtEnvAmt": 0.36,
        "ampAttack": 0.6, "ampDecay": 640.0, "ampSustain": 0.08, "ampRelease": 420.0, "roomMix": 0.30,
        "tankMix": 0.28, "tankSize": 0.62, "tankDecay": 0.62, "stereoWidth": 1.46, "outputGain": -1.5,
    }, [
        r("Velocity", "wgCoupling", 0.26),
        r("Velocity", "excHardness", 0.32),
        r("Mod Env", "wgDispersion", 0.36),
        r("Wheel", "morph", 0.78),
    ]),

    p("37-micro-pitch-rain.json", "Micro Pitch Rain", "Percussion", {
        "excModel": "Pick", "excForce": 0.74, "excPos": 0.24, "excHardness": 0.76, "excNoiseAmt": 0.24,
        "excNoiseFreq": 6800.0, "excNoiseSkirt": 0.72, "vpmMode": "Cross Phase", "vpmRatio": 24.0,
        "vpmIndex": 0.38, "vpmToRes": 0.62, "vpmDirect": 0.16, "wgModel": "Pluck String", "wgDecay": 1200.0,
        "wgDamp": 0.22, "wgDispersion": 0.44, "wgNonlin": 0.18, "resRouting": "Split",
        "bodyMaterial": "Quartz Rod", "bodyMorph": 0.36, "bodyInharm": 0.22, "bodyDecay": 1350.0,
        "bodyTilt": 0.34, "bodyLevel": 0.82, "formantMix": 0.28, "formantVowel": 0.32, "formantSkirt": 0.54,
        "filtModel": "Clean LP 24", "filtCutoff": 11000.0, "filtRes": 0.20, "filtDrive": 0.12,
        "ampAttack": 0.8, "ampDecay": 560.0, "ampSustain": 0.08, "ampRelease": 480.0, "roomMix": 0.32,
        "tankMix": 0.48, "tankSize": 0.68, "tankDecay": 0.74, "tankGlide": 7.0, "tankSpin": 0.58,
        "stereoWidth": 1.56,
    }, [
        r("Voice Rnd", "bodyMorph", 0.42),
        r("Voice Rnd", "excPos", 0.30),
        r("Velocity", "tankGlide", 0.32),
        r("Mod 1", "formantVowel", 0.30),
    ]),

    p("38-stick-slip-swarm.json", "Stick Slip Swarm", "Percussion", {
        "excModel": "Scrape", "excForce": 0.90, "excPos": 0.20, "excHardness": 0.78, "excNoiseAmt": 0.56,
        "excNoiseFreq": 3800.0, "excNoiseSkirt": 0.76, "vpmMode": "Ring Sync", "vpmRatio": 15.0,
        "vpmIndex": 0.48, "vpmShape": 0.44, "vpmToRes": 0.78, "vpmDirect": 0.38, "wgModel": "Bowed String",
        "wgDecay": 1400.0, "wgDamp": 0.26, "wgDispersion": 0.48, "wgNonlin": 0.56, "resRouting": "Coupled",
        "wgCoupling": -0.48, "bodyMaterial": "Chladni Plate", "bodyMorph": 0.52, "bodyInharm": 0.30,
        "bodyDecay": 980.0, "bodyLevel": 0.82, "formantMix": 0.54, "formantVowel": 0.82, "formantSkirt": 0.72,
        "filtModel": "Morph 12", "filtCutoff": 2000.0, "filtRes": 0.36, "filtDrive": 0.14, "filtEnvAmt": 0.36,
        "ampAttack": 2.0, "ampDecay": 520.0, "ampSustain": 0.38, "ampRelease": 320.0, "mod1Rate": "1/8",
        "mod1Shape": "Steps", "mod2On": True, "mod2Rate": "1/4", "mod2Feel": "Dotted", "roomMix": 0.24, "tankMix": 0.24,
        "stereoWidth": 1.46,
    }, [
        r("Mod 1", "excPos", 0.42),
        r("Mod 2", "formantVowel", 0.44),
        r("Velocity", "wgNonlin", 0.32),
        r("Wheel", "morph", 0.76),
    ]),

    p("39-hollow-bamboo-glitch.json", "Hollow Bamboo Glitch", "Percussion", {
        "excModel": "Click", "excForce": 0.86, "excPos": 0.40, "excHardness": 0.68, "excNoiseAmt": 0.32,
        "excNoiseFreq": 2600.0, "excNoiseSkirt": 0.68, "excBurstMs": 8.0, "vpmMode": "VPM Fold",
        "vpmRatio": 12.0, "vpmIndex": 0.28, "vpmToRes": 0.56, "vpmDirect": 0.14, "wgModel": "Open Bore",
        "wgDecay": 460.0, "wgDamp": 0.40, "wgDispersion": 0.24, "wgNonlin": 0.28, "resRouting": "Parallel",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.34, "bodyInharm": 0.20, "bodyDecay": 440.0,
        "bodyLevel": 0.86, "formantMix": 0.44, "formantVowel": 0.92, "formantSkirt": 0.64,
        "filtModel": "Clean LP 24", "filtCutoff": 5800.0, "filtRes": 0.32, "filtDrive": 0.20, "filtEnvAmt": 0.38,
        "ampAttack": 0.6, "ampDecay": 300.0, "ampSustain": 0.06, "ampRelease": 220.0, "roomMix": 0.30,
        "tankMix": 0.20, "tankSize": 0.42, "tankDecay": 0.50, "freeEgMode": "Ping-Pong", "freeEgLength": "1 Bar",
        "stereoWidth": 1.38,
    }, [
        r("Free 1", "excPos", 0.44),
        r("Free 4", "formantShift", 0.36),
        r("Velocity", "excHardness", 0.34),
        r("Voice Rnd", "bodyTune", 0.18),
    ], RHYTHMIC_FREE),

    p("40-sub-membrane-thwack.json", "Sub Membrane Thwack", "Percussion", {
        "excModel": "Mallet", "excForce": 0.92, "excPos": 0.44, "excHardness": 0.62, "excNoiseAmt": 0.24,
        "excBurstMs": 10.0, "vpmMode": "VPM Fold", "vpmRatio": 7.0, "vpmIndex": 0.30, "vpmToRes": 0.54,
        "vpmDirect": 0.14, "subLevel": 0.54, "subWarmth": 0.32, "wgModel": "Pluck String", "wgDecay": 420.0,
        "wgDamp": 0.48, "wgDispersion": 0.26, "wgNonlin": 0.38, "resRouting": "Coupled", "wgCoupling": 0.44,
        "bodyMaterial": "Stretched Latex", "bodyMorph": 0.18, "bodyInharm": -0.14, "bodyDecay": 360.0,
        "bodyLevel": 0.84, "formantMix": 0.26, "formantVowel": 0.56, "formantSkirt": 0.48,
        "filtModel": "Warm LP 24", "filtCutoff": 2400.0, "filtRes": 0.30, "filtDrive": 0.34, "filtEnvAmt": 0.48,
        "ampAttack": 0.6, "ampDecay": 290.0, "ampSustain": 0.04, "ampRelease": 180.0, "roomMix": 0.22,
        "tankMix": 0.12, "tankSize": 0.36, "tankDecay": 0.42, "outputGain": -1.5,
    }, [
        r("Velocity", "filtCutoff", 0.42),
        r("Mod Env", "bodyInharm", 0.36),
        r("Wheel", "morph", 0.68),
    ]),

    # ---- 41..49: Lush Pads, Bowed Glass & Cinematic Drones ----
    p("41-breath-formant-choir.json", "Breath Formant Choir", "Pads", {
        "excModel": "Breath", "excForce": 0.76, "excPos": 0.38, "excHardness": 0.44, "excNoiseAmt": 0.44,
        "excNoiseFreq": 2400.0, "excNoiseSkirt": 0.64, "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.26,
        "vpmToRes": 0.64, "vpmDirect": 0.24, "wgModel": "Open Bore", "wgDecay": 4200.0, "wgDamp": 0.34,
        "wgDispersion": 0.18, "wgNonlin": 0.24, "resRouting": "Parallel", "bodyMaterial": "Glass Plate",
        "bodyMorph": 0.28, "bodyDecay": 2600.0, "bodyLevel": 0.60, "formantMix": 0.78, "formantVowel": 0.16,
        "formantSkirt": 0.72, "filtModel": "Warm LP 24", "filtCutoff": 4800.0, "filtRes": 0.22,
        "filtDrive": 0.16, "filtEnvAmt": 0.22, "ampAttack": 480.0, "ampDecay": 1600.0, "ampSustain": 0.86,
        "ampRelease": 1400.0, "modEnvAttack": 520.0, "modEnvDecay": 1800.0, "modEnvSustain": 0.48,
        "unisonVoices": "3", "unisonDetune": 0.22, "roomMix": 0.30, "tankMix": 0.48, "tankSize": 0.76,
        "tankDecay": 0.76, "tankGlide": 12.0, "tankSpin": 0.46, "stereoWidth": 1.48, "mod1Rate": "4 bars",
    }, [
        r("Mod 1", "formantVowel", 0.48),
        r("Mod Env", "formantSkirt", 0.24),
        r("Wheel", "formantShift", 0.38),
        r("Pressure", "excNoiseAmt", 0.36),
    ]),

    p("42-bowed-crystal-cathedral.json", "Bowed Crystal Cathedral", "Pads", {
        "excModel": "Bow", "excForce": 0.78, "excPos": 0.26, "excHardness": 0.56, "excNoiseAmt": 0.30,
        "excNoiseFreq": 4400.0, "excNoiseSkirt": 0.62, "vpmMode": "Cross Phase", "vpmRatio": 19.0,
        "vpmIndex": 0.34, "vpmShape": 0.24, "vpmToRes": 0.66, "vpmDirect": 0.22, "wgModel": "Bowed String",
        "wgDecay": 5400.0, "wgDamp": 0.24, "wgDispersion": 0.36, "wgNonlin": 0.30, "wgCoupling": 0.48,
        "resRouting": "Coupled", "bodyMaterial": "Glass Plate", "bodyMorph": 0.24, "bodyInharm": 0.10,
        "bodyDecay": 3400.0, "bodyTilt": 0.24, "bodyLevel": 0.76, "formantMix": 0.36, "formantVowel": 0.32,
        "formantSkirt": 0.54, "filtModel": "Clean LP 24", "filtCutoff": 7200.0, "filtRes": 0.20,
        "filtDrive": 0.14, "ampAttack": 620.0, "ampDecay": 1800.0, "ampSustain": 0.88, "ampRelease": 1800.0,
        "unisonVoices": "3", "unisonDetune": 0.20, "roomMix": 0.32, "tankMix": 0.56, "tankSize": 0.84,
        "tankDecay": 0.82, "tankGlide": 12.0, "tankSpin": 0.52, "stereoWidth": 1.56, "mod1Rate": "4 bars",
    }, [
        r("Mod 1", "bodyMorph", 0.42),
        r("Mod 1", "excPos", 0.26),
        r("Wheel", "morph", 0.74),
        r("Pressure", "wgDispersion", 0.42),
    ]),

    p("43-chladni-harmonic-cloud.json", "Chladni Harmonic Cloud", "Pads", {
        "excModel": "Bow", "excForce": 0.74, "excPos": 0.34, "excHardness": 0.50, "excNoiseAmt": 0.34,
        "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.32, "vpmShape": 0.28, "vpmToRes": 0.64,
        "vpmDirect": 0.24, "wgModel": "Bowed String", "wgDecay": 4800.0, "wgDamp": 0.30, "wgDispersion": 0.32,
        "wgNonlin": 0.28, "wgCoupling": 0.52, "resRouting": "Coupled", "bodyMaterial": "Chladni Plate",
        "bodyMorph": 0.34, "bodyInharm": 0.14, "bodyDecay": 3200.0, "bodyTilt": 0.18, "bodyLevel": 0.78,
        "formantMix": 0.48, "formantVowel": 0.42, "formantSkirt": 0.58, "filtModel": "Warm LP 24",
        "filtCutoff": 5400.0, "filtRes": 0.24, "filtDrive": 0.18, "ampAttack": 740.0, "ampDecay": 2000.0,
        "ampSustain": 0.86, "ampRelease": 1700.0, "unisonVoices": "5", "unisonDetune": 0.26,
        "roomMix": 0.30, "tankMix": 0.50, "tankSize": 0.80, "tankDecay": 0.78, "tankGlide": 7.0,
        "freeEgMode": "Loop", "freeEgLength": "4 Bars", "stereoWidth": 1.54,
    }, [
        r("Free 1", "excPos", 0.38),
        r("Free 3", "morph", 0.52),
        r("Free 4", "formantVowel", 0.44),
        r("Wheel", "bodyInharm", 0.42),
    ], SWELL_FREE),

    p("44-shimmer-tank-strings.json", "Shimmer Tank Strings", "Pads", {
        "excModel": "Bow", "excForce": 0.80, "excPos": 0.30, "excHardness": 0.52, "excNoiseAmt": 0.22,
        "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.24, "vpmToRes": 0.68, "vpmDirect": 0.26,
        "wgModel": "Bowed String", "wgDecay": 4600.0, "wgDamp": 0.36, "wgDispersion": 0.20, "wgNonlin": 0.32,
        "resRouting": "Series", "bodyMaterial": "Hollow Wood", "bodyMorph": 0.24, "bodyDecay": 2200.0,
        "bodyTilt": 0.08, "bodyLevel": 0.62, "formantMix": 0.28, "formantVowel": 0.24, "formantSkirt": 0.44,
        "filtModel": "Warm LP 24", "filtCutoff": 4200.0, "filtRes": 0.20, "filtDrive": 0.18,
        "ampAttack": 420.0, "ampDecay": 1400.0, "ampSustain": 0.88, "ampRelease": 1500.0,
        "unisonVoices": "5", "unisonDetune": 0.24, "roomMix": 0.28, "tankMix": 0.52, "tankSize": 0.82,
        "tankDecay": 0.80, "tankGlide": 12.0, "tankSpin": 0.44, "stereoWidth": 1.50, "mod1Rate": "2 bars",
    }, [
        r("Mod 1", "excPos", 0.22),
        r("Velocity", "filtCutoff", 0.28),
        r("Wheel", "tankMix", 0.34),
        r("Pressure", "wgNonlin", 0.36),
    ]),

    p("45-hollow-wood-atmosphere.json", "Hollow Wood Atmosphere", "Pads", {
        "excModel": "Breath", "excForce": 0.74, "excPos": 0.42, "excHardness": 0.40, "excNoiseAmt": 0.48,
        "excNoiseFreq": 1600.0, "excNoiseSkirt": 0.60, "vpmMode": "Feedback Osc", "vpmRatio": 0.0,
        "vpmIndex": 0.26, "vpmFeedback": 0.24, "vpmToRes": 0.58, "vpmDirect": 0.18, "subLevel": 0.24,
        "wgModel": "Single Reed", "wgDecay": 5200.0, "wgDamp": 0.48, "wgDispersion": 0.18, "wgNonlin": 0.32,
        "resRouting": "Coupled", "wgCoupling": 0.42, "bodyMaterial": "Hollow Wood", "bodyMorph": 0.36,
        "bodyDecay": 2800.0, "bodyTilt": -0.22, "bodyLevel": 0.74, "formantMix": 0.52, "formantVowel": 0.90,
        "formantShift": -6.0, "formantSkirt": 0.60, "filtModel": "Warm LP 24", "filtCutoff": 2400.0,
        "filtRes": 0.26, "filtDrive": 0.22, "ampAttack": 780.0, "ampDecay": 2200.0, "ampSustain": 0.88,
        "ampRelease": 1900.0, "roomMix": 0.34, "tankMix": 0.54, "tankSize": 0.86, "tankDecay": 0.82,
        "tankGlide": -12.0, "tankDamp": 0.54, "stereoWidth": 1.48, "mod1Rate": "4 bars",
    }, [
        r("Mod 1", "formantVowel", -0.40),
        r("Mod 1", "filtCutoff", 0.28),
        r("Wheel", "morph", 0.72),
        r("Pressure", "excNoiseAmt", 0.32),
    ]),

    p("46-quartz-aurora-swell.json", "Quartz Aurora Swell", "Pads", {
        "excModel": "Bow", "excForce": 0.72, "excPos": 0.22, "excHardness": 0.62, "excNoiseAmt": 0.32,
        "excNoiseFreq": 5400.0, "excNoiseSkirt": 0.68, "vpmMode": "Cross Phase", "vpmRatio": 24.0,
        "vpmIndex": 0.38, "vpmShape": 0.28, "vpmToRes": 0.64, "vpmDirect": 0.22, "wgModel": "Bowed String",
        "wgDecay": 5600.0, "wgDamp": 0.22, "wgDispersion": 0.44, "wgNonlin": 0.22, "resRouting": "Parallel",
        "bodyMaterial": "Quartz Rod", "bodyMorph": 0.32, "bodyInharm": 0.16, "bodyDecay": 3600.0,
        "bodyTilt": 0.30, "bodyLevel": 0.78, "formantMix": 0.38, "formantVowel": 0.34, "formantSkirt": 0.58,
        "filtModel": "Clean LP 24", "filtCutoff": 8600.0, "filtRes": 0.22, "filtDrive": 0.12,
        "ampAttack": 860.0, "ampDecay": 2200.0, "ampSustain": 0.88, "ampRelease": 2200.0,
        "unisonVoices": "3", "unisonDetune": 0.22, "roomMix": 0.32, "tankMix": 0.56, "tankSize": 0.84,
        "tankDecay": 0.82, "tankGlide": 7.0, "tankSpin": 0.56, "stereoWidth": 1.58, "mod1Rate": "4 bars",
    }, [
        r("Mod 1", "bodyMorph", 0.46),
        r("Mod 1", "formantShift", 0.24),
        r("Wheel", "morph", 0.76),
        r("Pressure", "vpmIndex", 0.36),
    ]),

    p("47-velvet-bell-horizon.json", "Velvet Bell Horizon", "Pads", {
        "excModel": "Mallet", "excForce": 0.76, "excPos": 0.30, "excHardness": 0.54, "excNoiseAmt": 0.26,
        "excBurstMs": 42.0, "vpmMode": "VPM Fold", "vpmRatio": 19.0, "vpmIndex": 0.32, "vpmShape": 0.24,
        "vpmToRes": 0.66, "vpmDirect": 0.24, "wgModel": "Pluck String", "wgDecay": 5200.0, "wgDamp": 0.32,
        "wgDispersion": 0.32, "wgNonlin": 0.22, "wgCoupling": 0.46, "resRouting": "Coupled",
        "bodyMaterial": "Bowed Bell", "bodyMorph": 0.26, "bodyDecay": 3800.0, "bodyTilt": 0.14, "bodyLevel": 0.78,
        "formantMix": 0.40, "formantVowel": 0.52, "formantSkirt": 0.52, "filtModel": "Warm LP 24",
        "filtCutoff": 5200.0, "filtRes": 0.22, "filtDrive": 0.16, "ampAttack": 360.0, "ampDecay": 1800.0,
        "ampSustain": 0.84, "ampRelease": 1800.0, "roomMix": 0.30, "tankMix": 0.54, "tankSize": 0.80,
        "tankDecay": 0.80, "tankGlide": 12.0, "stereoWidth": 1.52, "mod1Rate": "4 bars",
    }, [
        r("Mod 1", "formantVowel", 0.36),
        r("Velocity", "excHardness", 0.32),
        r("Wheel", "wgCoupling", 0.48),
        r("Pressure", "tankMix", 0.32),
    ]),

    p("48-obsidian-sub-chamber.json", "Obsidian Sub Chamber", "Pads", {
        "excModel": "Breath", "excForce": 0.78, "excPos": 0.34, "excHardness": 0.46, "excNoiseAmt": 0.42,
        "excNoiseFreq": 1400.0, "excNoiseSkirt": 0.64, "vpmMode": "Feedback Osc", "vpmRatio": 0.0,
        "vpmIndex": 0.34, "vpmFeedback": 0.34, "vpmShape": 0.36, "vpmToRes": 0.68, "vpmDirect": 0.24,
        "subLevel": 0.42, "subWarmth": 0.32, "wgModel": "Metal Tube", "wgDecay": 6200.0, "wgDamp": 0.44,
        "wgDispersion": 0.42, "wgNonlin": 0.38, "resRouting": "Coupled", "wgCoupling": -0.44,
        "bodyMaterial": "Steel Sheet", "bodyMorph": 0.44, "bodyInharm": -0.20, "bodyDecay": 3400.0,
        "bodyTilt": -0.26, "bodyLevel": 0.68, "formantMix": 0.46, "formantVowel": 0.68, "formantShift": -8.0,
        "formantSkirt": 0.60, "filtModel": "Notch", "filtCutoff": 1100.0, "filtRes": 0.54, "filtDrive": 0.28,
        "ampAttack": 680.0, "ampDecay": 2200.0, "ampSustain": 0.90, "ampRelease": 2000.0, "roomMix": 0.32,
        "tankMix": 0.56, "tankSize": 0.88, "tankDecay": 0.84, "tankGlide": -12.0, "tankDamp": 0.56,
        "stereoWidth": 1.54, "mod1Rate": "4 bars", "outputGain": -1.5,
    }, [
        r("Mod 1", "filtCutoff", 0.52),
        r("Mod 1", "wgDispersion", 0.30),
        r("Wheel", "morph", 0.76),
        r("Pressure", "vpmFeedback", 0.42),
    ]),

    p("49-cerise-glass-choir.json", "Cerise Glass Choir", "Pads", {
        "excModel": "Breath", "excForce": 0.76, "excPos": 0.30, "excHardness": 0.52, "excNoiseAmt": 0.38,
        "excNoiseFreq": 3400.0, "excNoiseSkirt": 0.66, "vpmMode": "Cross Phase", "vpmRatio": 12.0,
        "vpmIndex": 0.30, "vpmShape": 0.26, "vpmToRes": 0.66, "vpmDirect": 0.26, "wgModel": "Bowed String",
        "wgDecay": 5000.0, "wgDamp": 0.28, "wgDispersion": 0.28, "wgNonlin": 0.24, "wgCoupling": 0.42,
        "resRouting": "Coupled", "bodyMaterial": "Glass Plate", "bodyMorph": 0.34, "bodyDecay": 3200.0,
        "bodyTilt": 0.20, "bodyLevel": 0.74, "formantMix": 0.68, "formantVowel": 0.24, "formantSkirt": 0.68,
        "filtModel": "Warm LP 24", "filtCutoff": 6200.0, "filtRes": 0.22, "filtDrive": 0.16,
        "ampAttack": 540.0, "ampDecay": 1800.0, "ampSustain": 0.88, "ampRelease": 1600.0,
        "unisonVoices": "3", "unisonDetune": 0.22, "roomMix": 0.30, "tankMix": 0.52, "tankSize": 0.80,
        "tankDecay": 0.80, "tankGlide": 12.0, "tankSpin": 0.48, "stereoWidth": 1.54,
        "mod1Rate": "4 bars", "mod2On": True, "mod2Rate": "2 bars",
    }, [
        r("Mod 1", "formantVowel", 0.44),
        r("Mod 2", "bodyMorph", 0.38),
        r("Wheel", "morph", 0.78),
        r("Pressure", "filtCutoff", 0.34),
        r("Slide", "formantShift", 0.36),
    ]),

    # ---- 50..57: Expressive Leads, Reeds, Brass & MPE Solos ----
    p("50-breath-reed-solo.json", "Breath Reed Solo", "Leads", {
        "excModel": "Breath", "excForce": 0.80, "excPos": 0.32, "excHardness": 0.62, "excNoiseAmt": 0.30,
        "excNoiseFreq": 2800.0, "excNoiseSkirt": 0.62, "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.26,
        "vpmShape": 0.24, "vpmToRes": 0.62, "vpmDirect": 0.22, "wgModel": "Single Reed", "wgDecay": 2600.0,
        "wgDamp": 0.36, "wgDispersion": 0.16, "wgNonlin": 0.48, "resRouting": "Series",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.22, "bodyDecay": 1100.0, "bodyLevel": 0.56,
        "formantMix": 0.46, "formantVowel": 0.28, "formantSkirt": 0.56, "filtModel": "Warm LP 24",
        "filtCutoff": 3800.0, "filtRes": 0.26, "filtDrive": 0.24, "filtEnvAmt": 0.32,
        "ampAttack": 18.0, "ampDecay": 680.0, "ampSustain": 0.84, "ampRelease": 280.0,
        "voiceMode": "Legato", "glideMs": 36.0, "roomMix": 0.24, "tankMix": 0.24, "tankSize": 0.54,
        "tankDecay": 0.56, "mod1Rate": "1/8", "mod1Mode": "Free", "mod1Hz": 5.2,
    }, [
        r("Pressure", "excForce", 0.36),
        r("Pressure", "wgNonlin", 0.42),
        r("Slide", "excPos", 0.44),
        r("Mod 1", "formantShift", 0.18, via="Wheel"),
        r("Velocity", "filtCutoff", 0.34),
    ]),

    p("51-muted-brass-flare.json", "Muted Brass Flare", "Leads", {
        "excModel": "Breath", "excForce": 0.82, "excPos": 0.26, "excHardness": 0.68, "excNoiseAmt": 0.24,
        "excNoiseFreq": 3400.0, "vpmMode": "Feedback Osc", "vpmRatio": 12.0, "vpmIndex": 0.34,
        "vpmFeedback": 0.28, "vpmShape": 0.32, "vpmToRes": 0.68, "vpmDirect": 0.26, "wgModel": "Brass Lip",
        "wgDecay": 2400.0, "wgDamp": 0.34, "wgDispersion": 0.22, "wgNonlin": 0.56, "resRouting": "Series",
        "bodyMaterial": "Steel Sheet", "bodyMorph": 0.18, "bodyDecay": 950.0, "bodyLevel": 0.52,
        "formantMix": 0.54, "formantVowel": 0.36, "formantSkirt": 0.66, "filtModel": "Warm LP 24",
        "filtCutoff": 3200.0, "filtRes": 0.30, "filtDrive": 0.30, "filtEnvAmt": 0.44,
        "ampAttack": 22.0, "ampDecay": 640.0, "ampSustain": 0.86, "ampRelease": 260.0, "modEnvAttack": 28.0,
        "voiceMode": "Legato", "glideMs": 32.0, "roomMix": 0.24, "tankMix": 0.22, "tankSize": 0.56,
        "tankDecay": 0.56,
    }, [
        r("Velocity", "excHardness", 0.38),
        r("Velocity", "filtCutoff", 0.36),
        r("Pressure", "wgNonlin", 0.46),
        r("Wheel", "formantVowel", 0.48),
        r("Mod Env", "vpmIndex", 0.30),
    ]),

    p("52-cyber-cello-mpe.json", "Cyber Cello MPE", "Leads", {
        "excModel": "Bow", "excForce": 0.82, "excPos": 0.28, "excHardness": 0.58, "excNoiseAmt": 0.26,
        "excNoiseFreq": 2600.0, "excNoiseSkirt": 0.60, "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.30,
        "vpmShape": 0.32, "vpmToRes": 0.66, "vpmDirect": 0.24, "wgModel": "Bowed String", "wgDecay": 3400.0,
        "wgDamp": 0.34, "wgDispersion": 0.24, "wgNonlin": 0.44, "wgCoupling": 0.44, "resRouting": "Coupled",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.32, "bodyDecay": 1600.0, "bodyLevel": 0.68,
        "formantMix": 0.36, "formantVowel": 0.44, "formantSkirt": 0.54, "filtModel": "Warm LP 24",
        "filtCutoff": 4200.0, "filtRes": 0.26, "filtDrive": 0.24, "filtEnvAmt": 0.28,
        "ampAttack": 36.0, "ampDecay": 840.0, "ampSustain": 0.88, "ampRelease": 420.0, "voiceMode": "Poly",
        "glideMs": 28.0, "roomMix": 0.28, "tankMix": 0.28, "tankSize": 0.60, "tankDecay": 0.60,
        "stereoWidth": 1.32,
    }, [
        r("Pressure", "wgNonlin", 0.52),
        r("Pressure", "vpmShape", 0.44),
        r("Slide", "excPos", 0.48),
        r("Slide", "wgDispersion", 0.44),
        r("Wheel", "morph", 0.78),
    ]),

    p("53-sync-vpm-screamer.json", "Sync VPM Screamer", "Leads", {
        "excModel": "Pick", "excForce": 0.88, "excPos": 0.18, "excHardness": 0.82, "excNoiseAmt": 0.18,
        "vpmMode": "Ring Sync", "vpmRatio": 19.0, "vpmIndex": 0.64, "vpmFeedback": 0.38, "vpmShape": 0.62,
        "vpmToRes": 0.80, "vpmDirect": 0.58, "wgModel": "Metal Tube", "wgDecay": 2600.0, "wgDamp": 0.24,
        "wgDispersion": 0.42, "wgNonlin": 0.56, "resRouting": "Parallel", "bodyMaterial": "Steel Sheet",
        "bodyMorph": 0.30, "bodyDecay": 1100.0, "bodyLevel": 0.64, "formantMix": 0.38, "formantVowel": 0.32,
        "formantSkirt": 0.64, "filtModel": "Scream LP 18", "filtCutoff": 3200.0, "filtRes": 0.42,
        "filtDrive": 0.44, "filtEnvAmt": 0.42, "ampAttack": 3.0, "ampDecay": 680.0, "ampSustain": 0.86,
        "ampRelease": 280.0, "voiceMode": "Legato", "glideMs": 42.0, "unisonVoices": "3", "unisonDetune": 0.24,
        "roomMix": 0.18, "tankMix": 0.26, "tankSize": 0.58, "tankDecay": 0.58, "stereoWidth": 1.36,
        "outputGain": 2.0,
    }, [
        r("Wheel", "morph", 0.82),
        r("Wheel", "vpmRatio", 0.50),
        r("Velocity", "filtCutoff", 0.34),
        r("Pressure", "vpmIndex", 0.40),
        r("Mod Env", "vpmShape", 0.28),
    ]),

    p("54-flute-glass-lead.json", "Flute Glass Lead", "Leads", {
        "excModel": "Breath", "excForce": 0.76, "excPos": 0.36, "excHardness": 0.56, "excNoiseAmt": 0.40,
        "excNoiseFreq": 3800.0, "excNoiseSkirt": 0.68, "vpmMode": "Cross Phase", "vpmRatio": 12.0,
        "vpmIndex": 0.20, "vpmToRes": 0.58, "vpmDirect": 0.18, "wgModel": "Open Bore", "wgDecay": 2800.0,
        "wgDamp": 0.30, "wgDispersion": 0.20, "wgNonlin": 0.26, "resRouting": "Coupled", "wgCoupling": 0.36,
        "bodyMaterial": "Quartz Rod", "bodyMorph": 0.24, "bodyDecay": 1650.0, "bodyTilt": 0.20, "bodyLevel": 0.64,
        "formantMix": 0.32, "formantVowel": 0.26, "formantSkirt": 0.52, "filtModel": "Clean LP 24",
        "filtCutoff": 7400.0, "filtRes": 0.18, "filtDrive": 0.12, "ampAttack": 28.0, "ampDecay": 780.0,
        "ampSustain": 0.84, "ampRelease": 460.0, "voiceMode": "Legato", "glideMs": 30.0, "roomMix": 0.30,
        "tankMix": 0.32, "tankSize": 0.62, "tankDecay": 0.62, "tankGlide": 12.0, "stereoWidth": 1.38,
        "mod1Rate": "1/8", "mod1Mode": "Free", "mod1Hz": 4.8,
    }, [
        r("Velocity", "excNoiseAmt", 0.30),
        r("Pressure", "excForce", 0.34),
        r("Mod 1", "excPos", 0.22, via="Wheel"),
        r("Slide", "formantVowel", 0.44),
    ]),

    p("55-metallic-bow-siren.json", "Metallic Bow Siren", "Leads", {
        "excModel": "Bow", "excForce": 0.84, "excPos": 0.20, "excHardness": 0.76, "excNoiseAmt": 0.28,
        "vpmMode": "Cross Phase", "vpmRatio": 19.0, "vpmIndex": 0.48, "vpmShape": 0.44, "vpmToRes": 0.74,
        "vpmDirect": 0.32, "wgModel": "Metal Tube", "wgDecay": 4200.0, "wgDamp": 0.22, "wgDispersion": 0.62,
        "wgNonlin": 0.50, "wgCoupling": 0.52, "resRouting": "Coupled", "bodyMaterial": "Glass Plate",
        "bodyMorph": 0.42, "bodyInharm": 0.26, "bodyDecay": 2200.0, "bodyLevel": 0.68, "formantMix": 0.44,
        "formantVowel": 0.80, "formantSkirt": 0.68, "filtModel": "Warm LP 24", "filtCutoff": 6400.0,
        "filtRes": 0.32, "filtDrive": 0.28, "ampAttack": 42.0, "ampDecay": 920.0, "ampSustain": 0.88,
        "ampRelease": 640.0, "voiceMode": "Legato", "glideMs": 64.0, "unisonVoices": "2", "unisonDetune": 0.20,
        "roomMix": 0.26, "tankMix": 0.42, "tankSize": 0.72, "tankDecay": 0.72, "tankGlide": 7.0,
        "stereoWidth": 1.46,
    }, [
        r("Pressure", "wgDispersion", 0.42),
        r("Wheel", "morph", 0.78),
        r("Slide", "formantShift", 0.44),
        r("Mod 1", "vpmIndex", 0.28),
    ]),

    p("56-formant-talk-lead.json", "Formant Talk Lead", "Leads", {
        "excModel": "Breath", "excForce": 0.82, "excPos": 0.28, "excHardness": 0.66, "excNoiseAmt": 0.24,
        "vpmMode": "Feedback Osc", "vpmRatio": 12.0, "vpmIndex": 0.44, "vpmFeedback": 0.38, "vpmShape": 0.46,
        "vpmToRes": 0.72, "vpmDirect": 0.38, "wgModel": "Single Reed", "wgDecay": 2400.0, "wgDamp": 0.32,
        "wgDispersion": 0.22, "wgNonlin": 0.48, "resRouting": "Series", "bodyMaterial": "Hollow Wood",
        "bodyMorph": 0.26, "bodyDecay": 1100.0, "bodyLevel": 0.54, "formantMix": 0.84, "formantVowel": 0.14,
        "formantSkirt": 0.82, "filtModel": "Warm LP 24", "filtCutoff": 4800.0, "filtRes": 0.28,
        "filtDrive": 0.28, "ampAttack": 12.0, "ampDecay": 680.0, "ampSustain": 0.86, "ampRelease": 320.0,
        "voiceMode": "Legato", "glideMs": 34.0, "roomMix": 0.22, "tankMix": 0.26, "tankSize": 0.56,
        "tankDecay": 0.58, "mod1Rate": "1 bar",
    }, [
        r("Mod 1", "formantVowel", 0.56),
        r("Velocity", "formantSkirt", 0.26),
        r("Wheel", "formantShift", 0.48),
        r("Pressure", "vpmFeedback", 0.42),
    ]),

    p("57-catenary-anthem-lead.json", "Catenary Anthem Lead", "Leads", {
        "excModel": "Bow", "excForce": 0.84, "excPos": 0.24, "excHardness": 0.72, "excNoiseAmt": 0.20,
        "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.42, "vpmFeedback": 0.28, "vpmShape": 0.44,
        "vpmToRes": 0.74, "vpmDirect": 0.42, "subLevel": 0.24, "wgModel": "Pluck String", "wgDecay": 3200.0,
        "wgDamp": 0.26, "wgDispersion": 0.34, "wgNonlin": 0.38, "wgCoupling": 0.42, "resRouting": "Coupled",
        "bodyMaterial": "Glass Plate", "bodyMorph": 0.32, "bodyDecay": 1800.0, "bodyTilt": 0.22, "bodyLevel": 0.66,
        "formantMix": 0.36, "formantVowel": 0.28, "formantSkirt": 0.54, "filtModel": "Warm LP 24",
        "filtCutoff": 5600.0, "filtRes": 0.28, "filtDrive": 0.30, "filtEnvAmt": 0.36,
        "ampAttack": 5.0, "ampDecay": 780.0, "ampSustain": 0.86, "ampRelease": 420.0, "voiceMode": "Legato",
        "glideMs": 30.0, "unisonVoices": "3", "unisonDetune": 0.24, "roomMix": 0.24, "tankMix": 0.32,
        "tankSize": 0.64, "tankDecay": 0.64, "tankGlide": 12.0, "stereoWidth": 1.44, "outputGain": -1.5,
    }, [
        r("Velocity", "filtCutoff", 0.32),
        r("Wheel", "morph", 0.76),
        r("Pressure", "wgDispersion", 0.38),
        r("Mod 1", "excPos", 0.22, via="Wheel"),
    ]),

    # ---- 58..73: 1-Bar, 2-Bar & 4-Bar Tempo-Synced Physical Sequencer Grooves ----
    p("58-berlin-1bar-pulse.json", "Berlin 1-Bar Pulse", "Sequences", {
        "excModel": "Breath", "excForce": 0.84, "excPos": 0.26, "excHardness": 0.64, "excNoiseAmt": 0.28,
        "excNoiseFreq": 2600.0, "excNoiseSkirt": 0.62, "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.36,
        "vpmShape": 0.32, "vpmToRes": 0.74, "vpmDirect": 0.30, "subLevel": 0.28, "wgModel": "Open Bore",
        "wgDecay": 1400.0, "wgDamp": 0.38, "wgDispersion": 0.26, "wgNonlin": 0.36, "resRouting": "Coupled",
        "wgCoupling": 0.44, "bodyMaterial": "Hollow Wood", "bodyMorph": 0.28, "bodyDecay": 720.0, "bodyLevel": 0.74,
        "formantMix": 0.42, "formantVowel": 0.46, "formantSkirt": 0.60, "filtModel": "Warm LP 24",
        "filtCutoff": 1100.0, "filtRes": 0.38, "filtDrive": 0.30, "filtEnvAmt": 0.18,
        "ampAttack": 3.0, "ampDecay": 600.0, "ampSustain": 0.94, "ampRelease": 320.0,
        "roomMix": 0.24, "tankMix": 0.26, "tankSize": 0.62, "tankDecay": 0.68, "stereoWidth": 1.38,
        "mod1On": True, "mod1Rate": "1 bar", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "1 bar", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "mod3On": True, "mod3Rate": "2 bars", "mod3Shape": "Sine", "mod3Mode": "Retrig",
        "mod4On": True, "mod4Rate": "1 bar", "mod4Shape": "Custom", "mod4Mode": "Retrig",
    }, [
        r("Mod 1", "filtCutoff", 0.56),
        r("Mod 1", "outputGain", 0.34),
        r("Mod 2", "bodyTune", 0.50),
        r("Mod 3", "formantVowel", 0.34),
        r("Mod 4", "tankMix", 0.48),
    ], make_free(), make_curves(
        l1=pluck_seq([1.0, 0.0, 0.55, 0.85, 0.0, 0.70, 0.95, 0.40, 0.90, 0.0, 0.60, 0.80, 0.45, 0.95, 0.0, 0.65], -0.66),
        l2=pitch_seq([0, 0, 7, 3, 0, 12, 7, 5, 0, 3, 7, 10, 7, 5, 3, 0], 12.0),
        l4=smooth_arc([-0.9, -0.9, -0.9, -0.9, -0.9, -0.9, 0.95, 0.45], "smooth"),
    )),

    p("59-acid-1bar-squelch.json", "Acid 1-Bar Squelch", "Sequences", {
        "excModel": "Breath", "excForce": 0.86, "excPos": 0.22, "excHardness": 0.72, "excNoiseAmt": 0.16,
        "vpmMode": "Feedback Osc", "vpmRatio": 12.0, "vpmIndex": 0.48, "vpmFeedback": 0.42, "vpmShape": 0.48,
        "vpmToRes": 0.78, "vpmDirect": 0.40, "subLevel": 0.46, "wgModel": "Brass Lip", "wgDecay": 1600.0,
        "wgDamp": 0.34, "wgDispersion": 0.24, "wgNonlin": 0.58, "resRouting": "Parallel",
        "bodyMaterial": "Stretched Latex", "bodyMorph": 0.34, "bodyDecay": 480.0, "bodyLevel": 0.54,
        "formantMix": 0.26, "formantVowel": 0.24, "formantSkirt": 0.62, "filtModel": "Scream LP 18",
        "filtCutoff": 620.0, "filtRes": 0.58, "filtDrive": 0.44, "filtEnvAmt": 0.20,
        "ampAttack": 2.0, "ampDecay": 500.0, "ampSustain": 0.94, "ampRelease": 220.0,
        "voiceMode": "Legato", "glideMs": 28.0, "roomMix": 0.16, "tankMix": 0.16, "tankDecay": 0.52,
        "mod1On": True, "mod1Rate": "1 bar", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "1 bar", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "freeEgMode": "Loop", "freeEgLength": "1 Bar",
    }, [
        r("Mod 1", "filtCutoff", 0.64),
        r("Mod 1", "outputGain", 0.30),
        r("Mod 2", "bodyTune", 0.50),
        r("Mod 2", "vpmRatio", 0.25),
        r("Free 1", "filtRes", 0.24),
    ], make_free(
        f1=smooth_arc([-0.5, 0.4, -0.3, 0.85, -0.4, 0.5, 0.9, -0.2], "line"),
    ), make_curves(
        l1=pluck_seq([1.0, 0.45, 0.0, 0.92, 0.50, 0.0, 1.0, 0.60, 0.0, 0.88, 0.40, 0.96, 0.0, 0.72, 0.55, 0.85], -0.72),
        l2=pitch_seq([0, 0, 12, 0, 3, 7, 12, 10, 0, 0, 7, 5, 3, 0, 10, 7], 12.0),
    )),

    p("60-euclidean-1bar-latex.json", "Euclidean 1-Bar Latex", "Sequences", {
        "excModel": "Scrape", "excForce": 0.88, "excPos": 0.34, "excHardness": 0.74, "excNoiseAmt": 0.36,
        "excNoiseFreq": 3800.0, "excNoiseSkirt": 0.72, "vpmMode": "VPM Fold", "vpmRatio": 14.0, "vpmIndex": 0.44,
        "vpmShape": 0.52, "vpmToRes": 0.76, "vpmDirect": 0.30, "wgModel": "Open Bore", "wgDecay": 780.0,
        "wgDamp": 0.34, "wgDispersion": 0.42, "wgNonlin": 0.48, "resRouting": "Coupled", "wgCoupling": 0.56,
        "bodyMaterial": "Stretched Latex", "bodyMorph": 0.24, "bodyInharm": 0.26, "bodyDecay": 560.0, "bodyLevel": 0.84,
        "formantMix": 0.44, "formantVowel": 0.36, "formantSkirt": 0.68, "filtModel": "Warm LP 24",
        "filtCutoff": 1800.0, "filtRes": 0.36, "filtDrive": 0.30, "ampAttack": 2.0, "ampDecay": 500.0,
        "ampSustain": 0.92, "ampRelease": 260.0, "roomMix": 0.24, "tankMix": 0.22, "tankSize": 0.44,
        "tankDecay": 0.54, "stereoWidth": 1.42,
        "mod1On": True, "mod1Rate": "1 bar", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "1 bar", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "freeEgMode": "Ping-Pong", "freeEgLength": "3/2 Bar",
    }, [
        r("Mod 1", "filtCutoff", 0.54),
        r("Mod 1", "outputGain", 0.36),
        r("Mod 2", "bodyInharm", 0.52),
        r("Mod 2", "bodyTune", 0.50),
        r("Free 1", "excPos", 0.48),
    ], RHYTHMIC_FREE, make_curves(
        # 5-over-16 + ghost Euclidean club pulse
        l1=pluck_seq([1.0, 0.0, 0.0, 0.90, 0.0, 0.45, 0.95, 0.0, 0.0, 0.88, 0.0, 0.50, 0.96, 0.0, 0.68, 0.0], -0.74),
        l2=pitch_seq([0, 0, 0, 7, 7, 5, 12, 12, 12, 3, 3, 5, 10, 10, 7, 0], 12.0),
    )),

    p("61-koto-1bar-arp.json", "Koto 1-Bar Arp", "Sequences", {
        "excModel": "Bow", "excForce": 0.78, "excPos": 0.16, "excHardness": 0.76, "excNoiseAmt": 0.22,
        "excNoiseFreq": 5200.0, "vpmMode": "Cross Phase", "vpmRatio": 12.0, "vpmIndex": 0.32, "vpmShape": 0.26,
        "vpmToRes": 0.70, "vpmDirect": 0.32, "wgModel": "Pluck String", "wgDecay": 2200.0, "wgDamp": 0.28,
        "wgDispersion": 0.48, "wgNonlin": 0.24, "resRouting": "Coupled", "wgCoupling": 0.38,
        "bodyMaterial": "Quartz Rod", "bodyMorph": 0.26, "bodyInharm": 0.08, "bodyDecay": 1400.0, "bodyTilt": 0.22,
        "bodyLevel": 0.80, "formantMix": 0.24, "formantVowel": 0.22, "formantSkirt": 0.48,
        "filtModel": "Clean LP 24", "filtCutoff": 3200.0, "filtRes": 0.24, "filtDrive": 0.14,
        "ampAttack": 2.0, "ampDecay": 700.0, "ampSustain": 0.92, "ampRelease": 460.0,
        "roomMix": 0.28, "tankMix": 0.32, "tankSize": 0.60, "tankDecay": 0.64, "tankGlide": 12.0,
        "stereoWidth": 1.44,
        "mod1On": True, "mod1Rate": "1 bar", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "1 bar", "mod2Shape": "Custom", "mod2Mode": "Retrig",
    }, [
        r("Mod 1", "filtCutoff", 0.48),
        r("Mod 1", "outputGain", 0.32),
        r("Mod 2", "bodyTune", 0.50),
        r("Velocity", "wgDispersion", 0.28),
    ], make_free(), make_curves(
        l1=pluck_seq([1.0, 0.72, 0.90, 0.64, 0.96, 0.70, 0.86, 0.76], -0.60),
        l2=pitch_seq([0, 2, 5, 7, 10, 12, 7, 5], 12.0),
    )),

    p("62-dub-2bar-chord-skank.json", "Dub 2-Bar Chord Skank", "Sequences", {
        "excModel": "Breath", "excForce": 0.78, "excPos": 0.34, "excHardness": 0.54, "excNoiseAmt": 0.32,
        "excNoiseFreq": 2000.0, "excNoiseSkirt": 0.56, "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.30,
        "vpmShape": 0.24, "vpmToRes": 0.66, "vpmDirect": 0.28, "wgModel": "Open Bore", "wgDecay": 1800.0,
        "wgDamp": 0.44, "wgDispersion": 0.22, "wgNonlin": 0.32, "resRouting": "Coupled", "wgCoupling": 0.46,
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.38, "bodyDecay": 1150.0, "bodyLevel": 0.74,
        "formantMix": 0.46, "formantVowel": 0.60, "formantShift": -3.0, "formantSkirt": 0.56,
        "filtModel": "Warm LP 24", "filtCutoff": 980.0, "filtRes": 0.36, "filtDrive": 0.26,
        "ampAttack": 4.0, "ampDecay": 700.0, "ampSustain": 0.94, "ampRelease": 640.0,
        "roomMix": 0.30, "tankMix": 0.34, "tankSize": 0.78, "tankDecay": 0.78, "tankGlide": 7.0,
        "tankDamp": 0.50, "stereoWidth": 1.48,
        "mod1On": True, "mod1Rate": "2 bars", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "2 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "mod3On": True, "mod3Rate": "4 bars", "mod3Shape": "Sine", "mod3Mode": "Retrig",
    }, [
        r("Mod 1", "filtCutoff", 0.58),
        r("Mod 1", "outputGain", 0.36),
        r("Mod 2", "tankMix", 0.56),
        r("Mod 3", "formantVowel", 0.42),
    ], make_free(), make_curves(
        # 2-bar dub offbeat chord stabs (16 eighth-note slots across 2 bars)
        l1=pluck_seq([0.0, 0.95, 0.0, 0.65, 0.0, 0.92, 0.55, 0.0, 0.0, 0.98, 0.0, 0.72, 0.0, 0.90, 0.0, 0.82], -0.68),
        l2=smooth_arc([-0.8, -0.8, -0.6, -0.8, -0.8, -0.5, 0.2, -0.7, -0.8, -0.7, -0.6, -0.8, -0.5, 0.95, 0.85, 0.2], "smooth"),
    )),

    p("63-neuro-2bar-talk-step.json", "Neuro 2-Bar Talk Step", "Sequences", {
        "excModel": "Bow", "excForce": 0.86, "excPos": 0.24, "excHardness": 0.68, "excNoiseAmt": 0.22,
        "vpmMode": "VPM Fold", "vpmRatio": 0.0, "vpmIndex": 0.50, "vpmFeedback": 0.38, "vpmShape": 0.50,
        "vpmToRes": 0.76, "vpmDirect": 0.48, "subLevel": 0.62, "subOctave": "-1 Oct", "subWarmth": 0.30,
        "wgModel": "Bowed String", "wgDecay": 2800.0, "wgDamp": 0.30, "wgDispersion": 0.34, "wgNonlin": 0.62,
        "resRouting": "Coupled", "wgCoupling": 0.44, "bodyMaterial": "Steel Sheet", "bodyMorph": 0.30,
        "bodyDecay": 820.0, "bodyLevel": 0.58, "formantMix": 0.78, "formantVowel": 0.16, "formantShift": -3.0,
        "formantSkirt": 0.78, "filtModel": "Warm LP 24", "filtCutoff": 1450.0, "filtRes": 0.36, "filtDrive": 0.44,
        "ampAttack": 4.0, "ampDecay": 700.0, "ampSustain": 0.95, "ampRelease": 260.0, "voiceMode": "Legato",
        "glideMs": 34.0, "unisonVoices": "3", "unisonDetune": 0.28, "roomMix": 0.14, "tankMix": 0.10,
        "stereoWidth": 1.38,
        "mod1On": True, "mod1Rate": "2 bars", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "2 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "mod3On": True, "mod3Rate": "2 bars", "mod3Shape": "Custom", "mod3Mode": "Retrig",
    }, [
        r("Mod 1", "filtCutoff", 0.54),
        r("Mod 1", "vpmIndex", 0.40),
        r("Mod 2", "formantVowel", 0.68),
        r("Mod 3", "formantShift", 0.42),
    ], make_free(), make_curves(
        l1=pluck_seq([1.0, 0.0, 0.75, 0.90, 0.0, 0.85, 0.55, 0.95, 0.80, 0.0, 0.95, 0.60, 0.92, 0.78, 0.0, 1.0], -0.50),
        l2=smooth_arc([-0.8, 0.6, -0.3, 0.9, 0.2, -0.7, 0.8, -0.4, 0.5, -0.8, 0.95, 0.1, -0.6, 0.7, -0.2, 0.85], "smooth"),
        l3=smooth_arc([-0.4, 0.3, 0.6, -0.2, -0.6, 0.5, 0.8, -0.3], "line"),
    )),

    p("64-chrome-2bar-polyrhythm.json", "Chrome 2-Bar Polyrhythm", "Sequences", {
        "excModel": "Scrape", "excForce": 0.86, "excPos": 0.22, "excHardness": 0.80, "excNoiseAmt": 0.34,
        "excNoiseFreq": 5200.0, "excNoiseSkirt": 0.74, "vpmMode": "Ring Sync", "vpmRatio": 14.0, "vpmIndex": 0.48,
        "vpmShape": 0.44, "vpmToRes": 0.76, "vpmDirect": 0.36, "wgModel": "Metal Tube", "wgDecay": 1500.0,
        "wgDamp": 0.26, "wgDispersion": 0.52, "wgNonlin": 0.42, "resRouting": "Coupled", "wgCoupling": -0.50,
        "bodyMaterial": "Chladni Plate", "bodyMorph": 0.38, "bodyInharm": 0.22, "bodyDecay": 980.0, "bodyLevel": 0.78,
        "formantMix": 0.44, "formantVowel": 0.64, "formantSkirt": 0.68, "filtModel": "Morph 12",
        "filtCutoff": 1900.0, "filtRes": 0.36, "filtDrive": 0.18, "ampAttack": 2.0, "ampDecay": 600.0,
        "ampSustain": 0.92, "ampRelease": 320.0, "roomMix": 0.24, "tankMix": 0.28, "tankSize": 0.58,
        "tankDecay": 0.62, "stereoWidth": 1.46,
        "mod1On": True, "mod1Rate": "2 bars", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "2 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "freeEgMode": "Ping-Pong", "freeEgLength": "3/2 Bar",
    }, [
        r("Mod 1", "filtCutoff", 0.52),
        r("Mod 1", "outputGain", 0.34),
        r("Mod 2", "vpmRatio", 0.42),
        r("Free 1", "excPos", 0.46),
        r("Free 3", "morph", 0.54),
    ], RHYTHMIC_FREE, make_curves(
        l1=pluck_seq([1.0, 0.0, 0.65, 0.92, 0.0, 0.78, 0.0, 0.96, 0.55, 0.0, 0.88, 0.0, 0.94, 0.60, 0.85, 0.0], -0.68),
        l2=pitch_seq([0, 7, 12, 5, 0, 12, 7, 10, 3, 7, 12, 14, 7, 5, 3, 0], 14.0),
    )),

    p("65-glass-2bar-marimba-run.json", "Glass 2-Bar Marimba Run", "Sequences", {
        "excModel": "Bow", "excForce": 0.78, "excPos": 0.32, "excHardness": 0.64, "excNoiseAmt": 0.18,
        "vpmMode": "Cross Phase", "vpmRatio": 12.0, "vpmIndex": 0.26, "vpmShape": 0.18, "vpmToRes": 0.64,
        "vpmDirect": 0.26, "wgModel": "Pluck String", "wgDecay": 1800.0, "wgDamp": 0.34, "wgDispersion": 0.22,
        "wgNonlin": 0.18, "resRouting": "Parallel", "bodyMaterial": "Marimba Bar", "bodyMorph": 0.34,
        "bodyInharm": 0.04, "bodyDecay": 1450.0, "bodyTilt": 0.18, "bodyLevel": 0.88, "formantMix": 0.24,
        "formantVowel": 0.26, "formantSkirt": 0.44, "filtModel": "Clean LP 24", "filtCutoff": 3400.0,
        "filtRes": 0.18, "filtDrive": 0.12, "ampAttack": 2.0, "ampDecay": 700.0, "ampSustain": 0.92,
        "ampRelease": 460.0, "roomMix": 0.28, "tankMix": 0.28, "tankSize": 0.56, "tankDecay": 0.60,
        "stereoWidth": 1.38,
        "mod1On": True, "mod1Rate": "2 bars", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "2 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
    }, [
        r("Mod 1", "filtCutoff", 0.46),
        r("Mod 1", "outputGain", 0.30),
        r("Mod 2", "bodyTune", 0.5833),
        r("Wheel", "morph", 0.68),
    ], make_free(), make_curves(
        # 2-bar luminous minor-9th marimba & glass run (16 eighth-note melodic steps)
        l1=pluck_seq([1.0, 0.76, 0.88, 0.72, 0.96, 0.78, 0.86, 0.70, 0.98, 0.74, 0.90, 0.80, 0.94, 0.72, 0.84, 0.68], -0.58),
        l2=pitch_seq([0, 3, 7, 10, 14, 10, 7, 3, 0, 5, 7, 12, 10, 7, 5, 3], 14.0),
    )),

    p("66-electro-2bar-reed-line.json", "Electro 2-Bar Reed Line", "Sequences", {
        "excModel": "Breath", "excForce": 0.86, "excPos": 0.24, "excHardness": 0.70, "excNoiseAmt": 0.22,
        "vpmMode": "Ring Sync", "vpmRatio": 12.0, "vpmIndex": 0.50, "vpmFeedback": 0.34, "vpmShape": 0.48,
        "vpmToRes": 0.74, "vpmDirect": 0.40, "subLevel": 0.44, "wgModel": "Single Reed", "wgDecay": 1600.0,
        "wgDamp": 0.34, "wgDispersion": 0.26, "wgNonlin": 0.54, "resRouting": "Series",
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.28, "bodyDecay": 680.0, "bodyLevel": 0.66,
        "formantMix": 0.40, "formantVowel": 0.30, "formantSkirt": 0.66, "filtModel": "Scream LP 18",
        "filtCutoff": 1050.0, "filtRes": 0.48, "filtDrive": 0.38, "ampAttack": 2.0, "ampDecay": 500.0,
        "ampSustain": 0.94, "ampRelease": 240.0, "voiceMode": "Legato", "glideMs": 24.0,
        "roomMix": 0.18, "tankMix": 0.18, "tankDecay": 0.50, "stereoWidth": 1.32,
        "mod1On": True, "mod1Rate": "2 bars", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "2 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "mod3On": True, "mod3Rate": "2 bars", "mod3Shape": "Triangle", "mod3Mode": "Retrig",
    }, [
        r("Mod 1", "filtCutoff", 0.58),
        r("Mod 1", "outputGain", 0.32),
        r("Mod 2", "bodyTune", 0.50),
        r("Mod 3", "formantShift", 0.34),
    ], make_free(), make_curves(
        l1=pluck_seq([1.0, 0.0, 0.85, 0.50, 0.0, 0.92, 0.78, 0.0, 0.96, 0.0, 0.80, 0.0, 0.90, 0.60, 0.88, 0.45], -0.66),
        l2=pitch_seq([0, 0, 0, 3, 3, 7, 10, 10, 0, 0, 5, 5, 7, 12, 10, 7], 12.0),
    )),

    p("67-broken-2bar-idm-scatter.json", "Broken 2-Bar IDM Scatter", "Sequences", {
        "excModel": "Scrape", "excForce": 0.90, "excPos": 0.18, "excHardness": 0.84, "excNoiseAmt": 0.42,
        "excNoiseFreq": 6200.0, "excNoiseSkirt": 0.78, "vpmMode": "Ring Sync", "vpmRatio": 19.0, "vpmIndex": 0.54,
        "vpmShape": 0.54, "vpmToRes": 0.78, "vpmDirect": 0.34, "wgModel": "Metal Tube", "wgDecay": 1100.0,
        "wgDamp": 0.22, "wgDispersion": 0.64, "wgNonlin": 0.50, "resRouting": "Coupled", "wgCoupling": 0.66,
        "bodyMaterial": "Steel Sheet", "bodyMorph": 0.36, "bodyInharm": 0.38, "bodyDecay": 840.0, "bodyTilt": 0.34,
        "bodyLevel": 0.86, "formantMix": 0.48, "formantVowel": 0.80, "formantSkirt": 0.72,
        "filtModel": "Clean LP 24", "filtCutoff": 3200.0, "filtRes": 0.36, "filtDrive": 0.28,
        "ampAttack": 1.5, "ampDecay": 500.0, "ampSustain": 0.92, "ampRelease": 320.0,
        "roomMix": 0.26, "tankMix": 0.26, "tankSize": 0.50, "tankDecay": 0.58, "stereoWidth": 1.48,
        "mod1On": True, "mod1Rate": "2 bars", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "2 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "freeEgMode": "Loop", "freeEgLength": "2 Bars",
    }, [
        r("Mod 1", "filtCutoff", 0.56),
        r("Mod 1", "outputGain", 0.38),
        r("Mod 2", "bodyTune", 0.50),
        r("Free 1", "wgDispersion", 0.44),
        r("Free 4", "formantVowel", 0.52),
    ], RHYTHMIC_FREE, make_curves(
        # 2-bar broken IDM stutter & ratchet pattern (24-step syncopation <= 48 pts)
        l1=pluck_seq([1.0, 0.70, 0.0, 0.92, 0.0, 0.0, 0.85, 0.96, 0.60, 0.0, 0.88, 0.0,
                      0.95, 0.0, 0.75, 0.92, 0.84, 0.0, 0.0, 0.98, 0.68, 0.86, 0.0, 0.55], -0.76),
        l2=pitch_seq([0, 12, 0, 7, 7, 3, 10, 12, 5, 0, 7, 0, 12, 5, 3, 10, 7, 0, 0, 12, 7, 5, 3, 0], 12.0),
    )),

    p("68-catenary-2bar-shimmer-arp.json", "Catenary 2-Bar Shimmer Arp", "Sequences", {
        "excModel": "Bow", "excForce": 0.78, "excPos": 0.26, "excHardness": 0.64, "excNoiseAmt": 0.20,
        "excNoiseFreq": 4400.0, "vpmMode": "Cross Phase", "vpmRatio": 12.0, "vpmIndex": 0.32, "vpmShape": 0.26,
        "vpmToRes": 0.68, "vpmDirect": 0.30, "wgModel": "Pluck String", "wgDecay": 2800.0, "wgDamp": 0.28,
        "wgDispersion": 0.32, "wgNonlin": 0.22, "resRouting": "Coupled", "wgCoupling": 0.42,
        "bodyMaterial": "Glass Plate", "bodyMorph": 0.30, "bodyInharm": 0.06, "bodyDecay": 2100.0, "bodyTilt": 0.22,
        "bodyLevel": 0.78, "formantMix": 0.34, "formantVowel": 0.30, "formantSkirt": 0.52,
        "filtModel": "Warm LP 24", "filtCutoff": 3600.0, "filtRes": 0.24, "filtDrive": 0.16,
        "ampAttack": 3.0, "ampDecay": 800.0, "ampSustain": 0.94, "ampRelease": 720.0,
        "unisonVoices": "2", "unisonDetune": 0.16, "roomMix": 0.26, "tankMix": 0.36, "tankSize": 0.68,
        "tankDecay": 0.72, "tankGlide": 12.0, "stereoWidth": 1.46,
        "mod1On": True, "mod1Rate": "2 bars", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "2 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "mod3On": True, "mod3Rate": "2 bars", "mod3Shape": "Sine", "mod3Mode": "Retrig",
    }, [
        r("Mod 1", "filtCutoff", 0.48),
        r("Mod 1", "outputGain", 0.28),
        r("Mod 2", "bodyTune", 0.50),
        r("Mod 3", "tankGlide", 0.45),
    ], make_free(), make_curves(
        l1=pluck_seq([1.0, 0.70, 0.90, 0.62, 0.95, 0.75, 0.85, 0.66, 0.98, 0.72, 0.88, 0.68, 0.94, 0.80, 0.74, 0.60], -0.56),
        l2=pitch_seq([0, 7, 10, 12, 7, 3, 10, 7, 0, 5, 7, 12, 10, 7, 3, 5], 12.0),
    )),

    p("69-hypnotic-4bar-tunnel.json", "Hypnotic 4-Bar Tunnel", "Sequences", {
        "excModel": "Breath", "excForce": 0.84, "excPos": 0.28, "excHardness": 0.62, "excNoiseAmt": 0.30,
        "excNoiseFreq": 2800.0, "excNoiseSkirt": 0.64, "vpmMode": "VPM Fold", "vpmRatio": 7.0, "vpmIndex": 0.38,
        "vpmShape": 0.36, "vpmToRes": 0.74, "vpmDirect": 0.30, "subLevel": 0.32, "wgModel": "Open Bore",
        "wgDecay": 1600.0, "wgDamp": 0.36, "wgDispersion": 0.30, "wgNonlin": 0.40, "resRouting": "Coupled",
        "wgCoupling": 0.48, "bodyMaterial": "Chladni Plate", "bodyMorph": 0.30, "bodyDecay": 920.0, "bodyLevel": 0.74,
        "formantMix": 0.42, "formantVowel": 0.44, "formantSkirt": 0.60, "filtModel": "Warm LP 24",
        "filtCutoff": 1050.0, "filtRes": 0.40, "filtDrive": 0.30, "ampAttack": 3.0, "ampDecay": 600.0,
        "ampSustain": 0.95, "ampRelease": 480.0, "roomMix": 0.26, "tankMix": 0.24, "tankSize": 0.72,
        "tankDecay": 0.74, "tankGlide": 5.0, "stereoWidth": 1.44,
        "mod1On": True, "mod1Rate": "1 bar", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "4 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "mod3On": True, "mod3Rate": "4 bars", "mod3Shape": "Custom", "mod3Mode": "Retrig",
        "freeEgMode": "Loop", "freeEgLength": "4 Bars",
    }, [
        r("Mod 1", "filtCutoff", 0.54),
        r("Mod 1", "outputGain", 0.32),
        r("Mod 2", "morph", 0.72),
        r("Mod 3", "tankMix", 0.52),
        r("Free 1", "bodyTune", 0.50),
    ], make_free(
        f1=pitch_seq([0, 0, 7, 7, 3, 3, 5, 5, 0, 0, 10, 10, 7, 5, 3, 12], 12.0),
    ), make_curves(
        l1=pluck_seq([1.0, 0.50, 0.85, 0.0, 0.92, 0.45, 0.80, 0.60, 0.96, 0.0, 0.78, 0.52, 0.90, 0.68, 0.0, 0.75], -0.68),
        # 4-bar rising tension arc: builds across bars 1..3, peaks & releases bar 4!
        l2=smooth_arc([-0.9, -0.6, -0.3, 0.0, 0.25, 0.55, 0.92, 0.35], "smooth"),
        l3=smooth_arc([-0.9, -0.9, -0.8, -0.7, -0.5, -0.2, 0.95, 0.65], "smooth"),
    )),

    p("70-berlin-4bar-morph-seq.json", "Berlin 4-Bar Morph Seq", "Sequences", {
        "excModel": "Scrape", "excForce": 0.84, "excPos": 0.30, "excHardness": 0.70, "excNoiseAmt": 0.38,
        "excNoiseFreq": 3400.0, "excNoiseSkirt": 0.70, "vpmMode": "Ring Sync", "vpmRatio": 12.0, "vpmIndex": 0.44,
        "vpmShape": 0.42, "vpmToRes": 0.72, "vpmDirect": 0.34, "wgModel": "Metal Tube", "wgDecay": 1700.0,
        "wgDamp": 0.34, "wgDispersion": 0.40, "wgNonlin": 0.44, "resRouting": "Coupled", "wgCoupling": -0.44,
        "bodyMaterial": "Hollow Wood", "bodyMorph": 0.36, "bodyDecay": 950.0, "bodyLevel": 0.76,
        "formantMix": 0.46, "formantVowel": 0.52, "formantSkirt": 0.64, "filtModel": "Morph 12",
        "filtCutoff": 1750.0, "filtRes": 0.38, "filtDrive": 0.16, "ampAttack": 2.0, "ampDecay": 600.0,
        "ampSustain": 0.94, "ampRelease": 380.0, "roomMix": 0.26, "tankMix": 0.28, "tankSize": 0.66,
        "tankDecay": 0.68, "stereoWidth": 1.44,
        "mod1On": True, "mod1Rate": "2 bars", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "4 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "mod3On": True, "mod3Rate": "4 bars", "mod3Shape": "Custom", "mod3Mode": "Retrig",
    }, [
        r("Mod 1", "filtCutoff", 0.50),
        r("Mod 1", "outputGain", 0.34),
        r("Mod 2", "morph", 0.74),
        r("Mod 3", "bodyTune", 0.50),
        r("Mod 3", "formantVowel", 0.44),
    ], make_free(), make_curves(
        l1=pluck_seq([1.0, 0.0, 0.80, 0.55, 0.92, 0.0, 0.72, 0.88, 0.0, 0.95, 0.60, 0.82, 0.0, 0.90, 0.74, 0.50], -0.66),
        # 4 distinct timbral sections across 4 bars
        l2=smooth_arc([-0.85, -0.5, 0.1, 0.45, 0.85, 0.95, 0.35, -0.4], "smooth"),
        l3=pitch_seq([0, 0, 7, 7, 3, 3, 10, 10, 0, 5, 7, 12, 10, 7, 5, 3], 12.0),
    )),

    p("71-neuro-4bar-reese-phrase.json", "Neuro 4-Bar Reese Phrase", "Sequences", {
        "excModel": "Bow", "excForce": 0.88, "excPos": 0.22, "excHardness": 0.72, "excNoiseAmt": 0.24,
        "vpmMode": "Feedback Osc", "vpmRatio": 0.0, "vpmIndex": 0.52, "vpmFeedback": 0.46, "vpmShape": 0.52,
        "vpmToRes": 0.78, "vpmDirect": 0.48, "subLevel": 0.64, "subOctave": "-1 Oct", "subWarmth": 0.32,
        "wgModel": "Bowed String", "wgDecay": 3000.0, "wgDamp": 0.28, "wgDispersion": 0.38, "wgNonlin": 0.66,
        "resRouting": "Coupled", "wgCoupling": 0.46, "bodyMaterial": "Steel Sheet", "bodyMorph": 0.34,
        "bodyDecay": 880.0, "bodyLevel": 0.56, "formantMix": 0.76, "formantVowel": 0.20, "formantShift": -4.0,
        "formantSkirt": 0.78, "filtModel": "Scream LP 18", "filtCutoff": 1250.0, "filtRes": 0.40, "filtDrive": 0.46,
        "ampAttack": 4.0, "ampDecay": 800.0, "ampSustain": 0.96, "ampRelease": 280.0, "voiceMode": "Legato",
        "glideMs": 38.0, "unisonVoices": "3", "unisonDetune": 0.30, "roomMix": 0.14, "tankMix": 0.10,
        "stereoWidth": 1.40,
        "mod1On": True, "mod1Rate": "4 bars", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "4 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "mod3On": True, "mod3Rate": "2 bars", "mod3Shape": "Custom", "mod3Mode": "Retrig",
    }, [
        r("Mod 1", "filtCutoff", 0.56),
        r("Mod 1", "vpmIndex", 0.42),
        r("Mod 2", "formantVowel", 0.72),
        r("Mod 2", "formantShift", 0.40),
        r("Mod 3", "wgNonlin", 0.38),
    ], make_free(), make_curves(
        # Full 4-bar DnB/Neuro phrase with call, response, half-bar breather & bar-4 rip!
        l1=pluck_seq([1.0, 0.70, 0.90, 0.0, 0.85, 0.95, 0.65, 0.0, 0.92, 0.75, 0.0, 0.98, 0.80, 0.94, 1.0, 0.85], -0.45),
        l2=smooth_arc([-0.8, 0.5, -0.4, 0.9, 0.2, -0.7, 0.8, 0.3, -0.9, 0.6, 0.95, -0.3, 0.7, -0.6, 0.95, 0.1], "smooth"),
        l3=smooth_arc([-0.4, 0.5, -0.2, 0.9, -0.5, 0.4, 0.85, 0.95], "line"),
    )),

    p("72-chladni-4bar-bell-canon.json", "Chladni 4-Bar Bell Canon", "Sequences", {
        "excModel": "Bow", "excForce": 0.74, "excPos": 0.24, "excHardness": 0.62, "excNoiseAmt": 0.24,
        "excNoiseFreq": 5000.0, "vpmMode": "Cross Phase", "vpmRatio": 19.0, "vpmIndex": 0.34, "vpmShape": 0.26,
        "vpmToRes": 0.66, "vpmDirect": 0.26, "wgModel": "Bowed String", "wgDecay": 4800.0, "wgDamp": 0.26,
        "wgDispersion": 0.38, "wgNonlin": 0.24, "resRouting": "Coupled", "wgCoupling": 0.48,
        "bodyMaterial": "Bowed Bell", "bodyMorph": 0.28, "bodyInharm": 0.10, "bodyDecay": 3400.0, "bodyTilt": 0.24,
        "bodyLevel": 0.84, "formantMix": 0.34, "formantVowel": 0.30, "formantSkirt": 0.54,
        "filtModel": "Clean LP 24", "filtCutoff": 4200.0, "filtRes": 0.22, "filtDrive": 0.14,
        "ampAttack": 18.0, "ampDecay": 1200.0, "ampSustain": 0.94, "ampRelease": 1400.0,
        "unisonVoices": "3", "unisonDetune": 0.18, "roomMix": 0.30, "tankMix": 0.48, "tankSize": 0.82,
        "tankDecay": 0.80, "tankGlide": 12.0, "tankSpin": 0.48, "stereoWidth": 1.54,
        "mod1On": True, "mod1Rate": "4 bars", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "4 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "freeEgMode": "Ping-Pong", "freeEgLength": "4 Bars",
    }, [
        r("Mod 1", "filtCutoff", 0.48),
        r("Mod 1", "outputGain", 0.28),
        r("Mod 2", "bodyTune", 0.5833),
        r("Free 1", "bodyMorph", 0.48),
        r("Free 4", "formantVowel", 0.44),
    ], SWELL_FREE, make_curves(
        # 4-bar sparse polyrhythmic glass-bell canon (16 quarter-note / dotted accents across 4 bars)
        l1=pluck_seq([1.0, 0.0, 0.82, 0.68, 0.0, 0.94, 0.72, 0.0, 0.90, 0.65, 0.86, 0.0, 0.98, 0.78, 0.64, 0.88], -0.48),
        l2=pitch_seq([0, 0, 7, 12, 12, 3, 10, 10, 14, 7, 5, 5, 12, 10, 7, 3], 14.0),
    )),

    p("73-cathedral-4bar-choir-pulse.json", "Cathedral 4-Bar Choir Pulse", "Sequences", {
        "excModel": "Breath", "excForce": 0.78, "excPos": 0.32, "excHardness": 0.48, "excNoiseAmt": 0.38,
        "excNoiseFreq": 2800.0, "excNoiseSkirt": 0.64, "vpmMode": "VPM Fold", "vpmRatio": 12.0, "vpmIndex": 0.28,
        "vpmShape": 0.24, "vpmToRes": 0.66, "vpmDirect": 0.26, "wgModel": "Bowed String", "wgDecay": 4600.0,
        "wgDamp": 0.30, "wgDispersion": 0.24, "wgNonlin": 0.26, "resRouting": "Coupled", "wgCoupling": 0.42,
        "bodyMaterial": "Glass Plate", "bodyMorph": 0.32, "bodyDecay": 2800.0, "bodyTilt": 0.18, "bodyLevel": 0.74,
        "formantMix": 0.76, "formantVowel": 0.14, "formantSkirt": 0.70, "filtModel": "Warm LP 24",
        "filtCutoff": 2600.0, "filtRes": 0.24, "filtDrive": 0.16, "ampAttack": 40.0, "ampDecay": 1400.0,
        "ampSustain": 0.94, "ampRelease": 1400.0, "unisonVoices": "3", "unisonDetune": 0.22,
        "roomMix": 0.30, "tankMix": 0.46, "tankSize": 0.82, "tankDecay": 0.80, "tankGlide": 12.0,
        "tankSpin": 0.48, "stereoWidth": 1.54,
        "mod1On": True, "mod1Rate": "4 bars", "mod1Shape": "Custom", "mod1Mode": "Retrig",
        "mod2On": True, "mod2Rate": "4 bars", "mod2Shape": "Custom", "mod2Mode": "Retrig",
        "freeEgMode": "Loop", "freeEgLength": "4 Bars",
    }, [
        r("Mod 1", "filtCutoff", 0.50),
        r("Mod 1", "outputGain", 0.28),
        r("Mod 2", "formantVowel", 0.78),
        r("Free 1", "tankMix", 0.36),
    ], SWELL_FREE, make_curves(
        # 4-bar pulsing vocal-glass chord swell + full A->E->I->O->U->Chrome choir progression
        l1=pluck_seq([0.92, 0.65, 0.85, 0.60, 0.96, 0.70, 0.88, 0.62, 1.0, 0.72, 0.90, 0.68, 0.98, 0.76, 0.84, 0.58], -0.35),
        l2=smooth_arc([-0.9, -0.5, -0.1, 0.3, 0.7, 0.95, 0.4, -0.4], "smooth"),
    )),
]


OUTPUT_GAIN_TRIM: dict[str, float] = {
    "00-init.json": -4.5,
    "01-berlin-pipe-stab.json": 6.5,
    "02-rubber-tube-hook.json": 3.0,
    "03-chrome-modular-pluck.json": 10.0,
    "04-acid-lip-sequence.json": 9.0,
    "05-warehouse-dub-cavity.json": -0.5,
    "06-polyrhythm-free-eg.json": 6.5,
    "07-hollow-sub-knock.json": 3.5,
    "08-steel-tension-arp.json": 6.5,
    "09-concrete-chord-pulse.json": 7.0,
    "10-phase-reed-acid.json": 8.5,
    "11-sub-catenary-reese.json": 2.5,
    "12-bow-snarl-growl.json": 6.0,
    "13-talking-formant-bass.json": 7.0,
    "14-dispersed-comb-reese.json": 3.0,
    "15-halftime-latex-weight.json": -1.5,
    "16-neuro-wire-stinger.json": 6.0,
    "17-reed-foghorn-sub.json": 1.0,
    "18-chrome-neuro-roller.json": 6.0,
    "19-hollow-bridge-sub.json": 0.0,
    "20-grit-throat-morph.json": 4.5,
    "21-quartz-marimba-keys.json": -1.5,
    "22-electric-tine-wire.json": -8.0,
    "23-latex-house-stab.json": 0.0,
    "24-glass-bell-keys.json": -1.0,
    "25-garage-organ-bore.json": -1.0,
    "26-velvet-kalimba-pluck.json": 3.0,
    "27-liquid-steel-chords.json": -6.5,
    "28-koto-dispersion-harp.json": 1.0,
    "29-glossy-vpm-clav.json": -1.5,
    "30-rose-crystal-ep.json": -8.0,
    "31-stretched-latex-snap.json": 8.5,
    "32-chrome-shatter-hit.json": 5.0,
    "33-bowed-glass-fracture.json": 0.0,
    "34-alien-chladni-perc.json": 3.5,
    "35-liquid-mercury-drop.json": 10.5,
    "36-coupled-plate-clang.json": 2.0,
    "37-micro-pitch-rain.json": 5.5,
    "38-stick-slip-swarm.json": 9.0,
    "39-hollow-bamboo-glitch.json": 6.0,
    "40-sub-membrane-thwack.json": 2.0,
    "41-breath-formant-choir.json": 0.0,
    "42-bowed-crystal-cathedral.json": -7.0,
    "43-chladni-harmonic-cloud.json": -6.0,
    "44-shimmer-tank-strings.json": -1.0,
    "45-hollow-wood-atmosphere.json": -9.0,
    "46-quartz-aurora-swell.json": 5.0,
    "47-velvet-bell-horizon.json": -2.0,
    "48-obsidian-sub-chamber.json": 3.5,
    "49-cerise-glass-choir.json": -6.5,
    "50-breath-reed-solo.json": -5.5,
    "51-muted-brass-flare.json": 6.0,
    "52-cyber-cello-mpe.json": -3.0,
    "53-sync-vpm-screamer.json": 9.5,
    "54-flute-glass-lead.json": -4.5,
    "55-metallic-bow-siren.json": -3.0,
    "56-formant-talk-lead.json": -6.0,
    "57-catenary-anthem-lead.json": -4.5,
    "58-berlin-1bar-pulse.json": 2.5,
    "59-acid-1bar-squelch.json": 9.0,
    "60-euclidean-1bar-latex.json": 2.5,
    "61-koto-1bar-arp.json": 2.5,
    "62-dub-2bar-chord-skank.json": -0.5,
    "63-neuro-2bar-talk-step.json": 1.5,
    "64-chrome-2bar-polyrhythm.json": 7.0,
    "65-glass-2bar-marimba-run.json": 9.5,
    "66-electro-2bar-reed-line.json": 7.0,
    "67-broken-2bar-idm-scatter.json": 6.5,
    "68-catenary-2bar-shimmer-arp.json": 1.0,
    "69-hypnotic-4bar-tunnel.json": 2.0,
    "70-berlin-4bar-morph-seq.json": 8.5,
    "71-neuro-4bar-reese-phrase.json": 3.0,
    "72-chladni-4bar-bell-canon.json": 2.5,
    "73-cathedral-4bar-choir-pulse.json": 1.5,
}


def main() -> int:
    PRESETS_DIR.mkdir(parents=True, exist_ok=True)
    programs: list[str] = []
    for item in PRESETS:
        fname = item["filename"]
        programs.append(fname)
        params = dict(item["params"])
        if fname in OUTPUT_GAIN_TRIM:
            params["outputGain"] = OUTPUT_GAIN_TRIM[fname]
        doc = {
            "category": item["category"],
            "curves": item["curves"],
            "freeCurves": item["freeCurves"],
            "macroNames": ["Bright", "Morph", "Bite", "Stiff", "Body", "Formant", "Decay", "Chamber"],
            "modMatrix": item["extra_routes"],
            "name": item["name"],
            "params": params,
            "product": "catenary",
            "schemaVersion": 1,
        }
        (PRESETS_DIR / fname).write_text(json.dumps(doc, indent=4, sort_keys=True) + "\n", encoding="utf-8")

    (PRESETS_DIR / "programs.txt").write_text("\n".join(programs) + "\n", encoding="utf-8")
    print(f"Wrote {len(PRESETS)} Catenary factory presets and programs.txt")

    assign = ROOT / "tools" / "assign_macros.py"
    if assign.is_file():
        subprocess.run([sys.executable, str(assign), "--rewrite"], check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
