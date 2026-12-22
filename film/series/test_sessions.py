"""Run from film with python -m unittest discover -s series."""

import json
import unittest
from pathlib import Path

import numpy as np

import sessions as s


class Sessions(unittest.TestCase):
    def test_released_catalog(self):
        releases = json.loads(Path("../studio.json").read_text())["products"]
        edits = s.scripts()
        listening = json.loads(Path("series/listening.json").read_text())
        separate = {"afterbar", *listening}
        self.assertEqual(len(separate), len(listening) + 1)
        self.assertTrue(separate.isdisjoint(edits))
        # The web media tests check each listening session against its actual files and captions.
        self.assertTrue(Path("../web/public/media/afterbar/afterbar-demo.mp4").is_file())
        self.assertEqual(set(edits) | separate, {k for k, v in releases.items() if not v.get("stage")})
        self.assertEqual(set(edits), set(s.chapters()))
        self.assertEqual(len({e["say"] for e in edits.values()}), len(edits))
        for slug, e in edits.items():
            self.assertEqual(e["name"], releases[slug]["name"])
            self.assertLessEqual(len(e["say"].split()), 13)
            self.assertRegex(e["tint"], r"^#[0-9a-f]{6}$")
            self.assertIn(e["metal"], ("pulse", "orbit", "fold", "flare", "drift", "bloom"))

    def test_effect_credits_match_current_names(self):
        effects = json.loads(Path("series/effects/chapters.json").read_text())
        credits = {part for episode in effects.values() for row in episode for part in row["source"].split(" + ")}
        stems = {"drums", "Drums", "lead", "bass", "Full mix", "Modelled guitar"}
        self.assertFalse(credits - set(s.RELEASED.values()) - stems, "Credit the current product names")

    def test_decisions(self):
        items = [{"title": "Early", "detail": "Filtered chords", "source": "Source stem"} for _ in range(4)]
        s.validate(items)
        with self.assertRaisesRegex(ValueError, "four"):
            s.validate(items[:3])
        with self.assertRaisesRegex(ValueError, "comparison"):
            s.validate([dict(items[0], before="Dry"), *items[1:]])

    def test_voice_window(self):
        t = np.arange(48000) / 48000
        tone = np.sin(t * 330 * np.pi * 2) * 0.5
        speech, gain, cues = s.automate([(45, "Hello.", tone), (1554, "Bye.", tone)])
        self.assertEqual(speech.shape, (2688000, 2))
        self.assertEqual(gain[0], 1)
        self.assertLess(gain[80000], 0.5)
        self.assertEqual(gain[168 * 1600], 1)
        self.assertEqual([c["startMs"] for c in cues], [1500, 51800])
        self.assertEqual(cues[-1]["endMs"], 52800)
        with self.assertRaisesRegex(ValueError, "room"):
            s.automate([(158, "Too late.", tone)])

    def test_voice_never_replaces_existing_take(self):
        with self.assertRaises(FileExistsError):
            s.record("kick-stencil", Path("series/test_sessions.py"))


class Timeline(unittest.TestCase):
    def test_programme(self):
        all_chapters = s.chapters()
        self.assertEqual(set(all_chapters), set(s.scripts()))
        for chapters in all_chapters.values():
            s.validate(chapters)
        self.assertEqual(s.FRAMES, 2 * 168 + 4 * 336)
        self.assertEqual(
            s.vtt([s.cue("Two filters.", 45, 48000)]),
            "WEBVTT\n\n1\n00:00:01.500 --> 00:00:02.500\nTwo filters.\n\n",
        )


class Masters(unittest.TestCase):
    def test_review_profile(self):
        from deliver_sessions import PROFILE
        from delivery import OUTPUT, verify_streams

        self.assertEqual(PROFILE[0]["width"], 1920)
        self.assertEqual(PROFILE[0]["height"], 1080)
        self.assertEqual(PROFILE[0]["nb_frames"], "1680")
        verify_streams(PROFILE, PROFILE)
        with self.assertRaisesRegex(ValueError, "width"):
            verify_streams(OUTPUT, PROFILE)
        self.assertEqual(OUTPUT[0]["nb_frames"], "2184")

    def test_aac_trim(self):
        from deliver_sessions import audio_filter

        self.assertEqual(audio_filter({}), [])
        self.assertEqual(audio_filter({"trimDb": -0.9}), ["-af", "volume=-0.9dB"])
        with self.assertRaisesRegex(ValueError, "reduce"):
            audio_filter({"trimDb": 1})
