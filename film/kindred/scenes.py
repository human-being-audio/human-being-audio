"""The Live sets the walkthrough is recorded from: scenes.py <map.json> <plug-in maps folder> <out folder>.

Every kit is written as Kindred saves one, by the digest of each sound's audio, so the sets open ready to play on any
machine whose Kindred has mapped Live's own one shots. 96 BPM makes a bar 2.5 s: 75 frames of the film."""

import json
import subprocess
import sys
from pathlib import Path

BPM, KEYS = 96, [36, 38, 39, 42, 46, 43, 37, 40, 41]
LABELS = ["Kick", "Snare", "Clap", "Closed hat", "Open hat", "Tom", "Other drum", "Other drum", "Other drum"]
KICK, SNARE, CLAP, HAT, OPEN, TOM, F1, F2, F3 = KEYS
SW = 0.045  # beats the off sixteenths lean back


def holding(digests, maps):
    """The id of the newest saved map that has every one of these sounds. A set that names another map opens with the
    pads it lacks silent."""
    for saved in sorted(maps.glob("Maps*/catalog/*.map"), key=lambda m: m.stat().st_mtime, reverse=True):
        head = saved.read_bytes()
        for revision in (saved.parents[1] / "revisions").iterdir():
            if revision.name.encode() in head:
                held = revision.read_bytes()
                if all(bytes.fromhex(d) in held for d in digests):
                    return saved.stem
    sys.exit(f"No map in {maps} has all {len(digests)} sounds. Map Live's One Shots folder in Kindred first.")


class Library:
    def __init__(self, map_json, maps):
        self.sounds = json.loads(Path(map_json).read_text())
        self.map_id = holding({s["digest"] for s in self.sounds}, Path(maps).expanduser())

    def sound(self, title):
        hits = [s for s in self.sounds if s["title"] == title]
        if len(hits) != 1:
            sys.exit(f"{title}: {len(hits)} sounds have that name")
        return hits[0]

    def session(self, pads, params=None, pin=None, patterns=None, extra=None, locked=()):
        empty = [[0] * 16 for _ in range(9)]
        kit = {
            "pads": [
                {"label": label, "sha256": self.sound(t)["digest"], "sound": t} if t else {"label": label}
                for label, t in zip(LABELS, pads, strict=True)
            ],
            "chain": "A",
            "patterns": patterns or {"A": empty, "B": empty},
        }
        for i in locked:
            kit["pads"][i]["locked"] = True
        browse = dict(
            folder="",
            mapId=self.map_id,
            filter="",
            focus=0,
            zoom=1.0,
            x=0.0,
            y=0.0,
            families=8191,
            starredOnly=0,
            sort=0,
        )
        browse["pin"] = self.sound(pin)["path"].split("One Shots/")[-1] if pin else ""
        return {
            "attrs": {"KindredKit": json.dumps(kit, separators=(",", ":")), **(extra or {})},
            "params": params or {},
            "children": {"KindredBrowse": browse},
        }


def swung(notes):
    """Sixteenths off the eighth-note grid lean back a little."""
    return [
        [round(t + (SW if round(t * 4) % 2 and abs(t * 4 - round(t * 4)) < 1e-6 else 0), 4), *rest]
        for t, *rest in notes
    ]


def beat():
    """Two bars of boom bap."""
    n = [
        [0, 0.25, KICK, 118],
        [1.75, 0.2, KICK, 74],
        [2.5, 0.25, KICK, 108],
        [4, 0.25, KICK, 118],
        [5.75, 0.2, KICK, 82],
        [6.25, 0.2, KICK, 70],
        [6.5, 0.25, KICK, 106],
    ]
    n += [[t, 0.25, SNARE, 112] for t in (1, 3, 5, 7)] + [[3.75, 0.1, SNARE, 34], [7.75, 0.1, SNARE, 44]]
    n += [[t, 0.2, CLAP, 62] for t in (3, 7)]
    n += [[i / 2, 0.15, HAT, 88 if i % 2 == 0 else 60] for i in range(16) if i != 15] + [
        [t, 0.1, HAT, 38] for t in (0.75, 2.75, 4.25, 6.75)
    ]
    n += [[7.5, 0.4, OPEN, 74], [3.25, 0.2, F1, 60], [5.25, 0.2, F2, 52], [6.75, 0.2, F3, 48]]
    return swung(sorted(n))


