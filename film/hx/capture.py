"""Record the engine and the real editor from one 48 kHz performance per shot."""

import itertools
import os
import shlex
import subprocess as sp
import sys
from pathlib import Path

here = Path(__file__).resolve().parent
product = here.parents[1] / "products/hba-3x12"
build = product / "build/dev"
out = here.parent / "public/hx"
tmp = Path(os.environ["T"])
frames = 60  # 4/4 at 120 BPM, 30 fps


def recorder():
    tools = product / "ui/tools"
    model = (tools / "fake_model.h").read_text()
    head, tail = model.split("    void play(bool on) {")
    body = tail[tail.index("        std::array<float, 256>") :].replace("256", "400").replace("b < 3;", "b < 2;")
    tap = """
            for (std::size_t i=0; i<400; ++i) {
                audio.write(reinterpret_cast<const char*>(&bL[i]), sizeof(float));
                audio.write(reinterpret_cast<const char*>(&bR[i]), sizeof(float));
            }
"""
    player = """
    std::ifstream notes{"keys.txt"};
    std::ofstream audio{"output.f32", std::ios::binary};
    int frame = -30, nextTick = -1, key = 0;
    float velocity = 0;
    void play(bool v) { playing_=v; }
    void refreshVisuals() override {
        if (frame < 0) { ++frame; return; }
        if (!frame) notes >> nextTick >> key >> velocity;
        engine_.setVoicing(static_cast<VoiceMode>(params_.choice(ParamId::voiceMode)),
                           static_cast<GlideMode>(params_.choice(ParamId::glideMode)));
        engine_.prepareInput(params_, {120., ppq_, true});
        while (frame == nextTick) {
            if (velocity > 0) engine_.noteOn(key, velocity);
            else engine_.noteOff(key);
            if (!(notes >> nextTick >> key >> velocity)) break;
        }
        ++frame;
"""
    hook = "            ppq_ +="
    assert body.count(hook) == 1 and "b < 2;" in body
    code = (
        "#include <fstream>\n" + head.replace("48000.0, 256", "48000.0, 400") + player + body.replace(hook, tap + hook)
    )
    (tmp / "fake_model.h").write_text(code)
    source = tools / "snapshot.cpp"
    (tmp / source.name).write_bytes(source.read_bytes())
    commands = sp.check_output(["ninja", "-t", "commands", "hx-ui-snapshot"], cwd=build, text=True).splitlines()
    obj = "ui/CMakeFiles/hx-ui-snapshot.dir/tools/snapshot.cpp.o"
    compile_line = next(s for s in commands if " -c " + str(source) in s)
    link = next(s for s in commands if " -o ui/hx-ui-snapshot " in s)
    for command in [compile_line, link.split(" && ")[1]]:
        args = shlex.split(
            command.replace(str(source), str(tmp / source.name))
            .replace(obj, str(tmp / "camera.o"))
            .replace(" -o ui/hx-ui-snapshot ", " -o " + str(tmp / "camera") + " ")
        )
        sp.run(args, cwd=build, check=True)


