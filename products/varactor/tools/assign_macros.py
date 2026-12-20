#!/usr/bin/env python3
"""Single source of truth for Varactor's 100 factory preset macros and expressive matrix routes.

Every preset receives 8 uniquely tailored, single-word macro names (<= 9 letters, alpha-only)
with level-compensated routes engineered so every macro moves the sound audibly across
0% -> 50% -> 100% travel without exceeding +3 dB peak/RMS or leaving fewer than 4 free slots of 48.

Usage:
  python3 products/varactor/tools/assign_macros.py --rewrite
  python3 products/varactor/tools/assign_macros.py --check
"""

from __future__ import annotations

import hashlib
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import Route, own_routes, rest, rounded_route, set_macros
from macros_lib import main as run_macros_main

ROOT = Path(__file__).resolve().parent.parent
PRESETS_DIR = ROOT / "presets"

SLOT_WORD_POOLS: dict[str, list[list[str]]] = {
    "Init": [
        ["Acid"],
        ["Fold"],
        ["Vactrol"],
        ["Bite"],
        ["Drive"],
        ["Accent"],
        ["Decay"],
        ["Space"],
    ],
    "Acid Seq": [
        ["Cutoff", "Squelch", "Filter", "Acid", "Open", "Edge"],
        ["Fold", "Pleat", "Wave", "Warp", "Crease", "Kink"],
        ["Vactrol", "Strike", "Cell", "Gate", "Bloom", "Knock"],
        ["Bite", "Cross", "Sync", "Clang", "Metal", "Index"],
        ["Drive", "Diode", "Grit", "Snarl", "Clip", "Heat"],
        ["Accent", "Scream", "Reso", "Peak", "Spike", "Sweep"],
        ["Decay", "Tail", "Release", "Sustain", "Ring"],
        ["Dub", "Echo", "Space", "Delay", "Chamber", "Throw"],
    ],
    "Arp & Rave": [
        ["Cutoff", "Open", "Filter", "Bright", "Edge", "Tone"],
        ["Fold", "Pleat", "Shimmer", "Warp", "Crease", "Wave"],
        ["Vactrol", "Gate", "Cell", "Strike", "Bloom", "Pluck"],
        ["Bite", "Index", "Sync", "Clang", "Spark", "Harm"],
        ["Drive", "Diode", "Grit", "Punch", "Heat", "Weight"],
        ["Accent", "Scream", "Reso", "Peak", "Squelch", "Focus"],
        ["Decay", "Tail", "Release", "Sustain", "Ring"],
        ["Echo", "Space", "Hall", "Delay", "Width", "Halo"],
    ],
    "Techno": [
        ["Cutoff", "Open", "Filter", "Edge", "Focus", "Tone"],
        ["Fold", "Pleat", "Warp", "Metal", "Crease", "Wave"],
        ["Vactrol", "Knock", "Cell", "Strike", "Bloom", "Gate"],
        ["Bite", "Clang", "Index", "Iron", "Sync", "Wire"],
        ["Drive", "Diode", "Grit", "Crush", "Heat", "Snarl"],
        ["Reso", "Peak", "Scream", "Acid", "Spike", "Notch"],
        ["Decay", "Tail", "Release", "Sustain", "Ring"],
        ["Chamber", "Dub", "Space", "Echo", "Hall", "Width"],
    ],
    "West Coast": [
        ["Bright", "Tone", "Open", "Clarity", "Filter", "Edge"],
        ["Fold", "Pleat", "Cascade", "Timbre", "Crease", "Wave"],
        ["Vactrol", "Cell", "Strike", "Wood", "Bloom", "Ping"],
        ["Bell", "Index", "Chime", "Metal", "Bite", "Glass"],
        ["Drive", "Warmth", "Bias", "Body", "Color", "Weight"],
        ["Reso", "Ring", "Peak", "Focus", "Spark", "Morph"],
        ["Decay", "Tail", "Release", "Sustain", "Ring"],
        ["Space", "Chamber", "Echo", "Hall", "Halo", "Air"],
    ],
    "Bass": [
        ["Open", "Cutoff", "Squelch", "Filter", "Growl", "Tone"],
        ["Fold", "Pleat", "Tear", "Warp", "Crease", "Wave"],
        ["Vactrol", "Strike", "Punch", "Knock", "Gate", "Cell"],
        ["Bite", "Index", "Grind", "Snarl", "Comb", "Clang"],
        ["Drive", "Diode", "Grit", "Heat", "Weight", "Sub"],
        ["Reso", "Acid", "Peak", "Notch", "Scream", "Sweep"],
        ["Decay", "Tail", "Release", "Sustain", "Ring"],
        ["Width", "Chorus", "Space", "Echo", "Spread", "Depth"],
    ],
    "Leads": [
        ["Cutoff", "Open", "Bright", "Edge", "Filter", "Tone"],
        ["Fold", "Pleat", "Wave", "Warp", "Timbre", "Crease"],
        ["Vactrol", "Bloom", "Cell", "Gate", "Body", "Warmth"],
        ["Bite", "Sync", "Index", "Flare", "Scream", "Metal"],
        ["Drive", "Diode", "Grit", "Heat", "Snarl", "Punch"],
        ["Reso", "Acid", "Peak", "Focus", "Squelch", "Spike"],
        ["Pluck", "Tight", "Snap", "Short", "Punch", "Crisp"],
        ["Echo", "Space", "Hall", "Delay", "Halo", "Width"],
    ],
    "IDM": [
        ["Cutoff", "Filter", "Notch", "Sweep", "Edge", "Focus"],
        ["Fold", "Pleat", "Warp", "Glitch", "Crease", "Wave"],
        ["Vactrol", "Ping", "Cell", "Strike", "Elastic", "Drop"],
        ["Index", "Ratio", "Clang", "Spark", "Bite", "Ring"],
        ["Drive", "Bias", "Grit", "Heat", "Clip", "Morph"],
        ["Reso", "Peak", "Scream", "Comb", "Spike", "Twist"],
        ["Decay", "Tail", "Release", "Sustain", "Ring"],
        ["Echo", "Space", "Dub", "Hall", "Width", "Cloud"],
    ],
    "Pads & Chords": [
        ["Bloom", "Open", "Bright", "Filter", "Horizon", "Tone"],
        ["Fold", "Pleat", "Silk", "Shimmer", "Wave", "Color"],
        ["Vactrol", "Cell", "Warmth", "Velvet", "Gate", "Air"],
        ["Index", "Glass", "Chime", "Bell", "Spark", "Bite"],
        ["Drive", "Body", "Bias", "Weight", "Warmth", "Heat"],
        ["Reso", "Sweep", "Morph", "Peak", "Focus", "Choir"],
        ["Pluck", "Tight", "Snap", "Short", "Punch", "Crisp"],
        ["Space", "Chamber", "Halo", "Hall", "Echo", "Cloud"],
    ],
}

