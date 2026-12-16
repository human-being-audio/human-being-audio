#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Author Soliton's sounds, their performance gestures and their host program order."""
from __future__ import annotations

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import dumps, macro_problems, non_clamping_dir, rest, route  # noqa: E402  # standalone CLI bootstrap

BASE = {}
rest(BASE)
BASE.update(
    shape=.25, tilt=0, odd=0, detune=2, subLevel=.51, width=.61, position=0, importMix=0,
    advection=.18, viscosity=.09, prism=0, stretch=0, breath=.015, grain=.29, ripple=.12, phase=.25,
    cutoff=4700, resonance=.22, highpass=20, fltEnvAmt=.18, phaserMix=0, phaserRate=.24, phaserOffset=.1,
    phaserSpacing=.45, ampAttack=5, ampDecay=720, ampSustain=.62, ampRelease=440,
    fltAttack=3, fltDecay=385, fltSustain=.15, fltRelease=480,
    modAttack=2, modDecay=230, modSustain=0, modRelease=340,
    scanRate=.25, scanDepth=1, motion=1, velToAmp=.69,
    echoMix=.14, echoTime=375, echoFeedback=.32, echoDiffusion=.46, chorusMix=.14,
    chorusDepth=.51, chorusRate=.53, formant=.25, focus=.38, formantMix=0, orbit=.04,
    voiceMode="Poly", glideMode="Legato", glideMs=55, bendRange="±2 st", octave=0, echoSync=True,
    echoDiv="1/8D", echoDamp=.38, limit=True, ceiling=-.5, mod1On=True, mod1Rate="2 bars", mod1Shape="Sine",
)

FAMILIES = {
    "Keys": dict(ampDecay=1830, ampSustain=.19, ampRelease=950, velToAmp=.86, fltEnvAmt=.38,
                 cutoff=2160, fltSustain=.03, chorusMix=.22, echoMix=.18),
    "Bass": dict(voiceMode="Mono", ampAttack=3, ampSustain=.79, ampRelease=118, velToAmp=.39,
                 subLevel=.74, width=.42, echoMix=.02, chorusMix=.07, cutoff=1200, fltDecay=245,
                 mod1Rate="1/2"),
    "Leads": dict(voiceMode="Legato", ampSustain=.82, ampRelease=253, echoMix=.29, glideMs=78,
                  velToAmp=.48, bendRange="±12 st", echoFeedback=.41, mod1Rate="1 bar"),
    "Pads": dict(ampAttack=430, ampRelease=3650, ampSustain=.8, fltAttack=810, fltDecay=2730,
                 fltSustain=.46, fltRelease=2150, chorusMix=.32, echoMix=.34, echoDiffusion=.87, echoFeedback=.52,
                 echoDiv="1/4D", detune=8, width=.86, subLevel=.32, mod1Rate="8 bars"),
    "Plucks": dict(ampAttack=2, ampDecay=346, ampSustain=.06, ampRelease=340, cutoff=1800,
                   fltEnvAmt=.56, fltDecay=154, fltSustain=0, echoMix=.23, echoFeedback=.42,
                   mod1Rate="1 bar"),
    "Bells": dict(ampAttack=2, ampDecay=2940, ampSustain=.03, ampRelease=2180, fltDecay=1260,
                  fltSustain=.11, echoMix=.2, echoDiffusion=.78, subLevel=.35, shape=.53),
    "Voices": dict(shape=.96, formantMix=.8, focus=.63, subLevel=.32, ampAttack=127, ampRelease=1260,
                   breath=.19, width=.75, fltAttack=137, echoMix=.25, echoDiv="1/4", chorusMix=.24,
                   mod1Rate="4 bars"),
    "Winds": dict(voiceMode="Legato", ampAttack=43, ampSustain=.85, ampRelease=285,
                  fltAttack=94, breath=.23, grain=.34, echoMix=.18, modAttack=2, modDecay=96),
    "Pulses": dict(ampAttack=11, ampRelease=180, ampSustain=.94, fltEnvAmt=0, subLevel=.25, echoMix=.16,
                   mod1Rate="1 bar", echoDiv="1/8", chorusMix=.08),
    "Textures": dict(ampAttack=225, ampRelease=2610, fltAttack=360, fltRelease=1630,
                     subLevel=.16, width=.87, echoMix=.35, echoDiffusion=.86, echoFeedback=.53,
                     mod1Rate="4 bars", mod1Shape="Drift"),
}

# Wheel, per-note pressure, slide and a velocity-sensitive attack.
TOUCH = {
    "mallet": (("advection", .52), ("tilt", .32), ("odd", .4), ("prism", .06)),
    "felt": (("chorusMix", .54), ("cutoff", .33), ("tilt", .32), ("breath", .28)),
    "reed": (("breath", .54), ("tilt", .24), ("shape", .28), ("ripple", .55)),
    "glass": (("prism", .24), ("breath", .41), ("advection", .36), ("tilt", .31)),
    "throat": (("formant", .38), ("focus", .34), ("tilt", .35), ("advection", .28)),
    "snarl": (("cutoff", .44), ("advection", .47), ("phase", .46), ("tilt", .31)),
    "lift": (("tilt", .4), ("prism", .13), ("odd", .46), ("cutoff", .34)),
    "storm": (("phaserMix", .67), ("detune", .42), ("stretch", .17), ("breath", .46)),
    "swing": (("motion", -.92), ("cutoff", .26), ("shape", .39), ("ripple", .34)),
    "mist": (("echoMix", .39), ("breath", .44), ("shape", .36), ("prism", .09)),
}


def expression(source, params, control):
    key, depth = control
    # A full press opens a dark patch. A bright patch can sweep back into shadow.
    if key == "cutoff" and params[key] * 2 ** (6 * depth) > 20000:
        depth = non_clamping_dir(math.log2(params[key]), math.log2(20), math.log2(20000), 6, depth)
    elif key in {"advection", "phaserMix", "focus", "formant", "breath"} and params[key] + depth > 1:
        depth = non_clamping_dir(params[key], 0, 1, 1, depth)
    return route(source, key, round(depth, 4))


