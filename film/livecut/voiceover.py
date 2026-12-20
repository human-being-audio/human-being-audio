"""Record the whole script in one pass, keeping the pauses for the edit."""

import base64
import json
import os
import urllib.request
import wave
from pathlib import Path

here = Path(__file__).resolve().parent
out = here.parent / "public/lc3"
voice = "pFZP5JQG7iQjIQuC4Bku"  # Lily
lines = json.loads((here / "lines.json").read_text())
path = out / "read.wav"
if path.exists() or path.with_suffix(".json").exists():
    raise SystemExit("Archive read.wav and read.json before spending credits on a new take.")
body = dict(
    text="[warm, conversational] " + "\n\n".join(line.replace("Livecut", "Live Cut") for _, line in lines),
    model_id="eleven_v4",
    voice_settings=dict(stability=0.5, similarity_boost=0.75),
    seed=712,
)
req = urllib.request.Request(
    f"https://api.elevenlabs.io/v1/text-to-speech/{voice}/with-timestamps?output_format=pcm_24000",
    data=json.dumps(body).encode(),
    headers={"xi-api-key": os.environ["ELEVENLABS_API_KEY"], "Content-Type": "application/json"},
)
with urllib.request.urlopen(req, timeout=65) as response:
    result = json.load(response)

with wave.open(str(path), "wb") as f:
    f.setparams((1, 2, 24000, 0, "NONE", "NONE"))
    f.writeframes(base64.b64decode(result["audio_base64"]))
path.with_suffix(".json").write_text(json.dumps(result["alignment"]))
