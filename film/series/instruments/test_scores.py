# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import json
import sys
from pathlib import Path

import numpy as np
import pyloudnorm as pyln
import soundfile as sf
from scipy import signal

HERE = Path(__file__).resolve().parent


def verify(slug, entries):
    assert len(entries) == 4
    for shot in entries:
        assert len(shot["title"]) <= 26 and len(shot["detail"]) <= 44 and shot["source"], shot
    path = HERE.parents[1] / "public/sessions" / slug / "music.wav"
    mix, sr = sf.read(path)
    assert sf.info(path).subtype == "PCM_24"
    assert sr == 48000 and mix.shape == (40 * 67200, 2), "Match the 56-second film timeline"
    assert np.isfinite(mix).all() and np.abs(mix[-240:]).max() < 0.001, "Fade out the tag"
    tp = 20 * np.log10(np.abs(signal.resample_poly(mix, 4, 1, axis=0)).max())
    loud = pyln.Meter(sr).integrated_loudness(mix)
    energy = 10 * np.log10(1e-12 + (mix[: 36 * 67200].reshape(36, -1) ** 2).mean(axis=1))
    print(f"{slug:15}  {loud:.1f} LUFS   {tp:.1f} dBTP   quietest bar {energy.min():.1f} dB")
    assert energy.min() > -42, "Check the quiet bars for gaps"
    assert -15.6 < loud < -12.4 and tp <= -1.5, "Master near -14 LUFS with room for AAC"


if __name__ == "__main__":
    chapters = json.loads((HERE / "chapters.json").read_text())
    assert len(chapters) == 12
    for name in sys.argv[1:] or chapters:
        verify(name, chapters[name])
