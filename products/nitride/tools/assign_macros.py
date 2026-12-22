#!/usr/bin/env python3
"""Single source of truth for Nitride's 107 factory preset macros and expressive matrix routes.

Each category and preset gets tailored single-word macro names (<= 9 letters) with level-compensated
routes engineered so every macro moves the sound clearly across 0% -> 50% -> 100% travel without
exceeding +3 dB peak/RMS or leaving fewer than 4 free matrix slots out of 48.

Usage:
  python3 products/nitride/tools/assign_macros.py --rewrite
  python3 products/nitride/tools/assign_macros.py --check
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import Route, main, own_routes, rest, set_macros

PRESETS = Path(__file__).resolve().parent.parent / "presets"

CATEGORY_NAMES: dict[str, list[str]] = {
    "Init": ["Prism", "Morph", "Index", "Warp", "Drive", "Reso", "Release", "Space"],
    "Keys": ["Tone", "Scan", "Bell", "Bend", "Warmth", "Spark", "Release", "Space"],
    "Pads": ["Bloom", "Drift", "Shimmer", "Fold", "Body", "Color", "Tail", "Horizon"],
    "Plucks": ["Bright", "Glass", "Chime", "Edge", "Bite", "Ring", "Decay", "Echo"],
    "Leads": ["Cutoff", "Table", "Index", "Sync", "Grit", "Peak", "Glide", "Space"],
    "Bass": ["Open", "Morph", "Growl", "Fold", "Drive", "Sub", "Punch", "Width"],
    "Chords": ["Filter", "Wave", "Glass", "Bend", "Heat", "Phase", "Decay", "Dub"],
    "Textures": ["Prism", "Scan", "Index", "Warp", "Drive", "Motion", "Tail", "Cloud"],
}


CONTRAST_NAMES = {
    "Felt Dynamo": "Tone Hammer Tines Bend Velvet Spark Release Room",
    "Drawbar Honey": "Shade Stops Chorus Buzz Honey Click Tail Chapel",
    "Bottle Keys": "Open Shards Chime Tilt Kiss Tap Ring Glass",
    "Velour Tape": "Light Pulse Flutter Pinch Warmth Hiss Tail Hall",
    "Porch Clav": "Quack Fret Wire Wrap Bark Pick Pedal Slap",
    "Reed Cabinet": "Open Bore Air Curl Wood Key Tail Room",
    "Midnight Gong": "Dusk Alloy Strike Buzz Fire Mallet Damp Tide",
    "Pocket Arcade": "Shade Bits Pixels Flip Crunch Chip Release Echo",
    "Choir Loft": "Open Vowel Halo Bend Body Phase Rush Focus",
    "Slow Pan": "Glow Pulse Mist Roll Honey Swirl Rush Sea",
    "Ember Strings": "Light Horns Silk Tilt Heat Color Rise Room",
    "Weather Balloon": "Shade Wind Spark Fray Grain Still Rush Clear",
    "Ice Cathedral": "Shine Octaves Frost Wrap Glow Swirl Swell Vault",
    "Reversing Tide": "Crest Shear Mist Wake Foam Calm Rush Bay",
    "Last Train": "Light Stops Choir Tilt Steam Phase Swell Delay",
    "Bamboo Relay": "Open Bore Knock Buzz Bite Tap Hold Relay",
    "Tin Locket": "Dusk Alloy Chime Curl Heat Ring Bloom Echo",
    "Skip Rope": "Bright Fret Twang Pull Grit Pick Hang Bounce",
    "Quartz Rain": "Shade Air Icicle Tilt Dust Ring Bloom Rain",
    "Button Bass": "Open Teeth Donk Wrap Edge Tap Hold Dub",
    "Coin Fountain": "Spark Bits Ping Flip Bite Metal Hang Spray",
    "Silk Plectrum": "Light Width Wire Bend Heat Pick Sustain Echo",
    "Pirate Radio": "Open Sweep Screech Sync Fuzz Peak Slide Echo",
    "Candy Whistle": "Shine Glass Flute Bend Kiss Peak Glide Sky",
    "Brass Section": "Open Lip Snarl Tilt Heat Brash Swell Hall",
    "Talk Box": "Vowel Throat Choir Push Dirt Honk Slide Booth",
    "Copper Snake": "Open Peaks Venom Wrap Hiss Fang Slide Echo",
    "Velvet Square": "Light Pulse Silk Buzz Velvet Peak Glide Room",
    "Arc Welder": "Shade Steel Spark Flip Burn Peak Slide Trail",
    "Black Rubber": "Open Teeth Growl Bend Heat Sub Punch Width",
    "Jungle Switch": "Open Pulse Snarl Wrap Drive Weight Hit Spread",
    "Drainpipe": "Open Bore Rasp Pull Grit Sub Punch Width",
    "Crooked Smile": "Jaw Vowel Growl Bite Drive Sub Snap Spread",
    "Underpass": "Open Stops Rumble Buzz Body Weight Knock Width",
    "Wire Cutter": "Open Sweep Rip Sync Heat Sub Snap Wide",
    "Stepper Motor": "Open Bits Grind Flip Drive Weight Tap Width",
    "Fog Warning": "Air Lip Brass Tilt Heat Floor Punch Span",
    "Friction Dub": "Open Fret Twang Wrap Grit Weight Knock Width",
    "Hydraulic Jaw": "Open Peaks Growl Bend Drive Sub Bite Spread",
    "Dub Postcard": "Open Stops Glass Bend Warmth Phase Hold Dub",
    "Roller Rink": "Glow Width Buzz Curl Edge Phase Swell Hall",
    "Tower Brass": "Open Lip Snarl Tilt Drive Swirl Decay Echo",
    "Garage Stairs": "Glow Hammer Chime Buzz Heat Swirl Hold Dub",
    "Lantern Club": "Shade Alloy Chime Wrap Kiss Still Hold Room",
    "Tape Parade": "Open Pulse Choir Bend Heat Phase Swell Hall",
    "Radio Snow": "Shade Wind Hiss Flip Dust Speed Swell Trail",
    "Bell Diver": "Open Shear Iron Wrap Heat Turn Rush Clear",
    "Moth Choir": "Open Mouth Choir Tilt Grain Swirl Rush Cloud",
    "Frozen Gears": "Light Bits Grind Sync Edge Rate Swell Echo",
    "Semaphore": "Open Sweep Drone Curl Grit Speed Rush Near",
}


def build_macro_routes(preset: dict) -> tuple[list[str], list[Route]]:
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
    amp_atk = float(params.get("ampAttack", 10.0))
    amp_rel = float(params.get("ampRelease", 400.0))
    amp_dec = float(params.get("ampDecay", 500.0))
    sub_lvl = float(params.get("subLevel", 0.10))
    voice_mode = str(params.get("voiceMode", "Poly"))
    osc_table = str(params.get("oscATable", "Crystal Glass"))

    if cat == "Leads" and voice_mode == "Poly":
        names[6] = "Swell"

    routes: list[Route] = []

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
        if fm < 0.25:
            # Feedback is heard through FM, so a preset with little of its own takes some with it.
            add(4, "oscBFeedback", 0.80)
            add(4, "oscBFmAmt", 0.24)
        else:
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

    if params.get("oscABank") == "Contrast":
        names = CONTRAST_NAMES[preset["name"]].split()
        if cat in ("Pads", "Chords") and p_mix >= 0.4:
            # Let the dry voice come forward as the phase sweep retreats.
            routes = [r for r in routes if r["source"] != "Macro 6"]
            add(6, "phaserMix", -0.54)
            add(6, "chorusMix", -0.48)
            add(6, "filt1Cutoff", -0.48)
        if cat == "Chords" and amp_dec >= 600 and float(params["ampSustain"]) >= 0.45:
            routes = [r for r in routes if r["source"] != "Macro 7"]
            add(7, "ampAttack", 0.62)
            add(7, "fltAttack", 0.52)
            add(7, "ampRelease", 0.44)
        if f1_model == "Phase Warp":
            add(1, "filt1Shape", 0.58)
    return names, routes + own_routes(preset)


def rewritten(_, preset: dict) -> dict:
    names, matrix = build_macro_routes(preset)
    rest(preset["params"])
    return set_macros(preset, names, matrix)


if __name__ == "__main__":
    sys.exit(main(PRESETS, rewritten, slots=48, free=4, ascii=True, exact=True, default=None))
