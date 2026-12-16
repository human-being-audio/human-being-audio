#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Write the eight moves chosen in build_presets.py for each Soliton sound."""

from __future__ import annotations

import json
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import main, move_routes, own_routes, rest, set_macros  # noqa: E402  # standalone CLI bootstrap

PRESETS = Path(__file__).resolve().parents[1] / "presets"

# Each move aims for a sound, so its depth and direction depend on where this patch starts.
TARGETS = {
    "Shade": dict(tilt=-0.74, cutoff=840),
    "Glint": dict(tilt=0.68, cutoff=9400),
    "Smoke": dict(tilt=-0.55, breath=0.48, cutoff=1100),
    "Blaze": dict(cutoff=13700, tilt=0.76, resonance=0.48),
    "Dusk": dict(cutoff=570, fltEnvAmt=0.02),
    "Sunrise": dict(tilt=0.71, fltEnvAmt=0.55),
    "Bite": dict(cutoff=4750, tilt=0.57, resonance=0.74),
    "Velvet": dict(tilt=-0.64, odd=0.76),
    "Chalk": dict(tilt=0.58, grain=0.82, breath=0.58),
    "Brass": dict(shape=0.03, tilt=0.56),
    "Tin": dict(odd=-0.91, ripple=0.76),
    "Hollow": dict(odd=0.99, shape=0.23),
    "Pipe": dict(odd=0.94, viscosity=0.03, advection=0.04),
    "Reed": dict(shape=0.26, odd=0.85, resonance=0.6),
    "Choir": dict(shape=0.99, formantMix=0.83, formant=0.22),
    "Pearl": dict(shape=0.51, odd=-0.73),
    "Chime": dict(shape=0.54, prism=0.23),
    "Steel": dict(shape=0.69, stretch=0.24),
    "Splinter": dict(prism=0.73, detune=37),
    "Warp": dict(stretch=-0.42, ripple=0.87),
    "Flint": dict(prism=0.38, odd=0.72),
    "Spring": dict(stretch=0.47, prism=0.02),
    "Scatter": dict(detune=47, prism=0.17),
    "Frost": dict(prism=0.51, breath=0.35),
    "Melt": dict(stretch=-0.19, detune=35),
    "Pluck": dict(ampAttack=1, ampDecay=185, ampSustain=0.24),
    "Stab": dict(ampRelease=65, ampSustain=0.23, fltDecay=142),
    "Strike": dict(ampAttack=2, fltAttack=3, fltEnvAmt=0.61),
    "Hammer": dict(fltDecay=110, fltEnvAmt=0.67, odd=-0.78),
    "Felt": dict(ampAttack=49, tilt=-0.7),
    "Needle": dict(ampAttack=1, prism=0.13, resonance=0.73),
    "Decay": dict(ampDecay=2550, fltDecay=1250, ampRelease=1210),
    "Ring": dict(ampRelease=4210, ampDecay=3600, echoMix=0.44),
    "Tail": dict(ampRelease=5260, echoMix=0.55, echoFeedback=0.56),
    "Gasp": dict(breath=0.87, grain=0.29),
    "Sand": dict(breath=0.72, grain=0.96),
    "Static": dict(breath=0.91, detune=44, width=0.89),
    "Mist": dict(breath=0.73, chorusMix=0.65),
    "Air": dict(breath=0.63, highpass=580),
    "Vapor": dict(breath=0.89, tilt=0.42),
    "Clear": dict(breath=0, prism=0, detune=0),
    "Throat": dict(formantMix=0.97, formant=0.79, focus=0.69),
    "Siren": dict(formant=0.51, formantMix=0.93, tilt=0.41),
    "Mouth": dict(formant=0.02, formantMix=0.98, focus=0.82),
    "Hum": dict(formant=0.99, formantMix=0.94, tilt=-0.3),
    "Jaw": dict(formant=0.29, formantMix=0.89, shape=0.08),
    "Keel": dict(subLevel=0.88, tilt=-0.58),
    "Float": dict(subLevel=0.03, width=0.94, chorusMix=0.61),
    "Tide": dict(advection=0.95, phaserMix=0.78, phaserRate=0.48),
    "Bend": dict(advection=0.99, stretch=0.19),
    "Boil": dict(advection=0.96, viscosity=0.84, breath=0.66),
    "Erode": dict(advection=0.03, viscosity=0.93, odd=-0.87),
    "Curl": dict(phase=0.68, ripple=0.95, advection=0.89),
    "Chisel": dict(advection=0.02, ripple=0.95, phase=0.22),
    "Quake": dict(phaserMix=0.98, phaserRate=4.6, phaserSpacing=0.8),
    "Sweep": dict(phaserMix=0.97, phaserSpacing=0.15, phaserRate=0.83),
    "Notch": dict(phaserMix=0.98, phaserOffset=0.37, phaserSpacing=0.61),
    "Rotor": dict(orbit=2.8, width=0.99, chorusMix=0.49),
    "Still": dict(motion=0, phaserMix=0.01, width=0.06),
    "Mono": dict(width=0, chorusMix=0, echoMix=0),
    "Glass": dict(shape=0.75, prism=0.18, tilt=0.52),
    "Halo": dict(chorusMix=0.82, echoMix=0.5),
    "Wash": dict(echoMix=0.68, echoDiffusion=0.86, chorusMix=0.74),
    "Dub": dict(echoMix=0.63, echoFeedback=0.73, echoDamp=0.62),
    "Shore": dict(echoMix=0.72, echoFeedback=0.51, echoDiffusion=0.08),
    "Near": dict(echoMix=0, chorusMix=0.01, width=0.21),
    "Width": dict(width=0.98, chorusMix=0.78, chorusDepth=0.78),
    "Room": dict(echoMix=0.6, echoFeedback=0.58, chorusMix=0.54),
    "Blur": dict(chorusMix=0.76, chorusRate=2.47, detune=22),
    "Flare": dict(tilt=0.59, prism=0.13),
    "Peel": dict(odd=0.97, tilt=0.61),
    "Crest": dict(tilt=0.72, advection=0.84),
    "Vessel": dict(formantMix=0.9, formant=0.62),
    "Blade": dict(tilt=0.71, ripple=0.91),
    "Twang": dict(tilt=0.61, stretch=0.19),
    "Tremor": dict(phase=0.65, ripple=0.95, prism=0.21),
    "Slant": dict(tilt=-0.61, stretch=0.16),
    "Hiss": dict(breath=0.66, tilt=0.71),
    "Anchor": dict(orbit=0, width=0.01),
    "Vanish": dict(width=0.03, cutoff=1050),
    "Shimmer": dict(prism=0.17, echoMix=0.65, chorusMix=0.79),
    "Unison": dict(detune=33, chorusMix=0.83),
    "Tunnel": dict(phaserMix=0.94, echoMix=0.67, echoFeedback=0.53),
    "Hall": dict(echoMix=0.77, echoFeedback=0.45, echoDiffusion=0.98),
}

