# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Four G minor listening studies at 1200/7 BPM. Positions are zero-based quarter notes."""

import argparse
import json
import subprocess
from pathlib import Path
from typing import TypedDict

import numpy as np
import pyloudnorm
import soundfile as sf
from scipy import signal

FILM = Path(__file__).resolve().parents[2]
OUT = FILM / "build/learn/audio"
WEB = FILM.parent / "web/public/learn"
RATE, BEAT = 48000, 16800
LENGTH = 16 * BEAT
METER = pyloudnorm.Meter(RATE)
MIX = 0.56
G1 = 31
GRID = {
    "kick": {"core": "X.........X....." * 2},
    "snare": {"core": "....X.......X..." * 2},
    "hat": {"core": "..x...x...x...x." * 2, "detail": "o....o..o......o" + "o..o...o...o...."},
    "ghost": {"groove": ".......x.o...o.." + "...o....o..x...o"},
}
FILL = {
    "kick": "........X.....x.",
    "snare": "..........x.Xx.X",
    "ghost": ".........o.x....",
    "hat": "..........x...x.",
}
PULSE = [
    (0, 3.25),
    (3.5, 0.35),
    (4, 1.45),
    (5.75, 1.55),
    (7.5, 0.32),
    (8, 3.25),
    (11.5, 0.35),
    (12, 0.6),
    (12.75, 0.6),
    (13.5, 1.97),
]
CHORDS = [
    (0, 0.5, [55, 58, 62, 65, 69]),  # Gm9
    (2.5, 0.25, [55, 58, 62, 65, 69]),
    (4, 0.5, [51, 55, 58, 62, 65]),  # Ebmaj9
    (8, 0.5, [48, 55, 58, 62, 63]),  # Cm9
    (10.5, 0.25, [53, 57, 60, 63, 67]),  # F9
    (12, 0.5, [55, 58, 62, 65, 69]),
]
SNARES = [1, 3, 5, 9, 11, 13]


class NoteEvent(TypedDict):
    lane: str
    beat: float
    duration: float
    pitches: list[int]


TimingMap = TypedDict(
    "TimingMap",
    {
        "cutline": dict[str, dict[str, list[int]]],
        "tract-form": list[NoteEvent],
        "pole-field": list[NoteEvent],
        "lumenverb": list[NoteEvent],
    },
)


def notes(lane, events) -> list[NoteEvent]:
    return [{"lane": lane, "beat": b, "duration": d, "pitches": p} for b, d, p in events]


def grid(letter):
    velocity = {".": 0, "o": 56, "x": 96, "X": 118}
    result = {}
    for lane, layers in GRID.items():
        row = [0] * 64
        for layer, steps in layers.items():
            if layer == "core" or letter != "a":
                for i, hit in enumerate(steps * 2):
                    if hit != ".":
                        row[i] = velocity[hit]
        if letter == "c":
            row[-8:] = [velocity[h] for h in FILL[lane][-8:]]
        result[lane] = row
    return result


TIMING: TimingMap = {
    "cutline": {k: grid(k) for k in "abc"},
    "tract-form": notes("bass", [(b, d, [G1]) for b, d in PULSE]),
    "pole-field": notes("bass", [(0, 16, [G1])]),
    "lumenverb": notes("keys", CHORDS) + notes("snare", [(b, 0.25, [38]) for b in SNARES]),
}


def play(product, patch, events=(), *, source=None, lanes=None, frames=LENGTH, routes=None, **changes):
    preset = json.loads((FILM.parent / "products" / product / "presets" / f"{patch}.json").read_text())
    params = preset.get("params", preset)
    performance = {"density", "fillEvery"} if product == "cutline" else set()
    if unknown := changes.keys() - params.keys() - performance:
        raise KeyError(f"Unknown controls in {patch}: {sorted(unknown)}")
    params.update(changes)
    if routes is not None:
        preset["modMatrix"] = routes
    midi = []
    for event in events:
        at, duration = event["beat"], event["duration"]
        for pitch in event["pitches"]:
            midi += [(round(at * BEAT), pitch, 0.88), (round((at + duration) * BEAT), pitch, 0)]
    host = "print-instrument"
    if source is not None:
        host = {"pole-field": "insert", "lumenverb": "music/perform"}[product]
        frames = len(source)
    request = {
        "product": product,
        "preset": preset,
        "events": sorted(midi),
        "frames": frames,
        "beatSamples": BEAT,
        "lanes": lanes or {},
        "chords": [],
    }
    data = (json.dumps(request) + "\n").encode()
    if source is not None:
        data += source.astype("f4").tobytes()
    raw = subprocess.check_output([OUT / "bin" / host], input=data)
    audio = np.frombuffer(raw, "f4").reshape(frames, 2).astype(float)
    if not np.isfinite(audio).all() or abs(audio).max() < 1e-6:
        raise ValueError(f"Invalid bounce from {patch}")
    return audio


def cutline():
    scene = {"bars": 2, "lanes": GRID, "fill": {"beats": 2, "lanes": FILL}}
    return [
        play(
            "cutline",
            "darkstep",
            bank={"scenes": [scene]},
            density=density,
            fillEvery=fill,
            voice3Level=-3.0,
            voice3Pitch=237.0,
            voice5Level=-7.0,
        )
        for density, fill in [(0.0, "Off"), (1.0, "Off"), (1.0, "4 bars")]
    ]


