"""Explicit one-time narration session. The render never makes synthesis calls."""

import argparse
import json
import os
import urllib.request
from pathlib import Path


def take(line, speaker, path):
    if path.exists():
        raise FileExistsError(f"Move {path} aside before replacing the take")
    body = {
        "text": line["direction"] + " " + line["say"],
        "model_id": "eleven_v4",
        "voice_settings": {"stability": 0.5, "similarity_boost": 0.78},
        "seed": 4802,
    }
    req = urllib.request.Request(
        f"https://api.elevenlabs.io/v1/text-to-speech/{speaker}?output_format=mp3_44100_128",
        data=json.dumps(body).encode(),
        headers={
            "xi-api-key": os.environ["ELEVENLABS_API_KEY"],
            "Content-Type": "application/json",
        },
    )
    with urllib.request.urlopen(req, timeout=60) as response:
        data = response.read()
        if response.headers.get_content_type() != "audio/mpeg":
            raise ValueError("Expected an MP3 recording")
        path.write_bytes(data)
        print(path, len(data), "bytes")


if __name__ == "__main__":
    edit = json.loads(Path("edit.json").read_text())
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("lines", type=int, nargs="+", help="Zero-based cue indices to record")
    args = parser.parse_args()
    out = Path("public/vo")
    out.mkdir(exist_ok=True)
    for index in args.lines:
        line = edit["lines"][index]
        path = out / f"{index}.mp3"
        take(line, edit["speaker"], path)
