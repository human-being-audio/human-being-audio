# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Run from film/. Only 'record' connects to speech synthesis."""

import json
import sys
from pathlib import Path

import numpy as np
import pyloudnorm as pyln
import soundfile as sf
from scipy import signal

sys.path.insert(0, str(Path.cwd()))
RATE = 48000
BLOCK = 268800
BUILD = Path("build/learn/track")
PUBLIC = Path("public/track")
WEB = Path("../web/public/learn/blind-corner")
MUSIC = BUILD / "music"
METER = pyln.Meter(RATE)


def edits():
    return json.loads(Path("learn/track/cuts.json").read_text())


def span(i, length):
    if length > BLOCK - 21600:
        raise ValueError(f"Speech at cut {i} is too long")
    at = 5600 * i + 300
    return at, at + round(length / 48)


def line(path):
    x, rate = sf.read(path)
    x = signal.resample_poly(x, RATE, rate)
    active = np.flatnonzero(abs(x) > 0.004)
    x = x[max(0, active[0] - 1440) : active[-1] + 2400]
    return signal.sosfilt(signal.butter(2, 80, "highpass", fs=RATE, output="sos"), x)


def record(chapter):
    from voice import take

    dest = PUBLIC / chapter
    dest.mkdir(parents=True, exist_ok=True)
    for i, (_, _, words) in enumerate(edits()[chapter]["cuts"]):
        if words:
            path = dest / f"{i}.mp3"
            if path.exists():
                raise FileExistsError(f"Archive existing voice takes for {chapter} first")
            take(
                {"direction": "[confidently]", "say": words},
                json.loads(Path("edit.json").read_text())["speaker"],
                path,
            )
            print(chapter, i, len(line(path)) / RATE, flush=True)


STEMS = ["kick", "snare", "tops", "sub", "reese", "keys", "return", "fx"]


def half(chapter, index):
    # The mastering comparison must start on bar 89, after four bars of build.
    return ([0, 1, 1, 1, 1, 0, 1, 0, 1, 0] if chapter == "08" else [0, 1, 0, 0, 0, 1, 0, 0, 1, 0])[index]


def trim(sounds):
    peak = max((sounds.clip(min=0).sum(axis=0)).max(), -sounds.clip(max=0).sum(axis=0).min())
    return 0.85 / peak


def eight(path, bar=1):
    x, rate = sf.read(path, start=(bar - 1) * 67200, frames=2 * BLOCK)
    if rate != RATE or x.shape != (BLOCK * 2, 2) or not np.any(x):
        raise ValueError(f"Check bars {bar}–{bar + 7} of {path}")
    return x


def smooth(x, start=True, end=True):
    edge = np.sin(np.linspace(0, np.pi / 2, 192))[:, None] ** 2
    if start:
        x[:192] *= edge
    if end:
        x[-192:] *= edge[::-1]
    return x


def check_peak(decoded):
    for at in range(0, len(decoded), RATE):
        window = decoded[max(0, at - 64) : at + RATE + 64]
        peak = np.abs(signal.resample_poly(window, 4, 1, axis=0)).max()
        if peak > 10 ** (-1 / 20):
            raise ValueError(f"Decoded true peak too high around {at / RATE} s. Lower the AAC input gain.")


def publish():
    import shutil
    import subprocess

    folder = WEB / "stems"
    folder.mkdir(parents=True, exist_ok=True)
    tracks = np.stack([eight(MUSIC / "stems" / f"{name}.wav", 33) for name in STEMS])
    tracks *= trim(tracks)
    for name, wave in zip(STEMS, tracks, strict=True):
        sf.write(folder / f"{name}.flac", smooth(wave), RATE, subtype="PCM_24")
    for chapter in edits():
        for name in "xyz":
            dest = WEB / chapter
            dest.mkdir(exist_ok=True)
            shutil.copy2(MUSIC / "comparisons" / chapter / f"{name}.flac", dest)
            if chapter != "08":
                shutil.copy2(MUSIC / "isolated" / chapter / f"{name}.flac", dest / f"solo-{name}.flac")
    subprocess.run(
        [
            "ffmpeg",
            "-y",
            "-v",
            "error",
            "-i",
            MUSIC / "master.wav",
            "-af",
            "volume=-0.65dB",
            "-c:a",
            "aac_at",
            "-b:a",
            "320k",
            "-movflags",
            "+faststart",
            WEB / "blind-corner.m4a",
        ],
        check=True,
    )
    decoded = subprocess.check_output(
        ["ffmpeg", "-v", "error", "-xerror", "-i", WEB / "blind-corner.m4a", "-f", "f32le", "-"]
    )
    check_peak(np.frombuffer(decoded, dtype="<f4").reshape(-1, 2))
    music, rate = sf.read(MUSIC / "master.wav")
    if rate != RATE or music.shape != (128 * 67200, 2):
        raise ValueError("Expected 128 stereo bars for the transport")
    energy = np.sqrt(np.mean(music.reshape(960, -1) ** 2, axis=1))
    draw(WEB, {"timeline": energy / energy.max()})
    shutil.copy2(BUILD / "live/session.zip", WEB)
    shutil.copy2(BUILD / "live/drop.zip", WEB)