def keys(bars=4):
    """Dm7, Bbmaj7, Gm7, Am7 on pads 1 to 4 and their roots on pads 5 to 8."""
    n = []
    for b in range(bars):
        at, c = b * 4, b % 4
        chord, root = KEYS[c], KEYS[4 + c]
        n += [[at, 1.4, chord, 92], [at + 1.75, 2.1, chord, 70]]
        n += [[at, 1.3, root, 104], [at + 2.5, 0.7, root, 88], [at + 3.5, 0.4, root, 74]]
    return swung(sorted(n))


DRUMS = [
    "Kick Vinyl 45 1",
    "Snare Vinyl 01",
    "Clap 808 Reviv 2",
    "Hihat Foot West Coast Band",
    "Hihat Open Squall",
    "Tom DMX Hi 1",
    "Wood Block High",
    "Wood DECAP 3",
    "FX Drip 2",
]
DUSTY = (
    ["E-Piano LDre Dmin7", "E-Piano LDre BbMaj7", "E-Piano LDre Dmin7", "E-Piano LDre Dmin7"]
    + ["Bass Upright C1"] * 4
    + ["Vocal KUCKA Ooh Low"]
)


OOH = "Vocal KUCKA Ooh Low"  # 0.86 s, a steady C4
VOWEL = 0.15  # where in it the vowel is fullest
CLASSIC, GRANULAR, ADDITIVE, SPECTRAL = 0.0, 1.0, 2.0, 3.0
# Dm7, Bbmaj7, Gm7, Am7 sung by four frozen voices, as semitones from the sample's C: no voice moves more than two.
VOICES = [[2, 2, 2, 0], [5, 5, 5, 4], [9, 9, 7, 7], [12, 10, 10, 9]]


def speed(real):
    """Kindred's Speed as a host writes it: 100% is the middle of the travel."""
    return round((real / 4.0) ** 0.5, 5)


def tune(st):
    return round((st + 24) / 48, 5)


def pad_params(n, **fields):
    return {f"pad{n}{k}": float(v) for k, v in fields.items()}


def keys_params():
    p = {"matchHits": 0.0, "level": -6.0}
    for i in range(1, 9):
        p |= {f"pad{i}Mode": 1.0, f"pad{i}Release": 180.0, f"pad{i}Choke": 1.0 if i < 5 else 2.0, f"pad{i}Bus": 0.0}
    for i, st in {3: 5, 4: -5, 5: 2, 6: -2, 7: -5, 8: -3}.items():
        p[f"pad{i}Tune"] = float(st)
    for i in range(1, 5):
        p[f"pad{i}Level"] = -5.0
    for i in range(5, 9):
        p[f"pad{i}Level"] = -9.0
    p |= pad_params(9, Level=-9, Tune=2, Bus=0)
    return p


def clip(notes, beats, total, name, color):
    return dict(at=0, beats=total, loop=beats, looped=True, name=name, color=color, notes=notes)


def drums_track(lib, bars, **over):
    return dict(
        name="Kindred Drums",
        color=6,
        window=[330, 90],
        session=lib.session(DRUMS, {"level": -5.0}, pin="E-Perc Compact"),
        clips=[clip(beat(), 8, bars * 4, "Beat", 6)],
        height=102,
        **over,
    )


