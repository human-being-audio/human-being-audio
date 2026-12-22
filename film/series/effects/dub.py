# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""One drop in D minor. The series beat is an eighth note here."""

import json

import numpy as np
import soundfile as sf

from score_fx import BEAT, CUTS, FILM, SR, bounce, edge, eq, level, master, peak, play, preset, put, shot
from upstroke import guitar

STEMS = FILM / "build/dub"
TWO_BARS = 16 * BEAT


def tape(i, dry, throws=(), compare=False):
    name, settings = CUTS["sendust"][i]
    patch = preset(
        "sendust",
        "quarter-note-dub-send",
        routing="Single",
        head1Level=1.0,
        head2Level=0.0,
        head3Level=0.0,
        head4Level=0.0,
        crossFeed=0.0,
        motion=0.0,
        wear=0.0,
        wow=0.055,
        flutter=0.02,
        drive=0.33,
        width=0.38,
        duck=0.0,
        gapLoss=0.43,
        tilt=-1.8,
        dubHpf=135.0,
        dubCutoff=3300.0,
        dubRes=0.13,
        **settings,
    )
    patch.update(name=name, modMatrix=[])
    events = []
    if compare:
        events.append([len(dry), "mix", settings["mix"]])
        patch["params"]["mix"] = 0.0
        dry = np.tile(dry, (2, 1))
    for at in throws:
        sample = round(at * BEAT / 64) * 64
        events.extend([[sample - 960, "dubThrow", 1.0], [sample + 12480, "dubThrow", 0.0]])
    if compare:
        take = i + 1
        (STEMS / f"{take}.json").write_text(json.dumps(patch, indent=2))
        (STEMS / f"{take}-auto.json").write_text(json.dumps(events))
        sf.write(STEMS / f"{take}.wav", dry, SR, subtype="FLOAT")
    return bounce("sendust", patch, beats=len(dry) // BEAT, src=dry, beat_samples=2 * BEAT, automation=events)


def kit():
    rim = shot("strike-body", "35 Side Stick Click", 215, 0.073)
    wire = shot("strike-body", "30 Soft Wire Snare", 124, 0.080)
    return [peak(np.tanh(eq(x, 7600, "lowpass") * 1.8), -5) for x in (rim, wire)]


def comparisons(rim, wire, chords):
    stick, guitar_part, snare = np.zeros((3, TWO_BARS, 2))
    for t, db in [(1, 0), (4.03, -2), (9, -0.4), (11.56, -7), (13.04, -1)]:
        put(stick, t, rim, db)
    for t, stroke, db in [
        (1, "dm1", 0),
        (3.04, "dm2", -1.2),
        (5, "dm3", 0),
        (9, "c3", -0.4),
        (11.05, "c4", -1),
        (13, "c1", -0.5),
    ]:
        put(guitar_part, t, chords[stroke], db)
    for t, db in [(1, -5), (3.49, -13), (4.02, 0), (9, -6), (11.03, -9), (12.02, -0.4)]:
        put(snare, t, wire, db)
    for i, src in enumerate((stick, guitar_part, snare)):
        perf = tape(i, src, (20, 28) if i == 2 else (), compare=True)
        sf.write(STEMS / f"{i + 1}-output.wav", perf, SR, subtype="FLOAT")
        for half in np.split(perf, 2):
            yield level(half, -17.5)


def groove(rim, chords, guitar_echo, snare_throw):
    kick = shot("kick-stencil", "07-liquid-velvet", 30, 0.099)
    hat = shot("strike-body", "50 Tight Closed Hat", 4700, 0.024)
    shake = shot("strike-body", "52 Grain Shaker", 5200, 0.033)
    drum, skank, snare = np.zeros((3, 32 * BEAT, 2))
    # Reprise the exposed takes on separate bars. Leave the replies their own offbeats.
    put(skank, 0, edge(guitar_echo[: 3 * BEAT].copy(), end=480), -2, 0.21)
    put(snare, 8, snare_throw, -2)
    for bar, chord in enumerate(("dm", "c", "dm", "c")):
        t = 8 * bar
        put(drum, t + 4, kick)
        if bar in (0, 3):
            put(snare, t + 4.02, rim)
        for i, db in enumerate((-7, -3, -6, -1, -9, -2, -5, -1)):
            if (bar == 3 and i == 7) or (bar in (1, 2) and i == 5):
                continue
            put(drum, t + i + 0.028 * (i % 2), hat, db - 14, 0.23)
            if i in (1, 3, 5) and not (bar in (1, 2) and i == 3):
                put(drum, t + i + 0.54, shake, -23, -0.34)
        for i, db in enumerate((0, -2, -0.7, -2.6)):
            if (bar, i) in ((0, 0), (1, 2), (2, 2), (3, 3)):
                continue
            put(skank, t + 1.03 + i * 2, chords[chord + str((i + bar) % 4 + 1)], db, 0.21)
    notes = [
        (0, 2.72, 38),
        (3.07, 0.54, 33),
        (5, 1.28, 38),
        (6.52, 0.49, 41),
        (7.04, 0.55, 38),
        (8, 2.59, 36),
        (11, 0.58, 31),
        (13.58, 0.88, 36),
        (15, 0.64, 33),
        (16, 2.43, 38),
        (18.57, 0.51, 41),
        (19.1, 0.57, 45),
        (21.58, 0.82, 38),
        (23, 0.62, 33),
        (24, 2.6, 36),
        (27, 0.57, 31),
        (29.03, 0.76, 36),
        (30.1, 0.48, 40),
        (32, 2.45, 38),
    ]
    bass = play(
        "subprint",
        "23-speaker-safe-warm-sub",
        [(a, b, p, 0.87) for a, b, p in notes],
        beats=36,
        attack=7.0,
        decay=280.0,
        sustain=0.61,
        release=104.0,
        filt1Hz=315.0,
    )
    bass = eq(eq(bass, 31, "highpass"), 630, "lowpass")
    band = np.zeros_like(bass)
    for part, db, name in [(drum, -23, "kit"), (snare, -22, "backbeat"), (skank, -23, "guitar"), (bass, -20.5, "bass")]:
        stem = level(part, db)
        sf.write(STEMS / (name + ".wav"), stem, SR, subtype="FLOAT")
        put(band, 0, stem)
    put(band, 32, kick, -9)
    put(band, 32, chords["dm3"], -6)
    return edge(level(band, -15), end=BEAT)


def render_dub():
    STEMS.mkdir(exist_ok=True, parents=True)
    rim, wire = kit()
    chords = guitar()
    mix = np.zeros((160 * BEAT, 2))
    parts = list(comparisons(rim, wire, chords))
    for i, part in enumerate(parts):
        put(mix, 16 * (i + 1), part)
    band = groove(rim, chords, parts[3], parts[5])
    put(mix, 0, edge(band[:TWO_BARS].copy(), end=BEAT))
    put(mix, 112, band)
    return master(mix)
