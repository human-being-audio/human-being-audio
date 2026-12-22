# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Print just the four accompaniments. All positions are zero-based quarter notes."""

import numpy as np
import soundfile as sf

import loops

# E-flat, C and F answer G in the chord and drum studies.
BASS = [
    (0.25, 1.20, 31),
    (1.75, 0.52, 38),
    (2.75, 0.42, 31),
    (3.5, 0.32, 29),
    (4.25, 1.52, 27),
    (6.0, 0.25, 34),
    (6.75, 0.70, 39),
    (8.25, 1.1, 36),
    (9.75, 0.41, 36),
    (10.75, 0.88, 29),
    (12.25, 1.25, 31),
]
KEYS = [
    (0.75, 0.2, [58, 62, 69]),
    (2.25, 0.24, [58, 62, 65]),
    (3.5, 0.2, [57, 60, 65]),
    (4.75, 0.4, [55, 62, 65]),
    (7.5, 0.2, [55, 58, 62]),
    (8.75, 0.25, [58, 62, 63]),
    (10.25, 0.2, [55, 58, 63]),
    (11.5, 0.2, [57, 60, 67]),
    (12.75, 0.35, [58, 62, 69]),
]


def drums(snare=True):
    lanes = {
        "kick": {"core": "X.........x.....X......x..X.....X.........x..o..X.........x....."},
        "hat": {"core": "..x...x...x...x...x...x.o.x...xo..x..ox...x...x...x...x...x...x."},
    }
    if snare:
        lanes["snare"] = {"core": "....X.......X..." * 4}
        lanes["ghost"] = {"core": ".......o.o.........o.......o.......o....x..............o...o.o.."}
    scene = {"bars": 4, "lanes": lanes}
    return loops.play("cutline", "darkstep", bank={"scenes": [scene]}, voice1Decay=164.0, voice5Level=-5.0)


def level(x, lufs):
    return x * 10 ** ((lufs - loops.METER.integrated_loudness(x)) / 20)


def render():
    bass = loops.play(
        "tract-form",
        "warm-analog-sub",
        loops.notes("bass", [(t, d, [n]) for t, d, n in BASS]),
        subWarmth=0.7,
        growlLevel=0.48,
        ampRelease=76.0,
        phaseReset=True,
    )
    keys = loops.play(
        "valence",
        "50-trance-pluck-arp",
        loops.notes("keys", KEYS),
        subLevel=0.0,
        ampRelease=0.14,
        ampDecay=0.32,
        delayMix=0.0,
        reverbMix=0.04,
    )
    kit = drums()
    parts = {
        "pole-field": level(kit, -20.0),
        "tract-form": level(kit, -23.0) + level(keys, -28.0),
        "cutline": level(bass, -22.5) + level(keys, -26.0),
        "lumenverb": level(bass, -25.0) + level(drums(snare=False), -25.5),
    }
    for slug, part in parts.items():
        # Expose the fill and the long reverb tail while the other two studies keep going.
        if slug in ("cutline", "lumenverb"):
            stop = 14 * loops.BEAT
            part[stop - 960 : stop] *= np.linspace(1, 0, 960)[:, None]
            part[stop:] = 0
        part[:32] *= np.linspace(0, 1, 32)[:, None]
        part[-240:] *= np.linspace(1, 0, 240)[:, None]
        if loops.true_peak(part) >= 1:
            raise ValueError(f"Lower the {slug} accompaniment gain")
        sf.write(loops.WEB / slug / "audio/backing.flac", part, loops.RATE, subtype="PCM_16")
        print(f"{slug}/backing  {loops.METER.integrated_loudness(part):.2f} LUFS")


if __name__ == "__main__":
    render()
