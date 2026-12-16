"""Run from film with python -m unittest discover -s series."""

import unittest

import reel


class Reel(unittest.TestCase):
    def test_chapter_boundaries(self):
        text = reel.metadata(["Kick Stencil", "Strike Body"])
        self.assertIn("START=56000\nEND=112000\ntitle=Strike Body", text)
        chapters: list[dict[str, object]] = [
            {"start_time": 0, "end_time": 56, "tags": {"title": "Kick Stencil"}},
            {"start_time": 56, "end_time": 112, "tags": {"title": "Strike Body"}},
        ]
        reel.verify_chapters(chapters, ["Kick Stencil", "Strike Body"])
        chapters[1]["start_time"] = 56.021333
        with self.assertRaisesRegex(ValueError, "chapter"):
            reel.verify_chapters(chapters, ["Kick Stencil", "Strike Body"])

    def test_caption_offsets_and_numbering(self):
        cues = [{"text": "A", "startMs": 1800, "endMs": 4000}, {"text": "B", "startMs": 51800, "endMs": 53645}]
        srt = reel.captions([cues] * 23)
        self.assertIn("3\n00:00:57,800 --> 00:01:00,000\nA", srt)
        self.assertIn("46\n00:21:23,800 --> 00:21:25,645\nB", srt)
        with self.assertRaisesRegex(ValueError, "caption"):
            reel.captions([[dict(cues[0], endMs=56001)]])

    def test_trim_precedes_concat(self):
        graph = reel.audio_graph([{}, {"trimDb": -0.9}])
        self.assertIn("volume=-0.9dB", graph)
        self.assertIn("concat=n=2:v=0:a=1", graph)
        self.assertLess(graph.index("volume="), graph.index("concat="))

    def test_clock_and_priming(self):
        reel.verify_clock("video", [0, 6000, 3000], 3000, 3)
        with self.assertRaisesRegex(ValueError, "audio"):
            reel.verify_clock("audio", [0, 1024, 2049], 1024, 3)

    def test_single_encode_reserves_headroom(self):
        graph = reel.audio_graph([{}, {"trimDb": -0.9}])
        self.assertTrue(graph.endswith("concat=n=2:v=0:a=1,volume=-0.7dB[mix]"))
