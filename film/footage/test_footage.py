import json
import unittest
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

    def test_stills_are_full_editors_for_every_released_product(self):
        products = json.loads((footage.ROOT / "studio.json").read_text())["products"]
        self.assertEqual(set(footage.gallery()), {key for key, p in products.items() if not p.get("stage")})


if __name__ == "__main__":
    unittest.main()
