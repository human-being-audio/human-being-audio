# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Blind Corner. Bars, quarter beats and sixteenths all count from zero in the score."""

import json
import struct
from pathlib import Path

FILM = Path(__file__).resolve().parents[3]
OUT = FILM / "build/learn/track/music"
BEAT, RATE = 16800, 48000
BAR = BEAT * 4
PITCH = {"kick": 36, "snare": 38, "hat": 42, "open": 46, "ghost": 37}


def patch(item):
    return FILM.parent / "products" / item["product"] / "presets" / (item["preset"] + ".json")


def voice(product, preset, stem, **changes):
    return {"product": product, "preset": preset, "stem": stem, "changes": changes, "notes": [], "lanes": {}}


def drums(bar, tracks):
    n = bar % 8
    build = 24 <= bar < 32 or 80 <= bar < 88
    sparse = bar < 4 or 64 <= bar < 80 or bar >= 120
    flip = 48 <= bar < 56 or 88 <= bar < 96 or 104 <= bar < 108
    stop = {15: 12, 31: 9, 47: 14, 63: 10, 79: 13, 87: 6, 103: 13, 111: 12, 127: 4}.get(bar, 16)

    def hit(key, step, vel):
        if step < stop:
            t = bar * 4 + step / 4
            if step % 2 and tracks[key]["stem"] == "tops":
                t += 720 / BEAT
            tracks[key]["notes"].append([t, 0.10, PITCH[key], vel])

    if 64 <= bar < 72:
        if bar == 64:
            hit("kick", 0, 108)
        return
    if 72 <= bar < 80:
        hit("ghost", 8, 85)
    else:
        kicks = ((0, 10), (0, 7, 10), (0, 10), (0, 9), (0, 10), (0, 6, 10), (0, 10), (0, 7, 9))[n]
        if flip:
            kicks = ((0, 3, 10), (0, 6, 11), (0, 10), (0, 7, 10))[n % 4]
        if sparse or build:
            kicks = (0,) if bar % 2 == 0 else (0, 10)
        for s in kicks:
            hit("kick", s, 125 if s == 0 else 116 if s >= 9 else 89)
        for s in [8] if 16 <= bar < 20 or 104 <= bar < 108 else [4, 12]:
            hit("snare", s, 100 if sparse else 123 if s == 4 else 117)
    if build and n >= 3:
        for s in range(0, 16, 2 if n < 6 else 1):
            if s not in (4, 12):
                hit("snare", s, 32 + 8 * n + s)
    elif not sparse and n in (3, 7):
        for s in [14] if n == 3 else [10, 13, 14, 15]:
            hit("snare", s, 62 + (s % 4) * 12)
    openings = [2, 14] if n in (1, 5) else [6] if n != 7 else [2]
    for s, vel in enumerate([68, 37, 111, 58, 0, 58, 97, 51, 79, 56, 101, 42, 0, 63, 105, 64]):
        if not vel or (sparse and s % 4 != 2):
            continue
        if s % 2 and s % 8 == (1, 3, 7, 5)[n % 4]:
            continue
        if s in openings and not sparse:
            hit("open", s, vel - 8)
        else:
            hit("hat", s, vel + (bar * 7 + s * 3) % 9 - 4)
    if not sparse:
        for s in ((7, 9, 15), (3, 11), (5, 7, 13), (3, 9, 11, 15))[n % 4]:
            hit("ghost", s, 56 + (n * 5 + s * 13) % 43)


# Local sixteenth, gate in sixteenths, pitch offset. The octave answer never reaches the sub.
ROLL = [
    [(0, 6, 0), (7, 2, 0), (10, 3, 3), (14, 1, 2)],
    [(0, 3, 0), (5, 4, 0), (10, 5, -2)],
    [(0, 7, 0), (9, 2, 12), (12, 3, 7)],
    [(0, 3, 3), (4, 3, 2), (7, 2, 0), (10, 4, -2)],
    [(0, 5, 0), (6, 3, 0), (10, 3, 3), (13, 2, 2)],
    [(0, 4, 0), (6, 3, 7), (10, 5, 5)],
    [(0, 6, -4), (7, 2, -4), (10, 4, -2)],
    [(0, 3, 3), (3, 3, 2), (7, 3, 0), (11, 2, -1)],
]
CUT = [
    [(0, 2, 0), (3, 3, 12), (7, 2, 0), (10, 5, 0)],
    [(0, 3, -2), (6, 2, -2), (9, 2, 3), (11, 3, 2)],
    [(0, 2, 0), (3, 2, 12), (6, 2, 0), (9, 2, 12), (12, 3, 7)],
    [(0, 5, 5), (7, 2, 3), (10, 3, 2), (14, 1, -2)],
    [(0, 2, -4), (3, 3, 8), (7, 2, -4), (10, 4, -4)],
    [(0, 3, -2), (5, 3, -2), (9, 2, 10), (12, 3, 2)],
    [(0, 6, 0), (7, 3, 7), (10, 3, 12), (14, 1, 7)],
    [(0, 3, 5), (4, 2, 3), (7, 3, 2), (11, 2, -1)],
]


