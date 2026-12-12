"""Tests for the clips replacing the catalog's videos."""

import unittest

import web_encode as enc


class WebEncode(unittest.TestCase):
    def test_streams(self):
        for kind in ("mp4", "webm"):
            with self.subTest(kind=kind):
                video = enc.video_args(kind, "datum")
                self.assertIn("bt709", video)
                self.assertIn("yuv420p", video)
                if kind == "mp4":
                    self.assertIn("4.1", video)
                else:
                    self.assertIn("libvpx-vp9", video)

    def test_lineage_fits_the_mp4_budget_without_reencoding_audio(self):
        args = enc.video_args("mp4", "lineage")
        self.assertEqual(args[args.index("-b:v") + 1], "1250k")
        self.assertIn("copy", enc.audio_args("mp4", {}))

    def test_exact_audio(self):
        self.assertIn("copy", enc.audio_args("mp4", {}))
        args = enc.audio_args("webm", {"trimDb": -0.9})
        self.assertIn("libopus", args)
        self.assertIn("volume=-0.9dB", args)
        self.assertNotIn("-af", enc.audio_args("webm", {}))

    def test_shipping_limits(self):
        enc.check_size("mp4", 12 * 1024 * 1024)
        for kind, limit in [("mp4", 12 * 1024 * 1024), ("webm", 12 * 1024 * 1024), ("webp", 400 * 1024)]:
            with self.assertRaisesRegex(ValueError, "budget"):
                enc.check_size(kind, limit + 1)
            with self.assertRaisesRegex(ValueError, "empty"):
                enc.check_size(kind, 0)
