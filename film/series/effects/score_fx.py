# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Original four-bar calls, responses and arrangements for the eleven effects."""

import argparse
import json
import subprocess
import sys
from dataclasses import dataclass
from functools import lru_cache
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy import ndimage, signal

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from music.score import BAR, BEAT, METER, SR, dbfs, edge, eq, gain, peak, put

FILM = Path(__file__).resolve().parents[2]
BIN = FILM / "build/effects"

FOUR = BAR * 4
CUTS = {
    "lumenverb": [
        ("half-bar-inhale", {"shape": 0.97, "mix": 0.66, "balance": -0.82, "darkness": 0.32}),
        ("breathing-vault", {"mix": 0.60, "decay": 4800, "width": 1.7}),
        ("nonlinear-cathedral", {"mix": 0.56, "shimmer": 0.79, "decay": 5200}),
    ],
    "backplane": [
        ("13-drum-bus-snap-bench", {"macro2": 0.75, "macro5": 0.68}),
        ("07-reese-zplane-furnace", {"macro2": 0.58, "macro4": 0.48}),
        ("30-west-coast-fold-bench", {"macro2": 0.48, "macro4": 0.61}),
    ],
    "phase-weld": [
        ("07-zero-deg-kick-sub-lock", {"macro6": 0.68, "macro3": 0.35}),
        ("26-neuro-break-carve", {"force": -0.94, "macro8": 0.42}),
        ("06-chord-curtain-part", {"parting": 1.0, "partWidth": 1.78}),
    ],
    "resolvent": [
        ("tune-chord-snap", {"glide": 135.0, "reach": 1.9}),
        ("echo-chord-echo", {"root": "F", "notes": "Min9", "macro2": 0.25, "macro6": 0.65}),
        ("stack-strummed-glass", {"root": "F", "macro2": 0.65, "macro1": 0.6}),
    ],
    "orbit-tension": [
        ("02-phaser-ddl-neuro-split", {"morph": 0.75, "macro3": 0.34, "mix": 0.82}),
        ("04-cross-fb-acid-cavity", {"macro3": 0.55, "mix": 0.8}),
        ("35-slow-orbit-halo", {"macro3": 0.56, "macro4": 0.74, "mix": 0.81}),
    ],
    "peak-mantle": [
        ("bass-dispersive-weight", {"dispersion": 0.94}),
        ("drums-neuro-snap", {"ottDepth": 0.92, "inputGain": 3.0}),
        ("master-streaming-glue", {"inputGain": 6.0, "macro3": 0.22}),
    ],
    "diptych": [
        ("hot-ladder", {"macro1": 0.43, "macro2": 0.57}),
        ("twin-choir", {"macro1": 0.55, "macro2": 0.72}),
        ("halo-sides", {"macro2": 0.7, "macro5": 0.63}),
    ],
    "livecut-redux": [
        ("jungle-break-chopper", {"seed": 26.0, "macro2": 0.47}),
        ("glitch-warpcut-drill", {"seed": 53.0, "warpAccel": 0.78}),
        ("pad-rush-drop", {"rollBeats": 2.0, "macro4": 0.32}),
    ],
    "pole-field": [
        ("ocean-phase-halo", {"macro2": 0.56, "macro6": 0.64}),
        ("free-drift-choir", {"macro3": 0.57, "macro6": 0.78}),
        ("side-phase-halo", {"macro1": 0.45, "macro4": 0.65}),
    ],
    "prism-vein": [
        ("01-iridescent-nines", {"color": 0.69, "macro1": 0.36, "macro5": 0.36}),
        ("23-endless-cloud", {"color": 0.68, "macro1": 0.21}),
        ("12-talking-reese", {"color": 0.66, "macro1": 0.54, "macro2": 0.35}),
    ],
    "sendust": [
        ("Single rim echo", {"headBeats": "1/4", "head1Time": 700.0, "feedback": 0.0, "mix": 0.29}),
        ("Offbeat guitar", {"headBeats": "1/8.", "head1Time": 525.0, "feedback": 0.0, "mix": 0.29}),
        ("Backbeat throw", {"headBeats": "1/8", "head1Time": 350.0, "feedback": 0.24, "mix": 0.37, "sendThrow": True}),
    ],
}


