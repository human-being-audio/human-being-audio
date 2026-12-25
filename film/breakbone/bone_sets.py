"""The Breakbone walkthrough's Live sets. Bars count from zero, and each demo's moves are Live automation.

`template.als` in the work folder is a set Live 12.2.7 saved with Breakbone on a MIDI track.
"""

import copy
import sys
import xml.etree.ElementTree as ET

from bones import BAR, BPM, STEMS, WORK
from live_set import Set, read

BREAK, FILL = STEMS / "Funky break.wav", STEMS / "The fill.wav"
YELLOW, GREEN, BLUE, GOLD = 3, 20, 23, 1
OFF, KICK, SNARE, GHOST, HATS, TOMS, ROOM = 0, 1, 2, 3, 4, 6, 8  # Solo Stem's choices
SYNC, KEYS = 0, 1  # Play Mode's
# name in Live, lowest, highest: every control automated here is linear.
CONTROLS = dict(
    snareTune=("Snare Tune", -12, 12),
    pitchAll=("Break Pitch", -12, 12),
    ghostRescue=("Ghost Rescue", 0, 1),
    ghostLevel=("Ghost Level", -24, 12),
    kickSwap=("Kick Swap", 0, 1),
    soloStem=("Solo Stem", 0, 8),
    playMode=("Play Mode", 0, 2),
)
SUB = dict(kickPitch=49.0, kickDecay=220.0, kickPunch=0.6)
IN_KEY = SUB | dict(kickPitch=46.25)  # F sharp, under the music
TUNED, RESCUED = 4.0, dict(ghostRescue=0.8, ghostLevel=3)


def steps(points):
    """[(bar, value)], each held until the next."""
    out = []
    for n, (bar, value) in enumerate(points):
        if n:
            out.append((bar * BAR - 0.01, points[n - 1][1]))
        out.append((bar * BAR, value))
    return out


def ramps(points):
    return [(bar * BAR, value) for bar, value in points]


HOOK = dict(
    state=IN_KEY,
    moves={
        "soloStem": steps([(0, OFF), (4, KICK), (6, SNARE), (8, GHOST), (10, HATS), (12, OFF)]),
        "snareTune": steps([(0, 0), (12, TUNED)]),
        "ghostRescue": steps([(0, 0), (12, RESCUED["ghostRescue"])]),
        "ghostLevel": steps([(0, 0), (12, RESCUED["ghostLevel"])]),
        "kickSwap": steps([(0, 0), (12, 1)]),
    },
)
LANES = dict(
    state={},
    moves={
        "soloStem": steps([(0, OFF), (4, KICK), (6, SNARE), (8, GHOST), (10, HATS), (12, ROOM), (14, TOMS), (16, OFF)])
    },
)
TUNE = dict(
    state={},
    moves={
        "pitchAll": steps([(0, 0), (8, 4), (16, 0)]),
        "snareTune": ramps([(0, 0), (20, 0), (21, TUNED), (36, TUNED)]),
    },
)
GHOSTS = dict(
    state={},
    moves={
        "ghostRescue": ramps([(0, 0), (8, 0), (9, 0.8), (16, 0.8), (16.01, 0), (20, 0), (20.01, 0.8), (28, 0.8)]),
        "ghostLevel": ramps([(0, 0), (8, 0), (9, 3), (16, 3), (16.01, 0), (20, 0), (20.01, 3), (28, 3)]),
    },
)
KICKS = dict(state=SUB, moves={"kickSwap": steps([(0, 0), (8, 1), (16, 0), (20, 1)])})
# The break's last bar on its own, with only the snare lane heard: a big tom is in it until its label is put right.
# On its own every label has room.
FIX = dict(state=dict(soloStem=SNARE), moves={}, wav=FILL)
# A new pattern from the same hits. A hit is a key: the first one Breakbone heard is C3, note 48.
PATTERN = (
    ((0, 1), (3, 25), (4, 6), (6, 10), (7, 13), (9, 16), (11, 9), (12, 19), (14, 26), (15, 22)),
    ((0, 2), (2, 10), (4, 30), (6, 16), (8, 1), (10, 42), (12, 9), (13, 10), (14, 19), (15, 19)),
)


def keys(first, last):
    out = []
    for bar in range(first, last):
        line = PATTERN[(bar - first) % 2]
        ends = [step for step, _ in line[1:]] + [16]
        out += [(bar * 4 + at / 4, (end - at) / 4 - 0.01, 48 + hit) for (at, hit), end in zip(line, ends, strict=True)]
    return out


# The pattern plays the bare break first; the tuned snare, the ghosts and the new kick come in with the pad and bass.
SONG = 16
NEW = dict(
    state=IN_KEY,
    moves={
        "playMode": steps([(0, SYNC), (8, KEYS)]),
        "snareTune": steps([(0, 0), (SONG, TUNED)]),
        "ghostRescue": steps([(0, 0), (SONG, RESCUED["ghostRescue"])]),
        "ghostLevel": steps([(0, 0), (SONG, RESCUED["ghostLevel"])]),
        "kickSwap": steps([(0, 0), (SONG, 1)]),
    },
)


