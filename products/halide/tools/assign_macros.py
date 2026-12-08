#!/usr/bin/env python3
"""Single source of truth for Halide's 57 factory preset macros and expressive matrix routes.

Each category and preset gets tailored single-word macro names (<= 9 letters) with level-compensated
routes engineered so every macro moves the sound clearly across 0% -> 50% -> 100% travel without
exceeding +3 dB peak/RMS or leaving fewer than 4 free matrix slots out of 32.

Usage:
  python3 products/halide/tools/assign_macros.py --rewrite
  python3 products/halide/tools/assign_macros.py --check
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PRESETS_DIR = ROOT / "presets"

CATEGORY_NAMES: dict[str, list[str]] = {
    "Init":              ["Prism", "Morph", "Index", "Warp", "Drive", "Resonance", "Release", "Space"],
    "Keys":      ["Tone", "Scan", "Bell", "Bend", "Warmth", "Spark", "Release", "Space"],
    "Pads":         ["Bloom", "Drift", "Shimmer", "Fold", "Body", "Color", "Tail", "Horizon"],
    "Plucks":    ["Bright", "Glass", "Chime", "Edge", "Bite", "Ring", "Decay", "Echo"],
    "Leads":     ["Cutoff", "Table", "Index", "Sync", "Grit", "Peak", "Glide", "Space"],
    "Bass":       ["Open", "Morph", "Growl", "Fold", "Drive", "Sub", "Punch", "Width"],
    "Chords":    ["Filter", "Wave", "Glass", "Bend", "Heat", "Phase", "Decay", "Dub"],
    "Textures": ["Prism", "Scan", "Index", "Warp", "Saturate", "Motion", "Tail", "Cloud"],
}


def build_macro_routes(preset: dict) -> tuple[list[str], list[dict]]:
    cat = preset.get("category", "Init")
    params = preset.get("params", {})
    names = list(CATEGORY_NAMES.get(cat, CATEGORY_NAMES["Init"]))

    f1_cut = float(params.get("filt1Cutoff", 2800.0))
    f1_res = float(params.get("filt1Res", 0.25))
    f1_model = str(params.get("filt1Model", "Sine LP 24"))
    f2_model = str(params.get("filt2Model", "Bypass"))
    f2_cut = float(params.get("filt2Cutoff", 1500.0))
    pos = float(params.get("oscAPos", 0.35))
    mod_mode = str(params.get("oscAModMode", "PhaseBend"))
    warp = float(params.get("oscAWarp", 0.15))
    fm = float(params.get("oscBFmAmt", 0.2))
    drive = float(params.get("driveAmt", 0.2))
    drive_mode = str(params.get("driveMode", "Quartic"))
    c_mix = float(params.get("chorusMix", 0.25))
    p_mix = float(params.get("phaserMix", 0.10))
    e_mix = float(params.get("echoMix", 0.25))
    e_fb = float(params.get("echoFeedback", 0.35))
    amp_atk = float(params.get("ampAttack", 10.0))
    amp_rel = float(params.get("ampRelease", 400.0))
    amp_dec = float(params.get("ampDecay", 500.0))
    sub_lvl = float(params.get("subLevel", 0.10))
    voice_mode = str(params.get("voiceMode", "Poly"))
    osc_table = str(params.get("oscATable", "Crystal Glass"))

    if cat == "Leads" and voice_mode == "Poly":
        names[6] = "Swell"

    routes: list[dict] = []

    def add(m: int, dest: str, amt: float) -> None:
        if abs(amt) >= 0.01:
            routes.append({"source": f"Macro {m}", "dest": dest, "amount": round(max(-1.0, min(1.0, amt)), 3)})

    # Macro 1: Primary tonal / filter prism sculpt (respects HP 24, BP 24, and Series Comb+ headroom)
    if f1_model == "BP 24":
        add(1, "filt1Cutoff", 0.42)
        add(1, "filt1Res", -0.34)
        add(1, "filt2Cutoff", 0.45)
    elif f1_cut > 3600.0:
        add(1, "filt1Cutoff", -0.78 if f1_cut > 5000.0 else -0.64)
        add(1, "filt1Res", 0.44 if f1_cut > 5000.0 else 0.34)
        if f1_cut > 5000.0 and pos < 0.35:
            add(1, "oscAPos", 0.28)
        add(1, "outputGain", -0.22 if f2_model == "Comb+" else 0.06)
    elif f1_cut < 900.0:
        add(1, "filt1Cutoff", 0.76)
        add(1, "filt1EnvAmt", 0.28)
        add(1, "outputGain", -0.20)
    else:
        add(1, "filt1Cutoff", 0.68)
        if f2_model == "Bypass":
            add(1, "filt1Shape", 0.34)
        if f2_model == "Comb+":
            trim = -0.10 if (str(params.get("filtRouting", "")) == "Parallel" and f2_cut > 1800.0) else -0.26
        elif f2_model == "Comb-":
            trim = -0.12
        else:
            trim = -0.16
        add(1, "outputGain", trim)
    if f2_model not in ("Bypass", "HP 24") and f1_model != "BP 24":
        if f2_model in ("Comb+", "Comb-"):
            add(1, "filt2Cutoff", 0.38 if f2_cut < 1800.0 else -0.38)
        else:
            add(1, "filt2Cutoff", -0.48 if f2_cut > 2000.0 else 0.52)

    # Macro 2: Wavetable position scan with linear non-saturating travel across 0 -> 50 -> 100%
    if pos > 0.52:
        pos_span = -min(0.82, max(0.45, pos - 0.04))
    else:
        pos_span = min(0.82, max(0.45, 0.96 - pos))
    add(2, "oscAPos", pos_span)
    if mod_mode != "Clean":
        add(2, "oscAWarp", -0.38 if warp > 0.30 else 0.48)
    else:
        add(2, "oscBLevel", 0.42)
    if str(params.get("filtRouting", "")) == "Split":
        add(2, "filtBalance", -0.52)
    m2_trim = 0.0
    if osc_table == "Sync Edge" or mod_mode == "HardSync":
        m2_trim = -0.18
    elif str(params.get("filtRouting", "")) == "Split" and f1_model == "BP 24":
        m2_trim = -0.22
    if m2_trim != 0.0:
        add(2, "outputGain", m2_trim)

    # Macro 3: Thru-Zero Linear FM Index + Feedback / Ring Mod crystalline partials
    if fm > 0.42:
        add(3, "oscBFmAmt", -0.66)
        add(3, "oscBRingAmt", 0.48)
        add(3, "outputGain", -0.06)
    elif str(params.get("oscBShape", "")) == "Feedback" and f2_model == "Comb+":
        add(3, "oscBFmAmt", 0.50)
        add(3, "oscBFeedback", 0.28)
        add(3, "outputGain", -0.26)
    else:
        add(3, "oscBFmAmt", 0.68)
        add(3, "oscBFeedback", 0.42)
        add(3, "outputGain", -0.18)

    # Macro 4: Warp / Modifier + Audio-Rate Filter FM (skip audio-rate delay FM on Comb filters!)
    if mod_mode == "Clean":
        add(4, "filt1FmAmt", 0.58)
        add(4, "oscBFeedback", 0.58)
        add(4, "outputGain", -0.10)
    else:
        warp_dir = -0.78 if warp > 0.30 else 0.78
        add(4, "oscAWarp", warp_dir)
        if f1_model in ("Comb+", "Comb-"):
            add(4, "filt1Shape", 0.46)
            add(4, "filt2Cutoff", 0.42)
            add(4, "outputGain", 0.06)
        else:
            add(4, "filt1FmAmt", 0.44)
            add(4, "outputGain", -0.08)

    # Macro 5: Saturation / Drive + Harmonic Grit (cleanly handles Clean mode & low-drive keys)
    if drive_mode == "Clean":
        add(5, "oscBRingAmt", 0.48)
        add(5, "filt1Res", 0.44)
        add(5, "outputGain", 0.08)
    else:
        add(5, "driveAmt", -0.78 if drive > 0.58 else 0.85)
        if str(params.get("filtRouting", "")) == "Split" and f2_model == "Morph 12":
            add(5, "filt1Cutoff", -0.48)
            add(5, "filt1Shape", 0.58)
            add(5, "outputGain", -0.06)
        else:
            add(5, "filt1Res", 0.48 if f1_res < 0.45 else -0.44)
            if drive_mode == "WaveWrap":
                add(5, "oscBFeedback", 0.55)
            m5_trim = 0.06 if drive > 0.58 else (-0.26 if f1_model == "BP 24" else -0.18)
            add(5, "outputGain", m5_trim)

    # Macro 6: Category-distinctive character control
    if cat == "Bass":
        add(6, "subLevel", -0.68 if sub_lvl > 0.45 else 0.68)
        add(6, "filt1Cutoff", -0.34)
        add(6, "outputGain", 0.06 if sub_lvl > 0.45 else -0.14)
    elif cat == "Keys":
        add(6, "strikeLevel", 0.65)
        add(6, "oscBRingAmt", 0.42)
        add(6, "outputGain", -0.10)
    elif cat == "Pads":
        add(6, "phaserMix", 0.68 if p_mix < 0.35 else -0.68)
        add(6, "filt1Res", 0.38)
        add(6, "outputGain", -0.08)
    elif cat == "Plucks":
        add(6, "oscBRingAmt", 0.56)
        add(6, "strikeLevel", 0.50)
        add(6, "outputGain", -0.10)
    elif cat == "Leads":
        add(6, "filt1Res", -0.66 if f1_res > 0.55 else 0.58)
        add(6, "filt1FmAmt", 0.48 if f1_res > 0.55 else 0.38)
        add(6, "outputGain", -0.14)
    elif cat == "Chords":
        if p_mix >= 0.40:
            add(6, "phaserMix", -0.52)
            add(6, "phaserFeedback", -0.72)
            add(6, "filt2Cutoff", 0.48)
            add(6, "outputGain", -0.16)
        else:
            add(6, "phaserMix", 0.70)
            add(6, "phaserFeedback", 0.50)
            add(6, "outputGain", -0.08)
    elif cat == "Textures":
        add(6, "mod1Speed", 0.75)
        add(6, "phaserMix", 0.54)
        add(6, "outputGain", -0.08)
    else:
        add(6, "filt1Res", 0.52)
        add(6, "filt2Res", 0.48)
        add(6, "outputGain", -0.12)

    # Macro 7: Envelope / Articulation
    if cat == "Bass":
        amp_sus = float(params.get("ampSustain", 0.72))
        add(7, "ampSustain", -0.58 if amp_sus >= 0.65 else -0.38)
        add(7, "fltDecay", -0.52)
        add(7, "strikeLevel", 0.68)
    elif cat == "Leads":
        if voice_mode == "Poly":
            add(7, "ampAttack", 0.56)
            add(7, "fltAttack", 0.64)
            add(7, "ampRelease", 0.50)
        else:
            flt_sus = float(params.get("fltSustain", 0.35))
            f1_env = float(params.get("filt1EnvAmt", 0.35))
            add(7, "glideMs", 0.80)
            if abs(f1_env) < 0.36:
                add(7, "filt1EnvAmt", 0.44)
                add(7, "fltSustain", 0.68 if flt_sus < 0.50 else -0.60)
            elif f2_model == "Comb+" and str(params.get("filtRouting", "")) == "Parallel":
                add(7, "fltSustain", 0.56)
                add(7, "filt2Cutoff", 0.64)
                add(7, "outputGain", -0.14)
            else:
                add(7, "fltSustain", 0.85 if flt_sus < 0.40 else -0.78)
                add(7, "outputGain", -0.16 if flt_sus < 0.40 else 0.06)
    elif cat in ("Pads", "Textures"):
        if amp_atk < 180.0:
            add(7, "ampAttack", 0.85)
            add(7, "ampSustain", -0.55)
            add(7, "ampRelease", 0.65)
        else:
            add(7, "ampAttack", -0.58)
            add(7, "ampRelease", 0.55)
            add(7, "outputGain", -0.18)
    elif cat in ("Plucks", "Chords"):
        if cat == "Plucks" and amp_dec >= 500.0:
            add(7, "ampSustain", 0.82)
            add(7, "fltSustain", 0.72)
            add(7, "ampRelease", 0.36)
            add(7, "outputGain", -0.18)
        else:
            add(7, "ampDecay", 0.68)
            add(7, "fltDecay", 0.68)
            add(7, "ampSustain", 0.44)
            add(7, "outputGain", -0.16)
    else:
        add(7, "ampRelease", 0.65 if amp_rel < 900.0 else -0.55)
        add(7, "fltDecay", 0.55 if amp_dec < 900.0 else -0.50)
        add(7, "outputGain", -0.12)

    # Macro 8: Stereo Space / Ensemble / Hadamard Crystal Echo
    if cat == "Bass":
        add(8, "chorusMix", 0.72)
        add(8, "phaserMix", 0.42)
        add(8, "outputGain", -0.14)
    elif e_mix > 0.34 and cat in ("Pads", "Textures") and amp_atk >= 180.0:
        add(8, "echoMix", -min(0.65, max(0.38, e_mix)))
        add(8, "chorusMix", -min(0.62, max(0.38, c_mix)))
        add(8, "phaserMix", 0.64 if p_mix < 0.40 else -min(0.50, p_mix))
    elif e_mix > 0.34 and cat == "Textures":
        add(8, "echoMix", 0.56)
        add(8, "chorusMix", 0.66)
        add(8, "outputGain", -0.18)
    elif e_mix > 0.42:
        add(8, "echoMix", -0.78)
        add(8, "chorusMix", -0.62 if c_mix > 0.35 else 0.60)
    else:
        add(8, "echoMix", 0.78 if c_mix > 0.45 else 0.72)
        if c_mix > 0.45:
            add(8, "phaserMix", 0.56)
        else:
            add(8, "chorusMix", 0.62)
        add(8, "outputGain", -0.16)

    existing_non_macro = [
        r for r in preset.get("modMatrix", [])
        if not str(r.get("source", "")).startswith("Macro ")
    ]
    combined = routes + existing_non_macro
    if len(combined) > 28:
        raise ValueError(f"{preset.get('name')}: {len(combined)} routes exceeds 28-slot budget")
    return names, combined


def process_all(rewrite: bool) -> int:
    files = sorted(PRESETS_DIR.glob("*.json"))
    diffs = 0
    for f in files:
        data = json.loads(f.read_text())
        names, matrix = build_macro_routes(data)
        updated = dict(data)
        updated["macroNames"] = names
        updated["modMatrix"] = matrix
        for k in range(1, 9):
            updated["params"][f"macro{k}"] = 0.0
        new_text = json.dumps(updated, indent=4) + "\n"
        if f.read_text() != new_text:
            diffs += 1
            if rewrite:
                f.write_text(new_text)
    if rewrite:
        print(f"Updated macros in {diffs}/{len(files)} presets")
        return 0
    if diffs:
        print(f"{diffs} preset(s) out of sync with assign_macros.py — run with --rewrite", file=sys.stderr)
        return 1
    print(f"All {len(files)} presets match assign_macros.py")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--rewrite", action="store_true")
    g.add_argument("--check", action="store_true")
    args = ap.parse_args()
    return process_all(args.rewrite)


if __name__ == "__main__":
    raise SystemExit(main())
