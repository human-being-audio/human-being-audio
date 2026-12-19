# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Prepare the Learn soundtracks and deliver the lessons from the film directory."""

import json
from pathlib import Path

ORDER = "cabcbcc"
RATE = 48000
SAMPLES = 268800
BUILD = Path("build/learn")
DEST = Path("public/learn")
WEB = Path("../web/public/learn")


def edits():
    return json.loads(Path("learn/edits.json").read_text())


def voice_window(section, samples):
    if samples > SAMPLES - RATE * 0.45:
        raise ValueError(f"Voice for section {section} is too long")
    start = section * 5600 + 300
    return start, start + round(samples * 1000 / RATE)


def stamp(ms):
    return f"00:00:{ms // 1000:02d}.{ms % 1000:03d}"


def record(slugs):
    from voice import take

    speaker = json.loads(Path("edit.json").read_text())["speaker"]
    for slug in slugs:
        folder = DEST / slug
        folder.mkdir(exist_ok=True, parents=True)
        for i, (_, _, line) in enumerate(edits()[slug]["cards"]):
            if line:
                take({"direction": "[warmly]", "say": line}, speaker, folder / f"{i}.mp3")


def prepare(slug):
    import shutil

    import numpy as np
    import pyloudnorm as pyln
    import soundfile as sf
    from scipy import signal

    from finish import prepare_brand

    prepare_brand()

    edit = edits()[slug]
    folder = DEST / slug
    meter = pyln.Meter(RATE)
    mix = []
    cues = ["WEBVTT", ""]
    for key in "abc":
        shutil.copy2(BUILD / "blender" / slug / f"{key}.mp4", folder)
    shutil.copy2(WEB.parents[0] / "media" / slug / "gallery" / edit["screen"], folder / "editor.webp")
    for i, (key, card) in enumerate(zip(ORDER, edit["cards"], strict=True)):
        raw_x, sr = sf.read(BUILD / "audio" / slug / f"{key}.wav")
        x = np.asarray(raw_x, dtype=np.float64)
        if sr != RATE or x.shape != (SAMPLES, 2):
            raise ValueError(f"Check the four bars of {slug} {key}")
        edge = 240
        fade = np.sin(np.linspace(0, np.pi / 2, edge))[:, None] ** 2
        x[:edge] *= fade
        x[-edge:] *= fade[::-1]
        title, _, line = card
        if line:
            vo, sr = sf.read(folder / f"{i}.mp3")
            vo = signal.resample_poly(vo, RATE, sr)
            active = np.flatnonzero(abs(vo) > 0.004)
            vo = vo[max(0, active[0] - 1440) : active[-1] + 2400]
            vo = signal.sosfilt(signal.butter(2, 80, "highpass", fs=RATE, output="sos"), vo)
            start, end = voice_window(i, len(vo))
            vo *= 10 ** ((-19 - meter.integrated_loudness(vo)) / 20)
            first = round(0.3 * RATE)
            last = first + len(vo)
            x *= np.interp(np.arange(SAMPLES), [0, first, last, last + 16000], [0.77, 0.26, 0.26, 1])[:, None]
            x[first:last] += vo[:, None]
        else:
            start, end = 5600 * i, 5600 * i + 4200
            line = f"[{title} · {card[1].replace('  /  ', ' · ')}]"
        if i == 6:
            x[-RATE:] *= np.linspace(1, 0, RATE)[:, None]
        mix.append(x)
        cues.extend([f"{stamp(start)} --> {stamp(end)}", line, ""])
    total = np.concatenate(mix)
    gain = min(
        10 ** ((-16 - meter.integrated_loudness(total)) / 20),
        10 ** (-2 / 20) / np.max(abs(signal.resample_poly(total, 4, 1))),
    )
    total *= gain
    print(slug, meter.integrated_loudness(total), "LUFS", flush=True)
    sf.write(folder / "lesson.wav", total, RATE, subtype="PCM_24")
    (folder / "film.vtt").write_text("\n".join(cues))


def deliver(slug):
    render(DEST / slug, WEB / slug, BUILD / "masters" / slug, "Study", slug, "c.mp4", 2050, 12)


def render(folder, web, folder_out, series, slug, plate, rate, limit):
    import shutil
    import subprocess

    web.mkdir(exist_ok=True, parents=True)
    folder_out.mkdir(exist_ok=True, parents=True)
    picture = folder_out / "picture.mp4"
    ff = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-xerror", "-nostdin", "-y"]
    subprocess.run(
        [
            "node_modules/.bin/remotion",
            "render",
            f"src/{series}.tsx",
            series + "-" + slug,
            picture,
            "--muted",
            "--crf=15",
            "--x264-preset=veryfast",
            "--image-format=jpeg",
            "--jpeg-quality=96",
            "--color-space=bt709",
            "--concurrency=5",
            "--gl=angle",
            "--is-production=false",
        ],
        check=True,
    )
    master = folder_out / "film.mp4"
    subprocess.run(
        [
            *ff,
            "-i",
            picture,
            "-i",
            folder / "lesson.wav",
            "-c:v",
            "copy",
            "-c:a",
            "aac",
            "-b:a",
            "320k",
            "-movflags",
            "+faststart",
            master,
        ],
        check=True,
    )
    movie = web / "film.mp4"
    subprocess.run(
        [
            *ff,
            "-i",
            master,
            "-c:v",
            "libx264",
            "-preset",
            "slow",
            "-crf",
            "17",
            "-maxrate",
            f"{rate}k",
            "-bufsize",
            "3000k",
            "-pix_fmt",
            "yuv420p",
            "-colorspace",
            "bt709",
            "-color_trc",
            "bt709",
            "-color_primaries",
            "bt709",
            "-c:a",
            "copy",
            "-movflags",
            "+faststart",
            movie,
        ],
        check=True,
    )
    poster = web / "poster.webp"
    subprocess.run([*ff, "-ss", "3.7", "-i", folder / plate, "-frames:v", "1", folder_out / "poster.png"], check=True)
    subprocess.run(["cwebp", "-quiet", "-sharp_yuv", "-q", "88", folder_out / "poster.png", "-o", poster], check=True)
    shutil.copy2(folder / "film.vtt", web / "film.vtt")
    if movie.stat().st_size > limit * 1024**2 or poster.stat().st_size > 400 * 1024:
        raise ValueError("Check the lesson media budgets")
    subprocess.run([*ff, "-i", movie, "-f", "null", "-"], check=True)


if __name__ == "__main__":
    import argparse
    import sys

    sys.path.insert(0, str(Path.cwd()))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("job", choices=["record", "prepare", "deliver"])
    parser.add_argument("slugs", nargs="+", choices=list(edits()))
    args = parser.parse_args()
    if args.job == "record":
        record(args.slugs)
    else:
        for name in args.slugs:
            if args.job == "prepare":
                prepare(name)
            else:
                deliver(name)