def bass(bar, tracks):
    n = bar % 8
    flip = 48 <= bar < 56 or 88 <= bar < 104
    if 32 <= bar < 64 or 88 <= bar < 112:
        pattern = (CUT if flip else ROLL)[n]
        root = pattern[0][2]
        lows = (
            [(0, 8, root), (10, 4, pattern[-1][2])]
            if n not in (1, 3, 7)
            else [(0, 4, root), (6, 3, pattern[1][2]), (10, 4, pattern[-1][2])]
        )
        if 104 <= bar < 108:
            pattern = pattern[:2]
            lows = [(0, 11, root)]
    elif 16 <= bar < 31 or 72 <= bar < 87:
        root = [0, 0, -4, -4, -2, -2, 0, -1][n]
        lows = [(0, 12 if n < 6 else 6, root)]
        pattern = [(10, 4, root)] if bar >= 24 and bar not in range(72, 80) else []
    elif 8 <= bar < 16 or 112 <= bar < 120:
        pattern = [(10, 4, 0)] if n in (1, 3, 5) else []
        lows = [(0, 6, 0)] if n % 2 == 0 else []
    else:
        return
    for name, riff in [("sub", lows), ("reese", pattern)]:
        for step, duration, interval in riff:
            end = min(step + duration, 9 if bar in (63, 111) else 16)
            if end <= step:
                continue
            if name == "sub":
                if interval >= 7:
                    interval -= 12
                if interval == -1 and n == 7:
                    interval = -5
            tracks[name]["notes"].append(
                [4 * bar + step / 4, (end - step - 0.22) / 4, 29 + interval, 119 if step == 0 else 108]
            )
    for lane, shape in [
        ("macro1", [0.22, 0.76, 0.09, 0.54, 0.05]),
        ("macro2", [0.05, 0.32, 0.95, 0.12, 0.6]),
    ]:
        contour = tracks["reese"]["lanes"].setdefault(lane, [])
        contour.extend(
            [4 * bar + t, v * (1 if flip else 0.67)]
            for t, v in zip([0, 0.6, 1.72, 2.6, 3.8], shape if n % 2 == 0 else shape[::-1], strict=True)
        )


CALLS = [
    [(1.5, 77, 0.35), (2.25, 72, 0.22), (3.25, 68, 0.49)],
    [(1, 67, 0.32), (1.75, 65, 0.55)],
    [(1.5, 77, 0.28), (2.25, 72, 0.22), (2.75, 68, 0.26), (3.5, 70, 0.35)],
    [(1, 67, 0.25), (1.75, 65, 0.72)],
    [(1.5, 77, 0.35), (2.25, 72, 0.22), (3.25, 68, 0.49)],
    [(0.75, 79, 0.26), (1.5, 75, 0.42), (2.25, 72, 0.49)],
    [(0, 68, 0.6), (1.5, 72, 0.34), (2.25, 75, 0.31), (3.25, 79, 0.28)],
    [(0.5, 77, 0.25), (1, 75, 0.25), (1.75, 76, 0.65)],
]
CHORDS = [(53, 60, 63, 68, 67), (49, 56, 60, 63, 65), (51, 58, 62, 65, 67), (53, 60, 63, 68, 67)]