def preset(product, name, **changes):
    patch = json.loads((FILM.parent / "products" / product / "presets" / (name + ".json")).read_text())
    params = patch.get("params", patch)
    if name == "glitch-warpcut-drill":
        params["repeatDecay"] = 0.68
    if changes.keys() - params.keys():
        raise KeyError((name, changes.keys() - params.keys()))
    params.update(changes)
    return patch


def play(product, name, midi=(), beats=16, src=None, key=None, chords=(), **changes):
    return bounce(product, preset(product, name, **changes), midi, beats, src, key, chords)


def bounce(product, patch, midi=(), beats=16, src=None, key=None, chords=(), *, beat_samples=BEAT, automation=()):
    events = []
    for at, length, pitch, vel in midi:
        events.extend([(round(at * BEAT), pitch, vel), (round((at + length) * BEAT), pitch, 0)])
    n = round(beats * BEAT)
    data = {
        "product": product,
        "preset": patch,
        "events": sorted(events),
        "frames": n,
        "chords": chords,
        "beatSamples": beat_samples,
        "automation": automation,
    }
    payload = (json.dumps(data) + "\n").encode()
    for pcm in (src, key):
        if pcm is not None:
            assert pcm.shape == (n, 2)
            payload += pcm.astype("f4").tobytes()
    exe = "music/perform" if src is None or product in ("lumenverb", "livecut-redux") else "insert"
    raw = subprocess.check_output([BIN / exe], input=payload)
    audio = np.frombuffer(raw, "f4").reshape(n, 2).astype(float)
    if not np.isfinite(audio).all() or abs(audio).max() < 1e-6:
        raise ValueError(f"Invalid bounce from {product}")
    return audio


def lufs(x):
    return METER.integrated_loudness(x)


def level(x, db):
    return x * gain(db - lufs(x))


def clip(x):
    return edge(x.copy(), start=32, end=850)


@lru_cache(None)
def shot(product, preset, hp, decay):
    x = play(product, preset, [(0, 0.24, 36, 0.98)], beats=2)
    env = np.exp(-np.maximum(0, np.arange(len(x)) / SR - 0.8 * decay) / decay)
    return peak(clip(eq(x, hp, "highpass") * env[:, None]), 0)


@dataclass(frozen=True)
class Song:
    root: int
    scale: tuple
    bass: str
    chords: str
    lead: str
    phrase: tuple
    kicks: tuple
    snare: str
    kick: str
    swing: float
    half: bool = False


