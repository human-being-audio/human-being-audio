# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import json
import unittest
from pathlib import Path

import numpy as np
import pyloudnorm as pyln
import soundfile as sf
from scipy import signal

HERE = Path(__file__).resolve().parent
PRODUCTS = [
    "lumenverb",
    "backplane",
    "phase-weld",
    "resolvent",
    "orbit-tension",
    "peak-mantle",
    "diptych",
    "livecut-redux",
    "pole-field",
    "prism-vein",
    "sendust",
]
BAR = 67200


class Effects(unittest.TestCase):
    def test_copy(self):
        chapters = json.loads((HERE / "chapters.json").read_text())
        self.assertEqual(set(chapters), set(PRODUCTS))
        for name, rows in chapters.items():
            self.assertEqual(len(rows), 4, name)
            for i, row in enumerate(rows):
                self.assertTrue(0 < len(row["title"]) <= 26, row)
                self.assertTrue(0 < len(row["detail"]) <= 44, row)
                self.assertTrue(row["source"], row)
                self.assertEqual("before" in row, i < 3)
                self.assertEqual("after" in row, i < 3)

    def test_bounces(self):
        import score_fx

        meter = pyln.Meter(48000)
        for slug in PRODUCTS:
            with self.subTest(slug=slug):
                path = HERE.parents[1] / "public" / "sessions" / slug / "music.wav"
                self.assertEqual(sf.info(path).subtype, "PCM_24")
                song, rate = sf.read(path)
                self.assertEqual((rate, song.shape), (48000, (40 * BAR, 2)))
                self.assertLess(abs(meter.integrated_loudness(song) + 14), 0.6)
                self.assertLess(np.abs(signal.resample_poly(song, 4, 1, axis=0)).max(), 0.84)
                before, payoff = np.split(song[24 * BAR : 32 * BAR].ravel(), 2)
                self.assertLess(np.corrcoef(before, payoff)[0, 1], 0.99, "Change the arrangement at the drop")
                for start in (4, 12, 20):
                    a, b = np.split(song[start * BAR : (start + 8) * BAR], 2)
                    self.assertGreater(np.std(a - b), 0.002, "No audible change across the cut")
                    self.assertLess(abs(meter.integrated_loudness(a) - meter.integrated_loudness(b)), 1.0)
                self.assertEqual(len(score_fx.CUTS[slug]), 3)


if __name__ == "__main__":
    unittest.main()
