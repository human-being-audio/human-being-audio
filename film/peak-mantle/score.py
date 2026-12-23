"""The Peak Mantle walkthrough's timeline, mix, graphics data and captions, from one description of the film.

Needs W, the capture folder (Live takes cut to bar 1 in pub/, the narration in voice/). Writes public/pm/*.wav and the
captions, and peak-mantle/film.json, which src/PeakMantle.tsx draws. Every take is 171.43 BPM, so a bar is exactly
1.4 s and exactly 42 frames: cuts sit on bar lines with nothing to round."""

import itertools
import json
import os
import subprocess
from pathlib import Path
from typing import Any

import numpy as np

W = Path(os.environ["W"])
HERE = Path(__file__).parent
OUT = HERE.parent / "public/pm"
SR, FPS, BAR = 48000, 30, 1.4
STAGE = {"chirp": "#5cc8c2", "multi": "#7fbf6a", "clip": "#f48221", "limit": "#f48221", "ink": "#f8f8f5"}


def read(path):
    raw = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", str(path), "-ar", str(SR), "-ac", "2", "-f", "f32le", "-"],
        capture_output=True,
        check=True,
    ).stdout
    return np.frombuffer(raw, "f4").reshape(-1, 2).astype(float)


def db(v):
    return 20 * np.log10(np.maximum(np.abs(v), 1e-9))


def lufs(x):
    p = (
        subprocess.run(
            [
                "ffmpeg",
                "-nostats",
                "-f",
                "f32le",
                "-ar",
                str(SR),
                "-ac",
                "2",
                "-i",
                "-",
                "-af",
                "ebur128=peak=true",
                "-f",
                "null",
                "-",
            ],
            input=x.astype("f4").tobytes(),
            check=True,
            capture_output=True,
        )
        .stderr.decode()
        .split("Summary:")[-1]
    )

    def grab(k):
        return float(p.split(k)[1].split()[0])

    return grab("I:"), grab("Peak:")


# --- narration -------------------------------------------------------------------------------------------------------
cues = {c["id"]: c for c in json.load(open(W / "voice/cues.json"))}
voice = {k: read(W / f"voice/cues/{k}.wav") for k in cues}


def pause(x, a, b):
    """The middle of the quietest 60 ms of a cue between two times: the aligner puts some words 0.1 s late."""
    n = int(0.06 * SR)
    p = [int(a * SR) + k for k in range(0, int((b - a) * SR) - n, 48)]
    return min(p, key=lambda k: float((x[k : k + n] ** 2).sum())) + n // 2


def without(cue, first, last, cut):
    """Take words out of a cue between the pauses on either side of them, `cut` seconds in all; silence fills the rest."""
    w = cues[cue]["words"]
    i = next(k for k, v in enumerate(w) if v[0].strip(".,").lower() == first)
    j = next(k for k, v in enumerate(w) if k >= i and v[0].strip(".,").lower() == last)
    x, pre = voice[cue], cues[cue]["pre"]
    a, b = (pause(x, pre + sum(w[k - 1][1:]) / 2, pre + sum(w[k][1:]) / 2) for k in (i, j + 1))
    voice[cue] = np.concatenate([x[:a], np.zeros((b - a - int(cut * SR), x.shape[1]), x.dtype), x[b:]])
    cues[cue]["words"] = w[:i] + [[t, s - cut, e - cut] for t, s, e in w[j + 1 :]]
    cues[cue]["dur"] = len(voice[cue]) / SR - pre


# Live opens the window by itself when a plug-in is loaded
without("start1", "click", "wrench", 0.742)

film: dict[str, Any] = {"fps": FPS, "voice": [], "shots": [], "marks": [], "chapters": []}
sounds = []
now = 0.0


def f(t):
    return round(t * FPS)


def say(cue, t):
    film["voice"].append({"id": cue, "at": t, "dur": cues[cue]["dur"]})
    return t + cues[cue]["dur"]


def word(cue, text, nth=0):
    at = next(v["at"] for v in film["voice"] if v["id"] == cue)
    return at + [s for w, s, e in cues[cue]["words"] if w.strip(".,:;?").lower() == text.lower()][nth]


GAIN = {
    "push": -3.7,
    "shave": 0.2,
    "room": -0.9,
    "duck": -0.8,
    "duck2": -0.8,
    "voice": -0.6,
    "snap": -1.0,
    "zap": -0.3,
    "master": -4.8,
    "ab": 5.6,
    "tour2": -0.6,
    "tips": 0.6,
}
GRID = {"tour2": 1.2859, "tips": 1.1931}
# when each click lands in the tour take, in seconds
TOUR = {"multi": 6.38, "clip": 8.65, "limit": 10.99, "library": 16.89, "drums": 21.45, "lift": 24.69, "gain": 31.43}
UNDER = {"master": 8.0, "snap": 5.0, "tips": 14.0}


def play(take, first, bars, t, trim=0.0, bar=BAR, under=0.0):
    """Sound: `bars` bars of a Live take from bar `first`, at film time t. Returns where it ends."""
    a = GRID.get(take, 0.0) + (first - 1) * bar
    sounds.append(
        {
            "take": take,
            "from": a,
            "at": t,
            "dur": bars * bar,
            "gain": GAIN[take] + trim,
            "under": UNDER.get(take, 11.0) + under,
        }
    )
    return t + bars * bar


def shot(t, kind, src, start=0.0, **k):
    """Picture from film time t until the next shot. `start` is the time in the source."""
    film["shots"].append({"at": f(t), "kind": kind, "src": src, "from": f(start), **k})


def bar_at(take, b):
    return GRID.get(take, 0.0) + (b - 1) * BAR


def cam(*keys):
    """[seconds into the shot, x, y, width, height] of what to look at, in the source's own points"""
    return [list(map(float, k)) for k in keys]


def ring(a, b, x, y, w, h, **k):
    return {"a": f(a), "b": f(b), "x": x, "y": y, "w": w, "h": h, **k}


def mark(a, b, kind, **k):
    film["marks"].append({"a": f(a), "b": f(b), "kind": kind, **k})


def chapter(t, n, title, dur=3.4):
    film["chapters"].append({"at": f(t), "title": title.replace("\n", " ")})
    mark(t, t + dur, "chapter", n=n, title=title)


ALL = (0, 0, 1280, 800)
HORIZON = (48, 84, 840, 276)
STAGES = (48, 356, 1190, 104)
PAGE = (40, 468, 1210, 280)
VALUES = (905, 470, 330, 250)
DISPLAY = (400, 470, 470, 270)
METERS = (888, 100, 370, 260)
MACROS = (40, 744, 1000, 56)