SONGS = {
    "lumenverb": Song(
        31,
        (0, -4, 3, -2),
        "15-liquid-silk-drift",
        "43-saw-stack-cathedral",
        "49-glass-bell-wavetable",
        (
            (0, 14),
            (1.5, 10),
            (2.25, 7),
            (3.5, 5),
            (4.5, 7),
            (6, 10),
            (7.25, 14),
            (8, 17),
            (9.5, 14),
            (10.25, 10),
            (11.5, 7),
            (12.25, 12),
            (13.5, 10),
            (14.5, 5),
        ),
        ("0a", "06b", "0a", "079"),
        "03 Liquid Rim Snare",
        "07-liquid-velvet",
        0.026,
    ),
    "backplane": Song(
        29,
        (0, 0, 3, -2),
        "14-bristol-chest-roller",
        "52-wavepwm-brass-poly",
        "51-comb-resin-pluck",
        (
            (0, 0),
            (0.75, 7),
            (1.5, 10),
            (2.75, 7),
            (4.5, 3),
            (5.25, 0),
            (6.25, 7),
            (7, 10),
            (8, 14),
            (9.5, 10),
            (10.5, 3),
            (12, 5),
            (12.75, 3),
            (13.5, 0),
            (14.25, -2),
        ),
        ("069b", "03a", "06a", "058d"),
        "28 Roller Snap Snare",
        "05-roller-piston",
        0.018,
    ),
    "phase-weld": Song(
        32,
        (0, -2, -4, -2),
        "13-velvet-analog-reese",
        "46-velvet-analog-pad",
        "45-split-horizon-lead",
        (
            (0, 12),
            (1, 10),
            (2.5, 7),
            (4, 5),
            (5.75, 10),
            (6.5, 7),
            (7, 5),
            (8, 3),
            (9, 5),
            (10.5, 7),
            (12, 10),
            (13, 5),
            (14.5, 0),
        ),
        ("08b", "038", "07b", "05ad"),
        "04 Halftime Brick Snare",
        "03-chest-knock-58",
        0.043,
        True,
    ),
    "resolvent": Song(
        29,
        (0, 0, -4, 0),
        "19-midnight-glide-reese",
        "48-phaser-silk-strings",
        "53-sine-fold-keys",
        (
            (0, 12),
            (1.5, 10),
            (2, 7),
            (3, 3),
            (4, 0),
            (5.5, 2),
            (7, 3),
            (8, 7),
            (9.5, 3),
            (10, 7),
            (11, 12),
            (12, 14),
            (13.5, 12),
            (14.5, 10),
            (15, 7),
        ),
        ("0a", "06a", "0a", "03a"),
        "34 Wide Air Snare",
        "19-garage-thump",
        0.051,
    ),
    "orbit-tension": Song(
        30,
        (0, 5, 0, 3),
        "16-heavy-detune-wall",
        "43-saw-stack-cathedral",
        "44-sync-viper-lead",
        (
            (0, 7),
            (1, 3),
            (1.75, 0),
            (2.5, -2),
            (4, 5),
            (5, 8),
            (5.75, 5),
            (6.5, 0),
            (8, 7),
            (9, 3),
            (9.75, 0),
            (10.5, 7),
            (12, 10),
            (13.5, 14),
            (14.75, 10),
        ),
        ("039a", "06ac", "0a", "068b"),
        "29 Crunch Neuro Snare",
        "08-techstep-anvil",
        0.009,
    ),
    "peak-mantle": Song(
        34,
        (0, -2, 0, -4),
        "18-reese-stab-snap",
        "43-saw-stack-cathedral",
        "54-lofi-bit-organ",
        (
            (0.25, 3),
            (1.5, 7),
            (2.5, 3),
            (4, 5),
            (4.75, 3),
            (5.5, 0),
            (6.75, -2),
            (8, 3),
            (9, 7),
            (9.75, 10),
            (11, 7),
            (12, 3),
            (13.25, 0),
            (14, 3),
            (15, 7),
        ),
        ("06a", "0a", "067b", "0a"),
        "02 Steel Snap",
        "21-broken-beat-snap",
        0.012,
    ),
    "diptych": Song(
        28,
        (0, 3, 5, 7),
        "20-neuro-formant-crawler",
        "47-formant-choir-drift",
        "50-trance-pluck-arp",
        (
            (0, 7),
            (1.25, 10),
            (2.5, 3),
            (4, 10),
            (5.25, 14),
            (6.5, 7),
            (8, 12),
            (9.25, 15),
            (10.5, 8),
            (12, 14),
            (13, 10),
            (14, 7),
            (15, 5),
        ),
        ("048c", "048c", "048c", "048a"),
        "14 Warehouse Rim Clap",
        "22-warehouse-piston",
        0.019,
    ),
    "livecut-redux": Song(
        33,
        (0, 5, -4, -2),
        "21-comb-resin-roller",
        "43-saw-stack-cathedral",
        "44-sync-viper-lead",
        (
            (0, 0),
            (0.75, 7),
            (1.25, 3),
            (2.25, 10),
            (4, 12),
            (5.25, 5),
            (6.5, 8),
            (8.5, 7),
            (9.25, 3),
            (10.25, 0),
            (12, -2),
            (12.75, 5),
            (13.25, 0),
            (14.5, 10),
        ),
        ("03a", "06b", "0a", "035a"),
        "05 Studio Acoustic Brass",
        "02-scalpel-f1",
        0.028,
    ),
    "pole-field": Song(
        31,
        (0, 5, 3, -4),
        "13-velvet-analog-reese",
        "46-velvet-analog-pad",
        "53-sine-fold-keys",
        (
            (0, 10),
            (1, 12),
            (2.5, 7),
            (4, 8),
            (5, 12),
            (6.5, 5),
            (8, 7),
            (9, 10),
            (10.5, 3),
            (12, 3),
            (13, 7),
            (14.5, 0),
        ),
        ("0a", "03b", "0a", "06a"),
        "30 Soft Wire Snare",
        "23-berlin-sub-lock",
        0.037,
    ),
    "prism-vein": Song(
        29,
        (0, -4, 3, -2),
        "32-digital-soft-sync-velvet",
        "48-phaser-silk-strings",
        "51-comb-resin-pluck",
        (
            (0.5, 14),
            (1.5, 10),
            (2.5, 7),
            (4, 7),
            (5.5, 3),
            (6.75, 0),
            (8, 10),
            (9.5, 14),
            (10, 17),
            (11, 14),
            (12.5, 10),
            (13.5, 5),
            (14.5, 0),
        ),
        ("069", "0b", "069", "03b"),
        "38 Finger Snap",
        "17-ukg-skipper",
        0.055,
    ),
}


