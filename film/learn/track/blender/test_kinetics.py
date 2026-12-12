# SPDX-License-Identifier: AGPL-3.0-or-later
import math
import unittest

from kinetics import FRAMES, arrangement_masks, current_bar, passage, point, step


class ScoreTest(unittest.TestCase):
    def test_sixteenths_round_to_camera_frames(self):
        self.assertEqual(FRAMES, 336)
        for bar in range(8):
            seen = [step(bar * 42 + frame) for frame in range(42)]
            self.assertEqual(set(seen), set(range(16)))
            self.assertEqual(seen[0], 0)
            self.assertEqual(seen[21], 8)
            self.assertEqual(seen[41], 15)

    def test_downbeat_is_at_noon(self):
        self.assertEqual(point(0, 2), (0, 2))
        self.assertAlmostEqual(point(4, 2)[0], 2)
        self.assertAlmostEqual(point(8, 2)[1], -2)
        self.assertAlmostEqual(point(12, 2)[0], -2)

    def test_arrangement_illuminates_bars_85_to_92(self):
        self.assertEqual({current_bar(i) for i in range(FRAMES)}, set(range(84, 92)))
        self.assertEqual(current_bar(168), 88)
        self.assertAlmostEqual(passage(0), 0)
        self.assertAlmostEqual(passage(335), 1)
        self.assertTrue(all(math.isfinite(passage(i)) for i in range(FRAMES)))

    def test_score_must_fit(self):
        self.assertRaises(
            ValueError,
            arrangement_masks,
            {"kick": {"stem": "kick", "notes": [[513, 0.1, 60, 110]]}},
        )


class TimingTest(unittest.TestCase):
    def test_milliseconds_remain_visible(self):
        from kinetics import drum_notes

        tracks = {
            "kit": {
                "stem": "tops",
                "notes": [[128.25 + 720 / 16800, 0.1, 60, 81], [160, 0.1, 60, 89]],
            }
        }
        bars = drum_notes(tracks)
        velocity, offset = bars[0][2][1]
        self.assertAlmostEqual(velocity, 81 / 127)
        self.assertAlmostEqual(offset, 0.015 / (0.35 / 4))
        self.assertEqual(sum(v > 0 for bar in bars for row in bar for v, _ in row), 1)

    def test_no_bass_during_rests(self):
        from kinetics import voice

        notes = [[128, 1, 31, 88]]
        self.assertEqual(voice(notes, 0)[1], 31)
        self.assertEqual(voice(notes, 21)[0], 0)

    def test_springs_release_and_hold_pitch(self):
        from kinetics import tension

        notes = [[128, 1, 31, 88], [130, 1, 43, 88]]
        vals = tension(notes)
        self.assertEqual(len(vals), 336)
        self.assertGreater(vals[12][0], 0)
        self.assertLess(vals[12][0], vals[9][0])
        self.assertEqual(vals[20][1], 31)
        self.assertLess(vals[21][1], 43)
        self.assertGreater(vals[21][1], 31)

    def test_echo_starts_only_on_throw(self):
        from kinetics import echoes

        notes = [[128, 0.4, 60, 100], [129, 0.2, 72, 100]]
        played = list(echoes(notes, [129]))
        self.assertEqual([n for n in played if n[3] == 1], [(130.125, 0.2, 72, 1)])
        self.assertEqual([n[0] for n in played if n[3] == 0], [128, 129])
        self.assertEqual(
            [n[0] for n in played if n[3] > 0], [130.125, 131.25, 132.375, 133.5]
        )

    def test_held_note_carries_through_bar(self):
        from kinetics import arrangement_masks

        tracks = {"sub": {"stem": "sub", "notes": [[2, 6, 31, 100]]}}
        levels = arrangement_masks(tracks)["sub"]
        self.assertEqual(len(levels), 128)
        self.assertGreater(levels[1], levels[0])
        self.assertEqual(levels[0], levels[1] * 0.5)
        self.assertEqual(levels[2], 0)

    def test_echo_does_not_include_previous_build_or_next_drop(self):
        from kinetics import echoes

        notes = [[127, 0.1, 60, 99], [160, 0.1, 60, 99]]
        self.assertEqual(list(echoes(notes, [127, 160])), [])

    def test_score_tempo_and_bar_count_are_explicit(self):
        from kinetics import check_clock

        check_clock({"bpm": 1200 / 7, "bars": 128})
        with self.assertRaisesRegex(ValueError, "tempo"):
            check_clock({"bpm": 170, "bars": 128})
        with self.assertRaisesRegex(ValueError, "bars"):
            check_clock({"bpm": 1200 / 7, "bars": 64})
