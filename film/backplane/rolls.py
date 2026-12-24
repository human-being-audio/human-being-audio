"""Cut the raw 4K takes into clips: `<take>-editor` is the plug-in alone (1280 x 800 points at 2x) and `<take>-live` the
whole Live window (1920 x 989). Time zero is bar 1, except in `start`, which is filmed with Live stopped.

Run: rolls.py [take ...]
"""

import subprocess
import sys

import numpy as np
import soundfile as sf

from racks import FILM, WORK

TAKES, OUT = WORK / "takes", FILM / "public/bp"
# take: (editor's left edge in pixels or None, seconds to keep, whether it plays from bar 1)
CLIPS = {
    "loop": (1240, 76, True),
    "drums": (1240, 46, True),
    "bass": (1240, 46, True),
    "deep": (1240, 46, True),
    "song": (1240, 40, True),
    "song-live": (None, 40, True),
    "start": (1268, 62, False),
}
# macOS stamps a screen-sharing badge on each title bar: paint the bar over it, and Live's list of private folders.
MAIN = "drawbox=16:2:120:50:0x252525:fill"
FOLDERS = "drawbox=20:1152:316:84:0x2a2a2a:fill"


def stamps(name):
    log = (TAKES / f"{name}.log").read_text().splitlines()
    rows = dict(line.split()[:2] for line in log if line.startswith("FIRST_"))
    return float(rows["FIRST_VIDEO_PTS"]), float(rows["FIRST_AUDIO_PTS"])


def bar_one(name):
    """Where bar 1 falls in the picture, in seconds."""
    video, audio = stamps(name)
    a, rate = sf.read(TAKES / f"{name}.wav")
    return int(np.argmax(abs(a).max(1) > 1e-4)) / rate + audio - video


def cut(name):
    left, seconds, plays = CLIPS[name]
    start = bar_one(name) if plays else 0.0
    views = {name if left is None else f"{name}-live": f"crop=3840:1978:0:62,{MAIN}"}
    if left is not None:
        views[f"{name}-editor"] = f"crop=2560:1600:{left}:440"
        cover = f",drawbox={left + 6}:336:128:46:0x262730:fill"
        views[f"{name}-live"] += cover if plays else f"{cover}:enable='gte(t,6.1)',{FOLDERS}"
    if name == "song":  # its wide view is a take of its own, with the notes in sight
        del views["song-live"]
    for view, chain in views.items():
        command = ["ffmpeg", "-y", "-v", "error", "-hwaccel", "videotoolbox", "-ss", f"{start:.4f}", "-t", str(seconds)]
        command += ["-i", str(TAKES / f"{name}.mov"), "-vf", f"fps=30,{chain},format=yuv420p", "-an", "-c:v", "libx264"]
        command += ["-preset", "veryfast", "-crf", "15", "-g", "15", "-bf", "0", "-movflags", "+faststart"]
        subprocess.run([*command, str(OUT / f"{view}.mp4")], check=True)
    print(name, f"from {start:.3f} s", list(views), flush=True)


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    for take in sys.argv[1:] or CLIPS:
        cut(take)
