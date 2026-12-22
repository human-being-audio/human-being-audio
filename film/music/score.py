# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""The film arrangement. Positions in the score are zero-based bars or quarter notes."""

import json
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
import pyloudnorm as pyln
import soundfile as sf
from scipy import ndimage, signal

HERE = Path(__file__).resolve().parent
OUT = HERE.parent / "public/sound"
SR, BEAT, BAR = 48000, 16800, 67200
LENGTH = 52 * BAR
METER = pyln.Meter(SR)
PALETTE = {
    "kick": ("kick-stencil", "01-neuro-core-52"),
    "crack": ("strike-body", "01 Neuro Crack 185Hz"),
    "clap": ("strike-body", "12 Layered Neuro Clap"),
    "hat": ("strike-body", "22 Razor Neuro Hat"),
    "shaker": ("strike-body", "52 Grain Shaker"),
    "metal": ("strike-body", "45 Neuro Metal Stab"),
    "open": ("strike-body", "51 Open Trash Hat"),
    "rim": ("strike-body", "35 Side Stick Click"),
    "voice": ("tract-form", "00-mouthprint"),
    "reese": ("subprint", "14-bristol-chest-roller"),
    "saw": ("hba-2x9", "43-saw-stack-cathedral"),
    "vault": ("lumenverb", "breathing-vault"),
    "break": ("livecut-redux", "jungle-break-chopper"),
    "drill": ("livecut-redux", "glitch-warpcut-drill"),
}


def play(key, beats, notes=(), source=None, **overrides):
    product, name = PALETTE[key]
    patch = json.loads((HERE.parents[1] / "products" / product / "presets" / f"{name}.json").read_text())
    params = patch.get("params", patch)
    if overrides.keys() - params.keys():
        raise KeyError(overrides.keys() - params.keys())
    params.update(overrides)
    events = []
    for start, length, pitch, level in notes:
        events.extend([[round(start * BEAT), pitch, level], [round((start + length) * BEAT), pitch, 0]])
    frames = round(beats * BEAT)
    request = {"product": product, "preset": patch, "frames": frames, "events": sorted(events)}
    data = (json.dumps(request) + "\n").encode()
    if source is not None:
        assert source.shape == (frames, 2)
        data += source.astype("f4").tobytes()
    raw = subprocess.check_output([HERE / "build/perform"], input=data)
    audio = np.frombuffer(raw, "f4").reshape(frames, 2).astype(float)
    if not np.isfinite(audio).all() or abs(audio).max() < 1e-6:
        raise ValueError(f"Invalid bounce from {name}")
    return audio


def gain(db):
    return 10 ** (db / 20)


def peak(audio, db):
    return audio * (gain(db) / np.abs(audio).max())


def dbfs(audio):
    return 20 * np.log10(np.max(np.abs(audio)))


def eq(audio, freq, kind, order=2):
    return signal.sosfilt(signal.butter(order, freq, btype=kind, output="sos", fs=SR), audio, axis=0)


def edge(audio, start=0, end=0):
    if start:
        audio[:start] *= np.sin(np.linspace(0, np.pi / 2, start))[:, None] ** 2
    if end:
        audio[-end:] *= np.cos(np.linspace(0, np.pi / 2, end))[:, None] ** 2
    return audio


HARMONY = [(53, 56, 60, 63, 67), (49, 53, 56, 60), (51, 55, 58, 65), (48, 55, 58, 63)]
VOICES = [
    (0, 3.6, 29, 1),
    (4, 1.6, 29, 0.94),
    (6, 1.8, 32, 1),
    (8, 3.6, 29, 1),
    (12, 1.7, 36, 0.96),
    (14, 1.8, 34, 0.92),
]
REESE = [
    (4 * b + at, dur, pitch, vel)
    for b, notes in enumerate([(29, 29, 32, 31), (29, 36, 34, 32), (29, 39, 37, 36), (29, 32, 34, 36)])
    for (at, dur, vel), pitch in zip(
        [(0, 1.45, 1), (1.75, 0.7, 0.9), (2.5, 0.95, 0.94), (3.5, 0.45, 0.9)], notes, strict=True
    )
]
PAD = [(4 * b, 3.86, pitch, 0.8) for b, chord in enumerate(HARMONY) for pitch in chord]
STAB = [
    (at, length, p, vel)
    for at, length, c, vel in [(0, 0.52, 0, 0.86), (1.5, 0.25, 0, 0.64), (3, 0.34, 1, 0.83), (4.5, 0.38, 3, 0.83)]
    for p in HARMONY[c]
]

