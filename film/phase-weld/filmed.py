"""Live's raw 4K takes cut into clips a film can play: where bar 1 falls in the picture, what is covered, the encode."""

import subprocess

import numpy as np
import soundfile as sf

# macOS stamps a screen-sharing badge on each title bar: paint the bar over it.
LIVE = "crop=3840:1978:0:62,drawbox=16:2:120:50:0x252525:fill"

FOLDERS = "drawbox=20:1152:316:84:0x2a2a2a:fill"  # the private folders in Live's browser


def badge(left):
    """The badge on the plug-in's own title bar, `left` pixels in, as the view of Live's whole window shows it."""
    return f"drawbox={left + 6}:336:128:46:0x262730:fill"


def editor(left):
    """The plug-in alone, 1280 x 800 points at 2x."""
    return f"crop=2560:1600:{left}:440"


def bar_one(takes, name):
    """Where bar 1, the take's first sound, falls in the picture, in seconds."""
    log = (takes / f"{name}.log").read_text().splitlines()
    rows = dict(line.split()[:2] for line in log if line.startswith("FIRST_"))
    a, rate = sf.read(takes / f"{name}.wav")
    late = float(rows["FIRST_AUDIO_PTS"]) - float(rows["FIRST_VIDEO_PTS"])
    return int(np.argmax(abs(a).max(1) > 1e-4)) / rate + late


def cut(source, start, seconds, chain, out):
    command = ["ffmpeg", "-y", "-v", "error", "-hwaccel", "videotoolbox", "-ss", f"{start:.4f}", "-t", str(seconds)]
    command += ["-i", str(source), "-vf", f"fps=30,{chain},format=yuv420p", "-an", "-c:v", "libx264"]
    command += ["-preset", "veryfast", "-crf", "15", "-g", "15", "-bf", "0", "-movflags", "+faststart"]
    subprocess.run([*command, str(out)], check=True)
