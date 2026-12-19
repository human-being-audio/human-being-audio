# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
import unittest

import numpy as np

from measure import FRAMES, HOP, ROOT, SAMPLE_RATE, grid, harmonics, history, wave_pair


class Measurements(unittest.TestCase):
    def test_fundamental_and_second(self):
        t = np.arange(FRAMES * HOP) / SAMPLE_RATE
        mono = np.sin(np.pi * 2 * ROOT * t) + 0.4 * np.sin(np.pi * 4 * ROOT * t)
        stereo = np.array([mono, -mono]).T
        peaks = harmonics(stereo)
        self.assertEqual(peaks.shape, (168, 48))
        self.assertAlmostEqual(peaks[45, 1] / peaks[45, 0], 0.4, places=2)
        self.assertLess(peaks[45, 2:].max(), 0.01)
        self.assertRaises(ValueError, harmonics, stereo[:-1])

    def test_bass_does_not_move_with_upper_harmonics(self):
        source = np.zeros((3, FRAMES, 48))
        source[:, :, 0] = 0.5
        source[:, :, 2] = 0.15
        source[1, :, 3] = 0.3
        source[2, :, 5] = 0.1
        low, upper = wave_pair(source)
        np.testing.assert_array_equal(low[0], low[2])
        self.assertEqual(upper[0].max(), 0)
        self.assertRaises(ValueError, wave_pair, np.zeros_like(source))
        self.assertGreater(upper[1].max(), 0.4)

    def test_step_playhead_and_velocity(self):
        notes = {lane: [0] * 64 for lane in ("kick", "snare", "hat", "ghost")}
        notes["kick"][16] = 118
        notes["ghost"][17] = 56
        pads, cursor = grid(notes, 42)
        self.assertEqual(cursor, 0)
        self.assertGreater(pads[0, 0], pads[3, 1])
        self.assertEqual(grid(notes, 41)[1], 15)
        self.assertEqual(grid(notes, 167)[1], 15)

    def test_tail_moves_away_from_source(self):
        tick = np.zeros(FRAMES)
        tick[15] = 1
        self.assertEqual(history(tick, 14, 40).max(), 0)
        self.assertEqual(history(tick, 15, 40).argmax(), 0)
        self.assertEqual(history(tick, 28, 40).argmax(), 13)

    def test_audio_contract(self):
        import wave
        from pathlib import Path
        from tempfile import TemporaryDirectory

        from measure import read

        with TemporaryDirectory() as folder:
            path = Path(folder) / "mono.wav"
            with wave.open(str(path), "wb") as stream:
                stream.setnchannels(1)
                stream.setsampwidth(1)
                stream.setframerate(96000)
                stream.writeframes(bytes([128]) * (2 * FRAMES * HOP))
            self.assertRaises(ValueError, read, path)

    def test_layers_halo_offset_preserves_array_shape(self):
        import importlib
        import sys
        import types
        from unittest import mock

        traced = []
        stage = types.ModuleType("stage")
        for color in ("COPPER", "GOLD", "ICE", "PINK", "SILVER", "TEAL", "VIOLET", "WHITE"):
            setattr(stage, color, (1.0, 1.0, 1.0))
        for stub in (
            "box",
            "camera",
            "chrome",
            "glow",
            "graphite",
            "light",
            "luminous",
            "matte",
            "paint",
            "steel",
        ):
            setattr(stage, stub, lambda *args, **kwargs: None)
        stage.__dict__.update(
            {
                "line": lambda pts, *args, **kwargs: ("line", pts.shape),
                "trace": lambda obj, pts: traced.append((obj, np.array(pts, dtype=float, copy=True))),
            }
        )

        with mock.patch.dict(sys.modules, {"stage": stage}):
            sys.modules.pop("diagrams", None)
            diagrams = importlib.import_module("diagrams")
            try:
                source = np.zeros((3, FRAMES, 48))
                source[:, :, 0] = 0.5
                source[:, :, 2] = 0.2
                source[:, :, 5] = 0.2
                animate = diagrams.layers(source)
                animate(0, 0)
            finally:
                sys.modules.pop("diagrams", None)

        self.assertGreaterEqual(len(traced), 4)
        core_pts = traced[0][1]
        halo_pts = traced[1][1]
        self.assertEqual(core_pts.ndim, 2)
        self.assertEqual(core_pts.shape[1], 3)
        self.assertEqual(halo_pts.shape, core_pts.shape)
        np.testing.assert_allclose(halo_pts - core_pts, np.broadcast_to([0.0, -0.045, 0.008], core_pts.shape))