# --- 1. the problem -----------------------------------------------------------------------------------------------
t0 = now
shot(t0, "blend", "open")
film["chapters"].append({"at": 0, "title": "Loud is hard"})
t = play("push", 1, 4, t0)
shot(
    t,
    "live",
    "push",
    bar_at("push", 1),
    cam=cam((0, 0, 0, 2560, 1349), (4.6, 0, 0, 1500, 790)),
    label=["A drum loop in Live", ""],
)
t = play("push", 1, 4, t)
say("open1", t0 + 2.35)
say("open2", t0 + 7.05)
shot(
    t,
    "ui",
    "push",
    bar_at("push", 5),
    cam=cam((0, *ALL), (2.6, *HORIZON)),
    label=["Limiter only, pushed 12 dB", "Grey is the drums going in. Orange is what's left."],
)
t1 = t
t = play("push", 5, 4, t)
e = say("open3", t - 0.1)
t = play("push", 5, 4, t)
shot(word("open3", "hit") - 0.5, "graph", "gain", take="push", bar=5, sync=f(t1 + 4 * BAR))
t = play("push", 5, 4, t)
say("open4", t - 3.0)
shot(
    t,
    "ui",
    "push",
    bar_at("push", 9),
    cam=cam((0, *HORIZON), (3.2, *HORIZON), (4.4, *ALL)),
    label=["Clip first, then limit", "Same 12 dB push. Same ceiling, at -1 dB."],
)
t = play("push", 9, 8, t)
t2 = t + 2 * BAR
say("open5", t2 - 4.62)
shot(word("open5", "limiter") - 0.2, "graph", "work")
t = play("push", 9, 2, t)
shot(t2, "blend", "title")
mark(t2 + 0.1, t2 + 6.4, "title")
t = play("push", 9, 5, t)
now = t2 + 6.9

# --- 2. why loud is hard: Blender, driven by the same loop ------------------------------------------------------------
for k in ("why1", "why2", "why3"):
    shot(now, "blend", k)
    say(k, now)
    film.setdefault("scene", {})[k] = now
    now = f(now + {"why1": 16.33, "why2": 8.27, "why3": 15.6}[k]) / FPS
s = film["scene"]
note = "An illustration, built from the drum loop you just heard"
mark(s["why1"] + 1.0, s["why1"] + 5.2, "note", text=note)
mark(word("why1", "spikes"), word("why1", "low") - 0.3, "word", text="Kicks and snares", color=STAGE["clip"])
mark(word("why1", "low"), word("why1", "above") - 0.3, "word", text="Body, tails, room", color="#c9d2de")
mark(word("why1", "ceiling"), s["why1"] + 16.0, "word", text="The ceiling", color=STAGE["clip"])
for _, a, b, name, tone in (
    ("spread", "spread", "lift", "Chirp", "chirp"),
    ("lift", "lift", "shaves", "Multiband", "multi"),
    ("shave", "shaves", "only", "Clip", "clip"),
    ("limit", "limit", None, "Limit", "ink"),
):
    a = word("why3", a) - 0.15
    b = word("why3", b) - 0.35 if b else a + 2.2
    mark(a, b, "word", text=name, color=STAGE[tone])
now += 0.35

# --- 3. getting started ---------------------------------------------------------------------------------------------
t0 = now
film["chapters"].append({"at": f(t0), "title": "Get started in Live"})
say("start1", t0 + 0.2)
opened = word("start1", "here") - 0.15


def at(w):
    return word("start1", w) - t0


shot(
    t0,
    "still",
    "browser",
    cam=cam((0, 0, 0, 1010, 568), (at("Plug-Ins") - 0.9, 0, 200, 560, 273), (at("search") - 0.3, 0, 40, 810, 300)),
    rings=[
        ring(at("Plug-Ins") - 0.1, at("search") - 0.1, 9, 350, 260, 18),
        ring(at("Peak") - 0.3, at("Drop"), 50, 62, 700, 19),
        ring(at("Drop") + 0.1, opened - t0 + 0.4, 273, 240, 522, 18),
    ],
    label=["Plug-Ins, then search", "Double-click it, or drag it onto a track"],
)
shot(opened, "live", "tour1", 3.7, cam=cam((0, 0, 40, 1960, 1040)), label=["Peak Mantle opens on the track", ""])
shot(
    opened + 1.9,
    "still",
    "wrench",
    cam=cam((0, 236, 1112, 330, 190)),
    label=["Closed it? Click the wrench", ""],
    rings=[ring(0.35, 9, 281, 1125, 18, 18)],
)
t = cues["start1"]["dur"] + t0 + 2.75
m0 = f(t) / FPS
t = play("tour2", 1, 3, m0)
t = play("tour2", 2, 1, t)  # bar 4 holds the first click, which belongs to the line after this one
shift = t - bar_at("tour2", 3)  # film time minus source time, from here to the end of the section
shot(
    m0,
    "ui",
    "tour2",
    bar_at("tour2", 1),
    cam=cam((0, *ALL), (1.9, *STAGES)),
    label=["Sound runs left to right", ""],
    stages=True,
)
shot(t, "ui", "tour2", bar_at("tour2", 3), cam=cam((0, *STAGES)), stages=True)
t = play("tour2", 3, 29, t)
go = TOUR["multi"] + shift - 7.75
say("start2", go)
for name, w, x in (
    ("chirp", "Chirp", 60),
    ("multi", "Multiband", 292),
    ("clip", "Clip", 525),
    ("limit", "Limit", 757),
    ("ink", "Output", 990),
):
    mark(
        word("start2", w) - 0.05, word("start2", w) + (0.95 if w != "Output" else 1.2), "stage", x=x, color=STAGE[name]
    )
