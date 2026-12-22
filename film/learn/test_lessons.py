# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import json
import unittest
from pathlib import Path

import teach


class LessonTest(unittest.TestCase):
    def test_programme(self):
        self.assertEqual(list(teach.edits()), ["pole-field", "tract-form", "cutline", "lumenverb"])
        for edit in teach.edits().values():
            self.assertTrue(edit["preset"])
            self.assertEqual(len(edit["cards"]), 7)
            self.assertEqual(teach.ORDER[1:4], "abc")
            self.assertEqual(len(teach.ORDER) * teach.SAMPLES, 39200 * 48)
            for title, note, narration in edit["cards"]:
                self.assertLessEqual(len(title), 33)
                self.assertLessEqual(len(note), 55)
                self.assertLessEqual(len(narration.split()), 14)

    def test_chapter_names_match_the_catalogue(self):
        products = json.loads(Path("../studio.json").read_text())["products"]
        for slug, edit in teach.edits().items():
            name = products[slug]["name"]
            self.assertEqual(edit["name"], name)
            self.assertIn(name, edit["cards"][4][2], "Record the editor cue with the current product name")

    def test_voice_guard(self):
        with self.assertRaisesRegex(ValueError, "long"):
            teach.voice_window(2, 6 * 48000)
        self.assertEqual(teach.voice_window(1, 48000), (5900, 6900))

    def test_voice_cues(self):
        self.assertEqual(teach.stamp(16800), "00:00:16.800")
        self.assertEqual(teach.stamp(39200), "00:00:39.200")
