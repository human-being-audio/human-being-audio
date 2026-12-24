"""The timeline in seconds: narration, music and levels. Writes the mix, the captions and `src/phase-weld.json`."""

import itertools
import json
import re
import sys
from pathlib import Path

import numpy as np
import pyloudnorm
import soundfile as sf
from scipy import ndimage, signal

from lab import BUILD, FILM, RATE, band, db, hits

WORK = Path.home() / ".cache/hba-media/work/phase-weld"
TAKES, VOICE, STEMS, OUT = WORK / "takes", WORK / "voice", BUILD / "stems", FILM / "public/pw"
METER = pyloudnorm.Meter(RATE)
LENGTH = 457.0

# Where each chapter's take starts, bar 1 at that second.
KICK, SPEAK, BREAK, PEERS, MAGNET, END = 130.0, 214.6, 280.6, 338.4, 372.2, 427.4
NARRATION = {
    "hook1": 2.0,
    "hook2": 10.6,
    "hook3": 13.4,
    "title": 24.7,
    "what1": 34.3,
    "what2": 47.2,
    "what3": 57.8,
    "what4": 71.9,
    "start1": 78.6,
    "start2": 90.4,
    "start3": 98.9,
    "start4": 106.6,
    "start5": 116.4,
    "kick1": KICK + 0.6,
    "kick2": KICK + 9.2,
    "kick3": KICK + 21.2,
    "kick4": KICK + 31.4,
    "kick5": KICK + 46.6,
    "kick6": KICK + 64.4,
    "break1": BREAK + 1.5,
    "break2": BREAK + 11.0,
    "break3": BREAK + 28.7,
    "break4": BREAK + 39.9,
    "magnet1": MAGNET + 0.8,
    "magnet2": MAGNET + 18.4,
    "magnet3": MAGNET + 32.6,
    "end1": 429.8,
    "end2": 445.4,
}
IN_TAKE = {
    "voice": ("voice-times.json", SPEAK),
    "peers": ("peer-times.json", PEERS),
}  # these lines were played through Live
# When each click lands in its own take, in seconds, read off the footage. A new take needs new ones.
CLICKS = dict(
    menu=2.17,
    choose=4.3,
    hear=6.77,
    send=5.07,
    thru=6.83,
    key=5.33,
    tab=5.53,
    load=5.3,
    open=3.97,
    point=10.73,
    pick=11.23,
)


def first_sound(a):
    return int(np.argmax(np.abs(a).max(1) > 1e-4))


def take(name):
    a, r = sf.read(TAKES / f"{name}.wav")
    assert r == RATE
    return a[first_sound(a) :]


def loudness(a):
    return METER.integrated_loudness(a)