c = word("start2", "Click") - 0.35
shot(
    c,
    "ui",
    "tour2",
    c - shift,
    cam=cam((0, *STAGES), (0.1, *ALL)),
    label=["Click a stage to open it", ""],
    clicks=[
        [f(TOUR["multi"] + shift - c), 408, 432],
        [f(TOUR["clip"] + shift - c), 641, 432],
        [f(TOUR["limit"] + shift - c), 873, 432],
    ],
)
e = say("start3", go + cues["start2"]["dur"] + 0.45)
c = word("start3", "In") - 0.2
shot(
    c,
    "ui",
    "push",
    bar_at("push", 5) + (c - shift - bar_at("tour2", 1)) % (4 * BAR),
    cam=cam((0, *HORIZON)),
    free=True,
    label=["Grey in, orange out", "The line is your ceiling"],
    rings=[ring(word("start3", "line") - c - 0.3, word("start3", "line") - c + 1.6, 74, 153, 800, 16)],
)
e = say("start4", e + 0.35)
c = TOUR["library"] + shift - 0.25
shot(
    c,
    "ui",
    "tour2",
    c - shift,
    cam=cam(
        (0, *HORIZON),
        (0.1, *ALL),
        (1.6, 40, 468, 1210, 290),
        (word("start4", "each") - c - 0.2, *ALL),
        (word("start4", "macros") - c - 0.7, 30, 700, 1010, 100),
    ),
    label=["34 presets, sorted by job", "Click the preset name at the top"],
    clicks=[[f(0.25), 640, 28], [f(TOUR["drums"] + shift - c), 443, 496], [f(TOUR["lift"] + shift - c), 130, 566]],
    rings=[ring(word("start4", "macros") - c - 0.2, word("start4", "sound") - c + 0.4, 46, 754, 962, 42)],
)
e = say("start5", max(e + 0.3, TOUR["gain"] + shift - 2.75))
c = word("start5", "One") - 0.15
shot(
    c,
    "ui",
    "tour2",
    c - shift,
    cam=cam((0, *ALL), (1.0, *METERS)),
    label=["Auto-Gain on", "Judge the sound, not the volume"],
    clicks=[[f(TOUR["gain"] + shift - c), 918, 329]],
    rings=[ring(TOUR["gain"] + shift - c, TOUR["gain"] + shift - c + 3.4, 902, 318, 118, 24)],
)
sounds[-1]["dur"] = np.ceil((e + 0.5 - sounds[-1]["at"]) / BAR) * BAR
now = sounds[-1]["at"] + sounds[-1]["dur"]

# --- 4. drums -------------------------------------------------------------------------------------------------------
t0 = now
chapter(t0, 1, "Louder drums that\nstill hit hard")
shot(t0, "live", "shave", bar_at("shave", 1), cam=cam((0, 0, 0, 2560, 1349), (3, 300, 60, 2260, 1190)), dim=3.2)
t = t0
for _ in range(3):
    t = play("shave", 1, 2, t)
say("drum1", t - 7.75)
c = word("drum1", "Go") - 0.2
shot(
    c,
    "ui",
    "shave",
    c - (t - 2 * BAR) + 0.0 if c >= t - 2 * BAR else c - (t - 4 * BAR),
    cam=cam((0, *ALL), (1.9, *PAGE)),
    label=["Clip page, Perceptual", "Then bring up the Drive"],
    rings=[
        ring(word("drum1", "Clip") - c - 0.1, word("drum1", "Clip") - c + 0.9, 552, 372, 180, 84),
        ring(word("drum1", "Perceptual") - c - 0.1, word("drum1", "Perceptual") - c + 1.0, 56, 613, 170, 24),
        ring(word("drum1", "Drive") - c - 0.3, 40, 914, 488, 136, 58),
    ],
)
shot(
    t,
    "ui",
    "shave",
    bar_at("shave", 3),
    cam=cam((0, *PAGE), (3.4, *HORIZON), (7.2, *ALL)),
    label=["Drive, 0 to 12 dB", "Auto-Gain is on, so the level stays matched"],
    rings=[ring(0, 3.0, 914, 488, 136, 58)],
)
t = play("shave", 3, 6, t)
# bars 15 and 16: by then the display has scrolled the Delta bars before them away
shot(
    t,
    "ui",
    "shave",
    bar_at("shave", 15),
    cam=cam((0, *ALL), (0.4, *METERS)),
    label=["24 bands, like your ear", "It hides the clipping where it's hardest to hear"],
)
say("drum2", t + 0.2)
for _ in range(4):
    t = play("shave", 15, 2, t)
say("drum3", t - cues["drum3"]["dur"] - 0.25)
c = word("drum3", "If") - 0.2
shot(
    c,
    "ui",
    "shave",
    bar_at("shave", 15) + (c - t) % (2 * BAR),
    cam=cam((0, *ALL)),
    label=["Press Delta", "Hear only what's being changed"],
    rings=[ring(word("drum3", "press") - c - 0.1, 30, 1062, 318, 98, 24)],
)
shot(
    t,
    "ui",
    "shave",
    bar_at("shave", 9),
    cam=cam((0, *ALL), (2.4, *HORIZON)),
    label=["Delta: just the difference", ""],
    rings=[ring(0, 1.8, 1062, 318, 98, 24)],
)
t = play("shave", 9, 4, t)
say("drum4", t - 1.5)
c = t
t = play("shave", 9, 4, t)
t = play("shave", 9, 2, t)
e = word("drum4", "Ease") - 0.2
shot(e, "graph", "shave")
t = play("shave", 1, 2, t)
mark(t - 2 * BAR, t, "ab", text="Before", side=0)
shot(t - 2 * BAR, "ui", "shave", bar_at("shave", 1), cam=cam((0, *ALL)))
shot(t, "ui", "shave", bar_at("shave", 15), cam=cam((0, *ALL)))
mark(t, t + 2 * BAR, "ab", text="After", side=1)
t = play("shave", 15, 2, t)
now = t

# --- 5. room ---------------------------------------------------------------------------------------------------------
t0 = now
chapter(t0, 2, "A loop with no\nroom around it")
shot(t0, "live", "room", bar_at("room", 1), cam=cam((0, 0, 0, 2560, 1349), (3, 0, 0, 2260, 1190)), dim=3.2)
t = play("room", 1, 4, t0)
t = play("room", 1, 4, t)
say("room1", t - 9.2)
c = word("room1", "Load") - 0.2
shot(
    c,
    "ui",
    "room",
    bar_at("room", 1) + c - (t - 4 * BAR),
    cam=cam((0, *ALL)),
    label=["Drum Bus, Room Lift", "Then turn up the Depth"],
    rings=[
        ring(word("room1", "Room") - c - 0.1, word("room1", "Room") - c + 1.0, 560, 14, 230, 28),
        ring(word("room1", "Depth") - c - 0.3, 40, 914, 480, 136, 58),
    ],
)
shot(
    t,
    "ui",
    "room",
    bar_at("room", 5),
    cam=cam((0, *ALL), (0.6, *PAGE), (4.4, *ALL)),
    label=["Depth, 0 to 100%", ""],
    rings=[ring(0, 4.2, 914, 480, 136, 58)],
)
t = play("room", 5, 4, t)
shot(t, "ui", "room", bar_at("room", 9), cam=cam((0, *ALL), (0.2, *HORIZON)), label=["Listen between the hits", ""])
t = play("room", 9, 4, t)
say("room2", t + 0.15)
shot(word("room2", "It") - 0.2, "graph", "room")
t = play("room", 9, 4, t)
t = play("room", 9, 4, t)
shot(
    t,
    "ui",
    "room",
    bar_at("room", 13),
    cam=cam((0, *ALL), (0.2, *PAGE), (5.4, *ALL)),
    label=["Around 60% to start", ""],
    rings=[ring(0.2, 4.6, 914, 480, 136, 58)],
)
say("room3", t + 0.3)
t = play("room", 13, 4, t)
t = play("room", 13, 2, t)
now = t

