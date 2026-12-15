import unittest

from review import chapter_map, metadata


class ReviewTests(unittest.TestCase):
    def test_comparison_starts(self):
        starts = chapter_map()
        self.assertEqual(starts[1092], "Lumenverb — With reverb")
        self.assertEqual(starts[1218], "Livecut Redux — Sliced")

    def test_exact_chapters(self):
        text = metadata({0: "One", 168: "Two"})
        self.assertIn("TIMEBASE=1/30\nSTART=0\nEND=168\n", text)
        self.assertIn("START=168\nEND=2184", text)