HOOK = [
    (0, 0.88, 29, 1),
    (1.5, 0.39, 41, 0.8),
    (2.25, 0.22, 32, 0.75),
    (2.5, 0.86, 29, 0.95),
    (3.5, 0.39, 31, 0.8),
    (4, 1.12, 32, 1),
    (5.5, 0.4, 36, 0.96),
    (6.25, 0.67, 34, 0.95),
    (7, 0.66, 32, 1),
    (7.75, 0.21, 36, 0.86),
    (8, 0.92, 39, 1),
    (9.25, 0.21, 39, 0.73),
    (9.75, 0.45, 39, 0.95),
    (10.5, 0.94, 34, 1),
    (11.5, 0.38, 31, 0.84),
    (12, 1.43, 36, 1),
    (13.5, 0.45, 34, 0.9),
    (14, 0.38, 32, 0.9),
    (14.75, 0.66, 31, 0.96),
    (15.5, 0.35, 29, 0.9),
]
THEME = [
    (0, 0.61, 79, 0.93),
    (0.75, 0.17, 77, 0.85),
    (1.5, 0.58, 72, 1),
    (3.5, 0.33, 75, 0.75),
    (4, 1.07, 72, 0.87),
    (5.5, 0.32, 68, 0.9),
    (6.25, 0.69, 70, 0.86),
    (7, 0.6, 72, 0.94),
    (8, 0.62, 77, 1),
    (8.75, 0.18, 75, 0.82),
    (9.5, 0.4, 70, 0.9),
    (10.5, 1.24, 67, 0.92),
    (12, 0.92, 70, 1),
    (13.5, 0.4, 72, 0.95),
    (14, 0.4, 75, 0.85),
    (14.75, 0.6, 79, 0.86),
]
CADENCE = [
    (0, 0.54, 84, 0.96),
    (0.75, 0.23, 82, 0.83),
    (1.5, 0.63, 80, 0.89),
    (2.5, 0.47, 79, 0.94),
    (3, 0.83, 77, 0.84),
    (4, 0.85, 72, 0.95),
    (5.5, 0.36, 77, 0.9),
    (6.25, 0.42, 80, 0.92),
    (7, 0.87, 84, 0.93),
    (8, 1.37, 82, 0.94),
    (9.5, 0.38, 79, 0.89),
    (10, 0.3, 77, 0.94),
    (10.75, 0.47, 75, 0.9),
    (11.5, 0.27, 70, 0.86),
    (12, 0.84, 72, 0.97),
    (13, 0.32, 75, 0.83),
    (13.5, 0.57, 79, 0.98),
]
VOICE = {
    "morphY": 0.85,
    "tractPos": "Post",
    "drive": 0.62,
    "cutoff": 3450,
    "tract": 0.86,
    "tractQ": 0.67,
    "chorus": 0.4,
    "width": 0.86,
    "air": 0.3,
    "stack": "3",
    "spread": 0.58,
    "filterPos": "Pre",
    "aPm": 0.39,
    "bPm": 0.19,
    "ampRelease": 88,
}
PLUCK = {"ampRelease": 0.13, "ampDecay": 0.21, "ampSustain": 0.36, "delayMix": 0, "reverbMix": 0, "cutoff1": 1420}


def sources():
    jobs = {
        "chords": lambda: play("saw", 16, PAD, ampRelease=0.46, delayMix=0.09, reverbMix=0.14),
        "cadence": lambda: play("saw", 16, CADENCE, **PLUCK),
        "lead": lambda: play("saw", 16, THEME, **PLUCK),
        "stab": lambda: play("saw", 8, STAB, **PLUCK),
        "tf": lambda: play("voice", 16, VOICES, **VOICE),
        "call": lambda: play("voice", 16, HOOK, **VOICE),
        "ln": lambda: play("reese", 16, REESE),
        "answer": lambda: play("reese", 16, HOOK),
        "end": lambda: play("saw", 4, [(0, 0.68, p, 0.9) for p in [53, 60, 63, 68, 79]], **PLUCK),
    }
    for key in ("kick", "crack", "clap", "hat", "rim", "metal", "open", "shaker"):
        jobs[key] = lambda k=key: play(k, 2, [(0, 0.23, 36, 0.99)])
    with ThreadPoolExecutor(4) as pool:
        return dict(zip(jobs, pool.map(lambda f: f(), jobs.values()), strict=True))


