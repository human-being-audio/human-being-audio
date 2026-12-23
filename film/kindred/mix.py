"""Mixes the film: each take's own sound at a fixed gain, the opening's one-shots, and the narration on top.

From film/: uv run --isolated --python 3.12 --with-requirements music/requirements.txt kindred/mix.py <work folder>
Writes mix, instrumental and the stems, with SRT and VTT captions, to public/kindred/.
"""

import json
import re
import sys
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import ndimage, signal

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from music.narration import level, timecode
from music.score import METER, SR, edge, eq, gain, peak

here = Path(__file__).resolve().parent
out = here.parent / "public/kindred"
SPEECH, FILM = -16.0, -15.5
# What brings each take about seven under the voice: they were played at whatever level their set had.
LEVEL = dict(map=6, find=2.3, kits=2.3, factory=8.5, voice=1.5, song=3, songwide=5.5, out=4.5, taken=-4.5)
LIBRARY = Path("/Applications/Ableton Live 12 Suite.app/Contents/App-Resources/Core Library/Samples/One Shots/Drums")
FOUR = (
    ("Kick/Kick 808 1.aif", -15),
    ("Hihat/Hihat Closed 2B.aif", -24),
    ("Clap/Clap 808 Light Quick.aif", -18),
    ("Hihat/Hihat Closed 2B.aif", -25),
)


def load(path):
    x, rate = sf.read(path, always_2d=True)
    x = x[:, :2] if x.shape[1] > 1 else np.repeat(x, 2, axis=1)
    return x if rate == SR else signal.resample_poly(x, SR, rate, axis=0)


