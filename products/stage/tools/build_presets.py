#!/usr/bin/env python3
"""Stage's factory bank: each preset is a way for a picture to respond, built on Init (the parameter table's defaults).

`own` routes are what the sound, the notes and the Motion modulators do by themselves; `macros` are the eight hands on
top. A knob at 50% is where the scene itself set it, so a preset that opens one lower leaves it room to be pushed.
Run it, then `st-render --canon presets/*.json` says whether each is written as Stage writes it.
"""

import argparse
import copy
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "factory"))
from macros_lib import line_routes, names_of, route

HERE = Path(__file__).resolve().parent
PRESETS_DIR = HERE.parent / "presets"
INIT = json.loads((HERE.parent / "presets" / "init.json").read_text(encoding="utf-8"))

# name, category, the parameters it changes, its own routes ("Source: destination amount [via Source]"), its macros.
BANK = [
    (
        "Heartbeat",
        "Pulse",
        {"knob1": 0.2, "knob2": 0.15, "knob4": 0.7, "fall": 90.0, "onsetFall": 180.0, "mod1On": False},
        ["Low: knob1 .75", "Onset: knob2 .8", "Low: knob3 -.35", "Onset: knob4 -.5", "High: knob5 .35"],
        [
            "Swell: knob1 .35",
            "Punch: knob2 .45, threshold -.4",
            "Sink: knob3 -.45",
            "Flash: knob4 .3, onsetFall -.4",
            "Glitter: knob5 .45",
            "Reach: sens .4",
            "Tail: fall .7, onsetFall .5",
            "Hush: knob1 -.2, knob2 -.15",
        ],
    ),
    (
        "Long Exposure",
        "Slow",
        {
            "rise": 220.0,
            "fall": 1800.0,
            "mod1Rate": "8 bars",
            "mod2On": True,
            "mod2Rate": "4 bars",
            "mod2Shape": "Drift",
        },
        ["Level: knob1 .5", "Bright: knob2 .5", "Mod 1: knob3 .35", "Mod 2: knob4 .3", "Low: knob5 .4"],
        [
            "Bloom: knob1 .45",
            "Dawn: knob2 .45",
            "Orbit: knob3 .3, mod1Speed .5",
            "Wander: knob4 .35",
            "Depth: knob5 -.45",
            "Still: motion -.9",
            "Smear: rise .6, fall .5",
            "Dusk: knob1 -.4, knob2 -.4",
        ],
    ),
    (
        "Strobe Light",
        "Pulse",
        {
            "knob1": 0.1,
            "knob2": 0.25,
            "onsetFall": 90.0,
            "mod1Rate": "1/16",
            "mod1Shape": "Square",
            "mod2On": True,
            "mod2Rate": "1/4",
            "mod2Shape": "Ramp Down",
        },
        ["Onset: knob1 .9", "Mod 1: knob2 .25 via High", "Mod 2: knob3 .4", "High: knob4 .5", "Low: knob5 .4"],
        [
            "Blind: knob1 .5",
            "Chatter: knob2 .5",
            "Sweep: knob3 .35",
            "Spark: knob4 .4",
            "Mass: knob5 .4",
            "Rush: mod1Speed .5, mod2Speed .5",
            "Gate: threshold .5",
            "Blackout: knob1 -.1, knob4 -.45",
        ],
    ),
    (
        "Filter Ride",
        "Bass",
        {"knob1": 0.15, "lowSplit": 110.0, "fall": 60.0, "rise": 4.0, "glide": 90.0, "mod1On": False},
        ["Bright: knob1 .8", "Noise: knob2 .5", "Pitch: knob3 .6", "Low: knob4 .45", "Mid: knob5 .4"],
        [
            "Open: knob1 .5",
            "Grit: knob2 .45",
            "Lean: knob3 .4",
            "Weight: knob4 .45",
            "Chest: knob5 .4",
            "Drive: sens .5",
            "Slur: fall .7, rise .5",
            "Closed: knob1 -.15, knob2 -.4",
        ],
    ),
    (
        "Glass Melody",
        "Melody",
        {"glide": 120.0, "mod1Rate": "2 bars", "mod1Depth": 0.6, "onsetFall": 700.0},
        [
            "Key: knob1 .5",
            "Velocity: knob2 .45",
            "Slide: knob3 .5",
            "Pressure: knob4 .5",
            "Onset: knob5 .4",
            "Mod 1: knob6 .3",
        ],
        [
            "Range: knob1 .4",
            "Touch: knob2 .4",
            "Tint: knob3 .45",
            "Press: knob4 .4",
            "Ring: knob5 .4, onsetFall .5",
            "Sway: knob6 .4",
            "Calm: motion -.8",
            "Frost: knob1 -.4, knob3 -.4",
        ],
    ),
    (
        "Breathing Room",
        "Slow",
        {"mod1Rate": "2 bars", "mod2On": True, "mod2Rate": "2 bars", "mod2Phase": 180.0, "fall": 900.0, "rise": 90.0},
        ["Mod 1: knob1 .3", "Mod 2: knob2 .3", "Level: knob3 -.4", "Bright: knob4 .35", "Low: knob5 .35"],
        [
            "Inhale: knob1 .4",
            "Exhale: knob2 .4",
            "Space: knob3 .45",
            "Air: knob4 .4",
            "Floor: knob5 .4",
            "Faster: mod1Speed .5, mod2Speed .5",
            "Hold: motion -.95",
            "Close: knob1 -.4, knob2 -.4",
        ],
    ),
    (
        "Call and Response",
        "Groove",
        {
            "mod1Rate": "2 bars",
            "mod1Shape": "Ramp Up",
            "mod2On": True,
            "mod2Rate": "1/2",
            "mod2Shape": "Steps",
            "fall": 110.0,
        },
        [
            "Onset: knob1 .45 via Low",
            "Onset: knob2 .45 via High",
            "Mod 1: knob3 .4",
            "Mod 2: knob4 .4",
            "Mid: knob5 .4",
        ],
        [
            "Call: knob1 .45",
            "Answer: knob2 .45",
            "Climb: knob3 .4",
            "Shuffle: knob4 .4, mod2Swing .6",
            "Voice: knob5 .4",
            "Double: mod1Speed .5, mod2Speed .5",
            "Ears: threshold -.6, sens .3",
            "Rest: motion -.9, knob5 -.4",
        ],
    ),
    (
        "Hands Only",
        "Play",
        {"mod1On": False, "glide": 0.0},
        [
            "Wheel: knob1 .5",
            "Pressure: knob2 .5",
            "Bend: knob3 .5",
            "Slide: knob4 .5",
            "Velocity: knob5 .5",
            "Key: knob6 .5",
        ],
        [
            "First: knob1 .45",
            "Second: knob2 .45",
            "Third: knob3 .45",
            "Fourth: knob4 .45",
            "Fifth: knob5 .45",
            "Sixth: knob6 .45",
            "Seventh: knob7 .5",
            "Eighth: knob8 .5",
        ],
    ),
    (
        "Slow Fuse",
        "Build",
        {"knob1": 0.3, "knob2": 0.3, "mod1Rate": "16 bars", "mod1Shape": "Ramp Up", "fall": 420.0},
        ["Mod 1: knob1 .35", "Noise: knob2 .6", "High: knob3 .45", "Bright: knob4 .45", "Onset: knob5 .5 via Mod 1"],
        [
            "Lift: knob1 .4",
            "Hiss: knob2 .4",
            "Edge: knob3 .4",
            "Glare: knob4 .4",
            "Kicks: knob5 .45",
            "Shorten: mod1Speed .6",
            "Pressure: sens .4, rise -.5",
            "Drop: knob1 -.3, knob2 -.3",
        ],
    ),
    (
        "Drift Field",
        "Slow",
        {
            "mod1Rate": "4 bars",
            "mod1Shape": "Drift",
            "mod2On": True,
            "mod2Rate": "8 bars",
            "mod2Shape": "Drift",
            "mod3On": True,
            "mod3Rate": "2 bars",
            "mod3Shape": "Drift",
            "fall": 700.0,
        },
        ["Mod 1: knob1 .45", "Mod 2: knob2 .45", "Mod 3: knob3 .4", "Level: knob4 .4", "Mod 2: knob5 -.35"],
        [
            "East: knob1 .4",
            "North: knob2 .4",
            "West: knob3 .4",
            "Glow: knob4 .4",
            "South: knob5 .4",
            "Wind: mod1Speed .5, mod2Speed .5, mod3Speed .5",
            "Lull: motion -.9",
            "Fog: knob4 -.45, knob1 -.35",
        ],
    ),
    (
        "Step Print",
        "Groove",
        {
            "mod1Rate": "1 bar",
            "mod1Shape": "Steps",
            "mod2On": True,
            "mod2Rate": "1/2",
            "mod2Shape": "Steps",
            "mod2Phase": 45.0,
            "mod3On": True,
            "mod3Rate": "1/4",
            "mod3Shape": "Square",
            "onsetFall": 140.0,
        },
        ["Mod 1: knob1 .45", "Mod 2: knob2 .45", "Mod 3: knob3 .3", "Onset: knob4 .5", "Low: knob5 .4"],
        [
            "Block: knob1 .4",
            "Offset: knob2 .4, mod2Phase .4",
            "Flip: knob3 .4",
            "Stamp: knob4 .4",
            "Ink: knob5 .4",
            "Swing: mod1Swing .6, mod2Swing .6, mod3Swing .6",
            "Blur: onsetFall .6, fall .6",
            "Blank: motion -.9, knob4 -.4",
        ],
    ),
    (
        "Close Voice",
        "Voice",
        {
            "lowSplit": 250.0,
            "highSplit": 4500.0,
            "rise": 18.0,
            "fall": 320.0,
            "threshold": 0.4,
            "glide": 60.0,
            "mod1On": False,
        },
        ["Mid: knob1 .5", "Pitch: knob2 .6", "Noise: knob3 .45", "High: knob4 .45", "Level: knob5 .4"],
        [
            "Lean: knob1 .4",
            "Melody: knob2 .4",
            "Breath: knob3 .4",
            "Sibilant: knob4 .4",
            "Body: knob5 .4",
            "Intimate: sens .6",
            "Linger: fall .7",
            "Whisper: knob1 -.4, knob5 -.4",
        ],
    ),
]


def own_route(line):
    source, _, rest = line.partition(":")
    rest, _, via = rest.partition(" via ")
    dest, amount = rest.split()
    return route(source.strip(), dest, float(amount), via=via.strip() or None)


def build(name, category, params, own, macros):
    unknown = set(params) - set(INIT["params"])
    if unknown:
        raise ValueError(f"{name}: no parameter named {sorted(unknown)}")
    preset = copy.deepcopy(INIT)
    preset["name"], preset["category"] = name, category
    preset["params"].update(params)
    preset["macroNames"] = names_of(macros)
    preset["modMatrix"] = [own_route(line) for line in own] + line_routes(macros)
    return preset


def main():
    files = {"init.json": INIT}
    for entry in BANK:
        files[entry[0].lower().replace(" ", "-") + ".json"] = build(*entry)
    for name, preset in files.items():
        (PRESETS_DIR / name).write_text(json.dumps(preset, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")
    (PRESETS_DIR / "programs.txt").write_text("".join(f"{name}\n" for name in files), encoding="utf-8")


if __name__ == "__main__":
    # It takes no options. Reading none is what keeps --help from rewriting the presets.
    argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter).parse_args()
    main()