# Depth of a route at +100%, in the destination's units or octaves as in params.h.
OCTAVES = dict(cutoff=6, highpass=6, ampAttack=3, ampDecay=2.5, ampRelease=3, fltAttack=3, fltDecay=2.5, chorusRate=2)
UNITS = dict(
    odd=1.6,
    tilt=1.6,
    detune=40,
    ampSustain=0.85,
    phaserRate=5,
    orbit=3,
    echoMix=0.9,
    echoFeedback=0.8,
    echoDamp=0.85,
    echoDiffusion=0.9,
    chorusMix=0.9,
    chorusDepth=0.85,
)
# Delay the onset of dissonance while retaining fine control at the tonal end of the dial.
BOW = [[0, 0, 0, "smooth"], [0.5, 0.34, 0, "smooth"], [1, 1, 0, "smooth"]]


def moves(names: list[str], values: dict) -> list[tuple]:
    out = []
    for name in names:
        sends = {}
        for key, target in TARGETS[name].items():
            base = values[key]
            if key in OCTAVES:
                depth = math.log2(target / base) / OCTAVES[key]
            else:
                depth = (target - base) / UNITS.get(key, 1)
            depth = round(min(1, max(-1, depth)), 4)
            if abs(depth) < 0.015:
                continue
            sends[key] = (depth, BOW) if key in ("stretch", "prism") else depth
        out.append((name, sends))
    return out


def assign(preset: dict, names: list[str]) -> dict:
    rest(preset["params"])
    routes = move_routes(moves(names, preset["params"]))
    return set_macros(preset, names, routes + own_routes(preset))


if __name__ == "__main__":
    from build_presets import programs

    bank = {stem: names for stem, _, names in programs()}
    specs = json.loads((PRESETS.parent / "docs" / "parameters.json").read_text(encoding="utf-8"))
    destinations = {
        p["id"]
        for p in specs["parameters"]
        if p["kind"] == "continuous" and p["section"] != "Macros" and p["id"] not in {"octave", "ceiling"}
    }
    sys.exit(
        main(
            PRESETS,
            lambda stem, patch: assign(patch, bank[stem]),
            table=bank,
            slots=32,
            free=4,
            exact=True,
            dests=destinations,
        )
    )
