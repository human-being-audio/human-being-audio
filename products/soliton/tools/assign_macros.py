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
    "Shade": dict(tilt=-.74, cutoff=840),
    "Glint": dict(tilt=.68, cutoff=9400),
    "Smoke": dict(tilt=-.55, breath=.48, cutoff=1100),
    "Blaze": dict(cutoff=13700, tilt=.76, resonance=.48),
    "Dusk": dict(cutoff=570, fltEnvAmt=.02),
    "Sunrise": dict(tilt=.71, fltEnvAmt=.55),
    "Bite": dict(cutoff=4750, tilt=.57, resonance=.74),
    "Velvet": dict(tilt=-.64, odd=.76),
    "Chalk": dict(tilt=.58, grain=.82, breath=.58),
    "Brass": dict(shape=.03, tilt=.56),
    "Tin": dict(odd=-.91, ripple=.76),
    "Hollow": dict(odd=.99, shape=.23),
    "Pipe": dict(odd=.94, viscosity=.03, advection=.04),
    "Reed": dict(shape=.26, odd=.85, resonance=.6),
    "Choir": dict(shape=.99, formantMix=.83, formant=.22),
    "Pearl": dict(shape=.51, odd=-.73),
    "Chime": dict(shape=.54, prism=.23),
    "Steel": dict(shape=.69, stretch=.24),
    "Splinter": dict(prism=.73, detune=37),
    "Warp": dict(stretch=-.42, ripple=.87),
    "Flint": dict(prism=.38, odd=.72),
    "Spring": dict(stretch=.47, prism=.02),
    "Scatter": dict(detune=47, prism=.17),
    "Frost": dict(prism=.51, breath=.35),
    "Melt": dict(stretch=-.19, detune=35),
    "Pluck": dict(ampAttack=1, ampDecay=185, ampSustain=.24),
    "Stab": dict(ampRelease=65, ampSustain=.23, fltDecay=142),
    "Strike": dict(ampAttack=2, fltAttack=3, fltEnvAmt=.61),
    "Hammer": dict(fltDecay=110, fltEnvAmt=.67, odd=-.78),
    "Felt": dict(ampAttack=49, tilt=-.7),
    "Needle": dict(ampAttack=1, prism=.13, resonance=.73),
    "Decay": dict(ampDecay=2550, fltDecay=1250, ampRelease=1210),
    "Ring": dict(ampRelease=4210, ampDecay=3600, echoMix=.44),
    "Tail": dict(ampRelease=5260, echoMix=.55, echoFeedback=.56),
    "Gasp": dict(breath=.87, grain=.29),
    "Sand": dict(breath=.72, grain=.96),
    "Static": dict(breath=.91, detune=44, width=.89),
    "Mist": dict(breath=.73, chorusMix=.65),
    "Air": dict(breath=.63, highpass=580),
    "Vapor": dict(breath=.89, tilt=.42),
    "Clear": dict(breath=0, prism=0, detune=0),
    "Throat": dict(formantMix=.97, formant=.79, focus=.69),
    "Siren": dict(formant=.51, formantMix=.93, tilt=.41),
    "Mouth": dict(formant=.02, formantMix=.98, focus=.82),
    "Hum": dict(formant=.99, formantMix=.94, tilt=-.3),
    "Jaw": dict(formant=.29, formantMix=.89, shape=.08),
    "Keel": dict(subLevel=.88, tilt=-.58),
    "Float": dict(subLevel=.03, width=.94, chorusMix=.61),
    "Tide": dict(advection=.95, phaserMix=.78, phaserRate=.48),
    "Bend": dict(advection=.99, stretch=.19),
    "Boil": dict(advection=.96, viscosity=.84, breath=.66),
    "Erode": dict(advection=.03, viscosity=.93, odd=-.87),
    "Curl": dict(phase=.68, ripple=.95, advection=.89),
    "Chisel": dict(advection=.02, ripple=.95, phase=.22),
    "Quake": dict(phaserMix=.98, phaserRate=4.6, phaserSpacing=.8),
    "Sweep": dict(phaserMix=.97, phaserSpacing=.15, phaserRate=.83),
    "Notch": dict(phaserMix=.98, phaserOffset=.37, phaserSpacing=.61),
    "Rotor": dict(orbit=2.8, width=.99, chorusMix=.49),
    "Still": dict(motion=0, phaserMix=.01, width=.06),
    "Mono": dict(width=0, chorusMix=0, echoMix=0),
    "Glass": dict(shape=.75, prism=.18, tilt=.52),
    "Halo": dict(chorusMix=.82, echoMix=.5),
    "Wash": dict(echoMix=.68, echoDiffusion=.86, chorusMix=.74),
    "Dub": dict(echoMix=.63, echoFeedback=.73, echoDamp=.62),
    "Shore": dict(echoMix=.72, echoFeedback=.51, echoDiffusion=.08),
    "Near": dict(echoMix=0, chorusMix=.01, width=.21),
    "Width": dict(width=.98, chorusMix=.78, chorusDepth=.78),
    "Room": dict(echoMix=.6, echoFeedback=.58, chorusMix=.54),
    "Blur": dict(chorusMix=.76, chorusRate=2.47, detune=22),
    "Flare": dict(tilt=.59, prism=.13),
    "Peel": dict(odd=.97, tilt=.61),
    "Crest": dict(tilt=.72, advection=.84),
    "Vessel": dict(formantMix=.9, formant=.62),
    "Blade": dict(tilt=.71, ripple=.91),
    "Twang": dict(tilt=.61, stretch=.19),
    "Tremor": dict(phase=.65, ripple=.95, prism=.21),
    "Slant": dict(tilt=-.61, stretch=.16),
    "Hiss": dict(breath=.66, tilt=.71),
    "Anchor": dict(orbit=0, width=.01),
    "Vanish": dict(width=.03, cutoff=1050),
    "Shimmer": dict(prism=.17, echoMix=.65, chorusMix=.79),
    "Unison": dict(detune=33, chorusMix=.83),
    "Tunnel": dict(phaserMix=.94, echoMix=.67, echoFeedback=.53),
    "Hall": dict(echoMix=.77, echoFeedback=.45, echoDiffusion=.98),
}

# Depth of a route at +100%, in the destination's units or octaves as in params.h.
OCTAVES = dict(cutoff=6, highpass=6, ampAttack=3, ampDecay=2.5, ampRelease=3, fltAttack=3, fltDecay=2.5, chorusRate=2)
UNITS = dict(odd=1.6, tilt=1.6, detune=40, ampSustain=.85, phaserRate=5, orbit=3, echoMix=.9,
             echoFeedback=.8, echoDamp=.85, echoDiffusion=.9, chorusMix=.9, chorusDepth=.85)
# Delay the onset of dissonance while retaining fine control at the tonal end of the dial.
BOW = [[0, 0, 0, "smooth"], [.5, .34, 0, "smooth"], [1, 1, 0, "smooth"]]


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
            if abs(depth) < .015:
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
    destinations = {p["id"] for p in specs["parameters"]
                    if p["kind"] == "continuous" and p["section"] != "Macros"
                    and p["id"] not in {"octave", "ceiling"}}
    sys.exit(main(PRESETS, lambda stem, patch: assign(patch, bank[stem]),
                  table=bank, slots=32, free=4, exact=True, dests=destinations))