# --- 6. kick and bass -------------------------------------------------------------------------------------------------
t0 = now
chapter(t0, 3, "A kick and a bass\nthat fight")
shot(t0, "live", "duck", bar_at("duck", 1), cam=cam((0, 0, 0, 2560, 1349), (3, 0, 0, 1700, 895)), dim=3.2)
t = t0
for _ in range(5):
    t = play("duck", 1, 4, t)
t = play("duck", 1, 1, t)
e = say("bass2", t - cues["bass2"]["dur"] - 0.2)
e = say("bass1", word("bass2", "Let's") - cues["bass1"]["dur"] - 0.45)
shot(word("bass1", "They") - 0.2, "graph", "clash", sync=f(t0))
shot(word("bass1", "usual") - 0.4, "graph", "whole", sync=f(t0))
c = word("bass2", "Let's") - 0.15


def where(x):
    return bar_at("duck", 1) + (x - t0) % (4 * BAR)


shot(c, "ui", "duck2", bar_at("duck2", 2) + (c - t0) % BAR, cam=cam((0, *ALL)), label=["Only the lows", ""])
c = word("bass2", "Pick") - 0.2
shot(
    c,
    "still",
    "device",
    cam=cam((0, 236, 1112, 330, 190)),
    label=["Sidechain: Kick", "In Live's device, bottom left"],
    rings=[ring(0.4, 1.95, 248, 1144, 104, 32)],
)
c = word("bass2", "Tell") - 0.2
shot(
    c,
    "ui",
    "duck2",
    bar_at("duck2", 2) + (c - t0) % BAR,
    cam=cam((0, *PAGE)),
    label=["Output page", "Follower listens to: Sidechain"],
    rings=[ring(0.4, 2.1, 50, 580, 136, 44)],
)
c = word("bass2", "in") - 0.45
shot(
    c,
    "ui",
    "duck",
    where(c),
    cam=cam((0, 330, 470, 480, 200), (0.05, 330, 470, 480, 200)),
    label=["Matrix: Env to Low Gain", "Amount at -100%"],
    rings=[
        ring(word("bass2", "envelope") - c - 0.3, word("bass2", "turn") - c, 366, 530, 200, 22),
        ring(word("bass2", "turn") - c, 30, 612, 530, 164, 22),
    ],
)
shot(
    t,
    "ui",
    "duck",
    bar_at("duck", 5),
    cam=cam((0, 330, 470, 480, 200), (0.1, *ALL)),
    label=["Only the lows make room", ""],
)
t = play("duck", 5, 4, t)
say("bass3", t + 0.1)
shot(t, "graph", "lows", sync=f(t))
t = play("duck", 9, 4, t)
t = play("duck", 9, 4, t)
shot(
    word("bass3", "So") - 0.2,
    "ui",
    "duck2",
    bar_at("duck2", 9) + (word("bass3", "So") - 0.2 - (t - 8 * BAR)) % (4 * BAR),
    cam=cam((0, *ALL)),
    label=["The kick gets its space", ""],
)
shot(t, "live", "duck", bar_at("duck", 3), cam=cam((0, 0, 0, 2560, 1349)))
mark(t, t + 2 * BAR, "ab", text="Before", side=0)
t = play("duck", 3, 2, t)
shot(t, "live", "duck", bar_at("duck", 7), cam=cam((0, 0, 0, 2560, 1349)))
mark(t, t + 2 * BAR, "ab", text="After", side=1)
t = play("duck", 7, 2, t)
now = t

# --- 7. a voice ----------------------------------------------------------------------------------------------------------
t0 = now
chapter(t0, 4, "A voice that won't\nstay put")
shot(t0, "still", "voice", cam=cam((0, 0, 0, 2560, 1349), (3, 0, 0, 2100, 1106)), dim=3.2)
e = say("voice1", t0 + 0.7)
t = f(e + 0.35) / FPS
shot(t, "live", "voice", 0, cam=cam((0, 0, 0, 1500, 790)), label=["The recording", "A whisper, then a shout"])
recordings = [t]
play("voice", 1, 5.35, t, bar=2.0)
t = f(t + 10.9) / FPS
e = say("voice2", t)
shot(
    t - 0.05,
    "ui",
    "voice",
    12.6,
    cam=cam((0, *ALL)),
    still=True,
    label=["Vocal, Broadcast Lock", ""],
    rings=[ring(word("voice2", "Broadcast") - t - 0.1, 9, 530, 14, 240, 28)],
)
t = f(e + 0.35) / FPS
shot(t, "ui", "voice", 12.0, cam=cam((0, *ALL), (0.3, *HORIZON)), label=["With Broadcast Lock", ""])
recordings.append(t)
play("voice", 7, 5.35, t, bar=2.0)
t = f(t + 10.85) / FPS
e = say("voice3", t)
shot(t - 0.05, "graph", "voice")
now = f(e + 0.4) / FPS

# --- 8. chirp ------------------------------------------------------------------------------------------------------------
t0 = now
chapter(t0, 5, "One tall click\nin the way", 3.3)
say("chirp1", t0 + 0.2)
shot(t0, "still", "chirp", cam=cam((0, 0, 0, 1280, 800), (3.4, 60, 420, 860, 360)), dim=3.2)
t = f(t0 + 3.75) / FPS
shot(t, "blend", "chirp")
say("chirp2", t)
mark(t + 0.6, t + 4.4, "note", text="An illustration, with the plug-in's own measured delays")
mark(word("chirp2", "stack") - 0.1, word("chirp2", "Chirp") - 0.4, "word", text="All at once", color=STAGE["clip"])
mark(word("chirp2", "later") - 0.3, word("chirp2", "Same") - 0.2, "word", text="Up to 9 ms apart", color=STAGE["chirp"])
t = f(t + 15.75) / FPS
say("chirp3", t)
shot(t - 0.05, "still", "snap", cam=cam((0, 0, 0, 1500, 790)), label=["A snap from a synth, dry", ""])
t = f(t + 3.1) / FPS
shot(
    t,
    "live",
    "snap",
    bar_at("snap", 1),
    cam=cam((0, 0, 0, 1500, 790)),
    label=["A snap from a synth, dry", ""],
    hold=True,
)
t = play("snap", 1, 2, t)
shot(
    t,
    "ui",
    "snap",
    bar_at("snap", 4),
    cam=cam((0, *PAGE)),
    label=["Dispersion, 0 to 100%", "Focus 1.5 kHz, 16th order"],
    rings=[ring(0.3, 4.6, 914, 480, 136, 58)],
)
t = play("snap", 4, 4, t)
say("chirp4", t + 0.1)
shot(word("chirp4", "peak") - 0.4, "graph", "snap")
t = play("snap", 9, 6, t)
e = say("chirp5", t - 0.15)
shot(t - 0.2, "graph", "mixed")
e = say("chirp6", e + 0.35)
c = f(e + 0.15) / FPS
shot(word("chirp6", "Or") - 0.2, "still", "zap", cam=cam((0, *ALL), (1.0, *PAGE)), label=["Creative, Laser Chirp", ""])
shot(
    c,
    "ui",
    "zap",
    bar_at("zap", 4),
    cam=cam((0, *PAGE), (6.4, *ALL)),
    label=["Laser Chirp", "Dispersion, 0 to 100%"],
    rings=[ring(0.6, 6.0, 914, 480, 136, 58)],
)
t = play("zap", 4, 7, c)
now = t

