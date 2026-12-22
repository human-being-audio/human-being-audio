"""Unit tests for factory/showcase/build_showcase.py's MP3 measurement and verification modes."""

from __future__ import annotations

import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest import mock

SHOWCASE_DIR = Path(__file__).resolve().parents[1] / "showcase"
sys.path.insert(0, str(SHOWCASE_DIR))
import build_showcase  # noqa: E402


def _make_manifest() -> dict:
    return {
        "lumenverb": [
            {
                "id": "01-test",
                "title": "Test One",
                "tag": "Tag",
                "bpm": 172,
                "key": "F min",
                "note": "Keep this note.",
                "duration": 1.23,
                "src": "/audio/lumenverb/01-test.mp3",
                "peaks": [4] * 64,
            }
        ],
        "kick-stencil": [
            {
                "id": "01-control",
                "title": "Control",
                "tag": "Drums",
                "bpm": 172,
                "key": "F min",
                "note": "Untouched.",
                "duration": 5.58,
                "src": "/audio/kick-stencil/01-control.mp3",
                "peaks": [50] * 64,
            }
        ],
    }


class TestBuildShowcaseMeasureAndCheck(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory(prefix="hba-showcase-test-")
        self.root = Path(self._tmp.name)
        self.audio_dir = self.root / "audio"
        self.manifest_path = self.root / "audioManifest.json"
        for slug, clip_id in (("lumenverb", "01-test"), ("kick-stencil", "01-control")):
            mp3 = self.audio_dir / slug / f"{clip_id}.mp3"
            mp3.parent.mkdir(parents=True, exist_ok=True)
            mp3.write_bytes(b"fake-mp3")
        self.manifest_path.write_text(json.dumps(_make_manifest(), indent=2) + "\n")

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def _patch_paths(self):
        return mock.patch.multiple(
            build_showcase,
            WEB_AUDIO_DIR=self.audio_dir,
            WEB_MANIFEST=self.manifest_path,
            require_ffmpeg=lambda: None,
        )

    def test_measure_updates_only_duration_and_peaks_for_selected_slug(self) -> None:
        expected_peaks = [12] * 64
        with (
            self._patch_paths(),
            mock.patch.object(build_showcase, "read_mp3_peaks", return_value=(4.56, expected_peaks)) as measure,
            redirect_stdout(io.StringIO()),
        ):
            code = build_showcase.measure_manifest("lumenverb", jobs=1)

        self.assertEqual(code, 0)
        measure.assert_called_once_with(self.audio_dir / "lumenverb" / "01-test.mp3", build_showcase.PEAK_BARS)
        after = json.loads(self.manifest_path.read_text())
        self.assertEqual(list(after.keys()), ["lumenverb", "kick-stencil"])
        self.assertEqual(
            after["lumenverb"][0],
            {
                "id": "01-test",
                "title": "Test One",
                "tag": "Tag",
                "bpm": 172,
                "key": "F min",
                "note": "Keep this note.",
                "duration": 4.56,
                "src": "/audio/lumenverb/01-test.mp3",
                "peaks": expected_peaks,
            },
        )
        self.assertEqual(after["kick-stencil"], _make_manifest()["kick-stencil"])

    def test_check_fails_and_names_measure_command_on_mismatch(self) -> None:
        stderr = io.StringIO()
        with (
            self._patch_paths(),
            mock.patch.object(build_showcase, "read_mp3_peaks", return_value=(1.23, [12] * 64)),
            redirect_stderr(stderr),
        ):
            code = build_showcase.check_manifest("lumenverb", jobs=1)

        self.assertEqual(code, 1)
        out = stderr.getvalue()
        self.assertIn("lumenverb/01-test", out)
        self.assertIn("python3 factory/showcase/build_showcase.py --measure lumenverb", out)

    def test_check_fails_with_all_products_command_when_multiple_mismatch(self) -> None:
        stderr = io.StringIO()
        with (
            self._patch_paths(),
            mock.patch.object(build_showcase, "read_mp3_peaks", return_value=(9.99, [20] * 64)),
            redirect_stderr(stderr),
        ):
            code = build_showcase.check_manifest(None, jobs=1)

        self.assertEqual(code, 1)
        out = stderr.getvalue()
        self.assertIn("lumenverb/01-test", out)
        self.assertIn("kick-stencil/01-control", out)
        self.assertIn("Fix with: python3 factory/showcase/build_showcase.py --measure", out)

    def test_check_passes_when_duration_and_peaks_match(self) -> None:
        def fake_peaks(mp3_path: Path, _num_bars: int = build_showcase.PEAK_BARS) -> tuple[float, list[int]]:
            if "lumenverb" in mp3_path.parts:
                return 1.23, [4] * 64
            return 5.58, [50] * 64

        stdout = io.StringIO()
        with (
            self._patch_paths(),
            mock.patch.object(build_showcase, "read_mp3_peaks", side_effect=fake_peaks),
            redirect_stdout(stdout),
        ):
            code = build_showcase.check_manifest(None, jobs=1)

        self.assertEqual(code, 0)
        self.assertIn("OK: 2 clips (2 products)", stdout.getvalue())

    def test_mp3_path_for_rejects_unexpected_src_or_missing_file(self) -> None:
        with self._patch_paths():
            with self.assertRaises(ValueError):
                build_showcase.mp3_path_for("lumenverb", {"id": "01-test", "src": "/audio/other/01-test.mp3"})
            with self.assertRaises(FileNotFoundError):
                build_showcase.mp3_path_for("lumenverb", {"id": "missing", "src": "/audio/lumenverb/missing.mp3"})

    def test_selected_manifest_products_rejects_empty_or_absent_slug(self) -> None:
        with self.assertRaises(ValueError):
            build_showcase.selected_manifest_products({}, "hba-2x9")

    def test_product_flag_still_rejects_non_recipe_product(self) -> None:
        with (
            mock.patch.object(sys, "argv", ["build_showcase.py", "--product", "hba-2x9"]),
            self.assertRaises(ValueError) as ctx,
        ):
            build_showcase.main()
        self.assertIn("No showcase recipe for hba-2x9", str(ctx.exception))

    def test_encode_clip_measures_encoded_mp3(self) -> None:
        item = {
            "product": "strike-body",
            "id": "01-test",
            "wav": str(self.root / "in.wav"),
            "title": "Test",
            "tag": "Tag",
            "bpm": 172.0,
            "key": "F min",
            "note": "Note",
        }
        fake_stats = mock.Mock(stdout=json.dumps({"input_tp": "-1.5"}))
        with (
            self._patch_paths(),
            mock.patch.object(build_showcase, "run"),
            mock.patch.object(build_showcase.subprocess, "run", return_value=fake_stats),
            mock.patch.object(build_showcase, "read_mp3_peaks", return_value=(5.0, [25] * 64)) as mp3_peaks,
            mock.patch.object(build_showcase, "read_wav_peaks") as wav_peaks,
        ):
            product, entry = build_showcase.encode_clip(item)

        self.assertEqual(product, "strike-body")
        self.assertEqual(entry["duration"], 5.0)
        self.assertEqual(entry["peaks"], [25] * 64)
        mp3_peaks.assert_called_once_with(self.audio_dir / "strike-body" / "01-test.mp3", build_showcase.PEAK_BARS)
        wav_peaks.assert_not_called()


if __name__ == "__main__":
    unittest.main()
