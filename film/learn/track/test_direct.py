# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import unittest

import direct


class Direction(unittest.TestCase):
    def test_ten_cuts(self):
        self.assertEqual(list(direct.edits()), ["05", "06", "07", "08"])
        for edit in direct.edits().values():
            self.assertEqual(len(edit["cuts"]), 10)
            self.assertEqual(edit["order"][2:5], "xyz")
            self.assertEqual(len(edit["order"]), len(edit["cuts"]))
            self.assertEqual(edit["order"][7:9], edit["best"] * 2)
            for i, (title, subtitle, words) in enumerate(edit["cuts"]):
                self.assertEqual(bool(words), i in (0, 1, 5, 6, 9))
                self.assertLessEqual(len(title), 36)
                self.assertLessEqual(len(subtitle), 63)
                self.assertLessEqual(len(words.split()), 13)

    def test_audio_clock(self):
        self.assertEqual(direct.BLOCK * 10, 56 * 48_000)
        self.assertEqual(direct.span(9, 48_000), (50700, 51700))
        with self.assertRaisesRegex(ValueError, "long"):
            direct.span(5, 48_000 * 6)

    def test_music_position(self):
        self.assertEqual([direct.half("08", i) for i in range(10)], [0, 1, 1, 1, 1, 0, 1, 0, 1, 0])
        for chapter in ("05", "06", "07"):
            self.assertEqual([direct.half(chapter, i) for i in range(10)], [0, 1, 0, 0, 0, 1, 0, 0, 1, 0])

    def test_headroom_with_any_mutes(self):
        import numpy as np

        stems = np.array([[0.7, -0.5], [0.6, -0.1], [-0.9, 0.3]])
        self.assertAlmostEqual(direct.trim(stems), 0.85 / 1.3)

    def test_delivery_rejects_true_peak_overshoot(self):
        import numpy as np

        with self.assertRaisesRegex(ValueError, "peak"):
            direct.check_peak(np.ones((4800, 2)))
        direct.check_peak(np.zeros((4800, 2)))
