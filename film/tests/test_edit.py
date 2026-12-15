import json
import unittest
from pathlib import Path

from finish import FRAMES, check_edit, cue, features, srt


class FilmTests(unittest.TestCase):
    def setUp(self):
        self.edit = json.loads(Path("edit.json").read_text())

    def test_grid(self):
        self.assertEqual(FRAMES, 2184)
        check_edit(self.edit)
        self.edit["features"][1]["slug"] = "ligature"
        with self.assertRaisesRegex(ValueError, "released"):
            check_edit(self.edit)

    def test_cutaway(self):
        self.edit["features"][5]["dry"] = 170
        with self.assertRaisesRegex(ValueError, "dry"):
            check_edit(self.edit)

    def test_upload_credits_current_feature_names(self):
        products = json.loads(Path("../studio.json").read_text())["products"]
        copy = Path("YouTube.txt").read_text()
        for shot in self.edit["features"]:
            self.assertIn(products[shot["slug"]]["name"], copy, "Refresh the credits for the selected features")

    def test_caption_round_trip(self):
        self.assertEqual(
            srt([cue("Human Being Audio.", 2040, 96000)]),
            "1\n00:01:08,000 --> 00:01:10,000\nHuman Being Audio.\n\n",
        )

    def test_music_measurements(self):
        import numpy as np

        audio = np.zeros((1600 * 2, 2))
        audio[1600] = [0.8, 0.2]
        wave = features(audio)
        self.assertEqual(len(wave), 2)
        self.assertEqual(max(wave[0]), 0)
        self.assertGreater(max(wave[1]), 0)