def kits_track(lib, bars):
    """The beat with the kick the search ended on, that kick and the snare locked for New kit to work around."""
    chosen = ["Kick KUCKA 2", *DRUMS[1:]]
    return drums_track(lib, bars) | dict(
        session=lib.session(chosen, {"level": -5.0}, pin="Kick KUCKA 2", locked=(0, 1))
    )


def keys_track(lib, bars, **over):
    return dict(
        name="Kindred Keys",
        color=20,
        window=[330, 90],
        session=lib.session(DUSTY, keys_params()),
        clips=[clip(keys(), 16, bars * 4, "Keys and bass", 20)],
        height=102,
        **over,
    )


def frozen(n, level=-6.0):
    """A pad holding one moment of the vocal: Spectral, stopped at the vowel."""
    return pad_params(
        n,
        Engine=SPECTRAL,
        Mode=1,
        Speed=0,
        Start=VOWEL,
        Attack=260,
        Release=900,
        Level=level,
        Blur=0.25,
        High=9000,
        Bus=0,
        Choke=0,
    )


def glides(chords, at=0, bars_each=1):
    """Each voice's Tune, moving to the next chord's note in a twentieth of a second."""
    out = {}
    for v, notes in enumerate(VOICES, 1):
        points = [[at, tune(notes[chords[0]])]]
        for i, c in enumerate(chords[1:], 1):
            t = at + i * 4 * bars_each
            points += [[t - 0.04, tune(notes[chords[i - 1]])], [t + 0.04, tune(notes[c])]]
        out[f"pad{v}Tune"] = points
    return out


def voice_track(lib):
    """One vocal under a second long, on seven pads, heard through each engine. Two bars' rest between them."""
    pads = [OOH] * 4 + [None] + [OOH] * 4
    p = {"matchHits": 0.0, "level": -6.0}
    for i in range(1, 5):
        p |= frozen(i, -8.0)
    p |= pad_params(
        6,
        Engine=ADDITIVE,
        Mode=2,
        Speed=0,
        Start=VOWEL,
        Loop=VOWEL,
        End=0.4,
        Attack=4,
        Release=700,
        Level=-3,
        Partials=256,
    )
    p |= pad_params(7, Engine=CLASSIC, Mode=0, Level=-2)
    p |= pad_params(8, Engine=SPECTRAL, Mode=1, Release=900, Level=-2)
    p |= pad_params(
        9,
        Engine=GRANULAR,
        Mode=2,
        Speed=0.15,
        Start=0.05,
        Loop=0.05,
        End=0.34,
        Attack=120,
        Release=900,
        Level=-1,
        Size=110,
        Density=4,
        Taps=7,
        Spacing=0.35,
        Jitter=0.45,
        Spread=1.0,
    )
    n = [[0, 2, F1, 100], [4, 2, F1, 100], [8, 3.5, F1, 100], [12, 3.9, F1, 100]]
    n += [[24, 3, F2, 100], [28, 3.5, F2, 100], [32, 22, F2, 100]]
    n += [[64, 31.5, k, 96] for k in KEYS[:4]]
    n += [[104, 14, F3, 100]] + [[128 + 2 * i, 1.9, TOM, 100] for i in range(8)]
    auto = {
        "pad7Speed": [[0, speed(1)], [7.9, speed(1)], [8, speed(0.5)], [11.9, speed(0.5)], [12, speed(0.25)]],
        "pad8Speed": [
            [0, speed(1)],
            [27.9, speed(1)],
            [28, speed(0.5)],
            [31.9, speed(0.5)],
            [31.95, speed(1)],
            [32.1, speed(1)],
            [32.45, 0],
        ],
        "pad6OddEven": [[0, 0.5], [132, 0.5], [136, 0], [140, 0.5]],
        "pad6Inharmonic": [[0, 0.5], [136, 0.5], [140, 0.85], [144, 0.85]],
        **glides([0, 1, 2, 3, 0, 1, 2, 3], at=64),
    }
    names = {
        "pad7Speed": "Flex 1 speed",
        "pad8Speed": "Flex 2 speed",
        "pad6OddEven": "Tom odd/even",
        "pad6Inharmonic": "Tom inharmonic",
        "pad1Tune": "Kick tune",
        "pad2Tune": "Snare tune",
        "pad3Tune": "Clap tune",
        "pad4Tune": "Closed hat tune",
    }
    params = [[k, names[k], v[0][1]] for k, v in auto.items()]
    return dict(
        name="Kindred Voice",
        color=13,
        window=[330, 90],
        session=lib.session(pads, p, pin=OOH),
        params=params,
        automation=auto,
        lanes=["pad8Speed"],
        laneHeight=90,
        clips=[dict(at=0, beats=144, name="One vocal", color=13, notes=n)],
        height=102,
    )


