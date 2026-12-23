# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import json
import subprocess
import unittest
from pathlib import Path

import takes


class Sessions(unittest.TestCase):
    def test_timing(self):
        self.assertEqual(takes.FRAMES, 336)
        self.assertAlmostEqual(takes.STRETCH * 8 * 240 / 172, 11.2)
        self.assertAlmostEqual(takes.start({"bar": 5, "onset": 1.0}), 1 + 4 * 240 / 172)

    def test_coverage(self):
        episodes = json.loads((takes.HERE.parent / "direction.json").read_text())
        self.assertEqual(set(takes.sessions()), set(episodes))
        for slug, edit in takes.sessions().items():
            with self.subTest(slug=slug):
                self.assertEqual(len(edit["shots"]), 3)
                self.assertEqual(len({shot["file"] for shot in edit["shots"]}), 3)
                if not edit.get("native"):
                    x, y = edit["xy"]
                    self.assertTrue(0 <= x <= 5120 - 2560 and 0 <= y <= 2880 - 1600)
                for shot in edit["shots"]:
                    self.assertEqual(Path(shot["file"]).parts[0], slug)
                    self.assertRegex(shot["sha256"], r"^[0-9a-f]{64}$")
                    left, top, width, height = shot.get("focus", edit["focus"])
                    self.assertTrue(0 <= left < left + width <= 2560)
                    self.assertTrue(0 <= top < top + height <= 1600)
                    if edit.get("native"):
                        self.assertEqual(Path(shot["file"]).suffix, ".mp4")
                        self.assertNotIn("onset", shot)
                        continue
                    self.assertLessEqual(1, shot["bar"])
                    self.assertLessEqual(shot["bar"], 9)
                    self.assertGreater(takes.start(shot), 0)

    def test_every_still_is_in_the_galleries_the_films_were_cut_from(self):
        try:
            names = takes.git("ls-tree", "-r", "--name-only", takes.GALLERIES, "web/public/media").decode().split()
        except subprocess.CalledProcessError:
            self.skipTest("a shallow clone lacks that commit")
        for slug, edit in takes.sessions().items():
            if isinstance(edit["detail"], str):
                self.assertIn(f"web/public/media/{slug}/gallery/{edit['detail']}", names)

    def test_dub_reprises_the_last_bar_of_the_snare_take(self):
        edit = takes.sessions()["sendust"]
        self.assertTrue(edit.get("native"), "Match the editor to the dub score")
        self.assertEqual(edit["detail"], {"shot": 3, "trim": takes.FRAMES - 84})

    def test_bad_video(self):
        with self.assertRaisesRegex(ValueError, "nb_frames"):
            takes.check({"nb_frames": "335"}, {"nb_frames": "336"})
        with self.assertRaisesRegex(ValueError, "color_space"):
            takes.check({}, {"color_space": "bt709"})
