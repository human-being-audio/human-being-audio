"""Cut a film's continuous read into cues: word times from Whisper, matched to the script, snapped to a pause.

It aligns this film's read, or the one named: `align.py backplane`.
"""

import difflib
import json
import re
import sys
from pathlib import Path

import numpy as np
import soundfile as sf
import whisper

HERE = Path(__file__).resolve().parent
FILM = sys.argv[1] if len(sys.argv) > 1 else HERE.name
VOICE = Path.home() / f".cache/hba-media/work/{FILM}/voice"


def words(text):
    return re.findall(r"[a-z0-9']+", text.lower())


audio, rate = sf.read(VOICE / "read.wav")
heard = [
    (w["word"], w["start"], w["end"])
    for s in whisper.load_model("tiny").transcribe(str(VOICE / "read.mp3"), word_timestamps=True, language="en")[
        "segments"
    ]
    for w in s["words"]
]
flat = [(t, a, b) for w, a, b in heard for t in words(w)]
cues = json.loads((HERE.parent / FILM / "lines.json").read_text())
script = [(t, n) for n, (_, line) in enumerate(cues) for t in words(line)]
match = difflib.SequenceMatcher(None, [t for t, _ in script], [t for t, _, _ in flat], autojunk=False)
time = {}
for i, j, size in match.get_matching_blocks():
    for k in range(size):
        time[i + k] = flat[j + k][1:]
level = np.sqrt(np.convolve(audio**2, np.ones(960) / 960, "same"))[::240]
first = [next(i for i, (_, n) in enumerate(script) if n == c) for c in range(len(cues))]


def quiet(a, b):
    """The quietest 60 ms of the longest pause between two times: Whisper can place a short word after it was said."""
    i, j = max(0, int(a * rate / 240)), int(b * rate / 240)
    run = np.convolve(level[i : j + 12], np.ones(12) / 12, "valid")
    still = np.flatnonzero(run <= max(2 * run.min(), 1e-4))
    pause = max(np.split(still, np.flatnonzero(np.diff(still) > 1) + 1), key=len)
    return (i + int(pause[run[pause].argmin()]) + 6) * 240 / rate


cuts = [0.0]
for c in range(1, len(cues)):
    before = max((i for i in time if i < first[c]), default=0)
    after = min(i for i in time if i >= first[c])
    lo, hi = time[before][1] - 0.12, time[after][0] + 0.12
    cuts.append(quiet(lo - 0.15 * (first[c] - before - 1), hi))
cuts.append(len(audio) / rate)
table = []
loud = 20 * np.log10(level + 1e-9)
floor = np.percentile(loud, 95) - 42
for (name, text), a, b in zip(cues, cuts, cuts[1:], strict=False):
    i, j = int(a * rate / 240), int(b * rate / 240)
    on = np.flatnonzero(loud[i:j] > floor)
    start, end = a + max(0, on[0] * 240 / rate - 0.06), min(b, a + on[-1] * 240 / rate + 0.14)
    inside = [(w.strip(), s, e) for w, s, e in heard if start - 0.1 <= (s + e) / 2 <= end + 0.1]
    said = " ".join(w for w, _, _ in inside)
    ratio = difflib.SequenceMatcher(None, words(text), words(said)).ratio()
    spoken = [(w, round(s - start, 2), round(e - start, 2)) for w, s, e in inside]  # seconds into the cue
    table.append(dict(id=name, start=round(start, 3), end=round(end, 3), text=text, words=spoken))
    print(f"{name:8} {start:7.2f} {end:7.2f} {end - start:5.1f}s match {ratio:.2f}  {said[:60]} … {said[-34:]}")
(VOICE / "cues.json").write_text(json.dumps(table, indent=1))
