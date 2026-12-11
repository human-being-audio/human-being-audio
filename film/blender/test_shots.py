import math
import unittest

from shots import CLIPS, FRAMES, RIBS, camera, rib


class MotionTest(unittest.TestCase):
    def test_composition(self):
        self.assertEqual(CLIPS, ("hook", "rise", "drop", "tunnel"))
        self.assertEqual(FRAMES, {"hook": 168, "rise": 168, "drop": 168, "tunnel": 84})
        for clip in CLIPS:
            viewpoints = {camera(clip, i)[0] for i in range(FRAMES[clip])}
            self.assertEqual(
                len(viewpoints), FRAMES[clip], "The camera should move in every frame"
            )
            for i in range(FRAMES[clip]):
                pos, target, _roll, focus, aperture = camera(clip, i)
                self.assertGreater(math.dist(pos, target), 1.0)
                self.assertGreater(min(aperture, focus), 0.0)

    def test_ribs(self):
        for clip in CLIPS:
            for i in range(FRAMES[clip]):
                last = -1000
                for index in range(RIBS):
                    x, _y, _z, radius, energy = rib(clip, i, index)
                    self.assertGreater(
                        x - last, 0.093, "Increase spacing to clear the metal faces"
                    )
                    self.assertGreater(radius, 0.2)
                    self.assertTrue(0 <= energy <= 1)
                    last = x
