"""Build a single episode from its chosen music, saved speech and real Live takes."""

import argparse
import json
import re
import sys
from pathlib import Path

import numpy as np
import pyloudnorm as pyln
import soundfile as sf
from scipy import signal

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from finish import RATE, RELEASED, SPF, cue, features, srt  # noqa: E402  # direct script invocation from film/
from voice import take  # noqa: E402  # direct script invocation from film/

FRAMES = 1680
DEST = Path("public/sessions")
FLAGSHIP = json.loads(Path("edit.json").read_text())


def scripts():
    return {
        k: dict(v, name=RELEASED[k]) for k, v in json.loads((HERE / "direction.json").read_text()).items()
    }


def chapters():
    return {
        k: v
        for section in ("instruments", "effects")
        for k, v in json.loads((HERE / section / "chapters.json").read_text()).items()
    }


def validate(items):
    if len(items) != 4:
        raise ValueError("Write four chapters per session")
    for item in items:
        if ("before" in item) != ("after" in item):
            raise ValueError("Both halves of a comparison need labels")
        if not item["source"] or not 0 < len(item["title"]) <= 26 or not 0 < len(item["detail"]) <= 44:
            raise ValueError(f"Check chapter copy and source: {item}")


def record(slug, dest):
    script = scripts()[slug]
    take(
        {"say": script["say"], "direction": "[quietly] [curious]"},
        FLAGSHIP["speaker"],
        dest,
    )


def speech(path):
    voice, sr = sf.read(path)
    samples = signal.resample_poly(voice, RATE, sr)
    active = np.flatnonzero(abs(samples) > 0.004)
    if not len(active) or samples.ndim != 1:
        raise ValueError("Supply an audible mono recording")
    mono = samples[max(0, active[0] - 1440) : active[-1] + 2400]
    mono = signal.sosfilt(signal.butter(2, 86, "highpass", fs=RATE, output="sos"), mono)
    mono[:480] *= np.linspace(0, 1, 480)
    mono[-960:] *= np.linspace(1, 0, 960)
    mono *= 10 ** ((-18.8 - pyln.Meter(RATE).integrated_loudness(mono)) / 20)
    return 0.59 * np.tanh(mono / 0.59)


def automate(lines):
    voice = np.zeros((FRAMES * SPF, 2))
    gain = np.ones(len(voice))
    captions = []
    for frame, text, mono in lines:
        start = frame * SPF
        end = start + len(mono)
        boundary = (168 if frame < 168 else FRAMES) * SPF
        if start < 7200 or end + 14400 > boundary or np.any(voice[start:end]):
            raise ValueError(f"Leave room for the exposed music after {text}")
        voice[start:end] = mono[:, None]
        captions.append(cue(text, frame, len(mono)))
        positions = np.arange(-7200, len(mono) + 14400)
        x = np.interp(positions, [-7200, 0, len(mono), len(mono) + 14400], [0, 1, 1, 0])
        gain[start - 7200 : end + 14400] = 10 ** (-8 * (0.5 - 0.5 * np.cos(np.pi * x)) / 20)
    return voice, gain, captions


def vtt(captions):
    return "WEBVTT\n\n" + re.sub(r"(?<=\d\d:\d\d:\d\d),(?=\d{3})", ".", srt(captions))


def prepare(slug):
    episode = scripts()[slug]
    items = chapters()[slug]
    validate(items)
    path = DEST / slug
    music, sr = sf.read(path / "music.wav")
    if sr != RATE or music.shape != (FRAMES * SPF, 2) or not np.isfinite(music).all():
        raise ValueError(f"Reprint {slug} in 48 kHz stereo at exactly 56 seconds.")
    prompt = speech(path / "prompt.mp3")
    frame = min(54, 158 - (len(prompt) + SPF - 1) // SPF)
    if frame < 24:
        raise ValueError(f"Shorten the opening line for {slug}")
    voice, gain, captions = automate(
        [
            (frame, episode["say"], prompt),
            (1554, FLAGSHIP["lines"][2]["say"], speech(Path("public/vo/2.mp3"))),
        ]
    )
    mix = music * gain[:, None] + voice
    peak = np.max(np.abs(signal.resample_poly(mix, 4, 1, axis=0)))
    target = min(-15.5 - pyln.Meter(RATE).integrated_loudness(mix), -1.85 - 20 * np.log10(peak))
    mix *= 10 ** (target / 20)
    sf.write(path / "mix.wav", mix, RATE, subtype="PCM_24")
    (path / "captions.srt").write_text(srt(captions))
    (path / "captions.vtt").write_text(vtt(captions))
    (path / "measurements.json").write_text(
        json.dumps({"trace": features(music), "captions": captions}, separators=(",", ":"))
    )
    print(slug, captions, round(pyln.Meter(RATE).integrated_loudness(mix), 2), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("task", choices=["record", "mix", "check-lines"])
    parser.add_argument("slugs", nargs="+", choices=list(scripts()) + ["all"])
    args = parser.parse_args()
    for slug in scripts() if args.slugs == ["all"] else args.slugs:
        path = DEST / slug
        path.mkdir(exist_ok=True, parents=True)
        if args.task == "record":
            record(slug, path / "prompt.mp3")
        elif args.task == "mix":
            prepare(slug)
        else:
            print(slug, len(speech(path / "prompt.mp3")) / RATE)
