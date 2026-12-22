# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Listening checks on the actual files served to the practice player."""

import json
import unittest
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import signal

import practice

WEB = Path(__file__).resolve().parents[3] / "web/public/learn"
RATE, BEAT = 48000, 16800


def read(slug, take):
    return sf.read(WEB / slug / "audio" / f"{take}.flac")[0]


def rms(x):
    return np.sqrt((x**2).mean())


class Practice(unittest.TestCase):
    def test_take_diagrams_follow_the_recordings(self):
        data = json.loads((WEB.parents[1] / "lib/practice-charts.json").read_text())
        self.assertEqual(data, practice.diagrams())
        self.assertEqual(data["hits"][1][0], "00100000")
        self.assertEqual(data["hits"][2][1], "01001100")
        self.assertEqual(data["delays"], [0, 2, 1])
        self.assertEqual(data["phases"], [270, 0, 180])
        self.assertGreater(data["room"][1][-1], data["room"][2][-1] + 30)

    def test_all_playback_modes(self):
        for slug in ("pole-field", "tract-form", "cutline", "lumenverb"):
            backing = read(slug, "backing")
            for take in "xyz":
                with self.subTest(slug=slug, take=take):
                    info = sf.info(WEB / slug / "audio" / f"{take}.flac")
                    self.assertEqual(
                        (info.samplerate, info.channels, info.frames, info.subtype),
                        (RATE, 2, 16 * BEAT, "PCM_16"),
                    )
                    focus = read(slug, take)
                    self.assertLess(abs(focus[0] - focus[-1]).max(), 0.03)
                    for x in (focus, focus + backing):
                        peak = abs(signal.resample_poly(0.74 * x, 4, 1, axis=0, padtype="wrap")).max()
                        self.assertLess(peak, 10 ** (-1 / 20))

    def test_filter_tip_reaches_the_same_corner_at_different_times(self):
        left, right = [read("pole-field", k) for k in "ab"]
        for take, offset in zip("xyz", (0, -0.5, 0.5), strict=True):
            x = read("pole-field", take)
            for beat in (1, 3, 5, 7, 9, 11, 13):
                at = round((beat + offset) * BEAT)
                window = slice(at, at + BEAT // 10)
                self.assertLess(rms(x[window] - right[window]), rms(x[window] - left[window]))

    def test_bass_leaves_space_for_the_kick(self):
        # Detect the kicks on the actual drum-and-keys backing.
        step = BEAT // 4
        bass = signal.sosfilt(signal.butter(4, 95, fs=RATE, output="sos"), read("tract-form", "backing"), axis=0)
        levels = np.array([rms(bass[i * step : i * step + 1500]) for i in range(64)])
        kicks = np.flatnonzero(levels > 0.02)
        np.testing.assert_array_equal(kicks, [0, 10, 16, 23, 26, 32, 42, 45, 48, 58])
        for take, delay in zip("xyz", (0, 2, 1), strict=True):
            x = read("tract-form", take)
            for kick in kicks:
                at = (kick + delay) * step
                self.assertGreater(rms(x[at : at + 1500]), 0.04)
                if delay:
                    self.assertLess(rms(x[kick * step : at]), 0.015)

    def test_drum_fill_and_pickup(self):
        x, y, z = [read("cutline", k) for k in "xyz"]
        np.testing.assert_array_equal(x[: 14 * BEAT], y[: 14 * BEAT])
        self.assertGreater(rms((x - y)[14 * BEAT :]), 0.05)
        np.testing.assert_array_equal(y[: -BEAT // 2], z[: -BEAT // 2])
        self.assertGreater(rms(y[-BEAT // 2 :]), 0.04)
        self.assertLess(rms(z[-BEAT // 2 :]), 0.01)

    def test_late_tail_vs_attack(self):
        x, y, z = [read("lumenverb", k) for k in "xyz"]
        self.assertGreater(rms(x[-BEAT:]), 2 * rms(y[-BEAT:]))
        self.assertGreater(rms(y[-BEAT:]), 5 * rms(z[-BEAT:]))
        self.assertGreater(rms(y[:550]), rms(x[:550]))


if __name__ == "__main__":
    unittest.main()
