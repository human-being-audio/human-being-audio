"""The Backplane film in seconds: narration, music and levels. Writes the mix, the captions and `src/backplane.json`."""

import json
import sys
from itertools import pairwise

import numpy as np
import soundfile as sf
from scipy import ndimage, signal

from racks import BAR, BEAT, FILM, METER, RATE, STEMS, TUNE, WORK, captions, db

TAKES, VOICE, OUT = WORK / "takes", WORK / "voice", FILM / "public/bp"
S = BAR * BEAT / RATE  # a bar: 1.4 seconds, 42 frames
LENGTH = 431.2

# Where each chapter starts. Its card comes up there and its music starts with it.
TITLE, SETUP, LANES, AIR, DIRT, FLOOR, PHONE, SING, END = 23.0, 73.0, 90.4, 120.8, 171.4, 224.6, 284.4, 345.6, 401.6
# Words where a line is cut in two, so that what it says lands on what happens.
HALVES = {
    "hook2": ("Exciting,",),
    "hook3": ("Only",),
    "start3": ("These",),
    "drums5": ("Distort", "Leave"),
    "deep8": ("and",),
    "song5": ("and remember",),
}
NARRATION = {
    "hook1": 0.8,
    "hook2": 3.2,
    "hook2.1": 9.3,
    "hook3": 12.3,
    "hook3.1": 14.7,
    "title": 24.4,
    "what1": 31.4,
    "what2": 40.6,
    "what3": 50.3,
    "what4": 65.8,
    "start1": 75.9,
    "start2": 82.0,
    "start3": LANES + 0.7,
    "start3.1": LANES + 4 * S + 0.4,
    "start4": LANES + 8 * S + 0.3,
    "start5": LANES + 12 * S - 0.7,
    "start6": LANES + 16 * S + 0.6,
    "loop1": AIR + 2.5,
    "loop2": AIR + 9.1,
    "loop3": AIR + 15.6,
    "loop4": AIR + 24.0,
    "loop5": AIR + 28.8,
    "loop6": AIR + 41.0,
    "drums1": DIRT + 2.2,
    "drums2": DIRT + 8.8,
    "drums3": DIRT + 19.8,
    "drums4": DIRT + 26.5,
    "drums5": DIRT + 30.4,
    "drums5.1": DIRT + 24 * S + 0.6,
    "drums5.2": DIRT + 28 * S + 0.6,
    "drums6": DIRT + 44.2,
    "bass1": FLOOR + 2.3,
    "bass2": FLOOR + 8.8,
    "bass3": FLOOR + 23.6,
    "bass4": FLOOR + 38.8,
    "bass5": FLOOR + 46.6,
    "deep1": PHONE + 2.3,
    "deep2": PHONE + 8.9,
    "deep3": PHONE + 13.6,
    "deep4": PHONE + 20.8,
    "deep5": PHONE + 32.6,
    "deep6": PHONE + 36.2,
    "deep7": PHONE + 42.4,
    "deep8": PHONE + 48.4,
    "deep8.1": PHONE + 51.6,
    "song1": SING + 2.3,
    "song2": SING + 8.0,
    "song3": SING + 13.6,
    "song4": SING + 16 * S + 0.3,
    "song5": SING + 24 * S - 1.7,
    "song5.1": SING + 24 * S + 5.4,
    "end1": END + 1.4,
    "end2": END + 18.6,
}
# Names the read says letter by letter, as the plug-in writes them.
SPELLED = {"S T N": "STN", "M S plus Sub": "M/S + Sub", "P L L": "PLL"}
BEND = 10.12  # the curve's first move, in seconds from bar 1 of its take
AGAIN = PHONE + 44.4  # the bent bass through the phone


def loudness(a):
    return METER.integrated_loudness(a)


def take(name):
    a, rate = sf.read(TAKES / f"{name}.wav")
    assert rate == RATE
    return a[int(np.argmax(abs(a).max(1) > 1e-4)) :]


