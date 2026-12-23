"""Times the film from its narration and writes the cut the Remotion composition plays.

python3 edit.py <work folder> : reads takes/ and voice.json there, writes cut.json beside this file.
Places on screen are Live's own points, 1920 x 1080, so a camera or a cover is read straight off a screenshot.
"""

import csv
import json
import subprocess
import sys
from itertools import pairwise
from pathlib import Path

here = Path(__file__).resolve().parent
SCRIPT = dict(json.loads((here / "script.json").read_text())["cues"])
GLIDE = 0.42
BAR = 2.5  # 96 BPM. A jump between two shots of one take is a whole number of these, so the beat never stumbles.
# The later takes were driven through Live's accessibility tree, which moves no pointer: where and when each press landed.
PRESSES = dict(
    find=[
        (11.5, 1098, 465),
        (19.4, 800, 768),
        (20.9, 1400, 749),
        (30.3, 455, 736),
        (32.7, 800, 793),
        (34.2, 1400, 749),
        (42.35, 496, 736),
        (44.6, 800, 721),
        (46.1, 1400, 749),
        (54.3, 531, 736),
        (57.85, 409, 736),
        (59.7, 800, 625),
        (61.25, 1400, 749),
    ],
    kits=[(15.33, 1520, 229), (25.33, 1520, 229), (35.3, 1520, 229), (45.36, 1520, 229)],
    factory=[(11.2, 1088, 137), (21.2, 1088, 137), (31.17, 1088, 137), (41.24, 1088, 137), (51.2, 1088, 137)],
    out=[(7.35, 1385, 535), (12.35, 1497, 535), (18.35, 1415, 228)],
    voice=[(13.5, 1369, 462), (13.84, 518, 607), (37.84, 1255, 290), (63.57, 1485, 462), (77.94, 1485, 375)],
)
PLACES = (10, 531, 196, 174, "#2e2e2e")  # the folders the recording machine keeps in Live's browser
CHOOSER = ((686, 306, 711, 159.6, "blur"), (686, 485.6, 711, 78, "blur"))  # and those beside the one that is mapped
CHOOSING = (3.66, 13.87)  # when the map take has the folder window up
RECORDING = (
    338,
    90.4,
    53,
    18.4,
    "#333333",
)  # the menu-bar recorder's badge, which macOS draws on the window's title bar
FULL = (0, 0, 1920)


class Voice:
    """Each cue's length in seconds: the real read's once there is one, else an estimate from its letters."""

    def __init__(self, work):
        read = work / "voice.json"
        self.real = json.loads(read.read_text()) if read.exists() else {}

    def seconds(self, cue):
        return self.real[cue] if cue in self.real else 0.35 + len(SCRIPT[cue]) / 15.2


class Pointer:
    """A take's pointer. It was moved by jumps, so each is drawn as a glide that lands when the real one did."""

    def __init__(self, take):
        if take.stem in PRESSES:
            self.presses = [(*p, 0) for p in PRESSES[take.stem]]
            first = self.presses[0]
            self.moves = [(0, first[1] - 150, first[2] + 170)] + [(t - 0.16, x, y) for t, x, y, _ in self.presses]
            return
        log = dict(
            w.split(" ") for w in take.with_suffix(".log").read_text().splitlines() if w.startswith("FIRST_VIDEO")
        )
        zero = float(log["FIRST_VIDEO_PTS"])
        rows = [[float(v) for v in r] for r in csv.reader(take.with_suffix(".csv").open()) if len(r) >= 4]
        self.moves, self.presses = [], []
        last, count = None, None
        for r in rows:
            t, place = round(r[0] - zero, 3), (r[1], r[2])
            if place != last:
                self.moves.append((t, *place))
            pressed = r[4:6] if len(r) >= 6 else [float(r[3] == 1), float(r[3] == 2)]
            if count and any(a > b for a, b in zip(pressed, count, strict=True)):
                self.presses.append((t, *place, int(pressed[1] > count[1])))
            last, count = place, pressed

    def between(self, a, b):
        keys = []
        for i, (t, x, y) in enumerate(self.moves):
            if t > b + 1:
                break
            if i:
                was = self.moves[i - 1]
                start = max(was[0], t - GLIDE)
                keys.append((start, was[1], was[2]))
            keys.append((t, x, y))
        inside = [k for k in keys if a - 1.5 <= k[0]] or keys[-1:]
        return (
            [[round(t - a, 3), x, y] for t, x, y in inside],
            [[round(t - a, 3), x, y, right] for t, x, y, right in self.presses if a <= t <= b],
        )


