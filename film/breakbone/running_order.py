"""The Breakbone film in seconds: narration, music and levels. Writes the mix, the captions and `src/breakbone.json`."""

import json
import sys

import numpy as np
import soundfile as sf

from bones import BAR, BEAT, FILM, RATE, STEMS, WORK
from cut import captions
from mixdown import Mix, halves, loudness, take

TAKES, VOICE, OUT = WORK / "takes", WORK / "voice", FILM / "public/bb"
S = BAR * BEAT / RATE  # a bar: 1.4 seconds, 42 frames

# Where each chapter starts. Its card comes up there and its music starts with it.
TITLE, SETUP, LANES = 28.0, 77.0, 91.4
TUNE = LANES + 24 * S + 0.4
GHOSTS = TUNE + 31 * S
KICKS = GHOSTS + 27 * S
TRACK = KICKS + 27 * S
FIX = TRACK + 26 * S
PLAY = FIX + 20 * S
END = PLAY + 32 * S
LENGTH = round(END + 30.4, 1)
QUIET = dict(gain=9.0, duck=4.0)  # the ghosts and the hats alone lie 19 dB under the break: turned up to be heard
# Words where a line is cut in two, so that what it says lands on what happens.
HALVES = {
    "hook2": ("The snare", "The quiet", "And the"),
    "start4": ("Press", "That"),
    "tune2": ("But",),
    "tune3": ("and tune", "Up"),
    "ghost4": ("And",),
    "kick3": ("The room",),
    "track3": ("Now",),
    "fix1": ("Listen",),
}
NARRATION = {
    "hook1": 0.9,
    "hook2": 5.1,
    "hook2.1": 6 * S + 0.1,
    "hook2.2": 8 * S + 0.1,
    "hook2.3": 10 * S + 0.1,
    "hook3": 12 * S + 0.4,
    "title": 29.6,
    "what1": 37.0,
    "what2": 44.4,
    "what3": 59.2,
    "what4": 68.2,
    "start1": SETUP + 2.9,
    "start2": SETUP + 8.7,
    "start3": LANES + 0.4,
    "start4": LANES + 3.9,
    "start4.1": LANES + 9.4,
    "start4.2": LANES + 8 * S + 0.35,
    "start5": LANES + 10 * S + 0.3,
    "start6": LANES + 12 * S + 0.2,
    "start7": LANES + 16 * S + 0.3,
    "start8": LANES + 18 * S + 0.3,
    "tune1": TUNE + 2.5,
    "tune2": TUNE + 9.3,
    "tune2.1": TUNE + 13.0,
    "tune3": TUNE + 16 * S - 0.4,
    "tune3.1": TUNE + 24.4,
    "tune3.2": TUNE + 20 * S - 0.5,
    "tune4": TUNE + 33.0,
    "ghost1": GHOSTS + 2.5,
    "ghost2": GHOSTS + 7.7,
    "ghost3": GHOSTS + 14.6,
    "ghost4": GHOSTS + 16 * S - 0.9,
    "ghost4.1": GHOSTS + 20 * S - 0.6,
    "kick1": KICKS + 2.5,
    "kick2": KICKS + 8.2,
    "kick3": KICKS + 15.0,
    "kick3.1": KICKS + 29.8,
    "track1": TRACK + 2.5,
    "track2": TRACK + 7.6,
    "track3": TRACK + 15.4,
    "track3.1": TRACK + 19.6,
    "fix1": FIX + 2.5,
    "fix1.1": FIX + 7.6,
    "fix2": FIX + 14.0,
    "fix3": FIX + 17.4,
    "play1": PLAY + 2.5,
    "play2": PLAY + 9.9,
    "play3": PLAY + 17.2,
    "play4": PLAY + 22.9,
    "out1": PLAY + 35.8,
    "end1": END + 1.4,
    "end2": END + 19.4,
}