def shifted(notes, bar, beats=None):
    return [[t + bar * 4, *r] for t, *r in notes if beats is None or t < beats]


def loops(notes, length, first, last):
    """A phrase of `length` beats repeated from bar `first` up to bar `last`."""
    out, bar = [], first
    while bar < last:
        out += [[t + bar * 4, *r] for t, *r in notes if t + bar * 4 < last * 4]
        bar += length // 4
    return out


def song(lib):
    """Twenty-eight bars from one folder: the frozen choir, the keys, the beat, a tape stop, and all of it again."""
    choir_p = {"matchHits": 0.0, "level": -9.0}
    for i in range(1, 5):
        choir_p |= frozen(i, -7.0)
    chords = [b % 4 for b in range(24)] + [0]
    choir_n = [[0, 111, k, 92] for k in KEYS[:4]]
    choir_auto = {**glides(chords), "level": [[0, 0.55], [32, 0.55], [32.1, 0.42], [92, 0.42], [96, 0.55]]}
    choir_names = {
        "pad1Tune": "Kick tune",
        "pad2Tune": "Snare tune",
        "pad3Tune": "Clap tune",
        "pad4Tune": "Closed hat tune",
        "level": "Output",
    }

    k = keys()
    bass = {OPEN, TOM, F1, F2}
    chords_only = [x for x in k if x[2] not in bass]
    keys_n = loops(chords_only, 16, 4, 8) + loops(k, 16, 8, 24) + [[96, 8, KICK, 84], [96, 8, OPEN, 100]]
    chop = swung([[1.5, 0.5, F3, 84], [2.25, 0.4, F3, 66]])
    keys_n += loops(chop, 8, 17, 24)

    b = beat()
    hats = [x for x in b if x[2] in (HAT, F1, F2)]
    busier = sorted(
        b
        + swung([[t, 0.1, HAT, 46] for t in (1.25, 3.25, 5.25, 7.25)])
        + swung([[5.5, 0.3, OPEN, 58], [7.25, 0.2, TOM, 70]])
    )
    drums_n = loops(hats, 8, 6, 8) + loops(b, 8, 8, 16) + loops(busier, 8, 16, 24) + [[96, 0.3, KICK, 118]]
    stop = [[0, 0], [62, 0], [64, 1], [64.02, 0]]

    def slow(name, color, session, notes, extra=None, extra_names=None, **over):
        auto = {"macro2": stop, **(extra or {})}
        names = {"macro2": "Macro 2", **(extra_names or {})}
        return dict(
            name=name,
            color=color,
            window=[330, 90],
            session=session,
            params=[[a, names[a], v[0][1]] for a, v in auto.items()],
            automation=auto,
            clips=[dict(at=0, beats=112, name=name.replace("Kindred ", ""), color=color, notes=sorted(notes))],
            height=96,
            **over,
        )

    return [
        slow(
            "Kindred Drums",
            6,
            lib.session(DRUMS, {"level": -5.0}, pin="Kick Vinyl 45 1"),
            drums_n,
            lanes=["macro2"],
            laneHeight=60,
        ),
        slow("Kindred Keys", 20, lib.session(DUSTY, keys_params(), pin="E-Piano LDre Dmin7"), keys_n),
        dict(
            name="Kindred Choir",
            color=13,
            window=[330, 90],
            session=lib.session([OOH] * 4 + [None] * 5, choir_p, pin=OOH),
            params=[[a, choir_names[a], v[0][1]] for a, v in choir_auto.items()],
            automation=choir_auto,
            clips=[dict(at=0, beats=112, name="Choir", color=13, notes=choir_n)],
            height=96,
        ),
    ]