def put(bus, beat, audio, db=0, pan=0):
    start = round(beat * BEAT)
    end = min(len(bus), start + len(audio))
    bus[start:end] += audio[: end - start] * gain(db) * np.sqrt([1 - pan, 1 + pan])


def percussion(takes, stems):
    kick, kit = stems["kick-stencil"], stems["strike-body"]
    duck = np.ones((LENGTH, 1))
    kit_colour = {
        # Peak level, time before decay, e-folding time, low cut
        "kick": (-4.8, 0.11, 0.03, 28),
        "crack": (-4.5, 0.014, 0.047, 150),
        "clap": (-10, 0.009, 0.048, 1150),
        "hat": (-16, 0.004, 0.032, 5100),
        "shaker": (-20, 0.008, 0.032, 4800),
        "open": (-16, 0.009, 0.088, 3400),
        "rim": (-18, 0.002, 0.021, 380),
        "metal": (-17, 0.012, 0.103, 1700),
    }
    shots = {}
    for k, (db, hold, decay, cut) in kit_colour.items():
        env = np.exp(-np.maximum(0, np.arange(len(takes[k])) / SR - hold) / decay)
        shots[k] = peak(edge(eq(takes[k], cut, "highpass") * env[:, None], end=480), db)

    def hit(name, at, level=0, pan=0, speed=1):
        note = shots[name]
        if speed != 1:
            note = signal.resample_poly(note, 100, round(speed * 100), axis=0)
        put(kick if name == "kick" else kit, 4 * b + at, note, level, pan)
        if name not in ("kick", "crack"):
            return
        start = round((4 * b + at) * BEAT) - 144
        t = np.arange(-144, 13000)[:, None] / SR
        decay = 0.064 if name == "kick" else 0.035
        factor = (0.81 if name == "kick" else 0.42) * gain(level)
        curve = 1 - factor * np.interp(t, [-0.003, 0], [0, 1]) * np.exp(-np.maximum(t - 0.02, 0) / decay)
        segment = duck[max(0, start) : start + len(t)]
        np.minimum(segment, curve[max(0, -start) :], out=segment)

    for b in range(49):
        if 24 <= b < 28 or b in (23, 32):
            continue
        if b in (34, 35):
            for i in range(8 if b == 34 else 13):
                hit(
                    "crack",
                    i / (2 if b == 34 else 4),
                    -13 + (b - 34) * 6 + i * 0.45,
                    0.15 * (-1) ** i,
                    1 + 0.027 * i,
                )
            continue
        if 29 <= b <= 31:
            continue
        if b not in (8, 33):
            hit("kick", 0)
        if b == 48:
            continue
        if 4 <= b <= 7:
            hit("kick", 2, -8, speed=1.09)
            hit("kick", 2.5, -0.55)
            if b >= 6:
                hit("rim", 1.5, -3, -0.48)
                hit("rim", 3.75, -2, 0.43, 1.22)
            continue
        if b not in (3, 8, 11, 19, 22, 33, 43, 47):
            hit("kick", 2.5, -0.7)
            if b in (1, 13, 17, 37, 41, 45):
                hit("kick", 1.75, -4)
        if b == 33:
            hit("crack", 0, -8)
            hit("crack", 2, -7)
            continue
        if b in (20, 21, 22):
            hit("crack", 2, -3)
            continue
        stop = {3: 3, 11: 2.5, 19: 3.5, 43: 3, 47: 2.5}.get(b, 4)
        for at in (1, 3):
            if at < stop:
                hit("crack", at, 0 if at == 1 else -0.55)
                hit("clap", at + 0.009, -1 if at == 1 else 0, -0.07 if at == 1 else 0.07)
        if b == 11:
            for i in range(6):
                hit("crack", 2.5 + i * 0.25, -9 + 1.65 * i, speed=1 + i * 0.035)
        if b in (8, 9, 10):
            hit("crack", 2.5, -12, 0.15, 1.04)
        if b in (1, 9, 15, 17, 28, 37, 39, 41, 45):
            hit("crack", 3.76, -11, -0.18, 0.89)
        for i in range(16):
            at = i / 4
            if at >= stop:
                break
            if i % 2 == 0:
                hit(
                    "hat",
                    at + 0.007 * (i % 4 == 2),
                    -3 if i % 4 == 0 else 0,
                    -0.21 if i % 4 else 0.12,
                    1 + 0.02 * (i % 3),
                )
            elif b not in (8, 12, 16):
                hit(
                    "shaker",
                    at + 0.016,
                    -2 if i % 4 == 1 else 1,
                    0.35 if i % 4 == 1 else -0.22,
                    0.99 + 0.03 * (i % 5),
                )
            if i in (7, 15):
                hit("rim", at + 0.01, -3, 0.22, 1.21)
        if b in (0, 2, 10, 14, 18, 28, 36, 38, 40, 42, 44, 46):
            hit("open", 0.5, -0.5, -0.25)
            hit("open", 3.5, -1.5, 0.3)
        if b in (0, 36, 40, 44):
            hit("metal", 0, 0, 0.18)
    return duck, shots