def tract_form():
    motion = [
        (0, 0),
        (1.75, 1),
        (3.25, 0),
        (4, 1),
        (5.5, 0),
        (6, 1),
        (7.5, 0),
        (8, 0),
        (9, 1),
        (10, 0),
        (11.5, 1),
        (12, 0),
        (12.75, 1),
        (13.5, 0),
        (14.5, 1),
        (15.5, 0),
    ]
    return [
        play(
            "tract-form",
            "throat-formant-post",
            TIMING["tract-form"],
            lanes={"morphX": x},
            vowelA="u",
            vowelB="a",
            tractQ=0.83,
            tractPos="Post",
            tractShift=0.0,
            tractMode="Formant",
            tract=1.0,
            motion=0.0,
            subFuse=1.0,
            subSplit=3.5,
            subLevel=0.6,
            subWarmth=0.7,
            growlLevel=body,
            ampRelease=90.0,
            phaseReset=True,
        )
        for body, x in [(0.0, [(0, 0)]), (0.84, [(0, 0)]), (0.84, motion)]
    ]


def peak(x, value):
    return x * (value / np.max(abs(x)))


def cycle(audio):
    # Keep one whole pass of the sustained sound. Blend into its own lead-in before the downbeat.
    count = BEAT // 2
    t = np.sin(np.linspace(0, np.pi / 2, count))[:, None] ** 2
    out = audio[-LENGTH:].copy()
    out[-count:] += (audio[-LENGTH - count : -LENGTH] - out[-count:]) * t
    return out


def pole_field():
    reese = play(
        "subprint",
        "13-velvet-analog-reese",
        notes("bass", [(0, 20, [G1])]),
        frames=20 * BEAT,
        motion=0.0,
        filt1Hz=3600.0,
        subLevel=0.32,
    )
    return [
        cycle(
            play(
                "pole-field",
                "ocean-phase-halo",
                source=peak(reese, 0.32),
                morphX=x,
                morphY=0.0,
                morphZ=0.0,
                mix=1.0,
                transform=0.0,
                spread=0.0,
                motion=1.0,
                routes=[{"source": "Mod 1", "dest": "morphX", "amount": 1.0}],
                mod1Mode="Sync",
                mod1Rate="1 bar",
                mod1Phase=270.0,
                mod1On=moving,
                mod2On=False,
                mod3On=False,
                mod4On=False,
            )
        )
        for x, moving in [(0, False), (1, False), (0.5, True)]
    ]


def room(dry, mix, decay):
    return cycle(play("lumenverb", "breathing-vault", source=np.tile(dry, (2, 1)), motion=0.0, mix=mix, decay=decay))


def lumenverb():
    keys, snare = [[ev for ev in TIMING["lumenverb"] if ev["lane"] == name] for name in ("keys", "snare")]
    chord = play("hba-2x9", "53-sine-fold-keys", keys, ampRelease=0.07, delayMix=0.0, reverbMix=0.0)
    rim = play("strike-body", "03 Liquid Rim Snare", snare, bodyDecay=165.0, shellDecay=190.0, wireDecay=210.0)
    dry = peak(chord, 0.45) + peak(rim, 0.52)
    return [dry, room(dry, MIX, 500.0), room(dry, MIX, 4600.0)]


def room_stems(audio):
    # Sub Shield filters the direct path too. Measure it through Lumenverb at Mix 0.
    dry = room(audio[0], 0.0, 500.0) * np.cos(np.pi * MIX / 2)
    return [np.zeros_like(dry), audio[1] - dry, audio[2] - dry]


def true_peak(audio):
    return np.max(abs(signal.resample_poly(audio, 4, 1, axis=0)))


SCORES = {"cutline": cutline, "lumenverb": lumenverb, "tract-form": tract_form, "pole-field": pole_field}


def bounce(slug):
    events = TIMING[slug]
    (OUT / slug).mkdir(parents=True, exist_ok=True)
    (OUT / slug / "timing.json").write_text(json.dumps(events, indent=2) + "\n")
    web = WEB / slug / "audio"
    web.mkdir(parents=True, exist_ok=True)
    audio = SCORES[slug]()
    if slug in ("cutline", "tract-form"):
        for clip in audio:
            clip[-144:] *= np.linspace(1, 0, 144)[:, None]
    wet = room_stems(audio) if slug == "lumenverb" else None
    # Level-match the effects. The other two lessons add sounds to an unchanged reference.
    if slug in ("lumenverb", "pole-field"):
        for i, x in enumerate(audio):
            scale = 10 ** ((-16 - METER.integrated_loudness(x)) / 20)
            x *= scale
            if wet:
                wet[i] *= scale
    gain = min(
        10 ** ((-16 - max(METER.integrated_loudness(x) for x in audio)) / 20),
        0.82 / max(true_peak(x) for x in audio),
    )
    for i, key in enumerate("abc"):
        x = audio[i]
        if wet:
            sf.write(OUT / slug / f"{key}-wet.wav", wet[i] * gain, RATE, subtype="PCM_24")
        x *= gain
        sf.write(OUT / slug / f"{key}.wav", x, RATE, subtype="PCM_24")
        sf.write(web / f"{key}.flac", x, RATE, subtype="PCM_16")
        print(f"{slug}/{key}  {METER.integrated_loudness(x):.2f} LUFS  {20 * np.log10(true_peak(x)):.2f} dBTP")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("slugs", nargs="*")
    for name in parser.parse_args().slugs or TIMING:
        bounce(name)