def add(track, x, at, fades=(0.008, 0.06)):
    start = round(at * SR)
    x = x[: max(0, len(track) - start)].copy()
    into, away = (min(len(x) // 2, round(s * SR)) for s in fades)
    track[start : start + len(x)] += edge(x, max(1, into), max(1, away))


def live(cut, work, n):
    """What Live played under each shot, at one gain a shot and never moved by the voice.

    Every piece runs half a fade past both its ends, so two that meet on a cut cross over instead of dipping."""
    track, takes = np.zeros((n, 2)), {}
    for piece in cut["shots"] + cut["beds"]:
        if piece["sound"] is None:
            continue
        db, into, away = piece["sound"] if isinstance(piece["sound"], list) else [piece["sound"], 0.01, 0.01]
        take = piece["clip"]
        if take not in takes:
            takes[take] = load(work / "takes" / (take + ".wav"))
        early, late = (min(s, 0.02) / 2 for s in (into, away))
        a, b = (round(t * SR) for t in (piece["start"] - early, piece["start"] + piece["seconds"] + late))
        add(track, takes[take][max(0, a) : b] * gain(db + LEVEL.get(take, 0)), piece["at"] - early, (into, away))
    return track


def four(cut, track):
    """The four sounds everyone reaches for, an eighth note apart at 96 BPM, in the pause after they are named."""
    for k, (name, db) in enumerate(FOUR):
        x = load(LIBRARY / name)
        add(track, x[: round(0.9 * SR)] * (gain(db) / abs(x).max()), cut["four"] + k * 0.3125, (0.0005, 0.2))


def one_shot(path, seconds, db, pan):
    """A sound's first moments at a set peak, placed left to right."""
    x = load(path)[: round(seconds * SR)]
    top = abs(x).max()
    side = np.sqrt([1 - pan, 1 + pan])
    return edge(x * side * gain(db) / top, 24, len(x) // 2) if top > 1e-4 and len(x) > 480 else x[:0]


def folder(cut, work, track):
    """The folder itself: a clutter of its sounds before the four, then each bead's own as it lands on the map."""
    sounds, lands = json.loads((work / "map.json").read_text()), json.loads((work / "lands.json").read_text())
    rng = np.random.default_rng(12)
    for t in np.sort(cut["four"] - 0.45 - 6.2 * rng.uniform(0, 1, 74) ** 1.5):
        x = one_shot(sounds[rng.integers(len(sounds))]["path"], 0.5, rng.uniform(-38, -29), rng.uniform(-0.8, 0.8))
        add(track, x, max(0.05, t), (0.0005, 0.05))
    for i in rng.choice(len(sounds), 420, replace=False):
        x = one_shot(sounds[i]["path"], 0.34, rng.uniform(-43, -35), float(np.clip(sounds[i]["x"] / 480, -0.9, 0.9)))
        add(track, x, cut["sort"] + lands[i], (0.0005, 0.05))


def speech(cut, work, n):
    """The read, cut at its pauses. Without one yet, silence of the estimated lengths."""
    track, read = np.zeros((n, 2)), work / "voice.wav"
    if not read.exists():
        return track
    whole, places = load(read), json.loads((work / "voice-places.json").read_text())
    for line in cut["lines"]:
        a, b = (round(s * SR) for s in places[line["cue"]])
        x = eq(whole[a:b], 82, "highpass")
        x, _ = limited(
            level(edge(x, 240, 480), SPEECH), gain(SPEECH + 14)
        )  # hard consonants, before they set the level
        add(track, level(x, SPEECH), line["at"], (0.005, 0.01))
    return track


def phrases(line, said, most=84):
    """A line as captions of at most `most` letters, parted between sentences and timed by the words as they were read."""
    parts = []
    for sentence in re.split(r"(?<=[.?!]) ", line["text"]):
        if len(sentence) > most:
            middle = min((m.start() + 1 for m in re.finditer(", ", sentence)), key=lambda i: abs(i - len(sentence) / 2))
            parts += [sentence[:middle], sentence[middle + 1 :]]
        elif parts and len(parts[-1]) + len(sentence) < most:
            parts[-1] += " " + sentence
        else:
            parts.append(sentence)
    ends = np.cumsum([len(part.split()) for part in parts])
    assert ends[-1] == len(said), f"{line['cue']}: the read has other words than the script"
    return [
        (part, line["at"] + said[end - len(part.split())][0], line["at"] + said[end - 1][1])
        for part, end in zip(parts, ends, strict=True)
    ]


def captions(lines, said):
    srt, vtt = [], ["WEBVTT\n"]
    shown = [phrase for line in lines for phrase in phrases(line, said[line["cue"]])]
    for i, (text, start, until) in enumerate(shown):
        until += 0.4
        if i + 1 < len(shown):
            until = min(until, shown[i + 1][1] - 0.03)
        timing = timecode(start) + " --> " + timecode(until)
        srt.append(f"{i + 1}\n{timing.replace('.', ',')}\n{text}\n")
        vtt.append(f"{timing}\n{text}\n")
    (out / "captions.srt").write_text("\n".join(srt))
    (out / "captions.vtt").write_text("\n".join(vtt))


def limited(x, ceiling):
    """Peaks held under the ceiling with 5 ms of look-ahead; returns the deepest cut in dB as well."""
    need = np.minimum(1, ceiling / np.maximum(1e-8, abs(x).max(axis=1)))
    held = ndimage.uniform_filter1d(ndimage.minimum_filter1d(need, 481), 479)
    return x * held[:, None], -20 * np.log10(held.min())


def together(bed, voice, scale):
    """The film's sound and what is under the voice in it, with room kept for the voice's peaks."""
    bed, cut_by = limited(bed * scale, gain(-2.4))
    voice = voice * scale
    room = gain(-1.6) - np.sign(voice) * bed
    assert room.min() > 0, "Lower the takes before the voice goes on top"
    limit = ndimage.minimum_filter1d(np.minimum(1, (room / np.maximum(1e-8, abs(voice))).min(axis=1)), 481)
    return bed + voice * ndimage.uniform_filter1d(limit, 479)[:, None], bed, cut_by


def main():
    work = Path(sys.argv[1]).expanduser()
    cut = json.loads((here / "cut.json").read_text())
    n = round(cut["seconds"] * SR)
    bed, voice = live(cut, work, n), speech(cut, work, n)
    four(cut, bed)
    folder(cut, work, bed)
    scale = gain(FILM - METER.integrated_loudness(bed + voice))
    for _ in range(3):
        result, under, cut_by = together(bed, voice, scale)
        scale *= gain(FILM - METER.integrated_loudness(result))
    result, under, cut_by = together(bed, voice, scale)
    print(f"takes limited by {cut_by:.1f} dB at most")
    print(f"mix {METER.integrated_loudness(result):.1f} LUFS, peak {20 * np.log10(abs(result).max()):.1f} dBFS")
    for name, track in (
        ("live", under),
        ("voice", result - under),
        ("instrumental", peak(under, -1.6)),
        ("mix", result),
    ):
        sf.write(out / (name + ".wav"), track, SR, subtype="PCM_24")
    words = work / "voice-words.json"
    if words.exists():
        captions(cut["lines"], json.loads(words.read_text()))


main()
