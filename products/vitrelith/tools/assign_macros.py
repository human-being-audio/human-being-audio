#!/usr/bin/env python3
"""Single source of truth for Vitrelith's 74 factory preset macros and expressive matrix routes.

Every preset receives 8 uniquely tailored, single-word macro names (<= 9 letters, alpha-only)
with level-compensated routes engineered so every macro moves the sound audibly across
0% -> 50% -> 100% travel without exceeding +3 dB peak/RMS or leaving fewer than 4 free slots of 48.

Usage:
  python3 products/vitrelith/tools/assign_macros.py --rewrite
  python3 products/vitrelith/tools/assign_macros.py --check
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

# Per-category vocabulary pools (every word strictly alpha, Title Case, <= 9 letters).
SLOT_WORD_POOLS: dict[str, list[list[str]]] = {
    "Init": [
        ["Mellow"],
        ["Morph"],
        ["Bite"],
        ["Stiff"],
        ["Body"],
        ["Formant"],
        ["Pluck"],
        ["Chamber"],
    ],
    "Techno": [
        ["Open", "Filter", "Cutoff", "Tone", "Edge", "Crisp"],
        ["Morph", "Mutate", "Shift", "Warp", "Twist", "Shape"],
        ["Bite", "Vpm", "Fold", "Clang", "Snarl", "Grit"],
        ["Stiff", "Wire", "Metal", "Tension", "Steel", "Spire"],
        ["Body", "Wood", "Latex", "Plate", "Shell", "Cavity"],
        ["Vowel", "Throat", "Formant", "Talk", "Hollow", "Skirt"],
        ["Decay", "Tail", "Release", "Sustain", "Ring"],
        ["Dub", "Chamber", "Hall", "Tank", "Halo", "Space"],
    ],
    "Sequences": [
        ["Filter", "Cutoff", "Tone", "Open", "Edge", "Focus"],
        ["Morph", "Mutate", "Shift", "Warp", "Evolve", "Drive"],
        ["Bite", "Vpm", "Fold", "Clang", "Snarl", "Grit"],
        ["Stiff", "Wire", "Metal", "Tension", "Steel", "Spire"],
        ["Body", "Melody", "Plate", "Wood", "Latex", "Bell"],
        ["Vowel", "Throat", "Formant", "Talk", "Skirt", "Air"],
        ["Groove", "Pulse", "Tight", "Snap", "Motion", "Gate"],
        ["Dub", "Chamber", "Halo", "Space", "Hall", "Throw"],
    ],
    "Bass": [
        ["Open", "Filter", "Growl", "Squelch", "Tone", "Cutoff"],
        ["Morph", "Mutate", "Twist", "Warp", "Drive", "Shape"],
        ["Snarl", "Bite", "Fold", "Grit", "Fuzz", "Vpm"],
        ["Stiff", "Wire", "Comb", "Metal", "Tension", "Steel"],
        ["Weight", "Sub", "Body", "Thump", "Depth", "Chest"],
        ["Throat", "Vowel", "Talk", "Formant", "Hollow", "Nasal"],
        ["Decay", "Tail", "Release", "Sustain", "Ring"],
        ["Width", "Space", "Chamber", "Hall", "Spread", "Halo"],
    ],
    "Keys": [
        ["Bright", "Tone", "Spark", "Open", "Clarity", "Filter"],
        ["Morph", "Glass", "Tine", "Material", "Color", "Shift"],
        ["Bell", "Chime", "Vpm", "Bite", "Shimmer", "Fold"],
        ["Stiff", "Wire", "Koto", "Tension", "Steel", "Edge"],
        ["Body", "Wood", "Bar", "Plate", "Warmth", "Reso"],
        ["Vowel", "Formant", "Air", "Breath", "Skirt", "Bloom"],
        ["Decay", "Tail", "Release", "Sustain", "Ring"],
        ["Chamber", "Space", "Hall", "Tank", "Halo", "Echo"],
    ],
    "Percussion": [
        ["Bright", "Crack", "Tone", "Edge", "Cutoff", "Focus"],
        ["Morph", "Latex", "Chrome", "Mutate", "Warp", "Shift"],
        ["Clang", "Bite", "Fold", "Sync", "Grit", "Vpm"],
        ["Stiff", "Shatter", "Metal", "Inharm", "Glass", "Wire"],
        ["Body", "Plate", "Shell", "Drum", "Strike", "Node"],
        ["Formant", "Vowel", "Liquid", "Drop", "Skirt", "Hollow"],
        ["Decay", "Tail", "Release", "Sustain", "Ring"],
        ["Chamber", "Hall", "Space", "Shimmer", "Halo", "Width"],
    ],
    "Pads": [
        ["Bloom", "Open", "Bright", "Horizon", "Clarity", "Filter"],
        ["Morph", "Evolve", "Drift", "Cloud", "Shift", "Color"],
        ["Shimmer", "Glass", "Vpm", "Silk", "Bite", "Fold"],
        ["Stiff", "Crystal", "Wire", "Tension", "Bell", "Steel"],
        ["Body", "Plate", "Wood", "Chladni", "Reso", "Depth"],
        ["Choir", "Vowel", "Throat", "Breath", "Formant", "Air"],
        ["Pluck", "Tight", "Snap", "Short", "Punch", "Crisp"],
        ["Cathedral", "Chamber", "Halo", "Space", "Abyss", "Hall"],
    ],
    "Leads": [
        ["Cutoff", "Bright", "Edge", "Open", "Focus", "Tone"],
        ["Morph", "Flare", "Scream", "Mutate", "Warp", "Shift"],
        ["Bite", "Vpm", "Sync", "Snarl", "Fold", "Grit"],
        ["Stiff", "Wire", "Metal", "Bow", "Tension", "Horn"],
        ["Body", "Reed", "Wood", "Plate", "Chest", "Warmth"],
        ["Talk", "Vowel", "Formant", "Breath", "Throat", "Air"],
        ["Pluck", "Tight", "Snap", "Short", "Punch", "Crisp"],
        ["Chamber", "Space", "Halo", "Hall", "Shimmer", "Width"],
    ],
}

DARKEN_WORDS = ["Mellow", "Warm", "Dark", "Velvet", "Shade", "Soft"]
DRY_SPACE_WORDS = ["Dry", "Close", "Tight", "Direct", "Intimate", "Focus"]
SHORTEN_WORDS = ["Pluck", "Snap", "Tight", "Punch", "Short", "Stab"]
LENGTH_WORDS = ["Decay", "Tail", "Release", "Sustain", "Ring"]

# Per-preset surgical tweaks for unique physical patches (strictly <= 3 routes per macro).
PER_PRESET_TWEAKS: dict[str, dict[int, list[tuple[str, float]]]] = {
    "06-polyrhythm-free-eg.json": {
        1: [("filtDrive", 0.24), ("filtCutoff", -0.26), ("outputGain", 0.14)],
    },
    "09-concrete-chord-pulse.json": {
        1: [("filtCutoff", 0.08), ("wgDamp", -0.46), ("outputGain", 0.16)],
    },
    "11-sub-vitrelith-reese.json": {
        4: [("wgDispersion", 0.86), ("vpmFeedback", 0.64), ("outputGain", -0.08)],
    },
    "12-bow-snarl-growl.json": {
        4: [("wgDispersion", 0.86), ("vpmFeedback", -0.58), ("outputGain", -0.08)],
        5: [("wgLevel", -0.76), ("bodyLevel", 0.58), ("bodyTune", 0.48)],
    },
    "13-talking-formant-bass.json": {
        5: [("bodyTune", 0.42), ("bodyInharm", 0.82), ("bodyLevel", 0.56)],
    },
    "14-dispersed-comb-reese.json": {
        4: [("wgDispersion", -0.76), ("vpmFeedback", -0.68), ("outputGain", -0.08)],
    },
    "22-electric-tine-wire.json": {
        3: [("vpmIndex", 0.56), ("vpmFeedback", 0.62), ("outputGain", -0.14)],
        4: [("wgDispersion", 0.86), ("wgDamp", 0.72), ("vpmDirect", 0.56)],
    },
    "26-velvet-kalimba-pluck.json": {
        5: [("bodyTune", 0.36), ("bodyInharm", 0.76), ("outputGain", -0.08)],
    },
    "28-koto-dispersion-harp.json": {
        2: [("morph", 0.76), ("excPos", 0.26), ("outputGain", -0.32)],
    },
    "32-chrome-shatter-hit.json": {
        1: [("filtCutoff", -0.78), ("filtRes", 0.16), ("outputGain", -0.08)],
    },
    "33-bowed-glass-fracture.json": {
        1: [("filtCutoff", 0.06), ("wgDamp", 0.56), ("outputGain", 0.16)],
    },
    "35-liquid-mercury-drop.json": {
        1: [("filtCutoff", 0.08), ("wgDamp", -0.44), ("outputGain", 0.16)],
    },
    "37-micro-pitch-rain.json": {
        3: [("vpmIndex", 0.72), ("vpmShape", 0.62), ("vpmDirect", 0.42)],
    },
    "41-breath-formant-choir.json": {
        3: [("vpmIndex", 0.72), ("vpmShape", 0.58), ("outputGain", -0.06)],
    },
    "42-bowed-crystal-cathedral.json": {
        4: [("wgDispersion", 0.86), ("wgDamp", 0.74), ("vpmDirect", 0.54)],
    },
    "43-chladni-harmonic-cloud.json": {
        4: [("wgDispersion", 0.86), ("wgDamp", 0.72), ("vpmDirect", 0.54)],
    },
    "46-quartz-aurora-swell.json": {
        1: [("filtCutoff", -0.78), ("filtRes", 0.12), ("outputGain", -0.10)],
        3: [("vpmIndex", 0.72), ("vpmShape", 0.58), ("outputGain", -0.06)],
        4: [("wgDispersion", 0.86), ("wgDamp", 0.78), ("vpmShape", 0.66)],
    },
    "47-velvet-bell-horizon.json": {
        5: [("wgLevel", -0.60), ("bodyTilt", 0.76), ("outputGain", -0.04)],
    },
    "48-obsidian-sub-chamber.json": {
        1: [("filtCutoff", 0.68), ("filtDrive", 0.68), ("wgDamp", -0.62)],
    },
    "49-cerise-glass-choir.json": {
        4: [("wgDispersion", 0.86), ("wgDamp", 0.74), ("vpmDirect", 0.52)],
        6: [("formantVowel", 0.86), ("formantShift", 0.34), ("outputGain", 0.14)],
    },
    "50-breath-reed-solo.json": {
        4: [("wgDispersion", 0.82), ("wgNonlin", -0.44), ("vpmFeedback", 0.68)],
    },
    "51-muted-brass-flare.json": {
        2: [("morph", 0.68), ("excPos", 0.22), ("outputGain", -0.24)],
        3: [("vpmIndex", 0.66), ("vpmShape", 0.60), ("vpmDirect", 0.36)],
    },
    "54-flute-glass-lead.json": {
        7: [("ampSustain", -0.66), ("wgDecay", -0.58), ("wgDamp", 0.42)],
        8: [("tankMix", 0.68), ("tankGlide", -0.58), ("outputGain", -0.08)],
    },
    "55-metallic-bow-siren.json": {
        4: [("wgDispersion", -0.80), ("wgDamp", 0.74), ("vpmShape", 0.64)],
        6: [("formantVowel", -0.84), ("formantShift", 0.34), ("outputGain", 0.14)],
        7: [("ampSustain", -0.66), ("wgDecay", -0.58), ("wgDamp", 0.42)],
        8: [("tankMix", 0.56), ("tankGlide", -0.58), ("outputGain", -0.10)],
    },
    "59-acid-1bar-squelch.json": {
        4: [("wgDispersion", 0.84), ("vpmFeedback", 0.68), ("filtDrive", 0.54)],
    },
    "62-dub-2bar-chord-skank.json": {
        1: [("filtCutoff", 0.58), ("wgDamp", -0.46), ("outputGain", -0.26)],
        5: [("wgLevel", -0.66), ("bodyInharm", 0.78), ("bodyTilt", 0.72)],
        7: [("motion", -0.78), ("wgDamp", 0.48), ("outputGain", -0.40)],
    },
    "63-neuro-2bar-talk-step.json": {
        7: [("motion", -0.76), ("wgDamp", 0.48), ("outputGain", -0.06)],
    },
    "64-chrome-2bar-polyrhythm.json": {
        4: [("wgDispersion", -0.76), ("filtRes", 0.52), ("outputGain", -0.22)],
    },
    "65-glass-2bar-marimba-run.json": {
        3: [("vpmIndex", 0.70), ("vpmShape", 0.56), ("vpmDirect", 0.38)],
        5: [("bodyTune", 0.34), ("bodyInharm", 0.74), ("outputGain", -0.14)],
        7: [("motion", -0.76), ("wgDamp", 0.52), ("outputGain", -0.12)],
    },
    "66-electro-2bar-reed-line.json": {
        7: [("motion", -0.78), ("wgDamp", 0.50), ("outputGain", -0.46)],
    },
    "67-broken-2bar-idm-scatter.json": {
        2: [("morph", 0.68), ("excPos", 0.24), ("outputGain", -0.42)],
        3: [("vpmRatio", -0.62), ("vpmShape", -0.54), ("outputGain", -0.24)],
        4: [("wgDispersion", -0.76), ("wgDamp", 0.62), ("outputGain", -0.18)],
        7: [("motion", -0.78), ("wgDamp", 0.50), ("outputGain", -0.16)],
    },
    "68-vitrelith-2bar-shimmer-arp.json": {
        4: [("wgDispersion", 0.86), ("wgDamp", 0.70), ("vpmDirect", 0.48)],
        7: [("motion", -0.76), ("wgDamp", 0.52), ("outputGain", -0.14)],
    },
    "70-berlin-4bar-morph-seq.json": {
        4: [("wgDispersion", 0.82), ("vpmFeedback", 0.68), ("outputGain", -0.22)],
        7: [("motion", -0.78), ("wgDamp", 0.48), ("outputGain", -0.46)],
    },
    "71-neuro-4bar-reese-phrase.json": {
        5: [("bodyTune", 0.42), ("bodyInharm", 0.80), ("bodyLevel", 0.54)],
        7: [("motion", -0.76), ("wgDamp", 0.48), ("outputGain", -0.06)],
    },
    "72-chladni-4bar-bell-canon.json": {
        2: [("morph", 0.78), ("excPos", 0.26), ("outputGain", 0.14)],
        4: [("wgDispersion", 0.86), ("wgDamp", 0.72), ("vpmDirect", 0.52)],
        7: [("motion", -0.76), ("wgDamp", 0.48), ("outputGain", -0.12)],
    },
    "73-cathedral-4bar-choir-pulse.json": {
        6: [("formantVowel", 0.82), ("formantShift", -0.48), ("outputGain", -0.28)],
        7: [("motion", -0.76), ("wgDamp", 0.48), ("outputGain", -0.10)],
    },
}


# A product rename must not reshuffle the eight control labels players learned on these patches.
FIXED_LABELS = {
    "Sub Vitrelith Reese": "Open Warp Fold Tension Thump Vowel Punch Chamber",
    "Vitrelith Anthem Lead": "Warm Warp Fold Bow Warmth Talk Tight Width",
    "Vitrelith 2-Bar Shimmer Arp": "Edge Evolve Bite Wire Wood Air Groove Chamber",
}


def pick_macro_names(preset: dict) -> list[str]:
    if preset.get("name") in FIXED_LABELS:
        return FIXED_LABELS[preset["name"]].split()
    cat = preset.get("category", "Init")
    pools = SLOT_WORD_POOLS.get(cat, SLOT_WORD_POOLS["Init"])
    name = preset.get("name", "Init")
    params = preset.get("params", {})
    h = hashlib.sha256(name.encode("utf-8")).digest()

    filt_model = str(params.get("filtModel", "Warm LP 24"))
    filt_cut = float(params.get("filtCutoff", 8500.0))
    amp_sus = float(params.get("ampSustain", 0.78))
    tank_mix = float(params.get("tankMix", 0.18))

    out: list[str] = []
    used: set[str] = set()
    for slot in range(8):
        pool = list(pools[slot])
        if slot == 0 and filt_cut > 4200.0 and filt_model not in ("HP 24", "BP 24", "Notch", "Morph 12", "Bypass"):
            pool = DARKEN_WORDS
        elif slot == 6:
            if cat == "Sequences":
                pool = list(pools[slot])
            else:
                pool = SHORTEN_WORDS if (cat in ("Pads", "Leads", "Init") or amp_sus >= 0.50) else LENGTH_WORDS
        elif slot == 7 and tank_mix > 0.42:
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

    filt_model = str(params.get("filtModel", "Warm LP 24"))
    filt_cut = float(params.get("filtCutoff", 8500.0))
    filt_res = float(params.get("filtRes", 0.20))
    filt_drv = float(params.get("filtDrive", 0.16))
    vpm_idx = float(params.get("vpmIndex", 0.30))
    vpm_fb = float(params.get("vpmFeedback", 0.16))
    vpm_shp = float(params.get("vpmShape", 0.22))
    vpm_ratio = float(params.get("vpmRatio", 12.0))
    wg_model = str(params.get("wgModel", "Pluck String"))
    wg_disp = float(params.get("wgDispersion", 0.22))
    wg_damp = float(params.get("wgDamp", 0.34))
    wg_nl = float(params.get("wgNonlin", 0.24))
    res_rt = str(params.get("resRouting", "Series"))
    body_inh = float(params.get("bodyInharm", 0.0))
    body_tilt = float(params.get("bodyTilt", 0.10))
    body_tune = float(params.get("bodyTune", 0.0))
    body_lvl = float(params.get("bodyLevel", 0.58))
    form_mix = float(params.get("formantMix", 0.28))
    form_vwl = float(params.get("formantVowel", 0.35))
    form_shf = float(params.get("formantShift", 0.0))
    amp_sus = float(params.get("ampSustain", 0.78))
    tank_mix = float(params.get("tankMix", 0.18))
    tank_glide = float(params.get("tankGlide", 0.0))
    sub_lvl = float(params.get("subLevel", 0.0))
    exc_pos = float(params.get("excPos", 0.28))
    morph_val = float(params.get("morph", 0.0))

    # Strictly <= 3 routes per macro.
    slot_routes: dict[int, list[tuple[str, float]]] = {}

    # Macro 1: Primary tonal / filter sculpt (level-balanced across all 8 filter topologies!)
    if filt_model == "BP 24":
        slot_routes[1] = [
            ("filtCutoff", 0.10 if filt_cut < 1200.0 else -0.10),
            ("filtDrive", 0.68),
            ("wgDamp", -0.52 if wg_damp > 0.34 else 0.54),
        ]
    elif filt_model == "HP 24":
        slot_routes[1] = [
            ("filtCutoff", 0.12),
            ("wgDamp", 0.72),
            ("filtDrive", 0.62),
        ]
    elif filt_model == "Notch":
        slot_routes[1] = [
            ("filtCutoff", 0.58 if filt_cut < 2500.0 else -0.54),
            ("filtDrive", 0.58),
            ("wgDamp", -0.52 if wg_damp > 0.34 else 0.56),
        ]
    elif filt_model == "Morph 12":
        slot_routes[1] = [
            ("filtDrive", 0.30 if filt_drv < 0.32 else -0.28),
            ("filtCutoff", -0.32 if filt_cut > 1800.0 else 0.38),
            ("outputGain", -0.08 if filt_cut <= 1800.0 else 0.04),
        ]
    elif filt_cut > 6800.0:
        slot_routes[1] = [
            ("filtCutoff", -0.78),
            ("filtRes", 0.34 if filt_res < 0.42 else -0.24),
            ("outputGain", 0.04),
        ]
    elif filt_cut > 4200.0:
        slot_routes[1] = [
            ("filtCutoff", -0.68),
            ("filtRes", 0.32 if filt_res < 0.42 else -0.24),
            ("outputGain", 0.02),
        ]
    elif filt_cut < 1800.0:
        slot_routes[1] = [
            ("filtCutoff", 0.62),
            ("wgDamp", -0.46 if wg_damp > 0.30 else 0.50),
            ("outputGain", -0.18),
        ]
    else:
        slot_routes[1] = [
            ("filtCutoff", 0.56),
            ("wgDamp", -0.46 if wg_damp > 0.30 else 0.52),
            ("outputGain", -0.14),
        ]

    # Macro 2: Physical 1-Gesture Morph + Strike Position comb sweep
    slot_routes[2] = [
        ("morph", 0.84 if morph_val < 0.4 else -0.76),
        ("excPos", 0.26 if exc_pos < 0.35 else -0.24),
        ("outputGain", -0.14 if filt_cut < 3400.0 else -0.08),
    ]

    # Macro 3: VPM Bite, Fold & Carrier Harmonics (never clamps vpmRatio at 50%!)
    if vpm_idx > 0.46:
        slot_routes[3] = [
            ("vpmRatio", -0.64 if vpm_ratio >= 13.0 else 0.62),
            ("vpmShape", 0.58 if vpm_shp < 0.46 else -0.58),
            ("vpmFeedback", 0.56 if vpm_fb < 0.42 else -0.52),
        ]
    else:
        slot_routes[3] = [
            ("vpmIndex", 0.72),
            ("vpmShape", 0.58),
            ("outputGain", -0.16),
        ]

    # Macro 4: Waveguide Stiffness / Dispersion + Damping + Nonlinear Wire Tension
    if wg_model in ("Single Reed", "Brass Lip"):
        # Continuous reed/lip valves stay in oscillation when damping moves gently or opens!
        slot_routes[4] = [
            ("wgDispersion", 0.82 if wg_disp < 0.52 else -0.76),
            ("wgNonlin", -0.58 if wg_nl > 0.44 else 0.62),
            ("vpmFeedback", 0.68 if vpm_fb < 0.45 else -0.64),
        ]
    elif filt_cut < 3000.0 and filt_model != "Morph 12":
        slot_routes[4] = [
            ("wgDispersion", -0.76 if wg_disp > 0.52 else 0.86),
            ("vpmFeedback", 0.78 if vpm_fb < 0.45 else -0.72),
            ("filtDrive", 0.64 if filt_drv < 0.48 else -0.54),
        ]
    elif filt_model == "Morph 12":
        slot_routes[4] = [
            ("wgDispersion", -0.76 if wg_disp > 0.52 else 0.86),
            ("vpmFeedback", 0.78 if vpm_fb < 0.45 else -0.72),
            ("filtRes", 0.58 if filt_res < 0.50 else -0.48),
        ]
    else:
        slot_routes[4] = [
            ("wgDispersion", -0.78 if wg_disp > 0.52 else 0.86),
            ("wgDamp", 0.72 if wg_damp < 0.36 else -0.68),
            ("vpmFeedback", 0.66 if vpm_fb < 0.45 else -0.62),
        ]

    # Macro 5: Waveguide <-> 16-Mode Modal Body Material Morph (level-balanced acoustic body focus!)
    if cat == "Bass" and sub_lvl < 0.45:
        slot_routes[5] = [
            ("subLevel", 0.58),
            ("bodyInharm", 0.72 if body_inh < 0.2 else -0.72),
            ("outputGain", -0.14),
        ]
    elif res_rt in ("Coupled", "Series"):
        # Crossfade waveguide down while lifting modal body material & inharmonicity — crystal clear & level-steady!
        slot_routes[5] = [
            ("wgLevel", -0.76),
            ("bodyLevel", 0.56 if body_lvl < 0.74 else 0.26),
            ("bodyInharm", 0.78 if body_inh < 0.22 else -0.78),
        ]
    else:
        slot_routes[5] = [
            ("bodyTune", 0.36 if body_tune <= 0.0 else -0.36),
            ("bodyInharm", 0.76 if body_inh < 0.22 else -0.76),
            ("bodyTilt", 0.72 if body_tilt < 0.15 else -0.72),
        ]

    # Macro 6: 3-Band Parallel Formant Skirt Sweep (level-neutral vocal/metallic cavity transformation!)
    shift_dir = 0.72 if (cat == "Leads" or form_shf < 0.0) else -0.68
    if form_mix >= 0.48:
        slot_routes[6] = [
            ("formantVowel", 0.86 if form_vwl < 0.46 else -0.86),
            ("formantShift", shift_dir),
            ("formantMix", 0.46 if form_mix < 0.72 else -0.36),
        ]
    else:
        slot_routes[6] = [
            ("formantVowel", 0.84 if form_vwl < 0.46 else -0.84),
            ("formantShift", shift_dir),
            ("formantMix", 0.68),
        ]

    # Macro 7: Acoustic Ring Decay / Envelope Shape (or Groove/Motion depth on Sequences, gain-matched for rest fill!)
    if cat == "Sequences":
        slot_routes[7] = [
            ("motion", -0.78),
            ("wgDamp", 0.48 if wg_damp < 0.45 else -0.44),
            ("outputGain", -0.32),
        ]
    elif cat in ("Pads", "Leads", "Init") or amp_sus >= 0.50:
        slot_routes[7] = [
            ("ampSustain", -0.76),
            ("wgDecay", -0.68),
            ("wgDamp", 0.48 if wg_damp < 0.50 else -0.46),
        ]
    else:
        slot_routes[7] = [
            ("ampRelease", 0.68),
            ("wgDecay", 0.74),
            ("outputGain", -0.14),
        ]

    # Macro 8: Spatial Acoustic Chamber & Glide Shimmer Tank
    if tank_mix > 0.42:
        slot_routes[8] = [
            ("tankMix", -0.68),
            ("stereoWidth", -0.52),
            ("roomMix", -0.48),
        ]
    else:
        slot_routes[8] = [
            ("tankMix", 0.74),
            ("tankGlide", 0.58 if abs(tank_glide) < 4.0 else -0.58),
            ("tankDecay", 0.48 if cat == "Leads" else 0.36),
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
    "01-berlin-pipe-stab.json": {("Macro 8", "tankDecay")},
    "02-rubber-tube-hook.json": {("Macro 8", "tankDecay")},
    "03-chrome-modular-pluck.json": {("Macro 8", "tankDecay")},
    "04-acid-lip-sequence.json": {("Macro 8", "tankDecay")},
    "05-warehouse-dub-cavity.json": {("Macro 8", "roomMix")},
    "06-polyrhythm-free-eg.json": {("Macro 8", "tankDecay")},
    "11-sub-vitrelith-reese.json": {("Macro 8", "tankDecay")},
    "12-bow-snarl-growl.json": {("Macro 8", "tankDecay")},
    "13-talking-formant-bass.json": {("Macro 8", "tankDecay")},
    "21-quartz-marimba-keys.json": {("Macro 8", "tankDecay")},
    "30-rose-crystal-ep.json": {("Macro 8", "tankDecay")},
    "31-stretched-latex-snap.json": {("Macro 8", "tankDecay")},
    "32-chrome-shatter-hit.json": {("Macro 8", "tankDecay")},
    "49-cerise-glass-choir.json": {("Macro 8", "roomMix")},
    "50-breath-reed-solo.json": {("Macro 8", "tankDecay")},
    "51-muted-brass-flare.json": {("Macro 8", "tankDecay")},
    "52-cyber-cello-mpe.json": {("Macro 8", "tankDecay")},
    "53-sync-vpm-screamer.json": {("Macro 8", "tankDecay")},
    "58-berlin-1bar-pulse.json": {("Macro 8", "tankDecay")},
    "59-acid-1bar-squelch.json": {("Macro 8", "tankDecay")},
    "60-euclidean-1bar-latex.json": {("Macro 8", "tankDecay")},
    "64-chrome-2bar-polyrhythm.json": {("Macro 8", "tankDecay")},
    "67-broken-2bar-idm-scatter.json": {("Macro 8", "tankDecay")},
    "69-hypnotic-4bar-tunnel.json": {("Macro 8", "tankDecay")},
    "70-berlin-4bar-morph-seq.json": {("Macro 8", "tankDecay")},
    "71-neuro-4bar-reese-phrase.json": {("Macro 8", "tankDecay")},
    "72-chladni-4bar-bell-canon.json": {("Macro 8", "roomMix")},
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
