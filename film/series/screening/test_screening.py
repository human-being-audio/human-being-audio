# SPDX-License-Identifier: AGPL-3.0-or-later
import json
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

import screening


class Review(unittest.TestCase):
    def test_ready_and_pending(self):
        with TemporaryDirectory() as temp:
            dest = Path(temp)
            new = dest / "Sessions"
            new.mkdir()
            for suffix in ["mp4", "jpg", "srt", "vtt"]:
                (new / f"datum.{suffix}").write_text("WEBVTT\n\n")
            items = screening.playlist(dest, preview=True)
            expected = json.loads((screening.ROOT / "studio.json").read_text())[
                "products"
            ]
            self.assertEqual(
                {p["slug"] for p in items},
                {s for s, p in expected.items() if not p.get("stage")},
            )
            self.assertEqual([i["slug"] for i in items if i["ready"]], ["datum"])
            self.assertTrue(all(len(i["chapters"]) == 4 for i in items))
            self.assertTrue(
                all(i["name"] == expected[i["slug"]]["name"] for i in items)
            )
            with self.assertRaisesRegex(ValueError, "strike-body"):
                screening.playlist(dest, preview=False)

    def test_generation_preserves_notes_and_drafts(self):
        with TemporaryDirectory() as temp:
            dest = Path(temp)
            (dest / "Sessions").mkdir()
            marker = dest / "Sessions/untouched.txt"
            marker.write_text("proof")
            screening.build(dest, preview=True)
            self.assertEqual(marker.read_text(), "proof")
            page = (dest / "index.html").read_text()
            self.assertIn("data:font/woff2;base64,", page)
            self.assertNotIn("https://", page)
            self.assertIn("Product Sessions", page)
            for item in screening.playlist(dest, preview=True):
                slug = item["slug"]
                self.assertGreater((dest / "Current" / f"{slug}.mp4").stat().st_size, 0)
                self.assertGreater(
                    (dest / "Current" / f"{slug}.webp").stat().st_size, 0
                )
