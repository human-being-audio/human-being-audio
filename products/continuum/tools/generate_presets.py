#!/usr/bin/env python3
"""Generate Continuum's 36 flagship factory presets with curated per-preset macros and routes."""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

PRESETS_DIR = Path(__file__).resolve().parent.parent / "presets"

BASE_DEFAULTS = {
    "macro1": 0.0, "macro2": 0.0, "macro3": 0.0, "macro4": 0.0,
    "macro5": 0.0, "macro6": 0.0, "macro7": 0.0, "macro8": 0.0,
    "morph": 0.65, "transportShift": 0.0, "phaseCoherence": 0.72, "otSharpness": 0.50,
    "ampLock": 0.85, "otFormant": 0.20, "feedback": 0.14, "mix": 1.0,
    "corpusX": 0.48, "corpusY": 0.32, "corpusFollow": 0.28, "kernelLen": 68.0,
    "corpusDamp": 0.25, "cascadeBalance": 0.50, "stereoDecor": 0.35, "outputGain": 0.0,
    "delayWarp": 0.45, "echoRate": 4.0, "sculptSpread": 0.45, "sculptAmpWeight": 0.55,
    "sculptPos": 0.0, "freeze": False, "sculptSync": True, "motion": 1.0,
    "subSplit": 95.0, "transientBypass": 0.35, "transientSens": 0.55,
    "filterHz": 14000.0, "filterRes": 0.10, "toneTilt": 0.0, "width": 1.12, "ceiling": -0.3,
    "engineMode": "Transport", "targetSource": "Internal", "targetBank": "Glass Choir",
    "corpusWorld": "Metals", "sculptMode": "Group Delay", "filterMode": "Lowpass",
    "subShield": True, "limit": True,
    "captureBars": "2 bars", "quality": "2048 pt", "auditionLoop": "Off",
    "mod1On": True, "mod1Mode": "Sync", "mod1Rate": "1 bar", "mod1Feel": "Straight",
    "mod1Speed": 1.0, "mod1Swing": 0.5, "mod1Phase": 0.0, "mod1Depth": 0.45, "mod1Shape": "Sine",
    "mod1Hz": 1.2, "mod1Sustain": 1.0, "mod1Loop": False, "mod1Follow": "Own", "mod1Ratio": "\u00d71",
    "mod2On": True, "mod2Mode": "Sync", "mod2Rate": "1/2", "mod2Feel": "Straight",
    "mod2Speed": 1.0, "mod2Swing": 0.5, "mod2Phase": 0.0, "mod2Depth": 0.35, "mod2Shape": "Triangle",
    "mod2Hz": 2.4, "mod2Sustain": 1.0, "mod2Loop": False, "mod2Follow": "Own", "mod2Ratio": "\u00d71",
}


def r(src: str, dst: str, amt: float) -> dict:
    return {"source": src, "dest": dst, "amount": round(amt, 3)}


def transport_macros(bank_shift: float = 0.5, morph_dir: float = -0.65, filt_dir: float = -0.72) -> tuple[list[str], list[dict]]:
    names = ["Morph", "Glide", "Focus", "Bloom", "Filter", "Formant", "Tilt", "Space"]
    routes = [
        r("Macro 1", "morph", morph_dir),
        r("Macro 1", "otSharpness", 0.35 if morph_dir > 0 else -0.30),
        r("Macro 2", "transportShift", bank_shift),
        r("Macro 2", "phaseCoherence", -0.28),
        r("Macro 3", "otSharpness", 0.72),
        r("Macro 3", "phaseCoherence", -0.55),
        r("Macro 4", "feedback", 0.68),
        r("Macro 4", "stereoDecor", 0.45),
        r("Macro 4", "outputGain", -0.10),
        r("Macro 5", "filterHz", filt_dir),
        r("Macro 5", "filterRes", 0.52),
        r("Macro 6", "otFormant", 0.75),
        r("Macro 6", "transientBypass", -0.55),
        r("Macro 7", "toneTilt", 0.65),
        r("Macro 7", "subSplit", 0.42),
        r("Macro 8", "width", 0.78),
        r("Macro 8", "stereoDecor", 0.62),
        r("Macro 8", "toneTilt", -0.24),
    ]
    return names, routes