def main():
    read, _ = sf.read(VOICE / "read.wav")
    cues = halves({c["id"]: c for c in json.loads((VOICE / "cues.json").read_text())}, read, HALVES)
    mix = Mix(read, cues, NARRATION, LENGTH)
    takes = {
        name: take(TAKES / f"{name}.wav")
        for name in ("hook", "lanes", "tune", "ghosts", "kicks", "channel", "fix", "play")
    }
    gains = {name: 10 ** ((-17.5 - loudness(a[: round(4 * S * RATE)])) / 20) for name, a in takes.items()}
    song = takes["play"][round(16 * S * RATE) : round(32 * S * RATE)]
    gains["play"] = gains["hook"] = 10 ** ((-16.5 - loudness(song)) / 20)
    gains["fix"] = gains["lanes"]  # a lane on its own is as loud as it is in the break

    def lay(name, *where, **how):
        mix.lay(takes[name] * gains[name], *where, **how)

    lay("hook", 0, 8 * S)
    lay("hook", 8 * S, 4 * S, begin=8 * S, **QUIET)
    lay("hook", 12 * S, 10 * S, begin=12 * S, fade=(0.006, 3.0))
    pad = sf.read(STEMS / "pad.wav")[0]
    bed = np.tile(pad, (6, 1))
    mix.lay(bed * 10 ** ((-33 - loudness(pad)) / 20), 28.0, LANES - 28.0, duck=0, fade=(3.0, 1.2))

    lay("lanes", LANES, 4 * S)
    lay("lanes", LANES + 4 * S, 8 * S)
    for at in (12, 14):
        lay("lanes", LANES + at * S, 2 * S, begin=8 * S, **QUIET)
    lay("lanes", LANES + 16 * S, 4 * S, begin=10 * S, **QUIET)
    lay("lanes", LANES + 20 * S, 4 * S + 0.3, begin=16 * S, fade=(0.006, 1.6))
    lay("tune", TUNE, 31 * S, duck=8.5, fade=(0.006, 1.2))
    lay("ghosts", GHOSTS, 27 * S, fade=(0.006, 1.2))
    lay("kicks", KICKS, 27 * S, fade=(0.006, 1.2))
    lay("channel", TRACK, 8 * S)
    lay("channel", TRACK + 8 * S, 12 * S)
    lay("channel", TRACK + 20 * S, 2 * S, begin=20 * S)
    lay("channel", TRACK + 22 * S, 2 * S, begin=26 * S)
    lay("channel", TRACK + 24 * S, 2 * S, begin=24 * S, fade=(0.006, 1.2))
    lay("lanes", FIX, 4 * S)
    for bar in (4, 5):
        lay("lanes", FIX + bar * S, S, begin=3 * S)
    lay("fix", FIX + 6 * S, 10 * S, begin=S, duck=6, gain=5.0)
    lay("lanes", FIX + 16 * S, 4 * S)
    lay("play", PLAY, 12 * S)
    lay("play", PLAY + 12 * S, 32 * S, begin=8 * S, duck=10)
    lay("play", PLAY + 44 * S, LENGTH - PLAY - 44 * S, begin=16 * S, duck=10, fade=(0.006, 5.0))

    mix.finish(OUT, WORK)
    captions(cues, NARRATION, WORK)
    picture(cues, takes)


def picture(cues, takes):
    """What the picture reads: when each line and word starts, and the numbers `weigh.py` found."""
    found = json.loads((WORK / "measured.json").read_text())
    hook = np.abs(takes["hook"][: round(LENGTH * RATE)][: round(28 * RATE)]).max(1).reshape(-1, RATE // 60).max(1)
    table = dict(
        length=LENGTH,
        bar=S,
        at={name: round(at, 3) for name, at in NARRATION.items()},
        said={name: [round(NARRATION[name] + max(0, a), 2) for _, a, _ in cue["words"]] for name, cue in cues.items()},
        chapters=dict(
            title=TITLE,
            setup=SETUP,
            lanes=LANES,
            tune=round(TUNE, 3),
            ghosts=round(GHOSTS, 3),
            kicks=round(KICKS, 3),
            track=round(TRACK, 3),
            fix=round(FIX, 3),
            play=round(PLAY, 3),
            end=round(END, 3),
        ),
        hits=np.round(hook / hook.max(), 3).tolist(),
        tune={k: np.round(found["tune"][k], 3).tolist() for k in ("before", "after", "fitsBefore", "fitsAfter")}
        | dict(chords=found["tune"]["chords"]),
        ghosts={k: round(v, 1) + 0.0 for k, v in found["ghosts"].items()},
        kick=dict(
            up=round(found["kick"]["new"] - found["kick"]["dry"], 1),
            curves={k: np.round(v, 1).tolist() for k, v in found["kick"]["curves"].items()},
        ),
        spots=json.loads((WORK / "plates/spots.json").read_text()) if (WORK / "plates/spots.json").exists() else [],
    )
    (FILM / "src/breakbone.json").write_text(json.dumps(table))


if __name__ == "__main__":
    sys.exit(main())
