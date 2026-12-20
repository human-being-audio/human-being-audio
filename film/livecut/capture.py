"""Drive the release editor offscreen. Tap the same host buffer the editor sees in a temporary build."""

import os
import shlex
import subprocess as sp
from pathlib import Path

here = Path(__file__).resolve().parent
product = here.parents[1] / "products/livecut-redux"
build = product / "build/dev"
out = here.parent / "public/lc3"


def clock(bars):
    return round(bars * 240 * 60 / 172)


def recorder(tmp):
    commands = sp.check_output(["ninja", "-t", "commands", "lc-ui-snapshot"], cwd=build, text=True).splitlines()
    obj = "CMakeFiles/lc-ui-snapshot.dir/ui/tools/harness.cpp.o"
    source = product / "ui/tools/harness.cpp"
    hook = "processor_->processBlock(buffer, midi);"
    code = source.read_text()
    assert code.count(hook) == 1
    tap = """
            static std::ofstream audio("output.f32",std::ios::binary);
            for (int i=0;i<kBlock;++i)
                for (int channel=0;channel<2;++channel)
                    audio.write(reinterpret_cast<const char*>(buffer.getReadPointer(channel)+i),sizeof(float));"""
    (tmp / "capture.cpp").write_text(code.replace(hook, hook + tap))
    compile_line = next(s for s in commands if " -c " + str(source) in s)
    link = next(s for s in commands if " -o lc-ui-snapshot " in s)
    for command in [compile_line, link.split(" && ")[1]]:
        args = shlex.split(
            command.replace(str(source), str(tmp / "capture.cpp"))
            .replace(obj, str(tmp / "capture.o"))
            .replace(" -o lc-ui-snapshot ", " -o " + str(tmp / "camera") + " ")
        )
        sp.run(args, cwd=build, check=True)


def record(tmp, name, preset, bars, events):
    folder = tmp / name
    folder.mkdir()
    steps = []
    cursor = 30  # runSnapshotMain lets the editor settle for half a second

    def advance(n):
        nonlocal cursor
        if n > cursor:
            steps.append(f"tick {n - cursor}")
            cursor = n

    events = iter(sorted(events))
    event = next(events, None)
    warm = 4
    for frame in range(round(clock(bars) / 2) + 1):
        end = clock(warm) + 2 * frame
        while event and clock(warm + event[0]) <= end:
            advance(clock(warm + event[0]))
            steps.append(event[1])
            event = next(events, None)
        advance(end)
        steps.append(f"shot {frame:04}.png")
    (folder / "take.txt").write_text("\n".join(steps) + "\n")
    sp.run(
        [tmp / "camera", "--script", "take.txt", product / "presets" / (preset + ".json"), "--display-scale", "2"],
        cwd=folder,
        check=True,
    )
    samples = (folder / "output.f32").stat().st_size // 8
    assert samples == cursor * 800, (name, samples, cursor)
    print(name, samples, flush=True)
    sp.run(
        [
            "ffmpeg",
            "-loglevel",
            "error",
            "-y",
            "-framerate",
            "30",
            "-i",
            "%04d.png",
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
    (out / (name + ".f32")).write_bytes((folder / "output.f32").read_bytes()[clock(warm) * 800 * 8 :])
    for image in folder.glob("*.png"):
        image.unlink()


def punch(start, end, pad):
    x = 130 + 145 * pad
    return [(start, f"down {x} 185"), (end, f"up {x} 185")]


def takes(tmp):
    first = "manual-first-response"
    record(
        tmp,
        "play",
        first,
        16,
        [
            (3.996, "down 130 185"),
            (4.49, "drag 420 185"),
            (4.99, "up 420 185"),
            *punch(6.49, 6.99, 2),
            *punch(8.49, 8.99, 3),
            *punch(10.49, 10.99, 3),
            *punch(12, 13.98, 5),
            *punch(15.48, 15.98, 2),
        ],
    )
    edits = [
        (i / 6 + 0.25, f"down {94 + n * 72} 267\nup {94 + n * 72} 267")
        for i, n in enumerate([0, 1, 2, 3, 8, 9, 10, 11])
    ]
    record(tmp, "steps", first, 8, edits + punch(2, 5.99, 0) + punch(6.49, 6.99, 3))
    record(tmp, "classic", "pad-cut-breaks", 8, [])
    record(tmp, "phrase", "perform-phrase-player", 8, [])
    record(
        tmp,
        "take",
        first,
        8,
        punch(0.49, 0.99, 0)
        + punch(1.49, 1.99, 2)
        + punch(2.49, 2.99, 3)
        + punch(3.24, 3.49, 1)
        + punch(3.74, 3.99, 2)
        + [(5.1, "down 1151 320\nup 1151 320")],
    )
    record(
        tmp,
        "drop",
        first,
        8,
        punch(0.74, 0.99, 0)
        + punch(1.74, 1.99, 3)
        + punch(3.49, 3.99, 2)
        + punch(3.999, 4.99, 5)
        + punch(5.49, 5.99, 0)
        + punch(6.49, 6.99, 3)
        + punch(7.74, 7.99, 2),
    )


if __name__ == "__main__":
    out.mkdir(exist_ok=True, parents=True)
    tmp = Path(os.environ["T"])
    recorder(tmp)
    takes(tmp)