DARKEN_WORDS = ["Mellow", "Warm", "Dark", "Velvet", "Shade", "Soft"]
DRY_SPACE_WORDS = ["Dry", "Close", "Tight", "Direct", "Intimate", "Focus"]
SHORTEN_WORDS = ["Pluck", "Snap", "Tight", "Punch", "Short", "Stab"]
LENGTH_WORDS = ["Decay", "Tail", "Release", "Sustain", "Ring"]

PER_PRESET_TWEAKS: dict[str, dict[int, list[tuple[str, float]]]] = {
    "08-ratchet-rave-stutter.json": {
        4: [("fmIndex", 0.52), ("fbAmount", 0.44), ("outputGain", 0.08)],
    },
    "10-jp-feedback-shredder.json": {
        5: [("overdrive", 0.64), ("oscSym", 0.72), ("foldTone", -0.56), ("outputGain", -0.14)],
    },
    "12-minimal-micro-blip.json": {
        1: [("acidCutoff", 0.72), ("foldTone", 0.66), ("outputGain", -0.14)],
    },
    "14-hyper-sync-runner.json": {
        6: [("acidRes", 0.46), ("acidAccent", 0.48), ("outputGain", -0.24)],
    },
    "16-polyrhythm-kalimba.json": {
        7: [("lpgDecay", 0.68), ("ampDecay", 0.62), ("outputGain", -0.18)],
    },
    "17-gabber-diode-hammer.json": {
        3: [("lpgCutoff", -0.98), ("lpgEnvAmt", -0.65), ("lpgRes", 0.78), ("foldTone", -0.94)],
    },
    "20-trance-gate-pleat.json": {
        7: [("lpgDecay", 0.78), ("ampDecay", 0.72), ("ampRelease", 0.72)],
    },
    "21-fivecell-glass-arp.json": {
        1: [("acidCutoff", -0.84), ("lpgCutoff", -0.52), ("acidRes", 0.28)],
    },
    "27-dub-chord-stabs-arp.json": {
        7: [("lpgDecay", 0.88), ("ampDecay", 0.85), ("ampRelease", 0.85), ("ampSustain", 0.45), ("outputGain", -0.14)],
    },
    "32-glitch-ratchet-arp.json": {
        4: [("fmIndex", 0.58), ("fbAmount", 0.48), ("outputGain", -0.30)],
        5: [("overdrive", 0.78), ("acidDrive", 0.72), ("foldTone", 0.58), ("outputGain", -0.16)],
    },
    "34-feedback-comet-arp.json": {
        5: [("overdrive", 0.78), ("acidDrive", 0.72), ("foldTone", 0.58), ("outputGain", -0.16)],
    },
    "35-tresor-chord-stab.json": {
        5: [("overdrive", 0.80), ("acidDrive", 0.72), ("foldTone", 0.56), ("outputGain", -0.16)],
    },
    "36-berghain-iron-pluck.json": {
        1: [("acidCutoff", -0.10), ("foldTone", 0.62), ("acidRes", -0.34), ("outputGain", -0.28)],
        2: [("foldAmount", -0.44), ("foldSym", 0.64), ("outputGain", -0.08)],
        4: [("modRatio", -0.46), ("fbAmount", 0.56), ("outputGain", -0.18)],
        5: [("overdrive", 0.50), ("acidDrive", 0.44), ("outputGain", -0.26)],
        6: [("acidRes", 0.32), ("acidAccent", 0.30), ("foldTone", 0.48), ("outputGain", -0.50)],
        7: [("lpgDecay", 0.64), ("ampRelease", 0.62), ("outputGain", -0.32)],
    },
    "38-concrete-lpg-knock.json": {
        5: [("overdrive", 0.78), ("acidDrive", 0.68), ("foldSym", 0.56), ("outputGain", -0.16)],
    },
    "39-acid-siren-riser.json": {
        3: [("lpgCutoff", -0.98), ("lpgRes", 0.78), ("foldTone", -0.94), ("outputGain", 0.08)],
        5: [("overdrive", -0.54), ("oscSym", 0.72), ("foldTone", -0.60)],
    },
    "41-industrial-ring-clang.json": {
        5: [("overdrive", 0.78), ("acidDrive", 0.72), ("foldTone", -0.58), ("outputGain", -0.16)],
    },
    "45-strobe-notch-stab.json": {
        2: [("foldAmount", 0.54), ("foldSym", 0.62), ("outputGain", -0.10)],
        4: [("fmIndex", 0.56), ("fbAmount", 0.48), ("outputGain", -0.38)],
        5: [("overdrive", 0.56), ("acidDrive", 0.50), ("outputGain", -0.36)],
    },
    "46-voltage-drone-cell.json": {
        5: [("overdrive", 0.56), ("oscSym", 0.62), ("outputGain", -0.16)],
    },
    "50-golden-ratio-bell.json": {
        5: [("overdrive", 0.86), ("acidDrive", 0.78), ("subLevel", 0.64), ("foldTone", -0.68), ("outputGain", -0.22)],
    },
    "56-copper-gong-ping.json": {
        5: [("overdrive", 0.68), ("acidDrive", 0.60), ("outputGain", -0.34)],
    },
    "57-organic-bamboo-chime.json": {
        1: [("acidCutoff", -0.24), ("foldTone", 0.50), ("outputGain", -0.32)],
        2: [("foldAmount", 0.42), ("foldSym", 0.52), ("outputGain", -0.06)],
        4: [("fmIndex", 0.46), ("fbAmount", 0.46), ("outputGain", -0.24)],
        5: [("overdrive", 0.52), ("acidDrive", 0.46), ("outputGain", -0.40)],
        6: [("acidRes", 0.40), ("acidAccent", 0.36), ("foldTone", 0.54), ("outputGain", -0.50)],
        7: [("lpgDecay", 0.58), ("ampRelease", 0.58), ("outputGain", -0.38)],
    },
    "63-sub-anchor-808.json": {
        7: [("lpgDecay", 0.92), ("ampDecay", 0.90), ("ampRelease", 0.95), ("lpgDamp", 0.75)],
    },
    "65-feedback-comb-growl.json": {
        3: [("lpgCutoff", -0.98), ("lpgRes", 0.78), ("foldTone", -0.95), ("outputGain", 0.08)],
    },
    "66-wavewrap-reese-tear.json": {
        3: [("lpgCutoff", -0.95), ("lpgRes", 0.68), ("foldTone", -0.72)],
    },
    "69-liquid-12-sub-anchor.json": {
        3: [("lpgCutoff", 0.76), ("lpgRes", 0.58), ("acidEnvAmt", 0.42), ("outputGain", -0.16)],
    },
    "71-electro-square-thump.json": {
        7: [("lpgDecay", 0.80), ("ampDecay", 0.74), ("ampRelease", 0.76)],
    },
    "73-jp-feedback-screamer.json": {
        5: [("overdrive", 0.54), ("oscSym", 0.64), ("outputGain", -0.20)],
    },
    "74-hard-sync-blade.json": {
        1: [("acidCutoff", 0.46), ("foldTone", 0.48), ("outputGain", -0.24)],
    },
    "76-acid-303-solo-glide.json": {
        3: [("lpgCutoff", -0.98), ("lpgEnvAmt", -0.95), ("lpgRes", 0.78), ("acidCutoff", -0.34)],
    },
    "85-broken-clock-ping.json": {
        1: [("acidCutoff", -0.30), ("foldTone", 0.58), ("outputGain", -0.22)],
        5: [("overdrive", 0.58), ("oscSym", 0.56), ("outputGain", -0.22)],
        6: [("acidRes", 0.42), ("acidAccent", 0.42), ("outputGain", -0.42)],
    },
    "86-ferrofluid-ring-warp.json": {
        1: [("acidCutoff", 0.72), ("foldTone", 0.72), ("outputGain", -0.14)],
        5: [("overdrive", 0.80), ("acidDrive", 0.74), ("foldSym", 0.68), ("outputGain", -0.16)],
    },
    "88-micro-ratchet-matrix.json": {
        3: [("lpgCutoff", 0.64), ("lpgRes", 0.44), ("outputGain", -0.32)],
    },
    "89-comb-glass-fracture.json": {
        5: [("overdrive", 0.74), ("acidDrive", 0.64), ("foldTone", 0.56), ("outputGain", -0.36)],
        6: [("acidRes", 0.42), ("acidAccent", 0.42), ("outputGain", -0.42)],
        7: [("lpgDecay", 0.58), ("ampRelease", 0.58), ("outputGain", -0.36)],
    },
    "90-aliased-pleat-ghost.json": {
        2: [("foldAmount", -0.50), ("foldSym", 0.64), ("outputGain", -0.18)],
    },
    "92-cds-amber-horizon.json": {
        5: [("overdrive", 0.82), ("acidDrive", 0.72), ("foldTone", 0.58), ("outputGain", -0.18)],
        8: [("spaceMix", -0.50), ("chorusMix", -0.44), ("stereoWidth", -0.85)],
    },
    "94-velvet-acid-strings.json": {
        3: [("lpgCutoff", -0.82), ("lpgEnvAmt", -0.58), ("foldTone", -0.54), ("outputGain", 0.26)],
    },
    "96-submerged-dub-organ.json": {
        5: [("overdrive", 0.80), ("acidDrive", 0.74), ("foldTone", 0.62), ("outputGain", -0.18)],
    },
    "98-obsidian-chamber-keys.json": {
        1: [("acidCutoff", 0.54), ("foldTone", 0.52), ("outputGain", -0.26)],
    },
    "99-incandescent-finale.json": {
        5: [("overdrive", 0.80), ("acidDrive", 0.72), ("foldTone", 0.62), ("outputGain", -0.18)],
        8: [("spaceMix", -0.48), ("chorusMix", -0.42), ("stereoWidth", -0.88)],
    },
}


