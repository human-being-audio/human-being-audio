"""Shot starts are in seconds. Prism Vein takes start on four-bar boundaries or fractions of a phrase."""

import subprocess as sp

import cv2 as cv
import numpy as np
from PIL import Image, ImageDraw

from framing import BG, A, Footage, G, M, W, design, insert, titlecard, txt

chapters = [
    (0, "Play the break"),
    (44.8, "Audio in Live"),
    (83.2, "Lattice"),
    (179.2, "Four chords"),
    (230.4, "MIDI in Live"),
    (307.2, "Keep the hit"),
    (339.2, "Bell & Comb"),
    (396.8, "Vocoder"),
    (422.4, "Freeze"),
    (454.4, "The full phrase"),
]
shots = []


def shot(t, src, sec, headline="", detail="", tag="", crop=None, focus=None, z=1.04, mode="split"):
    i = max(i for i, (start, _) in enumerate(chapters) if start <= t)
    shots.append((t, src, sec, headline, detail, tag, crop, focus, z, mode, i))


def live(t, sec, headline, detail, crop=None, focus=None, tag="", mode="wide", z=1.025, src="setup"):
    shot(t, src, sec, headline, detail, tag, crop, focus, z, mode)


def pv(t, k, headline, detail="", crop=None, focus=None, tag="", z=1.03, mode=None):
    if crop is None:
        z = 1
    mode = mode or ("full" if crop is None else "split" if tag else "wide")
    shot(t, "pv", k * 6.4, headline, detail, tag, crop, focus, z, mode)


def page(t, name, title, detail, tag, crop, focus=None, z=1.04):
    shot(t, name + ".png", 0, title, detail, tag, crop, focus, z)


