"""Generate repeatable Pro Tools inputs and a blank per-platform result sheet."""

from __future__ import annotations

import argparse
import csv
import math
import struct
import wave
from pathlib import Path

import aax
import aax_pages

RATE = 48000
BEAT = RATE // 2
BARS = 8


def midi() -> bytes:
    # Format zero, 480 PPQN. A quarter note of 500000 microseconds is 120 BPM.
    track = bytearray.fromhex("00 ff 51 03 07 a1 20 00 ff 58 04 04 02 18 08")
    for bar in range(BARS):
        for note in (36, 38, 42, 46) if bar % 2 == 0 else (48, 55, 60, 63):
            track.extend((0, 0x90, note, 64 + 8 * bar, 0x83, 0x60, 0x80, note, 0))
    track.extend(bytes.fromhex("00 ff 2f 00"))
    return struct.pack(">4sIHHH4sI", b"MThd", 6, 0, 1, 480, b"MTrk", len(track)) + track


def write_audio(directory: Path) -> None:
    # Exact cycles per beat. The offbeat key has no overlap with the main attacks.
    main = bytearray()
    key = bytearray()
    for i in range(BEAT):
        t = i / RATE
        level = 8000 * math.exp(-32 * t) if i < BEAT // 2 else 0
        main.extend(struct.pack("<hh", *(round(level * math.sin(math.tau * hz * t)) for hz in (220, 330))))
        dt = t - 0.25
        key.extend(
            struct.pack("<h", round(12000 * math.exp(-45 * dt) * math.sin(math.tau * 100 * dt)) if dt >= 0 else 0)
        )
    for name, channels, data in (("Main", 2, main), ("Key", 1, key)):
        with wave.open(str(directory / (name + ".wav")), "wb") as audio:
            audio.setparams((channels, 2, RATE, 0, "NONE", ""))
            audio.writeframes(data * (BARS * 4))


def generate(directory: Path) -> None:
    directory.mkdir(parents=True)
    write_audio(directory)
    (directory / "Notes.mid").write_bytes(midi())
    (directory / "Automation.csv").write_text(
        "Bar,Macro 1 percent,Master bypass\n1,0,off\n3,50,off\n5,100,off\n7,0,on\n8,0,off\n",
        encoding="utf-8",
    )
    with (directory / "Results.csv").open("w", newline="", encoding="utf-8") as file:
        rows = csv.writer(file)
        rows.writerow(
            [
                "Platform",
                "Product",
                "Version",
                "Input",
                "ID to automate",
                "Host version",
                "Binary SHA256",
                "Insert",
                "Playback",
                "Key",
                "Automation",
                "Bypass",
                "Recall",
                "Bounce",
                "AudioSuite",
                "Notes",
            ]
        )
        for platform in ("macOS", "Windows"):
            for slug in aax.PRODUCTS:
                item = aax.product(slug)
                synth = aax.instrument(slug)
                rows.writerow(
                    [
                        platform,
                        item["name"],
                        item["version"],
                        "Notes.mid" if synth else "Main.wav",
                        aax_pages.controls(slug)[0],
                        "",
                        "",
                        *([""] * 7),
                        "N/A" if synth else "",
                        "",
                    ]
                )
    (directory / "README.md").write_bytes((Path(__file__).with_suffix("") / "README.md").read_bytes())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="new output folder")
    generate(parser.parse_args().directory)
