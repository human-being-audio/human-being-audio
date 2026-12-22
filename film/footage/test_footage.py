import json
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import footage


class FootageTests(unittest.TestCase):
    def test_archive_check_uses_only_prepared_files(self):
        with (
            patch("sys.argv", ["footage.py", "--check"]),
            patch("builtins.print"),
            patch.object(footage.Path, "glob", side_effect=AssertionError("Check the saved media without web/")),
            patch.object(footage, "validate") as validate,
        ):
            footage.main()
        validate.assert_any_call(footage.OUT / "kick-stencil.webp")
        validate.assert_any_call(footage.OUT / "kick-stencil.mp4")

    def test_cut_list_tracks_edit_and_release_status(self):
        shots = footage.shots()
        self.assertEqual(set(shots), {item["slug"] for item in footage.features()})
        self.assertTrue(set(shots) <= set(footage.gallery()))

    def test_dry_boundaries_land_on_the_recorded_downbeat(self):
        shots = footage.shots()
        for slug, frame in [("lumenverb", 84), ("livecut-redux", 42)]:
            cue = shots[slug]
            start = footage.source_start(cue, frame)
            self.assertGreaterEqual(start, 0)
            self.assertAlmostEqual(start + frame / 30 * 300 / 301, cue["onset"])

    def test_livecut_matches_the_warpcut_drill_change_at_bar_four(self):
        cue = footage.shots()["livecut-redux"]
        self.assertEqual(cue["lastBar"]["file"], "livecut-redux/v2/takes/slice.mov")
        self.assertEqual(cue["lastBar"]["bar"], 4)
        plan = footage.sections(cue, 42)
        self.assertEqual([(dry, frames) for _, dry, frames in plan], [(42, 126), (0, 42)])

    def test_lumenverb_advances_one_frame_of_editor_latency(self):
        self.assertIn("fps=30,trim=start_frame=1,setpts=PTS-STARTPTS", footage.filters(footage.shots()["lumenverb"]))

    def test_instrument_seek_uses_source_tempo(self):
        cue = footage.shots()["tract-form"]
        self.assertAlmostEqual(footage.source_start(cue, 0), cue["onset"] + 16 * 60 / 172)

    def test_no_clips_without_room_for_the_dry_phrase(self):
        with self.assertRaisesRegex(ValueError, "pre-roll"):
            footage.source_start({"onset": 0.2, "bar": 1}, 42)

    def test_afterbar_uses_its_numbered_full_editor(self):
        with patch.object(footage, "probe", return_value={"width": 2980, "height": 2050}):
            footage.validate(footage.OUT / "afterbar.webp")
        with patch.object(footage, "probe", return_value={"width": 1920, "height": 1080}):
            with self.assertRaisesRegex(ValueError, "full Retina editor"):
                footage.validate(footage.OUT / "afterbar.webp")

    def test_every_released_product_has_a_still_after_its_opening_shot(self):
        released = footage.gallery()
        # The names come from git's index: the checkout CI tests leaves the pictures out.
        names = subprocess.check_output(
            ["git", "ls-files", "-z", "web/public/media/*/gallery/*.webp"], cwd=footage.ROOT, text=True
        )
        with tempfile.TemporaryDirectory() as tmp:
            for name in filter(None, names.split("\0")):
                path = Path(tmp) / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
            with (
                patch.object(footage, "ROOT", Path(tmp)),
                patch.object(footage, "probe", return_value={"width": 2560, "height": 1600}),
            ):
                for slug in released:
                    self.assertRegex(footage.still(slug).name, r"^0?2(-|\.)", slug)

    def test_a_still_passes_over_a_detail_crop(self):
        with tempfile.TemporaryDirectory() as tmp:
            gallery = Path(tmp) / "web/public/media/ab/gallery"
            gallery.mkdir(parents=True)
            for shot in range(1, 5):
                (gallery / f"{shot}.webp").touch()
            sizes = {"1.webp": (2560, 1600), "2.webp": (1920, 1080), "3.webp": (2560, 1600), "4.webp": (2560, 1600)}

            def probe(path):
                width, height = sizes[path.name]
                return {"width": width, "height": height}

            with patch.object(footage, "ROOT", Path(tmp)), patch.object(footage, "probe", probe):
                self.assertEqual(footage.still("ab").name, "3.webp")
                sizes.update({"3.webp": (1920, 1080), "4.webp": (1920, 1080)})
                with self.assertRaisesRegex(ValueError, "ab: add a full Retina editor"):
                    footage.still("ab")

    def test_stills_are_full_editors_for_every_released_product(self):
        products = json.loads((footage.ROOT / "studio.json").read_text())["products"]
        self.assertEqual(set(footage.gallery()), {key for key, p in products.items() if not p.get("stage")})


if __name__ == "__main__":
    unittest.main()
