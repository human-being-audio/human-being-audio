"""One explicit speech session. Keep the source audio and alignments for offline edits."""

import base64
import json
import os
import sys
import urllib.request
import wave
from pathlib import Path

here = Path(__file__).resolve().parent
out = here.parent / "public/lc3"
lines = json.loads((here / "lines.json").read_text())
voice = "XrExE9yKIg1WjnnlVkGX"
for key in sys.argv[1:]:
    i = int(key)
    path = out / f"line{i}.wav"
    if path.exists():
        continue
    body = dict(
        text=lines[i][1].replace("Livecut", "Live Cut"),
        model_id="eleven_multilingual_v2",
        voice_settings=dict(stability=0.73, similarity_boost=0.78, style=0, speed=1.02),
        seed=701,
        previous_text=lines[i - 1][1] if i else "",
        next_text=lines[i + 1][1] if i + 1 < len(lines) else "",
    )
    req = urllib.request.Request(
        f"https://api.elevenlabs.io/v1/text-to-speech/{voice}/with-timestamps?output_format=pcm_24000",
        data=json.dumps(body).encode(),
        headers={"xi-api-key": os.environ["ELEVENLABS_API_KEY"], "Content-Type": "application/json"},
    )
    with urllib.request.urlopen(req, timeout=60) as response:
        result = json.load(response)

    raw = base64.b64decode(result["audio_base64"])
    with wave.open(str(path), "wb") as f:
        f.setparams((1, 2, 24000, 0, "NONE", ""))
        f.writeframes(raw)
    path.with_suffix(".json").write_text(json.dumps(result["alignment"]))
    print(i, round(len(raw) / 48000, 2), flush=True)