def rhythm(s):
    kick, snare, small, hats = np.zeros((4, FOUR, 2))
    dt = shot("kick-stencil", s.kick, 27, 0.069)
    sb = "strike-body"
    main = shot(sb, s.snare, 131, 0.051)
    clap = shot(sb, "36 Tight Stack Clap", 1200, 0.038)
    rim = shot(sb, "35 Side Stick Click", 310, 0.038)
    metal = shot(sb, "42 Tuned Plate Ping", 1150, 0.094)
    razor = shot(sb, "22 Razor Neuro Hat", 4600, 0.018)
    air = shot(sb, "51 Open Trash Hat", 3900, 0.051)
    sand = shot(sb, "52 Grain Shaker", 4700, 0.019)
    for bar, pattern in enumerate(s.kicks):
        at = bar * 4
        for i, char in enumerate(pattern):
            put(kick, at + int(char, 16) / 4, dt, -5 - min(i * 0.65, 1.5))
        for pos in (2,) if s.half else (1, 3):
            put(snare, at + pos, main, -5.6)
            put(snare, at + pos + 0.015, clap, -13, 0.15)
        for i in range(8):
            if i == 7 and bar == 3:
                continue
            t = at + i / 2
            put(hats, t, air if i == (5 if bar % 2 else 1) else razor, -15.5 - (i % 2 == 0) * 4, 0.26)
            if i % 3 != bar % 2:
                put(hats, t + 0.25 + s.swing, sand, -20.5 - (i % 2) * 3, -0.48)
        for i in (3, 7, 9, 14) if bar % 2 else (2, 6, 9, 13):
            put(small, at + i / 4 + s.swing, rim, -15 if i % 3 else -19, (-1) ** i * 0.34)
        put(small, at + (2.75 if bar % 2 else 0.5), metal, -16 if bar == 0 else -20, -0.28)
    for i, t in enumerate((14.75, 15.5, 15.75)):
        put(snare, t, main, -13 + i * 1.6, 0.31 * (i - 1))
    return tuple(clip(x) for x in (kick, snare, small, hats))


def voicings(s):
    forms = {
        0: (0, 3, 7, 10, 14),
        3: (0, 4, 7, 14),
        5: (0, 3, 7, 10),
        7: (0, 3, 7, 10),
        -4: (0, 4, 7, 11),
        -2: (0, 2, 7, 12),
    }
    return [[s.root + 24 + step + n for n in forms[step]] for step in s.scale]


def keys(name, notes, hold, cutoff):
    src = play(
        "hba-2x9",
        name,
        notes,
        delayMix=0.0,
        reverbMix=0.0,
        ampAttack=0.004,
        ampRelease=0.17 if hold else 0.09,
        ampSustain=0.74 if hold else 0.26,
        cutoff1=cutoff,
        ampDecay=0.54 if hold else 0.19,
    )
    return peak(clip(eq(eq(src, 151, "highpass"), 6400, "lowpass")), -6)


