#!/usr/bin/env python3
"""Generate Bench's 36 flagship factory presets across 6 distinct categories, then run assign_macros.py."""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

PRESETS_DIR = Path(__file__).resolve().parent.parent / "presets"

LUT_CURVES = {
    "tube": [
        [0.0, -0.96, 0.0, "smooth"],
        [0.2, -0.78, 0.0, "smooth"],
        [0.5, 0.0, 0.0, "smooth"],
        [0.8, 0.78, 0.0, "smooth"],
        [1.0, 0.96, 0.0, "line"],
    ],
    "fold": [
        [0.0, 0.45, 0.0, "smooth"],
        [0.18, -0.94, 0.0, "smooth"],
        [0.5, 0.0, 0.0, "smooth"],
        [0.82, 0.94, 0.0, "smooth"],
        [1.0, -0.45, 0.0, "line"],
    ],
    "step": [
        [0.0, -0.92, 0.0, "hold"],
        [0.17, -0.6, 0.0, "hold"],
        [0.34, -0.25, 0.0, "hold"],
        [0.5, 0.0, 0.0, "hold"],
        [0.66, 0.25, 0.0, "hold"],
        [0.83, 0.6, 0.0, "hold"],
        [1.0, 0.92, 0.0, "line"],
    ],
    "diode": [
        [0.0, -0.98, 0.0, "smooth"],
        [0.32, -0.76, 0.0, "smooth"],
        [0.5, 0.0, 0.0, "smooth"],
        [0.64, 0.48, 0.0, "smooth"],
        [0.82, 0.62, 0.0, "smooth"],
        [1.0, 0.68, 0.0, "line"],
    ],
    "sineFold": [
        [0.0, -0.2, 0.0, "smooth"],
        [0.14, 0.88, 0.0, "smooth"],
        [0.32, -0.92, 0.0, "smooth"],
        [0.5, 0.0, 0.0, "smooth"],
        [0.68, 0.92, 0.0, "smooth"],
        [0.86, -0.88, 0.0, "smooth"],
        [1.0, 0.2, 0.0, "line"],
    ],
    "rectify": [
        [0.0, 0.95, 0.0, "smooth"],
        [0.25, 0.52, 0.0, "smooth"],
        [0.5, -0.3, 0.0, "smooth"],
        [0.75, 0.52, 0.0, "smooth"],
        [1.0, 0.95, 0.0, "line"],
    ],
    "linear": [
        [0.0, -1.0, 0.0, "line"],
        [1.0, 1.0, 0.0, "line"],
    ],
    "warmS": [
        [0.0, -0.92, 0.0, "smooth"],
        [0.28, -0.68, 0.0, "smooth"],
        [0.5, 0.0, 0.0, "smooth"],
        [0.72, 0.68, 0.0, "smooth"],
        [1.0, 0.92, 0.0, "line"],
    ],
}

BASE = {
    "macro1": 0.0, "macro2": 0.0, "macro3": 0.0, "macro4": 0.0,
    "macro5": 0.0, "macro6": 0.0, "macro7": 0.0, "macro8": 0.0,
    "splitMode": "STN", "splitFocus": 0.55, "splitLowHz": 180.0, "splitHighHz": 2400.0,
    "perfX": 0.0, "perfY": 0.0, "mix": 1.0, "outputGain": 0.0,
    "laneAMod1": "Bypass", "laneAAmt1": 0.40, "laneATone1": 0.50, "laneAChar1": 0.45,
    "laneAMod2": "Bypass", "laneAAmt2": 0.30, "laneATone2": 0.50, "laneAChar2": 0.35,
    "laneAGain": 0.0, "laneAWidth": 1.0,
    "laneBMod1": "Bypass", "laneBAmt1": 0.40, "laneBTone1": 0.50, "laneBChar1": 0.40,
    "laneBMod2": "Bypass", "laneBAmt2": 0.30, "laneBTone2": 0.50, "laneBChar2": 0.35,
    "laneBGain": 0.0, "laneBWidth": 1.0,
    "laneCMod1": "Bypass", "laneCAmt1": 0.35, "laneCTone1": 0.52, "laneCChar1": 0.35,
    "laneCMod2": "Bypass", "laneCAmt2": 0.30, "laneCTone2": 0.50, "laneCChar2": 0.35,
    "laneCGain": 0.0, "laneCWidth": 1.15,
    "busFeedback": 0.0, "filterHz": 16000.0, "filterRes": 0.10, "toneTilt": 0.0, "width": 1.0,
    "filterMode": "Lowpass", "subShield": True, "subSplit": 95.0, "limit": True, "ceiling": -0.3,
    "motion": 1.0, "laneAMute": False, "laneBMute": False, "laneCMute": False,
    "laneASolo": False, "laneBSolo": False, "laneCSolo": False, "curveDrive": 0.45,
    "quality": "2x Studio", "auditionLoop": "Off",
    "mod1On": True, "mod1Mode": "Sync", "mod1Rate": "1 bar", "mod1Feel": "Straight",
    "mod1Speed": 1.0, "mod1Swing": 0.5, "mod1Phase": 0.0, "mod1Depth": 0.42, "mod1Shape": "Sine",
    "mod1Hz": 1.2, "mod1Sustain": 1.0, "mod1Loop": False, "mod1Follow": "Own", "mod1Ratio": "\u00d71",
    "mod2On": True, "mod2Mode": "Sync", "mod2Rate": "1/2", "mod2Feel": "Straight",
    "mod2Speed": 1.0, "mod2Swing": 0.5, "mod2Phase": 0.0, "mod2Depth": 0.32, "mod2Shape": "Triangle",
    "mod2Hz": 2.4, "mod2Sustain": 1.0, "mod2Loop": False, "mod2Follow": "Own", "mod2Ratio": "\u00d71",
}


