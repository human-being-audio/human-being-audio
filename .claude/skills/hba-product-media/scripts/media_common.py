"""Shared helpers for the capture/edit scripts: reading takes, finding bar 1, and framing the plug-in window.

Capture geometry: rec/snap capture the whole 2560x1440-pt display at 2x (5120x2880 px). A plug-in window at
(x, y, w, h) pt has a 19-pt title bar, so its content starts at (2x, 2y + 38) px and is 2w x (2h - 38) px.

Requires numpy (declared by each calling script's PEP 723 header and setup.sh).
"""

import json
import re
from pathlib import Path

import numpy as np

SR = 48000
TITLE_BAR_PX = 38


def load_json(path):
    return json.loads(Path(path).expanduser().read_text())


def work_dir(cfg):
    return Path(cfg["work"]).expanduser()


def load_wav(path):
    """Float32 stereo WAV written by rec -> (n, 2) float64. Tolerates a header whose size was never patched."""
    raw = Path(path).read_bytes()
    i = raw.find(b"data")
    n = int.from_bytes(raw[i + 4 : i + 8], "little")
    if n == 0 or i + 8 + n > len(raw):
        n = (len(raw) - i - 8) // 8 * 8
    return np.frombuffer(raw[i + 8 : i + 8 + n], dtype="<f4").reshape(-1, 2).astype(np.float64)


def write_wav(path, audio):
    data = audio.astype("<f4").tobytes()
    n = len(data)
    hdr = (
        b"RIFF"
        + (36 + n).to_bytes(4, "little")
        + b"WAVEfmt "
        + (16).to_bytes(4, "little")
        + (3).to_bytes(2, "little")
        + (2).to_bytes(2, "little")
        + SR.to_bytes(4, "little")
        + (SR * 8).to_bytes(4, "little")
        + (8).to_bytes(2, "little")
        + (32).to_bytes(2, "little")
        + b"data"
        + n.to_bytes(4, "little")
    )
    Path(path).write_bytes(hdr + data)


def parse_log(log_text):
    """rec's log -> (video-minus-audio start offset in s, {window title: (x, y, w, h) pt})."""
    v = float(log_text.split("FIRST_VIDEO_PTS ")[1].split()[0])
    a = float(log_text.split("FIRST_AUDIO_PTS ")[1].split()[0])
    wins = {}
    if "windows: " in log_text:
        for entry in log_text.split("windows: ", 1)[1].splitlines()[0].split(" | "):
            m = re.match(r"\d+:(.*)@\(([\d.]+), ([\d.]+), ([\d.]+), ([\d.]+)\)", entry.strip())
            if m:
                wins[m.group(1)] = tuple(float(m.group(k)) for k in range(2, 6))
    return v - a, wins


def first_sound(audio, threshold_db=-45.0):
    """Seconds to the first sample above threshold: bar 1 when the plug-in is silent until the transport runs."""
    loud = np.abs(audio).max(axis=1) > 10 ** (threshold_db / 20)
    return float(np.argmax(loud)) / SR if loud.any() else 0.0


def take(work, name, plugin_title, override=None):
    """Everything the edit needs about one take: audio, onset (bar 1 in seconds), sync offset, window rect."""
    override = override or {}
    work = Path(work)
    audio = load_wav(work / "takes" / f"{name}.wav")
    d, wins = parse_log((work / "takes" / f"{name}.log").read_text())
    rect = override.get("window")
    if rect is None:
        hit = [r for t, r in wins.items() if t.startswith(plugin_title)]
        rect = hit[0] if hit else None
    elif len(rect) == 2:  # [x, y] only: keep the size from the log
        size = next((r[2:] for t, r in wins.items() if t.startswith(plugin_title)), (1280.0, 781.0))
        rect = (rect[0], rect[1], *size)
    onset = override.get("onset")
    if onset is None:
        onset = first_sound(audio)
    return {"audio": audio, "onset": float(onset), "d": d, "rect": rect, "windows": wins}


def content_box(rect):
    """Plug-in content in capture pixels: (x, y, w, h)."""
    x, y, w, h = rect
    return int(round(2 * x)), int(round(2 * y)) + TITLE_BAR_PX, int(round(2 * w)), int(round(2 * h)) - TITLE_BAR_PX


def even(v):
    return int(round(v / 2.0)) * 2


def close_filter(rect, bg):
    """The whole editor, as large as fits in 1920x1080, padded with the editor's own background colour."""
    cx, cy, cw, ch = content_box(rect)
    if cw / ch < 16 / 9:
        sw, sh = even(cw * 1080 / ch), 1080
    else:
        sw, sh = 1920, even(ch * 1920 / cw)
    return (
        f"crop={cw}:{ch}:{cx}:{cy},scale={sw}:{sh}:flags=lanczos,"
        f"pad=1920:1080:{(1920 - sw) // 2}:{(1080 - sh) // 2}:color={bg}"
    )


def detail_filter(rect, offset, cover=()):
    """A 1:1 1920x1080 crop of the editor at offset (px from the content's top-left), clamped inside it. cover:
    [[x, y, w, h, "0xRRGGBB"], ...] boxes in the same content px painted first, over the tail of a line of text that
    the crop's edge would leave in frame when no offset clears it (the deck pages' descriptions run past x 600)."""
    cx, cy, cw, ch = content_box(rect)
    ox = min(max(0, offset[0]), max(0, cw - 1920))
    oy = min(max(0, offset[1]), max(0, ch - 1080))
    paint = "".join(f"drawbox={cx + mx}:{cy + my}:{mw}:{mh}:color={col}:t=fill," for mx, my, mw, mh, col in cover)
    return f"{paint}crop=1920:1080:{cx + ox}:{cy + oy}"


def wide_filter(box, mask=()):
    """Live's window region scaled to 1080p. mask: [[x, y, w, h, "0xRRGGBB"], ...] boxes in capture pixels painted
    over first (the macOS capture-indicator badge that macOS 27 draws in a captured window's title bar)."""
    x, y, w, h = box
    paint = "".join(f"drawbox={mx}:{my}:{mw}:{mh}:color={col}:t=fill," for mx, my, mw, mh, col in mask)
    return f"{paint}crop={w}:{h}:{x}:{y},scale=1920:1080:flags=lanczos"