def instruments(s, chords):
    lead = keys(
        s.lead, [(t, 0.49, s.root + 24 + n, 0.88 - (i % 3) * 0.06) for i, (t, n) in enumerate(s.phrase)], False, 1060
    )
    bass_notes, stabs, held, fifths = [], [], [], []
    for i, (step, chord) in enumerate(zip(s.scale, chords, strict=True)):
        t = i * 4
        accents = ((0, 1.44, 0), (1.75, 0.64, 12), (2.5, 0.86, 0), (3.5, 0.33, 7))
        if s.half:
            accents = ((0, 2.38, 0), (2.75, 0.64, 7), (3.5, 0.35, 12))
        elif s.bass in ("13-velvet-analog-reese", "32-digital-soft-sync-velvet", "19-midnight-glide-reese"):
            accents = ((0, 3.73, 0),)
        elif s.bass == "20-neuro-formant-crawler":
            accents = ((0.42, 0.48, 0), (1.42, 0.47, 0), (2.42, 0.52, 12), (3.42, 0.48, 7))
        elif s.bass in ("21-comb-resin-roller", "18-reese-stab-snap"):
            accents = ((0, 0.51, 0), (0.75, 0.37, 0), (1.5, 0.81, 7), (2.5, 0.58, 0), (3.25, 0.58, 12))
        for pos, length, pitch in accents:
            bass_notes.append((t + pos, length, s.root + step + pitch, 0.91))
        for n in chord:
            held.append((t, 3.73, n, 0.8))
            stabs.append((t, 0.49, n, 0.87))
            stabs.append((t + (2.75 if i % 2 else 1.5), 0.25, n, 0.66))
        fifths.extend((t, 3.55, n, 0.87) for n in (chord[0], chord[0] + 7))
    bass = peak(clip(eq(play("subprint", s.bass, bass_notes), 29, "highpass")), -5)
    return (
        bass,
        lead,
        keys(s.chords, stabs, False, 1700),
        keys(s.chords, held, True, 2800),
        keys("43-saw-stack-cathedral", fifths, True, 2200),
    )


def master(mix):
    edge(mix, start=45, end=BAR)
    x = level(mix, -13.62)
    for _ in range(3):
        peak_grid = abs(signal.resample_poly(x, 4, 1, axis=0)).reshape(-1, 8).max(axis=1)
        peaks = ndimage.maximum_filter1d(peak_grid, size=325)
        mult = ndimage.uniform_filter1d(np.minimum(1, 0.794 / (peaks + 1e-9)), size=312)
        x *= mult[:, None]
        for start in (4, 12, 20):
            left = x[BAR * start : BAR * (start + 4)]
            right = x[BAR * (start + 4) : BAR * (start + 8)]
            diff = (lufs(right) - lufs(left)) / 2
            left *= gain(diff)
            right *= gain(-diff)
        x = level(x, -14.0)
    tp = dbfs(signal.resample_poly(x, 4, 1, axis=0))
    x *= gain(min(0, -1.7 - tp))
    print(f"{lufs(x):.2f} LUFS, {min(tp, -1.7):.2f} dBTP", flush=True)
    return x