def main():
    cues = {c["id"]: c for c in json.loads((VOICE / "cues.json").read_text())}
    at = dict(NARRATION)
    for file, start in IN_TAKE.values():
        for name, beat in json.loads((WORK / file).read_text())["at"].items():
            at[name] = start + beat / 2
    assert set(at) == set(cues), set(cues) ^ set(at)
    n = round(LENGTH * RATE)
    voice, music = np.zeros((n, 2)), np.zeros((n, 2))

    read, _ = sf.read(VOICE / "read.wav")
    read = signal.sosfilt(signal.butter(2, 75, "highpass", fs=RATE, output="sos"), read)
    lift = 10 ** ((-18.0 - loudness(read)) / 20)
    for name, t in NARRATION.items():
        a = read[round(cues[name]["start"] * RATE) : round(cues[name]["end"] * RATE)] * lift
        a[:240] *= np.linspace(0, 1, 240)
        a[-480:] *= np.linspace(1, 0, 480)
        i = round(t * RATE)
        voice[i : i + len(a)] += a[:, None]

    # a plosive or two stand 8 dB over the read: hold the voice's own peaks, so nothing else has to give way
    top = 10 ** (-5.0 / 20) / np.maximum(np.abs(voice[:, 0]), 1e-9)
    voice *= ndimage.uniform_filter1d(ndimage.minimum_filter1d(np.minimum(1, top), 480), 480)[:, None]

    speaking = np.zeros(n)
    for name, t in NARRATION.items():
        speaking[
            max(0, round((t - 0.25) * RATE)) : round((t + cues[name]["end"] - cues[name]["start"] + 0.15) * RATE)
        ] = 1

    def lay(
        name, start, length, begin=0.0, target=None, gain=None, duck=0.0, fade=(0.01, 0.01), audio=None, whole=False
    ):
        a = take(name) if audio is None else audio
        ref = a if whole else a[round(begin * RATE) : round((begin + length) * RATE)]
        g = 10 ** ((target - loudness(ref)) / 20) if gain is None else gain
        a = a[round(begin * RATE) : round((begin + length) * RATE)] * g
        i = round(start * RATE)
        a = a[: n - i]
        ride = np.ones(len(a))
        if duck:
            # half-second moves, so the bed settles under a line instead of pumping on it
            wide = ndimage.uniform_filter1d(ndimage.maximum_filter1d(speaking, round(0.7 * RATE)), round(0.55 * RATE))
            ride = 10 ** (-duck * wide[i : i + len(a)] / 20)
        for edge, seconds in ((0, fade[0]), (1, fade[1])):
            k = min(len(a), max(1, round(seconds * RATE)))
            curve = np.sin(np.linspace(0, np.pi / 2, k)) ** 2
            if edge:
                ride[-k:] *= curve[::-1]
            else:
                ride[:k] *= curve
        music[i : i + len(a)] += a * ride[:, None]
        return g

    # Sub-bass hardly counts as loudness, so the kick takes are set by their peaks: the limiter must not touch a hit.
    sub = 10 ** (-4.0 / 20) / np.abs(take("kick2")).max()
    lay("kick", 0, 24, gain=sub, duck=3)
    for start, length, fade in ((24, 32, (0.01, 0.02)), (56, 20.5, (0.01, 2.2))):
        lay("kick2", start, length, begin=48, target=-19, duck=11, fade=fade)
    lay("bed", 75.5, 24, begin=0, target=-33, fade=(2.0, 1.0), audio=sf.read(STEMS / "bed.wav")[0])
    lay("kick2", 99.3, 7.6, gain=sub * 0.8, duck=3, fade=(0.01, 1.2))
    demo, _ = sf.read(TAKES / "demo.wav")
    lay("demo", 117.9 + 1.0, 9.6, begin=CLICKS["choose"], target=-20, duck=8, fade=(0.02, 1.6), audio=demo)
    lay("kick2", KICK, 48, gain=sub, duck=4, fade=(0.01, 0.01))
    lay("kick2", KICK + 48, 35, begin=48, gain=sub, duck=9, fade=(0.01, 3.0))
    # The narrator went through these two takes with the music: a little under the bare read, so the voice stays level.
    lay("voice", SPEAK, 64, gain=lift * 1.05, fade=(0.5, 1.0))
    lay("peers", PEERS, 32, gain=lift * 1.05, fade=(0.5, 1.6))
    lay("break", BREAK, 56, target=-17, duck=11, fade=(0.01, 0.6))
    lay("magnet", MAGNET, 55.5, target=-19, duck=8, fade=(0.01, 1.6))
    lay("kick2", END, 29.4, begin=48, target=-19, duck=10, fade=(0.8, 4.5))

    mix = voice + music
    mix *= 10 ** ((-15.5 - loudness(mix)) / 20)
    over = np.abs(signal.resample_poly(mix, 4, 1, axis=0)).max(1).reshape(-1, 4).max(1)
    ceiling = 10 ** (-1.4 / 20)
    need = np.minimum(1, ceiling / np.maximum(over, 1e-9))
    g = ndimage.uniform_filter1d(ndimage.minimum_filter1d(need, 480), 480)
    mix *= g[:, None]
    OUT.mkdir(parents=True, exist_ok=True)
    sf.write(OUT / "mix.wav", mix, RATE, "PCM_24")
    sf.write(WORK / "music-stem.wav", music, RATE, "PCM_24")
    sf.write(WORK / "voice-stem.wav", voice, RATE, "PCM_24")
    peak = db(np.abs(signal.resample_poly(mix, 4, 1, axis=0)).max())
    held = [
        f"{t}-{t + 1} s {db(g[t * RATE : (t + 1) * RATE].min()):.1f} dB"
        for t in range(int(LENGTH))
        if g[t * RATE : (t + 1) * RATE].min() < 0.85
    ]
    print("limiter over 1.4 dB:", held)
    print(f"mix {loudness(mix):.1f} LUFS, {peak:.1f} dBTP, limiter at most {db(g.min()):.1f} dB, {LENGTH} s")

    captions(cues, at)
    kick, sub = (sf.read(STEMS / f"{k}.wav")[0] for k in ("kick", "sub"))
    first = hits(take("kick"), range(64), 24000)
    second = hits(take("kick2"), range(166), 24000)

    def low(a):
        return band(a.mean(1, keepdims=True), 25, 115)[:, 0]

    k, s = low(kick), low(sub)
    sums = [float(np.sqrt(((k + s)[b * 24000 : b * 24000 + 5760] ** 2).mean())) for b in range(4, 40)]
    order = np.argsort(sums) + 4
    waves = {}
    for label, b in (("strong", int(order[-1])), ("weak", int(order[0]))):
        w = slice(b * 24000 - 960, b * 24000 + 6240)
        waves[label] = dict(beat=b, kick=np.round(k[w][::48], 4).tolist(), bass=np.round(s[w][::48], 4).tolist())
    (FILM / "src/phase-weld.json").write_text(
        json.dumps(
            dict(
                length=LENGTH,
                at={k: round(v, 3) for k, v in at.items()},
                dur={k: round(c["end"] - c["start"], 3) for k, c in cues.items()},
                chapters=dict(kick=KICK, voice=SPEAK, break_=BREAK, peers=PEERS, magnet=MAGNET, end=END),
                hook=np.round(first, 2).tolist(),
                hits=np.round(second, 2).tolist(),
                waves=waves,
                events=CLICKS,
            )
        )
    )
    print("spread off", round(float(np.ptp(second[2:44])), 1), "on", round(float(np.ptp(second[48:94])), 1))


