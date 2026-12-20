"""44 bars. The drums are the only instruments outside HBA-3X12."""

import sys
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import ndimage

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from music.narration import level, narrate
from music.score import METER, SR, edge, eq, gain, peak, play

here = Path(__file__).resolve().parent
out = here.parent / "public/hx"


def pos(bar):
    return round(bar * 2 * SR)


def drums():
    sounds = {
        k: peak(play(k, 2, [(0, 0.23, 36, 0.99)]), 0) for k in ("kick", "crack", "clap", "hat", "open", "shaker", "rim")
    }
    bus = np.zeros((pos(8), 2))

    def hit(name, step, db):
        i = pos((16 * bar + step) / 16)
        x = sounds[name][: len(bus) - i]
        bus[i : i + len(x)] += x * gain(db)

    for bar in range(8):
        for at in [0, 6, 10, 14.06] if bar % 2 else [0, 3.08, 8, 10.05]:
            hit("kick", at, 0 if not at % 4 else -3)
        for at in (4, 12):
            hit("crack", at, -3)
            hit("clap", at + 0.034, -9)
        hit("rim", 7.12, -17)
        for at in range(0, 16, 2):
            if bar == 7 and at >= 12:
                break
            hit("open" if at == 14 else "hat", at, -17 if at % 4 else -21)
            hit("shaker", at + 1.12, -26 if at % 4 else -21)
        if bar in (3, 7):
            hit("rim", 13.12, -10)
            hit("crack", 14.5, -8)
            hit("crack", 15.25, -13)
    sf.write(out / "drums.wav", peak(bus, -2), SR, subtype="PCM_24")


def print_mix():
    synth = np.zeros((pos(44), 2))
    backing = np.zeros_like(synth)
    voice = np.zeros_like(synth)

    def take(label):
        return np.fromfile(out / (label + ".f32"), dtype="f4").reshape(-1, 2).astype(float)

    def lay(bus, x, bar, end, db, fade=3000):
        i, j = pos(bar), pos(end)
        bus[i:j] += edge(level(x[: j - i], db), 40, fade)

    for name, a, b, db in [
        ("ferry", 2, 15, -18.1),
        ("chord", 15, 21, -20.5),
        ("seven", 21, 27, -19.2),
        ("vowel", 27, 33, -20.8),
        ("tail", 41, 44, -24),
    ]:
        lay(synth, take(name), a, b, db, 8400)
    beat = sf.read(out / "drums.wav")[0]
    for bar, end, fade in [(0, 1.5, pos(0.61)), (34, 41, 4800)]:
        lay(backing, beat, bar, end, -20.2, fade)
        lay(synth, take("riff"), bar, 1.87 if bar == 0 else end, -20.8, pos(0.66) if bar == 0 else fade)
        lay(synth, eq(take("stabs"), 240, "highpass"), bar, end, -27.3, fade)
        lay(synth, eq(take("run"), 410, "highpass"), bar, end, -29.5, fade)
    narrate(
        here,
        out,
        pos,
        voice,
        [
            (0, 1.45, "Drums and a syncopated bass riff"),
            (3.84, 4.92, "The upper harmonics fade"),
            (7.52, 8.77, "Faster pulses above the low F"),
            (11, 11.9, "The pulses drift apart"),
            (13.92, 14.95, "The bass changes pitch"),
            (15, 16.2, "A sustained chord"),
            (19, 20.86, "Two chord changes"),
            (21, 22.79, "A skipping arpeggio"),
            (25, 26.87, "The accents shift across the notes"),
            (27, 27.88, "A rising lead"),
            (30, 32.38, "The held note opens into a vowel"),
            (34, 40.98, "Drums, bass, chords and arpeggio"),
        ],
    )
    # Fixed levels per performance. Reserve headroom for the synth attacks even during speech.
    bed = synth + backing
    scale = gain(-15.65 - METER.integrated_loudness(bed + voice))
    room = gain(-2.5) / scale - np.sign(voice) * bed
    limit = ndimage.minimum_filter1d(np.minimum(1, np.maximum(0, room / np.maximum(1e-9, abs(voice))).min(axis=1)), 481)
    voice *= ndimage.uniform_filter1d(limit, 479)[:, None]
    result = (bed + voice) * scale
    print(
        "LUFS",
        METER.integrated_loudness(result),
        "peak",
        20 * np.log10(abs(result).max()),
        "at",
        np.argmax(abs(result)) / (2 * SR),
        flush=True,
    )
    assert abs(result).max() < gain(-1.8)
    for name, track in [
        ("synth", synth * scale),
        ("backing", backing * scale),
        ("voice", voice * scale),
        ("mix", result),
        ("instrumental", peak(bed, -2.4)),
    ]:
        sf.write(out / (name + ".wav"), track, SR, subtype="PCM_24")


if __name__ == "__main__":
    if "--drums" in sys.argv:
        drums()
    else:
        print_mix()
