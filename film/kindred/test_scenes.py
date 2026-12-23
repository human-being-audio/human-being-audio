"""The Live sets name the saved map that holds their sounds."""

import os
import tempfile
import unittest
from pathlib import Path

from scenes import holding

SOUNDS = {"aa" * 32, "bb" * 32}


class SavedMaps(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.maps = Path(folder.name)

    def save(self, name, digests, age, cache="Maps16-02"):
        catalog, revisions = self.maps / cache / "catalog", self.maps / cache / "revisions"
        for part in (catalog, revisions):
            part.mkdir(parents=True, exist_ok=True)
        (revisions / f"{name}-revision").write_bytes(b"\0".join(bytes.fromhex(d) for d in digests))
        file = catalog / f"{name}.map"
        file.write_bytes(f"{name}\0Drums\0{name}-revision\0".encode())
        os.utime(file, (1_000_000 - age, 1_000_000 - age))

    def test_a_map_without_the_sounds_is_passed_over(self):
        self.save("a-other", {"cc" * 32}, age=0)
        self.save("b-part", {"aa" * 32}, age=1)
        self.save("c-whole", SOUNDS | {"cc" * 32}, age=2)
        self.assertEqual(holding(SOUNDS, self.maps), "c-whole")

    def test_the_newest_of_two_that_have_them_is_used(self):
        self.save("a-old", SOUNDS, age=9, cache="Maps15-01")
        self.save("b-new", SOUNDS, age=1)
        self.assertEqual(holding(SOUNDS, self.maps), "b-new")

    def test_no_map_with_all_of_them_stops_the_sets(self):
        self.save("a-part", {"aa" * 32}, age=0)
        with self.assertRaisesRegex(SystemExit, "Map Live's One Shots folder"):
            holding(SOUNDS, self.maps)


if __name__ == "__main__":
    unittest.main()