def pick_macro_names(preset: dict) -> list[str]:
    cat = preset.get("category", "Init")
    pools = SLOT_WORD_POOLS.get(cat, SLOT_WORD_POOLS["Init"])
    name = preset.get("name", "Init")
    params = preset.get("params", {})
    h = hashlib.sha256(name.encode("utf-8")).digest()

    acid_model = str(params.get("acidModel", "Acid 18"))
    acid_cut = float(params.get("acidCutoff", 3200.0))
    amp_sus = float(params.get("ampSustain", 0.72))
    space_mix = float(params.get("spaceMix", 0.18))
    delay_mix = float(params.get("delayMix", 0.20))

    out: list[str] = []
    used: set[str] = set()
    for slot in range(8):
        pool = list(pools[slot])
        if slot == 0 and acid_cut > 4200.0 and acid_model not in ("Acid BP", "Notch Morph", "Bypass"):
            pool = DARKEN_WORDS
        elif slot == 6:
            pool = SHORTEN_WORDS if (cat in ("Pads & Chords", "Leads", "Init") or amp_sus >= 0.55) else LENGTH_WORDS
        elif slot == 7 and (space_mix + delay_mix) > 0.72:
            pool = DRY_SPACE_WORDS

        idx = h[slot] % len(pool)
        choice = pool[idx]
        if choice in used:
            for alt in pool:
                if alt not in used:
                    choice = alt
                    break
        used.add(choice)
        out.append(choice)
    return out