KEY = (878, 104, 1231, 338)
PLOT = (21, 108, 872, 351)
DIAL = (892, 472, 1253, 741)
TRIO = (30, 477, 363, 738)
MID = (1410, 114, 1919, 487)
shot(0, "tine", 0, mode="title")
pv(4.8, 11.75, "One drum loop", "MIDI changes the harmony")
pv(8, 12.25, "Follow the snare", "The notes change underneath the same four bars.", KEY, None, "Listen")
pv(12.8, 0, "Drums alone", "Color   0%")
pv(19.2, 3, "F minor", "F   /   Ab   /   C")
pv(25.6, 4, "Same loop", "Listen to the spaces between the hits.", PLOT, None, "Lattice")
live(32, 31.5, "Prism Vein in Live 12", "Break   +   Chords", (0, 28, 1920, 967), None, z=1)
shot(38.4, "tine", 4.8, "One hit, three notes", "Three notes. Ten partials per note.", "Illustration", z=1)
live(
    44.8,
    0,
    "Two tracks, one sound",
    "Break carries audio. Chords carries notes.",
    (0, 40, 1920, 543),
    None,
    z=1,
    src="live29.png",
)
live(
    51.2,
    1,
    "Break",
    "A four-bar stereo recording at 150 BPM.",
    (1130, 72, 1918, 480),
    (1612, 114, 112, 163),
    "Audio track",
    "split",
)
live(
    57.6,
    12.6,
    "Find the VST3",
    "Plug-Ins   /   VST3   /   Prism Vein",
    (2, 49, 520, 366),
    (186, 214, 116, 32),
    "Browser",
    "split",
    1.02,
)
live(
    64,
    0,
    "Drop it on Break",
    "Look for the device below the clips.",
    (243, 725, 499, 960),
    (248, 760, 239, 27),
    "Device View",
    "split",
    1.02,
    "live29.png",
)
live(
    70.4,
    0,
    "Open the editor",
    "Click the spanner beside the device name.",
    (243, 725, 499, 960),
    (279, 759, 22, 28),
    "Device View",
    "split",
    1.08,
    "live29.png",
)
live(75.2, 29.4, "Audio comes from Break", "Sidechain   /   No Input", (0, 42, 1920, 968), None, z=1)
page(
    83.2,
    "motion",
    "Start from Init",
    "Select M1, then turn its On switch off.",
    "Motion 1",
    (27, 486, 369, 767),
    (50, 572, 74, 40),
)
page(
    87.2,
    "init",
    "Simplify slot 1",
    "Remove G and Eb from the first column.",
    "Chords",
    (372, 484, 874, 764),
    (400, 510, 122, 247),
)
pv(89.6, 4, "Keep three notes", "F is the root. Ab gives the chord its minor third.", KEY, None, "Chord 1")
pv(96, 3, "Lattice", "Choose the first engine on the Colour page.", TRIO, (50, 594, 58, 37), "Colour")
shot(100.8, "tine", 0, "Three rows of tines", "F   /   Ab   /   C", "Illustration", z=1, mode="wide")
shot(105.6, "tine", 4.8, "One row per note", "Each shorter tine stands for a higher harmonic.", "Illustration", z=1)
pv(110.4, 1.25, "Start at zero", "Raise Color to bring in the chord.", DIAL, (912, 475, 153, 63), "Mix")
pv(115.2, 2, "Blend in the ringing notes", "Color   0  →  62%")
pv(121.6, 3, "F minor", "The bright lines mark the chord tones and their harmonics.", PLOT, None, "Listen")
pv(128, 4, "Watch the tail", "Follow the line marked F3 after each hit.", PLOT, (218, 258, 578, 37), "Spectrum")
pv(134.4, 4, "Find the gap", "Listen between two snares.")
pv(140.8, 5, "Shorten the tail", "Pull Decay down to 160 ms.", DIAL, (1073, 472, 152, 65), "Decay")
pv(147.2, 6, "A short strike", "160 ms")
pv(153.6, 7, "Open it up", "Stretch Decay to 3.60 s.", DIAL, (1073, 472, 152, 65), "Decay")
pv(160, 8, "A sustained chord", "3.60 s")
pv(166.4, 9, "Make room", "Shorten the ring before the next change.", DIAL, (1073, 472, 152, 65), "Decay")
pv(172.8, 10, "Let the next chord speak", "850 ms   /   One bar per chord")
GRID = (372, 484, 874, 764)
PROG = (27, 486, 382, 758)
page(
    179.2,
    "hold",
    "Chords",
    "Each column holds one chord. The dot marks its root.",
    "Four slots",
    GRID,
    (402, 519, 119, 237),
)
page(184, "add", "Add G", "Click the G row in the first column.", "Edit the grid", GRID, (402, 596, 118, 24), 1)
page(
    187.2,
    "hold",
    "Remove G",
    "Click again to remove it. Shift-click a note to set the root.",
    "Edit the grid",
    GRID,
    (402, 595, 118, 26),
    1,
)
page(192, "hold", "One chord", "Choose Hold and select Chord 1.", "Progression", PROG, (51, 633, 40, 26))
page(196.8, "one", "One bar each", "The four slots follow the bars in Live.", "Progression", PROG, (136, 633, 39, 30))
pv(198.4, 10, "Watch the four slots", "F minor   /   Dbmaj7   /   Ab   /   Ebsus2", KEY, None, "One bar")
pv(204.8, 10, "One trip round the progression", "4 bars   /   150 BPM")
page(211.2, "half", "Twice as fast", "Use half a bar for a two-beat change.", "Progression", PROG, (89, 632, 52, 34))
pv(217.6, 15, "Two laps in four bars", "Follow the lit slot.", KEY, None, "Half a bar")
pv(224, 14, "A faster turnaround", "Same drums   /   Same four chords")
live(
    230.4,
    0,
    "Add Chords",
    "Create a MIDI track without an instrument.",
    (960, 62, 1918, 507),
    (1610, 288, 112, 176),
    "MIDI in Live",
    "split",
    1.04,
    "live29.png",
)
live(
    236.8,
    0,
    "New MIDI track",
    "Mac     Cmd + Shift + T     /     Windows     Ctrl + Shift + T",
    (0, 49, 1916, 508),
    None,
    z=1.0,
    src="live29.png",
)
page(
    243.2,
    "live20",
    "Choose Break",
    "The upper output menu points to the audio track.",
    "MIDI output  01",
    MID,
    (1726, 376, 78, 22),
)
page(
    248,
    "live24",
    "1-Prism Vein",
    "The lower menu sends notes to the effect on channel one.",
    "MIDI output  02",
    (1474, 245, 1916, 613),
    (1726, 376, 81, 22),
)
page(
    252.8,
    "live29",
    "Check both",
    "Break above. Prism Vein below. Keep the audio on Break.",
    "MIDI output",
    MID,
    (1719, 342, 80, 37),
)
page(
    256,
    "one",
    "Chords From",
    "Choose MIDI, else progression. Leave MIDI hold off.",
    "Chords",
    (889, 486, 1265, 757),
    (915, 682, 279, 36),
)
pv(262.4, 10, "No keys held", "The stored chords play.", KEY, None, "Progression")
shot(268.8, "notes", 0, mode="notes")
pv(275.2, 12, "Ab down to G", "Listen for F minor turning into Fsus2.", KEY, None, "MIDI")
pv(281.6, 11, "Compare the last bar", "First time   /   Four MIDI chords")
pv(288, 12, "Leave bar four empty", "Ebsus2 returns from slot four.", KEY, None, "MIDI → slots")
page(
    294.4,
    "live29",
    "Play by hand",
    "Set monitoring to Auto and arm Chords for keyboard input.",
    "Keyboard",
    MID,
    (1719, 288, 176, 62),
)
pv(300.8, 12, "Two inputs, one sound", "Drums supply the rhythm   /   MIDI chooses the pitches")
pv(307.2, 16, "Shield", "Watch the percentage under Shield.", (310, 107, 878, 469), (637, 349, 146, 113), "Transients")
pv(313.6, 17, "Shield at zero", "Listen to the leading edge of the snare.")
pv(320, 18, "Bring back the attack", "Shield   0  →  100%", (97, 106, 881, 469), (641, 349, 136, 110))
page(
    326.4,
    "shield",
    "Keep the hit",
    "Use Shield to let more of the attack pass through dry.",
    "Transients",
    (29, 483, 884, 759),
)
page(331.2, "sub", "Low end", "Sub Lock at 110 Hz. Sub Mono is on.", "Sub", (25, 482, 872, 754), (49, 612, 114, 34))
pv(339.2, 21, "Bell", "Switch Series from Harmonic to Bell.", TRIO, (146, 642, 39, 28), "Lattice")
pv(345.6, 22, "Change the overtones", "Bell   /   MIDI chords")
pv(352, 23, "Back to Harmonic", "Same MIDI phrase   /   Harmonic series")
pv(358.4, 24, "Comb", "One tuned delay loop per note.", TRIO, (104, 594, 54, 38), "Colour")
pv(364.8, 25, "Drive the loop", "Raise Drive inside the feedback path.", DIAL, (1066, 534, 155, 60), "Comb")
page(
    371.2,
    "space",
    "Spin",
    "Each dot represents one partial. Left and right show its stereo position.",
    "Space",
    (387, 483, 1230, 754),
    (1068, 492, 166, 65),
)
pv(376, 26.75, "Spread the ring", "Follow Spin at the lower right.", DIAL, (1067, 650, 157, 67), "Comb")
pv(380.8, 27.5, "Headphone check", "Spin   95%")
pv(384, 27, "Follow one partial", "Listen for movement above the kick.", PLOT, None, "Stereo")
pv(390.4, 28, "Comb with MIDI", "Four bars   /   No added instruments")
pv(396.8, 29, "Vocoder", "Choose Saw chord as the carrier.", TRIO, (114, 639, 76, 33), "Colour")
pv(403.2, 30, "Saw chord", "Listen for the hats opening the top end.")
pv(409.6, 31, "Pulse chord", "Change only the carrier for this pass.", TRIO, (184, 637, 81, 35), "Vocoder")
pv(416, 32, "Back to saw", "Same four MIDI chords")
pv(422.4, 33, "Freeze", "Choose Freeze in the engine row.", TRIO, (211, 593, 70, 39), "Colour")
pv(
    428.8,
    34,
    "Catch one hit",
    "Turn on the separate Freeze switch after the snare.",
    TRIO,
    (46, 625, 108, 39),
    "Hold the spectrum",
)
pv(435.2, 35, "Add the octave", "Bring Shimmer up while the spectrum is held.", DIAL, (1071, 531, 145, 62), "Freeze")
pv(441.6, 36, "The held spectrum", "Shimmer   94%")
pv(448, 37, "Let the drums back in", "Freeze switches off halfway through.", TRIO, (45, 625, 117, 38), "Release")
pv(454.4, 0, "Back to the loop", "Color   0%")
pv(460.8, 40, "Bring in Lattice", "Color   0  →  64%")
pv(467.2, 41, "Play the break", "F minor   /   Fsus2   /   Db   /   Ebsus2")
shot(473.6, "tine", 0, mode="end")