def sound(name, group, moves, touch, lfo, *, curve=(), drift=None, **settings):
    params = BASE | FAMILIES[group] | settings
    wheel, pressure, slide, attack = TOUCH[touch]
    routes = [expression("Wheel", params, wheel), expression("Pressure", params, pressure), route("Slide", *slide),
              route("Mod Env", *attack, via="Velocity"), route("Mod 1", *lfo)]
    preset = dict(format="soliton-preset", version=1, name=name, category=group, params=params, modMatrix=routes)
    if curve:
        params["mod1Shape"] = "Custom"
        preset["mod1Curve"] = [[i / len(curve), v, 0, "smooth"] for i, v in enumerate(curve)]
    if drift:
        params.update(mod2On=True, mod2Rate="8 bars", mod2Shape="Drift")
        routes.append(route("Mod 2", *drift))
    return preset, moves.split()


BANK = [
    sound("Tidal Glass", "Keys", "Shade Chime Tide Reed Gasp Rotor Ring Shore", "mallet", ("phase", .22),
          outputGain=-8.6, shape=.58, tilt=-.12, odd=.12, prism=.017, advection=.23, ripple=.53, width=.78, cutoff=2550,
          ampAttack=7, ampDecay=2120, ampRelease=1450, orbit=.11, phaserMix=.17, echoMix=.25, echoDiffusion=.75,
          drift=("advection", .14)),
    sound("Felt and Wire", "Keys", "Glint Hammer Hollow Mist Blade Scatter Pluck Room", "felt", ("detune", .072),
          outputGain=-9.8, shape=.08, tilt=-.34, detune=4, ampAttack=11, ampRelease=620, cutoff=1170, breath=.07, fltDecay=230,
          subLevel=.64, echoMix=.06, chorusMix=.07),
    sound("After Hours", "Keys", "Velvet Flare Flint Gasp Notch Rotor Tail Dub", "reed", ("phaserOffset", .35),
          outputGain=-6.9, shape=.21, odd=.37, width=.52, cutoff=1730, resonance=.41, ampSustain=.42, phaserMix=.59, phaserRate=.31,
          echoMix=.13, fltDecay=460, formantMix=.28, formant=.82),
    sound("Pocket Organ", "Keys", "Bite Blade Choir Sweep Warp Still Pluck Blur", "lift", ("odd", .07),
          outputGain=-10.0, shape=.24, odd=.65, viscosity=.02, advection=.02, ampSustain=.95, ampRelease=115, fltEnvAmt=.02,
          cutoff=4800, orbit=2.3, chorusMix=.34, echoMix=.03, detune=0),
    sound("Meteor Shower", "Keys", "Dusk Pearl Static Spring Mouth Boil Felt Halo", "glass", ("prism", .012),
          outputGain=-5.8, shape=.77, prism=.055, subLevel=.33, tilt=-.03, ampDecay=810, ampSustain=.05, cutoff=6300, echoMix=.35,
          echoFeedback=.56, echoDiv="1/8T", phaserMix=.34),
    sound("Night School", "Keys", "Blaze Chime Pipe Throat Scatter Tide Strike Width", "felt", ("cutoff", .08),
          outputGain=-9.2, shape=.31, odd=-.37, tilt=-.21, cutoff=1470, ampDecay=2270, ampRelease=815, fltEnvAmt=.17, chorusRate=.28,
          echoSync=False, echoTime=106, echoDamp=.72, echoMix=.12, formant=.13, formantMix=.16),
    sound("Boardwalk", "Keys", "Smoke Steel Air Hollow Curl Quake Decay Hall", "mallet", ("advection", .19),
          outputGain=-7.0, shape=.45, advection=.42, ripple=.72, phase=.57, cutoff=3540, highpass=192, ampSustain=.1, ampDecay=570,
          ampRelease=420, fltDecay=240, chorusMix=.1, echoMix=.11),
    sound("Blue Enamel", "Keys", "Sunrise Chime Throat Frost Slant Float Hammer Room", "throat", ("formant", .24),
          outputGain=-9.1, shape=.89, formant=.27, formantMix=.51, ampAttack=14, ampDecay=3120, tilt=-.36, prism=.013,
          breath=.1, fltAttack=86, resonance=.51, echoMix=.26, echoDiv="1/4T"),
    sound("Spring Return", "Keys", "Shade Bend Blade Sand Sweep Choir Ring Mono", "storm", ("phaserSpacing", .27),
          outputGain=-6.5, shape=.11, tilt=.08, stretch=.04, odd=.28, cutoff=3260, fltEnvAmt=.42, ampDecay=820, ampSustain=.33,
          phaserMix=.73, phaserRate=.58, chorusMix=.08, echoSync=False, echoTime=94, echoFeedback=.61),
    sound("Saltwater Piano", "Keys", "Chalk Warp Pipe Mouth Tide Flint Stab Shore", "felt", ("shape", .13),
          outputGain=-9.9, shape=.42, advection=.45, tilt=-.28, fltEnvAmt=.21, ampAttack=17, ampRelease=1560, highpass=102,
          echoMix=.31, echoDamp=.63, chorusDepth=.79, drift=("detune", .08)),

    sound("Pressure Hull", "Bass", "Blaze Splinter Jaw Erode Quake Sand Stab Width", "snarl", ("cutoff", .27),
          outputGain=-6.8, shape=.07, odd=.27, tilt=.12, ripple=.83, phase=.49, advection=.74, cutoff=690, resonance=.68,
          phaserMix=.48, mod1Rate="1 bar", curve=(1, -.56, -.3, .72, -.8, .4, -.66, -.4)),
    sound("Zero Crossing", "Bass", "Glint Hiss Bend Mist Curl Rotor Decay Dub", "lift", ("advection", .1),
          outputGain=-9.4, voiceMode="Legato", shape=.18, tilt=-.49, subLevel=.94, width=.08, detune=0, advection=.12,
          cutoff=345, ampAttack=9, glideMs=116, fltEnvAmt=.06, ampSustain=.94, mod1Rate="4 bars"),
    sound("Rivet Gun", "Bass", "Dusk Reed Spring Boil Notch Float Ring Shore", "storm", ("phase", .44),
          outputGain=-5.3, shape=.63, tilt=.33, prism=.12, ripple=.92, phase=.47, mod1Shape="Ramp Up", mod1Rate="1/8",
          cutoff=3160, ampDecay=340, ampSustain=.47, phaserMix=.43, orbit=.38),
    sound("Snarling Dog", "Bass", "Bite Tin Throat Frost Sweep Keel Twang Blur", "snarl", ("formant", .42),
          outputGain=-5.6, shape=.36, formant=.46, formantMix=.88, focus=.76, cutoff=1700, resonance=.51, phaserMix=.34,
          ripple=.56, mod1Rate="1/4", mod1Feel="Triplet", advection=.56, glideMs=88),
    sound("Black Ice", "Bass", "Smoke Brass Melt Tide Static Rotor Pluck Tunnel", "glass", ("shape", .2),
          outputGain=-7.2, shape=.7, prism=.06, stretch=-.023, voiceMode="Legato", glideMs=157, mod1Rate="2 bars",
          cutoff=6400, highpass=157, width=.77, advection=.21, subLevel=.61, chorusMix=.31),
    sound("Rust Belt", "Bass", "Glint Chime Tremor Air Jaw Quake Stab Halo", "snarl", ("advection", .38),
          outputGain=-7.2, shape=.04, odd=-.59, viscosity=.43, advection=.44, tilt=-.16, cutoff=515, resonance=.66,
          fltEnvAmt=.48, fltDecay=175, mod1Shape="Triangle", phaserMix=.39, phaserRate=1.7),
    sound("Gravel Pit", "Bass", "Shade Blade Clear Quake Warp Mouth Decay Dub", "storm", ("breath", .29),
          outputGain=-6.1, shape=.29, tilt=.33, breath=.42, grain=.71, prism=.27, subLevel=.89, cutoff=2800, ampDecay=277,
          ampSustain=.36, echoDiv="1/8", mod1Rate="1/4", mod1Shape="Ramp Down"),
    sound("Coal Dust", "Bass", "Sunrise Steel Reed Gasp Bend Rotor Hammer Room", "reed", ("tilt", .09),
          outputGain=-8.2, shape=.95, tilt=-.37, formantMix=.62, formant=.89, cutoff=730, subLevel=.87, width=.25,
          voiceMode="Legato", glideMs=72, mod1Rate="2 bars", ampAttack=13, ampRelease=309),
    sound("Motorik", "Bass", "Blaze Flint Splinter Throat Sweep Still Ring Width", "swing", ("cutoff", .42),
          outputGain=-7.9, shape=.18, odd=.41, cutoff=715, fltEnvAmt=.06, resonance=.77, advection=.31,
          mod1Rate="1/2", curve=(.84, -.85, .5, -.68, .94, -.46, .19, -.7), echoMix=.09),
    sound("Overpressure", "Bass", "Velvet Chime Chisel Vapor Jaw Scatter Felt Shore", "snarl", ("ripple", .4),
          outputGain=-6.1, shape=.89, tilt=.33, ripple=.48, phase=.82, cutoff=4850, resonance=.52, subLevel=.64,
          advection=.84, width=.72, detune=12, phaserMix=.62, mod1Rate="1/4", mod1Feel="Dotted"),

    sound("Ribbon Cable", "Leads", "Shade Steel Choir Curl Air Rotor Pluck Halo", "snarl", ("ripple", .22),
          outputGain=-6.4, shape=.12, odd=.21, ripple=.36, cutoff=6200, ampAttack=7, advection=.39, detune=7, glideMs=67),
    sound("Glass Cannon", "Leads", "Dusk Warp Tin Mouth Static Tide Hammer Shimmer", "storm", ("phaserOffset", .29),
          outputGain=-4.4, shape=.72, prism=.11, tilt=-.08, subLevel=.33, width=.78, fltDecay=274, phaserMix=.58,
          echoDiv="1/8", glideMs=47, mod1Shape="Ramp Down"),
    sound("Sun Dog", "Leads", "Blaze Pipe Chime Notch Sand Float Ring Shore", "reed", ("formant", .18),
          outputGain=-5.8, shape=.19, tilt=-.25, odd=-.24, formantMix=.55, formant=.41, cutoff=2050, fltAttack=92,
          resonance=.48, ampAttack=33, glideMs=116, echoDiv="1/4"),
    sound("Flashbulb", "Leads", "Velvet Spring Choir Chisel Gasp Quake Felt Unison", "glass", ("tilt", .13),
          outputGain=-4.3, shape=.51, advection=.59, highpass=260, tilt=.42, subLevel=.37, voiceMode="Poly",
          ampDecay=524, ampSustain=.56, orbit=.92, echoDiv="1/16", echoDamp=.18),
    sound("Distant Traffic", "Leads", "Glint Hollow Frost Tide Clear Jaw Blade Near", "mist", ("shape", .12),
          outputGain=-5.8, shape=.62, formantMix=.44, tilt=-.31, prism=.13, breath=.46, grain=.74, glideMs=175,
          ampAttack=67, ampRelease=1130, width=.88, chorusMix=.51, echoMix=.46, echoFeedback=.65),
    sound("Velour Rope", "Leads", "Bite Pearl Bend Peel Gasp Sweep Stab Wash", "throat", ("odd", .22),
          outputGain=-3.1, shape=.94, tilt=-.18, formant=.1, formantMix=.89, focus=.65, cutoff=2730, ampAttack=25,
          ampRelease=462, resonance=.36, detune=3, echoDiv="1/8T"),
    sound("Gum Drop", "Leads", "Smoke Splinter Reed Erode Mouth Rotor Decay Dub", "snarl", ("phase", .38),
          outputGain=-4.3, shape=.34, advection=.54, ripple=.84, phase=.48, cutoff=970, fltEnvAmt=.71, fltDecay=208,
          resonance=.79, ampAttack=1, ampDecay=480, ampSustain=.31, glideMs=94, echoMix=.16),
    sound("Hold Music", "Leads", "Sunrise Melt Air Throat Curl Quake Ring Room", "felt", ("width", .21),
          outputGain=-4.8, shape=.22, width=.33, odd=-.38, cutoff=1820, highpass=490, subLevel=.2, chorusMix=.29,
          chorusRate=1.21, echoSync=False, echoTime=144, echoMix=.1, resonance=.54),
    sound("Wireframe", "Leads", "Dusk Pipe Gasp Warp Boil Throat Hammer Mono", "glass", ("prism", .028),
          outputGain=-5.4, shape=.43, prism=.062, ripple=.45, tilt=.18, phaserMix=.67, phaserRate=.91, ampAttack=11,
          width=.95, detune=14, orbit=.52, chorusMix=.24, echoDiv="1/4T"),
    sound("Velodrome", "Leads", "Chalk Flint Tin Still Sweep Siren Pluck Blur", "swing", ("cutoff", .29),
          outputGain=-5.7, shape=.08, odd=.27, cutoff=1570, resonance=.49, advection=.66, mod1Rate="1/2",
          curve=(1, -.45, .39, -.77, .96, .05, -.68, -.3), phaserMix=.24, glideMs=39),

    sound("Fathom Five", "Pads", "Glint Steel Vessel Blade Gasp Vanish Strike Shimmer", "mist", ("formant", .22),
          outputGain=-7.5, shape=.83, tilt=-.33, formantMix=.5, ampAttack=820, cutoff=1550, orbit=.17,
          phaserMix=.33, phaserRate=.06, mod1Rate="16 bars", drift=("shape", .13)),
    sound("Dust Jacket", "Pads", "Bite Tin Bend Choir Clear Still Hammer Tunnel", "felt", ("tilt", .12),
          outputGain=-9.0, shape=.27, breath=.51, grain=.63, tilt=-.27, detune=17, cutoff=2100, ampAttack=265,
          ampRelease=2010, width=.7, chorusMix=.13, echoDamp=.67, drift=("advection", .22)),
    sound("Solar Wind", "Pads", "Shade Mouth Vessel Melt Sweep Static Stab Near", "storm", ("advection", .32),
          outputGain=-9.2, shape=.73, tilt=.12, prism=.047, advection=.47, ampAttack=1250, ampRelease=5170, highpass=325,
          echoMix=.46, orbit=.23, mod1Rate="16 bars", drift=("phase", .28), ripple=.59),
    sound("Quiet Car", "Pads", "Blaze Pearl Air Curl Spring Rotor Pluck Halo", "reed", ("width", .34),
          outputGain=-8.4, shape=.14, width=.48, odd=.62, subLevel=.48, tilt=-.46, ampAttack=164, cutoff=930, echoMix=.09,
          chorusMix=.16, fltEnvAmt=.24, ampRelease=1590, echoDiv="1/8"),
    sound("Blue Supergiant", "Pads", "Velvet Chime Slant Quake Static Throat Felt Mono", "glass", ("stretch", .026),
          outputGain=-8.9, shape=.94, subLevel=.14, highpass=316, tilt=.15, prism=.09, detune=12, width=.99, echoMix=.48,
          ampAttack=71, ripple=.53, orbit=.38, mod1Rate="4 bars"),
    sound("Fluorescence", "Pads", "Smoke Scatter Hollow Siren Sweep Tide Hammer Blur", "mallet", ("shape", .29),
          outputGain=-9.2, shape=.49, advection=.36, odd=-.32, breath=.04, tilt=.07, ampAttack=360, fltEnvAmt=-.22,
          cutoff=7210, fltAttack=1430, fltDecay=3510, drift=("odd", .31)),
    sound("Rain on Tin", "Pads", "Sunrise Pipe Warp Mouth Clear Still Strike Wash", "storm", ("grain", .41),
          outputGain=-9.5, shape=.51, breath=.67, grain=.48, detune=29, prism=.19, stretch=.07, tilt=-.25, cutoff=3670,
          width=.86, chorusMix=.09, echoMix=.22, mod1Shape="Drift", mod1Rate="2 bars"),
    sound("Linen Sky", "Pads", "Chalk Glass Tin Throat Boil Notch Needle Anchor", "felt", ("phaserOffset", .4),
          outputGain=-8.8, shape=.03, tilt=-.33, odd=.25, subLevel=.52, cutoff=2100, ampAttack=1750, fltAttack=2700,
          phaserMix=.51, phaserRate=.054, echoMix=.2, mod1Rate="16 bars", drift=("tilt", .15)),
    sound("Paper Lanterns", "Pads", "Dusk Frost Reed Erode Siren Anchor Stab Shimmer", "lift", ("phase", .4),
          outputGain=-9.3, shape=.68, ripple=.87, phase=.49, cutoff=4650, ampAttack=115, ampRelease=2380, fltAttack=51,
          mod1Shape="Triangle", mod1Rate="1 bar", echoDiv="1/8D", echoMix=.24, subLevel=.24),
    sound("Soft Focus", "Pads", "Blaze Chime Tide Jaw Vapor Still Stab Width", "mist", ("formant", .32),
          outputGain=-8.4, shape=.98, formant=.59, formantMix=.68, focus=.23, width=.55, tilt=-.28, breath=.17,
          cutoff=1930, chorusMix=.17, echoFeedback=.42, mod1Rate="32 bars", drift=("cutoff", .18)),

    sound("Pear Drops", "Plucks", "Shade Steel Hollow Tide Air Hammer Decay Dub", "mallet", ("shape", .09),
          outputGain=-1.4, shape=.45, cutoff=2870, ampDecay=470, ampRelease=525, prism=.018, subLevel=.48,
          echoMix=.3, echoDiv="1/8D", phaserMix=.17, highpass=145),
    sound("Toy Koto", "Plucks", "Bite Jaw Tin Bend Sand Notch Felt Width", "reed", ("odd", .16),
          outputGain=-2.4, shape=.28, advection=.06, viscosity=.01, odd=.43, cutoff=1340, resonance=.34,
          ampDecay=680, ampRelease=375, highpass=180, echoDiv="1/8", echoMix=.1),
    sound("Lockpick", "Plucks", "Velvet Pearl Spring Quake Mist Mouth Tail Halo", "storm", ("phase", .22),
          outputGain=0.9, shape=.68, prism=.28, tilt=-.08, ripple=.78, highpass=326, ampDecay=213, ampRelease=108, cutoff=4030,
          subLevel=.24, echoSync=False, echoTime=83, echoMix=.08),
    sound("Falling Stars", "Plucks", "Dusk Reed Warp Float Gasp Slant Decay Near", "glass", ("prism", .042),
          outputGain=-2.2, shape=.83, stretch=.047, prism=.082, cutoff=8200, tilt=-.08, ampAttack=7, ampSustain=.23,
          ampRelease=1120, echoMix=.48, echoDiv="1/4T", echoFeedback=.64, orbit=.95, width=.87),
    sound("Elastic Band", "Plucks", "Glint Chime Hollow Boil Sweep Rotor Ring Room", "snarl", ("cutoff", .19),
          outputGain=-0.9, shape=.06, odd=-.45, resonance=.71, ampDecay=390, fltDecay=217, cutoff=740, tilt=-.31,
          phase=.59, ripple=.44, echoDiv="1/16", echoMix=.09, chorusMix=.11),
    sound("Chop Shop", "Plucks", "Smoke Steel Choir Warp Tide Quake Tail Blur", "swing", ("ripple", .46),
          outputGain=1.8, shape=.19, tilt=.36, advection=.74, ripple=.52, phase=.69, cutoff=3220, ampDecay=190, ampRelease=120,
          echoMix=.09, mod1Rate="1/2", curve=(.8, -.25, .18, -.61, 1, -.7, .42, -.17)),
    sound("Pin Cushion", "Plucks", "Sunrise Pearl Air Erode Spring Throat Ring Wash", "felt", ("tilt", .08),
          outputGain=-2.0, shape=.31, odd=.53, advection=.11, breath=.09, tilt=-.34, cutoff=1590, ampAttack=13, ampDecay=530,
          fltEnvAmt=.23, fltAttack=21, ampRelease=277, subLevel=.57, echoMix=.12),
    sound("Arcade Token", "Plucks", "Shade Brass Warp Tremor Vapor Jaw Felt Hall", "lift", ("phaserSpacing", .25),
          outputGain=2.5, shape=.58, phaserMix=.78, phaserRate=2.4, width=.45, ampAttack=1, ampDecay=245, fltEnvAmt=.16,
          cutoff=4900, ripple=.62, mod1Rate="1/4", echoMix=.16, echoDiv="1/8T"),
    sound("Cork Pop", "Plucks", "Blaze Glass Reed Bend Sand Notch Ring Shore", "mallet", ("advection", .18),
          outputGain=-0.1, shape=.08, odd=-.23, advection=.23, ampDecay=140, ampRelease=128, resonance=.81, cutoff=690,
          fltDecay=77, tilt=-.16, subLevel=.76, width=.28, echoMix=.04),
    sound("Pearl Diver", "Plucks", "Chalk Tin Melt Choir Curl Sweep Tail Mono", "mist", ("formant", .2),
          outputGain=-3.1, shape=.48, formant=.36, formantMix=.52, tilt=-.31, ampAttack=8, ampDecay=760, ampRelease=850,
          cutoff=1450, echoMix=.39, echoDiv="1/4D", echoDiffusion=.79, chorusMix=.33, width=.96),

    sound("Bell Buoy", "Bells", "Shade Pipe Melt Boil Hum Sweep Stab Near", "glass", ("advection", .15),
          outputGain=-5.6, shape=.51, ripple=.54, advection=.26, prism=.13, tilt=.07, orbit=.38, ampRelease=3270,
          echoMix=.42, echoDiv="1/4D", echoFeedback=.55),
    sound("Copper Bowl", "Bells", "Glint Hollow Frost Quake Mouth Air Hammer Halo", "mallet", ("tilt", .11),
          outputGain=-6.9, shape=.45, tilt=-.3, cutoff=2190, fltEnvAmt=.43, stretch=-.086, ampAttack=12, ampDecay=4500,
          ampRelease=3870, chorusMix=.09, subLevel=.56),
    sound("Glockenspiel", "Bells", "Dusk Reed Sand Bend Curl Choir Felt Wash", "felt", ("phase", .17),
          outputGain=-3.8, shape=.64, ripple=.48, tilt=.07, highpass=460, subLevel=.48, prism=.029, cutoff=8200,
          ampDecay=1650, ampRelease=1170, chorusMix=.02, echoMix=.1),
    sound("Ice Shelf", "Bells", "Velvet Chime Clear Peel Throat Vanish Pluck Near", "storm", ("prism", .048),
          outputGain=-5.5, shape=.8, prism=.26, breath=.27, detune=23, tilt=.11, width=.97, echoMix=.24, echoDiv="1/4",
          highpass=390, ampAttack=34, ampRelease=4580, drift=("odd", .21)),
    sound("Bamboo Temple", "Bells", "Flare Warp Siren Static Tide Erode Felt Width", "reed", ("odd", .12),
          outputGain=-1.6, shape=.23, odd=.38, tilt=-.24, advection=.12, cutoff=1530, ampAttack=4, ampDecay=830,
          ampRelease=540, fltEnvAmt=.46, fltDecay=260, width=.32, echoMix=.16),
    sound("Lift Chimes", "Bells", "Smoke Spring Hollow Boil Notch Jaw Stab Hall", "lift", ("detune", .24),
          outputGain=-4.1, shape=.56, advection=.48, detune=14, phase=.66, cutoff=5400, highpass=220, ampAttack=7,
          ampDecay=1470, ampRelease=1580, echoMix=.15, echoDiv="1/8T"),
    sound("Rim of the Sun", "Bells", "Shade Tremor Choir Bend Gasp Vanish Felt Mono", "storm", ("phaserMix", .22),
          outputGain=-2.3, shape=.96, tilt=.23, prism=.09, subLevel=.17, highpass=345, phaserMix=.4, phaserRate=.78,
          ampDecay=3210, width=.88, echoMix=.31, chorusMix=.36),
    sound("Shipyard", "Bells", "Bite Reed Mist Mouth Warp Still Strike Room", "glass", ("stretch", .075),
          outputGain=-5.9, shape=.37, stretch=-.21, prism=.3, tilt=-.23, cutoff=1340, formantMix=.36, formant=.65,
          subLevel=.58, ampAttack=29, ampRelease=2770, echoDamp=.63),
    sound("Pink Quartz", "Bells", "Dusk Scatter Choir Erode Sand Sweep Felt Halo", "mallet", ("ripple", .28),
          outputGain=-3.9, shape=.74, odd=.16, tilt=-.06, ripple=.66, advection=.21, cutoff=7800, width=.85, orbit=.21,
          ampDecay=1830, ampRelease=1430, echoDiffusion=.92),
    sound("Temple Steps", "Bells", "Glint Tin Chime Throat Static Rotor Ring Blur", "felt", ("cutoff", .18),
          outputGain=-2.8, shape=.08, odd=.32, tilt=-.34, prism=.048, cutoff=2170, resonance=.55, subLevel=.53,
          ampDecay=920, ampRelease=715, echoMix=.17, echoDiv="1/8", echoFeedback=.57),

    sound("Antiphon", "Voices", "Dusk Spring Chime Quake Mouth Clear Pluck Halo", "throat", ("formant", .31),
          outputGain=-4.1, formant=.6, formantMix=.92, focus=.74, tilt=.15, ampAttack=227, ampRelease=2580,
          phaserMix=.24, orbit=.16, drift=("shape", .16)),
    sound("Whisper Room", "Voices", "Blaze Warp Flare Clear Jaw Vanish Needle Near", "mist", ("breath", .18),
          outputGain=-5.9, shape=.79, breath=.73, grain=.41, formant=.12, tilt=-.19, subLevel=.16, highpass=215,
          chorusMix=.37, echoMix=.47, width=.94, ampAttack=341, ampRelease=2210),
    sound("Vowel Shift", "Voices", "Shade Pearl Spring Static Siren Still Pluck Tunnel", "swing", ("formant", .48),
          outputGain=-6.3, shape=.42, formant=.5, formantMix=.96, focus=.8, ampAttack=21, ampRelease=412,
          mod1Rate="1 bar", curve=(-.98, -.62, .72, .61, -.54, -.9, .43, .99), echoMix=.12),
    sound("Boy Soprano", "Voices", "Smoke Brass Tin Melt Hum Sweep Hammer Width", "felt", ("tilt", .1),
          outputGain=-8.1, shape=.28, odd=.52, formant=.48, focus=.49, detune=1, subLevel=.61, ampAttack=64,
          width=.31, breath=.07, echoMix=.17, ampRelease=835),
    sound("Humming Wires", "Voices", "Glint Glass Pipe Tide Static Mouth Stab Room", "lift", ("phase", .24),
          outputGain=-7.4, shape=.14, ripple=.7, formant=.92, formantMix=.75, focus=.42, tilt=-.42, breath=.08,
          cutoff=2730, ampAttack=212, width=.58, echoDiv="1/8T", echoMix=.18),
    sound("Choral Reef", "Voices", "Velvet Splinter Throat Slant Siren Anchor Strike Mono", "storm", ("shape", .21),
          outputGain=-5.0, shape=.71, formant=.07, tilt=.31, advection=.47, prism=.035, detune=11, width=.94,
          ampAttack=533, ampRelease=3100, mod1Rate="16 bars", drift=("formant", .19)),
    sound("Mouthpiece", "Voices", "Blaze Reed Spring Boil Throat Quake Tail Room", "throat", ("advection", .23),
          outputGain=-0.6, voiceMode="Legato", shape=.02, formant=.21, focus=.89, tilt=-.12, advection=.46, cutoff=1860,
          ampAttack=39, ampRelease=266, echoMix=.16, width=.32, glideMs=101, mod1Rate="1/2"),
    sound("Half Asleep", "Voices", "Bite Chime Clear Blade Tide Twang Needle Unison", "mist", ("formant", .16),
          outputGain=-8.1, shape=.89, formant=.76, focus=.34, formantMix=.65, breath=.48, detune=16, tilt=-.29, cutoff=1660,
          ampAttack=780, ampRelease=3790, mod1Rate="8 bars", drift=("advection", .23)),
    sound("Cathedral Door", "Voices", "Dusk Steel Gasp Peel Sweep Hum Felt Shimmer", "snarl", ("cutoff", .16),
          outputGain=-9.6, shape=.18, formant=.27, focus=.57, formantMix=.54, subLevel=.58, tilt=.26, cutoff=7260,
          ampAttack=47, ampSustain=.89, ampRelease=2330, echoMix=.28, echoDiffusion=.92),
    sound("Choir of One", "Voices", "Chalk Warp Slant Dusk Notch Float Stab Wash", "reed", ("odd", .23),
          outputGain=-1.5, voiceMode="Legato", shape=.93, formant=.63, focus=.78, subLevel=.52, width=.48, tilt=-.23,
          ampAttack=88, glideMs=165, phaserMix=.31, mod1Rate="1 bar"),

    sound("Tin Whistle", "Winds", "Shade Chime Pipe Clear Tide Rotor Hammer Halo", "reed", ("breath", .08),
          outputGain=-7.5, shape=.19, odd=.32, tilt=.25, subLevel=.73, advection=.09, breath=.34, ampAttack=24, ampRelease=147,
          cutoff=7200, highpass=284, width=.34, glideMs=47),
    sound("Redwood", "Winds", "Blaze Pearl Spring Mist Siren Notch Stab Room", "felt", ("shape", .08),
          outputGain=-4.1, shape=.26, odd=.52, tilt=-.31, formant=.8, formantMix=.46, breath=.15, cutoff=2240, ampAttack=82,
          ampRelease=483, chorusMix=.1, width=.4),
    sound("Muted Gold", "Winds", "Glint Steel Hollow Sand Jaw Crest Strike Dub", "throat", ("formant", .22),
          outputGain=-3.7, shape=.07, tilt=-.16, formantMix=.79, formant=.61, focus=.82, cutoff=2170, resonance=.63, breath=.07,
          fltAttack=215, ampAttack=76, glideMs=88, echoMix=.11),
    sound("Lava Lamp", "Winds", "Smoke Tin Frost Choir Sweep Rotor Pluck Blur", "lift", ("tilt", .28),
          outputGain=-4.0, shape=.34, tilt=-.05, odd=.38, ripple=.74, phase=.46, phaserMix=.32, phaserRate=.67, fltEnvAmt=-.33,
          cutoff=6200, glideMs=135, ampRelease=684, echoMix=.33),
    sound("Breath Control", "Winds", "Bite Pipe Warp Clear Mouth Tide Needle Shore", "storm", ("grain", .31),
          outputGain=-5.6, shape=.86, tilt=-.18, breath=.76, grain=.53, subLevel=.3, highpass=270, detune=9, cutoff=2790,
          ampAttack=114, ampRelease=418, width=.73, echoDiv="1/8"),
    sound("Clove", "Winds", "Sunrise Glass Tin Erode Gasp Throat Ring Wash", "snarl", ("cutoff", .13),
          outputGain=-6.8, shape=.27, odd=.26, tilt=-.26, advection=.07, cutoff=1860, resonance=.47, ampAttack=22, ampRelease=151,
          fltAttack=19, fltDecay=220, subLevel=.59, breath=.08),
    sound("Hot Air", "Winds", "Dusk Melt Reed Notch Clear Still Stab Mono", "glass", ("phase", .31),
          outputGain=-6.8, shape=.66, tilt=.07, breath=.51, ripple=.83, phase=.55, detune=14, highpass=480, cutoff=9500,
          width=.93, orbit=.35, ampAttack=128, ampRelease=831, chorusMix=.31),
    sound("Amber Horn", "Winds", "Glint Tin Chime Siren Air Quake Strike Width", "lift", ("advection", .21),
          outputGain=-7.1, shape=.04, tilt=-.27, subLevel=.62, advection=.32, breath=.06, cutoff=1690, fltEnvAmt=.52,
          fltAttack=184, ampAttack=92, width=.26, echoDiv="1/4D", echoMix=.12),
    sound("Borealis", "Winds", "Velvet Splinter Jaw Pipe Static Sweep Pluck Near", "mist", ("shape", .17),
          outputGain=-4.4, shape=.77, tilt=.08, prism=.036, formant=.7, formantMix=.53, width=.91, echoMix=.46, echoFeedback=.61,
          ampAttack=175, ampRelease=1410, chorusMix=.39, drift=("ripple", .29)),
    sound("Firebird", "Winds", "Smoke Pearl Curl Spring Throat Rotor Tail Hall", "reed", ("odd", .27),
          outputGain=-6.9, shape=.13, tilt=.09, advection=.46, cutoff=3870, resonance=.72, ampAttack=6, fltAttack=5,
          fltEnvAmt=.41, ampRelease=104, detune=4, mod1Rate="1/4", echoMix=.12),

    sound("Tripwire", "Pulses", "Shade Spring Tin Sand Throat Still Tail Halo", "swing", ("cutoff", .42),
          outputGain=-3.7, shape=.32, cutoff=2330, resonance=.67, ripple=.46, phase=.18,
          curve=(1, -.8, .15, -.82, .62, .31, -.67, -.91, .91, -.85, .36, -.76, .84, -.67, .4, -.96)),
    sound("Five Against Four", "Pulses", "Bite Chime Slant Air Sweep Jaw Decay Dub", "lift", ("tilt", .59),
          outputGain=-1.9, shape=.07, tilt=-.14, advection=.23, cutoff=2940, phaserMix=.35, phaserRate=.53,
          curve=(.92, -.76, .56, -.83, .66, -.41, .97, -.65, .41, -.84), echoDiv="1/8D"),
    sound("Dotted Line", "Pulses", "Dusk Steel Clear Tin Tide Quake Stab Width", "storm", ("shape", .46),
          outputGain=-4.7, shape=.51, prism=.14, breath=.25, mod1Feel="Dotted", mod1Rate="1/2", highpass=172,
          curve=(-1, -.22, .74, .96, -.6, -.85, .03, .72), echoDiv="1/4T", echoMix=.22),
    sound("Clockwork Bird", "Pulses", "Glint Brass Melt Mist Mouth Still Needle Room", "swing", ("phase", .48),
          outputGain=-4.0, shape=.72, ripple=.95, phase=.49, tilt=-.31, formantMix=.45, formant=.82, mod1Rate="1/2",
          curve=(.72, -.91, .06, .43, -.77, -.61, .98, .28), drift=("cutoff", .26)),
    sound("Pulse Check", "Pulses", "Blaze Pearl Vessel Boil Warp Chisel Ring Shore", "snarl", ("phaserOffset", .43),
          outputGain=-2.3, shape=.16, tilt=-.19, cutoff=1570, subLevel=.49, phaserMix=.95, phaserOffset=.48, phaserRate=0,
          phaserSpacing=.62, curve=(.9, -.68, -.77, .38, -.41, .85, .94, -.97), echoMix=.06),
    sound("Breakwater", "Pulses", "Dusk Frost Tin Choir Clear Quake Felt Near", "glass", ("advection", .46),
          outputGain=-4.5, shape=.24, advection=.49, viscosity=.02, odd=.72, breath=.47, detune=16, width=.93,
          curve=(-.96, 1, .74, -.52, -.93, .48, -.86, .65), chorusMix=.41, echoMix=.39, echoFeedback=.62),
    sound("Liquid Morse", "Pulses", "Shade Hollow Splinter Gasp Throat Tide Stab Hall", "swing", ("cutoff", .49),
          outputGain=-4.5, shape=.54, tilt=.16, cutoff=1290, resonance=.81, subLevel=.17, mod1Rate="2 bars",
          curve=(1, -.95, .57, -.92, .6, .53, .9, -.82, .2, -.94, .65, .81, .62, -.85, .13, -.93)),
    sound("Stone Dance", "Pulses", "Sunrise Glass Slant Sand Siren Sweep Tail Blur", "snarl", ("odd", .54),
          outputGain=-2.3, shape=.05, tilt=-.32, odd=.04, advection=.11, cutoff=2130, mod1Rate="1/2", mod1Feel="Triplet",
          curve=(-1, .66, .93, -.82), phaserMix=.25, echoDiv="1/8T"),
    sound("Call Waiting", "Pulses", "Chalk Chime Warp Pipe Vanish Still Hammer Mono", "throat", ("formant", .47),
          outputGain=-1.2, shape=.92, formantMix=.94, formant=.49, focus=.81, tilt=-.29, width=.95, orbit=.67, echoMix=.32,
          curve=(.78, -.26, -.6, -.54, .19, .97, .76, -.28, -.97, -.29, -.86, .8)),
    sound("Hex Parade", "Pulses", "Velvet Reed Bend Quake Static Float Stab Dub", "swing", ("ripple", .51),
          outputGain=-3.4, shape=.79, tilt=.34, ripple=.48, phase=.72, subLevel=.45, highpass=216, mod1Rate="1/2",
          curve=(.99, -.1, -.86, .91, -.74, -.45), echoDiv="1/4T", drift=("phase", .27)),

    sound("Weather Station", "Textures", "Glint Hollow Warp Mouth Clear Slant Strike Near", "mist", ("grain", .42),
          outputGain=-8.9, shape=.93, breath=.76, grain=.47, tilt=-.37, detune=24, formantMix=.54, formant=.68,
          echoMix=.5, chorusMix=.38, ampAttack=870, ampRelease=3950, drift=("formant", .23)),
    sound("Dead Channel", "Textures", "Velvet Flint Chime Throat Notch Anchor Needle Shimmer", "storm", ("phaserRate", .23),
          outputGain=-4.2, shape=.06, highpass=720, tilt=.14, subLevel=.04, advection=.22, cutoff=7900, phaserMix=.81,
          phaserRate=1.31, breath=.32, grain=.83, ampAttack=31, echoSync=False, echoTime=137),
    sound("Rusted Halo", "Textures", "Smoke Vessel Spring Tremor Choir Clear Felt Near", "glass", ("stretch", .14),
          outputGain=-8.6, shape=.64, stretch=-.29, prism=.48, advection=.78, viscosity=.31, tilt=.18, detune=28,
          ampAttack=77, ampRelease=4330, orbit=.41, echoMix=.26, chorusMix=.17),
    sound("Bathysphere", "Textures", "Twang Steel Hollow Air Siren Quake Stab Width", "snarl", ("cutoff", .31),
          outputGain=-7.1, shape=.33, tilt=-.44, subLevel=.61, cutoff=740, resonance=.78, width=.41, ripple=.69,
          mod1Rate="8 bars", ampAttack=1240, ampRelease=3800, echoDamp=.79, drift=("phase", .37)),
    sound("Neon Fog", "Textures", "Shade Pearl Melt Still Clear Throat Stab Mono", "lift", ("advection", .34),
          outputGain=-6.5, shape=.78, tilt=.31, detune=18, prism=.06, advection=.41, grain=.26, breath=.47, width=.99,
          phaserMix=.36, orbit=.31, echoMix=.49, chorusMix=.44, mod1Rate="16 bars"),
    sound("Snow Radio", "Textures", "Bite Pipe Curl Frost Clear Mouth Strike Blur", "mist", ("breath", .21),
          outputGain=-7.2, shape=.51, tilt=-.26, highpass=514, cutoff=2490, breath=.72, grain=.91, echoMix=.24,
          echoDiv="1/8T", chorusRate=1.37, mod1Rate="1/2", drift=("odd", .39)),
    sound("Traffic Island", "Textures", "Dusk Reed Warp Jaw Vapor Sweep Pluck Vanish", "swing", ("prism", .11),
          outputGain=-8.6, shape=.4, prism=.12, detune=16, ripple=.58, phase=.41, tilt=.17, cutoff=6300, subLevel=.27,
          phaserMix=.32, phaserRate=1.07, ampAttack=124, mod1Rate="2 bars", curve=(-.85, .47, -.41, .98, .61, -.95)),
    sound("Old Aquarium", "Textures", "Chalk Tin Chime Tide Siren Rotor Hammer Near", "reed", ("phase", .46),
          outputGain=-6.7, shape=.23, tilt=-.31, formantMix=.55, formant=.84, cutoff=1870, ripple=.93, phase=.51,
          advection=.12, ampAttack=310, echoMix=.2, echoDiv="1/4D", drift=("shape", .23)),
    sound("Hypnagogia", "Textures", "Glint Chime Splinter Throat Mist Still Strike Near", "throat", ("formant", .43),
          outputGain=-5.2, shape=.94, tilt=-.28, formant=.51, focus=.71, formantMix=.86, cutoff=2150, ampAttack=910,
          echoMix=.51, echoFeedback=.52, chorusMix=.31, mod1Rate="16 bars", mod1Shape="Triangle", drift=("tilt", .19)),
    sound("Last Transmission", "Textures", "Velvet Vanish Scatter Tremor Mouth Clear Stab Near", "storm", ("shape", .41),
          outputGain=-8.7, shape=.55, tilt=.22, odd=-.32, prism=.36, stretch=.11, breath=.39, width=.97, highpass=350,
          cutoff=8200, orbit=.57, ampAttack=168, ampRelease=5510, echoMix=.28, mod1Rate="8 bars", drift=("prism", .14)),
]


def programs():
    for index, (preset, names) in enumerate(BANK):
        stem = f"{index:02}-{preset['name'].lower().replace(' ', '-')}"
        yield stem, preset, names


def write():
    from assign_macros import PRESETS, assign

    files = {}
    for stem, preset, names in programs():
        result = assign(preset, names)
        issues = macro_problems(result, slots=32, free=4)
        if issues:
            raise ValueError(f"{stem} {issues}")
        files[stem + ".json"] = dumps(result)
    if len(files) != 100 or len({tuple(names) for _, names in BANK}) != 100:
        raise ValueError("Design 100 programs, each with its own eight performance moves.")
    PRESETS.mkdir(exist_ok=True)
    for name, text in files.items():
        (PRESETS / name).write_text(text, encoding="utf-8")
    (PRESETS / "programs.txt").write_text("".join(f"{name}\n" for name in files), encoding="utf-8")


if __name__ == "__main__":
    write()
