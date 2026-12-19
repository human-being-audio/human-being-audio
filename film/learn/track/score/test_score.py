# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import json
import tempfile
import unittest
from pathlib import Path

import numpy as np
import soundfile as sf

import render
import score


class TestScore(unittest.TestCase):
    def setUp(self):
        self.song = score.compose()

    def test_daw_contract(self):
        self.assertEqual(self.song["bars"], 128)
        for track in self.song["tracks"].values():
            self.assertTrue(track["notes"])
            self.assertEqual(sorted(track["notes"]), track["notes"])
            ends = {}
            for t, length, pitch, velocity in track["notes"]:
                self.assertGreaterEqual(t, ends.get(pitch, 0))
                self.assertTrue(0 < velocity <= 127 and length > 0)
                ends[pitch] = t + length
                self.assertLessEqual(ends[pitch], 512)
            self.assertTrue(score.midi(track).endswith(bytes.fromhex("ff2f00")))

    def test_actual_patches(self):
        for bank in ["tracks", "effects"]:
            for item in self.song[bank].values():
                p = json.loads(score.patch(item).read_text())
                self.assertFalse(item["changes"].keys() - p.get("params", p).keys())

    def test_tape_return_uses_the_tracks_tempo(self):
        hit = np.zeros((4 * score.BEAT, 2))
        hit[0] = 0.6
        tape = render.play(self.song["effects"]["remanence"], source=hit)
        # Spring Dub Chamber's first dotted tap is 3/4 of a dotted quarter.
        self.assertAlmostEqual(np.argmax(abs(tape[:, 0])) / score.BEAT, 1.125, delta=0.02)

    def test_pocket(self):
        for track in self.song["tracks"].values():
            if track["stem"] not in ("snare", "kick", "tops"):
                continue
            for beat, *_ in track["notes"]:
                if 128 <= beat < 160:
                    step = round(beat * 4)
                    lag = 720 if step % 2 and track["stem"] == "tops" else 0
                    self.assertEqual(round((beat - step / 4) * 16800), lag)


class TestMix(unittest.TestCase):
    def test_sum_pcm24(self):

        a = render.pcm(np.array([0.12, 0.26, -0.05]))
        b = render.pcm(np.array([0.04, -0.08, 0.44]))
        np.testing.assert_array_equal(a + b, render.pcm(a + b))
        with self.assertRaises(ValueError):
            render.pcm(np.array([1.0]))

    def test_native_bounce(self):

        for name, track in score.compose()["tracks"].items():
            start = int(track["notes"][0][0] // 4) * 4
            audio = render.play(track, start, 4)
            self.assertEqual((67200, 2), audio.shape)
            self.assertGreater(abs(audio).max(), 0.01, name)


class TestComparisons(unittest.TestCase):
    def setUp(self):
        score.OUT.mkdir(exist_ok=True, parents=True)

    def test_matched(self):

        t = np.arange(8 * score.BAR) / 48000
        x = np.tile(np.sin(t * 220 * np.pi)[:, None], (1, 2))
        with tempfile.TemporaryDirectory(dir=score.OUT) as root:
            reports = render.matched(Path(root), [x * 0.4, x * 0.95, x * 0.07])
            lufs = [m["lufs"] for m in reports.values()]
            self.assertLess(max(lufs) - min(lufs), 0.05)
            for m in reports.values():
                self.assertLess(m["truePeak"], -1.0)
                self.assertEqual(m["frames"], 8 * score.BAR)

    def test_sums(self):

        with tempfile.TemporaryDirectory(dir=score.OUT) as d:
            p = Path(d)
            a = np.ones((1000, 2)) * 0.125
            for name, x in [("one", a), ("two", 2 * a), ("premaster", 3 * a)]:
                sf.write(p / f"{name}.wav", x, 48000, subtype="PCM_24")
            render.check_sum([p / "one.wav", p / "two.wav"], p / "premaster.wav", 1000)
            with self.assertRaises(ValueError):
                render.check_sum([p / "two.wav"], p / "premaster.wav", 1000)
