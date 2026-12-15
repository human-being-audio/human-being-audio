# SPDX-License-Identifier: AGPL-3.0-or-later
"""One format-0 MIDI clip per lesson. Tick zero is the first kick."""

import struct

import loops
import practice

PPQ = 1000  # Exact sixteenths, 32nds and Cutline's default 0.204-beat drum gates.


def variable(value):
    if not 0 <= value < 1 << 28:
        raise ValueError(f"Invalid MIDI delta {value}")
    encoded = [value & 127]
    while value >= 128:
        value >>= 7
        encoded.append(128 | (value & 127))
    return bytes(reversed(encoded))


def write(slug, name, notes, channel=1):
    label = name.encode("ascii")
    track = bytearray(b"\x00\xff\x03" + variable(len(label)) + label)
    track += b"\x00\xff\x51\x03" + (350000).to_bytes(3, "big")
    track += b"\x00\xff\x58\x04\x04\x02\x18\x08"
    events = []
    for start, duration, pitch, velocity in notes:
        events.append((start, 0x90, pitch, velocity))
        events.append((start + duration, 0x80, pitch, 0))
    last = 0
    for tick, status, pitch, velocity in sorted(events):
        track += variable(tick - last) + bytes([status + channel - 1, pitch, velocity])
        last = tick
    track += variable(16 * PPQ - last) + b"\xff\x2f\x00"
    header = struct.pack(">4sIHHH4sI", b"MThd", 6, 0, 1, PPQ, b"MTrk", len(track))
    (loops.WEB / slug / "part.mid").write_bytes(header + track)


def melody(slug, lane):
    return [
        (round(event["beat"] * PPQ), round(event["duration"] * PPQ), pitch, 112)
        for event in loops.TIMING[slug]
        if event["lane"] == lane
        for pitch in event["pitches"]
    ]


def bass():
    return [
        (round(at * PPQ), round(duration * PPQ), pitch, 112)
        for at, duration, (pitch,) in practice.bass_notes(0)
    ]


def drums():
    grid = practice.drum_grid(practice.FILLS[1])
    # Cutline Live Rack / GM, cl/pattern.h. Ghost maps to the side stick.
    gm = {"kick": 36, "snare": 38, "ghost": 37, "hat": 42}
    return [
        (i * 250, 204, gm[lane], velocity)
        for lane, row in grid.items()
        for i, velocity in enumerate(row)
        if velocity
    ]


if __name__ == "__main__":
    write("pole-field", "Pole Field - Subprint G1", melody("pole-field", "bass"))
    write("tract-form", "Tract Form - X bass", bass())
    write("cutline", "Cutline - Y GM drum reference", drums(), channel=10)
    write("aperture", "Lumenverb - HBA-2X9 chords only", melody("aperture", "keys"))
