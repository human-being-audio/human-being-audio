"""64 bars at the editor harness tempo. Printed synth parts use the studio's native score renderer."""

import json
import sys
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import ndimage, signal

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from music.score import METER, SR, edge, eq, gain, peak
from series.effects.score_fx import play

here = Path(__file__).resolve().parent
out = here.parent / "public/lc3"


def pos(bar):
    return round(bar * 240 / 172 * SR)


frames = round(64 * 240 / 172 * 30)
n = frames * 1600


def level(x, db):
    return x * gain(db - METER.integrated_loudness(x))


def synth():
    bass = [
        (0, 0.65, 29, 1),
        (0.75, 0.48, 41, 0.78),
        (1.5, 1.42, 29, 1),
        (3.25, 0.56, 32, 0.84),
        (4.0, 1.22, 29, 0.97),
        (5.5, 0.66, 36, 0.9),
        (6.5, 0.36, 34, 0.84),
        (7, 0.83, 32, 0.88),
        (8, 1.2, 25, 1),
        (9.5, 0.49, 37, 0.82),
        (10, 1.43, 32, 0.97),
        (11.55, 0.34, 29, 0.8),
        (12, 1.21, 27, 0.97),
        (13.5, 0.7, 39, 0.77),
        (14.5, 0.7, 36, 0.83),
        (15.25, 0.45, 32, 0.99),
    ]
    keys = []
    for time, notes in [(0, [56, 60, 63, 67]), (6.5, [55, 60, 63, 70]), (8, [53, 60, 63, 68]), (12, [55, 58, 65, 67])]:
        keys.extend(
            (time + j * 0.011, 1.35 if time == 0 or time == 8 else 0.42, key, 0.59) for j, key in enumerate(notes)
        )
    for name, slug, preset, events in [
        ("bass", "lineage", "14-bristol-chest-roller", bass),
        ("keys", "valence", "43-saw-stack-cathedral", keys),
        (
            "pluck",
            "valence",
            "51-comb-resin-pluck",
            [
                (0.5, 0.2, 72, 0.9),
                (1.25, 0.2, 75, 0.8),
                (3.5, 0.15, 67, 0.8),
                (6, 0.16, 70, 0.83),
                (6.75, 0.14, 72, 0.7),
                (8.5, 0.12, 72, 0.7),
                (9.25, 0.4, 75, 0.7),
                (10.75, 0.34, 77, 0.86),
                (12.5, 0.2, 70, 0.81),
                (13.25, 0.2, 67, 0.8),
            ],
        ),
    ]:
        x = play(slug, preset, events, beats=20)
        sf.write(out / (name + ".wav"), signal.resample_poly(x, 300, 301, axis=0), SR, subtype="FLOAT")


def timecode(t):
    m, s = divmod(round(t * 1000), 60000)
    return f"00:{m:02}:{s // 1000:02}.{s % 1000:03}"


