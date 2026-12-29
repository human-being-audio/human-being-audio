"""Check the eight-minute edit without footage, plug-ins or voice files."""

import re
import unittest
from itertools import pairwise

from pictures import chapters, shots
from prism_score import HERE, SECTIONS, lap


def seconds(time):
    h, m, s = time.split(":")
    return 3600 * int(h) + 60 * int(m) + float(s)


class Walkthrough(unittest.TestCase):
    def test_complete_comparisons(self):
        phrase = 0
        for dest, source, length in SECTIONS:
            self.assertEqual(dest, phrase, "Keep the audio cut continuous")
            self.assertGreater(length, 0)
            self.assertGreaterEqual(source, 0)
            self.assertLessEqual(source + length, 45, "The performance lasts 180 bars")
            phrase += length
        self.assertEqual(phrase * lap, 480)

    def test_chapters_land_on_cuts(self):
        starts = [shot[0] for shot in shots]
        self.assertEqual(starts[0], 0)
        for start, end in pairwise([*starts, 480]):
            self.assertGreater(end, start)
            self.assertAlmostEqual(30 * start, round(30 * start))
        for start, _ in chapters:
            self.assertIn(start, starts)
        upload = (HERE / "YouTube.txt").read_text()
        marks = [60 * int(m) + int(s) for m, s in re.findall(r"^(\d+):(\d\d) ", upload, re.MULTILINE)]
        self.assertEqual(marks, [int(start) for start, _ in chapters])

    def test_captions_follow_selected_read(self):
        cues = (HERE / "English.vtt").read_text().strip().split("\n\n")[1:]
        last = 0
        starts = []
        captions = []
        for cue in cues:
            timing, *lines = cue.splitlines()
            start, end = map(seconds, timing.split(" --> "))
            self.assertTrue(last <= start < end <= 480, timing)
            self.assertTrue(1 <= len(lines) <= 2 and all(len(line) <= 40 for line in lines), cue)
            last = end
            starts.append(start)
            captions.extend(lines)
        words = []
        for line in (HERE / "narration.txt").read_text().splitlines():
            at, _, _, text = line.split("|", 3)
            self.assertIn(float(at), starts)
            words.append(text)
        spoken = " ".join(words)
        for read, display in [
            ("V S T three", "VST3"),
            ("Live twelve", "Live 12"),
            ("one, Prism Vein", "1-Prism Vein"),
            ("Command Shift T", "Cmd + Shift + T"),
            ("Control Shift T", "Ctrl + Shift + T"),
        ]:
            spoken = spoken.replace(read, display)
        self.assertEqual(" ".join(captions), spoken)


if __name__ == "__main__":
    unittest.main()
