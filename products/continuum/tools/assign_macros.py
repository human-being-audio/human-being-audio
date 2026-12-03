#!/usr/bin/env python3
"""Canonical macro & route author for Continuum's 36 factory presets.

Reads each preset's resting parameter state, preserves its non-macro expressive routes
(Mod 1..6, Env, Centroid, Flux, MIDI), and assigns 8 bespoke, non-clamping, level-safe
macros tailored to the preset's active engine, Sculpt mode, and resting tone.

Usage:
  python3 products/continuum/tools/assign_macros.py --rewrite
  python3 products/continuum/tools/assign_macros.py --check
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

# Early-entry MapCurve so 14 kHz lowpass sweeps enter the audible mid-band smoothly in the first half
# while continuing deep into the low-mid range across the second half!
EARLY_FILTER_MAP = [
    [0.0, 0.0, 0.0, "smooth"],
    [0.45, 0.68, 0.0, "smooth"],
    [1.0, 1.0, 0.0, "smooth"],
]


def route(src: str, dst: str, amt: float, map_curve: list | None = None) -> dict:
    d: dict = {"source": src, "dest": dst, "amount": round(float(amt), 3)}
    if map_curve is not None:
        d["map"] = map_curve
    return d


def non_clamping_dir(val: float, lo: float = 0.0, hi: float = 1.0, reach: float = 1.0, max_mag: float = 0.90) -> float:
    """Choose the direction with more headroom and cap travel so the second half never clamps."""
    up = (hi - val) / reach
    dn = (val - lo) / reach
    if up >= dn:
        return min(max_mag, up)
    return -min(max_mag, dn)


def build_filter_routes(macro: str, preset: dict) -> tuple[str, list[dict]]:
    fmode = preset.get("filterMode", "Lowpass")
    fhz = float(preset.get("filterHz", 14000.0))
    fres = float(preset.get("filterRes", 0.10))
    if fmode == "Highpass":
        return "Highpass", [
            route(macro, "filterHz", 0.90 if fhz < 800.0 else -0.82),
            route(macro, "filterRes", 0.45 if fres < 0.35 else -0.35),
        ]
    if fmode in ("Bandpass", "Notch"):
        return "Filter", [
            route(macro, "filterHz", -0.78 if fhz > 1400.0 else 0.78),
            route(macro, "filterRes", 0.42 if fres < 0.40 else -0.35),
        ]
    # Lowpass: 5-octave reach sweeps 14 kHz -> 1.5 kHz (half, via Early MapCurve) -> 440 Hz (full)
    if fhz >= 9000.0:
        out = [
            route(macro, "filterHz", -1.0, EARLY_FILTER_MAP),
            route(macro, "filterRes", 0.42 if fres < 0.30 else 0.24),
            route(macro, "toneTilt", -0.34),
        ]
        if preset.get("engineMode") == "Cascade":
            out.append(route(macro, "outputGain", -0.10))
        return "Filter", out
    amt = -0.86 if fhz >= 1000.0 else 0.80
    out = [route(macro, "filterHz", amt, EARLY_FILTER_MAP if amt < 0.0 else None)]
    if amt < 0.0:
        out.append(route(macro, "filterRes", 0.40 if fres < 0.30 else 0.24))
        out.append(route(macro, "toneTilt", -0.32))
    else:
        out.append(route(macro, "toneTilt", 0.28))
    return "Filter", out


def build_space_routes(macro: str, preset: dict, allow_mix: bool = False) -> tuple[str, list[dict]]:
    width = float(preset.get("width", 1.12))
    decor = float(preset.get("stereoDecor", 0.35))
    # Never clamp on presets that already rest wide! Pull wide presets tight; widen tight presets.
    if width >= 1.30 or decor >= 0.55:
        w_amt = -min(0.95, width)
        d_amt = -min(0.85, decor) if decor >= 0.32 else min(0.70, 1.0 - decor)
        routes = [
            route(macro, "width", w_amt),
            route(macro, "stereoDecor", d_amt),
            route(macro, "toneTilt", -0.24 if float(preset.get("toneTilt", 0.0)) >= 0.0 else 0.26),
        ]
        if allow_mix:
            routes.append(route(macro, "mix", -0.35))
        return "Narrow", routes
    w_amt = min(0.88, 2.0 - width)
    d_amt = min(0.75, 1.0 - decor)
    routes = [
        route(macro, "width", w_amt),
        route(macro, "stereoDecor", d_amt),
        route(macro, "toneTilt", 0.22 if float(preset.get("toneTilt", 0.0)) <= 0.5 else -0.24),
    ]
    if allow_mix:
        routes.append(route(macro, "mix", -0.32))
    return "Space", routes


def build_tilt_routes(macro: str, preset: dict) -> tuple[str, list[dict]]:
    tilt = float(preset.get("toneTilt", 0.0))
    if tilt > 0.2:
        return "Tilt", [
            route(macro, "toneTilt", -0.82),
            route(macro, "subSplit", 0.45),
            route(macro, "outputGain", -0.14),
        ]
    return "Tilt", [
        route(macro, "toneTilt", 0.78),
        route(macro, "subSplit", 0.42),
        route(macro, "outputGain", -0.08),
    ]


def build_macros(preset: dict) -> tuple[list[str], list[dict]]:
    mode = preset.get("engineMode", "Transport")
    morph = float(preset.get("morph", 0.65))
    shift = float(preset.get("transportShift", 0.0))
    coh = float(preset.get("phaseCoherence", 0.72))
    sharp = float(preset.get("otSharpness", 0.50))
    formant = float(preset.get("otFormant", 0.20))
    fb = float(preset.get("feedback", 0.14))
    cx = float(preset.get("corpusX", 0.48))
    cy = float(preset.get("corpusY", 0.32))
    follow = float(preset.get("corpusFollow", 0.28))
    klen = float(preset.get("kernelLen", 68.0))
    damp = float(preset.get("corpusDamp", 0.25))
    cbal = float(preset.get("cascadeBalance", 0.50))
    warp = float(preset.get("delayWarp", 0.45))
    erate = float(preset.get("echoRate", 4.0))
    spread = float(preset.get("sculptSpread", 0.45))
    ampw = float(preset.get("sculptAmpWeight", 0.55))
    tbyp = float(preset.get("transientBypass", 0.35))
    smode = preset.get("sculptMode", "Group Delay")

    names: list[str] = []
    routes: list[dict] = []

    if mode == "Transport":
        # M1: Morph (non-clamping full geodesic excursion)
        m1_dir = non_clamping_dir(morph, 0.0, 1.0, 1.0, 0.85)
        names.append("Morph")
        routes += [route("Macro 1", "morph", m1_dir), route("Macro 1", "otSharpness", -0.35 if m1_dir < 0 else 0.38)]

        # M2: Glide (OT pitch transport)
        m2_dir = -0.62 if shift >= 5.0 else (0.72 if shift <= -5.0 else 0.55)
        names.append("Glide")
        routes += [route("Macro 2", "transportShift", m2_dir), route("Macro 2", "phaseCoherence", -0.32)]

        # M3: Focus (harmonic razor vs hazy dispersion)
        names.append("Focus")
        c_dir = non_clamping_dir(coh, 0.0, 1.0, 1.0, 0.85)
        s_dir = non_clamping_dir(sharp, 0.0, 1.0, 1.0, 0.72)
        routes += [
            route("Macro 3", "phaseCoherence", c_dir),
            route("Macro 3", "otSharpness", s_dir),
            route("Macro 3", "ampLock", -0.65),
        ]

        # M4: Bloom (feedback halo + stereo scatter, level-guarded)
        names.append("Bloom")
        fb_dir = -min(0.72, fb / 0.85) if fb >= 0.36 else min(0.74, (0.85 - fb) / 0.85)
        routes += [
            route("Macro 4", "feedback", fb_dir),
            route("Macro 4", "stereoDecor", 0.58 if fb_dir > 0 else -0.58),
            route("Macro 4", "outputGain", -0.10 if fb_dir > 0 else 0.06),
        ]

        # M5: Filter (full 5-octave SVF sweep with Early MapCurve on 14 kHz defaults)
        n5, r5 = build_filter_routes("Macro 5", preset)
        names.append(n5)
        routes += r5

        # M6: Throat (spectral formant envelope + pitch inflection)
        names.append("Throat")
        f_dir = non_clamping_dir(formant, 0.0, 1.0, 1.0, 0.85)
        routes += [
            route("Macro 6", "otFormant", f_dir),
            route("Macro 6", "transportShift", 0.26 if shift <= 0.0 else -0.26),
            route("Macro 6", "toneTilt", 0.28 if f_dir > 0 else -0.28),
        ]

        # M7: Tilt
        n7, r7 = build_tilt_routes("Macro 7", preset)
        names.append(n7)
        routes += r7

        # M8: Space / Narrow
        n8, r8 = build_space_routes("Macro 8", preset)
        names.append(n8)
        routes += r8

    elif mode == "Corpus":
        # M1: Bright (non-clamping corpus X sweep)
        x_dir = non_clamping_dir(cx, 0.0, 1.0, 1.0, 0.82)
        names.append("Bright")
        routes += [route("Macro 1", "corpusX", x_dir), route("Macro 1", "toneTilt", 0.28 if x_dir > 0 else -0.28)]

        # M2: Rough (non-clamping corpus Y sweep; dial back Auto-Track on high-track presets so manual Y bites immediately!)
        y_dir = non_clamping_dir(cy, 0.0, 1.0, 1.0, 0.88)
        names.append("Rough")
        routes += [route("Macro 2", "corpusY", y_dir), route("Macro 2", "corpusDamp", -0.62 if y_dir > 0 else 0.62)]
        if klen < 35.0 or cx < 0.45:
            routes.append(route("Macro 2", "toneTilt", -0.52 if y_dir > 0 else 0.46))
        elif follow >= 0.50:
            routes.append(route("Macro 2", "corpusFollow", -0.48))
            routes.append(route("Macro 2", "stereoDecor", 0.48))

        # M3: Body (acoustic length + strong HF damping + brightness shift — rich across both halves!)
        names.append("Body")
        d_dir = non_clamping_dir(damp, 0.0, 1.0, 1.0, 0.82)
        k_dir = -0.92 if klen >= 90.0 else 0.88
        routes += [
            route("Macro 3", "kernelLen", k_dir),
            route("Macro 3", "corpusDamp", d_dir),
            route("Macro 3", "toneTilt", -0.52 if d_dir > 0 else 0.52),
            route("Macro 3", "outputGain", -0.10 if d_dir > 0 else -0.04),
        ]

        # M4: Track (input feature tracker + morph blend, level-guarded when wet/dry differ)
        names.append("Track")
        t_dir = non_clamping_dir(follow, 0.0, 1.0, 1.0, 0.84)
        routes += [route("Macro 4", "corpusFollow", t_dir), route("Macro 4", "morph", -min(0.55, morph))]
        if float(preset.get("outputGain", 0.0)) > 1.0:
            routes.append(route("Macro 4", "outputGain", -0.18))

        # M5: Filter
        n5, r5 = build_filter_routes("Macro 5", preset)
        names.append(n5)
        routes += r5

        # M6: Punch (transient bypass + sensitivity + morph, strictly level-guarded!)
        names.append("Punch")
        if tbyp >= 0.45:
            routes += [
                route("Macro 6", "transientBypass", -min(0.75, tbyp)),
                route("Macro 6", "transientSens", -0.55),
                route("Macro 6", "morph", -0.45 if morph >= 0.65 else 0.45),
                route("Macro 6", "outputGain", -0.18 if float(preset.get("outputGain", 0.0)) > 1.0 else -0.06),
            ]
        else:
            routes += [
                route("Macro 6", "transientBypass", min(0.82, 1.0 - tbyp)),
                route("Macro 6", "transientSens", 0.58),
                route("Macro 6", "outputGain", -0.14),
            ]

        # M7: Tilt
        n7, r7 = build_tilt_routes("Macro 7", preset)
        names.append(n7)
        routes += r7

        # M8: Space / Narrow
        n8, r8 = build_space_routes("Macro 8", preset)
        names.append(n8)
        routes += r8

    elif mode == "Sculpt":
        # M1: Warp (Giant-FFT time warp / palindrome / cloud intensity)
        w_dir = -0.95 if warp >= 0.0 else 0.95
        names.append("Warp")
        routes += [route("Macro 1", "delayWarp", w_dir), route("Macro 1", "morph", -0.32)]
        if smode == "Palindrome":
            routes.append(route("Macro 1", "outputGain", -0.18))
        elif smode == "Spectral Echo":
            routes.append(route("Macro 1", "outputGain", -0.16))

        # M2 & M3: Bespoke per Sculpt Mode
        if smode == "Spectral Echo":
            names.append("Echo")
            e_dir = -0.88 if erate >= 8.0 else 0.90
            routes += [
                route("Macro 2", "echoRate", e_dir),
                route("Macro 2", "sculptAmpWeight", non_clamping_dir(ampw, 0.0, 1.0, 1.0, 0.62)),
            ]
            names.append("Spread")
            routes += [
                route("Macro 3", "sculptSpread", non_clamping_dir(spread, 0.0, 1.0, 1.0, 0.84)),
                route("Macro 3", "delayWarp", -0.45 if warp > 0.0 else 0.45),
                route("Macro 3", "stereoDecor", 0.55),
                route("Macro 3", "outputGain", -0.16),
            ]
        elif smode == "Group Delay":
            names.append("Peaks")
            routes += [
                route("Macro 2", "sculptAmpWeight", non_clamping_dir(ampw, 0.0, 1.0, 1.0, 0.88)),
                route("Macro 2", "delayWarp", -0.42 if warp > 0.0 else 0.42),
            ]
            names.append("Disperse")
            routes += [
                route("Macro 3", "sculptSpread", non_clamping_dir(spread, 0.0, 1.0, 1.0, 0.88)),
                route("Macro 3", "sculptPos", 0.36),
                route("Macro 3", "stereoDecor", 0.55),
            ]
        elif smode == "Palindrome":
            names.append("Mirror")
            routes += [
                route("Macro 2", "morph", -0.78),
                route("Macro 2", "sculptPos", 0.42),
            ]
            names.append("Smear")
            routes += [
                route("Macro 3", "sculptSpread", non_clamping_dir(spread, 0.0, 1.0, 1.0, 0.84)),
                route("Macro 3", "delayWarp", -0.68 if warp > 0.0 else 0.68),
                route("Macro 3", "stereoDecor", 0.58),
                route("Macro 3", "outputGain", -0.16),
            ]
        else:  # Phase Cloud
            names.append("Cloud")
            routes += [
                route("Macro 2", "sculptSpread", non_clamping_dir(spread, 0.0, 1.0, 1.0, 0.86)),
                route("Macro 2", "delayWarp", -0.58),
            ]
            names.append("Vapor")
            routes += [
                route("Macro 3", "morph", -0.72),
                route("Macro 3", "stereoDecor", 0.65),
                route("Macro 3", "toneTilt", 0.35),
            ]

        # M4: Scrub (offset inside Giant-FFT sculpted phrase)
        names.append("Scrub")
        routes += [route("Macro 4", "sculptPos", 0.78), route("Macro 4", "morph", -0.38)]

        # M5: Filter / Highpass
        n5, r5 = build_filter_routes("Macro 5", preset)
        names.append(n5)
        routes += r5

        # M6: Punch (transient bypass + sensitivity + tone snap, level-guarded!)
        names.append("Punch")
        tb_dir = min(0.86, 1.0 - tbyp) if tbyp < 0.45 else -min(0.75, tbyp)
        routes += [
            route("Macro 6", "transientBypass", tb_dir),
            route("Macro 6", "transientSens", 0.60 if tb_dir > 0 else -0.55),
            route("Macro 6", "toneTilt", 0.32 if tb_dir > 0 else -0.30),
            route("Macro 6", "outputGain", -0.14 if tb_dir > 0 else 0.05),
        ]

        # M7: Tilt (level-guarded)
        n7, r7 = build_tilt_routes("Macro 7", preset)
        names.append(n7)
        routes += r7

        # M8: Space / Narrow
        n8, r8 = build_space_routes("Macro 8", preset, allow_mix=True)
        names.append(n8)
        routes += r8

    else:  # Cascade (OT -> Corpus + optional Sculpt self-target)
        # M1: Morph
        names.append("Morph")
        routes += [route("Macro 1", "morph", -min(0.78, morph)), route("Macro 1", "toneTilt", 0.25)]

        # M2: Cascade Balance
        names.append("Cascade")
        c_dir = non_clamping_dir(cbal, 0.0, 1.0, 1.0, 0.82)
        routes += [route("Macro 2", "cascadeBalance", c_dir), route("Macro 2", "kernelLen", -0.65 if klen > 110.0 else 0.72)]

        # M3: Glide
        names.append("Glide")
        g_dir = -0.65 if shift >= 5.0 else 0.55
        routes += [route("Macro 3", "transportShift", g_dir), route("Macro 3", "phaseCoherence", -0.35)]

        # M4: Corpus Map (non-clamping X/Y + damping + tone sculpting so every Cascade world sings!)
        names.append("Corpus")
        cx_dir = non_clamping_dir(cx, 0.0, 1.0, 1.0, 0.80)
        routes += [
            route("Macro 4", "corpusX", cx_dir),
            route("Macro 4", "corpusY", non_clamping_dir(cy, 0.0, 1.0, 1.0, 0.74)),
            route("Macro 4", "corpusDamp", non_clamping_dir(damp, 0.0, 1.0, 1.0, 0.80)),
            route("Macro 4", "toneTilt", -0.76 if cx_dir < 0 else 0.64),
            route("Macro 4", "outputGain", -0.08 if cx_dir < 0 else -0.04),
        ]

        # M5: Filter
        n5, r5 = build_filter_routes("Macro 5", preset)
        names.append(n5)
        routes += r5

        # M6: Bloom
        names.append("Bloom")
        fb_dir = -min(0.70, fb / 0.85) if fb >= 0.30 else min(0.74, (0.85 - fb) / 0.85)
        routes += [
            route("Macro 6", "feedback", fb_dir),
            route("Macro 6", "stereoDecor", 0.55 if fb_dir > 0 else -0.55),
            route("Macro 6", "outputGain", -0.10 if fb_dir > 0 else 0.06),
        ]

        # M7: Tilt
        n7, r7 = build_tilt_routes("Macro 7", preset)
        names.append(n7)
        routes += r7

        # M8: Space / Narrow
        n8, r8 = build_space_routes("Macro 8", preset)
        names.append(n8)
        routes += r8

    return names, routes


def process_preset(path: Path, rewrite: bool) -> bool:
    doc = json.loads(path.read_text())
    existing_non_macro = [r for r in doc.get("modMatrix", []) if r.get("source") not in MACRO_SOURCES]
    names, macro_routes = build_macros(doc)
    combined = existing_non_macro + macro_routes
    if len(combined) > MAX_SLOTS - MIN_FREE_SLOTS:
        raise ValueError(f"{path.name}: {len(combined)} routes exceeds {MAX_SLOTS - MIN_FREE_SLOTS} cap")

    expected = dict(doc)
    expected["macroNames"] = names
    expected["modMatrix"] = combined
    if rewrite:
        path.write_text(json.dumps(expected, indent=4) + "\n")  # the layout clang-format gives JSON
        return True
    return doc.get("macroNames") == names and doc.get("modMatrix") == combined


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--rewrite", action="store_true", help="Rewrite all factory preset macros in-place")
    ap.add_argument("--check", action="store_true", help="Verify all factory presets match canonical macro assignments")
    args = ap.parse_args()
    if not (args.rewrite or args.check):
        ap.error("Pass --rewrite or --check")

    files = sorted(PRESETS_DIR.glob("*.json"))
    mismatches = 0
    for f in files:
        ok = process_preset(f, rewrite=args.rewrite)
        if not ok:
            print(f"DRIFT: {f.name}")
            mismatches += 1
    if args.rewrite:
        print(f"Assigned canonical macros to {len(files)} Continuum presets (all <= {MAX_SLOTS - MIN_FREE_SLOTS} routes)")
        return 0
    if mismatches:
        print(f"{mismatches} presets out of sync — run with --rewrite")
        return 1
    print(f"OK: {len(files)}/{len(files)} Continuum presets match canonical macro assignments")
    return 0


if __name__ == "__main__":
    sys.exit(main())
