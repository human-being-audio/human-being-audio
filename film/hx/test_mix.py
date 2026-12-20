"""Test the rendered HBA-3X12 stem boundaries and recover the master from the prints."""

import unittest
from pathlib import Path

import numpy as np
import soundfile as sf

out = Path(__file__).resolve().parents[1] / "public/hx"


class ClockPerformance(unittest.TestCase):
    def test_print(self):
        y, rate = sf.read(out / "mix.wav")
        self.assertEqual(rate, 48000)
        self.assertEqual(y.shape, (rate * 88, 2))
        for name in ["voice", "synth", "backing"]:
            stem, _ = sf.read(out / (name + ".wav"))
            if name == "backing":
                self.assertFalse(stem[3 * rate : 68 * rate].any())
                self.assertTrue(stem[:rate].any())
                self.assertTrue(stem[70 * rate : 82 * rate].any())
            if name == "voice":
                self.assertFalse(stem[68 * rate : 82 * rate].any())
                self.assertLess(np.count_nonzero(stem.any(axis=1)), rate * 30)
            y = y - stem
        self.assertLess(np.abs(y).max(), 1e-6)