def take(name, preset, bars, chords, page=0, moves=None, pictures=True):
    folder = tmp / name
    folder.mkdir(exist_ok=True)
    keys = []
    for start, length, pitches in chords:
        for i, pitch in enumerate(pitches):
            keys.extend(
                [(round(start * 120), i, pitch, 0.9 - i * 0.045), (round((start + length) * 120), -1, pitch, 0)]
            )
    (folder / "keys.txt").write_text("".join(f"{t} {k} {v}\n" for t, _, k, v in sorted(keys)))
    steps = [f"down {page} 440\nup {page} 440"] if page else []
    for f in range(bars * frames):
        for param, points in (moves or {}).items():
            for (a, x), (b, y) in itertools.pairwise(points):
                if a * frames <= f <= b * frames:
                    value = x + (y - x) * (f / frames - a) / (b - a)
                    steps.append(f"param {param} {value:.5f}")
                    break
        steps.append("tick 2")
        if pictures:
            steps.append(f"shot {f:04}.png")
    (folder / "take.txt").write_text("\n".join(steps) + "\n")
    sp.run(
        [
            tmp / "camera",
            "--script",
            "take.txt",
            next((product / "presets").glob(f"{preset:02}-*.json")),
            "--display-scale",
            "2",
        ],
        cwd=folder,
        check=True,
    )
    audio = (folder / "output.f32").read_bytes()
    assert len(audio) == bars * 96000 * 8, (name, len(audio) // 6400, bars * 120)
    (out / (name + ".f32")).write_bytes(audio)
    if pictures and name != "probe":
        sp.run(
            [
                "ffmpeg",
                "-v",
                "error",
                "-y",
                "-framerate",
                "30",
                "-i",
                "%04d.png",
                "-frames:v",
                str(bars * frames),
                "-c:v",
                "libx264",
                "-crf",
                "11",
                "-preset",
                "fast",
                "-pix_fmt",
                "yuv420p",
                out / (name + ".mp4"),
            ],
            cwd=folder,
            check=True,
        )
        for png in folder.glob("*.png"):
            png.unlink()
    print(name, len(audio) // 8, flush=True)


def performance():
    minor = [53, 60, 63, 68]
    flat = [49, 56, 60, 65]
    sus = [51, 58, 65, 67]
    take(
        "ferry",
        1,
        13,
        [(0, 6.84, [41]), (7, 4.92, [41]), (12, 0.4, [37]), (12.5, 0.21, [39]), (12.75, 0.21, [48])],
        moves={
            "midGain": [(2, 8), (2.7, -18), (4.55, -18), (5, 10), (6.75, 8)],
            "highGain": [(2, 4), (2.7, -20), (5, -20), (5.5, 12), (6.75, 4)],
            "split": [(8, 1), (9, 0), (10.75, 0), (11, 1)],
        },
    )
    if "ferry" in sys.argv:
        return
    take(
        "chord",
        21,
        6,
        [(0, 3.94, minor), (4, 0.87, flat), (5, 0.86, sus)],
        moves={"shear": [(1, -0.34), (2, -0.93), (2.5, -0.93), (3.5, 0.95), (5.8, 0.1)]},
    )
    take("seven", 68, 6, [(0, 3.98, minor), (4, 0.97, flat), (5, 0.92, sus)], page=600)
    take(
        "vowel",
        67,
        6,
        [(0, 0.21, [68]), (0.25, 0.32, [72]), (0.56, 0.2, [75]), (0.875, 0.25, [70]), (1.1, 4.52, [65])],
        page=684,
        moves={
            "vowelPosition": [(0, 0.43), (0.85, 0.86), (2.5, 0.86), (3.7, 0.02), (4.8, 0.46), (5.5, 0.05)],
            "vowelMix": [(0, 0.82), (1, 1)],
        },
    )
    riff = [
        (b + t, d, [p])
        for b, root in enumerate([41, 41, 37, 39, 41, 41, 37, 39])
        for t, d, p in [(0, 0.33, root), (0.375, 0.11, root + 12), (0.5625, 0.2, root + 7), (0.8125, 0.13, root)]
    ]
    take("riff", 1, 8, riff, moves={"shear": [(0, 0.28), (2, -0.4), (4, 0.28), (6, 0.5), (8, 0.28)]})
    take(
        "stabs",
        21,
        8,
        [(b + t, 0.16, c) for b, c in enumerate([minor, minor, flat, sus] * 2) for t in [0.125, 0.6875]],
        pictures=False,
    )
    take("run", 68, 8, [(b, 0.94, c) for b, c in enumerate([minor, minor, flat, sus] * 2)], pictures=False)
    take("tail", 21, 3, [(0, 0.54, minor)], pictures=False)


if __name__ == "__main__":
    out.mkdir(exist_ok=True, parents=True)
    recorder()
    performance()
