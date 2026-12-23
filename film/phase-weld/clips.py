"""Cut the raw 4K takes into clips for the edit: `<take>-editor` is the plug-in alone (1280 x 800 points at 2x) and
`<take>-live` the whole Live window (1920 x 989). Time zero is bar 1 where the take plays from the top."""

import subprocess
import sys
from pathlib import Path

import numpy as np
import soundfile as sf

TAKES = Path.home() / ".cache/hba-media/work/phase-weld/takes"
OUT = Path(__file__).resolve().parents[1] / "public/pw"
# take: (editor's left edge in pixels or None, seconds to keep, starts at the first sound)
CLIPS = {
    "kick": (1240, 66, True),
    "kick2": (1240, 86, True),
    "voice": (1240, 66, True),
    "ducker": (None, 15, True),
    "break": (1240, 57.5, True),
    "magnet": (1240, 57.5, True),
    "peers": (1240, 34, True),
    "clicksA": (1240, 21, False),
    "clicksB": (1240, 17, False),
    "start1": (None, 19, False),
    "route": (None, 11.9, False),
    "library": (1254, 24, False),
    "demo": (1254, 34, False),
}
# macOS stamps a screen-sharing badge on each title bar: paint the bar over it, and Live's list of private folders.
MAIN = "drawbox=16:2:120:50:0x252525:fill"
EDITOR = "drawbox={x}:336:128:46:0x262730:fill"
FOLDERS = "drawbox=20:1152:316:84:0x2a2a2a:fill"


def stamps(name):
    rows = dict(
        line.split()[:2] for line in (TAKES / f"{name}.log").read_text().splitlines() if line.startswith("FIRST_")
    )
    return float(rows["FIRST_VIDEO_PTS"]), float(rows["FIRST_AUDIO_PTS"])


def first_sound(name):
    a, r = sf.read(TAKES / f"{name}.wav")
    return int(np.argmax(np.abs(a).max(1) > 1e-4)) / r


def main(names, only=None):
    OUT.mkdir(parents=True, exist_ok=True)
    for name in names:
        left, seconds, sounding = CLIPS[name]
        video, audio = stamps(name)
        start = first_sound(name) + audio - video if sounding else 0
        if name == "route":  # Live's own zoom at 188 % on a 1080p screen
            views = {"live": "crop=1920:989:0:31,drawbox=6:1:66:25:0x252525:fill,scale=3840:-2:flags=lanczos"}
        else:
            views = {"live": f"crop=3840:1978:0:62,{MAIN}"}
        if name == "start1":
            views["live"] += "," + EDITOR.format(x=1260) + ":enable='gte(t,5.2)'," + FOLDERS
        elif name not in ("route", "ducker"):
            views["live"] += "," + EDITOR.format(x=1246)
        if left is not None:
            views["editor"] = f"crop=2560:1600:{left}:440"
        if name in ("library", "demo"):
            del views["live"]
        for view, chain in views.items():
            if only and view != only:
                continue
            subprocess.run(
                [
                    "ffmpeg",
                    "-y",
                    "-v",
                    "error",
                    "-hwaccel",
                    "videotoolbox",
                    "-ss",
                    f"{start:.4f}",
                    "-t",
                    str(seconds),
                    "-i",
                    TAKES / f"{name}.mov",
                    "-vf",
                    f"fps=30,{chain},format=yuv420p",
                    "-an",
                    "-c:v",
                    "libx264",
                    "-preset",
                    "veryfast",
                    "-crf",
                    "15",
                    "-g",
                    "15",
                    "-bf",
                    "0",
                    "-movflags",
                    "+faststart",
                    OUT / f"{name}-{view}.mp4",
                ],
                check=True,
            )
        print(name, f"from {start:.3f} s", list(views), flush=True)


if __name__ == "__main__":
    wanted = [a for a in sys.argv[1:] if a in CLIPS]
    main(wanted or CLIPS, next((a for a in sys.argv[1:] if a in ("live", "editor")), None))