def notes(t):
    img = Image.new("RGB", (1920, 1080), BG)
    d = ImageDraw.Draw(img)
    txt(d, (84, 87), "PRISM VEIN    /    MIDI IN LIVE", 27, A, True)
    txt(d, (84, 201), "Move the top note down one semitone", 61, W, True)
    keys = [68, 67, 65, 60, 58, 56, 53, 51, 49]
    for j, note in enumerate(["Ab3", "G3", "F3", "C3", "Bb2", "Ab2", "F2", "Eb2", "Db2"]):
        y = 400 + j * 61
        txt(d, (93, y + 24), note, 28, M)
        d.rectangle([202, y, 1820, y + 49], (24, 34, 42))
    for i, (ch, ks) in enumerate(
        zip(["Fm", "Fsus2", "Db", "Ebsus2"], [[53, 60, 68], [53, 60, 67], [49, 56, 65], [51, 58, 65]], strict=True)
    ):
        x = 202 + i * 405
        txt(d, (x + 10, 339), ch, 33, A if int(t / 1.6) == i else W, True)
        for n in ks:
            y = 400 + keys.index(n) * 61
            d.rounded_rectangle([x + 4, y + 2, x + 392, y + 46], 5, G if n >= 67 else A)
            txt(d, (x + 25, y + 24), ["Ab", "G", "F", "C", "Bb", "Ab", "F", "Eb", "Db"][keys.index(n)], 26, BG, True)
    x = 202 + int(t / 6.4 * 1619)
    d.line([x, 382, x, 960], W, 4)
    txt(d, (202, 1014), "MIDI CLIP     /     4 BARS     /     150 BPM", 23, M, True)
    return cv.cvtColor(np.asarray(img), cv.COLOR_RGB2BGR)