class Cut:
    def __init__(self, work):
        self.work, self.voice = work, Voice(work)
        self.now, self.four, self.sort, self.shots, self.lines, self.labels, self.beds = 0.0, 0.0, 0.0, [], [], [], []

    def bed(self, clip, start, seconds, db, fades=(0.01, 0.01), at=0.0):
        """Sound under more than one shot, from `at` seconds into the next one."""
        self.beds.append(dict(clip=clip, start=start, seconds=seconds, sound=[db, *fades], at=round(self.now + at, 3)))

    def shot(
        self,
        clip,
        start=0.0,
        length=None,
        say=(),
        lead=0.3,
        gap=0.45,
        tail=0.5,
        cam=(),
        sound=None,
        cover=(),
        rate=1.0,
        even=False,
    ):
        """One continuous picture. `say` names cues in order; a number among them is a longer pause before the next,
        and a (cue, second of the take) starts there, or as soon as the line before it is over."""
        t, first = lead, True
        for cue in say:
            if isinstance(cue, tuple):
                cue, want = cue[0], (cue[1] - start) / rate
                if not first and t + 0.2 > want:
                    print(f"  {cue} waits {t + 0.2 - want:.1f} s for the line before it")
                t, first = want if first else max(want, t + 0.2), True
            if isinstance(cue, (int, float)):
                t += cue
                continue
            t += 0 if first else gap
            first = False
            seconds = self.voice.seconds(cue)
            self.lines.append(dict(cue=cue, at=round(self.now + t, 3), seconds=round(seconds, 3), text=SCRIPT[cue]))
            t += seconds
        length = max(length or 0, t + tail if say else 0)
        keys = [[k[0], *k[1]] for k in cam] or [[0, *FULL]]
        if clip in ("find", "kits", "factory", "out", "voice", "song"):
            cover = [*cover, (0, length, *RECORDING)]
        elif clip == "map":
            if start < CHOOSING[1] and start + length * rate > CHOOSING[0] and not cover:
                sys.exit(
                    f"The map shot from {start} s shows the folder window. Cover it, or start after {CHOOSING[1]} s."
                )
            cover = [*cover, (0, length, *PLACES)]
        elif clip == "add":
            # Kindred's window opens over the folders: from then on, cover only what is left of it.
            opens, (x, y, _, h, colour) = 10.72 - start, PLACES
            cover = [*cover, (0, opens, *PLACES), (opens, length, x, y, 54 - x, h, colour)]
        shot = dict(
            clip=clip,
            at=round(self.now, 3),
            seconds=round(length, 3),
            start=start,
            rate=rate,
            cam=keys,
            even=even,
            sound=sound,
            cover=[list(c) for c in cover],
        )
        take = self.work / "takes" / (clip + ".mov")
        if clip in PRESSES or take.with_suffix(".csv").exists():
            shot["pointer"], shot["presses"] = Pointer(take).between(start, start + length * rate)
        self.shots.append(shot)
        self.now += length
        return shot

    def label(self, title, seconds=4.2, after=0.5):
        self.labels.append(dict(title=title, at=round(self.now + after, 3), seconds=seconds))

    def save(self):
        for clip in sorted({s["clip"] for s in self.shots}):
            file = here.parent / f"public/kindred/{clip}.mp4"
            probe = ["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", file]
            seconds = float(subprocess.run(probe, check=True, capture_output=True, text=True).stdout)
            for s in self.shots:
                if s["clip"] == clip and (over := s["start"] + s["seconds"] * s["rate"] - seconds) > 0.01:
                    sys.exit(f"The {clip} shot at {s['at']:.1f} s runs {over:.1f} s past its take. Shorten it.")
        (here / "cut.json").write_text(
            json.dumps(
                dict(
                    seconds=round(self.now, 3),
                    four=self.four,
                    sort=self.sort,
                    shots=self.shots,
                    lines=self.lines,
                    labels=self.labels,
                    beds=self.beds,
                ),
                indent=1,
            )
            + "\n"
        )
        estimated = [x["cue"] for x in self.lines if x["cue"] not in self.voice.real]
        for a, b in pairwise(self.lines):
            if a["at"] + a["seconds"] > b["at"]:
                sys.exit(f"{a['cue']} runs into {b['cue']}")
        print(
            f"{self.now:.1f} s, {len(self.shots)} shots, {len(self.lines)} lines, {len(estimated)} with estimated lengths"
        )