# Not in the film: every lane alone, then the lanes each change should and shouldn't touch, for the numbers on screen and
# the shapes in Blender. (bar it starts at, the lane soloed, what is turned on.) Four bars each.
METERS = [(4 * n, n + 1, {}) for n in range(8)] + [
    (32, GHOST, RESCUED),
    (36, SNARE, RESCUED),
    (40, SNARE, dict(snareTune=TUNED)),
    (44, KICK, dict(snareTune=TUNED)),
    (48, KICK, dict(kickSwap=1)),
    (52, OFF, {}),
]
METER = dict(
    state=SUB,
    moves={"soloStem": steps([(bar, lane) for bar, lane, _ in METERS])}
    | {
        key: steps([(bar, on.get(key, 0)) for bar, _, on in METERS])
        for key in ("ghostRescue", "ghostLevel", "snareTune", "kickSwap")
    },
)


def breakbone(live, track, demo, window=(620, 215)):
    """Breakbone on `track`, the break loaded and `demo` set. It separates the break again each time a set opens."""
    source = next(read(WORK / "template.als").iter("PluginDevice"))
    d = live.fresh(copy.deepcopy(source))
    d.set("Id", "0")
    info = d.find("PluginDesc/Vst3PluginInfo")
    info.find("WinPosX").set("Value", str(window[0]))
    info.find("WinPosY").set("Value", str(window[1]))
    blob = bytes.fromhex("".join(info.find(".//ProcessorState").text.split()))
    size = int.from_bytes(blob[4:8], "little")
    root = ET.fromstring(blob[8 : 8 + size].decode())
    held = {p.get("id"): p for p in root.findall("PARAM")}
    for key, value in demo["state"].items():
        held[key].set("value", repr(float(value)))
    wav = demo.get("wav", BREAK)
    ET.SubElement(root, "BreakboneBreak", name=wav.stem, path=str(wav), sampleRate="48000", events="")
    names = {key: name for key, (name, _, _) in CONTROLS.items()}
    lines = {}
    for key, points in demo["moves"].items():
        _, low, high = CONTROLS[key]
        lines[key] = [(at, (value - low) / (high - low)) for at, value in points]
    live.fit(track, d, root, names, lines)
    return d


def new(name, bars):
    return Set(BPM, bars * BAR, WORK).start(name)


def alone(name, demo, bars):
    live = new(name, bars)
    breakbone(live, live.notes("Breakbone", YELLOW, [], bars * BAR, None, height=130), demo)
    return live


def backing(live, first, last, pad=0.6, bass=0.6):
    for name, color, gain in (("Pad", BLUE, pad), ("Bass", GREEN, bass)):
        wav = STEMS / f"{name.lower()}.wav"
        clips = [(at * BAR, wav, name, min(8, last - at) * BAR, 0) for at in range(first, last, 8)]
        live.track(name, color, clips, gain, 90)


def hook():
    live = alone("BB Hook", HOOK, 28)
    backing(live, 12, 28)
    return live.save()


def lanes():
    return alone("BB Lanes", LANES, 24).save()


def tune():
    live = alone("BB Tune", TUNE, 36)
    backing(live, 0, 36, pad=0.8)
    return live.save()


def ghosts():
    return alone("BB Ghosts", GHOSTS, 28).save()


def kicks():
    return alone("BB Kicks", KICKS, 28).save()


def fix():
    return alone("BB Fix", FIX, 32).save()


def channel():
    """The snare on a track of its own, with Live's Reverb brought up on it at bar 8."""
    live = new("BB Channel", 28)
    demo = dict(state=dict(directSnare=1), moves={})
    breakbone(live, live.notes("Breakbone", YELLOW, [], 28 * BAR, None, height=130), demo)
    snare = live.track("Snare", GOLD, [], 0.8, 130)
    live.hear(snare, "Breakbone", SNARE)
    d = live.reverb(snare, decay=2600)
    live.automate(
        snare, d.find("MixDirect/AutomationTarget").get("Id"), steps([(0, 0.0), (8, 0.5), (20, 0.0), (24, 0.5)])
    )
    return live.save()


def route():
    """The same two tracks before anything is routed, to film choosing the input."""
    live = new("BB Route", 28)
    breakbone(live, live.notes("Breakbone", YELLOW, [], 28 * BAR, None, height=130), dict(state={}, moves={}))
    live.reverb(live.track("Snare", GOLD, [], 0.8, 130), decay=2600)
    return live.save()


def play():
    live = new("BB Play", 40)
    track = live.notes("Breakbone", YELLOW, keys(8, 40), 40 * BAR, "New pattern", height=130)
    breakbone(live, track, NEW)
    backing(live, SONG, 40)
    return live.save()


def meter():
    return alone("BB Meter", METER, 56).save()


def start():
    live = new("BB Start", 24)
    live.notes("Drums", YELLOW, [], 24 * BAR, None, height=130)
    live.files.add(BREAK)
    return live.save()


MAKERS = (hook, lanes, tune, ghosts, kicks, fix, channel, route, play, meter, start)

if __name__ == "__main__":
    for make in MAKERS:
        if len(sys.argv) == 1 or make.__name__ in sys.argv[1:]:
            print(make())