def build_macro_routes(preset: dict) -> tuple[list[str], list[Route]]:
    cat = preset.get("category", "Init")
    fname = preset.get("filename", "")
    params = preset.get("params", {})
    names = pick_macro_names(preset)

    acid_model = str(params.get("acidModel", "Acid 18"))
    acid_cut = float(params.get("acidCutoff", 3200.0))
    acid_res = float(params.get("acidRes", 0.32))
    acid_drv = float(params.get("acidDrive", 0.24))
    fold_amt = float(params.get("foldAmount", 0.32))
    fold_sym = float(params.get("foldSym", 0.0))
    fold_tone = float(params.get("foldTone", 0.08))
    fm_idx = float(params.get("fmIndex", 0.24))
    mod_ratio = float(params.get("modRatio", 12.0))
    fb_amt = float(params.get("fbAmount", 0.16))
    lpg_cut = float(params.get("lpgCutoff", 1800.0))
    lpg_dec = float(params.get("lpgDecay", 260.0))
    overdrive = float(params.get("overdrive", 0.18))
    amp_sus = float(params.get("ampSustain", 0.72))
    delay_mix = float(params.get("delayMix", 0.20))
    space_mix = float(params.get("spaceMix", 0.18))
    chorus_mix = float(params.get("chorusMix", 0.22))

    slot_routes: dict[int, list[tuple[str, float]]] = {}

    # Macro 1: Primary Acid / Tonal Filter Sculpt (strictly level-compensated)
    if acid_model == "Bypass":
        slot_routes[1] = [
            ("lpgCutoff", -0.68 if lpg_cut > 1500.0 else 0.62),
            ("foldTone", 0.74 if fold_tone < 0.2 else -0.74),
            ("outputGain", -0.10 if lpg_cut <= 1500.0 else 0.06),
        ]
    elif acid_model == "Acid BP":
        slot_routes[1] = [
            ("acidCutoff", 0.42 if acid_cut < 1800.0 else -0.42),
            ("foldTone", 0.68 if fold_tone < 0.2 else -0.68),
            ("outputGain", -0.06),
        ]
    elif acid_model == "Notch Morph":
        slot_routes[1] = [
            ("acidCutoff", 0.54 if acid_cut < 2200.0 else -0.54),
            ("acidRes", 0.46 if acid_res < 0.60 else -0.46),
            ("foldTone", 0.56 if fold_tone < 0.2 else -0.56),
        ]
    elif acid_cut > 4200.0:
        slot_routes[1] = [
            ("acidCutoff", -0.76),
            ("acidRes", 0.30 if acid_res < 0.45 else -0.22),
            ("outputGain", 0.06),
        ]
    elif acid_cut < 1200.0:
        slot_routes[1] = [
            ("acidCutoff", 0.58),
            ("acidEnvAmt", 0.32 if acid_res < 0.7 else -0.24),
            ("outputGain", -0.18),
        ]
    else:
        slot_routes[1] = [
            ("acidCutoff", 0.54),
            ("foldTone", 0.52 if fold_tone < 0.25 else -0.52),
            ("outputGain", -0.14),
        ]

    # Macro 2: ADAA2 Wavefolder Pleat Depth + Symmetry Bias
    if fold_amt > 0.58:
        slot_routes[2] = [
            ("foldAmount", -0.62),
            ("foldSym", 0.72 if fold_sym <= 0.0 else -0.72),
            ("foldTone", -0.64 if fold_tone > 0.0 else 0.64),
        ]
    else:
        slot_routes[2] = [
            ("foldAmount", 0.68),
            ("foldSym", 0.64 if fold_sym <= 0.0 else -0.64),
            ("outputGain", -0.14),
        ]

    # Macro 3: CdS Vactrol Low-Pass Gate Cutoff, Bloom & Trap Damping
    lpg_mode = str(params.get("lpgMode", "Both"))
    osc_sym = float(params.get("oscSym", 0.50))
    if lpg_mode == "LP" or lpg_cut > 2400.0:
        slot_routes[3] = [
            ("lpgCutoff", -0.92),
            ("lpgEnvAmt", -0.68),
            ("foldTone", -0.58 if fold_tone > 0.0 else 0.58),
        ]
    else:
        slot_routes[3] = [
            ("lpgCutoff", 0.68),
            ("lpgRes", 0.52),
            ("outputGain", -0.16),
        ]

    # Macro 4: Complex Osc FM Index / Mod Ratio / Feedback Bite
    if fm_idx > 0.48:
        slot_routes[4] = [
            ("modRatio", -0.56 if mod_ratio >= 10.0 else 0.56),
            ("fbAmount", 0.64 if fb_amt < 0.45 else -0.58),
            ("outputGain", -0.06),
        ]
    else:
        slot_routes[4] = [
            ("fmIndex", 0.68),
            ("fbAmount", 0.54 if fb_amt < 0.50 else -0.48),
            ("outputGain", -0.14),
        ]

    # Macro 5: Stage Overdrive & Diode Stage Saturation (RMS-compensated!)
    if acid_model == "Bypass":
        slot_routes[5] = [
            ("overdrive", 0.72),
            ("foldSym", 0.68 if fold_sym <= 0.0 else -0.68),
            ("outputGain", -0.14),
        ]
    elif overdrive > 0.46 or fold_amt > 0.60:
        slot_routes[5] = [
            ("overdrive", -0.58 if overdrive > 0.46 else 0.62),
            ("oscSym", 0.68 if osc_sym <= 0.52 else -0.68),
            ("acidDrive", -0.54 if acid_drv > 0.45 else 0.58),
        ]
    else:
        slot_routes[5] = [
            ("overdrive", 0.68),
            ("acidDrive", 0.60 if acid_drv < 0.50 else -0.46),
            ("outputGain", -0.16),
        ]

    # Macro 6: Acid Resonance / Accent / Spectral Emphasis
    if acid_model == "Bypass":
        slot_routes[6] = [
            ("lpgRes", 0.64),
            ("modLevel", 0.58),
            ("outputGain", -0.12),
        ]
    elif acid_res > 0.68:
        slot_routes[6] = [
            ("acidRes", -0.58),
            ("acidEnvAmt", -0.54),
            ("foldTone", 0.64 if fold_tone < 0.1 else -0.64),
        ]
    else:
        slot_routes[6] = [
            ("acidRes", 0.58),
            ("acidAccent", 0.64),
            ("outputGain", -0.16),
        ]

    # Macro 7: Envelope / Vactrol Decay Length (or Snappy Pluck shortening on sustained patches)
    amp_att = float(params.get("ampAttack", 8.0))
    if cat in ("Leads", "Bass") and amp_sus >= 0.55:
        slot_routes[7] = [
            ("ampDecay", -0.62),
            ("ampSustain", -0.68),
            ("lpgDecay", -0.52),
            ("outputGain", 0.06),
        ]
    elif cat in ("Pads & Chords", "Leads", "Init") or amp_sus >= 0.55:
        if amp_att > 120.0:
            slot_routes[7] = [
                ("ampAttack", -0.52),
                ("ampDecay", -0.70),
                ("ampSustain", -0.74),
                ("outputGain", -0.10),
            ]
        else:
            slot_routes[7] = [
                ("ampDecay", -0.58),
                ("ampSustain", -0.68),
                ("lpgDecay", -0.56),
                ("outputGain", 0.06),
            ]
    else:
        slot_routes[7] = [
            ("lpgDecay", 0.76 if lpg_dec < 900.0 else -0.64),
            ("ampRelease", 0.72),
            ("outputGain", -0.12),
        ]

    # Macro 8: Dimension Chorus, Ping-Pong Delay & Dark Space Chamber
    if (space_mix + delay_mix) > 0.72:
        # Match each wet send's rest value so 0 -> 100% travels smoothly to dry without bottoming out at 50%!
        slot_routes[8] = [
            ("spaceMix", -round(min(0.95, max(0.35, space_mix)), 2)),
            ("delayMix", -round(min(0.95, max(0.28, delay_mix)), 2)),
            ("stereoWidth", -0.58),
            ("chorusMix", -round(min(0.95, chorus_mix), 2) if chorus_mix > 0.18 else 0.42),
        ]
    else:
        slot_routes[8] = [
            ("spaceMix", 0.60),
            ("delayMix", 0.54),
            ("outputGain", -0.10),
        ]

    if fname in PER_PRESET_TWEAKS:
        slot_routes.update(PER_PRESET_TWEAKS[fname])

    routes: list[Route] = []
    for m in range(1, 9):
        for dest, amt in slot_routes[m]:
            if abs(amt) >= 0.01:
                routes.append(rounded_route(f"Macro {m}", dest, max(-1.0, min(1.0, amt))))

    return names, routes