def film(cut):
    browser, device = (0, 30, 900), (330, 60, 1280)
    middle, whole_map, pads = (330, 90, 1280), (372, 196, 820), (1130, 190, 560)
    chooser = (686, 184, 740)

    # The heap is 22 s and its four light up at 7. The read ends just before that, and the rest of it is played as fast
    # as the next two lines need, so its last frame is the first one of `sort`.
    cut.four, after = 7.0, 8.2
    said = cut.voice.seconds
    cut.shot("heap", 0, length=after, say=[("hook1", cut.four - 0.12 - said("hook1"))], tail=-9)
    rest = 0.05 + said("hook2") + 0.55 + said("hook3") + 0.9
    cut.shot("heap", after, rate=(22 - after - 0.04) / rest, say=["hook2", "hook3"], lead=0.05, gap=0.55, tail=0.9)
    cut.bed("voice", 41.296, 5.6, -5, (3.0, 1.8), at=5.0)
    cut.sort = round(cut.now, 3)
    cut.shot("sort", 0, length=10, say=["hook4"], lead=0.5)

    cut.label("Get started")
    cut.shot(
        "add",
        0.2,
        say=["start1", "start2"],
        cam=[(0, FULL), (4.6, FULL), (6.0, browser), (8.4, browser), (9.4, FULL), (11.4, FULL), (13.0, device)],
    )
    cut.shot("map", 0.1, length=3.55, say=["start3"], lead=0.2, tail=-9, cam=[(0, middle)])
    cut.shot("map", 11.0, length=3.85, rate=0.7, cam=[(0, chooser)], cover=[(0, 9, *c) for c in CHOOSER])
    cut.shot(
        "map",
        14.0,
        length=5.4,
        say=["start4"],
        lead=0.15,
        tail=0.4,
        cam=[(0, middle), (3.0, middle), (4.6, whole_map)],
    )
    cut.shot("map", 22.3, rate=0.8, say=["start5"], lead=0.1, tail=0.4, cam=[(0, whole_map)])
    cut.shot("drift", 0, say=["start6"], lead=0.4, tail=0.7)
    cut.shot("map", 26.4, say=["start7"], lead=0.2, tail=0.4, cam=[(0, middle), (1.6, middle), (3.4, pads)])
    cut.shot(
        "map", 36.2, length=14.5, sound=0, cam=[(0, FULL), (1.6, FULL), (5.0, middle), (9.0, middle), (11.0, pads)]
    )

    kin, near = (365, 236, 1196), (330, 90, 1280)
    cut.label("Find the right one")
    one = 1.296  # each take's first beat
    cut.shot(
        "find",
        one - 0.2,
        length=0.2 + 28 * BAR,
        sound=0,
        say=[
            ("find1", 6.2),
            ("find2", 12.0),
            ("find3", 18.6),
            ("find4", 28.0),
            ("find4b", 42.0),
            ("find4c", 54.0),
            ("find5", 62.6),
        ],
        cam=[
            (0, FULL),
            (3.0, FULL),
            (5.0, near),
            (9.0, near),
            (10.6, whole_map),
            (13.2, whole_map),
            (15.2, kin),
            (20.2, kin),
            (22.0, near),
            (26.6, near),
            (28.2, kin),
            (33.6, kin),
            (35.2, near),
            (39.6, near),
            (41.0, kin),
            (45.6, kin),
            (47.2, near),
            (51.4, near),
            (53.0, kin),
            (60.4, kin),
            (62.0, near),
            (66.5, near),
            (69.0, FULL),
        ],
    )

    cut.label("Keep what you love")
    cut.shot(
        "kits",
        one - 0.2,
        length=0.2 + 17 * BAR,
        sound=0,
        say=[("kits1", 3.4), ("kits2", 10.1), ("kits3", 21.4), ("kits4", 29.4)],
        cam=[(0, near), (2.4, near), (5.0, pads), (12.6, pads), (24.8, pads), (27.0, near), (36.0, near), (38.0, pads)],
    )
    first = 1.106  # 0.3 s before a bar line, so the press that changes the kit is seen
    cut.shot("factory", first, length=6 * BAR, sound=0, say=[("kits5", 1.9)], cam=[(0, near)])
    for k in range(4):
        cut.shot(
            "factory",
            first + (8 + 4 * k) * BAR,
            length=(2 if k < 3 else 2.12) * BAR,
            sound=[0, 0.01, 0.01 if k < 3 else 0.3],
            cam=[(0, (330, 90, 1280)), (5, (360, 110, 1220))],
        )

    lower, engine = kin, (380, 462, 795)
    cut.label("One voice, four engines")
    cut.shot("voice", 0.3, rate=0.12, say=["voice1"], lead=0.7, tail=0.35, cam=[(0, near), (2.4, near), (5.0, lower)])
    cut.shot("voice", 1.08, length=4.4, sound=0, cam=[(0, lower)])
    cut.shot("voice", 5.48, rate=0.3, say=["voice2"], lead=0.1, tail=0.25, cam=[(0, lower)])
    cut.shot("voice", 6.2, length=5.2, sound=[0, 0.01, 0.2], cam=[(0, lower)])
    cut.shot(
        "voice", 11.4, rate=0.35, say=["voice2b"], lead=0.05, tail=0.35, cam=[(0, lower), (2.0, lower), (3.6, near)]
    )
    cut.shot(
        "voice",
        12.75,
        length=8.05,
        sound=[0, 0.01, 0.2],
        say=[("voice3", 12.95)],
        cam=[(0, near), (1.6, near), (3.2, lower)],
    )
    cut.shot(
        "voice",
        20.8,
        rate=0.055,
        say=["voice3b", 0.25, "voice4"],
        lead=0.05,
        tail=0.35,
        cam=[(0, lower), (2.0, lower), (6.0, engine)],
    )
    # The note hangs here with nothing moving on the page, so the camera draws back to keep the picture alive.
    cut.shot(
        "voice",
        21.18,
        length=12.3,
        sound=[-3.5, 0.01, 1.2],
        say=[("voice5", 24.2)],
        cam=[(0, engine), (12.3, (368, 420, 870))],
        even=True,
    )
    cut.shot(
        "voice",
        36.95,
        length=25.6,
        sound=[0, 0.01, 0.8],
        say=[("voice6", 37.05)],
        cam=[(0, near), (3.2, near), (6.0, pads), (14.0, (1137, 196, 528)), (17.0, lower)],
    )
    cut.shot(
        "voice",
        63.0,
        length=13.0,
        sound=[0, 0.01, 0.4],
        say=[("voice7", 63.75)],
        cam=[(0, near), (1.4, near), (3.0, lower)],
    )
    cut.shot(
        "voice",
        77.5,
        rate=0.45,
        length=7.6,
        say=["voice8"],
        lead=0.1,
        tail=0.1,
        cam=[(0, near), (1.8, near), (3.8, lower)],
    )
    cut.shot("voice", 80.92, length=10.9, sound=[0, 0.01, 0.6], cam=[(0, lower)])

    def song(bar):
        return 1.466 + (bar - 1) * BAR

    cut.label("Eight macros")
    macros, ramp = (370, 411, 885), (620, 130, 760)
    cut.bed("song", song(11), 9 * BAR, 0, (0.4, 0.9))
    cut.shot(
        "song",
        song(11),
        length=2.6 * BAR,
        say=[("macro1", song(11) + 0.4)],
        cam=[(0, near), (3.4, near), (5.4, macros)],
    )
    cut.shot(
        "songwide",
        song(13.6),
        length=2.2 * BAR,
        say=["macro2"],
        lead=0.25,
        tail=-9,
        cam=[(0, FULL), (0.8, FULL), (3.0, ramp)],
    )
    cut.shot(
        "song",
        song(15.8),
        length=4.2 * BAR,
        say=[("macro3", song(18.1))],
        cam=[(0, macros), (4.2, macros), (6.2, near)],
    )

    chips = (962, 204, 648)
    cut.label("Take it with you")
    cut.shot(
        "out",
        1.321,
        length=5 * BAR,
        sound=0,
        say=[("out1", 2.0), ("out2", 7.0)],
        cam=[(0, near), (2.6, near), (5.2, chips)],
    )
    cut.shot("taken", 1.018 + BAR, length=3 * BAR, sound=0, cam=[(0, FULL), (2.0, FULL), (7.5, (0, 40, 1640))])
    cut.shot("out", 1.321 + 6 * BAR, length=3 * BAR, sound=[0, 0.01, 0.5], say=[("out3", 16.9)], cam=[(0, chips)])

    cut.label("All together")
    cut.bed("songwide", 1.0, 77.6, 0, (0.2, 2.5))

    def wide(bar):
        return 1.478 + (bar - 1) * BAR

    def follow(a, b, w):
        """The arrangement at width w, moving with the playhead from bar a to bar b."""

        def x(bar):
            return min(max(7 + (bar - 1) * 56.4 - w * 0.42, 0), 1920 - w)

        return dict(even=True, cam=[((bar - a) * BAR, (x(bar), 24, w)) for bar in range(a, b + 1)])

    cut.shot(
        "songwide",
        1.0,
        length=wide(7) - 1.0,
        say=["song1"],
        lead=1.4,
        tail=-9,
        cam=[(0, FULL), (6, FULL), (14, (0, 24, 1000))],
    )
    cut.shot("song", song(7), length=2 * BAR, cam=[(0, whole_map), (5, (420, 210, 760))])
    cut.shot("song", song(9), length=2 * BAR, cam=[(0, pads)])
    cut.shot("songwide", wide(11), length=2 * BAR, **follow(11, 13, 960))
    cut.shot("song", song(13), length=2 * BAR, cam=[(0, near), (5, (380, 110, 1180))])
    cut.shot("songwide", wide(15), length=2 * BAR, **follow(15, 17, 760))
    cut.shot("drift", 6.0, length=3 * BAR)
    cut.shot("song", song(20), length=2 * BAR, cam=[(0, (1130, 190, 480)), (5, (1160, 210, 480))])
    cut.shot("song", song(22), length=3 * BAR, cam=[(0, whole_map), (7.5, near)])
    cut.shot(
        "songwide",
        wide(25),
        length=79.2 - wide(25) - 0.7,
        say=[("end1", wide(28.0)), 0.7, "end2"],
        tail=2.2,
        cam=[(0, (920, 24, 1000)), (3.5, (920, 24, 1000)), (8, FULL)],
    )


if __name__ == "__main__":
    cut = Cut(Path(sys.argv[1]).expanduser())
    film(cut)
    cut.save()
