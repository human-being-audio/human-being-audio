# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Measure the actual Sendust master, including any returns added in the edit."""

import unittest
from pathlib import Path

import numpy as np
import soundfile as sf


class Dub(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.song, cls.rate = sf.read(Path(__file__).resolve().parents[2] / "public/sessions/remanence/music.wav")

    def energy(self, t):
        start = round(t * self.rate)
        audio = self.song[start : start + round(0.151 * self.rate)]
        return 10 * np.log10(1e-12 + np.mean(audio**2))

    def test_one_head(self):
        for at, delay in [(11.2 + 0.35, 0.700), (22.4 + 0.35, 0.525)]:
            with self.subTest(at=at):
                hit = self.energy(at)
                self.assertGreater(hit, -30)
                self.assertLess(self.energy(at - 5.6 + delay), hit - 42, "Leave the first pass dry")
                self.assertTrue(-14 < self.energy(at + delay) - hit < -5, "Give the hit one quieter reply")
                self.assertLess(self.energy(at + delay * 2), hit - 42, "Turn off the feedback")

    def test_only_the_backbeat_goes_to_tape(self):
        for bar in (33.6, 36.4):
            with self.subTest(bar=bar):
                self.assertLess(self.energy(bar + 0.70), self.energy(bar + 0.35) - 35, "Keep the pickup dry")
                hit = self.energy(bar + 1.40)
                first = self.energy(bar + 1.75)
                second = self.energy(bar + 2.10)
                self.assertTrue(-13 < first - hit < -5)
                self.assertTrue(-20 < second - first < -8)
                self.assertLess(self.energy(bar + 2.45), hit - 32, "Leave space before the next bar")
