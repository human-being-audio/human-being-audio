# SPDX-License-Identifier: AGPL-3.0-or-later
"""Check the delivered decodes and the four audible comparisons."""

import unittest
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import signal

FILM = Path(__file__).resolve().parents[2]
OUT = FILM / "build/learn/audio"
WEB = FILM.parent / "web/public/learn"
RATE, BEAT = 48000, 16800


def read(slug, letter):
    return sf.read(OUT / slug / f"{letter}.wav")[0]


def rms(x):
    return np.sqrt((x**2).mean())


class Loops(unittest.TestCase):
    def test_synced_lossless_web_loops(self):
        for slug in ("cutline", "aperture", "pole-field", "tract-form"):
            for letter in "abc":
                with self.subTest(slug=slug, letter=letter):
                    web, rate = sf.read(WEB / slug / "audio" / f"{letter}.flac")
                    wav, master_rate = sf.read(OUT / slug / f"{letter}.wav")
                    self.assertEqual((rate, master_rate), (RATE, RATE))
                    self.assertEqual(web.shape, (16 * BEAT, 2))
                    self.assertLessEqual(np.max(abs(web - wav)), 1.0 / 32768)
                    self.assertLess(np.max(abs(signal.resample_poly(web, 4, 1, axis=0))), 0.90)
                    self.assertLess(np.max(abs(web[0] - web[-1])), 0.025)

    def test_backings_and_playback_headroom(self):
        for slug in ("cutline", "aperture", "pole-field", "tract-form"):
            folder = WEB / slug / "audio"
            with self.subTest(slug=slug):
                source = folder / "backing.flac"
                backing, rate = sf.read(source)
                self.assertEqual(
                    (rate, backing.shape, sf.info(source).subtype), (RATE, (16 * BEAT, 2), "PCM_16")
                )
                self.assertLess(np.max(abs(backing[[0, -1]])), 0.001)
                self.assertGreater(rms(backing), 0.02)
                if slug in ("cutline", "aperture"):
                    self.assertLess(rms(backing[14 * BEAT :]), 0.001)
                for letter in "abc":
                    focus = sf.read(folder / f"{letter}.flac")[0]
                    for x in (focus, focus + backing):
                        played = signal.resample_poly(0.74 * x, 4, 1, axis=0, padtype="wrap")
                        self.assertLess(np.max(abs(played)), 10 ** (-1 / 20))

    def test_cutline_fill_starts_on_beat_15(self):
        a, b, c = [read("cutline", k) for k in "abc"]
        self.assertGreater(rms(a - b), 0.003)
        at = 14 * BEAT
        np.testing.assert_array_equal(b[:at], c[:at])
        self.assertGreater(rms(b[at:] - c[at:]), 0.035)

    def test_aperture_decay_in_the_final_rest(self):
        dry, short, long = [rms(read("aperture", k)[-BEAT:]) for k in "abc"]
        self.assertLess(dry, 0.0005)
        self.assertGreater(long, max(0.003, short * 3))
        self.assertGreater(rms(read("aperture", "a") - read("aperture", "b")), 0.005)

    def test_room_meter_tracks_only_reverb(self):
        self.assertEqual(rms(read("aperture", "a-wet")), 0)
        direct = []
        for k in "bc":
            wet = read("aperture", k + "-wet")
            self.assertGreater(rms(wet), 0.005)
            dry = read("aperture", k) - wet
            direct.append(dry / rms(dry))
        self.assertLess(rms(direct[0] - direct[1]), 0.00002)

    def test_tract_form_holds_the_sub(self):
        a, b, c = [read("tract-form", k) for k in "abc"]
        low = signal.butter(8, 73, fs=RATE, output="sos")
        sub = signal.sosfilt(low, a, axis=0)
        self.assertGreater(rms(sub), 0.04)
        for full in b, c:
            difference = signal.sosfilt(low, full, axis=0) - sub
            self.assertLess(rms(difference), 0.05 * rms(sub))
        self.assertGreater(rms(b - c), 0.015)

    def test_pole_field_reaches_each_end(self):
        left, right, sweep = [read("pole-field", k) for k in "abc"]
        self.assertGreater(rms(left - right), 0.02)
        for beat in (4, 8, 12):
            for offset, target, opposite in ((0, left, right), (2, right, left)):
                at = (beat + offset) * BEAT
                t = slice(at, at + BEAT // 4)
                self.assertLess(rms(sweep[t] - target[t]), rms(sweep[t] - opposite[t]))


if __name__ == "__main__":
    unittest.main()