def captions(cues, at, folder=WORK):
    rows = []
    for name, c in cues.items():
        text, words = c["text"], c["words"]
        total = c["end"] - c["start"]
        parts = []
        for sentence in re.findall(r"[^.?!]+[.?!,]?", text):
            pieces = sentence.split()
            lines = max(1, -(-len(sentence.strip()) // 80))
            size = len(sentence) / lines
            line = ""
            for piece in pieces:
                if line and lines > 1 and len(line) >= size - 6:
                    parts.append(line)
                    line, lines = piece, lines - 1
                else:
                    line = f"{line} {piece}".strip()
            if parts and len(line) + len(parts[-1]) < 60 and parts[-1][-1] in ".?!":
                parts[-1] += f" {line}"  # two short sentences share a caption
            else:
                parts.append(line)
        count = len(text.split())
        used = 0
        for i, p in enumerate(parts):
            size = len(p.split())
            # the script and the transcript differ by a word here and there: read times at the same fraction
            a = words[min(len(words) - 1, round(used / count * len(words)))][1] if i else 0
            used += size
            b = words[min(len(words) - 1, round(used / count * len(words)))][1] - 0.04 if i < len(parts) - 1 else total
            rows.append((at[name] + max(0, a), at[name] + max(a + 0.4, b), p))
    rows.sort()

    def stamp(t, dot):
        ms = round(t * 1000)
        return f"{ms // 3600000:02}:{ms // 60000 % 60:02}:{ms // 1000 % 60:02}{dot}{ms % 1000:03}"

    def wrap(p):
        if len(p) <= 42:
            return p
        spaces = [m.start() for m in re.finditer(" ", p)]
        cut = min(spaces, key=lambda i: abs(i - len(p) / 2))
        return p[:cut] + "\n" + p[cut + 1 :]

    srt = "\n".join(f"{i}\n{stamp(a, ',')} --> {stamp(b, ',')}\n{wrap(p)}\n" for i, (a, b, p) in enumerate(rows, 1))
    (folder / "captions.srt").write_text(srt)
    vtt = "WEBVTT\n\n" + "\n".join(f"{stamp(a, '.')} --> {stamp(b, '.')}\n{wrap(p)}\n" for a, b, p in rows)
    (folder / "captions.vtt").write_text(vtt)
    late = [r for r, s in itertools.pairwise(rows) if r[1] > s[0] + 0.01]
    print(len(rows), "captions;", len(late), "overlap")


if __name__ == "__main__":
    sys.exit(main())
