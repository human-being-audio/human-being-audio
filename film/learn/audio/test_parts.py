# SPDX-License-Identifier: AGPL-3.0-or-later
"""Decode each piano-roll download and compare it with the notes sent to the engines."""

import struct
import unittest
from io import BytesIO
from unittest.mock import patch

import loops
import practice


def delta(stream):
    value = 0
    for _ in range(4):
        b = stream.read(1)[0]
        value = (value << 7) | (b & 127)
        if b < 128:
            return value
    raise ValueError("Invalid MIDI delta")


class Parts(unittest.TestCase):
    def notes(self, slug):
        data = (loops.WEB / slug / "part.mid").read_bytes()
        self.assertEqual(
            struct.unpack(">4sIHHH4sI", data[:22]), (b"MThd", 6, 0, 1, 1000, b"MTrk", len(data) - 22)
        )
        stream = BytesIO(data[22:])
        tick, opened, events, meta = 0, {}, [], {}
        while True:
            tick += delta(stream)
            status, key = stream.read(2)
            if status == 255:
                meta[key] = stream.read(delta(stream))
                if key == 47:
                    break
                continue
            self.assertEqual(status & 15, 9 if slug == "cutline" else 0)
            velocity = stream.read(1)[0]
            if status >> 4 == 9:
                self.assertNotIn(key, opened)
                opened[key] = (tick, velocity)
            else:
                self.assertEqual(status >> 4, 8)
                start, v = opened.pop(key)
                self.assertGreater(tick, start)
                events.append((start, tick - start, key, v))
        self.assertEqual((tick, opened, stream.read()), (16000, {}, b""))
        self.assertEqual(int.from_bytes(meta[81], "big"), 350000)
        self.assertEqual(meta[88], bytes([4, 2, 24, 8]))
        self.assertTrue(meta[3])
        return sorted(events)

    def test_melodic_parts(self):
        with patch.object(loops, "play") as host:
            practice.tract_form()
        for slug, notes in [
            ("pole-field", loops.TIMING["pole-field"]),
            ("tract-form", host.call_args_list[0].args[2]),
            ("aperture", [row for row in loops.TIMING["aperture"] if row["lane"] == "keys"]),
        ]:
            self.assertEqual(
                self.notes(slug),
                sorted(
                    (round(n["beat"] * 1000), round(n["duration"] * 1000), p, 112)
                    for n in notes
                    for p in n["pitches"]
                ),
            )

    def test_cutline_y(self):
        with patch.object(loops, "play") as host:
            practice.cutline()
        fill = host.call_args_list[1].kwargs["bank"]["scenes"][0]["fill"]["lanes"]
        grid = loops.grid("b")
        for lane, pattern in fill.items():
            grid[lane][-8:] = [{".": 0, "o": 56, "x": 96, "X": 118}[s] for s in pattern[-8:]]
        gm = {"kick": 36, "snare": 38, "ghost": 37, "hat": 42}
        self.assertEqual(
            self.notes("cutline"),
            sorted((i * 250, 204, gm[lane], v) for lane, row in grid.items() for i, v in enumerate(row) if v),
        )


if __name__ == "__main__":
    unittest.main()
