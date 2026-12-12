import unittest
from math import dist, isfinite

import motion


class Motion(unittest.TestCase):
    def test_framing_and_motion(self):
        for family in motion.FAMILIES:
            cameras = set()
            for frame in (0, 50, 84, 130, 167):
                eye, center, roll, focus = motion.camera(family, frame)
                self.assertGreater(dist(eye, center), 3)
                self.assertGreater(focus, 1)
                cameras.add(eye)
                for i in range(73):
                    pos, rotation, scale, glow = motion.form(family, frame, i)
                    self.assertTrue(all(map(isfinite, (*pos, *rotation, *scale, glow, roll))))
                    self.assertGreater(min(scale), 0)
                    self.assertTrue(0 <= glow <= 1)
            self.assertEqual(len(cameras), 5)