def quiet(read, a, b):
    """The middle of the quietest 60 ms between two times."""
    part = read[round(a * RATE) : round(b * RATE)]
    level = np.convolve(part**2, np.ones(2880) / 2880, "valid")
    return a + (int(level.argmin()) + 1440) / RATE


def spoken(read, a, b):
    """The same stretch without the silence at its ends."""
    part = np.sqrt(np.convolve(read[round(a * RATE) : round(b * RATE)] ** 2, np.ones(960) / 960, "same"))
    on = np.flatnonzero(part > np.percentile(part, 95) * 10 ** (-42 / 20))
    return a + max(0, on[0] / RATE - 0.06), min(b, a + on[-1] / RATE + 0.14)


def halves(cues, read):
    """The cues with the lines in HALVES cut at their words, each piece with its own text and word times."""
    out = {}
    for name, cue in cues.items():
        text, words, start = cue["text"], cue["words"], cue["start"]
        for n, mark in enumerate((*HALVES.get(name, ()), None)):
            here = text.index(mark) if mark else len(text)
            count = len(text[:here].split())
            piece, rest = words[:count], words[count:]
            stop = quiet(read, start + piece[-1][1] + 0.1, start + rest[0][1] + 0.05) if rest else cue["end"]
            first, last = spoken(read, start, stop) if name in HALVES else (start, stop)
            piece = [[w, a - (first - start), b - (first - start)] for w, a, b in piece]
            out[name + (f".{n}" if n else "")] = dict(text=text[:here].strip(), words=piece, start=first, end=last)
            text, words = text[here:], [[w, a - (stop - start), b - (stop - start)] for w, a, b in rest]
            start = stop
    return out


def phone(a):
    """A phone's little speaker: nothing below about 300 Hz, turned up so what is left can be heard."""
    small = signal.sosfilt(signal.butter(4, [300, 8000], "bandpass", fs=RATE, output="sos"), a, axis=0)
    return small * 10 ** (22 / 20)


