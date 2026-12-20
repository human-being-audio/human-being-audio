"""Place a timestamped read and derive both caption formats from the same edit."""

import json

import numpy as np
import soundfile as sf
from scipy import signal

from music.score import METER, SR, edge, eq, gain


def level(x, db):
    return x * gain(db - METER.integrated_loudness(x))


def timecode(t):
    m, s = divmod(round(t * 1000), 60000)
    return f"00:{m:02}:{s // 1000:02}.{s % 1000:03}"


def narrate(here, out, pos, voice, descriptions):
    n = len(voice)
    cues = []
    read, rate = sf.read(out / "read.wav")
    alignment = json.loads((out / "read.json").read_text())
    script = json.loads((here / "lines.json").read_text())
    text = "".join(alignment["characters"])
    # Paragraph timestamps sit at the next consonant. Cut in the breath just before it.
    cuts = [0]
    for i, c in enumerate(text):
        if c == "\n" and text[i - 1] != "\n":
            cuts.append(round((alignment["character_start_times_seconds"][i] - 0.09) * rate))
    cuts.append(len(read))
    for (bar, line), left, right in zip(script, cuts[:-1], cuts[1:], strict=True):
        x = eq(signal.resample_poly(read[left:right], SR, rate), 82, "highpass")
        active = np.flatnonzero(abs(x) > 0.002)
        x = x[max(0, active[0] - 1440) : active[-1] + 3600]
        x = level(edge(np.column_stack([x, x]), 240, 480), -14.5)
        start = pos(bar)
        end = start + len(x)
        assert end < n
        voice[start:end] += x
        cues.append((start / SR, end / SR, line))
    for a, b, txt in descriptions:
        cues.append((pos(a) / SR, pos(b) / SR, "[" + txt + "]"))
    cues.sort()
    srt = []
    vtt = ["WEBVTT\n"]
    for i, (a, b, line) in enumerate(cues):
        if i + 1 < len(cues):
            assert b - cues[i + 1][0] < 0.09, (line, b, cues[i + 1])
            b = min(b, cues[i + 1][0] - 0.025)
        timing = timecode(a) + " --> " + timecode(b)
        srt.append(f"{i + 1}\n" + timing.replace(".", ",") + "\n" + line + "\n")
        vtt.append(timing + " line:6%\n" + line + "\n")
    for ext, items in [("srt", srt), ("vtt", vtt)]:
        (out / ("captions." + ext)).write_text("\n".join(items).rstrip() + "\n")
