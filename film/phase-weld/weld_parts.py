"""Print the parts: one house groove in F minor at 120 BPM and one drum and bass pair at 171.43."""

import sys

import numpy as np
import pyloudnorm
import soundfile as sf

from lab import BUILD, RATE, band, db, peak, play

STEMS = BUILD / "stems"
METER = pyloudnorm.Meter(RATE)
BEAT = 24000


def loud(a, lufs):
    return a * 10 ** ((lufs - METER.integrated_loudness(a)) / 20)


def shot(product, patch, key=36, length=0.3, beats=2, lanes=None):
    return play(product, patch, [(0, length, key, 0.95)], beats, lanes)


def place(pattern, sound, beats, beat=BEAT):
    """pattern: (beat, gain dB, pan -1..1)."""
    out = np.zeros((beats * beat, 2))
    for at, gain, pan in pattern:
        i = round(at * beat)
        clip = sound[: len(out) - i] * 10 ** (gain / 20)
        out[i : i + len(clip)] += clip * np.sqrt([1 - pan, 1 + pan])
    return out


def highpass(a, hz):
    from scipy import signal

    return signal.sosfilt(signal.butter(2, hz, "highpass", fs=RATE, output="sos"), a, axis=0)


# F minor over a pedal F, two bars a chord: Fm9, Dbmaj9/F, Ab(add9)/F, Eb/F.
CHORDS = [(53, 56, 60, 63, 67), (53, 56, 61, 63, 68), (51, 56, 60, 63, 70), (51, 55, 58, 63, 67)]


def groove(bars=32):
    n = bars * 4
    kick = peak(shot("kick-stencil", "02-scalpel-f1"), -6)
    hat = highpass(peak(shot("strike-body", "50 Tight Closed Hat", length=0.1), -20), 5000)
    shaker = highpass(peak(shot("strike-body", "52 Grain Shaker", length=0.1), -25), 4500)
    clap = highpass(peak(shot("strike-body", "12 Layered Neuro Clap", length=0.2), -16), 700)
    rim = highpass(peak(shot("strike-body", "35 Side Stick Click", length=0.1), -21), 700)
    parts = {
        "kick": place([(b, 0, 0) for b in range(n)], kick, n),
        "sub": peak(play("subprint", "23-speaker-safe-warm-sub", [(0, n - 0.1, 29, 0.9)], n), -9),
        "tops": place([(b + 0.5, 0, 0.12) for b in range(n)], hat, n)
        + place([(b + s, -3 if s in (0.25, 0.75) else -7, -0.3) for b in range(n) for s in (0, 0.25, 0.75)], shaker, n)
        + place([(b, 0, 0) for b in range(1, n, 2)], clap, n)
        + place([(b * 4 + s, -2, 0.35) for b in range(bars) for s in ((1.75, 3.25) if b % 2 else (2.75,))], rim, n),
        "pad": loud(
            play(
                "hba-2x9",
                "47-formant-choir-drift",
                [(b * 8, 7.9, k, 0.8) for b in range(bars // 2) for k in CHORDS[b % 4]],
                n,
            ),
            -20,
        ),
    }
    phrase = [(0, 3), (0.75, 1), (1.5, 4), (2.25, 2), (3, 3), (4.5, 4), (5.25, 1), (6, 2), (6.75, 3)]
    keys = [
        (b * 8 + at, 0.4, CHORDS[b % 4][i] + 12, 0.95 if at % 1 == 0 else 0.75)
        for b in range(bars // 2)
        for at, i in phrase
    ]
    parts["keys"] = loud(play("vitrelith", "26-velvet-kalimba-pluck", keys, n), -22)
    return parts


def rollers(bars=16):
    n, bpm = bars * 4, 171.428571
    drums = loud(play("cutline", "jungle-break", [], n, bpm=bpm), -15)
    line = [(29, 0), (32, 8), (27, 16), (24, 24)]
    bass = play(
        "subprint",
        "14-bristol-chest-roller",
        [(at + r, 7.9, k, 0.9) for r in range(0, n, 32) for k, at in line],
        n,
        bpm=bpm,
    )
    return {"break": drums, "reese": loud(bass, -15)}


if __name__ == "__main__":
    STEMS.mkdir(parents=True, exist_ok=True)
    for name, a in (groove() | rollers()).items():
        sf.write(STEMS / f"{name}.wav", a, RATE, "PCM_24")
        side = band((a[:, :1] - a[:, 1:]) / 2, 300, 5000)
        mid = band(a.sum(1, keepdims=True) / 2, 300, 5000)
        print(
            f"{name:7} {len(a) / RATE:6.1f}s  {METER.integrated_loudness(a):6.1f} LUFS  peak {db(abs(a).max()):5.1f}  "
            f"side/mid {db(side.std() / max(mid.std(), 1e-9)):5.1f} dB",
            file=sys.stderr,
        )