# --- 9. the master ----------------------------------------------------------------------------------------------------------
t0 = now
chapter(t0, 6, "Better, or\njust louder?")
shot(t0, "live", "master", bar_at("master", 1), cam=cam((0, 0, 0, 2560, 1349), (3, 0, 0, 2100, 1106)), dim=3.2)
# with Mix at 0 the preset's -1.4 dB output trim still applies, so the untouched mix gets it back
t = play("master", 1, 4, t0, trim=1.4)
say("master1", t0 + 1.1)
t = play("master", 1, 4, t, trim=1.4)
say("master2", t - 4.3)
c = word("master2", "Load") - 0.3
shot(
    c,
    "ui",
    "master",
    bar_at("master", 1) + c - (t - 4 * BAR),
    cam=cam((0, *ALL)),
    label=["Master, Club Loudness", "Loaded on the main output"],
    rings=[ring(0.6, 2.2, 540, 14, 230, 28), ring(word("master2", "Drive") - c - 0.3, 30, 914, 488, 136, 58)],
)
shot(
    t,
    "live",
    "master",
    bar_at("master", 5),
    cam=cam((0, 0, 0, 2560, 1349), (0.5, 700, 380, 1860, 980)),
    label=["Drive, 5 to 13 dB", ""],
)
t = play("master", 5, 4, t)
say("master3", t + 0.1)
shot(
    t,
    "ui",
    "master",
    bar_at("master", 9),
    cam=cam((0, *ALL), (0.4, *HORIZON)),
    label=["Never past the ceiling", ""],
    rings=[ring(word("master3", "goes") - t - 0.2, word("master3", "goes") - t + 1.6, 74, 149, 800, 16)],
)
shot(
    word("master3", "But") - 0.2,
    "live",
    "master",
    bar_at("master", 9) + (word("master3", "But") - 0.2 - t),
    cam=cam((0, 0, 0, 2560, 1349), (0.2, 0, 0, 2300, 1212)),
)
mark(
    word("master3", "But") - 0.1,
    word("master3", "Turn") - 0.3,
    "word",
    text="Better? Or just louder?",
    color=STAGE["ink"],
)
c = word("master3", "Turn") - 0.2
shot(
    c,
    "ui",
    "ab",
    3.0,
    cam=cam((0, *ALL), (0.3, *METERS)),
    still=True,
    label=["Auto-Gain on, then compare", ""],
    rings=[ring(0.6, 9, 902, 318, 118, 24)],
)
t = play("master", 9, 4, t)
t = play("master", 9, 4, t)
for first, text, side in ((3, "Before", 0), (6, "After", 1), (11, "Before", 0), (14, "After", 1)):
    shot(t, "ui", "ab", bar_at("ab", first), cam=cam((0, *ALL)))
    mark(t, t + 2 * BAR, "ab", text=text, side=side, note="Same loudness")
    t = play("ab", first, 2, t)
say("master4", t + 0.1)
shot(t, "graph", "ab")
t = play("ab", 13, 4, t)
t = play("ab", 13, 1, t)
now = t

# --- 10. two last things ------------------------------------------------------------------------------------------------------
t0 = now
film["chapters"].append({"at": f(t0), "title": "Latency, and switching stages off"})
click = 4.59 - bar_at("tips", 1)  # seconds from bar 1 to the recorded click on Direct
lead = 6 * BAR + click - (next(v for w, v, _ in cues["tips1"]["words"] if w.startswith("Direct")) - 0.1)
say("tips1", t0 + lead)
shot(
    t0,
    "ui",
    "tips",
    2.0,
    cam=cam((0, *ALL), (lead + 0.9, 40, 560, 460, 120)),
    still=True,
    label=["Precision", "698 samples, about 15 ms. Live lines it up for you."],
    rings=[ring(word("tips1", "Precision") - t0 - 0.1, word("tips1", "Precision") - t0 + 3.4, 92, 616, 60, 22)],
)
t = play("tips", 1, 2, t0)
t = play("tips", 1, 2, t)
t = play("tips", 1, 2, t)
off = t - bar_at("tips", 1)
c = word("tips1", "If") - 0.2
shot(c, "ui", "tips", 2.0, cam=cam((0, 40, 560, 460, 120)), still=True, label=["Playing or recording through it?", ""])
c = t + click - 0.5
shot(
    c,
    "ui",
    "tips",
    c - off,
    cam=cam((0, 40, 560, 460, 120)),
    label=["Direct", "No delay"],
    clicks=[[f(0.5), 74, 626]],
    rings=[ring(0.6, 30, 53, 616, 42, 22)],
)
two = say("tips2", t0 + lead + cues["tips1"]["dur"] + 0.4)
# after three bars the sound skips two, so the take is at the click on the Chirp tab when this shot opens
off -= 2 * BAR
c = 9.2 + off
switch = 12.98 + off - c  # seconds into the shot of the recorded click on the switch
shot(
    c,
    "ui",
    "tips",
    c - off,
    cam=cam((0, *ALL), (1.8, 40, 468, 860, 290)),
    label=["Every stage has a switch", ""],
    clicks=[[f(switch), 72, 701]],
    rings=[ring(switch - 1.1, 30, 56, 690, 170, 24)],
)
n = int(np.ceil((two + 0.4 - t) / BAR))
t = play("tips", 1, 3, t)
t = play("tips", 6, n - 3, t)
now = t

# --- 11. the end ------------------------------------------------------------------------------------------------------------------
t0 = now
film["chapters"].append({"at": f(t0), "title": "Recap"})
t = play("master", 11, 6 - 4, t0)
t = play("master", 9, 4, t)
say("end1", t0 + 0.3)
for cue, take, src, b, area in (
    ("Shave", "shave", "ui", 15, HORIZON),
    ("Lift", "room", "ui", 10, HORIZON),
    ("Give", "duck", "ui", 6, (330, 470, 480, 200)),
    ("always", "ab", "ui", 6, METERS),
):
    c = word("end1", cue) - 0.2
    shot(c if cue != "Shave" else t0, src, take, bar_at(take, b), cam=cam((0, *ALL), (0.05, *area)))