def mix():
    dry = np.zeros((n, 2))
    music = np.zeros_like(dry)
    voice = np.zeros_like(dry)

    def add(y, x, start, db, end, fade=90):
        z = x[: min(len(y) - pos(start), pos(end) - pos(start))].copy()
        y[pos(start) : pos(start) + len(z)] += edge(level(z, db), 24, fade)

    for label, a, b in [
        ("drop", 0, 4),
        ("play", 4, 20),
        ("steps", 20, 28),
        ("classic", 28, 36),
        ("phrase", 36, 44),
        ("take", 44, 52),
        ("drop", 52, 60),
    ]:
        x = np.fromfile(out / (label + ".f32"), dtype="f4").reshape(-1, 2).astype(float)
        assert abs(len(x) - pos(b - a)) < 2500 or a == 0
        add(dry, eq(x, 30, "highpass"), a, -17.8, b)
    # Two bars to introduce the tune. Leave the break on its own until the final performance.
    for name, db, freq in [("bass", -21, 30), ("keys", -28, 280), ("pluck", -26, 440)]:
        x = eq(sf.read(out / (name + ".wav"))[0], freq, "highpass")
        if name == "pluck":
            for delay in (0.75, 1.5, 2.25):
                k = pos(delay / 4)
                x[k:] += x[:-k, ::-1] * 0.18
        add(music, x, 0, db, 2, pos(0.8))
        for bar in (52, 56):
            add(music, x, bar, db, bar + 4, 7000)
        if name == "keys":
            add(music, x, 60, -30, 61.6, pos(0.85))

    cues = []
    read, rate = sf.read(out / "read.wav")
    alignment = json.loads((out / "read.json").read_text())
    script = json.loads((here / "lines.json").read_text())
    text = "".join(alignment["characters"])
    # Paragraph timestamps sit at the next consonant. Cut in the breath just before it.
    cuts = [0]
    for i, c in enumerate(text):
        if c == "\n" and text[i - 1] != "\n":
            cuts.append(round((alignment["character_start_times_seconds"][i] - 0.09) * rate))
    cuts.append(len(read))
    for (bar, line), left, right in zip(script, cuts[:-1], cuts[1:], strict=True):
        x = eq(signal.resample_poly(read[left:right], SR, rate), 82, "highpass")
        active = np.flatnonzero(abs(x) > 0.002)
        x = x[max(0, active[0] - 1440) : active[-1] + 3600]
        x = level(edge(np.column_stack([x, x]), 240, 480), -14.5)
        start = pos(bar)
        end = start + len(x)
        assert end < n
        voice[start:end] += x
        cues.append((start / SR, end / SR, line))
    for a, b, txt in [
        (0, 1.9, "Bass and keys fade, leaving the break"),
        (4, 4.9, "Original drum loop"),
        (7.95, 9.25, "Eighth notes tighten into a roll"),
        (12.45, 14.95, "The last two beats play backwards"),
        (16, 18, "Half-time drums"),
        (22, 23.8, "Only beats two and four repeat"),
        (26.4, 27.4, "Reversed hits"),
        (30.45, 32.8, "Classic chops the break"),
        (36, 36.97, "Four-bar drum phrase"),
        (40.6, 42.1, "A stretched hit and a short reply"),
        (44.4, 47.6, "A drum fill played on the pads"),
        (52, 55.5, "Bass and keys return"),
        (56, 59.8, "Half time, then a reversed fill"),
    ]:
        cues.append((pos(a) / SR, pos(b) / SR, "[" + txt + "]"))
    cues.sort()
    srt = []
    vtt = ["WEBVTT\n"]
    for i, (a, b, line) in enumerate(cues):
        if i + 1 < len(cues):
            assert b - cues[i + 1][0] < 0.09, (line, b, cues[i + 1])
            b = min(b, cues[i + 1][0] - 0.025)
        timing = timecode(a) + " --> " + timecode(b)
        srt.append(f"{i + 1}\n" + timing.replace(".", ",") + "\n" + line + "\n")
        vtt.append(timing + " line:6%\n" + line + "\n")
    for ext, items in [("srt", srt), ("vtt", vtt)]:
        (out / ("captions." + ext)).write_text("\n".join(items).rstrip() + "\n")
    # Leave the drums at a fixed gain. Trim only the voice where the sum would overload.
    bed = dry + music
    scale = gain(-15.45 - METER.integrated_loudness(bed + voice))
    room = gain(-2.7) / scale - np.sign(voice) * bed
    assert room.min() > 0, "Lower the backing before mixing in the voice"
    ceiling = (room / np.maximum(1e-8, abs(voice))).min(axis=1)
    limit = ndimage.minimum_filter1d(np.minimum(1, ceiling), 481)
    voice *= ndimage.uniform_filter1d(limit, 479)[:, None]
    result = (bed + voice) * scale
    print("mix", METER.integrated_loudness(result), "peak", 20 * np.log10(abs(result).max()))
    for label, track in [
        ("break", dry),
        ("harmony", music),
        ("voice", voice),
        ("instrumental", peak(bed, -1.7)),
        ("mix", result),
    ]:
        sf.write(out / (label + ".wav"), track, SR, subtype="PCM_24")


if __name__ == "__main__":
    if "--synth" in sys.argv:
        synth()
    else:
        mix()