def draw(folder, signals):
    for key, x in signals.items():
        peaks = abs(x).reshape(960, -1).max(axis=1)
        points = "".join(f"M{i} {50 - 48 * p:.1f}v{96 * p:.1f}" for i, p in enumerate(peaks))
        (folder / f"{key}.svg").write_text(
            f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 960 100" preserveAspectRatio="none"><path d="{points}" stroke="white" fill="none" /></svg>'
        )


def prepare(chapter):
    import shutil

    from finish import prepare_brand
    from learn.teach import stamp

    prepare_brand()
    edit = edits()[chapter]
    folder = PUBLIC / chapter
    folder.mkdir(exist_ok=True, parents=True)
    shutil.copy2(WEB.parents[1] / "media" / edit["screen"], folder / "editor.webp")
    comparison = {key: eight(MUSIC / "comparisons" / chapter / f"{key}.flac") for key in "xyz"}
    offset = half(chapter, 2) * BLOCK
    scale = max(abs(x).max() for x in comparison.values())
    draw(folder, {k: x[offset : offset + BLOCK] / scale for k, x in comparison.items()})
    group = edit["order"][0]
    layers = {
        "d": ["kick", "snare", "tops"],
        "b": ["sub", "reese"],
        "h": ["keys", "return"],
        "m": ["master"],
    }[group]
    intro = sum(
        eight(MUSIC / "stems" / (name + ".wav"), 33) if name != "master" else eight(MUSIC / "master.wav", 85)
        for name in layers
    )
    intro *= 10 ** ((-16 - METER.integrated_loudness(intro)) / 20)
    gain = 10 ** ((-16 - METER.integrated_loudness(comparison[edit["best"]])) / 20)
    sources = {key: x * gain for key, x in comparison.items()}
    sources[group] = intro
    mix = []
    cues = ["WEBVTT", ""]
    for i, (key, (title, note, words)) in enumerate(zip(edit["order"], edit["cuts"], strict=True)):
        start = half(chapter, i) * BLOCK
        x = smooth(sources[key][start : start + BLOCK].copy(), i not in (1, 8), i not in (0, 7))
        if words:
            vo = line(folder / f"{i}.mp3")
            at, end = span(i, len(vo))
            vo *= 10 ** ((-19 - METER.integrated_loudness(vo)) / 20)
            first = 14400
            last = first + len(vo)
            x *= np.interp(np.arange(BLOCK), [0, first, last, last + 16000], [0.77, 0.26, 0.26, 1])[:, None]
            x[first:last] += vo[:, None]
        else:
            at, end = i * 5600, i * 5600 + 4550
            words = f"[{title} · {note}]".replace("   /   ", " · ")
        if i == 9:
            x[-RATE:] *= np.linspace(1, 0, RATE)[:, None]
        mix.append(x)
        cues.extend([f"{stamp(at)} --> {stamp(end)}", words, ""])
    total = np.concatenate(mix)
    total *= min(
        10 ** ((-16 - METER.integrated_loudness(total)) / 20),
        0.8 / np.max(abs(signal.resample_poly(total, 4, 1))),
    )
    print(chapter, METER.integrated_loudness(total), "LUFS", flush=True)
    sf.write(folder / "lesson.wav", total, RATE, subtype="PCM_24")
    (folder / "film.vtt").write_text("\n".join(cues))


def deliver(chapter):
    import shutil

    from learn.teach import render

    folder = PUBLIC / chapter
    shutil.copy2(BUILD / "blender" / f"{chapter}.mp4", folder / "plate.mp4")
    shutil.copy2(BUILD / "arrangement.png", folder / "live.png")
    render(folder, WEB / chapter, BUILD / "masters" / chapter, "BlindCorner", chapter, "plate.mp4", 1810, 16)


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("job", choices=["record", "prepare", "deliver", "publish"])
    parser.add_argument("chapters", nargs="*")
    args = parser.parse_args()
    if args.job == "publish":
        publish()
    for ch in args.chapters:
        if ch not in edits() or args.job == "publish":
            parser.error("Expected chapter numbers 05 through 08 for chapter jobs only")
        {"record": record, "prepare": prepare, "deliver": deliver}[args.job](ch)