def corpus_macros(x_dir: float = 0.75, y_dir: float = 0.72) -> tuple[list[str], list[dict]]:
    names = ["Bright", "Rough", "Decay", "Track", "Filter", "Snap", "Tilt", "Space"]
    routes = [
        r("Macro 1", "corpusX", x_dir),
        r("Macro 1", "toneTilt", 0.32 if x_dir > 0 else -0.32),
        r("Macro 2", "corpusY", y_dir),
        r("Macro 2", "corpusDamp", -0.45 if y_dir > 0 else 0.45),
        r("Macro 3", "kernelLen", 0.78),
        r("Macro 3", "corpusDamp", -0.32),
        r("Macro 4", "corpusFollow", 0.78),
        r("Macro 4", "morph", -0.42),
        r("Macro 5", "filterHz", -0.78),
        r("Macro 5", "filterRes", 0.52),
        r("Macro 6", "transientBypass", -0.68),
        r("Macro 6", "morph", 0.35),
        r("Macro 7", "toneTilt", 0.68),
        r("Macro 7", "subSplit", 0.45),
        r("Macro 8", "width", 0.80),
        r("Macro 8", "stereoDecor", 0.65),
        r("Macro 8", "kernelLen", 0.35),
    ]
    return names, routes


def sculpt_macros(warp_dir: float = -0.85) -> tuple[list[str], list[dict]]:
    names = ["Warp", "Echo", "Spread", "Scrub", "Filter", "Snap", "Tilt", "Space"]
    routes = [
        r("Macro 1", "delayWarp", warp_dir),
        r("Macro 1", "morph", -0.35),
        r("Macro 2", "echoRate", 0.75),
        r("Macro 2", "sculptAmpWeight", 0.55),
        r("Macro 3", "sculptSpread", 0.75),
        r("Macro 3", "stereoDecor", 0.55),
        r("Macro 4", "sculptPos", 0.72),
        r("Macro 4", "morph", -0.45),
        r("Macro 5", "filterHz", -0.80),
        r("Macro 5", "filterRes", 0.50),
        r("Macro 6", "transientBypass", 0.68),
        r("Macro 6", "toneTilt", 0.25),
        r("Macro 7", "toneTilt", -0.68),
        r("Macro 7", "subSplit", 0.48),
        r("Macro 8", "width", 0.78),
        r("Macro 8", "stereoDecor", 0.60),
        r("Macro 8", "mix", -0.32),
    ]
    return names, routes


def cascade_macros(bal_dir: float = 0.65) -> tuple[list[str], list[dict]]:
    names = ["Morph", "Cascade", "Glide", "Corpus", "Filter", "Bloom", "Tilt", "Space"]
    routes = [
        r("Macro 1", "morph", -0.65),
        r("Macro 1", "toneTilt", 0.28),
        r("Macro 2", "cascadeBalance", bal_dir),
        r("Macro 2", "kernelLen", 0.55),
        r("Macro 3", "transportShift", 0.52),
        r("Macro 3", "phaseCoherence", -0.35),
        r("Macro 4", "corpusX", 0.72),
        r("Macro 4", "corpusY", 0.58),
        r("Macro 5", "filterHz", -0.80),
        r("Macro 5", "filterRes", 0.52),
        r("Macro 6", "feedback", 0.72),
        r("Macro 6", "outputGain", -0.10),
        r("Macro 7", "toneTilt", 0.65),
        r("Macro 7", "transientBypass", -0.45),
        r("Macro 8", "width", 0.80),
        r("Macro 8", "stereoDecor", 0.65),
        r("Macro 8", "kernelLen", 0.42),
    ]
    return names, routes


