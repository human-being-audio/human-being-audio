"""The practice loop and full automation pass in Ableton Live 12."""

import argparse
import gzip
import math
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET

import soundfile as sf
from scipy.signal import resample_poly

from framing import SOURCE

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "phase-weld"))
from live_set import Set

HERE = Path(__file__).resolve().parent


class Session(Set):
    curve_count = 4

    def fit(self, track, d, root, names, automation=None):
        root.set("PrismVeinState", "2")
        root.set("chords", '[["F","Ab","C"],["Db","F","Ab","C"],["Ab","C","Eb"],["Eb","F","Bb"]]')
        child = ET.SubElement(root, "PrismVeinModCurves")
        for i in range(1, self.curve_count + 1):
            k = f"lane{i}Curve"
            child.set(k, root.attrib.pop(k))
        return super().fit(track, d, root, names, automation)


def steps(*pairs):
    out = []
    for pos, val in pairs:
        if out:
            out.append((pos * 16 - 0.02, out[-1][1]))
        out.append((pos * 16, val))
    return out


def ramp(*pairs):
    return [(i * 16, v) for i, v in pairs]


def decay(ms):
    return math.log(ms / 30) / math.log(400)


moves = {
    "color": ramp(
        (0, 0),
        (2, 0),
        (3, 0.62),
        (5, 0.62),
        (6, 0.88),
        (9, 0.88),
        (10, 0.63),
        (13, 0.63),
        (14, 0.82),
        (22, 0.82),
        (23, 0.9),
        (29, 0.9),
        (30, 0.83),
        (34, 0.83),
        (35, 0.98),
        (37, 0.98),
        (38, 0.48),
        (39, 0.48),
        (39.9, 0),
        (40, 0),
        (41, 0.64),
        (43, 0.64),
        (44, 0.82),
    ),
    "decay": [
        (b, decay(v))
        for b, v in ramp(
            (0, 1200),
            (5, 1200),
            (6, 160),
            (7, 160),
            (8, 3600),
            (9, 3600),
            (10, 850),
            (21, 850),
            (22, 1400),
            (24, 1400),
            (25, 460),
            (32, 460),
            (33, 2400),
            (38, 2400),
            (39, 950),
        )
    ],
    "progression": steps((0, 0), (10, 0.5), (14, 0.25), (16, 0.5)),
    "shield": ramp((0, 0.5), (16, 0.5), (17, 0), (18, 0), (19, 1), (20, 1), (21, 0.45)),
    "engine": steps((0, 0), (24, 1 / 3), (29, 2 / 3), (33, 1), (39, 0)),
    "drive": ramp((0, 0), (25, 0), (26, 0.87), (28, 0.87), (29, 0)),
    "series": steps((0, 0), (21, 2 / 3), (23, 0)),
    "spin": ramp((0, 0), (26, 0), (27, 0.95), (28, 0.95), (29, 0.12), (38, 0.12), (40, 0.35)),
    "carrier": steps((0, 1 / 3), (31, 2 / 3), (32, 1 / 3)),
    "freeze": steps((0, 0), (34.32, 1), (37.5, 0)),
    "shimmer": ramp((0, 0), (35, 0), (36, 0.94), (37, 0.94), (38, 0)),
}


def package(path):
    tree = ET.fromstring(gzip.decompress(path.read_bytes()))
    for tag, value in [("IsArmed", "false"), ("Annotation", ""), ("Path", "")]:
        for a in tree.iter(tag):
            a.set("Value", value)
    for ref in tree.iter("FileRef"):
        relative = ref.find("RelativePath")
        assert relative is not None and (path.parent / relative.attrib["Value"]).is_file()
    track = next(tree.iter("MidiTrack"))
    target = track.find("DeviceChain/MidiOutputRouting/Target")
    assert target is not None and target.get("Value") == "MidiOut/Track.200/DeviceIn.0.0"
    payload = ET.tostring(tree, encoding="utf-8", xml_declaration=True)
    assert b"/Users/" not in payload and b"Prism Vein" in payload
    path.write_bytes(gzip.compress(payload))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    root = parser.parse_args().output.resolve()
    root.mkdir(parents=True)
    x, sr = sf.read(SOURCE / "Funky break.wav")
    x = resample_poly(x, 8, 7, axis=0)
    assert len(x) == 307200
    sf.write(root / "Pocket.wav", x * 0.72, sr, subtype="PCM_24")
    for name, total in [("Prism Vein", 45), ("Play the break", 4)]:
        live = Session(150, 16 * total, root).start(name)
        labels = {
            0: "Dry",
            2: "Colour",
            5: "Decay",
            10: "Four chords",
            14: "Twice as fast",
            16: "Shield",
            21: "Bells",
            24: "Comb",
            26: "Spin",
            29: "Vocoder",
            33: "Freeze",
            39: "Return",
        }
        clips = [
            (16 * i, root / "Pocket.wav", labels.get(i, "Pocket") if total > 4 else "Pocket", 16, 0)
            for i in range(total)
        ]
        track = live.track("Break", 14, clips, 0.78, 150)
        state = dict(
            chordSource=2, color=0 if total > 4 else 0.64, grit=0, airDb=0, progression=0 if total > 4 else 2, mod1On=0
        )
        live.plug_in("prism-vein", track, "27-init", state, moves if total > 4 else None, window=(580, 170))
        notes = []
        for i in [*range(11, 14), 22, 23, 28, 30, 31, 32, 34, 35, 36, 37, 41, 42, 43, 44] if total > 4 else [1, 2, 3]:
            for j, keys in enumerate([[53, 60, 68], [53, 60, 67], [49, 56, 65], [51, 58, 65]]):
                if j == 3 and i in (12, 2):
                    continue
                notes += [(i * 16 + j * 4, 3.99, k) for k in keys]
        live.notes("Chords", 23, notes, 16 * total, "Play the break", "Break", 145)
        package(live.save())

    with zipfile.ZipFile(root / "Prism Vein - Live 12.zip", "x", compression=zipfile.ZIP_DEFLATED) as pack:
        for folder in sorted(root.glob("* Project")):
            for path in [
                folder / "Ableton Project Info",
                *folder.glob("*.als"),
                folder / "Samples/Imported/Pocket.wav",
            ]:
                pack.write(path, path.relative_to(root))
        pack.write(HERE / "Play the break.txt", "Play the break.txt")


if __name__ == "__main__":
    main()
