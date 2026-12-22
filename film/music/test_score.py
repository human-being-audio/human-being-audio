# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import unittest
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import signal

SOUND = Path(__file__).resolve().parents[1] / "public/sound"
BAR = 67200


class Score(unittest.TestCase):
    def read(self, filename):
        audio, rate = sf.read(SOUND / filename)
        self.assertEqual(rate, 48000, "Match the 48 kHz film timeline")
        self.assertEqual(audio.shape, (52 * BAR, 2), "Every stem must start at 0 and run to frame 2184")
        self.assertTrue(np.isfinite(audio).all())
        return audio

    def test_master_and_stems(self):
        mix = self.read("music.wav")
        oversampled = signal.resample_poly(mix, 4, 1, axis=0)
        self.assertLess(np.max(np.abs(oversampled)), 10 ** (-1.5 / 20), "Keep 1.5 dB of true peak headroom before AAC")
        self.assertLess(np.max(np.abs(mix[-240:])), 0.001, "Fade out the logo tail")
        reconstructed = np.zeros_like(mix)
        for name, bar in [
            ("kick-stencil", 4),
            ("strike-body", 8),
            ("tract-form", 12),
            ("subprint", 16),
            ("hba-2x9", 20),
            ("lumenverb", 26),
            ("livecut-redux", 29),
            ("transitions", 35),
        ]:
            stem = self.read(f"stems/{name}.wav")
            self.assertGreater(np.max(np.abs(stem[bar * BAR : (bar + 1) * BAR])), 0.01, name)
            reconstructed += stem
        self.assertLess(np.max(np.abs(reconstructed - mix)), 0.000002, "Print master gain to all stems")

    def test_listening_windows(self):
        mix = self.read("music.wav")
        hba_2x9 = self.read("stems/hba-2x9.wav")
        room = self.read("stems/lumenverb.wav")
        self.assertTrue(np.array_equal(mix[24 * BAR : 26 * BAR], hba_2x9[24 * BAR : 26 * BAR]))
        self.assertFalse(np.any(room[24 * BAR : 26 * BAR]), "Keep the dry example free of reverb")
        self.assertTrue(np.any(room[27 * BAR : 28 * BAR]), "Let the chamber ring")
        self.assertFalse(
            np.any(self.read("stems/livecut-redux.wav")[28 * BAR : 29 * BAR]), "Play one clean bar before the cut"
        )


if __name__ == "__main__":
    unittest.main()