def main():
    read, _ = sf.read(VOICE / "read.wav")
    cues = halves({c["id"]: c for c in json.loads((VOICE / "cues.json").read_text())}, read)
    assert set(NARRATION) == set(cues), set(NARRATION) ^ set(cues)
    order = sorted(NARRATION, key=lambda name: NARRATION[name])
    assert order == list(cues), "the lines are out of order"
    n = round(LENGTH * RATE)
    voice, music, speaking = np.zeros((n, 2)), np.zeros((n, 2)), np.zeros(n)
    read = signal.sosfilt(signal.butter(2, 75, "highpass", fs=RATE, output="sos"), read)
    lift = 10 ** ((-18.0 - loudness(read)) / 20)
    ends = {}
    for name, at in NARRATION.items():
        a = read[round(cues[name]["start"] * RATE) : round(cues[name]["end"] * RATE)] * lift
        a[:240] *= np.linspace(0, 1, 240)
        a[-480:] *= np.linspace(1, 0, 480)
        i = round(at * RATE)
        voice[i : i + len(a)] += a[:, None]
        ends[name] = at + len(a) / RATE
        speaking[max(0, round((at - 0.25) * RATE)) : round((ends[name] + 0.15) * RATE)] = 1
    close = [f"{a} to {b} {NARRATION[b] - ends[a]:.2f} s" for a, b in pairwise(order) if NARRATION[b] - ends[a] < 0.25]
    print("gaps under a quarter second:", close)
    # a plosive or two stand 8 dB over the read: hold the voice's own peaks, so nothing else has to give way
    top = 10 ** (-5.0 / 20) / np.maximum(np.abs(voice[:, 0]), 1e-9)
    voice *= ndimage.uniform_filter1d(ndimage.minimum_filter1d(np.minimum(1, top), 480), 480)[:, None]
    # half-second moves, so the music settles under a line instead of pumping on it
    under = ndimage.uniform_filter1d(ndimage.maximum_filter1d(speaking, round(0.7 * RATE)), round(0.55 * RATE))

    takes = {name: take(name) for name in ("drums", "loop", "bass", "deep", "song")}
    gains = {name: 10 ** ((-17.5 - loudness(a[: round(4 * S * RATE)])) / 20) for name, a in takes.items()}
    gains["deep"] = 10 ** (-6.0 / 20) / np.abs(takes["deep"]).max()  # a meter hardly hears a sub: set by its peak
    gains["song"] = 10 ** ((-16.5 - loudness(takes["song"][round(12 * S * RATE) : round(28 * S * RATE)])) / 20)

    def lay(name, at, length, begin=0.0, duck=8.0, fade=(0.006, 0.006), gain=0.0, through=None):
        """A stretch of a take on the timeline, all in seconds. `duck` is how far it sits back under the voice."""
        a = takes[name] if isinstance(name, str) else name
        g = gains[name] if isinstance(name, str) else 1.0
        a = a[round(begin * RATE) : round((begin + length) * RATE)] * g * 10 ** (gain / 20)
        a = through(a) if through else a
        i = round(at * RATE)
        a = a[: n - i]
        ride = 10 ** (-duck * under[i : i + len(a)] / 20)
        for edge, seconds in enumerate(fade):
            k = min(len(a), max(1, round(seconds * RATE)))
            curve = np.sin(np.linspace(0, np.pi / 2, k)) ** 2
            if edge:
                ride[-k:] *= curve[::-1]
            else:
                ride[:k] *= curve
        music[i : i + len(a)] += a * ride[:, None]

    lay("drums", 0, 20 * S, duck=8.5, fade=(0.006, 4.0))
    pad = sf.read(STEMS / "pad.wav")[0]
    bed = np.tile(pad, (5, 1))
    lay(bed * 10 ** ((-33 - loudness(pad)) / 20), 27.5, LANES - 27.5, duck=0, fade=(3.0, 1.2))
    lay("loop", LANES, 22 * S, fade=(0.006, 1.6), gain=-1.5)
    lay("loop", AIR, 36 * S - 0.6, begin=16 * S, fade=(0.006, 1.8), gain=-1.5)
    lay("drums", DIRT, 4 * S)
    lay("drums", DIRT + 4 * S, 32 * S)
    lay("drums", DIRT + 36 * S, 1.5 * S, begin=24 * S, fade=(0.006, 2.0))
    lay("bass", FLOOR, 4 * S)
    lay("bass", FLOOR + 4 * S, 12 * S)
    lay("bass", FLOOR + 16 * S, 8 * S, begin=4 * S)
    lay("bass", FLOOR + 24 * S, 18 * S, begin=12 * S, fade=(0.006, 2.4))
    lay("deep", PHONE, 4 * S)
    lay("deep", PHONE + 4 * S, 4 * S)
    lay("deep", PHONE + 8 * S, 4 * S, through=phone, duck=0)
    lay("deep", PHONE + 14 * S, 4 * S, duck=9, fade=(0.8, 0.006))
    lay("deep", PHONE + 18 * S, 4 * S, duck=9)
    bent = PHONE + 33.6 - BEND  # where the take's bar 1 falls once the first bend sits after "So bend it."
    lay("deep", PHONE + 22 * S, 13.6, begin=PHONE + 22 * S - bent, duck=6, fade=(0.02, 0.02))
    lay("deep", AGAIN, 7.4, begin=AGAIN - bent, duck=5, fade=(0.02, 0.05), through=phone)
    lay("deep", PHONE + 51.8, 7.8, begin=PHONE + 51.8 - bent, duck=6, fade=(0.05, 2.0))
    for lap in range(4):
        lay("song", SING + 4 * lap * S, 4 * S, duck=9)
    lay("song", SING + 16 * S, 24 * S, begin=4 * S, duck=10)
    lay("song", END, 16 * S, begin=12 * S, duck=11)
    lay("song", END + 16 * S, 5.6 * S, begin=12 * S, duck=9, fade=(0.006, 5.0))

    mix = voice + music
    mix *= 10 ** ((-15.5 - loudness(mix)) / 20)
    over = np.abs(signal.resample_poly(mix, 4, 1, axis=0)).max(1).reshape(-1, 4).max(1)
    need = np.minimum(1, 10 ** (-1.4 / 20) / np.maximum(over, 1e-9))
    hold = ndimage.uniform_filter1d(ndimage.minimum_filter1d(need, 480), 480)
    mix *= hold[:, None]
    OUT.mkdir(parents=True, exist_ok=True)
    sf.write(OUT / "mix.wav", mix, RATE, "PCM_24")
    sf.write(WORK / "music-stem.wav", music, RATE, "PCM_24")
    sf.write(WORK / "voice-stem.wav", voice, RATE, "PCM_24")
    second = hold[: int(LENGTH) * RATE].reshape(-1, RATE).min(1)
    print("limiter over 1.4 dB:", [f"{t}:{db(g):.1f}" for t, g in enumerate(second) if g < 0.85])
    peak = db(np.abs(signal.resample_poly(mix, 4, 1, axis=0)).max())
    print(f"mix {loudness(mix):.1f} LUFS, {peak:.1f} dBTP, {LENGTH} s, speech {speaking.mean():.0%}")
    captions(cues, NARRATION, WORK)
    for file in (WORK / "captions.srt", WORK / "captions.vtt"):
        text = file.read_text()
        for spoken_as, written in SPELLED.items():
            assert spoken_as in text, spoken_as
            text = text.replace(spoken_as, written)
        file.write_text(text)
    picture(cues, takes)