def render(slug):
    if slug == "sendust":
        from dub import render_dub

        return render_dub()
    s = SONGS[slug]
    kick, snare, small, hats = rhythm(s)
    drums = kick + snare + small + hats
    chords = voicings(s)
    bass, lead, stabs, held, fifths = instruments(s, chords)
    snips = snare + small * 1.28
    mono = np.repeat(lead.mean(axis=1, keepdims=True), 2, axis=1)
    bed = level(drums, -20) + level(bass, -21)
    main = bed + level(stabs, -24) + level(lead, -26)
    sources = {
        "lumenverb": (snips, mono, stabs),
        "backplane": (drums, bass, stabs),
        "resolvent": (held, stabs, mono),
        "orbit-tension": (bass, fifths, stabs),
        "peak-mantle": (bass, drums, main),
        "diptych": (bass, fifths, held),
        "livecut-redux": (drums, drums, bed),
        "pole-field": (bass, held, fifths),
        "prism-vein": (bass, held, fifths),
    }
    c = []
    peers = (None,) * 3
    if slug == "phase-weld":
        sub = play(
            "tract-form", "05-black-satin", [(4 * i, 3.8, s.root + step, 0.93) for i, step in enumerate(s.scale)]
        )
        sources[slug] = (peak(clip(sub), -6), bass, held)
        peers = (kick, drums, mono)
    mix = np.zeros((BAR * 40, 2))
    for i, ((name, changes), dry, peer) in enumerate(zip(CUTS[slug], sources[slug], peers, strict=True)):
        wet = play(slug, name, src=dry, key=peer, chords=chords, **changes)
        wet = clip(wet)
        if peer is not None:
            dry = dry + level(peer, lufs(dry) - 3.0)
            wet = wet + level(peer, lufs(wet) - 3.0)
        c.append(level(wet, -23))
        for j, audio in enumerate((dry, wet)):
            put(mix, 16 + 32 * i + 16 * j, level(audio, -17.5))
    x, y, z = c
    scored = {
        "lumenverb": level(kick + hats, -19) + level(bass, -20) + x * 1.4 + y + z * 0.82,
        "backplane": x * 1.7 + y * 1.37 + z + level(lead, -26),
        "phase-weld": x + y * 1.3 + z,
        "resolvent": bed + x * 0.67 + y + z,
        "orbit-tension": level(drums, -19) + x * 1.35 + y * 0.66 + z + level(lead, -26),
        "peak-mantle": z,
        "diptych": level(drums, -19) + x * 1.45 + y * 0.64 + z * 0.89 + level(lead, -25),
        "livecut-redux": z + level(lead, -27),
        "pole-field": level(drums, -19) + x * 1.45 + y * 0.84 + z * 0.69 + level(lead, -25),
        "prism-vein": level(drums, -19) + x * 1.43 + y * 0.81 + z * 0.75 + level(lead, -26),
    }[slug]
    hook = scored.copy()
    hook[BAR:] *= np.linspace(0.98, 0.63, len(hook) - BAR)[:, None]
    edge(hook, end=BEAT)
    put(mix, 0, level(hook, -14.7))
    peak_mantle_voicing = None
    if slug == "peak-mantle":
        # Change the voicing under the same mastering chain after the A/B.
        reply = keys(
            "51-comb-resin-pluck",
            [
                (i * 4 + tick, 0.27, chord[tone] + 12, 0.8)
                for i, chord in enumerate(chords)
                for tick, tone in ((0, 1), (0.75, 0), (1.5, 2), (2.75, 1), (3.25, 0))
            ],
            False,
            950,
        )
        drop = x * 1.46 + y * 1.6 + level(held, -26) + level(reply, -25)
        name, changes = CUTS[slug][2]
        peak_mantle_voicing = (reply, name, changes)
        scored = clip(play(slug, name, src=drop, **changes))
    put(mix, 112, level(scored, -14.8))
    second = scored + level(hats, -29)
    if peak_mantle_voicing is not None:
        reply, name, changes = peak_mantle_voicing
        drop = y * 1.67 + x * 1.34 + level(stabs, -25) + level(lead, -24)
        put(drop, 0.75, level(reply, -28), pan=-0.44)
        put(drop, 1.5, level(reply, -32), pan=0.44)
        second = play(slug, name, src=drop, **changes)
    elif slug == "livecut-redux":
        second = np.vstack([x[: 2 * BAR], y[2 * BAR :]]) + level(bass, -23) + level(lead, -27)
    else:
        for i in range(3):
            put(second, 0.75 * (i + 1), level(lead, -31 - 3 * i), pan=0.6 * (-1) ** i)
    put(mix, 128, level(clip(second), -14.8))
    lift = eq(scored[:BEAT][::-1], 1400, "highpass")
    lift *= np.linspace(0, 1, BEAT)[:, None] ** 2
    put(mix, 111, peak(clip(lift), -15))
    cadence = np.zeros_like(scored)
    put(cadence, 0, edge(scored[: int(BEAT * 1.4)].copy(), end=BEAT))
    for i in range(7):
        put(cadence, 0.75 * (i + 1), eq(cadence[: int(0.7 * BEAT)], 370, "highpass"), -5 - 3 * i, 0.62 * (-1) ** i)
    tail = play("lumenverb", "breathing-vault", src=cadence, mix=0.62, decay=4900.0)
    put(mix, 144, level(tail, -20))
    return master(mix)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("slugs", nargs="*")
    for slug in parser.parse_args().slugs or CUTS:
        print(slug, flush=True)
        path = FILM / "public/sessions" / slug / "music.wav"
        path.parent.mkdir(parents=True, exist_ok=True)
        sf.write(path, render(slug), SR, subtype="PCM_24")