def blanks(bars):
    return np.zeros((bars * BAR, 2))


def mix(takes):
    stems = {
        k: blanks(52)
        for k in (
            "kick-stencil",
            "strike-body",
            "tract-form",
            "subprint",
            "hba-2x9",
            "lumenverb",
            "livecut-redux",
            "transitions",
        )
    }
    duck, shots = percussion(takes, stems)
    tract, subprint, saw = stems["tract-form"], stems["subprint"], stems["hba-2x9"]
    cuts, fx, air = stems["livecut-redux"], stems["transitions"], stems["lumenverb"]

    def bass(a, db):
        bright = a + 0.68 * eq(a, 940, "highpass")
        bright += 0.25 * np.roll(eq(a, 380, "highpass"), 470, axis=0) * [-1, 1]
        return edge(peak(eq(bright, 28, "highpass"), db), start=84, end=1800)

    put(tract, 48, bass(takes["tf"], -6.6))
    put(subprint, 64, bass(takes["ln"], -5.9))
    call = bass(takes["call"], -6.5)
    answer = bass(takes["answer"], -5.8)
    for bar in (0, 36, 40, 44):
        for i in range(4):
            is_voice = (i + (bar == 40)) % 2 == 0
            count = {3: 3, 43: 3, 47: 2.5}.get(bar + i, 4)
            voice = (call if is_voice else answer)[BAR * i : BAR * i + int(count * BEAT)].copy()
            put(tract if is_voice else subprint, (bar + i) * 4, edge(voice, start=75, end=650))
    put(tract, 192, edge(call[: BEAT * 2].copy(), end=BEAT), -1.5)
    tract *= duck
    subprint *= duck

    chords = peak(eq(takes["chords"], 158, "highpass"), -7.4)
    edge(chords, end=2200)
    lead = peak(eq(takes["lead"], 205, "highpass"), -8.7)
    cadence = peak(eq(takes["cadence"], 245, "highpass"), -8.9)
    stab = peak(eq(takes["stab"], 170, "highpass"), -6)
    put(saw, 80, chords * (0.72 + 0.28 * duck[20 * BAR : 24 * BAR]))
    for bar, db in [(0, -8), (36, -5), (40, -3), (44, -4)]:
        count = 16 if bar in (36, 40) else 14
        motif = cadence if bar == 44 else lead
        put(saw, bar * 4, edge(motif[: count * BEAT].copy(), end=700), db)
        if bar == 44:
            put(saw, bar * 4 + 0.75, edge(cadence[: 13 * BEAT].copy(), end=600), -12, -0.58)
            put(saw, bar * 4 + 1.5, edge(cadence[: 12 * BEAT].copy(), end=600), -16, 0.58)
        count = 14 if bar == 44 else 16
        put(saw, bar * 4, edge(chords[: count * BEAT].copy(), end=6500), -10 if bar in (0, 36) else -7.5)
    for b in (0, 36, 44):
        put(saw, 4 * b, stab, -8)
    saw *= 0.45 + 0.55 * duck
    put(saw, 128, edge(chords[: 15 * BEAT].copy(), end=BEAT), -4)
    put(saw, 136, edge(lead[8 * BEAT : 15 * BEAT].copy(), end=2400), -3)
    put(saw, 192, peak(eq(takes["end"], 150, "highpass"), -9))

    # Keep the A/B performance identical. Only the second pass hits the reverb.
    put(saw, 96, stab)
    room = play("vault", 8, source=stab, mix=0.69)
    room = peak(edge(room, end=3600), -6.1)
    put(air, 104, room)
    send = saw.copy()
    send[20 * BAR : 28 * BAR] = 0
    send[48 * BAR :] *= 2.2
    verb = play("vault", 208, source=send, mix=1.0)
    verb[24 * BAR : 28 * BAR] = 0
    edge(verb[: 24 * BAR], end=2000)
    put(air, 0, peak(verb, -12.2) * duck)

    # Loop one drum phrase for the comparison. Give the cutter a bar of history.
    clean = (stems["kick-stencil"] + stems["strike-body"])[28 * BAR : 29 * BAR]
    loop = np.tile(edge(clean.copy(), end=160), (4, 1))
    chopped = play("break", 16, source=loop)
    repeats = play(
        "break", 16, source=loop, macro2=0.64, macro3=0.32, seed=10, phraseMin=1, phraseMax=2, stutterArea=0.17
    )
    drill = play("drill", 16, source=loop)
    for bar, clip in [(29, repeats[BAR : 3 * BAR]), (31, drill[3 * BAR :])]:
        put(cuts, 4 * bar, edge(peak(clip, -4.5), start=36, end=330))
    for bar in (3, 19, 43, 47):
        start = {3: 3, 19: 3.5, 43: 3, 47: 2.5}[bar]
        fill = drill if bar in (19, 43) else chopped
        put(cuts, 4 * bar + start, edge(fill[-int((4 - start) * BEAT) :].copy(), start=80, end=650), -1)
    put(cuts, 128, edge(eq(chopped[: 3 * BAR], 560, "highpass"), end=BEAT), -5)

    # Reverse sends, air rushes, metal and print delays all come from the same seven devices.
    rush = peak(eq(np.tile(shots["open"], (5, 1)), 3900, "highpass"), -14)
    cloud = play("vault", 10, source=rush, mix=1.0)
    for bar, n, level in [
        (4, 2, -18),
        (8, 4, -19),
        (12, 3, -15),
        (16, 2, -21),
        (20, 2, -18),
        (36, 10, -13),
        (44, 4, -18),
        (48, 2, -17),
    ]:
        ramp = np.linspace(0, 1, n * BEAT)[:, None] ** 1.6
        lift = (cloud[: len(ramp)][::-1] + cloud[-len(ramp) :]) * ramp
        put(fx, 4 * bar - n, edge(peak(lift, level), end=2000))
    for bar in (0, 8, 12, 16, 20, 32, 36, 40, 44, 48):
        bloom = cloud[: BEAT * 3].copy()
        put(fx, 4 * bar, peak(edge(bloom, end=BEAT * 2), -17 if bar in (0, 36) else -22))
    for b in (4, 5, 6, 7):
        for i in range(1, 5):
            put(fx, b * 4 + i * 0.75, peak(eq(shots["kick"], 900, "highpass"), -15 - 3 * i), pan=0.7 * (-1) ** i)
    for i in range(1, 8):
        put(fx, 192 + i * 0.75, peak(eq(takes["end"], 620, "highpass"), -9 - i * 3), pan=0.68 * (-1) ** i)
    for stem in stems.values():
        edge(stem, start=12, end=BAR)
    return stems