def picture(cues, takes):
    """What the picture reads: when each line and word starts, and the curves drawn from Live's sound."""
    found = json.loads((WORK / "measured.json").read_text())
    drums = np.abs(takes["drums"][: round(20 * S * RATE)]).max(1).reshape(-1, RATE // 60).max(1)
    low = signal.sosfiltfilt(
        signal.butter(4, [28, 75], "bandpass", fs=RATE, output="sos"), takes["bass"][: round(20 * S * RATE)].mean(1)
    )
    floor = db(np.sqrt(ndimage.uniform_filter1d(low**2, round(0.35 * RATE)))[:: RATE // 10])
    # the bent bass as a phone plays it, once a film frame
    bent = PHONE + 33.6 - BEND
    heard = phone(takes["deep"][round((AGAIN - bent) * RATE) : round((AGAIN + 7.4 - bent) * RATE)]).mean(1)
    heard = np.sqrt(ndimage.uniform_filter1d(heard**2, RATE // 15)[:: RATE // 30])
    table = dict(
        length=LENGTH,
        bar=S,
        at={name: round(at, 3) for name, at in NARRATION.items()},
        said={name: [round(NARRATION[name] + max(0, a), 2) for _, a, _ in cue["words"]] for name, cue in cues.items()},
        chapters=dict(
            title=TITLE, setup=SETUP, lanes=LANES, air=AIR, dirt=DIRT, floor=FLOOR, phone=PHONE, sing=SING, end=END
        ),
        bend=BEND,
        hits=np.round(drums / drums.max(), 3).tolist(),
        floor=np.round(floor, 1).tolist(),
        heardFrom=AGAIN,
        heard=np.round(heard / np.percentile(heard, 98), 3).tolist(),
        punch={k: round(v["punch"], 1) for k, v in found["drums"].items()},
        moved={
            key: {k: round(v, 1) + 0.0 for k, v in found["loop"][name].items()}
            for key, name in (("air", "air down"), ("up", "hits up"), ("gone", "hits down"))
        },
        shapes={k: np.round(v["shape"], 3).tolist() for k, v in found["drums"].items()},
        spectrum={k: np.round(v["spectrum"], 1).tolist() for k, v in found["deep"].items()},
        tune=TUNE,
    )
    (FILM / "src/backplane.json").write_text(json.dumps(table))


if __name__ == "__main__":
    sys.exit(main())
