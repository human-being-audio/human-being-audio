"""Prepare offline recordings, cue sheet and sample-derived motion for the picture edit."""

import json
import shutil
from pathlib import Path

import numpy as np
import pyloudnorm as pyln
import soundfile as sf
from scipy import signal

PUBLIC = Path("public")
CATALOG = json.loads(Path("../studio.json").read_text())["products"]
RELEASED = {s: p["name"] for s, p in CATALOG.items() if not p.get("stage")}
RATE = 48000
FRAMES = 52 * 42
SPF = RATE // 30


def check_edit(edit):
    shots = edit["features"]
    if len(shots) != 7:
        raise ValueError("This arrangement has seven passages of 168 frames each")
    for shot in shots:
        if shot["slug"] not in RELEASED:
            raise ValueError(f"Choose a released product for {shot['slug']}")
        if "dry" in shot and (not 0 < shot["dry"] < 168 or len(shot["states"]) != 2):
            raise ValueError("Set a dry length inside the shot and supply both state labels")


def cue(text, frame, samples):
    start = round(frame * 1000 / 30)
    return {
        "text": text,
        "startMs": start,
        "endMs": start + round(samples / 48),
        "timestampMs": None,
        "confidence": None,
    }


def stamp(ms):
    s, ms = divmod(ms, 1000)
    m, s = divmod(s, 60)
    return f"{m // 60:02}:{m % 60:02}:{s:02},{ms:03}"


def srt(captions):
    return "".join(
        f"{i}\n{stamp(c['startMs'])} --> {stamp(c['endMs'])}\n{c['text']}\n\n"
        for i, c in enumerate(captions, 1)
    )


def features(audio):
    # Eight measured peaks per video frame. The viewport changes with the shot.
    peaks = np.abs(audio).reshape(-1, 8, 200, 2).max(axis=(2, 3))
    if not peaks.max():
        raise ValueError("Empty stem")
    return np.rint((peaks / peaks.max()) ** 0.72 * 255).astype(np.uint8).tolist()


def prepare_brand():
    for name in ("anybody", "martian-mono"):
        src = Path("node_modules/@fontsource-variable") / name / "files"
        shutil.copyfile(src / f"{name}-latin-standard-normal.woff2", PUBLIC / f"{name}.woff2")
    shutil.copyfile("../design/studio/mark.svg", PUBLIC / "mark.svg")
    (PUBLIC / "names.json").write_text(json.dumps(RELEASED))


def narration(edit):
    voice = np.zeros((FRAMES * SPF, 2))
    envelope = np.ones(len(voice))
    captions = []
    for index, line in enumerate(edit["lines"]):
        mono, rate = sf.read(PUBLIC / f"vo/{index}.mp3")
        mono = signal.resample_poly(mono, RATE, rate)
        active = np.flatnonzero(np.abs(mono) > 0.004)
        mono = mono[max(0, active[0] - 1440) : active[-1] + 2400]
        mono = signal.sosfilt(signal.butter(2, 86, "highpass", fs=RATE, output="sos"), mono)
        mono[:480] *= np.linspace(0, 1, 480)
        mono[-960:] *= np.linspace(1, 0, 960)
        mono *= 10 ** ((-18.8 - pyln.Meter(RATE).integrated_loudness(mono)) / 20)
        mono = 0.59 * np.tanh(mono / 0.59)
        start = line["frame"] * SPF
        end = start + len(mono)
        if start < 7200 or end + 14400 > len(voice) or np.any(voice[start:end]):
            raise ValueError("Separate the voice cues and keep their fades inside the edit")
        voice[start:end] = mono[:, None]
        captions.append(cue(line["say"], line["frame"], len(mono)))
        points = np.arange(-7200, len(mono) + 14400)
        x = np.interp(points, [-7200, 0, len(mono), len(mono) + 14400], [0, 1, 1, 0])
        envelope[start - 7200 : end + 14400] = 10 ** (
            -line.get("duck", 6) * (0.5 - 0.5 * np.cos(np.pi * x)) / 20
        )
    (PUBLIC / "captions.json").write_text(json.dumps(captions, indent=2))
    (PUBLIC / "captions.srt").write_text(srt(captions))
    return voice, envelope


def track(file):
    audio, rate = sf.read(PUBLIC / "sound" / file)
    if rate != RATE or audio.shape != (FRAMES * SPF, 2) or not np.isfinite(audio).all():
        raise ValueError(f"Reprint {file} as 72.8 seconds of stereo at 48 kHz")
    return audio


def main():
    edit = json.loads(Path("edit.json").read_text())
    check_edit(edit)
    prepare_brand()
    voice, gain = narration(edit)
    music = track("music.wav")
    traces = {"mix": features(music)}
    for shot in edit["features"]:
        slug = shot["slug"]
        traces[slug] = features(track(f"stems/{slug}.wav"))
    (PUBLIC / "traces.json").write_text(json.dumps(traces, separators=(",", ":")))
    for name, audio in [
        ("voice", voice),
        ("bed", music * gain[:, None]),
        ("mix", music * gain[:, None] + voice),
    ]:
        peak = np.max(np.abs(audio))
        print(name, f"{pyln.Meter(RATE).integrated_loudness(audio):.1f} LUFS, {20 * np.log10(peak):.1f} dBFS")
        if peak >= 1:
            raise ValueError("Adjust cue ducking or gain to leave headroom")
        sf.write(PUBLIC / f"{name}.wav", audio, RATE, subtype="PCM_24")


if __name__ == "__main__":
    main()
