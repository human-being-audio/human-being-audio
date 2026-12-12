# SPDX-License-Identifier: AGPL-3.0-or-later
import json
import unittest
from pathlib import Path

import takes


class Sessions(unittest.TestCase):
    def test_timing(self):
        self.assertEqual(takes.FRAMES, 336)
        self.assertAlmostEqual(takes.STRETCH * 8 * 240 / 172, 11.2)
        self.assertAlmostEqual(takes.start({"bar": 5, "onset": 1.0}), 1 + 4 * 240 / 172)

    def test_coverage(self):
        products = json.loads((takes.ROOT / "studio.json").read_text())["products"]
        self.assertEqual(
            set(takes.sessions()),
            {s for s, p in products.items() if not p.get("stage")},
        )
        for slug, edit in takes.sessions().items():
            with self.subTest(slug=slug):
                self.assertEqual(len(edit["shots"]), 3)
                self.assertEqual(len({shot["file"] for shot in edit["shots"]}), 3)
                x, y = edit["xy"]
                self.assertTrue(0 <= x <= 5120 - 2560 and 0 <= y <= 2880 - 1600)
                left, top, width, height = edit["focus"]
                self.assertTrue(0 <= left < left + width <= 2560)
                self.assertTrue(0 <= top < top + height <= 1600)
                for shot in edit["shots"]:
                    self.assertEqual(Path(shot["file"]).parts[0], slug)
                    self.assertRegex(shot["sha256"], r"^[0-9a-f]{64}$")
                    self.assertLessEqual(1, shot["bar"])
                    self.assertLessEqual(shot["bar"], 9)
                    self.assertGreater(takes.start(shot), 0)

    def test_bad_video(self):
        with self.assertRaisesRegex(ValueError, "nb_frames"):
            takes.check({"nb_frames": "335"}, {"nb_frames": "336"})
        with self.assertRaisesRegex(ValueError, "color_space"):
            takes.check({}, {"color_space": "bt709"})