def framegen(a, b, v0, preview=False):
    v = Footage()
    for ix in range(a, b):
        t, src, sec, headline, detail, tag, crop, focus, z, mode, i = shots[ix]
        stop = shots[ix + 1][0] if ix + 1 < len(shots) else 480
        bg, area = design(f"{i + 1:02}", chapters[i][1], headline, detail, tag, mode)
        length = round((stop - t) * 30)
        for f in [length // 2] if preview else range(length):
            delta = f / 30
            now = t + delta
            time = sec + delta
            if mode == "notes":
                out = notes(delta)
            elif mode in ["title", "end"]:
                frame = v.read("tine", delta * (0.74 if mode == "end" else 1))
                out = titlecard(frame, mode == "end")
            else:
                if src == "pv":
                    if 18 <= sec < 25:
                        im = v.read("play", time + 7.46)
                    else:
                        im = v.read("master", time + v0)
                    im = boost(im[159:959, 580:1860])
                else:
                    if src == "tine" and t == 38.4:
                        time = sec + delta * 0.742
                    im = v.read(src, time)
                    if src.endswith(".png") and not src.startswith("live"):
                        im = boost(im)
                    if src == "tine" and sec >= 4.8:
                        im = im[60:]
                out = bg.copy()
                insert(out, im, area, crop, z, focus, f / length)
                cv.line(out, (0, 1076), (round(1920 * now / 480), 1076), A[::-1], 5)
            if now > 479:
                out = cv.convertScaleAbs(out, alpha=480 - now)
            yield ix, out


def preview(folder, v0):
    tiles = []
    for i, img in framegen(0, len(shots), v0, True):
        cv.imwrite(str(folder / f"frame{i:02}.jpg"), img, [1, 94])
        tile = cv.resize(img, (420, 236), interpolation=cv.INTER_AREA)
        cv.putText(tile, str(i), (1, 29), 0, 0.55, (12, 187, 245), 1)
        tiles.append(tile)
    while len(tiles) % 12:
        tiles.append(np.zeros_like(tiles[0]))
    for i in range(0, len(tiles), 12):
        cv.imwrite(
            str(folder / f"sheet{i // 12}.jpg"), np.vstack([np.hstack(tiles[k : k + 3]) for k in range(i, i + 12, 3)])
        )


def render(folder, v0, a, b):
    cmd = [
        *"ffmpeg -v error -y -f rawvideo -pix_fmt bgr24 -s 1920x1080 -r 30 -i pipe:0 -vf scale=out_color_matrix=bt709,format=yuv420p -c:v libx264 -preset veryfast -crf 15 -threads 4 -colorspace bt709 -color_trc bt709 -color_primaries bt709 -g 60".split(),
        str(folder / f"part{a:02}.mp4"),
    ]
    with sp.Popen(cmd, stdin=sp.PIPE) as enc:
        assert enc.stdin is not None
        for _, out in framegen(a, b, v0):
            enc.stdin.write(out.tobytes())
        enc.stdin.close()
        if enc.wait():
            raise sp.CalledProcessError(enc.returncode, cmd)


lut = np.clip((np.arange(256, dtype=float) / 255) ** 0.84 * 255, 0, 255).astype(np.uint8)


def boost(frame):
    return cv.LUT(frame, lut)