def midi_notes(file):
    """A one-track MIDI file's notes, as Kindred writes them: [beat, beats, key, velocity]."""
    data = Path(file).read_bytes()
    ppq, at, tick, held, out, status = int.from_bytes(data[12:14], "big"), 22, 0, {}, [], 0

    def number():
        nonlocal at
        n = 0
        while True:
            b = data[at]
            at += 1
            n = n << 7 | b & 0x7F
            if b < 0x80:
                return n

    while at < len(data):
        tick += number()
        if data[at] == 0xFF:
            at += 2
            size = number()
            at += size
            continue
        if data[at] & 0x80:
            status = data[at]
            at += 1
        key, vel = data[at], data[at + 1]
        at += 2
        if status >> 4 == 9 and vel:
            held[key] = (tick, vel)
        elif status >> 4 in (8, 9) and key in held:
            start, v = held.pop(key)
            out.append([start / ppq, (tick - start) / ppq, key, v])
    return sorted(out)


def taken(folder):
    """The two files a kit's MIDI and WAV chips gave, where dragging them would have put them."""
    kit = folder / "Electro Gate"
    return [
        dict(
            name="MIDI from Kindred",
            color=6,
            kindred=False,
            height=230,
            clips=[dict(at=0, beats=8, name="Electro Gate", color=6, notes=midi_notes(kit / "Electro Gate.mid"))],
        ),
        dict(
            name="WAV from Kindred",
            color=20,
            kindred=False,
            height=230,
            clips=[dict(at=0, file=str(folder / "Electro Gate beat.wav"), name="Electro Gate beat", color=20)],
        ),
    ]


def scenes(lib, work):
    bars = 32
    yield (
        "find",
        dict(bpm=BPM, bars=bars, loop=True, laneOffset=1, tracks=[drums_track(lib, bars), keys_track(lib, bars)]),
    )
    yield (
        "kits",
        dict(bpm=BPM, bars=bars, loop=True, laneOffset=1, tracks=[kits_track(lib, bars), keys_track(lib, bars)]),
    )
    yield "factory", dict(bpm=BPM, bars=bars, loop=True, laneOffset=1, tracks=[drums_track(lib, bars) | dict(clips=[])])
    if (work / "taken").exists():  # what the exports take left there
        yield "taken", dict(bpm=BPM, bars=2, loop=True, tracks=taken(work / "taken"))
    empty = dict(name="MIDI", color=6, kindred=False, clips=[clip(beat(), 8, bars * 4, "Beat", 6)], height=102)
    yield "voice", dict(bpm=BPM, bars=36, laneOffset=1, tracks=[voice_track(lib)])
    yield "song", dict(bpm=BPM, bars=28, laneOffset=1, tracks=song(lib))
    yield "start", dict(bpm=BPM, bars=bars, loop=True, laneOffset=1, tracks=[empty])


def main():
    lib, out = Library(sys.argv[1], sys.argv[2]), Path(sys.argv[3]).expanduser()
    out.mkdir(parents=True, exist_ok=True)
    for name, spec in scenes(lib, out.parent):
        spec_file = out / f"{name}.json"
        spec_file.write_text(json.dumps(spec))
        subprocess.run(
            [
                sys.executable,
                str(Path(__file__).with_name("live_set.py")),
                str(spec_file),
                str(out / "Kindred Film Project" / f"{name}.als"),
            ],
            check=True,
        )


if __name__ == "__main__":
    main()