def master(stems):
    mix = sum(stems.values())
    # Link both channels. Apply the same look-ahead and soft knee gain to every stem.
    drive = gain(-12.8 - METER.integrated_loudness(mix))
    envelope = ndimage.maximum_filter1d(np.max(np.abs(mix), axis=1), size=841)
    reduction = np.minimum(1, 0.98 / (drive * envelope + 1e-12))
    multiplier = drive * ndimage.uniform_filter1d(reduction, size=710)
    x = abs(mix * multiplier[:, None]).max(axis=1)
    scale = multiplier * np.where(x > 0.7, (0.7 + 0.14 * np.tanh((x - 0.7) / 0.14)) / (x + 1e-15), 1)
    oversampled = signal.resample_poly(mix * scale[:, None], 4, 1, axis=0)
    scale *= min(1, gain(-1.65 - dbfs(oversampled)))
    return {key: stem * scale[:, None] for key, stem in stems.items()}


def print_score(stems):
    (OUT / "stems").mkdir(parents=True, exist_ok=True)
    for key, audio in stems.items():
        sf.write(OUT / f"stems/{key}.wav", audio, SR, "PCM_24")
    mix = sum(stems.values())
    sf.write(OUT / "music.wav", mix, SR, "PCM_24")
    for bar in range(0, 52, 4):
        window = mix[bar * BAR : (bar + 4) * BAR]
        print(f"{bar:02d}  {METER.integrated_loudness(window):.1f} LUFS  {dbfs(window):.1f} dBFS")
    print(f"Master {METER.integrated_loudness(mix):.1f} LUFS, {dbfs(mix):.1f} dBFS")


if __name__ == "__main__":
    print_score(master(mix(sources())))