shot(t, "blend", "outro")
say("end2", t + 0.5)
mark(t + 0.3, t + 30, "end")
t = play("master", 9, 4, t, under=4.0)
t = play("master", 9, 3, t)
now = t + 1.2

# --- sound -----------------------------------------------------------------------------------------------------------------------
film["frames"] = f(now)
N = int(film["frames"] / FPS * SR)
music, talk = np.zeros((N, 2)), np.zeros((N, 2))
spoken = sorted((v["at"] - cues[v["id"]]["pre"], v["at"] + v["dur"]) for v in film["voice"])
grid = np.arange(0, N, 48) / SR
merged = []  # one move down before a passage and one back up after it; short gaps between lines stay down
for a, b in spoken:
    if merged and a - merged[-1][1] < 1.9:
        merged[-1][1] = b
    else:
        merged.append([a, b])
quiet = np.zeros(len(grid))
for a, b in merged:
    quiet = np.maximum(
        quiet, np.minimum(np.clip((grid - (a - 0.45)) / 0.4, 0, 1), np.clip((b + 0.5 - grid) / 0.45, 0, 1))
    )
quiet = quiet * quiet * (3 - 2 * quiet)
takes = {}
edge = int(0.004 * SR)
for c in sounds:
    x = takes.setdefault(c["take"], read(W / f"pub/{c['take']}.wav"))
    a, n = round(c["from"] * SR), round(c["dur"] * SR)
    y = x[a : a + n + edge].copy()
    y[:edge] *= np.linspace(0, 1, edge)[:, None]
    y[n:] *= np.linspace(1, 0, len(y[n:]))[:, None] if len(y) > n else 1
    p = round(c["at"] * SR)
    y = y[: N - p]
    q = np.interp((p + np.arange(len(y))) / SR, grid, quiet)
    music[p : p + len(y)] += y * 10 ** ((c["gain"] - c["under"] * q) / 20)[:, None]
    after = [d for d in sounds if abs(d["at"] - c["at"] - c["dur"]) < 0.02]
    if not after:  # the last clip of a passage fades instead of stopping dead
        k = min(int(1.2 * SR), len(y))
        music[p + len(y) - k : p + len(y)] *= np.linspace(1, 0, k)[:, None] ** 1.5
for v in film["voice"]:
    x = voice[v["id"]]
    p = round((v["at"] - cues[v["id"]]["pre"]) * SR)  # the first word starts `pre` seconds before the cue's own zero
    talk[p : p + len(x)] += x[: N - p]
spec = np.fft.rfft(talk, axis=0)
hz = np.fft.rfftfreq(N, 1 / SR)
talk = np.fft.irfft(spec * (1 / np.sqrt(1 + (70 / np.maximum(hz, 1)) ** 4))[:, None], N, axis=0)
talk *= 10 ** ((-16.0 - lufs(talk)[0]) / 20)


