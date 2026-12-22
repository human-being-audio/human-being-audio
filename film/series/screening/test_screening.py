# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import json
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

import screening


class Review(unittest.TestCase):
    def test_ready_and_pending(self):
        with TemporaryDirectory() as temp:
            dest = Path(temp)
            new = dest / "Sessions"
            new.mkdir()
            for suffix in ["mp4", "jpg", "srt", "vtt"]:
                (new / f"kick-stencil.{suffix}").write_text("WEBVTT\n\n")
            items = screening.playlist(dest, preview=True)
            expected = json.loads((screening.ROOT / "studio.json").read_text())["products"]
            separate = {"afterbar", *json.loads((screening.HERE.parent / "listening.json").read_text())}
            self.assertTrue(separate.isdisjoint(p["slug"] for p in items))
            self.assertEqual(
                {p["slug"] for p in items} | separate,
                {s for s, p in expected.items() if not p.get("stage")},
            )
            self.assertNotIn("afterbar", {p["slug"] for p in items})
            self.assertEqual([i["slug"] for i in items if i["ready"]], ["kick-stencil"])
            self.assertTrue(all(len(i["chapters"]) == 4 for i in items))
            self.assertTrue(all(i["name"] == expected[i["slug"]]["name"] for i in items))
            with self.assertRaisesRegex(ValueError, "strike-body"):
                screening.playlist(dest, preview=False)


class ComparisonArchive(unittest.TestCase):
    def setUp(self):
        root = Path(self.enterContext(TemporaryDirectory()))
        self.dest = root / "Review"
        self.originals = root / "Archive/Current"
        self.originals.mkdir(parents=True)
        (root / "studio.json").write_bytes((screening.ROOT / "studio.json").read_bytes())
        self.enterContext(patch.object(screening, "ROOT", root))
        self.enterContext(patch.object(screening, "FILM", root / "film"))
        public = screening.FILM / "public"
        public.mkdir(parents=True)
        for asset in ("anybody.woff2", "martian-mono.woff2", "mark.svg"):
            (public / asset).write_bytes(b"asset")
        for item in screening.playlist(self.dest, preview=True):
            slug = item["slug"]
            site = root / "web/public/media" / slug
            site.mkdir(parents=True)
            for ext, suffix in [("mp4", "-demo.mp4"), ("webp", "-demo-poster.webp")]:
                (self.originals / f"{slug}.{ext}").write_text(f"original {slug} {ext}")
                (site / (slug + suffix)).write_text("new website media")

    def test_refresh_preserves_originals_and_drafts(self):
        self.dest.mkdir()
        current = self.dest / "Current"
        self.originals.rename(current)
        new = self.dest / "Sessions"
        new.mkdir()
        marker = new / "kick-stencil.mp4"
        marker.write_text("new cut")
        screening.build(self.dest, preview=True)
        self.assertEqual(marker.read_text(), "new cut")
        for item in screening.playlist(self.dest, preview=True):
            slug = item["slug"]
            for ext in ("mp4", "webp"):
                self.assertEqual((current / f"{slug}.{ext}").read_text(), f"original {slug} {ext}")
        page = (self.dest / "index.html").read_text()
        self.assertIn("data:font/woff2;base64,", page)
        self.assertNotIn("https://", page)
        self.assertIn("Product Sessions", page)

    def test_new_destination_requires_explicit_originals(self):
        with self.assertRaisesRegex(ValueError, "--originals"):
            screening.build(self.dest, preview=True)
        self.assertFalse((self.dest / "Current").exists())
        screening.build(self.dest, preview=True, originals=self.originals)
        for f in self.originals.iterdir():
            self.assertEqual((self.dest / "Current" / f.name).read_bytes(), f.read_bytes())
        with self.assertRaisesRegex(FileExistsError, "Current"):
            screening.build(self.dest, preview=True, originals=self.originals)

    def test_incomplete_archive_never_gets_filled_from_the_site(self):
        (self.originals / "kick-stencil.webp").write_bytes(b"")
        with self.assertRaisesRegex(ValueError, "kick-stencil.webp"):
            screening.build(self.dest, preview=True, originals=self.originals)
        self.assertFalse((self.dest / "Current").exists())
        self.dest.mkdir(exist_ok=True)
        current = self.dest / "Current"
        self.originals.rename(current)
        (current / "kick-stencil.mp4").unlink()
        with self.assertRaisesRegex(ValueError, "kick-stencil.mp4"):
            screening.build(self.dest, preview=True)
        self.assertFalse((current / "kick-stencil.mp4").exists())
        self.assertFalse((self.dest / "index.html").exists())

    def test_interrupted_copy_keeps_destination_uninitialised(self):
        with (
            patch.object(screening.shutil, "copy2", side_effect=OSError("Disk full")),
            self.assertRaisesRegex(OSError, "Disk full"),
        ):
            screening.build(self.dest, preview=True, originals=self.originals)
        self.assertFalse((self.dest / "Current").exists())
        self.assertFalse((self.dest / "index.html").exists())