def r(src: str, dst: str, amt: float) -> dict:
    return {"source": src, "dest": dst, "amount": round(amt, 3)}


PRESETS = [
    # ---- 1. STN Surgical (01..06) ----
    ("01-stn-surgical-sculpt", "STN Surgical Sculpt", "STN Surgical", "tube", {
        "splitMode": "STN", "splitFocus": 0.58,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.42, "laneATone1": 0.50, "laneAChar1": 0.72,
        "laneAMod2": "Z-Plane", "laneAAmt2": 0.32, "laneATone2": 0.45, "laneAChar2": 0.42, "laneAWidth": 0.95,
        "laneBMod1": "Trans Chirp", "laneBAmt1": 0.45, "laneBTone1": 0.48, "laneBChar1": 0.35,
        "laneBMod2": "Spice ADAA2", "laneBAmt2": 0.25, "laneBTone2": 0.35, "laneBChar2": 0.25,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.32, "laneCTone1": 0.56, "laneCChar1": 0.25,
        "laneCMod2": "12-Pole Phaser", "laneCAmt2": 0.35, "laneCTone2": 0.52, "laneCChar2": 0.45, "laneCWidth": 1.25,
    }, [r("Mod 1", "laneATone2", 0.14), r("Mod 2", "laneCTone2", 0.16)]),

    ("02-sine-body-glaze", "Sine Body Glaze", "STN Surgical", "warmS", {
        "splitMode": "STN", "splitFocus": 0.68,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.52, "laneATone1": 0.54, "laneAChar1": 0.80,
        "laneAMod2": "Post-P1", "laneAAmt2": 0.28, "laneATone2": 0.72, "laneAChar2": 0.18, "laneAGain": 1.2,
        "laneBMod1": "Trans Chirp", "laneBAmt1": 0.32, "laneBTone1": 0.62, "laneBChar1": 0.22,
        "laneCMod1": "12-Pole Phaser", "laneCAmt1": 0.42, "laneCTone1": 0.64, "laneCChar1": 0.62, "laneCWidth": 1.40,
        "toneTilt": 1.2,
    }, [r("Mod 1", "laneCTone1", 0.22), r("Env B", "laneCAmt1", 0.24)]),

    ("03-transient-laser-whip", "Transient Laser Whip", "STN Surgical", "tube", {
        "splitMode": "STN", "splitFocus": 0.74,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.30, "laneATone1": 0.50, "laneAChar1": 0.65,
        "laneBMod1": "Trans Chirp", "laneBAmt1": 0.62, "laneBTone1": 0.42, "laneBChar1": 0.82,
        "laneBMod2": "Spice ADAA2", "laneBAmt2": 0.34, "laneBTone2": 0.12, "laneBChar2": 0.20, "laneBGain": 1.5,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.38, "laneCTone1": 0.62, "laneCChar1": 0.38, "laneCWidth": 1.30,
    }, [r("Mod 2", "laneBTone1", 0.20), r("Env B", "laneCTone1", 0.18)]),

    ("04-noise-halo-shimmer", "Noise Halo Shimmer", "STN Surgical", "warmS", {
        "splitMode": "STN", "splitFocus": 0.64,
        "laneAMod1": "Post-P1", "laneAAmt1": 0.28, "laneATone1": 0.56, "laneAChar1": 0.12, "laneAWidth": 0.72,
        "laneBMod1": "Trans Chirp", "laneBAmt1": 0.38, "laneBTone1": 0.55, "laneBChar1": 0.30,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.55, "laneCTone1": 0.66, "laneCChar1": 0.58,
        "laneCMod2": "12-Pole Phaser", "laneCAmt2": 0.52, "laneCTone2": 0.68, "laneCChar2": 0.72,
        "laneCGain": 1.8, "laneCWidth": 1.55, "width": 1.15,
    }, [r("Mod 1", "laneCTone2", 0.28), r("Mod 2", "laneCTone1", 0.14)]),

    ("05-harmonic-exciter-split", "Harmonic Exciter Split", "STN Surgical", "diode", {
        "splitMode": "STN", "splitFocus": 0.56, "curveDrive": 0.58,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.48, "laneATone1": 0.58, "laneAChar1": 0.78,
        "laneBMod1": "Spice ADAA2", "laneBAmt1": 0.42, "laneBTone1": 0.22, "laneBChar1": 0.42,
        "laneCMod1": "Rate+Follow", "laneCAmt1": 0.32, "laneCTone1": 0.76, "laneCChar1": 0.15,
        "laneCMod2": "Bode Shift", "laneCAmt2": 0.26, "laneCTone2": 0.54, "laneCChar2": 0.35, "laneCWidth": 1.32,
    }, [r("Env A", "laneAAmt1", 0.18), r("Mod 1", "laneCTone1", 0.14)]),

    ("06-cross-lane-echo-web", "Cross-Lane Echo Web", "STN Surgical", "tube", {
        "splitMode": "STN", "splitFocus": 0.62, "busFeedback": 0.24, "outputGain": 2.4,
        "laneAMod1": "Z-Plane", "laneAAmt1": 0.44, "laneATone1": 0.48, "laneAChar1": 0.52,
        "laneBMod1": "Rattle SAV", "laneBAmt1": 0.34, "laneBTone1": 0.52, "laneBChar1": 0.42,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.42, "laneCTone1": 0.58, "laneCChar1": 0.52,
        "laneCMod2": "12-Pole Phaser", "laneCAmt2": 0.40, "laneCTone2": 0.44, "laneCChar2": 0.68, "laneCWidth": 1.35,
    }, [r("Env B", "laneAAmt1", 0.26), r("Env B", "laneCTone1", 0.20), r("Mod 1", "laneCTone2", 0.22)]),

    # ---- 2. Neuro Bass (07..12) ----
    ("07-reese-zplane-furnace", "Reese Z-Plane Furnace", "Neuro Bass", "fold", {
        "splitMode": "3-Band", "splitLowHz": 135.0, "splitHighHz": 2600.0, "curveDrive": 0.62,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.34, "laneATone1": 0.50, "laneAChar1": 0.55, "laneAWidth": 0.15,
        "laneBMod1": "Z-Plane", "laneBAmt1": 0.42, "laneBTone1": 0.52, "laneBChar1": 0.68,
        "laneBMod2": "Spice ADAA2", "laneBAmt2": 0.46, "laneBTone2": 0.38, "laneBChar2": 0.32, "laneBGain": 1.4,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.35, "laneCTone1": 0.55, "laneCChar1": 0.42,
        "laneCMod2": "12-Pole Phaser", "laneCAmt2": 0.44, "laneCTone2": 0.58, "laneCChar2": 0.72, "laneCWidth": 1.45,
        "subSplit": 105.0,
    }, [r("Mod 1", "laneBAmt1", 0.26), r("Mod 2", "laneCTone2", 0.22)]),

    ("08-sub-locked-growl-rack", "Sub-Locked Growl Rack", "Neuro Bass", "diode", {
        "splitMode": "M/S + Sub", "splitLowHz": 125.0, "curveDrive": 0.56,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.32, "laneATone1": 0.50, "laneAChar1": 0.60, "laneAWidth": 0.0,
        "laneBMod1": "Post-P1", "laneBAmt1": 0.55, "laneBTone1": 0.58, "laneBChar1": 0.62,
        "laneBMod2": "Spice ADAA2", "laneBAmt2": 0.48, "laneBTone2": 0.68, "laneBChar2": 0.25, "laneBGain": 1.0,
        "laneCMod1": "Z-Plane", "laneCAmt1": 0.58, "laneCTone1": 0.54, "laneCChar1": 0.64,
        "laneCMod2": "12-Pole Phaser", "laneCAmt2": 0.45, "laneCTone2": 0.48, "laneCChar2": 0.76, "laneCWidth": 1.40,
    }, [r("Mod 1", "laneBTone1", 0.20), r("Mod 2", "laneCAmt1", 0.24)]),

    ("09-talking-stagger-monster", "Talking Stagger Monster", "Neuro Bass", "tube", {
        "splitMode": "3-Band", "splitLowHz": 145.0, "splitHighHz": 3100.0,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.28, "laneATone1": 0.50, "laneAChar1": 0.52, "laneAWidth": 0.10,
        "laneBMod1": "Post-P1", "laneBAmt1": 0.62, "laneBTone1": 0.52, "laneBChar1": 0.85,
        "laneBMod2": "Trans Chirp", "laneBAmt2": 0.38, "laneBTone2": 0.44, "laneBChar2": 0.55, "laneBGain": 1.6,
        "laneCMod1": "Spice ADAA2", "laneCAmt1": 0.42, "laneCTone1": 0.86, "laneCChar1": 0.28, "laneCWidth": 1.30,
    }, [r("Mod 1", "laneBTone1", 0.24), r("Env A", "laneBAmt1", 0.18)]),

    ("10-west-fold-reese-splitter", "West Fold Reese Splitter", "Neuro Bass", "sineFold", {
        "splitMode": "3-Band", "splitLowHz": 140.0, "splitHighHz": 2200.0, "curveDrive": 0.52,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.30, "laneATone1": 0.50, "laneAChar1": 0.45, "laneAWidth": 0.05,
        "laneBMod1": "Spice ADAA2", "laneBAmt1": 0.52, "laneBTone1": 0.42, "laneBChar1": 0.72,
        "laneBMod2": "Z-Plane", "laneBAmt2": 0.48, "laneBTone2": 0.46, "laneBChar2": 0.58,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.34, "laneCTone1": 0.45, "laneCChar1": 0.45, "laneCWidth": 1.42,
    }, [r("Mod 1", "laneBAmt2", 0.28), r("Mod 2", "laneBChar1", 0.18)]),

    ("11-neuro-mid-slicer", "Neuro Mid Slicer", "Neuro Bass", "step", {
        "splitMode": "STN", "splitFocus": 0.60, "curveDrive": 0.55, "outputGain": 2.2,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.46, "laneATone1": 0.52, "laneAChar1": 0.68,
        "laneAMod2": "Z-Plane", "laneAAmt2": 0.55, "laneATone2": 0.50, "laneAChar2": 0.62,
        "laneBMod1": "Rattle SAV", "laneBAmt1": 0.36, "laneBTone1": 0.46, "laneBChar1": 0.52,
        "laneCMod1": "12-Pole Phaser", "laneCAmt1": 0.54, "laneCTone1": 0.56, "laneCChar1": 0.78, "laneCWidth": 1.38,
    }, [r("Mod 1", "laneAAmt2", 0.25), r("Mod 2", "laneCTone1", 0.22)]),

    ("12-acid-ladder-monolith", "Acid Ladder Monolith", "Neuro Bass", "diode", {
        "splitMode": "M/S + Sub", "splitLowHz": 130.0,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.35, "laneATone1": 0.50, "laneAChar1": 0.62, "laneAWidth": 0.0,
        "laneBMod1": "Post-P1", "laneBAmt1": 0.64, "laneBTone1": 0.48, "laneBChar1": 0.22,
        "laneBMod2": "Spice ADAA2", "laneBAmt2": 0.40, "laneBTone2": 0.25, "laneBChar2": 0.18, "laneBGain": 1.2,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.40, "laneCTone1": 0.57, "laneCChar1": 0.48, "laneCWidth": 1.48,
        "filterHz": 12000.0, "filterRes": 0.18,
    }, [r("Mod 1", "laneBTone1", 0.26), r("Env B", "laneBAmt1", 0.20)]),

    # ---- 3. Breakbeat & Drums (13..18) ----
    ("13-drum-bus-snap-bench", "Drum Bus Snap Bench", "Breakbeat & Drums", "tube", {
        "splitMode": "STN", "splitFocus": 0.64,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.44, "laneATone1": 0.50, "laneAChar1": 0.72, "laneAGain": 0.6,
        "laneBMod1": "Trans Chirp", "laneBAmt1": 0.56, "laneBTone1": 0.54, "laneBChar1": 0.32,
        "laneBMod2": "Spice ADAA2", "laneBAmt2": 0.30, "laneBTone2": 0.08, "laneBChar2": 0.12, "laneBGain": 1.2,
        "laneCMod1": "Spice ADAA2", "laneCAmt1": 0.28, "laneCTone1": 0.12, "laneCChar1": 0.10, "laneCWidth": 1.24,
        "toneTilt": 0.8,
    }, [r("Env B", "laneBGain", 0.12)]),

    ("14-jungle-break-crusher", "Jungle Break Crusher", "Breakbeat & Drums", "diode", {
        "splitMode": "STN", "splitFocus": 0.54, "curveDrive": 0.52,
        "laneAMod1": "Z-Plane", "laneAAmt1": 0.28, "laneATone1": 0.44, "laneAChar1": 0.45,
        "laneBMod1": "Rate+Follow", "laneBAmt1": 0.44, "laneBTone1": 0.62, "laneBChar1": 0.46,
        "laneBMod2": "Trans Chirp", "laneBAmt2": 0.48, "laneBTone2": 0.48, "laneBChar2": 0.40,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.36, "laneCTone1": 0.58, "laneCChar1": 0.34, "laneCWidth": 1.32,
    }, [r("Mod 2", "laneBTone1", 0.18), r("Env B", "laneCAmt1", 0.22)]),

    ("15-snare-wire-rattle", "Snare Wire Rattle", "Breakbeat & Drums", "tube", {
        "splitMode": "STN", "splitFocus": 0.62,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.38, "laneATone1": 0.50, "laneAChar1": 0.68,
        "laneBMod1": "Rattle SAV", "laneBAmt1": 0.48, "laneBTone1": 0.58, "laneBChar1": 0.56,
        "laneBMod2": "Trans Chirp", "laneBAmt2": 0.40, "laneBTone2": 0.60, "laneBChar2": 0.28,
        "laneCMod1": "Rattle SAV", "laneCAmt1": 0.38, "laneCTone1": 0.72, "laneCChar1": 0.64, "laneCWidth": 1.34,
    }, [r("Env B", "laneBChar1", 0.22), r("Mod 1", "laneCTone1", 0.16)]),

    ("16-parallel-smash-console", "Parallel Smash Console", "Breakbeat & Drums", "diode", {
        "splitMode": "Parallel", "curveDrive": 0.60,
        "laneAMod1": "Trans Chirp", "laneAAmt1": 0.52, "laneATone1": 0.52, "laneAChar1": 0.25, "laneAGain": 1.2,
        "laneBMod1": "Spice ADAA2", "laneBAmt1": 0.58, "laneBTone1": 0.88, "laneBChar1": 0.28,
        "laneBMod2": "LUT-ADAA", "laneBAmt2": 0.42, "laneBTone2": 0.55, "laneBChar2": 0.70, "laneBGain": -1.5,
        "laneCMod1": "12-Pole Phaser", "laneCAmt1": 0.46, "laneCTone1": 0.62, "laneCChar1": 0.64,
        "laneCGain": -2.0, "laneCWidth": 1.45,
    }, [r("Mod 1", "laneCTone1", 0.24)]),

    ("17-dispersion-kick-whip", "Dispersion Kick Whip", "Breakbeat & Drums", "tube", {
        "splitMode": "3-Band", "splitLowHz": 195.0, "splitHighHz": 2800.0,
        "laneAMod1": "Trans Chirp", "laneAAmt1": 0.46, "laneATone1": 0.26, "laneAChar1": 0.78, "laneAWidth": 0.15,
        "laneBMod1": "Spice ADAA2", "laneBAmt1": 0.44, "laneBTone1": 0.24, "laneBChar1": 0.22,
        "laneCMod1": "LUT-ADAA", "laneCAmt1": 0.34, "laneCTone1": 0.54, "laneCChar1": 0.65, "laneCWidth": 1.28,
        "toneTilt": 0.6,
    }, [r("Env A", "laneATone1", 0.18)]),

    ("18-amen-transient-scalpel", "Amen Transient Scalpel", "Breakbeat & Drums", "diode", {
        "splitMode": "STN", "splitFocus": 0.70, "curveDrive": 0.54,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.42, "laneATone1": 0.46, "laneAChar1": 0.74,
        "laneBMod1": "Trans Chirp", "laneBAmt1": 0.64, "laneBTone1": 0.56, "laneBChar1": 0.64,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.38, "laneCTone1": 0.44, "laneCChar1": 0.44,
        "laneCMod2": "Rate+Follow", "laneCAmt2": 0.24, "laneCTone2": 0.72, "laneCChar2": 0.18, "laneCWidth": 1.36,
    }, [r("Env B", "laneCGain", -0.22), r("Mod 2", "laneCTone1", 0.16)]),

    # ---- 4. Chaos FM/PLL (19..24) ----
    ("19-loopback-fm-reactor", "Loopback FM Reactor", "Chaos FM/PLL", "fold", {
        "splitMode": "STN", "splitFocus": 0.58, "busFeedback": 0.18, "outputGain": 3.0,
        "laneAMod1": "Loopback FM", "laneAAmt1": 0.46, "laneATone1": 0.42, "laneAChar1": 0.48,
        "laneAMod2": "Z-Plane", "laneAAmt2": 0.36, "laneATone2": 0.52, "laneAChar2": 0.48,
        "laneBMod1": "Trans Chirp", "laneBAmt1": 0.44, "laneBTone1": 0.54, "laneBChar1": 0.42,
        "laneCMod1": "Loopback FM", "laneCAmt1": 0.42, "laneCTone1": 0.68, "laneCChar1": 0.62, "laneCWidth": 1.35,
    }, [r("Mod 1", "laneATone1", 0.18), r("Mod 2", "laneCTone1", 0.20)]),

    ("20-schumann-pll-sub-chaos", "Schumann PLL Sub Chaos", "Chaos FM/PLL", "tube", {
        "splitMode": "3-Band", "splitLowHz": 165.0, "splitHighHz": 2400.0, "busFeedback": 0.16,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.36, "laneATone1": 0.50, "laneAChar1": 0.62, "laneAWidth": 0.12,
        "laneBMod1": "Schumann PLL", "laneBAmt1": 0.48, "laneBTone1": 0.26, "laneBChar1": 0.45,
        "laneBMod2": "Post-P1", "laneBAmt2": 0.42, "laneBTone2": 0.62, "laneBChar2": 0.25,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.38, "laneCTone1": 0.60, "laneCChar1": 0.50, "laneCWidth": 1.32,
    }, [r("Mod 1", "laneBChar1", 0.24), r("Mod 2", "laneBTone2", 0.20)]),

    ("21-sav-metal-collision", "SAV Metal Collision", "Chaos FM/PLL", "sineFold", {
        "splitMode": "STN", "splitFocus": 0.60, "outputGain": 2.6,
        "laneAMod1": "Rattle SAV", "laneAAmt1": 0.42, "laneATone1": 0.38, "laneAChar1": 0.54,
        "laneBMod1": "Rattle SAV", "laneBAmt1": 0.56, "laneBTone1": 0.58, "laneBChar1": 0.68,
        "laneBMod2": "Spice ADAA2", "laneBAmt2": 0.32, "laneBTone2": 0.54, "laneBChar2": 0.35,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.44, "laneCTone1": 0.62, "laneCChar1": 0.48, "laneCWidth": 1.42,
    }, [r("Env B", "laneBChar1", 0.24), r("Mod 1", "laneATone1", 0.18)]),

    ("22-cross-bus-feedback-lab", "Cross-Bus Feedback Lab", "Chaos FM/PLL", "fold", {
        "splitMode": "Parallel", "busFeedback": 0.44, "outputGain": 5.5,
        "laneAMod1": "Loopback FM", "laneAAmt1": 0.42, "laneATone1": 0.48, "laneAChar1": 0.52,
        "laneBMod1": "Bode Shift", "laneBAmt1": 0.46, "laneBTone1": 0.58, "laneBChar1": 0.42,
        "laneCMod1": "12-Pole Phaser", "laneCAmt1": 0.56, "laneCTone1": 0.52, "laneCChar1": 0.78, "laneCWidth": 1.45,
    }, [r("Mod 1", "laneCTone1", 0.26), r("Mod 2", "laneBTone1", 0.14)]),

    ("23-pll-harmonic-glitch", "PLL Harmonic Glitch", "Chaos FM/PLL", "step", {
        "splitMode": "STN", "splitFocus": 0.56,
        "laneAMod1": "Schumann PLL", "laneAAmt1": 0.44, "laneATone1": 0.52, "laneAChar1": 0.62,
        "laneBMod1": "Rate+Follow", "laneBAmt1": 0.52, "laneBTone1": 0.46, "laneBChar1": 0.52,
        "laneCMod1": "Z-Plane", "laneCAmt1": 0.62, "laneCTone1": 0.60, "laneCChar1": 0.72, "laneCWidth": 1.38,
    }, [r("Mod 2", "laneBTone1", 0.24), r("Mod 1", "laneCAmt1", 0.24)]),

    ("24-metallic-bell-forge", "Metallic Bell Forge", "Chaos FM/PLL", "tube", {
        "splitMode": "3-Band", "splitLowHz": 170.0, "splitHighHz": 2100.0,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.30, "laneATone1": 0.50, "laneAChar1": 0.58, "laneAWidth": 0.15,
        "laneBMod1": "Loopback FM", "laneBAmt1": 0.48, "laneBTone1": 0.64, "laneBChar1": 0.44,
        "laneCMod1": "Rattle SAV", "laneCAmt1": 0.54, "laneCTone1": 0.72, "laneCChar1": 0.66,
        "laneCMod2": "Bode Shift", "laneCAmt2": 0.32, "laneCTone2": 0.56, "laneCChar2": 0.40, "laneCWidth": 1.42,
    }, [r("Mod 1", "laneBTone1", 0.18), r("Mod 2", "laneCTone1", 0.20)]),

    # ---- 5. LUT Shaper Lab (25..30) ----
    ("25-custom-tube-console", "Custom Tube Console", "LUT Shaper Lab", "tube", {
        "splitMode": "3-Band", "splitLowHz": 160.0, "splitHighHz": 2800.0, "curveDrive": 0.55,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.42, "laneATone1": 0.50, "laneAChar1": 0.78,
        "laneBMod1": "LUT-ADAA", "laneBAmt1": 0.48, "laneBTone1": 0.52, "laneBChar1": 0.82,
        "laneCMod1": "LUT-ADAA", "laneCAmt1": 0.36, "laneCTone1": 0.54, "laneCChar1": 0.68, "laneCWidth": 1.22,
    }, [r("Env A", "laneAAmt1", 0.14), r("Env B", "laneBAmt1", 0.16)]),

    ("26-sinefold-harmonic-prism", "SineFold Harmonic Prism", "LUT Shaper Lab", "sineFold", {
        "splitMode": "STN", "splitFocus": 0.62, "curveDrive": 0.58,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.52, "laneATone1": 0.52, "laneAChar1": 0.76,
        "laneAMod2": "Z-Plane", "laneAAmt2": 0.38, "laneATone2": 0.54, "laneAChar2": 0.50,
        "laneBMod1": "Trans Chirp", "laneBAmt1": 0.42, "laneBTone1": 0.52, "laneBChar1": 0.35,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.36, "laneCTone1": 0.58, "laneCChar1": 0.42, "laneCWidth": 1.38,
    }, [r("Mod 1", "laneAAmt2", 0.22), r("Env A", "curveDrive", 0.18)]),

    ("27-diode-asymmetric-bark", "Diode Asymmetric Bark", "LUT Shaper Lab", "diode", {
        "splitMode": "M/S + Sub", "splitLowHz": 135.0, "curveDrive": 0.64,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.32, "laneATone1": 0.50, "laneAChar1": 0.62, "laneAWidth": 0.0,
        "laneBMod1": "LUT-ADAA", "laneBAmt1": 0.56, "laneBTone1": 0.60, "laneBChar1": 0.85,
        "laneBMod2": "Post-P1", "laneBAmt2": 0.32, "laneBTone2": 0.74, "laneBChar2": 0.18,
        "laneCMod1": "12-Pole Phaser", "laneCAmt1": 0.46, "laneCTone1": 0.58, "laneCChar1": 0.68, "laneCWidth": 1.36,
    }, [r("Mod 1", "laneCTone1", 0.24)]),

    ("28-stairstep-quantizer-lab", "Stairstep Quantizer Lab", "LUT Shaper Lab", "step", {
        "splitMode": "STN", "splitFocus": 0.58, "curveDrive": 0.60,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.54, "laneATone1": 0.50, "laneAChar1": 0.74,
        "laneBMod1": "Rate+Follow", "laneBAmt1": 0.42, "laneBTone1": 0.58, "laneBChar1": 0.38,
        "laneCMod1": "12-Pole Phaser", "laneCAmt1": 0.44, "laneCTone1": 0.64, "laneCChar1": 0.66, "laneCWidth": 1.34,
    }, [r("Mod 2", "laneBTone1", 0.20), r("Mod 1", "laneCTone1", 0.18)]),

    ("29-rectifier-octave-doubler", "Rectifier Octave Doubler", "LUT Shaper Lab", "rectify", {
        "splitMode": "3-Band", "splitLowHz": 175.0, "splitHighHz": 2600.0, "curveDrive": 0.54,
        "laneAMod1": "Post-P1", "laneAAmt1": 0.32, "laneATone1": 0.34, "laneAChar1": 0.18, "laneAWidth": 0.15,
        "laneBMod1": "LUT-ADAA", "laneBAmt1": 0.54, "laneBTone1": 0.52, "laneBChar1": 0.76,
        "laneBMod2": "Z-Plane", "laneBAmt2": 0.34, "laneBTone2": 0.50, "laneBChar2": 0.48,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.32, "laneCTone1": 0.54, "laneCChar1": 0.36, "laneCWidth": 1.32,
    }, [r("Mod 1", "laneBTone2", 0.20)]),

    ("30-west-coast-fold-bench", "West-Coast Fold Bench", "LUT Shaper Lab", "fold", {
        "splitMode": "Parallel", "curveDrive": 0.42,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.36, "laneATone1": 0.54, "laneAChar1": 0.78,
        "laneBMod1": "Spice ADAA2", "laneBAmt1": 0.46, "laneBTone1": 0.42, "laneBChar1": 0.68,
        "laneCMod1": "Trans Chirp", "laneCAmt1": 0.52, "laneCTone1": 0.58, "laneCChar1": 0.62, "laneCWidth": 1.28,
    }, [r("Env A", "laneBAmt1", 0.18), r("Mod 1", "laneCTone1", 0.20)]),

    # ---- 6. Multiband Master (31..36) ----
    ("31-master-glue-lr4", "Master Glue LR4", "Multiband Master", "warmS", {
        "splitMode": "3-Band", "splitLowHz": 150.0, "splitHighHz": 3200.0, "curveDrive": 0.38,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.26, "laneATone1": 0.50, "laneAChar1": 0.58, "laneAWidth": 0.20,
        "laneBMod1": "LUT-ADAA", "laneBAmt1": 0.30, "laneBTone1": 0.51, "laneBChar1": 0.60,
        "laneCMod1": "Spice ADAA2", "laneCAmt1": 0.22, "laneCTone1": 0.06, "laneCChar1": 0.08, "laneCWidth": 1.18,
        "subSplit": 88.0, "toneTilt": 0.4,
    }, []),

    ("32-mid-side-air-polish", "Mid-Side Air Polish", "Multiband Master", "warmS", {
        "splitMode": "M/S + Sub", "splitLowHz": 120.0, "curveDrive": 0.36,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.24, "laneATone1": 0.50, "laneAChar1": 0.52, "laneAWidth": 0.0,
        "laneBMod1": "Spice ADAA2", "laneBAmt1": 0.24, "laneBTone1": 0.08, "laneBChar1": 0.08,
        "laneCMod1": "Bode Shift", "laneCAmt1": 0.22, "laneCTone1": 0.515, "laneCChar1": 0.24,
        "laneCMod2": "12-Pole Phaser", "laneCAmt2": 0.24, "laneCTone2": 0.68, "laneCChar2": 0.56,
        "laneCGain": 0.8, "laneCWidth": 1.28, "toneTilt": 0.6,
    }, [r("Mod 1", "laneCTone2", 0.16)]),

    ("33-sub-shield-punch-bus", "Sub Shield Punch Bus", "Multiband Master", "tube", {
        "splitMode": "3-Band", "splitLowHz": 165.0, "splitHighHz": 2600.0, "subSplit": 92.0,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.32, "laneATone1": 0.50, "laneAChar1": 0.64, "laneAWidth": 0.08,
        "laneBMod1": "Trans Chirp", "laneBAmt1": 0.42, "laneBTone1": 0.56, "laneBChar1": 0.24,
        "laneCMod1": "Spice ADAA2", "laneCAmt1": 0.26, "laneCTone1": 0.08, "laneCChar1": 0.10, "laneCWidth": 1.20,
        "toneTilt": 0.5,
    }, []),

    ("34-parallel-tape-console", "Parallel Tape Console", "Multiband Master", "diode", {
        "splitMode": "Parallel", "curveDrive": 0.48,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.36, "laneATone1": 0.52, "laneAChar1": 0.72, "laneAGain": 0.5,
        "laneBMod1": "Post-P1", "laneBAmt1": 0.24, "laneBTone1": 0.82, "laneBChar1": 0.14, "laneBGain": 0.0,
        "laneCMod1": "Trans Chirp", "laneCAmt1": 0.32, "laneCTone1": 0.60, "laneCChar1": 0.18, "laneCGain": -0.5,
        "laneCWidth": 1.22, "width": 1.06,
    }, []),

    ("35-stn-clean-de-harshener", "STN Clean Sculptor", "Multiband Master", "warmS", {
        "splitMode": "STN", "splitFocus": 0.66, "curveDrive": 0.38,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.30, "laneATone1": 0.50, "laneAChar1": 0.62, "laneAGain": 0.6,
        "laneBMod1": "Trans Chirp", "laneBAmt1": 0.34, "laneBTone1": 0.52, "laneBChar1": 0.18,
        "laneCMod1": "Post-P1", "laneCAmt1": 0.22, "laneCTone1": 0.68, "laneCChar1": 0.16,
        "laneCGain": -1.8, "laneCWidth": 1.18,
    }, []),

    ("36-wide-club-finisher", "Wide Club Finisher", "Multiband Master", "tube", {
        "splitMode": "M/S + Sub", "splitLowHz": 115.0, "subSplit": 90.0, "curveDrive": 0.44,
        "laneAMod1": "LUT-ADAA", "laneAAmt1": 0.30, "laneATone1": 0.50, "laneAChar1": 0.62, "laneAWidth": 0.0,
        "laneBMod1": "Trans Chirp", "laneBAmt1": 0.38, "laneBTone1": 0.54, "laneBChar1": 0.22,
        "laneBMod2": "Spice ADAA2", "laneBAmt2": 0.24, "laneBTone2": 0.14, "laneBChar2": 0.10,
        "laneCMod1": "12-Pole Phaser", "laneCAmt1": 0.28, "laneCTone1": 0.64, "laneCChar1": 0.58,
        "laneCGain": 1.0, "laneCWidth": 1.34, "width": 1.08, "toneTilt": 0.5,
    }, [r("Mod 1", "laneCTone1", 0.18)]),
]


def main() -> int:
    PRESETS_DIR.mkdir(parents=True, exist_ok=True)
    for old in PRESETS_DIR.glob("*.json"):
        old.unlink()

    for slug, name, category, lut_key, overrides, extra_routes in PRESETS:
        data = {"name": name, "category": category}
        data.update(BASE)
        data.update(overrides)
        data["lutCurve"] = LUT_CURVES[lut_key]
        data["macroNames"] = ["M1", "M2", "M3", "M4", "M5", "M6", "M7", "M8"]
        data["modMatrix"] = extra_routes
        out_path = PRESETS_DIR / f"{slug}.json"
        out_path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")

    print(f"Wrote {len(PRESETS)} base presets to {PRESETS_DIR}")
    assign_script = Path(__file__).resolve().parent / "assign_macros.py"
    subprocess.run([sys.executable, str(assign_script), "--rewrite"], check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