def tame(x, over, ratio, attack, release):
    """Turn down only what rises past `over` dB, with the gain already down when the peak arrives."""
    step = 48
    m = np.abs(x).max(1)
    top = np.array([v.max() for v in np.split(m[: len(m) // step * step], len(m) // step)])
    want = np.minimum(0, (over - db(top)) * (1 - 1 / ratio))
    ahead = np.array([want[max(0, i - 1) : i + attack + 1].min() for i in range(len(want))])
    out, g = np.zeros(len(ahead)), 0.0
    for i, v in enumerate(ahead):
        g = v if v < g else g + (v - g) / release
        out[i] = g
    out = np.convolve(out, np.hanning(attack + 2) / np.hanning(attack + 2).sum(), "same")
    return x * 10 ** (np.interp(np.arange(len(x)) / step, np.arange(len(out)) + 0.5, out) / 20)[:, None]


talk = tame(tame(talk, -12.0, 1.8, 8, 90), -6.2, 20.0, 4, 60)
talk *= 10 ** ((-16.0 - lufs(talk)[0]) / 20)

# a quiet pad and a few soft sounds under the illustrations, which have no recording of their own
bed = np.zeros((N, 2))
rng = np.random.default_rng(7)


def u(n):
    return np.arange(n) / SR


def put(x, t, g):
    p = int(t * SR)
    x = np.stack([x, x], 1) if x.ndim == 1 else x
    bed[p : p + len(x)] += x[: N - p] * 10 ** (g / 20)


def band(x, lo, hi):
    s = np.fft.rfft(x, axis=0)
    h = np.fft.rfftfreq(len(x), 1 / SR)
    g = 1 / np.sqrt(1 + (lo / np.maximum(h, 1)) ** 4) / np.sqrt(1 + (h / hi) ** 4)
    return np.fft.irfft(s * (g[:, None] if x.ndim > 1 else g), len(x), axis=0)


def pad(a, b, notes, g):
    n = int((b - a) * SR)
    x = np.zeros((n, 2))
    for k, m in enumerate(notes):
        for det, ch in ((-0.05, 0), (0.05, 1)):
            w = 440 * 2 ** ((m + det - 69) / 12)
            x[:, ch] += sum(np.sin(2 * np.pi * w * h * u(n) + k * 1.7 + h) / h**2 for h in (1, 2, 3)) * (
                1 + 0.25 * np.sin(2 * np.pi * (0.07 + 0.03 * k) * u(n))
            )
    x *= (np.minimum(1, u(n) / 1.6) * np.minimum(1, (n / SR - u(n)) / 1.4))[:, None]
    put(x / np.abs(x).max(), a, g)


s1, s2, s3 = (film["scene"][k] for k in ("why1", "why2", "why3"))
root = 41
pad(s1 - 0.3, s2 + 0.6, (root, root + 7, root + 12, root + 15), -33)
pad(s2 - 0.6, s3 + 0.6, (root - 2, root + 5, root + 10, root + 14), -32)
pad(s3 - 0.6, s3 + 15.9, (root, root + 7, root + 14, root + 19), -33)
c1 = next(v["at"] for v in film["voice"] if v["id"] == "chirp2")
pad(c1 - 0.3, c1 + 15.6, (root, root + 7, root + 12, root + 19), -33)
thump = np.sin(2 * np.pi * (46 * u(28800) + 26 * (1 - np.exp(-u(28800) * 30)) / 30)) * np.exp(-u(28800) * 9)
put(thump, word("why2", "touches") + 0.10, -15)


def puff(n, lo, hi, env):
    return band(rng.standard_normal((n, 2)), lo, hi) * env[:, None] * 0.3


n = int(1.7 * SR)
hump = np.sin(np.pi * np.linspace(0, 1, n)) ** 2
put(puff(n, 300, 1500, hump), word("why3", "spread") - 0.1, -17)
put(puff(n, 150, 700, hump), word("why3", "lift") - 0.1, -13)
n = int(0.5 * SR)
put(puff(n, 2500, 9000, np.exp(-u(n) * 9) * np.minimum(1, u(n) / 0.02)), word("why3", "shaves") + 0.05, -17)
put(thump, word("why3", "limit") + 1.2, -24)
n = int(1.9 * SR)
hump = np.sin(np.pi * np.linspace(0, 1, n)) ** 2
put(puff(n, 400, 2200, hump), word("chirp2", "Chirp") + 0.2, -18)

mix = music + talk + bed
level, peak = lufs(mix)
trim = min(-15.5 - level, -1.1 - peak)
print(
    f"mix {level:.1f} LUFS, peak {peak:.1f} dBTP, trim {trim:+.1f} dB, voice {lufs(talk)}, music {lufs(music)[0]:.1f}"
)
OUT.mkdir(parents=True, exist_ok=True)
for name, x in (("mix", mix), ("instrumental", music + bed), ("voice", talk), ("music", music), ("bed", bed)):
    y = (x * 10 ** (trim / 20)).astype("f4")
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-f",
            "f32le",
            "-ar",
            str(SR),
            "-ac",
            "2",
            "-i",
            "-",
            "-c:a",
            "pcm_s24le",
            str(OUT / f"{name}.wav"),
        ],
        input=y.tobytes(),
        check=True,
    )
film["trim"] = trim

# --- captions ----------------------------------------------------------------------------------------------------------------------
blocks = []
for v in sorted(film["voice"], key=lambda v: v["at"]):
    line = []
    for i, (w, a, b) in enumerate(cues[v["id"]]["words"]):
        line.append((w, v["at"] + (a if i else -cues[v["id"]]["pre"]), v["at"] + b))
        text = " ".join(q[0] for q in line)
        if (len(text) > 34 and w[-1] in ".,:?") or len(text) > 66:
            blocks.append(line)
            line = []
    if line:
        if blocks and len(" ".join(q[0] for q in line)) < 14 and line[0][1] - blocks[-1][-1][2] < 0.5:
            blocks[-1] += line
        else:
            blocks.append(line)


def stamp(t, sep):
    k = round(t * 1000)
    return f"{k // 3600000:02}:{k // 60000 % 60:02}:{k // 1000 % 60:02}{sep}{k % 1000:03}"


def fold(text):
    if len(text) <= 42:
        return text
    spaces = [i for i, ch in enumerate(text) if ch == " "]
    i = min(spaces, key=lambda i: abs(i - len(text) / 2))
    return text[:i] + "\n" + text[i + 1 :]


# what the recording in the voice section says, timed from its start
SAID = (
    (0.0, 4.6, "Far from the microphone, the house had been empty for eleven years."),
    (4.8, 6.7, "So who turned the lights on?"),
    (7.0, 8.3, "Nobody answered."),
    (8.5, 10.6, "Of course nobody answered!"),
)
times = [[b[0][1], b[-1][2] + 0.35, fold(" ".join(q[0] for q in b))] for b in blocks]
times += [[t + a, t + b, fold(f"\u201c{x}\u201d")] for t in recordings for a, b, x in SAID]
times.sort()
for p, q in itertools.pairwise(times):
    p[1] = min(p[1], q[0] - 0.02)
assert all(a < b for a, b, _ in times), "a caption ends before it starts"
(OUT / "captions.srt").write_text(
    "\n".join(f"{i}\n{stamp(a, ',')} --> {stamp(b, ',')}\n{x}\n" for i, (a, b, x) in enumerate(times, 1))
)
(OUT / "captions.vtt").write_text(
    "WEBVTT\n\n" + "\n".join(f"{stamp(a, '.')} --> {stamp(b, '.')}\n{x}\n" for a, b, x in times)
)


# --- the graphics, measured from the same recordings ---------------------------------------------------------------------------------
def cut(take, first, bars, path=None):
    x = read(path or W / f"pub/{take}.wav")
    a = round((GRID.get(take, 0) + (first - 1) * BAR) * SR)
    return x[a : a + round(bars * BAR * SR)]


def ups(x, n):  # the largest sample in each of n slices
    m = np.abs(x).max(1)
    return np.array([v.max() for v in np.array_split(m, n)])


def rms(x, n):
    m = (x**2).mean(1)
    w = np.ones(480) / 480
    return db(np.sqrt(np.maximum(np.convolve(m, w, "same"), 1e-10)))[np.linspace(0, len(m) - 1, n).astype(int)]


def only(x, lo, hi):
    s = np.fft.rfft(x, axis=0)
    h = np.fft.rfftfreq(len(x), 1 / SR)
    g = 1 / np.sqrt(1 + (lo / np.maximum(h, 1)) ** 8) / np.sqrt(1 + (h / hi) ** 8)
    return np.fft.irfft(s * g[:, None], len(x), axis=0)


def pack(v, k=3):
    return [round(float(x), k) for x in v]


def one(v):
    return round(float(v), 1)


def top(x):
    return one(db(np.abs(x).max()))


g = film["graphs"] = {}
trace = np.loadtxt(W / "probe/take-push.csv", delimiter=",")


def gr(first, bars, n):
    return np.array(
        [
            trace[(trace[:, 0] >= a) & (trace[:, 0] < b), 1].max()
            for a, b in zip(
                *(lambda e: (e[:-1], e[1:]))(np.linspace((first - 1) * BAR, (first - 1 + bars) * BAR, n + 1)),
                strict=False,
            )
        ]
    )


drums = read(W / "stems/t-drums.wav")
g["gain"] = {"wave": pack(ups(cut("push", 5, 4), 420)), "gr": pack(gr(5, 4, 420), 2), "bars": 4}
g["work"] = {
    "a": pack(gr(5, 2, 280), 2),
    "b": pack(gr(11, 2, 280), 2),
    "maxA": one(gr(5, 4, 500).max()),
    "maxB": one(gr(10, 4, 500).max()),
}
a, b = cut("shave", 1, 2), cut("shave", 15, 2)
g["shave"] = {
    "a": pack(ups(a, 460)),
    "b": pack(ups(b, 460)),
    "peakA": top(a),
    "peakB": top(b),
    "lufsA": one(lufs(cut("shave", 1, 2))[0]),
    "lufsB": one(lufs(cut("shave", 15, 2))[0]),
}
a, b = cut("room", 1, 2), cut("room", 9, 2)
g["room"] = {"a": pack(rms(a, 460), 1), "b": pack(rms(b, 460), 1)}


def frames(x):
    return np.sort([db(np.sqrt((x[i : i + 960] ** 2).mean())) for i in range(0, len(x) - 960, 960)])


def quietest(x):
    return one((lambda v: v[: int(0.3 * len(v))].mean())(frames(x)))


g["room"].update(
    gapA=quietest(cut("room", 1, 4)),
    gapB=quietest(cut("room", 9, 4)),
    lufsA=one(lufs(cut("room", 1, 4))[0]),
    lufsB=one(lufs(cut("room", 9, 4))[0]),
)
kick = read(W / "stems/t-kick.wav")[: int(4 * BAR * SR)]
bass = read(W / "probe/take-duck.wav")
dry, wet = bass[: int(4 * BAR * SR)], bass[int(8 * BAR * SR) : int(12 * BAR * SR)]
n = 420


def lin(x):
    return ups(x, n)


lows, growl = lambda x: only(x, 20, 110), lambda x: only(x, 400, 8000)
kl = lin(kick) / lin(kick).max()
la, lb, ga, gb = lin(lows(dry)), lin(lows(wet)), lin(growl(dry)), lin(growl(wet))
g["bass"] = {
    "kick": pack(kl),
    "lowA": pack(la / la.max()),
    "lowB": pack(lb / la.max()),
    "growlA": pack(ga / ga.max()),
    "growlB": pack(gb / ga.max()),
}
loud = np.abs(kick).max(1)
starts, i = [], 0
while i < len(loud):
    if loud[i] > 0.3 * loud.max():
        starts.append(i)
        i += int(0.14 * SR)
    else:
        i += 48


def dip(fn):  # the deepest 20 ms after a kick, over all of them
    a, b = fn(dry), fn(wet)

    def e(x, w):
        return sum((x[i + w * 48 : i + (w + 20) * 48] ** 2).sum() for i in starts)

    return min(float(10 * np.log10(e(b, w) / e(a, w))) for w in range(0, 200, 20))


def hard(lo, hi):
    def cutoff(x):
        s = np.fft.rfft(x, axis=0)
        h = np.fft.rfftfreq(len(x), 1 / SR)
        return np.fft.irfft(s * ((h >= lo) & (h <= hi))[:, None], len(x), axis=0)

    return cutoff


g["bass"]["dropLow"], g["bass"]["dropGrowl"] = one(dip(hard(20, 110))), one(dip(hard(400, 8000)))
whole = np.ones(n)  # what ducking everything by the same amount would do
ratio = np.minimum(1, lb / np.maximum(la, 1e-4))
g["bass"]["wholeLow"], g["bass"]["wholeGrowl"] = pack(la / la.max() * ratio), pack(ga / ga.max() * ratio)
spoken_take = read(W / "pub/voice.wav")


def part(a, b, o):
    return one(lufs(spoken_take[int((a + o) * SR) : int((b + o) * SR)])[0])


g["voice"] = [
    {"text": s, "a": part(p, q, 0), "b": part(p, q, 12)}
    for s, p, q in (
        ("The house had been empty for eleven years.", 0, 4.6),
        ("So who turned the lights on?", 4.8, 6.65),
        ("Nobody answered.", 7.0, 8.15),
        ("Of course nobody answered!", 8.35, 10.55),
    )
]
first = read(W / "pub/voice.wav")
g["voicePeak"] = [top(first[: 12 * SR]), top(first[12 * SR : 24 * SR])]
# one snap, before and after, 20 ms
q = cut("snap", 1, 1), cut("snap", 13, 1)
i = int(np.argmax(np.abs(q[0][:, 0]))) - int(0.002 * SR)
k = int(0.020 * SR)
g["snap"] = {
    "a": pack(q[0][i : i + k, 0]),
    "b": pack(q[1][i : i + k, 0]),
    "peakA": one(lufs(q[0])[1]),
    "peakB": one(lufs(q[1])[1]),
    # the plug-in reads stored samples, and the raw click's highest point falls between two of them
    "samples": one(top(q[1]) - top(read(W / "stems/t-snap.wav"))),
    "lufsA": one(lufs(cut("snap", 1, 3))[0]),
    "lufsB": one(lufs(cut("snap", 13, 3))[0]),
}
mixed = read(W / "probe/chirp-drums.wav"), read(W / "stems/t-drums.wav")
z = int(2 * BAR * SR)
a, b = mixed[1][z : 2 * z], mixed[0][z : 2 * z]
g["mixed"] = {"a": pack(ups(a, 460)), "b": pack(ups(b, 460)), "peakA": top(a), "peakB": top(b)}
# the last 10 ms already hold the other side: bar 9 switches back
a, b = (x[: -SR // 100] for x in (cut("ab", 2, 3), cut("ab", 6, 3)))
g["ab"] = {
    "a": pack(ups(a, 460)),
    "b": pack(ups(b, 460)),
    "peakA": one(lufs(a)[1]),
    "peakB": one(lufs(b)[1]),
    "lufsA": one(lufs(a)[0]),
    "lufsB": one(lufs(b)[0]),
}
print({k: {q: w for q, w in v.items() if not isinstance(w, list)} if isinstance(v, dict) else v for k, v in g.items()})
film["shots"].sort(key=lambda s: s["at"])
follow = []
for i, s in enumerate(film["shots"]):
    end = film["shots"][i + 1]["at"] if i + 1 < len(film["shots"]) else film["frames"]
    clips = [c for c in sounds if c["take"] == s["src"] and f(c["at"]) < end and f(c["at"] + c["dur"]) > s["at"]]
    if s["kind"] not in ("ui", "live") or s.get("still") or s.pop("free", False) or not clips:
        follow.append(s)
        continue
    for c in clips:
        a = max(s["at"], f(c["at"]))
        want = f(c["from"]) + a - f(c["at"])
        if a == s["at"]:
            s["from"] = want
        elif abs(follow[-1]["from"] + a - follow[-1]["at"] - want) > 1:
            follow.append({**s, "at": a, "from": want, "since": a - s["at"]})
            continue
        else:
            continue
        follow.append(s)
    if clips and f(clips[0]["at"]) > s["at"] and s not in follow:
        follow.append(s)
film["shots"] = sorted(follow, key=lambda s: s["at"])
for a, b in zip(film["shots"], film["shots"][1:], strict=False):
    assert b["at"] > a["at"], (a, b)
for v in film["voice"]:
    v["at"], v["dur"] = f(v["at"]), f(v["dur"])
del film["scene"]
json.dump(film, open(HERE / "film.json", "w"), separators=(",", ":"))
over = [(p, q) for (p, pe), (q, _) in itertools.pairwise(spoken) if pe > q - 0.05]
print(
    "frames",
    film["frames"],
    "length",
    stamp(film["frames"] / FPS, "."),
    "shots",
    len(film["shots"]),
    "voices overlap" if over else "",
    over,
)
for c in film["chapters"]:
    print(stamp(c["at"] / FPS, ".")[3:8], c["title"])
