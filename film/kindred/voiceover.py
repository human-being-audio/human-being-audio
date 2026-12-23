"""The narration: the text to read in one pass, and the read cut back into its lines.

python3 kindred/voiceover.py text                             prints the prompt, one paragraph a line of the script
... kindred/voiceover.py split <work> <read audio> <words>    writes voice.wav and voice*.json to <work>

Lily (pFZP5JQG7iQjIQuC4Bku), eleven_v4, stability 0.5, similarity 0.75. `words` is a transcript of the read, a list of
{"text", "start", "end"}. A read costs about a credit a letter, so keep it: retiming the film needs no new one.
"""

import json
import re
import subprocess
import sys
import wave
from difflib import SequenceMatcher
from itertools import pairwise
from pathlib import Path

CUES = json.loads((Path(__file__).resolve().parent / "script.json").read_text())["cues"]
SAID = {"Live 12": "Live Twelve", "WAV": "wave"}  # as it should be heard, where that is not how it is written


def text():
    lines = [line for _, line in CUES]
    for written, heard in SAID.items():
        lines = [line.replace(written, heard) for line in lines]
    return "[warm, conversational] " + "\n\n".join(lines)


def plain(s):
    return re.sub(r"[^a-z0-9]", "", s.lower())


def pauses(read):
    """Every silence in the read, as (start, end)."""
    log = subprocess.run(
        ["ffmpeg", "-nostdin", "-hide_banner", "-i", read, "-af", "silencedetect=n=-48dB:d=0.15", "-f", "null", "-"],
        check=True,
        capture_output=True,
        text=True,
    ).stderr
    starts, ends = ([float(t) for t in re.findall(rf"silence_{edge}: (-?[\d.]+)", log)] for edge in ("start", "end"))
    return list(zip(starts, ends, strict=False))


def places(words, silences, seconds):
    """Where each line lies in the read. The words say which pause parts two lines, and the pause where to cut."""
    heard = [w for w in words if plain(w["text"])]
    script = [
        (cue, plain(w))
        for (cue, _), line in zip(CUES, text().split("] ", 1)[1].split("\n\n"), strict=True)
        for w in line.split()
        if plain(w)
    ]
    found = {}
    for a, b, n in SequenceMatcher(
        None, [w for _, w in script], [plain(w["text"]) for w in heard], autojunk=False
    ).get_matching_blocks():
        for i in range(n):
            found.setdefault(script[a + i][0], []).append((a + i, heard[b + i]))
    ends = []
    for cue, _ in CUES:
        mine = [i for i, (c, _) in enumerate(script) if c == cue]
        got = found.get(cue, [])
        if not got or got[0][0] != mine[0] or got[-1][0] != mine[-1]:
            sys.exit(f"{cue}: its first or last word was not heard as written. Listen, then correct the words file.")
        ends.append((cue, got[0][1], got[-1][1]))
    cuts = [(0.0, max([b - 0.08 for a, b in silences if a <= 0.01] or [0.0]))]
    for (cue, _, last), (after, first, _) in pairwise(ends):
        near = [(b - a, a, b) for a, b in silences if b > last["start"] and a < first["end"]]
        if not near:
            sys.exit(
                f"No pause between {cue} and {after}, near {first['start']:.1f} s. Listen: the lines may run together."
            )
        _, a, b = max(near)
        part = max(a + (b - a) * 0.7, b - 0.08)
        cuts.append((min(a + 0.22, part), part))
    rest = [a for a, b in silences if b >= seconds - 0.05 and a > ends[-1][2]["start"]]
    cuts.append((min([a + 0.22 for a in rest] + [seconds]), seconds))
    where = {
        cue: [round(before[1], 3), round(after[0], 3)]
        for (cue, _, _), (before, after) in zip(ends, pairwise(cuts), strict=True)
    }
    return where, {cue: spoken(cue, script, dict(found[cue]), where[cue][0]) for cue in where}


def spoken(cue, script, heard, start):
    """When each written word starts and ends, from its line's start. One that was heard differently borrows from the
    words around it."""
    mine = [i for i, (c, _) in enumerate(script) if c == cue]
    out = []
    for i in mine:
        before, after = (heard[max(j for j in heard if j <= i)], heard[min(j for j in heard if j >= i)])
        first, last = (before["start"], before["end"]) if i in heard else (before["end"], after["start"])
        out.append([round(first - start, 3), round(last - start, 3)])
    return out


def main():
    if sys.argv[1] == "text":
        print(text())
        return
    work, read, words = (Path(p).expanduser() for p in sys.argv[2:5])
    subprocess.run(
        [
            "ffmpeg",
            "-v",
            "error",
            "-y",
            "-i",
            read,
            "-ac",
            "1",
            "-ar",
            "48000",
            "-c:a",
            "pcm_s24le",
            work / "voice.wav",
        ],
        check=True,
    )
    with wave.open(str(work / "voice.wav")) as sound:
        seconds = sound.getnframes() / sound.getframerate()
    found, said = places(json.loads(words.read_text()), pauses(read), seconds)
    (work / "voice-words.json").write_text(json.dumps(said))
    (work / "voice-places.json").write_text(json.dumps(found, indent=1))
    (work / "voice.json").write_text(json.dumps({cue: round(b - a, 3) for cue, (a, b) in found.items()}, indent=1))
    print(f"{len(found)} lines, {sum(b - a for a, b in found.values()):.0f} s of speech")


if __name__ == "__main__":
    main()