# Keep the original macro voicings independent of how many expression routes a sound has.
OMIT = {
    "10-jp-feedback-shredder.json": {("Macro 8", "delayMix")},
    "27-dub-chord-stabs-arp.json": {("Macro 8", "chorusMix")},
    "36-berghain-iron-pluck.json": {("Macro 8", "delayMix")},
    "39-acid-siren-riser.json": {("Macro 8", "chorusMix")},
    "46-voltage-drone-cell.json": {("Macro 8", "chorusMix")},
    "86-ferrofluid-ring-warp.json": {("Macro 8", "delayMix")},
    "92-cds-amber-horizon.json": {("Macro 8", "chorusMix")},
    "93-dimension-fold-pad.json": {("Macro 8", "chorusMix")},
    "94-velvet-acid-strings.json": {("Macro 8", "delayMix")},
    "96-submerged-dub-organ.json": {("Macro 8", "delayMix"), ("Macro 8", "chorusMix")},
    "97-aurora-chebyshev-pad.json": {("Macro 8", "chorusMix")},
    "99-incandescent-finale.json": {("Macro 7", "ampSustain"), ("Macro 8", "chorusMix")},
}


def rewritten(filename: str, preset: dict) -> dict:
    data_with_fn = dict(preset)
    data_with_fn["filename"] = filename

    non_macro = own_routes(preset)
    names, macro_routes = build_macro_routes(data_with_fn)
    omit = OMIT.get(filename, set())
    combined = non_macro + [r for r in macro_routes if (r["source"], r["dest"]) not in omit]

    if isinstance(preset.get("params"), dict):
        rest(preset["params"])
    return set_macros(preset, names, combined)


if __name__ == "__main__":
    raise SystemExit(run_macros_main(PRESETS_DIR, rewritten, slots=48, free=4, key="name", default=None))