def hook(bar, tracks, throws):
    n = bar % 8
    if 16 <= bar < 32 or 64 <= bar < 88 or bar in (8, 12, 40, 44, 56, 60, 96, 100, 104, 106, 108, 112, 116):
        chord = CHORDS[n // 2]
        if n == 7:
            chord = (48, 55, 58, 64, 67)
        if n % 2 == 0 or (n == 7 and bar not in (31, 87)):
            for pitch in chord:
                tracks["pad"]["notes"].append(
                    [
                        bar * 4,
                        6.2 if n < 6 and (16 <= bar < 32 or 64 <= bar < 88) else 2.35,
                        pitch,
                        90 if bar >= 16 else 66,
                    ]
                )
    if not 16 <= bar < 120 and bar not in (3, 7, 11, 15):
        return
    if bar in (31, 63, 87, 111) or ((48 <= bar < 56 or 88 <= bar < 96) and n in (0, 2, 4, 6)):
        return
    motif = CALLS[n]
    if bar < 16 or 112 <= bar or 24 <= bar < 31:
        motif = motif[:1]
    elif 40 <= bar < 48 or 56 <= bar < 64 or 96 <= bar < 104:
        motif = motif if n % 2 == 0 else motif[-1:]
    elif 64 <= bar < 72:
        motif = motif[-1:]
    register = -12 if bar < 16 or 48 <= bar < 56 or 64 <= bar < 72 or 104 <= bar < 108 else 0
    for i, (t, p, d) in enumerate(motif):
        at = bar * 4 + t
        tracks["keys"]["notes"].append([at, d, p + register, 113 if i == 0 else 101])
        if i == len(motif) - 1:
            throws.append(at)


def compose():
    tracks = {
        "kick": voice("kick-stencil", "01-neuro-core-52", "kick", tuneHz=49.0, lengthMs=124.0),
        "snare": voice("strike-body", "01 Neuro Crack 185Hz", "snare"),
        "hat": voice("strike-body", "22 Razor Neuro Hat", "tops"),
        "open": voice("strike-body", "51 Open Trash Hat", "tops"),
        "ghost": voice("strike-body", "35 Side Stick Click", "tops"),
        "sub": voice(
            "tract-form",
            "warm-analog-sub",
            "sub",
            growlLevel=0.0,
            ampRelease=48.0,
            phaseReset=True,
            subWarmth=0.42,
        ),
        "reese": voice(
            "subprint",
            "14-bristol-chest-roller",
            "reese",
            filt1Hz=490.0,
            filt1Res=0.43,
            drive=0.76,
            release=66.0,
            detune=28.0,
            width=0.94,
            subLevel=0.57,
        ),
        "keys": voice(
            "hba-2x9",
            "51-comb-resin-pluck",
            "keys",
            ampDecay=0.36,
            ampRelease=0.14,
            reverbMix=0.0,
            delayMix=0.0,
            noiseLevel=0.04,
        ),
        "pad": voice(
            "hba-2x9",
            "46-velvet-analog-pad",
            "keys",
            ampRelease=1.35,
            ampAttack=0.16,
            reverbMix=0.0,
            delayMix=0.0,
        ),
    }
    effects = {
        "sendust": voice("sendust", "spring-dub-chamber", "return", mix=1.0, feedback=0.52, spring=0.24),
        "lumenverb": voice("lumenverb", "breathing-vault", "fx", mix=1.0, decay=3250.0, lowCut=230.0),
        "peak-mantle": voice("peak-mantle", "master-streaming-glue", "master", inputGain=8.5, ceiling=-1.2),
    }
    throws = []
    for b in range(128):
        drums(b, tracks)
        bass(b, tracks)
        hook(b, tracks, throws)
    for tr in tracks.values():
        tr["notes"].sort()
    return {"bpm": 1200 / 7, "bars": 128, "tracks": tracks, "effects": effects, "throws": throws}


def vlq(n):
    if not 0 <= n < 2**28:
        raise ValueError(n)
    data = [n & 127]
    while n >= 128:
        n >>= 7
        data.insert(0, 128 | (n & 127))
    return bytes(data)


def midi(track):
    # One tick per sample preserves off-grid hats at the session tempo.
    name = track["preset"].encode("ascii")
    buf = bytearray(b"\0\xff\x03" + vlq(len(name)) + name)
    buf += b"\0\xff\x51\x03" + (350000).to_bytes(3, "big") + b"\0\xff\x58\x04\x04\x02\x18\x08"
    events = []
    for at, gate, note, vel in track["notes"]:
        events.extend([(round(at * BEAT), 144, note, vel), (round((at + gate) * BEAT), 128, note, 0)])
    prev = 0
    for t, status, n, v in sorted(events):
        buf += vlq(t - prev) + bytes([status, n, v])
        prev = t
    buf += vlq(128 * BAR - prev) + b"\xff\x2f\0"
    return struct.pack(">4sIHHH4sI", b"MThd", 6, 0, 1, BEAT, b"MTrk", len(buf)) + buf


def export(song):
    (OUT / "midi").mkdir(exist_ok=True, parents=True)
    for name, track in song["tracks"].items():
        (OUT / "midi" / f"{name}.mid").write_bytes(midi(track))
    (OUT / "score.json").write_text(json.dumps(song) + "\n")
