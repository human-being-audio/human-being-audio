"""Check the printed Livecut stems and the actual master, including any voice automation."""

import unittest
from pathlib import Path

import numpy as np
import soundfile as sf

MEDIA = Path(__file__).resolve().parents[1] / "public/lc3"


class DrumDemo(unittest.TestCase):
    def test_only_drums_and_voice_between_intro_and_finale(self):
        music, rate = sf.read(MEDIA / "harmony.wav")
        self.assertFalse(music[round(rate * 2.8) : round(rate * 52 * 240 / 172)].any())
        self.assertTrue(music[73 * rate : 83 * rate].any())

    def test_narration_leaves_the_cuts_exposed(self):
        voice, rate = sf.read(MEDIA / "voice.wav")
        self.assertLess(np.count_nonzero(voice.any(axis=1)), 27 * rate)
        for a, b in [(11, 25), (31, 33), (56, 66), (73, 83)]:
            with self.subTest(seconds=(a, b)):
                self.assertFalse(voice[a * rate : b * rate].any())

    def test_speech_does_not_duck_the_break(self):
        # Recover the drum level from the mastered mix after subtracting speech.
        drums, rate = sf.read(MEDIA / "break.wav")
        mix, _ = sf.read(MEDIA / "mix.wav")
        voice, _ = sf.read(MEDIA / "voice.wav")
        scale = np.linalg.norm(mix[12 * rate : 15 * rate]) / np.linalg.norm(drums[12 * rate : 15 * rate])
        for sec in range(6, 71):
            s = slice(sec * rate, (sec + 1) * rate)
            if voice[s].any():
                error = mix[s] / scale - voice[s] - drums[s]
                self.assertLess(np.linalg.norm(error) / np.linalg.norm(drums[s]), 0.02, f"Drums dipped at {sec}s")
