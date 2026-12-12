# SPDX-License-Identifier: AGPL-3.0-or-later
"""Print x/y/z against the existing four-bar backings. All step numbers start at zero."""

import json

import loops
import numpy as np
import soundfile as sf

PHASES = [270, 0, 180]
DELAYS = [0, 2, 1]
KICKS = [0, 10, 16, 23, 26, 32, 42, 45, 48, 58]
PITCHES = [31, 34, 27, 34, 39, 36, 29, 33, 31, 38]
ROLL = {"snare": ".........x..Xx.X", "ghost": "........o..o..x.", "hat": "........x.x.x.x."}
FILLS = [{**ROLL, "kick": "........X.xx.x.X"}, ROLL, {k: v[:14] + ".." for k, v in ROLL.items()}]


def drum_grid(fill):
    grid = loops.grid("b")
    for lane, pattern in fill.items():
        grid[lane][-8:] = [{".": 0, "o": 56, "x": 96, "X": 118}[v] for v in pattern[-8:]]
    return grid


def bass_notes(delay):
    return [
        ((at + delay) / 4, (end - at - delay - 0.5) / 4, [pitch])
        for at, end, pitch in zip(KICKS, KICKS[1:] + [64], PITCHES, strict=True)
    ]


def diagrams():
    hits = []
    for fill in FILLS:
        grid = drum_grid(fill)
        hits.append(
            ["".join("1" if v else "0" for v in grid[k][-8:]) for k in ("kick", "snare", "hat", "ghost")]
        )
    room = []
    for key in "xyz":
        samples, _ = sf.read(loops.WEB / "aperture/audio" / f"{key}.flac")
        steps = np.split(samples[-4 * loops.BEAT :], 16)
        room.append([round(10 * np.log10(np.mean(step**2))) for step in steps])
    return {"phases": PHASES, "delays": DELAYS, "hits": hits, "room": room}


def pole_field():
    reese = loops.play(
        "lineage",
        "13-velvet-analog-reese",
        loops.notes("bass", [(0, 20, [loops.G1])]),
        frames=20 * loops.BEAT,
        motion=0.0,
        filt1Hz=3600.0,
        subLevel=0.32,
    )
    # In a two-beat sine cycle, 90 degrees moves the rightmost point by an eighth note.
    return [
        loops.cycle(
            loops.play(
                "pole-field",
                "ocean-phase-halo",
                source=loops.peak(reese, 0.32),
                morphX=0.5,
                morphY=0.0,
                morphZ=0.0,
                mix=1.0,
                transform=0.0,
                spread=0.0,
                motion=1.0,
                routes=[{"source": "Mod 1", "dest": "morphX", "amount": 1.0}],
                mod1Mode="Sync",
                mod1Rate="1/2",
                mod1Phase=phase,
                mod1On=True,
                mod2On=False,
                mod3On=False,
                mod4On=False,
            )
        )
        for phase in PHASES
    ]


def tract_form():
    takes = []
    for delay in DELAYS:
        events = bass_notes(delay)
        takes.append(
            loops.play(
                "tract-form",
                "warm-analog-sub",
                loops.notes("bass", events),
                subWarmth=0.7,
                growlLevel=0.56,
                ampRelease=40.0,
                phaseReset=True,
            )
        )
    return takes


def cutline():
    takes = []
    for lanes in FILLS:
        scene = {"bars": 2, "lanes": loops.GRID, "fill": {"beats": 2, "lanes": lanes}}
        takes.append(
            loops.play(
                "cutline",
                "darkstep",
                bank={"scenes": [scene]},
                density=1.0,
                fillEvery="4 bars",
                voice3Level=-3.0,
                voice3Pitch=237.0,
                voice5Level=-7.0,
            )
        )
    return takes


def aperture():
    dry = loops.aperture()[0]
    return [loops.room(dry, mix, decay) for mix, decay in ((0.78, 4600), (0.32, 4600), (0.78, 500))]


def render():
    for slug, score in (
        ("tract-form", tract_form),
        ("cutline", cutline),
        ("pole-field", pole_field),
        ("aperture", aperture),
    ):
        folder = loops.WEB / slug / "audio"
        takes = score()
        if slug in ("tract-form", "cutline"):
            for x in takes:
                x[-144:] *= np.linspace(1, 0, 144)[:, None]
        else:
            for x in takes:
                x *= 10 ** ((-16 - loops.METER.integrated_loudness(x)) / 20)
        # Preserve the attacks across timing edits. Keep the effects matched for loudness.
        gain = min(
            0.82 / max(loops.true_peak(x) for x in takes),
            10 ** ((-16 - max(loops.METER.integrated_loudness(x) for x in takes)) / 20),
        )
        for key, x in zip("xyz", takes, strict=True):
            x *= gain
            sf.write(folder / f"{key}.flac", x, loops.RATE, subtype="PCM_16")
            print(f"{slug}/{key} {loops.METER.integrated_loudness(x):.2f} LUFS")


if __name__ == "__main__":
    render()
    path = loops.WEB.parents[1] / "lib/practice-charts.json"
    path.write_text(json.dumps(diagrams(), indent=2) + "\n")
