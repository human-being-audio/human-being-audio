"""The walkthrough's Live sets. Each demo is a state and its moves, in bars from zero, which `check` also plays offline."""

import sys

from racks import (
    AMBER,
    BAR,
    BLUE,
    BPM,
    GREEN,
    MODULES,
    ROSE,
    SAND,
    STEMS,
    TUNE,
    WORK,
    Set,
    rack,
    slot,
    steps,
)

DRIVE = ("Pedal Drive", 0.95, 0.4, 0.2)
GROWL = ("Post-P1", 0.75, 0.5, 0.75)
STRAIGHT = [[0.0, -1.0, 0.0, "line"], [1.0, 1.0, 0.0, "line"]]
OFF = "Bypass"
assert OFF in MODULES


def beats(points):
    return [(bar * BAR, value) for bar, value in points]


# The loop taken apart: each lane alone, then the air pulled down, the hits pushed up, the hits pulled down, and the
# line between the lanes moved with nothing else changed.
LOOP = dict(
    state={},
    moves={
        "laneASolo": steps([(0, False), (4, True), (8, False)]),
        "laneBSolo": steps([(0, False), (8, True), (12, False)]),
        "laneCSolo": steps([(0, False), (12, True), (16, False)]),
        "laneCGain": beats([(0, 0), (24, 0), (25, -18), (32, -18), (33, 0), (54, 0)]),
        "laneBGain": beats([(0, 0), (34, 0), (35, 6), (38, 6), (39, -18), (44, -18), (45, 0), (54, 0)]),
        "splitFocus": beats([(0, 0.55), (46, 0.55), (48, 0.35), (50, 0.75), (52, 0.55), (54, 0.55)]),
    },
)
# Two drives in a row on every lane, each lane turned down to the level it had, then taken off the hits.
ON = {"A": -21.4, "B": -12.6, "C": -18.8}
DRUMS = dict(
    state={k: v for lane in "ABC" for k, v in (slot(lane, *DRIVE) | slot(lane, *DRIVE, place=2)).items()},
    moves={f"lane{k}Mod{n}": steps([(0, OFF), (4, DRIVE[0])]) for k in "AC" for n in (1, 2)}
    | {f"lane{k}Gain": steps([(0, 0.0), (4, ON[k])]) for k in "AC"}
    | {f"laneBMod{n}": steps([(0, OFF), (4, DRIVE[0]), (12, OFF), (20, DRIVE[0]), (24, OFF)]) for n in (1, 2)}
    | {"laneBGain": steps([(0, 0.0), (4, ON["B"]), (12, 0.0), (20, ON["B"]), (24, 0.0)])},
)
# A talking filter over a whole bass, then taken off everything below 110 Hz.
SWEEP = [
    (0, 0.5),
    (4, 0.25),
    (6, 0.8),
    (8, 0.3),
    (10, 0.85),
    (12, 0.25),
    (14, 0.8),
    (16, 0.3),
    (18, 0.85),
    (20, 0.25),
] + [(bar, 0.8 if bar % 4 == 2 else 0.25) for bar in range(22, 34, 2)]
BASS = dict(
    state=dict(splitMode="M/S + Sub", splitLowHz=110.0) | slot("A", *GROWL) | slot("B", *GROWL) | slot("C", *GROWL),
    moves={f"lane{k}Mod1": steps([(0, OFF), (4, GROWL[0])]) for k in "BC"}
    | {"laneAMod1": steps([(0, OFF), (4, GROWL[0]), (12, OFF)])}
    | {f"lane{k}Tone1": beats(SWEEP) for k in "ABC"},
)
# Three copies of a pure sub, dry for four bars. The middle one is bent by a curve that starts out straight and is drawn
# on camera: a point in the middle, the left end up to 0.9, the middle down to -0.6.
DEEP = dict(
    state=dict(splitMode="Parallel", curveDrive=0.75) | slot("B", "LUT-ADAA", 0.75, 0.5, 1.0, 6.0),
    moves={"mix": steps([(0, 0.0), (4, 1.0)])},
    curve=STRAIGHT,
)
# The hits play an oscillator that follows the held note.
HELD = [(16 + 32 * lap + 2 * i, 1.95, key) for lap in range(3) for i, key in enumerate(TUNE)]
SONG = dict(
    state=slot("B", "Schumann PLL", 0.7, 0.25, 0.0, -6.0),
    moves={
        "laneBMod1": steps([(0, OFF), (4, "Schumann PLL")]),
        "laneBGain": steps([(0, 0.0), (4, -6.0)]),
    },
    notes=HELD,
)


def laps(stem, bars, start=0):
    return [(at * BAR, STEMS / f"{stem}.wav", stem, 32, 0) for at in range(start, bars, 8)]


def track(live, name, color, stem, bars, gain, start=0, height=90):
    clips = [(at, wav, name, n, off) for at, wav, _, n, off in laps(stem, bars, start)]
    return live.track(name, color, clips, gain, height)


def one(name, stem, title, preset, demo, color, bars=32, gain=0.75):
    live = Set(BPM, bars * BAR, WORK).start(name)
    held = track(live, title, color, stem, bars, gain, height=130)
    rack(live, held, preset, demo["state"], demo["moves"], demo.get("curve"))
    return live


def loop():
    return one("BP Loop", "loop", "Drum loop", "Loop in three parts", LOOP, AMBER, bars=54).save()


def drums():
    return one("BP Drums", "loop", "Drum loop", "Keep the hits", DRUMS, AMBER).save()


def bass():
    live = Set(BPM, 32 * BAR, WORK).start("BP Bass")
    rack(live, track(live, "Bass", GREEN, "reese", 32, 0.75, height=110), "Keep the sub", BASS["state"], BASS["moves"])
    clips = [(20 * BAR, STEMS / "loop.wav", "Drums", 32, 0), (28 * BAR, STEMS / "loop.wav", "Drums", 16, 0)]
    live.track("Drums", AMBER, clips, 0.6)
    return live.save()


def deep():
    return one("BP Deep", "deep", "Deep bass", "Phone bass", DEEP, GREEN).save()


def song():
    live = Set(BPM, 28 * BAR, WORK).start("BP Song")
    rack(live, track(live, "Drum loop", AMBER, "loop", 28, 0.62), "Drums play the tune", SONG["state"], SONG["moves"])
    held = [(at, n, key) for at, n, key in HELD if at < 28 * BAR]
    live.notes("Notes", ROSE, held, 28 * BAR, "The tune", "Drum loop")
    track(live, "Pad", BLUE, "pad", 28, 0.6, 12)
    track(live, "Bass", GREEN, "root", 28, 0.6, 12)
    return live.save()


def start():
    live = Set(BPM, 32 * BAR, WORK).start("BP Start")
    track(live, "Drum loop", SAND, "loop", 32, 0.75, height=130)
    return live.save()


if __name__ == "__main__":
    makers = dict(loop=loop, drums=drums, bass=bass, deep=deep, song=song, start=start)
    for name in sys.argv[1:] or makers:
        print(makers[name]())