PRESETS = [
    # --- TRANSPORT (10) ---
    ("01-geodesic-choir", "Geodesic Choir", "Transport",
     {"engineMode": "Transport", "targetSource": "Internal", "targetBank": "Glass Choir",
      "morph": 0.74, "phaseCoherence": 0.84, "otSharpness": 0.55, "otFormant": 0.22, "feedback": 0.22,
      "subSplit": 100.0, "transientBypass": 0.28, "width": 1.32, "toneTilt": 0.5},
     transport_macros(0.50, -0.68), [r("Mod 1", "morph", 0.16), r("Centroid", "filterHz", 0.18)]),

    ("02-velvet-formant-morph", "Velvet Formant Morph", "Transport",
     {"engineMode": "Transport", "targetSource": "Internal", "targetBank": "Vocal Formant",
      "morph": 0.80, "phaseCoherence": 0.88, "otSharpness": 0.65, "otFormant": 0.45, "feedback": 0.14,
      "subSplit": 95.0, "transientBypass": 0.25, "filterHz": 11500.0, "filterRes": 0.18, "width": 1.24},
     transport_macros(0.42, -0.72), [r("Mod 1", "morph", 0.22), r("Env", "otSharpness", 0.28)]),

    ("03-liquid-brass-halo", "Liquid Brass Halo", "Transport",
     {"engineMode": "Transport", "targetSource": "Internal", "targetBank": "Bowed Brass",
      "morph": 0.70, "transportShift": 7.0, "phaseCoherence": 0.80, "otSharpness": 0.48, "feedback": 0.28,
      "subSplit": 105.0, "transientBypass": 0.30, "toneTilt": -1.2, "width": 1.35},
     transport_macros(-0.55, -0.65), [r("Mod 1", "transportShift", 0.12), r("Mod 2", "toneTilt", 0.18)]),

    ("04-bronze-gong-glide", "Bronze Gong Glide", "Transport",
     {"engineMode": "Transport", "targetSource": "Internal", "targetBank": "Metal Gong",
      "morph": 0.76, "phaseCoherence": 0.70, "otSharpness": 0.62, "feedback": 0.32, "stereoDecor": 0.62,
      "subSplit": 90.0, "transientBypass": 0.45, "width": 1.42},
     transport_macros(0.55, -0.70), [r("Flux", "morph", 0.26), r("Mod 2", "stereoDecor", 0.24)]),

    ("05-neuro-growl-reformer", "Neuro Growl Reformer", "Transport",
     {"engineMode": "Transport", "targetSource": "Internal", "targetBank": "Neuro Growl",
      "morph": 0.78, "phaseCoherence": 0.90, "otSharpness": 0.74, "otFormant": 0.35, "feedback": 0.18,
      "subSplit": 100.0, "transientBypass": 0.22, "filterHz": 6800.0, "filterRes": 0.28, "toneTilt": 1.2, "width": 1.28},
     transport_macros(0.45, -0.72, -0.62), [r("Mod 1", "filterHz", 0.32), r("Env", "morph", 0.18)]),

    ("06-crystal-bell-ascension", "Crystal Bell Ascension", "Transport",
     {"engineMode": "Transport", "targetSource": "Internal", "targetBank": "Crystal Bell",
      "morph": 0.68, "transportShift": 12.0, "phaseCoherence": 0.78, "otSharpness": 0.58, "feedback": 0.40,
      "subSplit": 110.0, "transientBypass": 0.38, "toneTilt": 1.8, "width": 1.48},
     transport_macros(-0.65, -0.64), [r("Mod 1", "feedback", 0.20), r("Flux", "width", 0.25)]),

    ("07-sidechain-bridge", "Sidechain Bridge", "Transport",
     {"engineMode": "Transport", "targetSource": "Internal", "targetBank": "Harmonic Organ",
      "morph": 0.62, "phaseCoherence": 0.86, "otSharpness": 0.52, "ampLock": 0.92, "feedback": 0.12,
      "subSplit": 95.0, "transientBypass": 0.35, "width": 1.18},
     transport_macros(0.50, 0.36), [r("Env", "morph", 0.24), r("Mod 2", "otFormant", 0.22)]),

    ("08-subharmonic-anchor", "Subharmonic Anchor", "Transport",
     {"engineMode": "Transport", "targetSource": "Internal", "targetBank": "Sub Resonator",
      "morph": 0.75, "transportShift": -12.0, "phaseCoherence": 0.92, "otSharpness": 0.68, "feedback": 0.16,
      "filterHz": 1200.0, "filterRes": 0.24, "subSplit": 115.0, "transientBypass": 0.30, "toneTilt": -2.4, "width": 1.10},
     transport_macros(0.68, -0.70), [r("Mod 1", "toneTilt", 0.22), r("Env", "filterHz", 0.20)]),

    ("09-tape-swarm-drift", "Tape Swarm Drift", "Transport",
     {"engineMode": "Transport", "targetSource": "Internal", "targetBank": "Tape Swarm",
      "morph": 0.72, "phaseCoherence": 0.32, "otSharpness": 0.36, "feedback": 0.44, "stereoDecor": 0.72,
      "subSplit": 100.0, "transientBypass": 0.18, "toneTilt": -1.5, "width": 1.50},
     transport_macros(0.45, -0.68), [r("Mod 1", "phaseCoherence", 0.25), r("Mod 2", "morph", 0.18)]),

    ("10-drawbar-harmonic-lock", "Drawbar Harmonic Lock", "Transport",
     {"engineMode": "Transport", "targetSource": "Internal", "targetBank": "Harmonic Organ",
      "morph": 0.82, "phaseCoherence": 0.94, "otSharpness": 0.76, "otFormant": 0.15, "feedback": 0.10,
      "subSplit": 90.0, "transientBypass": 0.42, "toneTilt": 0.8, "width": 1.22},
     transport_macros(0.50, -0.75), [r("Mod 2", "morph", 0.15), r("Centroid", "width", 0.22)]),

    # --- CORPUS (9) ---
    ("11-metallic-plate-tracker", "Metallic Plate Tracker", "Corpus",
     {"engineMode": "Corpus", "corpusWorld": "Metals", "morph": 0.84, "corpusX": 0.56, "corpusY": 0.36,
      "corpusFollow": 0.52, "kernelLen": 95.0, "corpusDamp": 0.28, "subSplit": 90.0, "transientBypass": 0.48,
      "width": 1.32},
     corpus_macros(-0.68, 0.65), [r("Flux", "corpusX", 0.24), r("Mod 1", "corpusY", 0.22)]),

    ("12-marimba-wood-resonator", "Marimba Wood Resonator", "Corpus",
     {"engineMode": "Corpus", "corpusWorld": "Woods", "morph": 0.80, "corpusX": 0.44, "corpusY": 0.24,
      "corpusFollow": 0.40, "kernelLen": 48.0, "corpusDamp": 0.38, "subSplit": 95.0, "transientBypass": 0.55,
      "toneTilt": -0.6, "width": 1.22},
     corpus_macros(0.68, 0.72), [r("Centroid", "corpusX", 0.25), r("Mod 2", "kernelLen", 0.20)]),

    ("13-choral-chamber-body", "Choral Chamber Body", "Corpus",
     {"engineMode": "Corpus", "corpusWorld": "Vocals", "morph": 0.86, "corpusX": 0.48, "corpusY": 0.28,
      "corpusFollow": 0.35, "kernelLen": 135.0, "corpusDamp": 0.24, "subSplit": 100.0, "transientBypass": 0.28,
      "width": 1.38},
     corpus_macros(0.68, 0.68), [r("Mod 1", "corpusX", 0.28), r("Mod 2", "corpusY", 0.20)]),

    ("14-shattered-crystal-room", "Shattered Crystal Room", "Corpus",
     {"engineMode": "Corpus", "corpusWorld": "Glass", "morph": 0.82, "corpusX": 0.74, "corpusY": 0.22,
      "corpusFollow": 0.30, "kernelLen": 165.0, "corpusDamp": 0.16, "stereoDecor": 0.65, "subSplit": 105.0,
      "transientBypass": 0.35, "toneTilt": 1.4, "width": 1.52},
     corpus_macros(-0.74, 0.76), [r("Flux", "corpusY", 0.24), r("Mod 1", "width", 0.22)]),

    ("15-industrial-foley-skin", "Industrial Foley Skin", "Corpus",
     {"engineMode": "Corpus", "corpusWorld": "Foley", "morph": 0.85, "corpusX": 0.60, "corpusY": 0.72,
      "corpusFollow": 0.60, "kernelLen": 62.0, "corpusDamp": 0.20, "subSplit": 90.0, "transientBypass": 0.44,
      "toneTilt": 1.0, "width": 1.34},
     corpus_macros(-0.68, -0.72), [r("Flux", "corpusX", 0.28), r("Env", "corpusY", 0.22)]),

    ("16-dub-spring-manifold", "Dub Spring Manifold", "Corpus",
     {"engineMode": "Corpus", "corpusWorld": "Springs", "morph": 0.80, "corpusX": 0.38, "corpusY": 0.46,
      "corpusFollow": 0.25, "kernelLen": 148.0, "corpusDamp": 0.42, "subSplit": 100.0, "transientBypass": 0.40,
      "toneTilt": -1.6, "width": 1.40},
     corpus_macros(0.70, 0.60), [r("Mod 1", "corpusX", 0.22), r("Env", "kernelLen", 0.24)]),

    ("17-cathedral-stone-cavern", "Cathedral Stone Cavern", "Corpus",
     {"engineMode": "Corpus", "corpusWorld": "Caverns", "morph": 0.84, "corpusX": 0.28, "corpusY": 0.35,
      "corpusFollow": 0.20, "kernelLen": 210.0, "corpusDamp": 0.48, "stereoDecor": 0.70, "subSplit": 110.0,
      "transientBypass": 0.32, "toneTilt": -1.8, "width": 1.48},
     corpus_macros(0.75, 0.65), [r("Mod 1", "corpusY", 0.20), r("Mod 2", "toneTilt", 0.16)]),

    ("18-micro-grain-shimmer", "Micro Grain Shimmer", "Corpus",
     {"engineMode": "Corpus", "corpusWorld": "Grains", "morph": 0.82, "corpusX": 0.68, "corpusY": 0.40,
      "corpusFollow": 0.45, "kernelLen": 105.0, "corpusDamp": 0.22, "stereoDecor": 0.60, "subSplit": 95.0,
      "transientBypass": 0.36, "toneTilt": 1.0, "width": 1.44},
     corpus_macros(-0.70, 0.62), [r("Mod 1", "corpusX", 0.30), r("Mod 2", "corpusY", 0.25)]),

    ("19-tight-foley-enhancer", "Tight Foley Enhancer", "Corpus",
     {"engineMode": "Corpus", "corpusWorld": "Woods", "morph": 0.65, "corpusX": 0.58, "corpusY": 0.52,
      "corpusFollow": 0.55, "kernelLen": 20.0, "corpusDamp": 0.30, "subSplit": 90.0, "transientBypass": 0.62,
      "outputGain": 2.5, "width": 1.20},
     corpus_macros(-0.62, -0.58), [r("Flux", "morph", 0.24), r("Centroid", "corpusY", 0.20)]),

    # --- SCULPT (9) ---
    ("20-palindromic-break-mirror", "Palindromic Break Mirror", "Sculpt",
     {"engineMode": "Sculpt", "sculptMode": "Palindrome", "morph": 0.92, "delayWarp": 0.95, "sculptSpread": 0.55,
      "sculptAmpWeight": 0.50, "subSplit": 85.0, "transientBypass": 0.20, "width": 1.28, "autoCapture": True},
     sculpt_macros(-1.0), [r("Mod 1", "filterHz", 0.20), r("Mod 2", "width", 0.24)]),

    ("21-spectral-echo-chamber", "Spectral Echo Chamber", "Sculpt",
     {"engineMode": "Sculpt", "sculptMode": "Spectral Echo", "morph": 0.94, "delayWarp": 0.82, "echoRate": 8.0,
      "sculptSpread": 0.65, "sculptAmpWeight": 0.62, "subSplit": 85.0, "transientBypass": 0.30, "width": 1.34,
      "autoCapture": True},
     sculpt_macros(-0.90), [r("Mod 1", "sculptPos", 0.14), r("Mod 2", "toneTilt", 0.18)]),

    ("22-group-delay-prism", "Group Delay Prism", "Sculpt",
     {"engineMode": "Sculpt", "sculptMode": "Group Delay", "morph": 0.94, "delayWarp": 0.82, "sculptSpread": 0.88,
      "sculptAmpWeight": 0.45, "subSplit": 90.0, "transientBypass": 0.24, "width": 1.36, "autoCapture": True},
     sculpt_macros(-0.95), [r("Mod 1", "width", 0.25), r("Env", "filterHz", 0.22)]),

    ("23-peak-reorder-glitch", "Peak Reorder Glitch", "Sculpt",
     {"engineMode": "Sculpt", "sculptMode": "Group Delay", "morph": 0.95, "delayWarp": 0.78, "sculptSpread": 0.50,
      "sculptAmpWeight": 0.92, "captureBars": "1 bar", "subSplit": 85.0, "transientBypass": 0.18, "width": 1.30,
      "autoCapture": True},
     sculpt_macros(-0.92), [r("Mod 2", "sculptPos", 0.16), r("Flux", "toneTilt", 0.20)]),

    ("24-endless-phase-cloud", "Endless Phase Cloud", "Sculpt",
     {"engineMode": "Sculpt", "sculptMode": "Phase Cloud", "morph": 0.96, "delayWarp": 0.92, "sculptSpread": 0.78,
      "sculptAmpWeight": 0.50, "subSplit": 100.0, "transientBypass": 0.12, "toneTilt": -0.8, "width": 1.54,
      "autoCapture": True},
     sculpt_macros(-0.90), [r("Mod 1", "filterHz", 0.28), r("Mod 2", "width", 0.22)]),

    ("25-reverse-conjugate-sweep", "Reverse Conjugate Sweep", "Sculpt",
     {"engineMode": "Sculpt", "sculptMode": "Palindrome", "morph": 0.90, "delayWarp": -0.92, "sculptSpread": 0.70,
      "subSplit": 90.0, "transientBypass": 0.24, "filterMode": "Highpass", "filterHz": 120.0, "width": 1.38,
      "autoCapture": True},
     sculpt_macros(1.0), [r("Mod 1", "filterHz", 0.30), r("Mod 2", "toneTilt", 0.20)]),

    ("26-sixteenth-time-ripple", "Sixteenth Time Ripple", "Sculpt",
     {"engineMode": "Sculpt", "sculptMode": "Spectral Echo", "morph": 0.92, "delayWarp": 0.76, "echoRate": 16.0,
      "sculptSpread": 0.55, "sculptAmpWeight": 0.70, "captureBars": "1 bar", "subSplit": 85.0, "transientBypass": 0.34,
      "toneTilt": 0.8, "width": 1.36, "autoCapture": True},
     sculpt_macros(-0.88), [r("Mod 1", "toneTilt", 0.22), r("Flux", "width", 0.24)]),

    ("27-slow-gravity-melt", "Slow Gravity Melt", "Sculpt",
     {"engineMode": "Sculpt", "sculptMode": "Group Delay", "morph": 0.94, "delayWarp": -0.85, "sculptSpread": 0.94,
      "sculptAmpWeight": 0.30, "captureBars": "4 bars", "subSplit": 95.0, "transientBypass": 0.22, "toneTilt": -1.0,
      "width": 1.42, "autoCapture": True},
     sculpt_macros(0.95), [r("Mod 1", "filterHz", 0.24), r("Mod 2", "toneTilt", 0.18)]),

    ("28-frozen-vapor-horizon", "Frozen Vapor Horizon", "Sculpt",
     {"engineMode": "Sculpt", "sculptMode": "Phase Cloud", "morph": 0.95, "delayWarp": 0.88, "sculptSpread": 0.28,
      "subSplit": 105.0, "transientBypass": 0.10, "filterHz": 5800.0, "filterRes": 0.22, "toneTilt": -1.4,
      "width": 1.56, "autoCapture": True},
     sculpt_macros(-0.88), [r("Mod 1", "filterHz", 0.34), r("Mod 2", "width", 0.26)]),

    # --- CASCADE (8 — The 200-Point Fusion Mode!) ---
    ("29-self-ghost-cathedral", "Self Ghost Cathedral", "Cascade",
     {"engineMode": "Cascade", "targetSource": "Sculpt", "sculptMode": "Spectral Echo", "corpusWorld": "Glass",
      "morph": 0.78, "cascadeBalance": 0.55, "phaseCoherence": 0.80, "delayWarp": 0.78, "echoRate": 8.0,
      "corpusX": 0.62, "corpusY": 0.28, "corpusFollow": 0.42, "kernelLen": 115.0, "feedback": 0.24,
      "subSplit": 100.0, "transientBypass": 0.34, "width": 1.42, "autoCapture": True},
     cascade_macros(-0.55), [r("Mod 1", "morph", 0.18), r("Mod 2", "corpusX", 0.24)]),

    ("30-palindrome-choir-cascade", "Palindrome Choir Cascade", "Cascade",
     {"engineMode": "Cascade", "targetSource": "Sculpt", "sculptMode": "Palindrome", "corpusWorld": "Vocals",
      "morph": 0.80, "cascadeBalance": 0.52, "phaseCoherence": 0.76, "delayWarp": 0.92, "sculptSpread": 0.60,
      "corpusX": 0.48, "corpusY": 0.30, "corpusFollow": 0.36, "kernelLen": 125.0, "feedback": 0.20,
      "subSplit": 95.0, "transientBypass": 0.26, "width": 1.38, "autoCapture": True},
     cascade_macros(-0.52), [r("Mod 1", "corpusX", 0.24), r("Env", "morph", 0.18)]),

    ("31-glass-metal-alchemy", "Glass Metal Alchemy", "Cascade",
     {"engineMode": "Cascade", "targetSource": "Internal", "targetBank": "Glass Choir", "corpusWorld": "Metals",
      "morph": 0.76, "cascadeBalance": 0.58, "phaseCoherence": 0.82, "corpusX": 0.58, "corpusY": 0.34,
      "corpusFollow": 0.46, "kernelLen": 92.0, "feedback": 0.22, "subSplit": 100.0, "transientBypass": 0.36,
      "width": 1.36},
     cascade_macros(-0.58), [r("Mod 1", "morph", 0.20), r("Flux", "corpusX", 0.26)]),

    ("32-neuro-spring-reactor", "Neuro Spring Reactor", "Cascade",
     {"engineMode": "Cascade", "targetSource": "Internal", "targetBank": "Neuro Growl", "corpusWorld": "Springs",
      "morph": 0.80, "cascadeBalance": 0.48, "phaseCoherence": 0.88, "otSharpness": 0.70, "corpusX": 0.44,
      "corpusY": 0.48, "corpusFollow": 0.38, "kernelLen": 88.0, "feedback": 0.18, "subSplit": 100.0,
      "transientBypass": 0.44, "filterHz": 8200.0, "filterRes": 0.22, "width": 1.32},
     cascade_macros(0.52), [r("Mod 1", "filterHz", 0.28), r("Env", "corpusY", 0.24)]),

    ("33-gong-cavern-monolith", "Gong Cavern Monolith", "Cascade",
     {"engineMode": "Cascade", "targetSource": "Internal", "targetBank": "Metal Gong", "corpusWorld": "Caverns",
      "morph": 0.82, "cascadeBalance": 0.62, "phaseCoherence": 0.72, "corpusX": 0.32, "corpusY": 0.40,
      "corpusFollow": 0.26, "kernelLen": 195.0, "corpusDamp": 0.42, "feedback": 0.26, "subSplit": 105.0,
      "transientBypass": 0.32, "toneTilt": -1.4, "width": 1.46},
     cascade_macros(-0.62), [r("Mod 1", "corpusX", 0.22), r("Mod 2", "width", 0.24)]),

    ("34-vocal-wood-talking-box", "Vocal Wood Talking Box", "Cascade",
     {"engineMode": "Cascade", "targetSource": "Internal", "targetBank": "Vocal Formant", "corpusWorld": "Woods",
      "morph": 0.78, "cascadeBalance": 0.50, "phaseCoherence": 0.86, "otFormant": 0.40, "corpusX": 0.46,
      "corpusY": 0.26, "corpusFollow": 0.42, "kernelLen": 54.0, "corpusDamp": 0.34, "subSplit": 95.0,
      "transientBypass": 0.42, "width": 1.26},
     cascade_macros(0.50), [r("Mod 1", "morph", 0.22), r("Centroid", "corpusX", 0.24)]),

    ("35-crystal-grain-hyperdrive", "Crystal Grain Hyperdrive", "Cascade",
     {"engineMode": "Cascade", "targetSource": "Internal", "targetBank": "Crystal Bell", "corpusWorld": "Grains",
      "morph": 0.74, "transportShift": 12.0, "cascadeBalance": 0.56, "phaseCoherence": 0.78, "corpusX": 0.70,
      "corpusY": 0.38, "corpusFollow": 0.48, "kernelLen": 110.0, "feedback": 0.30, "stereoDecor": 0.64,
      "subSplit": 105.0, "transientBypass": 0.38, "toneTilt": 1.4, "width": 1.48},
     cascade_macros(-0.56), [r("Mod 1", "corpusX", 0.26), r("Flux", "feedback", 0.22)]),

    ("36-group-delay-reese-portal", "Group Delay Reese Portal", "Cascade",
     {"engineMode": "Cascade", "targetSource": "Sculpt", "sculptMode": "Group Delay", "corpusWorld": "Caverns",
      "morph": 0.82, "cascadeBalance": 0.50, "phaseCoherence": 0.84, "delayWarp": 0.80, "sculptSpread": 0.82,
      "sculptAmpWeight": 0.55, "corpusX": 0.38, "corpusY": 0.32, "corpusFollow": 0.35, "kernelLen": 145.0,
      "feedback": 0.20, "subSplit": 100.0, "transientBypass": 0.28, "width": 1.40, "autoCapture": True},
     cascade_macros(0.50), [r("Mod 1", "morph", 0.18), r("Mod 2", "corpusY", 0.22)]),
]


def main() -> None:
    PRESETS_DIR.mkdir(parents=True, exist_ok=True)
    for stem, name, category, overrides, (m_names, m_routes), extra_routes in PRESETS:
        doc = {"name": name, "category": category}
        merged = dict(BASE_DEFAULTS)
        merged.update(overrides)
        auto_cap = merged.pop("autoCapture", False)
        if auto_cap:
            doc["autoCapture"] = True
        doc.update(merged)
        doc["macroNames"] = m_names
        doc["modMatrix"] = extra_routes + m_routes
        out = PRESETS_DIR / f"{stem}.json"
        out.write_text(json.dumps(doc, indent=2) + "\n")
    print(f"Wrote {len(PRESETS)} factory presets to {PRESETS_DIR}")
    assign_script = Path(__file__).resolve().parent / "assign_macros.py"
    subprocess.run([sys.executable, str(assign_script), "--rewrite"], check=True)


if __name__ == "__main__":
    main()
